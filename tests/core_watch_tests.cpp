// Watched-folder policy (PLAN.md section 13): transient-file rules, folder validation, and the
// bounded, de-duplicated, debounced change queue with overflow and retry handling. Synthetic paths only.
#include "core/watch_policy.hpp"

#include <iostream>
#include <string>

using namespace zeroday;

namespace {
int failures = 0;
int checks = 0;
void check(bool condition, const std::string& name) {
    ++checks;
    if (!condition) { std::cerr << "FAIL: " << name << "\n"; ++failures; }
}
} // namespace

int main() {
    {   // Temporary and partial files are ignored; final names are not.
        for (const auto* name : {"C:/Users/x/Downloads/file.zip.crdownload", "C:/d/a.part", "C:/d/a.PARTIAL", "C:/d/x.tmp",
                                 "C:/d/~$report.docx", "C:/d/.~lock.sheet.ods#", "C:\\d\\movie.mkv.!ut", "C:/d/note.txt.swp",
                                 "C:/d/archive.download", "C:/d/f.opdownload"})
            check(is_transient_file(name), std::string("Transient: ") + name);
        for (const auto* name : {"C:/d/setup.exe", "C:/d/report.docx", "C:/d/archive.zip", "C:/d/partition.txt", "C:/d/lock.dll"})
            check(!is_transient_file(name), std::string("Final name is checked: ") + name);
        check(is_transient_file(""), "An empty file name is ignored");
    }
    {   // Folder validation.
        const std::vector<std::string> existing{"C:/Users/me/Downloads"};
        check(watch_folder_problem("C:/Users/me/Desktop", existing, "C:/Users/me/AppData/Local/ZeroDay").empty(), "A new folder is accepted");
        check(!watch_folder_problem("", existing, "").empty(), "An empty path is refused");
        check(!watch_folder_problem("C:/", existing, "").empty() && !watch_folder_problem("D:\\", existing, "").empty(), "A drive root is refused");
        check(!watch_folder_problem("c:\\users\\ME\\downloads\\", existing, "").empty(), "The same folder (case, slashes) is refused");
        check(!watch_folder_problem("C:/Users/me/Downloads/sub", existing, "").empty(), "A child of a watched folder is refused");
        check(!watch_folder_problem("C:/Users/me", existing, "").empty(), "A parent of a watched folder is refused");
        check(watch_folder_problem("C:/Users/me/Downloads2", existing, "").empty(), "A lookalike sibling name is accepted");
        check(!watch_folder_problem("C:/Users/me/AppData/Local/ZeroDay", {}, "C:/Users/me/AppData/Local/ZeroDay").empty(), "The app data folder is refused");
        check(!watch_folder_problem("C:/Users/me/AppData/Local/ZeroDay/quarantine", {}, "C:/Users/me/AppData/Local/ZeroDay").empty(), "Below the app data folder is refused");
        check(!watch_folder_problem("C:/Users/me/AppData/Local", {}, "C:/Users/me/AppData/Local/ZeroDay").empty(), "A parent of the app data folder is refused");
    }
    {   // Debounce: nothing is released before the quiet period; changes restart it.
        WatchQueue queue({10, 1000, 3, 50});
        check(queue.add("C:/w/a.exe", 0) == QueueAdd::queued, "First change is queued");
        check(queue.take_settled(500).empty(), "Not released before it settles");
        check(queue.add("c:\\w\\A.EXE", 900) == QueueAdd::merged && queue.size() == 1, "Repeated change merges (case-insensitive) and restarts the wait");
        check(queue.take_settled(1500).empty(), "The restarted wait has not passed");
        const auto ready = queue.take_settled(1900);
        check(ready.size() == 1 && ready[0] == "C:/w/a.exe" && queue.size() == 0, "Released once quiet, original spelling kept");
        check(queue.take_settled(5000).empty(), "A released file is not released twice");
    }
    {   // Ignored names never enter the queue.
        WatchQueue queue({10, 0, 3, 50});
        check(queue.add("C:/w/big.iso.crdownload", 0) == QueueAdd::ignored && queue.size() == 0 && queue.ignored() == 1, "Partial download ignored");
        check(queue.add("C:/w/big.iso", 10) == QueueAdd::queued, "The renamed final file is queued");
    }
    {   // Bounded: a full queue refuses new paths, raises the flag, keeps counting, never grows.
        WatchQueue queue({3, 100, 3, 50});
        for (int i = 0; i < 3; ++i) check(queue.add("C:/w/f" + std::to_string(i) + ".bin", i) == QueueAdd::queued, "Fill queue");
        check(!queue.overflowed(), "No overflow while within capacity");
        check(queue.add("C:/w/f1.bin", 5) == QueueAdd::merged && !queue.overflowed(), "A known path still merges when full");
        check(queue.add("C:/w/extra.bin", 6) == QueueAdd::overflow, "A new path is refused when full");
        check(queue.overflowed() && queue.dropped() == 1 && queue.size() == 3, "Overflow is flagged and counted, queue stays bounded");
        for (int i = 0; i < 1000; ++i) (void)queue.add("C:/w/flood" + std::to_string(i) + ".bin", 10);
        check(queue.size() == 3 && queue.dropped() == 1001, "A flood cannot grow the queue");
        queue.clear_overflow();
        check(!queue.overflowed(), "The flag clears after a rescan");
        queue.mark_overflow();
        check(queue.overflowed(), "The OS can mark an overflow too");
    }
    {   // Batches are bounded and oldest first.
        WatchQueue queue({100, 0, 3, 4});
        for (int i = 0; i < 10; ++i) (void)queue.add("C:/w/f" + std::to_string(i) + ".bin", i);
        const auto first = queue.take_settled(100);
        check(first.size() == 4 && first[0] == "C:/w/f0.bin" && first[3] == "C:/w/f3.bin", "A batch holds at most max_batch, oldest first");
        check(queue.size() == 6 && queue.take_settled(100).size() == 4 && queue.take_settled(100).size() == 2, "The rest follows in later batches");
    }
    {   // Unreadable (still being written) files retry a bounded number of times.
        WatchQueue queue({10, 100, 3, 50});
        (void)queue.add("C:/w/locked.bin", 0);
        check(queue.take_settled(200).size() == 1, "Taken");
        check(queue.defer("C:/w/locked.bin", 200) && queue.size() == 1, "First failure: back in the queue");
        check(queue.take_settled(250).empty() && queue.take_settled(300).size() == 1, "It waits a fresh quiet period");
        check(queue.defer("C:/w/locked.bin", 300), "Second failure: retried");
        check(queue.take_settled(400).size() == 1, "Taken again");
        check(!queue.defer("C:/w/locked.bin", 400) && queue.gave_up() == 1 && queue.size() == 0, "Third failure: given up and counted, not silently");
        WatchQueue strict({10, 100, 2, 50});
        (void)strict.add("C:/w/ok.bin", 0);
        check(strict.take_settled(200).size() == 1 && strict.defer("C:/w/ok.bin", 200), "Retry counting starts at one");
        strict.done("C:/w/ok.bin");
        check(strict.take_settled(400).size() == 1 && strict.defer("C:/w/ok.bin", 400), "done() forgets earlier failed attempts");
        check(strict.take_settled(600).size() == 1 && !strict.defer("C:/w/ok.bin", 600), "Without done() the attempts add up");
    }
    {   // Degenerate configuration is clamped.
        WatchQueue queue({0, -5, 0, 0});
        check(queue.config().capacity == 1 && queue.config().max_batch == 1 && queue.config().max_attempts == 1 && queue.config().settle_ms == 0,
              "Zero or negative limits are clamped");
    }
    std::cout << checks << " watch policy checks; " << failures << " failures\n";
    return failures ? 1 : 0;
}
