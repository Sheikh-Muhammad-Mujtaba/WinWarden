#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace zeroday {

// Watched folders (PLAN.md section 13): portable policy for the change queue. No Qt, no OS calls.
// Watching only decides WHICH files to check read-only; it never acts on a file.

// True for names that are temporary or partial downloads and editor/lock files. They are ignored
// until they are renamed to a final name (the rename arrives as a new change).
[[nodiscard]] bool is_transient_file(std::string_view path);

// Empty when `path` may be watched; otherwise the reason. `existing` are the folders already
// watched, `app_data` is the app's own data folder (writing our database there must never be
// watched). Separators may be '/' or '\\'; comparison is case-insensitive.
[[nodiscard]] std::string watch_folder_problem(std::string_view path, const std::vector<std::string>& existing,
                                               std::string_view app_data);

enum class QueueAdd { queued, merged, ignored, overflow };

struct WatchQueueConfig {
    std::size_t capacity = 1000;        // distinct files waiting at one time
    std::int64_t settle_ms = 3000;      // quiet time before a changed file is checked
    int max_attempts = 5;               // times a file may be found unreadable before it is given up
    std::size_t max_batch = 50;         // files handed out together
};

// Bounded, de-duplicated change queue with debounce. Repeated changes to one path merge and restart
// its quiet period. A full queue refuses NEW paths and raises the overflow flag; that is a coverage
// gap the caller must show and offer a rescan for, never a silent drop.
class WatchQueue {
public:
    explicit WatchQueue(WatchQueueConfig config = {});

    QueueAdd add(std::string_view path, std::int64_t now_ms);
    // Files whose quiet period has passed, oldest first, at most `max_batch`; they leave the queue.
    [[nodiscard]] std::vector<std::string> take_settled(std::int64_t now_ms);
    // Puts a taken file that could not be read yet back with a fresh quiet period. False (the file
    // is given up and counted in gave_up()) once it has been found unreadable max_attempts times.
    bool defer(std::string_view path, std::int64_t now_ms);
    // The file was checked (or is gone): forget its failed attempts.
    void done(std::string_view path);

    [[nodiscard]] std::size_t size() const { return entries_.size(); }
    [[nodiscard]] bool overflowed() const { return overflow_; }
    void mark_overflow() { overflow_ = true; }   // e.g. the operating system lost events
    void clear_overflow() { overflow_ = false; }
    void clear();
    [[nodiscard]] std::uint64_t dropped() const { return dropped_; }   // new paths refused when full
    [[nodiscard]] std::uint64_t ignored() const { return ignored_; }
    [[nodiscard]] std::uint64_t gave_up() const { return gave_up_; }
    [[nodiscard]] const WatchQueueConfig& config() const { return config_; }

private:
    struct Entry {
        std::string path;
        std::int64_t first_ms = 0, last_ms = 0;
    };
    static std::string key_of(std::string_view path);

    WatchQueueConfig config_;
    std::unordered_map<std::string, Entry> entries_;
    std::unordered_map<std::string, int> tries_;  // failed read attempts of files taken from the queue
    bool overflow_ = false;
    std::uint64_t dropped_ = 0, ignored_ = 0, gave_up_ = 0;
};

} // namespace zeroday
