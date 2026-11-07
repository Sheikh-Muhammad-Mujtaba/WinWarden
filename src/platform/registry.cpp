#include "platform/collectors.hpp"
#include "platform/file_probe.hpp"
#include <QDateTime>
#include <QDir>
#include <QStorageInfo>
#include <QSet>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

namespace zeroday {
QVariantList discoverDrives() {
    QVariantList rows;
#ifdef Q_OS_WIN
    DWORD oldMode = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, &oldMode);
    const DWORD mask = GetLogicalDrives();
    for (int letter = 0; letter < 26; ++letter) {
        if (!(mask & (1u << letter))) continue;
        const QString root = QString(QChar(u'A' + letter)) + ":/";
        const auto native = QDir::toNativeSeparators(root);
        const auto type = GetDriveTypeW(reinterpret_cast<LPCWSTR>(native.utf16()));
        // Never query volume metadata or free space on remote drives.
        if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE && type != DRIVE_RAMDISK && type != DRIVE_CDROM) continue;
        ULARGE_INTEGER free{}, total{};
        const bool ready = GetDiskFreeSpaceExW(reinterpret_cast<LPCWSTR>(native.utf16()), &free, &total, nullptr);
        wchar_t name[MAX_PATH + 1]{};
        if (ready) GetVolumeInformationW(reinterpret_cast<LPCWSTR>(native.utf16()), name, MAX_PATH, nullptr, nullptr, nullptr, nullptr, 0);
        const QString kind = type == DRIVE_FIXED ? "Fixed" : type == DRIVE_REMOVABLE ? "Removable" : type == DRIVE_CDROM ? "Optical" : "RAM disk";
        rows.append(QVariantMap{{"root", root}, {"name", QString::fromWCharArray(name)}, {"kind", kind},
            {"ready", ready}, {"bytesTotal", QVariant::fromValue(total.QuadPart)}, {"bytesAvailable", QVariant::fromValue(free.QuadPart)}});
    }
    SetThreadErrorMode(oldMode, nullptr);
#else
    for (const auto& volume : QStorageInfo::mountedVolumes()) {
        const auto fs = volume.fileSystemType().toLower();
        if (fs.contains("nfs") || fs.contains("cifs") || fs.contains("smb") || fs.contains("sshfs")) continue;
        rows.append(QVariantMap{{"root", volume.rootPath()}, {"name", volume.displayName()}, {"kind", "Mounted volume"},
            {"ready", volume.isReady()}, {"bytesTotal", volume.bytesTotal()}, {"bytesAvailable", volume.bytesAvailable()}});
    }
#endif
    return rows;
}

QVariantMap collectRegistry(const IndicatorStore& indicators, std::atomic_bool& cancel, const Progress& progress, const QString& fixtureRoot) {
    QVariantList observations, findings, coverage;
    int checked = 0;
    QHash<QString, QVariantMap> targetCache;
    quint64 targetBytes = 0;
    int targetGaps = 0;
    auto covered = [&](const QString& check, const QString& state, const QString& reason) {
        coverage.append(QVariantMap{{"check", check}, {"state", state}, {"reason", reason}});
    };
#ifdef Q_OS_WIN
    struct Key { HKEY handle = nullptr; ~Key() { if (handle) RegCloseKey(handle); } };
    auto wide = [](const QString& s) { return reinterpret_cast<LPCWSTR>(s.utf16()); };
    auto observe = [&](const QString& location, const QString& value, const QString& view, const QString& kind) {
        ++checked;
        QVariantMap observation{{"location", location}, {"value", value}, {"view", view}, {"kind", kind}};
        QString expanded = value;
        wchar_t expandedBuffer[32768]{};
        const auto expandedSize = ExpandEnvironmentStringsW(reinterpret_cast<LPCWSTR>(value.utf16()), expandedBuffer, 32768);
        if (expandedSize > 0 && expandedSize <= 32768) expanded = QString::fromWCharArray(expandedBuffer);
        if (kind != "Run" && kind != "RunOnce" && !cancel) {
            auto target = expanded.trimmed();
            if (target.startsWith('"')) {
                const auto quote = target.indexOf('"', 1);
                target = quote > 1 ? target.mid(1, quote - 1) : QString{};
            } else if (kind == "LocalServer32" && target.contains(' ')) target.clear();
            observation["target"] = target;
            QVariantMap probe;
            const auto key = target.toCaseFolded();
            if (targetCache.contains(key)) probe = targetCache.value(key);
            else if (target.isEmpty() || !QDir::isAbsolutePath(target)) probe["problem"] = "Ambiguous or relative COM target; not opened";
            else if (targetCache.size() >= 512 || targetBytes >= 256 * 1024 * 1024) probe["problem"] = "COM target limit reached (512 targets / 256 MiB total)";
            else {
                progress("Checking COM target: " + target);
                probe = probeLocalFile(target, cancel, std::min<quint64>(64 * 1024 * 1024, 256 * 1024 * 1024 - targetBytes));
                targetBytes += probe.value("bytesRead").toULongLong(); targetCache.insert(key, probe);
            }
            observation["targetEvidence"] = probe;
            if (probe.contains("problem")) ++targetGaps;
            else if (const auto* indicator = indicators.matchHash(probe.value("sha256").toString())) {
                if (findings.size() < 10000) findings.append(QVariantMap{{"location", location}, {"filePath", target}, {"indicator", indicator->value},
                    {"tier", indicator->tier}, {"source", indicator->source}, {"confidence", indicator->confidence}, {"evidence", "persistence"},
                    {"verdict", indicator->tier == "vuln-driver" ? "needs_review" : "known_malicious"},
                    {"fileSha256", probe.value("sha256")}, {"fileIdentity", probe.value("identity")}, {"fileSize", probe.value("size")},
                    {"explanation", "Registered COM target has an exact published file hash. This does not establish execution; vulnerable-driver matches require separate interpretation."}});
            }
        }
        if (observations.size() < 1000) observations.append(observation);
        for (const auto& match : indicators.matchText(value + "\n" + expanded)) {
            if (findings.size() >= 10000) break;
            findings.append(QVariantMap{{"location", location}, {"value", value}, {"indicator", match.value},
                {"tier", match.tier}, {"source", match.source}, {"confidence", match.confidence},
                {"evidence", "persistence"}, {"verdict", "needs_review"},
                {"explanation", "Published indicator appears in a registered startup/COM value. Registration alone is not proof that the target executed."}});
        }
        if (checked % 64 == 0) progress(QString("Registry: %1 values checked").arg(checked));
    };
    auto readDefault = [&](HKEY base, const QString& sub, REGSAM access, QString* value) -> LSTATUS {
        Key key;
        auto status = RegOpenKeyExW(base, wide(sub), REG_OPTION_OPEN_LINK, access, &key.handle);
        if (status != ERROR_SUCCESS) return status;
        DWORD type = 0, size = 0;
        status = RegQueryValueExW(key.handle, nullptr, nullptr, &type, nullptr, &size);
        if (status != ERROR_SUCCESS) return status;
        if ((type != REG_SZ && type != REG_EXPAND_SZ) || size > 65536) return ERROR_INVALID_DATA;
        QVector<wchar_t> data(size / sizeof(wchar_t) + 1, L'\0');
        status = RegQueryValueExW(key.handle, nullptr, nullptr, &type, reinterpret_cast<LPBYTE>(data.data()), &size);
        if (status == ERROR_SUCCESS) *value = QString::fromWCharArray(data.constData());
        return status;
    };
    // Read both registry views, following upstream's per-user COM scope.
    for (const auto flag : {KEY_WOW64_64KEY, KEY_WOW64_32KEY}) {
        const QString view = flag == KEY_WOW64_64KEY ? "64-bit" : "32-bit";
        const QString root = fixtureRoot.isEmpty() ? "Software\\Classes\\CLSID" : fixtureRoot;
        const QString check = "registry-com-" + view;
        Key base;
        const auto opened = RegOpenKeyExW(HKEY_CURRENT_USER, wide(root), REG_OPTION_OPEN_LINK, KEY_READ | flag, &base.handle);
        if (opened == ERROR_FILE_NOT_FOUND) { covered(check, "completed", "COM registration key absent"); continue; }
        if (opened != ERROR_SUCCESS) { covered(check, "failed", QString("Cannot open registry key: %1").arg(opened)); continue; }
        bool partial = false;
        DWORD index = 0;
        for (; index < 50000 && !cancel; ++index) {
            wchar_t name[256]{}; DWORD length = 256;
            const auto status = RegEnumKeyExW(base.handle, index, name, &length, nullptr, nullptr, nullptr, nullptr);
            if (status == ERROR_NO_MORE_ITEMS) break;
            if (status != ERROR_SUCCESS) { partial = true; break; }
            for (const auto* kind : {"InprocServer32", "LocalServer32", "InprocHandler32"}) {
                const QString sub = QString::fromWCharArray(name) + "\\" + kind;
                QString value;
                const auto read = readDefault(base.handle, sub, KEY_READ | flag, &value);
                if (read == ERROR_SUCCESS) observe("HKCU\\" + root + "\\" + sub, value, view, kind);
                else if (read != ERROR_FILE_NOT_FOUND) partial = true;
            }
        }
        covered(check, cancel ? "cancelled" : partial || index == 50000 ? "partial" : "completed",
            cancel ? "Cancelled" : partial ? "Some registry values could not be read" : index == 50000 ? "Enumeration limit reached" : "Read-only COM enumeration finished");
    }
    // Run/RunOnce are additional inventory; no finding without a published IOC.
    if (fixtureRoot.isEmpty()) for (const bool machine : {false, true}) for (const auto flag : {KEY_WOW64_64KEY, KEY_WOW64_32KEY}) {
        for (const auto* suffix : {"Run", "RunOnce"}) {
            if (cancel) break;
            const QString root = QString("Software\\Microsoft\\Windows\\CurrentVersion\\") + suffix;
            const QString check = QString("%1-%2-%3").arg(machine ? "HKLM" : "HKCU", suffix, flag == KEY_WOW64_64KEY ? "64" : "32");
            Key key;
            const auto opened = RegOpenKeyExW(machine ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER, wide(root), REG_OPTION_OPEN_LINK, KEY_READ | flag, &key.handle);
            if (opened == ERROR_FILE_NOT_FOUND) { covered(check, "completed", "Key absent"); continue; }
            if (opened != ERROR_SUCCESS) { covered(check, "failed", QString("Windows error %1").arg(opened)); continue; }
            bool partial = false; DWORD index = 0;
            for (; index < 10000 && !cancel; ++index) {
                wchar_t name[16384]{}; DWORD nameSize = 16384, type = 0, dataSize = 65536;
                QVector<wchar_t> data(32769, L'\0');
                const auto status = RegEnumValueW(key.handle, index, name, &nameSize, nullptr, &type, reinterpret_cast<LPBYTE>(data.data()), &dataSize);
                if (status == ERROR_NO_MORE_ITEMS) break;
                if (status != ERROR_SUCCESS) { partial = true; if (status != ERROR_MORE_DATA) break; continue; }
                if (type != REG_SZ && type != REG_EXPAND_SZ) continue;
                observe((machine ? "HKLM\\" : "HKCU\\") + root + "\\" + QString::fromWCharArray(name), QString::fromWCharArray(data.data()), flag == KEY_WOW64_64KEY ? "64-bit" : "32-bit", suffix);
            }
            covered(check, cancel ? "cancelled" : partial || index == 10000 ? "partial" : "completed", "Read-only startup-value inventory; no values executed or changed");
        }
    }
#else
    Q_UNUSED(indicators); Q_UNUSED(cancel); Q_UNUSED(progress); Q_UNUSED(fixtureRoot);
    covered("registry", "unsupported", "Registry checks require Windows");
#endif
    if (checked > observations.size()) covered("observation-preview", "partial", "Preview limited to 1000 registrations; all enumerated values were matched");
#ifdef Q_OS_WIN
    covered("registry-target-signatures", cancel ? "cancelled" : targetGaps ? "partial" : "completed",
        QString("%1 unique COM targets; %2 target gaps. Offline WinTrust policy only; signature absence is not a finding. 64 MiB/file, 256 MiB total, 512 targets.").arg(targetCache.size()).arg(targetGaps));
#endif
    if (findings.size() >= 10000) covered("finding-limit", "partial", "Finding retention limit reached");
    return {{"module", "registry"}, {"checked", checked}, {"findings", findings}, {"observations", observations}, {"coverage", coverage}};
}
}
