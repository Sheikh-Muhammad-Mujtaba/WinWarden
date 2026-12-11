#include "core/storage_usage.hpp"

#include <algorithm>
#include <utility>

namespace zeroday::storage {
namespace {

constexpr std::uint64_t kKiB = 1024;
constexpr std::uint64_t kMiB = kKiB * 1024;
constexpr std::uint64_t kGiB = kMiB * 1024;
constexpr std::uint64_t kMediumLimit = 100 * kMiB;
constexpr std::size_t kInitialSlots = 1024;
constexpr std::size_t kMaxProblems = 1000;
constexpr std::size_t kMaxSkipped = 1000;

struct CategoryInfo {
    Category category;
    std::string_view name;
    std::string_view label;
    std::string_view extensions;  // space-separated, each with a leading dot
};

constexpr std::array<CategoryInfo, kCategoryCount> kCategories{{
    {Category::videos, "videos", "Videos", ".mp4 .mkv .avi .mov .wmv .webm .flv .m4v .mpg .mpeg .3gp .m2ts .vob"},
    {Category::images, "images", "Images",
     ".jpg .jpeg .png .gif .bmp .tif .tiff .webp .heic .heif .raw .cr2 .nef .arw .dng .psd .svg .ico .avif"},
    {Category::audio, "audio", "Audio", ".mp3 .wav .flac .aac .ogg .m4a .wma .opus .aiff .mid"},
    {Category::archives, "archives", "Archives", ".zip .rar .7z .tar .gz .tgz .bz2 .xz .zst .cab .lz .lzma"},
    {Category::installers, "installers", "Installers", ".msi .msix .msixbundle .appx .appxbundle .msp"},
    {Category::disk_images, "disk_images", "Disk images", ".iso .img .vhd .vhdx .vmdk .vdi .qcow2 .wim .esd"},
    {Category::documents, "documents", "Documents",
     ".pdf .doc .docx .xls .xlsx .ppt .pptx .odt .ods .odp .txt .rtf .md .csv .epub .one .pst .ost"},
    {Category::code, "code", "Code and project files",
     ".c .h .cpp .hpp .cc .cxx .cs .java .kt .py .pyc .js .jsx .mjs .cjs .ts .tsx .go .rs .rb .php .swift .json .xml "
     ".yml .yaml .toml .sql .sh .ps1 .bat .cmd .html .htm .css .scss .vue .ipynb .lock .map .gradle"},
    {Category::executables, "executables", "Programs and libraries",
     ".exe .dll .sys .ocx .drv .so .dylib .com .scr .cpl .efi .pdb .lib .obj .node .jar"},
    {Category::cache, "cache", "Caches and temporary files", ".tmp .temp .dmp .crdownload .partial .cache"},
    {Category::logs, "logs", "Logs", ".log .etl .evtx"},
    {Category::system, "system", "System", ""},
    {Category::other, "other", "Other", ""},
}};

bool listed(std::string_view list, std::string_view extension) {
    if (extension.empty()) return false;
    for (std::size_t at = list.find(extension); at != std::string_view::npos; at = list.find(extension, at + 1)) {
        const auto end = at + extension.size();
        if ((at == 0 || list[at - 1] == ' ') && (end == list.size() || list[end] == ' ')) return true;
    }
    return false;
}

std::string lower(std::string_view text) {
    std::string out(text);
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

bool less_size(const FileEntry& a, const FileEntry& b) { return a.logical_bytes > b.logical_bytes; }  // min-heap

std::uint64_t mix(std::uint64_t value) {
    value ^= value >> 33;
    value *= 0xff51afd7ed558ccdULL;
    value ^= value >> 33;
    value *= 0xc4ceb9fe1a85ec53ULL;
    return value ^ (value >> 33);
}

} // namespace

std::string_view category_name(Category category) { return kCategories.at(static_cast<std::size_t>(category)).name; }
std::string_view category_label(Category category) { return kCategories.at(static_cast<std::size_t>(category)).label; }

std::string_view bucket_label(Bucket bucket) {
    switch (bucket) {
    case Bucket::tiny: return "Tiny (under 1 KiB)";
    case Bucket::small: return "Small (1 KiB to 1 MiB)";
    case Bucket::medium: return "Medium (1 to 100 MiB)";
    case Bucket::large: return "Large (100 MiB to 1 GiB)";
    case Bucket::huge: return "Huge (over 1 GiB)";
    }
    return "";
}

std::string extension_of(std::string_view file_name) {
    const auto dot = file_name.rfind('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 == file_name.size()) return {};
    return lower(file_name.substr(dot));
}

Category categorize(std::string_view file_name, bool in_downloads, bool system_location, bool cache_location) {
    const auto name = lower(file_name);
    if (system_location || name == "pagefile.sys" || name == "hiberfil.sys" || name == "swapfile.sys") return Category::system;
    const auto extension = extension_of(file_name);
    if (in_downloads && extension == ".exe") return Category::installers;
    // Programs and libraries keep their type even inside a cache folder: they are not "just cache".
    if (cache_location && !listed(kCategories[static_cast<std::size_t>(Category::executables)].extensions, extension))
        return Category::cache;
    for (const auto& info : kCategories)
        if (listed(info.extensions, extension)) return info.category;
    return Category::other;
}

Bucket bucket_for(std::uint64_t logical_bytes) {
    if (logical_bytes < kKiB) return Bucket::tiny;
    if (logical_bytes < kMiB) return Bucket::small;
    if (logical_bytes < kMediumLimit) return Bucket::medium;
    if (logical_bytes < kGiB) return Bucket::large;
    return Bucket::huge;
}

bool IdSet::insert(std::uint64_t id) {
    if (id == 0) return true;
    if ((size_ + 1) * 2 > slots_.size()) grow();
    const auto mask = slots_.size() - 1;
    for (auto slot = mix(id) & mask;; slot = (slot + 1) & mask) {
        if (slots_[slot] == id) return false;
        if (slots_[slot] == 0) { slots_[slot] = id; ++size_; return true; }
    }
}

void IdSet::grow() {
    std::vector<std::uint64_t> old = std::move(slots_);
    slots_.assign(old.empty() ? kInitialSlots : old.size() * 2, 0);
    size_ = 0;
    for (const auto id : old)
        if (id) insert(id);
}

bool Analyzer::Heap::wants(std::uint64_t size) const {
    return limit > 0 && (items.size() < limit || size > items.front().logical_bytes);
}

void Analyzer::Heap::push(FileEntry entry) {
    if (items.size() < limit) {
        items.push_back(std::move(entry));
        std::push_heap(items.begin(), items.end(), less_size);
        return;
    }
    std::pop_heap(items.begin(), items.end(), less_size);
    items.back() = std::move(entry);
    std::push_heap(items.begin(), items.end(), less_size);
}

std::vector<FileEntry> Analyzer::Heap::sorted() const {
    auto out = items;
    std::sort(out.begin(), out.end(), [](const FileEntry& a, const FileEntry& b) {
        return a.logical_bytes != b.logical_bytes ? a.logical_bytes > b.logical_bytes : a.path < b.path;
    });
    return out;
}

Analyzer::Analyzer(std::string root, char separator, std::size_t top_files, std::size_t per_group) : separator_(separator) {
    folders_.push_back({kNoFolder, std::move(root), {}, 0, 0, 0, 0});
    top_.limit = top_files;
    for (auto& heap : by_category_) heap.limit = per_group;
    for (auto& heap : by_bucket_) heap.limit = per_group;
}

std::uint32_t Analyzer::add_folder(std::uint32_t parent, std::string_view name) {
    const auto depth = folders_.at(parent).depth + 1;
    folders_.push_back({parent, std::string(name), {}, 0, 0, depth, 0});
    ++summary_.folders;
    return static_cast<std::uint32_t>(folders_.size() - 1);
}

void Analyzer::add_file(std::uint32_t folder, std::string_view name, std::uint64_t logical_bytes, std::uint64_t on_disk_bytes,
                        std::int64_t modified_unix, Category category, std::uint64_t file_id, bool placeholder) {
    if (!ids_.insert(file_id)) { ++summary_.hard_link_duplicates; return; }
    auto& owner = folders_.at(folder);
    owner.total.files += 1;
    owner.total.logical_bytes += logical_bytes;
    owner.total.on_disk_bytes += on_disk_bytes;
    owner.direct_files += 1;
    const auto bucket = bucket_for(logical_bytes);
    if (bucket == Bucket::tiny || bucket == Bucket::small) ++owner.direct_small_files;
    for (auto* totals : {&summary_.total, &summary_.categories[static_cast<std::size_t>(category)],
                         &summary_.buckets[static_cast<std::size_t>(bucket)]}) {
        totals->files += 1;
        totals->logical_bytes += logical_bytes;
        totals->on_disk_bytes += on_disk_bytes;
    }
    if (placeholder) { ++summary_.placeholders; summary_.placeholder_logical_bytes += logical_bytes; }
    auto& byCategory = by_category_[static_cast<std::size_t>(category)];
    auto& byBucket = by_bucket_[static_cast<std::size_t>(bucket)];
    if (!top_.wants(logical_bytes) && !byCategory.wants(logical_bytes) && !byBucket.wants(logical_bytes)) return;
    auto path = path_of(folder);
    if (!path.empty() && path.back() != separator_) path += separator_;
    path.append(name);
    const FileEntry entry{std::move(path), logical_bytes, on_disk_bytes, modified_unix, category, placeholder};
    if (top_.wants(logical_bytes)) top_.push(entry);
    if (byCategory.wants(logical_bytes)) byCategory.push(entry);
    if (byBucket.wants(logical_bytes)) byBucket.push(entry);
}

void Analyzer::add_unreadable(std::uint32_t folder, std::string_view reason) {
    ++summary_.unreadable_folders;
    ++folders_.at(folder).uncounted;
    if (problems_.size() < kMaxProblems) problems_.push_back({path_of(folder), std::string(reason)});
}

void Analyzer::add_protected_folder(std::uint32_t parent, std::string_view name, std::string_view reason) {
    ++summary_.protected_folders_skipped;
    ++folders_.at(parent).uncounted;
    if (skipped_.size() >= kMaxSkipped) return;
    auto path = path_of(parent);
    if (!path.empty() && path.back() != separator_) path += separator_;
    path.append(name);
    skipped_.push_back({std::move(path), std::string(reason)});
}

void Analyzer::add_protected_file(std::uint32_t folder, std::string_view name, std::uint64_t bytes, std::string_view purpose) {
    ++summary_.protected_files_skipped;
    summary_.protected_file_bytes += bytes;
    if (folder == kNoFolder) return;
    ++folders_.at(folder).uncounted;
    if (name.empty() || skipped_.size() >= kMaxSkipped) return;
    auto path = path_of(folder);
    if (!path.empty() && path.back() != separator_) path += separator_;
    path.append(name);
    skipped_.push_back({std::move(path), std::string(purpose), bytes});
}

void Analyzer::finish() {
    if (finished_) return;
    finished_ = true;
    // Children always have larger indices than their parents.
    for (auto index = folders_.size(); index-- > 1;) {
        const auto& child = folders_[index];
        auto& parent = folders_[child.parent];
        parent.total.files += child.total.files;
        parent.total.logical_bytes += child.total.logical_bytes;
        parent.total.on_disk_bytes += child.total.on_disk_bytes;
        parent.uncounted += child.uncounted;
    }
}

std::vector<std::uint32_t> Analyzer::empty_folders(std::size_t limit) const {
    std::vector<std::uint32_t> out;
    const auto empty = [this](std::uint32_t index) {
        const auto& f = folders_[index];
        return f.total.files == 0 && f.uncounted == 0;
    };
    for (std::uint32_t index = 1; index < folders_.size() && out.size() < limit; ++index) {
        if (!empty(index)) continue;
        const auto parent = folders_[index].parent;
        if (parent != 0 && parent != kNoFolder && empty(parent)) continue;
        out.push_back(index);
    }
    return out;
}

std::string Analyzer::path_of(std::uint32_t folder) const {
    std::vector<const std::string*> parts;
    for (auto at = folder; at != kNoFolder; at = folders_.at(at).parent) parts.push_back(&folders_.at(at).name);
    std::string path;
    for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
        if (!path.empty() && path.back() != separator_) path += separator_;
        path += **it;
    }
    return path;
}

std::vector<FileEntry> Analyzer::largest_files() const { return top_.sorted(); }
std::vector<FileEntry> Analyzer::largest_in(Category category) const { return by_category_[static_cast<std::size_t>(category)].sorted(); }
std::vector<FileEntry> Analyzer::largest_in(Bucket bucket) const { return by_bucket_[static_cast<std::size_t>(bucket)].sorted(); }

std::vector<std::uint32_t> Analyzer::children(std::uint32_t parent) const {
    std::vector<std::uint32_t> out;
    for (std::uint32_t index = 1; index < folders_.size(); ++index)
        if (folders_[index].parent == parent) out.push_back(index);
    std::stable_sort(out.begin(), out.end(), [&](auto a, auto b) {
        return folders_[a].total.logical_bytes > folders_[b].total.logical_bytes;
    });
    return out;
}

std::vector<std::uint32_t> Analyzer::largest_folders(std::size_t limit) const {
    std::vector<std::uint32_t> out(folders_.size() > 0 ? folders_.size() - 1 : 0);
    for (std::uint32_t index = 0; index < out.size(); ++index) out[index] = index + 1;
    const auto count = std::min(limit, out.size());
    std::partial_sort(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(count), out.end(), [&](auto a, auto b) {
        return folders_[a].total.logical_bytes != folders_[b].total.logical_bytes
                   ? folders_[a].total.logical_bytes > folders_[b].total.logical_bytes : a < b;
    });
    out.resize(count);
    return out;
}

std::vector<std::uint32_t> Analyzer::most_small_files(std::size_t limit) const {
    std::vector<std::uint32_t> out;
    for (std::uint32_t index = 0; index < folders_.size(); ++index)
        if (folders_[index].direct_small_files) out.push_back(index);
    const auto count = std::min(limit, out.size());
    std::partial_sort(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(count), out.end(), [&](auto a, auto b) {
        return folders_[a].direct_small_files != folders_[b].direct_small_files
                   ? folders_[a].direct_small_files > folders_[b].direct_small_files : a < b;
    });
    out.resize(count);
    return out;
}

} // namespace zeroday::storage
