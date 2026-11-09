#include "platform/content_hash.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <algorithm>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

namespace zeroday {
namespace {
constexpr qsizetype kChunkBytes = 1024 * 1024;

ContentHash fail(ContentHash::State state, const QString& reason) { return {state, {}, reason}; }
} // namespace

#ifdef Q_OS_WIN
ContentHash hashContent(const QString& path, std::uint64_t expectedSize, std::uint64_t expectedFileId, bool edgesOnly,
                        const std::atomic_bool& cancel) {
    const auto native = QDir::toNativeSeparators(path).toStdWString();
    struct Handle {
        HANDLE value = INVALID_HANDLE_VALUE;
        ~Handle() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    } handle;
    handle.value = CreateFileW(native.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                               FILE_FLAG_OPEN_REPARSE_POINT | (edgesOnly ? FILE_FLAG_RANDOM_ACCESS : FILE_FLAG_SEQUENTIAL_SCAN), nullptr);
    if (handle.value == INVALID_HANDLE_VALUE)
        return fail(ContentHash::State::failed, QStringLiteral("Cannot open (Windows error %1)").arg(GetLastError()));
    BY_HANDLE_FILE_INFORMATION before{}, after{};
    if (!GetFileInformationByHandle(handle.value, &before) ||
        (before.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)))
        return fail(ContentHash::State::failed, QStringLiteral("Not a regular file"));
    const auto size = (static_cast<std::uint64_t>(before.nFileSizeHigh) << 32) | before.nFileSizeLow;
    const auto id = (static_cast<std::uint64_t>(before.nFileIndexHigh) << 32) | before.nFileIndexLow;
    if (size != expectedSize || (expectedFileId && id != expectedFileId))
        return fail(ContentHash::State::changed, QStringLiteral("Changed since it was listed"));
    QCryptographicHash hasher(QCryptographicHash::Sha256);
    QByteArray buffer(kChunkBytes, '\0');
    const auto readRange = [&](std::uint64_t offset, std::uint64_t length) -> bool {
        LARGE_INTEGER position{};
        position.QuadPart = static_cast<LONGLONG>(offset);
        if (!SetFilePointerEx(handle.value, position, nullptr, FILE_BEGIN)) return false;
        while (length > 0) {
            if (cancel) return false;
            const auto want = static_cast<DWORD>(std::min<std::uint64_t>(length, static_cast<std::uint64_t>(buffer.size())));
            DWORD read = 0;
            if (!ReadFile(handle.value, buffer.data(), want, &read, nullptr) || read == 0) return false;
            hasher.addData(QByteArrayView(buffer.constData(), read));
            length -= read;
        }
        return true;
    };
    bool ok = true;
    if (edgesOnly && size > 2 * kEdgeBytes) ok = readRange(0, kEdgeBytes) && readRange(size - kEdgeBytes, kEdgeBytes);
    else ok = readRange(0, size);
    if (cancel) return fail(ContentHash::State::cancelled, QStringLiteral("Cancelled"));
    if (!ok) return fail(ContentHash::State::failed, QStringLiteral("Read failed (Windows error %1)").arg(GetLastError()));
    if (!GetFileInformationByHandle(handle.value, &after) || before.nFileSizeHigh != after.nFileSizeHigh ||
        before.nFileSizeLow != after.nFileSizeLow || CompareFileTime(&before.ftLastWriteTime, &after.ftLastWriteTime) != 0)
        return fail(ContentHash::State::changed, QStringLiteral("Changed while it was read"));
    return {ContentHash::State::complete, QString::fromLatin1(hasher.result().toHex()), {}};
}
#else
ContentHash hashContent(const QString& path, std::uint64_t expectedSize, std::uint64_t, bool edgesOnly,
                        const std::atomic_bool& cancel) {
    QFile file(path);
    if (QFileInfo(path).isSymLink() || !file.open(QIODevice::ReadOnly)) return fail(ContentHash::State::failed, file.errorString());
    if (static_cast<std::uint64_t>(file.size()) != expectedSize) return fail(ContentHash::State::changed, QStringLiteral("Changed since it was listed"));
    const auto modified = QFileInfo(path).lastModified();
    QCryptographicHash hasher(QCryptographicHash::Sha256);
    const auto readRange = [&](qint64 offset, qint64 length) {
        if (!file.seek(offset)) return false;
        while (length > 0 && !cancel) {
            const auto chunk = file.read(std::min<qint64>(length, kChunkBytes));
            if (chunk.isEmpty()) return false;
            hasher.addData(chunk);
            length -= chunk.size();
        }
        return length == 0;
    };
    const auto size = static_cast<qint64>(expectedSize);
    const qint64 edge = static_cast<qint64>(kEdgeBytes);
    const bool ok = edgesOnly && size > 2 * edge ? readRange(0, edge) && readRange(size - edge, edge) : readRange(0, size);
    if (cancel) return fail(ContentHash::State::cancelled, QStringLiteral("Cancelled"));
    if (!ok) return fail(ContentHash::State::failed, file.errorString());
    if (QFileInfo(path).lastModified() != modified) return fail(ContentHash::State::changed, QStringLiteral("Changed while it was read"));
    return {ContentHash::State::complete, QString::fromLatin1(hasher.result().toHex()), {}};
}
#endif

} // namespace zeroday
