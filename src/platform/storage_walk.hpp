#pragma once
#include "core/protected_locations.hpp"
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
// Folders in `exclusions` (Windows, installed programs, system data) and Windows' own
// files at a drive root are never entered or listed; they are counted as skipped.
void walkStorage(const QString& root, storage::Analyzer& analyzer, const std::atomic_bool& cancel,
                 const StorageProgress& progress = {}, const protect::Exclusions& exclusions = {});

} // namespace zeroday
