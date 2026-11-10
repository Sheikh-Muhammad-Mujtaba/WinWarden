#include "platform/bounded_read.hpp"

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
BoundedRead fail(BoundedRead::State state, const QString& reason) { return {state, {}, reason}; }
}

#ifdef Q_OS_WIN
BoundedRead readBounded(const QString& path, std::uint64_t expectedSize, std::uint64_t maxBytes) {
    const auto native = QDir::toNativeSeparators(path).toStdWString();
    struct Handle {
        HANDLE value = INVALID_HANDLE_VALUE;
        ~Handle() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    } handle;
    handle.value = CreateFileW(native.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                               OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (handle.value == INVALID_HANDLE_VALUE)
        return fail(BoundedRead::State::unreadable, QStringLiteral("Cannot open (Windows error %1)").arg(GetLastError()));
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(handle.value, &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)))
        return fail(BoundedRead::State::not_regular, QStringLiteral("Not a regular file"));
    const auto size = (static_cast<std::uint64_t>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
    if (size != expectedSize) return fail(BoundedRead::State::changed, QStringLiteral("Changed since it was listed"));
    if (size > maxBytes) return fail(BoundedRead::State::too_large, QStringLiteral("Larger than the read limit"));
    BoundedRead result;
    result.data.resize(static_cast<qsizetype>(size));
    std::uint64_t done = 0;
    while (done < size) {
        DWORD read = 0;
        const auto want = static_cast<DWORD>(std::min<std::uint64_t>(size - done, 1U << 20));
        if (!ReadFile(handle.value, result.data.data() + done, want, &read, nullptr) || read == 0)
            return fail(BoundedRead::State::unreadable, QStringLiteral("Read failed (Windows error %1)").arg(GetLastError()));
        done += read;
    }
    result.state = BoundedRead::State::ok;
    return result;
}
#else
BoundedRead readBounded(const QString& path, std::uint64_t expectedSize, std::uint64_t maxBytes) {
    const QFileInfo info(path);
    if (info.isSymLink() || !info.isFile()) return fail(BoundedRead::State::not_regular, QStringLiteral("Not a regular file"));
    if (static_cast<std::uint64_t>(info.size()) != expectedSize) return fail(BoundedRead::State::changed, QStringLiteral("Changed since it was listed"));
    if (expectedSize > maxBytes) return fail(BoundedRead::State::too_large, QStringLiteral("Larger than the read limit"));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return fail(BoundedRead::State::unreadable, file.errorString());
    BoundedRead result;
    result.data = file.readAll();
    result.state = BoundedRead::State::ok;
    return result;
}
#endif

} // namespace zeroday
