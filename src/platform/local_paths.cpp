#include "platform/local_paths.hpp"
#include <QDir>
#include <QFileInfo>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif
namespace zeroday {
QString localPathProblem(const QString& input) {
    const auto path = QDir::fromNativeSeparators(input);
    if (!QDir::isAbsolutePath(path) || path.startsWith("//") || path.contains(u'\0')) return "Only absolute local paths are supported";
#ifdef Q_OS_WIN
    if (path.size() < 3 || path[1] != u':' || path[2] != u'/' || path.mid(2).contains(u':')) return "Device paths and alternate streams are not supported";
    const auto volume = QDir::toNativeSeparators(path.left(3));
    const auto type = GetDriveTypeW(reinterpret_cast<LPCWSTR>(volume.utf16()));
    if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE && type != DRIVE_RAMDISK && type != DRIVE_CDROM) return "Network or unavailable drive is outside local scan scope";
    QString current = path.left(3);
    const auto parts = path.mid(3).split(u'/', Qt::SkipEmptyParts);
    for (const auto& part : parts) {
        if (part == ".." || part == ".") return "Path must be normalized";
        current = QDir(current).filePath(part);
        const auto native = QDir::toNativeSeparators(current);
        const DWORD attrs = GetFileAttributesW(reinterpret_cast<LPCWSTR>(native.utf16()));
        if (attrs == INVALID_FILE_ATTRIBUTES) return QString("Path unavailable (Windows error %1)").arg(GetLastError());
        if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) return "Reparse point, junction, cloud placeholder, or symlink excluded";
        if (attrs & (FILE_ATTRIBUTE_OFFLINE | 0x40000 | 0x400000)) return "Offline/cloud-recall path excluded";
    }
#else
    QString current = "/";
    for (const auto& part : path.split(u'/', Qt::SkipEmptyParts)) {
        current = QDir(current).filePath(part);
        if (QFileInfo(current).isSymLink()) return "Symbolic link excluded";
    }
    if (!QFileInfo::exists(path)) return "Path unavailable";
#endif
    return {};
}
QString fileIdentity(const QString& path) {
#ifdef Q_OS_WIN
    const auto native = QDir::toNativeSeparators(path);
    const auto handle = CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return {};
    BY_HANDLE_FILE_INFORMATION info{};
    const bool ok = GetFileInformationByHandle(handle, &info);
    CloseHandle(handle);
    if (!ok || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) return {};
    return QString("win:%1:%2:%3").arg(info.dwVolumeSerialNumber).arg(info.nFileIndexHigh).arg(info.nFileIndexLow);
#else
    return "path:" + QFileInfo(path).canonicalFilePath();
#endif
}
}
