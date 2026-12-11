#include "platform/leftover_sources.hpp"

#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <iterator>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace zeroday {

QString registryDisplayPath(const RegistryKeyInfo& key) {
    const auto parent = key.location.section(u' ', 0, 0);  // "HKCU\SOFTWARE" or "HKLM\SOFTWARE"
    const bool wow = key.location.contains(QStringLiteral("32-bit"));
    return parent + (wow ? QStringLiteral("\\WOW6432Node\\") : QStringLiteral("\\")) + key.name;
}

#ifdef Q_OS_WIN
namespace {

constexpr DWORD kMaxName = 256;       // registry key names are at most 255 characters
constexpr DWORD kMaxValueChars = 4096;
constexpr qint64 kFileTimeToMs = 10000;
constexpr qint64 kEpochDiffMs = 11644473600000LL;

struct View { HKEY root; REGSAM wow; const char* label; };

template <typename Fn>
void forEachSubkey(HKEY root, REGSAM wow, const wchar_t* path, Fn&& fn) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, path, 0, KEY_READ | wow, &key) != ERROR_SUCCESS) return;
    wchar_t name[kMaxName];
    FILETIME written{};
    for (DWORD i = 0;; ++i) {
        DWORD length = kMaxName;
        const auto status = RegEnumKeyExW(key, i, name, &length, nullptr, nullptr, nullptr, &written);
        if (status == ERROR_NO_MORE_ITEMS) break;
        if (status != ERROR_SUCCESS) continue;
        ULARGE_INTEGER value{};
        value.LowPart = written.dwLowDateTime; value.HighPart = written.dwHighDateTime;
        fn(QString::fromWCharArray(name, static_cast<int>(length)), static_cast<qint64>(value.QuadPart / kFileTimeToMs) - kEpochDiffMs);
    }
    RegCloseKey(key);
}

QString readString(HKEY key, const wchar_t* value) {
    wchar_t buffer[kMaxValueChars];
    DWORD size = sizeof(buffer) - sizeof(wchar_t), type = 0;
    if (RegQueryValueExW(key, value, nullptr, &type, reinterpret_cast<LPBYTE>(buffer), &size) != ERROR_SUCCESS) return {};
    if (type != REG_SZ && type != REG_EXPAND_SZ) return {};
    buffer[size / sizeof(wchar_t)] = L'\0';
    auto text = QString::fromWCharArray(buffer);
    if (type == REG_EXPAND_SZ) {
        wchar_t expanded[kMaxValueChars];
        const auto n = ExpandEnvironmentStringsW(buffer, expanded, kMaxValueChars);
        if (n > 0 && n <= kMaxValueChars) text = QString::fromWCharArray(expanded);
    }
    return text;
}

DWORD readDword(HKEY key, const wchar_t* value) {
    DWORD data = 0, size = sizeof(data), type = 0;
    if (RegQueryValueExW(key, value, nullptr, &type, reinterpret_cast<LPBYTE>(&data), &size) != ERROR_SUCCESS || type != REG_DWORD) return 0;
    return data;
}

std::string utf8(const QString& text) { return text.toStdString(); }

} // namespace

std::vector<leftovers::InstalledApp> readUninstallEntries() {
    std::vector<leftovers::InstalledApp> apps;
    const View views[] = {{HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY, "HKLM 64-bit"}, {HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY, "HKLM 32-bit"},
                          {HKEY_CURRENT_USER, 0, "HKCU"}};
    const auto path = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
    for (const auto& view : views) {
        forEachSubkey(view.root, view.wow, path, [&](const QString& name, qint64) {
            HKEY key = nullptr;
            const auto full = QString::fromWCharArray(path) + u'\\' + name;
            if (RegOpenKeyExW(view.root, reinterpret_cast<LPCWSTR>(full.utf16()), 0, KEY_READ | view.wow, &key) != ERROR_SUCCESS) return;
            leftovers::InstalledApp app;
            app.key = utf8(name);
            app.registry_path = utf8(QString::fromLatin1(view.root == HKEY_CURRENT_USER ? "HKCU\\SOFTWARE\\" : view.wow == KEY_WOW64_32KEY ? "HKLM\\SOFTWARE\\WOW6432Node\\" : "HKLM\\SOFTWARE\\") +
                                     QStringLiteral("Microsoft\\Windows\\CurrentVersion\\Uninstall\\") + name);
            app.name = utf8(readString(key, L"DisplayName"));
            app.publisher = utf8(readString(key, L"Publisher"));
            app.install_location = utf8(readString(key, L"InstallLocation"));
            auto uninstall = readString(key, L"UninstallString");
            if (uninstall.isEmpty()) uninstall = readString(key, L"QuietUninstallString");
            app.uninstall_target = leftovers::command_target(utf8(uninstall));
            // MSI uninstall strings run msiexec; the product code decides whether the app exists.
            app.system_component = readDword(key, L"SystemComponent") == 1 || !readString(key, L"ParentKeyName").isEmpty();
            RegCloseKey(key);
            apps.push_back(std::move(app));
        });
    }
    return apps;
}

std::vector<RegistryKeyInfo> readVendorKeys() {
    std::vector<RegistryKeyInfo> keys;
    const auto add = [&keys](HKEY root, REGSAM wow, const wchar_t* path, const char* label) {
        forEachSubkey(root, wow, path, [&](const QString& name, qint64 written) {
            keys.push_back({QString::fromLatin1(label), name, written});
        });
    };
    add(HKEY_CURRENT_USER, 0, L"SOFTWARE", "HKCU\\SOFTWARE");
    add(HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY, L"SOFTWARE", "HKLM\\SOFTWARE (64-bit view)");
    add(HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY, L"SOFTWARE", "HKLM\\SOFTWARE (32-bit view)");
    return keys;
}

std::vector<RunEntryInfo> readRunEntries() {
    std::vector<RunEntryInfo> entries;
    struct Place { HKEY root; REGSAM wow; const wchar_t* path; const char* label; };
    const Place places[] = {
        {HKEY_CURRENT_USER, 0, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run", "HKCU Run"},
        {HKEY_CURRENT_USER, 0, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\RunOnce", "HKCU RunOnce"},
        {HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run", "HKLM Run (64-bit view)"},
        {HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run", "HKLM Run (32-bit view)"},
        {HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\RunOnce", "HKLM RunOnce (64-bit view)"}};
    for (const auto& place : places) {
        HKEY key = nullptr;
        if (RegOpenKeyExW(place.root, place.path, 0, KEY_READ | place.wow, &key) != ERROR_SUCCESS) continue;
        for (DWORD i = 0;; ++i) {
            wchar_t name[kMaxName];
            wchar_t data[kMaxValueChars];
            DWORD nameLength = kMaxName, dataSize = sizeof(data) - sizeof(wchar_t), type = 0;
            const auto status = RegEnumValueW(key, i, name, &nameLength, nullptr, &type, reinterpret_cast<LPBYTE>(data), &dataSize);
            if (status == ERROR_NO_MORE_ITEMS) break;
            if (status != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) continue;
            data[dataSize / sizeof(wchar_t)] = L'\0';
            wchar_t expanded[kMaxValueChars];
            const auto n = ExpandEnvironmentStringsW(data, expanded, kMaxValueChars);
            const auto command = (n > 0 && n <= kMaxValueChars) ? QString::fromWCharArray(expanded) : QString::fromWCharArray(data);
            entries.push_back({QString::fromLatin1(place.label), QString::fromWCharArray(name, static_cast<int>(nameLength)), command});
        }
        RegCloseKey(key);
    }
    return entries;
}

QStringList readServiceTargets() {
    QStringList targets;
    forEachSubkey(HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY, L"SYSTEM\\CurrentControlSet\\Services", [&](const QString& name, qint64) {
        HKEY key = nullptr;
        const auto full = QStringLiteral("SYSTEM\\CurrentControlSet\\Services\\") + name;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, reinterpret_cast<LPCWSTR>(full.utf16()), 0, KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) return;
        const auto image = readString(key, L"ImagePath");
        RegCloseKey(key);
        if (!image.isEmpty()) targets << QString::fromStdString(leftovers::command_target(image.toStdString()));
    });
    return targets;
}

QStringList runningProcessPaths() {
    QStringList paths;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return paths;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry)) {
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
        if (!process) continue;
        wchar_t image[MAX_PATH * 4];
        DWORD size = static_cast<DWORD>(std::size(image));
        if (QueryFullProcessImageNameW(process, 0, image, &size)) paths << QString::fromWCharArray(image, static_cast<int>(size));
        CloseHandle(process);
    }
    CloseHandle(snapshot);
    paths.removeDuplicates();
    return paths;
}
std::vector<leftovers::InstalledApp> readStorePackages() {
    std::vector<leftovers::InstalledApp> apps;
    const auto root = L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppModel\\Repository\\Packages";
    forEachSubkey(HKEY_CURRENT_USER, 0, root, [&](const QString& name, qint64) {
        HKEY key = nullptr;
        const auto full = QString::fromWCharArray(root) + u'\\' + name;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, reinterpret_cast<LPCWSTR>(full.utf16()), 0, KEY_READ, &key) != ERROR_SUCCESS) return;
        const auto display = readString(key, L"DisplayName");
        const auto folder = QDir::fromNativeSeparators(readString(key, L"PackageRootFolder"));
        RegCloseKey(key);
        for (auto& app : leftovers::store_package_apps(utf8(name), utf8(display), utf8(folder))) apps.push_back(std::move(app));
    });
    return apps;
}

#else
std::vector<leftovers::InstalledApp> readStorePackages() { return {}; }
std::vector<leftovers::InstalledApp> readUninstallEntries() { return {}; }
std::vector<RegistryKeyInfo> readVendorKeys() { return {}; }
std::vector<RunEntryInfo> readRunEntries() { return {}; }
QStringList readServiceTargets() { return {}; }
QStringList runningProcessPaths() { return {}; }
#endif

std::vector<leftovers::InstalledApp> detectProgramFolders(const QStringList& programsFolders, const QStringList& searchRoots) {
    std::vector<leftovers::InstalledApp> apps;
    const auto add = [&apps](const QFileInfo& folder) {
        leftovers::InstalledApp app;
        app.name = folder.fileName().toStdString();
        app.install_location = QDir::fromNativeSeparators(folder.absoluteFilePath()).toStdString();
        app.key = "folder:" + app.install_location;
        apps.push_back(std::move(app));
    };
    const auto folders = [](const QString& parent) {
        return QDir(parent).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::NoSymLinks);
    };
    for (const auto& parent : programsFolders)
        for (const auto& folder : folders(parent)) add(folder);
    for (const auto& root : searchRoots) {
        for (const auto& folder : folders(root)) {
            const auto files = QDir(folder.absoluteFilePath()).entryList(QDir::Files | QDir::Hidden);
            if (std::any_of(files.begin(), files.end(), [](const QString& name) { return leftovers::is_uninstaller_name(name.toStdString()); }))
                add(folder);
        }
    }
    return apps;
}

std::vector<leftovers::InstalledApp> readProgramFolders() {
    QStringList programs, roots;
    if (const auto local = qEnvironmentVariable("LOCALAPPDATA"); !local.isEmpty()) programs << QDir::fromNativeSeparators(local) + QStringLiteral("/Programs");
    for (const auto& drive : QDir::drives()) {
#ifdef Q_OS_WIN
        if (GetDriveTypeW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(drive.absoluteFilePath()).utf16())) != DRIVE_FIXED) continue;
#endif
        roots << drive.absoluteFilePath();
    }
    return detectProgramFolders(programs, roots);
}

QStringList pathDirectories() {
    QStringList dirs;
    for (const auto& entry : qEnvironmentVariable("PATH").split(QDir::listSeparator(), Qt::SkipEmptyParts)) {
        auto path = entry.trimmed();
        if (path.size() >= 2 && path.startsWith(u'"') && path.endsWith(u'"')) path = path.mid(1, path.size() - 2);
        path = QDir::cleanPath(QDir::fromNativeSeparators(path));
        if (QDir::isAbsolutePath(path) && !dirs.contains(path, Qt::CaseInsensitive)) dirs << path;
    }
    return dirs;
}

} // namespace zeroday
