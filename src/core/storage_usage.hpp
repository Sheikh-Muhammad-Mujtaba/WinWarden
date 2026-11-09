#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Storage usage analysis (PLAN.md §19). Portable aggregation only: callers
// enumerate metadata (never file contents) and feed it in; nothing here touches
// the file system. Memory is bounded by the number of folders plus fixed-size
// "largest" lists, not by the number of files.
namespace zeroday::storage {

enum class Category { videos, images, audio, archives, installers, disk_images, documents, code, executables, system, other };
constexpr std::size_t kCategoryCount = 11;

enum class Bucket { tiny, small, medium, large, huge };
constexpr std::size_t kBucketCount = 5;

[[nodiscard]] std::string_view category_name(Category category);
[[nodiscard]] std::string_view category_label(Category category);
[[nodiscard]] std::string_view bucket_label(Bucket bucket);
// Lower-case extension including the dot (".mp4"), or empty.
[[nodiscard]] std::string extension_of(std::string_view file_name);
// Categories come from extensions only. `in_downloads`: the file sits under a
// Downloads folder (installers); `system_location`: under Windows system folders.
[[nodiscard]] Category categorize(std::string_view file_name, bool in_downloads, bool system_location);
[[nodiscard]] Bucket bucket_for(std::uint64_t logical_bytes);

constexpr std::uint32_t kNoFolder = 0xFFFFFFFFu;

struct Totals {
    std::uint64_t files{0};
    std::uint64_t logical_bytes{0};
    std::uint64_t on_disk_bytes{0};
};

struct FileEntry {
    std::string path;
    std::uint64_t logical_bytes{0};
    std::uint64_t on_disk_bytes{0};
    std::int64_t modified_unix{0};  // seconds since 1970-01-01 UTC
    Category category{Category::other};
    bool placeholder{false};  // cloud file whose content is not on this disk
};

struct Folder {
    std::uint32_t parent{kNoFolder};
    std::string name;  // the root folder holds its full path
    Totals total;      // this folder and everything below it (after finish())
    std::uint64_t direct_files{0};
    std::uint64_t direct_small_files{0};  // tiny and small buckets, this folder only
    std::uint32_t depth{0};
};

struct Problem {
    std::string path;
    std::string reason;
};

struct Summary {
    Totals total;
    std::array<Totals, kCategoryCount> categories{};
    std::array<Totals, kBucketCount> buckets{};
    std::uint64_t folders{0};
    std::uint64_t hard_link_duplicates{0};  // extra names of files already counted
    std::uint64_t placeholders{0};
    std::uint64_t placeholder_logical_bytes{0};
    std::uint64_t links_skipped{0};  // junctions, symlinks and other reparse points not followed
    std::uint64_t unreadable_folders{0};
    bool cancelled{false};
    [[nodiscard]] bool complete() const { return !cancelled && unreadable_folders == 0; }
};

// Tracks file IDs to count hard-linked files once. Open addressing over a flat
// array: about 16 bytes per distinct file.
class IdSet {
public:
    // Returns false when `id` was already present. Id 0 is never stored (unknown).
    bool insert(std::uint64_t id);
    [[nodiscard]] std::size_t size() const { return size_; }
private:
    void grow();
    std::vector<std::uint64_t> slots_;
    std::size_t size_{0};
};

class Analyzer {
public:
    explicit Analyzer(std::string root, char separator = '\\', std::size_t top_files = 500, std::size_t per_group = 200);

    [[nodiscard]] std::uint32_t root() const { return 0; }
    // Folders must be added after their parent (depth-first or breadth-first order).
    std::uint32_t add_folder(std::uint32_t parent, std::string_view name);
    // `file_id` 0 disables hard-link de-duplication for this file.
    void add_file(std::uint32_t folder, std::string_view name, std::uint64_t logical_bytes, std::uint64_t on_disk_bytes,
                  std::int64_t modified_unix, Category category, std::uint64_t file_id = 0, bool placeholder = false);
    void add_unreadable(std::uint32_t folder, std::string_view reason);
    void add_skipped_link() { ++summary_.links_skipped; }
    void set_cancelled() { summary_.cancelled = true; }
    // Adds each folder's totals to its ancestors. Call once, after the walk.
    void finish();

    [[nodiscard]] const Summary& summary() const { return summary_; }
    [[nodiscard]] std::string path_of(std::uint32_t folder) const;
    [[nodiscard]] const Folder& folder(std::uint32_t index) const { return folders_.at(index); }
    [[nodiscard]] std::size_t folder_count() const { return folders_.size(); }
    // Largest first. `category`/`bucket` lists hold the largest `per_group` files of that group.
    [[nodiscard]] std::vector<FileEntry> largest_files() const;
    [[nodiscard]] std::vector<FileEntry> largest_in(Category category) const;
    [[nodiscard]] std::vector<FileEntry> largest_in(Bucket bucket) const;
    // Direct sub-folders of `parent`, largest first (by logical size).
    [[nodiscard]] std::vector<std::uint32_t> children(std::uint32_t parent) const;
    // All folders, largest first, limited to `limit`; the root is excluded.
    [[nodiscard]] std::vector<std::uint32_t> largest_folders(std::size_t limit) const;
    [[nodiscard]] std::vector<std::uint32_t> most_small_files(std::size_t limit) const;
    [[nodiscard]] const std::vector<Problem>& problems() const { return problems_; }

private:
    struct Heap {
        std::size_t limit{0};
        std::vector<FileEntry> items;  // min-heap on logical size
        [[nodiscard]] bool wants(std::uint64_t size) const;
        void push(FileEntry entry);
        [[nodiscard]] std::vector<FileEntry> sorted() const;
    };
    std::vector<Folder> folders_;
    std::vector<Problem> problems_;
    Summary summary_;
    IdSet ids_;
    Heap top_;
    std::array<Heap, kCategoryCount> by_category_;
    std::array<Heap, kBucketCount> by_bucket_;
    char separator_;
    bool finished_{false};
};

} // namespace zeroday::storage
