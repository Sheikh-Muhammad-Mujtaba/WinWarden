#include "platform/file_probe.hpp"
#include "platform/local_paths.hpp"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDateTime>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <wintrust.h>
#include <softpub.h>
#endif
namespace zeroday {
QVariantMap probeLocalFile(const QString& path, std::atomic_bool& cancel, quint64 limit, bool signature, QByteArray* content) {
    if (content) content->clear();
    QByteArray captured;
    QVariantMap result{{"path", path}};
    const auto problem = localPathProblem(path);
    if (!problem.isEmpty()) { result["problem"] = problem; return result; }
    const QFileInfo before(path);
    if (!before.isFile() || static_cast<quint64>(before.size()) > limit) { result["problem"] = "Not an eligible file or exceeds collector byte limit"; return result; }
    QCryptographicHash digest(QCryptographicHash::Sha256); quint64 total = 0;
    QByteArray buffer(1024 * 1024, '\0');
#ifdef Q_OS_WIN
    const auto native = QDir::toNativeSeparators(path);
    struct Handle { HANDLE value; ~Handle() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); } };
    Handle file{CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr)};
    if (file.value == INVALID_HANDLE_VALUE) { result["problem"] = QString("Read handle unavailable: %1").arg(GetLastError()); return result; }
    BY_HANDLE_FILE_INFORMATION initial{}, final{};
    wchar_t finalName[32768]{};
    const auto length = GetFinalPathNameByHandleW(file.value, finalName, 32768, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    auto resolved = QString::fromWCharArray(finalName, length < 32768 ? length : 0);
    if (resolved.startsWith("\\\\?\\")) resolved.remove(0, 4);
    if (!length || length >= 32768 || QDir::fromNativeSeparators(resolved).compare(QFileInfo(path).absoluteFilePath(), Qt::CaseInsensitive) != 0 ||
        !GetFileInformationByHandle(file.value, &initial) || (initial.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))) {
        result["problem"] = "Opened file path or type could not be verified"; return result;
    }
    for (;;) {
        if (cancel) { result["problem"] = "Cancelled during hash"; return result; }
        DWORD count = 0;
        if (!ReadFile(file.value, buffer.data(), buffer.size(), &count, nullptr)) { result["problem"] = "Read failed"; return result; }
        if (!count) break;
        total += count; result["bytesRead"] = QVariant::fromValue(total);
        if (total > limit) { result["problem"] = "Collector byte limit exceeded"; return result; }
        digest.addData(QByteArrayView(buffer.constData(), count));
        if (content) captured.append(buffer.constData(), count);
    }
    if (!GetFileInformationByHandle(file.value, &final) || initial.nFileSizeHigh != final.nFileSizeHigh ||
        initial.nFileSizeLow != final.nFileSizeLow || CompareFileTime(&initial.ftLastWriteTime, &final.ftLastWriteTime) ||
        total != ((static_cast<quint64>(initial.nFileSizeHigh) << 32) | initial.nFileSizeLow)) {
        result["problem"] = "File changed during read"; return result;
    }
    result["identity"] = QString("win:%1:%2:%3").arg(initial.dwVolumeSerialNumber).arg(initial.nFileIndexHigh).arg(initial.nFileIndexLow);
    if (signature && !cancel) {
        WINTRUST_FILE_INFO info{}; info.cbStruct = sizeof(info); info.pcwszFilePath = reinterpret_cast<LPCWSTR>(native.utf16()); info.hFile = file.value;
        WINTRUST_DATA trust{}; trust.cbStruct = sizeof(trust); trust.dwUIChoice = WTD_UI_NONE; trust.fdwRevocationChecks = WTD_REVOKE_NONE;
        trust.dwUnionChoice = WTD_CHOICE_FILE; trust.pFile = &info; trust.dwStateAction = WTD_STATEACTION_VERIFY;
        trust.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL | WTD_REVOCATION_CHECK_NONE;
        GUID policy = WINTRUST_ACTION_GENERIC_VERIFY_V2;
        const auto status = WinVerifyTrust(nullptr, &policy, &trust);
        trust.dwStateAction = WTD_STATEACTION_CLOSE; WinVerifyTrust(nullptr, &policy, &trust);
        result["signature"] = status == ERROR_SUCCESS ? "Trusted by local WinTrust policy; online revocation not checked" :
            QString("Unsigned/untrusted/unavailable under offline policy (0x%1); not a malware verdict").arg(static_cast<quint32>(status), 8, 16, QChar('0'));
    }
#else
    const auto identity = fileIdentity(path);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) { result["problem"] = file.errorString(); return result; }
    while (!file.atEnd()) {
        if (cancel) { result["problem"] = "Cancelled"; return result; }
        const auto bytes = file.read(buffer.size()); total += bytes.size();
        if (total > limit || file.error() != QFileDevice::NoError) { result["problem"] = "Read failed or byte limit"; return result; }
        digest.addData(bytes);
        if (content) captured.append(bytes);
    }
    const QFileInfo after(path);
    if (fileIdentity(path) != identity || after.size() != before.size() || before.lastModified() != after.lastModified()) { result["problem"] = "File changed"; return result; }
    result["identity"] = identity; result["signature"] = "Unsupported on this platform"; Q_UNUSED(signature);
#endif
    result["sha256"] = QString::fromLatin1(digest.result().toHex()); result["size"] = QVariant::fromValue(total);
    if (content) *content = std::move(captured);
    return result;
}
}
