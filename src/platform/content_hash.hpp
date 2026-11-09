#pragma once
#include <QString>
#include <atomic>
#include <cstdint>

namespace zeroday {

// Bytes read from each end of a file for the quick duplicate check.
constexpr std::uint64_t kEdgeBytes = 64 * 1024;

struct ContentHash {
    enum class State { complete, failed, changed, cancelled };
    State state = State::failed;
    QString sha256;  // lower-case hex
    QString reason;
};

// Reads a regular local file through one handle that never follows a reparse
// point. `edgesOnly`: hash only the first and last kEdgeBytes (a quick filter,
// never a duplicate verdict). Fails as "changed" when the size, last-write time
// or (when `expectedFileId` is not 0) the file ID differs from what was listed.
ContentHash hashContent(const QString& path, std::uint64_t expectedSize, std::uint64_t expectedFileId, bool edgesOnly,
                        const std::atomic_bool& cancel);

} // namespace zeroday
