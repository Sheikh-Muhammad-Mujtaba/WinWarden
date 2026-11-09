#pragma once
#include "core/storage_usage.hpp"
#include <QString>
#include <atomic>
#include <functional>

namespace zeroday {

// Called about every quarter second with the running summary and current folder.
using StorageProgress = std::function<void(const storage::Summary&, const QString& folder)>;

// Walks `root` reading directory metadata only (names, sizes, allocation, times,
// file IDs). File contents are never opened. Junctions, symbolic links, mount
// points and cloud folders that would download their listing are not followed;
// cloud placeholder files are counted with their on-disk size and not downloaded.
void walkStorage(const QString& root, storage::Analyzer& analyzer, const std::atomic_bool& cancel,
                 const StorageProgress& progress = {});

} // namespace zeroday
