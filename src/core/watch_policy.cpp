#include "core/watch_policy.hpp"

#include <algorithm>
#include <array>
#include <cctype>

namespace zeroday {
namespace {

std::string normalized(std::string_view path) {
    std::string out(path);
    for (auto& c : out) c = c == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    while (out.size() > 1 && out.back() == '/') out.pop_back();
    return out;
}

bool ends_with(const std::string& text, std::string_view suffix) {
    return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// `inner` equals `outer` or lies below it.
bool inside(const std::string& inner, const std::string& outer) {
    if (inner == outer) return true;
    return inner.size() > outer.size() && inner.compare(0, outer.size(), outer) == 0 && inner[outer.size()] == '/';
}

} // namespace

bool is_transient_file(std::string_view path) {
    const auto all = normalized(path);
    const auto slash = all.rfind('/');
    const auto name = slash == std::string::npos ? all : all.substr(slash + 1);
    if (name.empty()) return true;
    static constexpr std::array<std::string_view, 12> suffixes{
        ".crdownload", ".part", ".partial", ".download", ".opdownload", ".tmp", ".temp", ".!ut", ".filepart",
        ".swp", ".swx", ".lock"};
    for (const auto suffix : suffixes)
        if (ends_with(name, suffix)) return true;
    // Office and editor lock files.
    return name.rfind("~$", 0) == 0 || name.rfind(".~", 0) == 0 || name.rfind(".#", 0) == 0;
}

std::string watch_folder_problem(std::string_view path, const std::vector<std::string>& existing, std::string_view app_data) {
    const auto folder = normalized(path);
    if (folder.empty()) return "Choose a folder first";
    // A drive root ("c:" or "c:/") is far too broad to watch.
    if (folder.size() <= 3 && folder.find(':') != std::string::npos)
        return "A whole drive is too broad to watch; choose a folder such as Downloads";
    if (folder == "/") return "The file system root is too broad to watch";
    if (!app_data.empty()) {
        const auto data = normalized(app_data);
        if (inside(folder, data) || inside(data, folder))
            return "This folder holds the app's own database and quarantine, which are never watched";
    }
    for (const auto& other : existing) {
        const auto known = normalized(other);
        if (folder == known) return "This folder is already watched";
        if (inside(folder, known)) return "This folder is already covered by a watched parent folder";
        if (inside(known, folder))
            return "A folder inside this one is already watched; remove it first to avoid checking files twice";
    }
    return {};
}

WatchQueue::WatchQueue(WatchQueueConfig config) : config_(config) {
    if (config_.capacity == 0) config_.capacity = 1;
    if (config_.max_batch == 0) config_.max_batch = 1;
    if (config_.max_attempts < 1) config_.max_attempts = 1;
    if (config_.settle_ms < 0) config_.settle_ms = 0;
}

std::string WatchQueue::key_of(std::string_view path) { return normalized(path); }

QueueAdd WatchQueue::add(std::string_view path, std::int64_t now_ms) {
    if (is_transient_file(path)) { ++ignored_; return QueueAdd::ignored; }
    const auto key = key_of(path);
    if (const auto it = entries_.find(key); it != entries_.end()) {
        it->second.last_ms = now_ms;  // still changing: restart the quiet period
        return QueueAdd::merged;
    }
    if (entries_.size() >= config_.capacity) {
        ++dropped_;
        overflow_ = true;
        return QueueAdd::overflow;
    }
    entries_.emplace(key, Entry{std::string(path), now_ms, now_ms});
    return QueueAdd::queued;
}

std::vector<std::string> WatchQueue::take_settled(std::int64_t now_ms) {
    std::vector<const Entry*> ready;
    for (const auto& item : entries_)
        if (now_ms - item.second.last_ms >= config_.settle_ms) ready.push_back(&item.second);
    std::sort(ready.begin(), ready.end(), [](const Entry* a, const Entry* b) {
        return a->first_ms != b->first_ms ? a->first_ms < b->first_ms : a->path < b->path;
    });
    if (ready.size() > config_.max_batch) ready.resize(config_.max_batch);
    std::vector<std::string> out;
    out.reserve(ready.size());
    for (const auto* entry : ready) out.push_back(entry->path);
    for (const auto& path : out) entries_.erase(key_of(path));
    return out;
}

bool WatchQueue::defer(std::string_view path, std::int64_t now_ms) {
    const auto key = key_of(path);
    const int attempts = ++tries_[key];
    if (attempts >= config_.max_attempts) {
        tries_.erase(key);
        entries_.erase(key);
        ++gave_up_;
        return false;
    }
    if (const auto it = entries_.find(key); it != entries_.end()) {
        it->second.last_ms = now_ms;
        return true;
    }
    if (entries_.size() >= config_.capacity) {
        tries_.erase(key);
        ++dropped_;
        overflow_ = true;
        return false;
    }
    entries_.emplace(key, Entry{std::string(path), now_ms, now_ms});
    return true;
}

void WatchQueue::done(std::string_view path) { tries_.erase(key_of(path)); }

void WatchQueue::clear() {
    entries_.clear();
    tries_.clear();
}

} // namespace zeroday
