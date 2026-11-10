// Batch removal policy (PLAN.md §8 "Removal action", AGENTS.md "File actions"):
// allow-list, confirmation gate, per-item plan, path containment, registry key
// eligibility and journal recovery states. Synthetic strings only.
#include "core/removal_policy.hpp"

#include <iostream>
#include <string>

using namespace zeroday::removal;

namespace {
int failures = 0;
int checks = 0;
void check(bool condition, const std::string& name) {
    ++checks;
    if (!condition) { std::cerr << "FAIL: " << name << "\n"; ++failures; }
}
}  // namespace

int main() {
    // Allow-list: every source removes exactly its own kind of target.
    check(source_allows(Source::duplicates, Target::file), "Duplicates remove files");
    check(!source_allows(Source::duplicates, Target::folder_tree), "Duplicates never remove folders");
    check(!source_allows(Source::storage_usage, Target::folder_tree), "Storage usage picks are files only");
    check(source_allows(Source::dependency_folder, Target::folder_tree), "node_modules removes whole folders");
    check(source_allows(Source::cleanup_cache, Target::folder_contents) && !source_allows(Source::cleanup_cache, Target::folder_tree),
          "Cache rules empty their folders but never remove them");
    check(source_allows(Source::leftover_registry, Target::registry_key), "Leftover keys are registry targets");
    check(!source_allows(Source::leftover_folder, Target::registry_key) && !source_allows(Source::old_logs, Target::registry_key),
          "Only leftover registry items touch the registry");
    for (std::size_t i = 0; i < kSourceCount; ++i) {
        const auto source = static_cast<Source>(i);
        check(parse_source(source_name(source)) == source, "Source name round trip " + std::string(source_name(source)));
    }
    check(!parse_source("scheduled_cleanup").has_value(), "Unknown sources are refused");

    // Confirmation gate.
    check(confirm_gate({0, 0, Mode::recycle_bin, false}) == Gate::no_items, "Empty request cannot be confirmed");
    check(confirm_gate({3, 3, Mode::recycle_bin, false}) == Gate::ready, "Recycle Bin needs no acknowledgement");
    check(confirm_gate({3, 3, Mode::permanent, false}) == Gate::needs_acknowledgement, "Permanent delete needs the acknowledgement");
    check(confirm_gate({3, 3, Mode::permanent, true}) == Gate::ready, "Acknowledged permanent delete is ready");
    check(confirm_gate({2, 0, Mode::recycle_bin, false}) == Gate::nothing_runnable, "Nothing runnable cannot be confirmed");
    check(!gate_text(Gate::needs_acknowledgement).empty(), "Gate explains itself");

    // Plans: no silent fallback from the Recycle Bin to permanent deletion.
    check(plan_for(Target::file, Mode::recycle_bin, true) == Plan::recycle, "Recycle Bin by default");
    check(plan_for(Target::file, Mode::recycle_bin, false) == Plan::skip_no_recycle_bin, "No Recycle Bin: skipped, not deleted");
    check(!runs(Plan::skip_no_recycle_bin), "Skipped plan does not run");
    check(plan_for(Target::folder_tree, Mode::permanent, false) == Plan::delete_permanently, "Permanent works without a Recycle Bin");
    check(plan_for(Target::registry_key, Mode::recycle_bin, false) == Plan::backup_then_delete &&
              plan_for(Target::registry_key, Mode::permanent, true) == Plan::backup_then_delete,
          "Registry keys are always backed up first");

    // Paths.
    check(normalize_path("C:\\Users\\A\\..\\B\\.\\File.TXT") == "c:/users/b/file.txt", "Normalization resolves dots and case");
    check(normalize_path("\\\\?\\C:\\Data\\") == "c:/data", "Long-path prefix and trailing separator dropped");
    check(normalize_path("C:\\..\\Windows").empty(), "Climbing above the drive is refused");
    check(within_root("C:\\Proj\\node_modules\\a\\b.js", "c:/proj/node_modules"), "Inside the confirmed root");
    check(within_root("C:\\Proj\\node_modules", "C:\\Proj\\node_modules\\"), "The root itself is within the root");
    check(!within_root("C:\\Proj\\node_modules2\\x", "C:\\Proj\\node_modules"), "Sibling with a common prefix is outside");
    check(!within_root("C:\\Proj\\node_modules\\..\\secret.txt", "C:\\Proj\\node_modules"), "Dot-dot escape is outside");
    check(!within_root("C:\\anything", ""), "An empty root contains nothing");
    check(strictly_inside("C:\\a\\b", "C:\\a") && !strictly_inside("C:\\a", "C:\\a"), "Strictly inside excludes the root");
    check(is_drive_root("D:\\") && is_drive_root("d:") && !is_drive_root("D:\\x"), "Drive roots");
    check(is_local_drive_path("C:\\Data\\file.bin"), "Local drive path");
    check(!is_local_drive_path("\\\\server\\share\\file") && !is_local_drive_path("relative\\file") &&
              !is_local_drive_path("C:\\file.txt:stream") && !is_local_drive_path("C:\\dir\\..\\x") && !is_local_drive_path("C:\\trailing. \\x"),
          "UNC, relative, stream, dot-dot and ambiguous names refused");
    check(leaf_name("C:\\Proj\\node_modules\\") == "node_modules" && parent_path("C:\\Proj\\node_modules") == "C:/Proj" &&
              parent_path("C:\\x") == "C:/",
          "Leaf and parent");
    check(is_regenerable_folder_name("node_modules") && is_regenerable_folder_name("__pycache__") && is_regenerable_folder_name(".NEXT"),
          "Catalog regenerable folder names");
    check(!is_regenerable_folder_name("src") && !is_regenerable_folder_name("node_modules_backup"), "Other folders are not regenerable");

    // Registry.
    std::string error;
    auto key = parse_registry_path("HKCU\\SOFTWARE\\OldVendor", &error);
    check(key && key->hive == Hive::current_user && !key->view32 && key->subkey == "SOFTWARE\\OldVendor", "HKCU vendor key parses");
    check(key && registry_problem(*key).empty(), "Unprotected vendor key is eligible");
    key = parse_registry_path("HKLM\\SOFTWARE\\WOW6432Node\\OldVendor");
    check(key && key->view32 && key->subkey == "SOFTWARE\\OldVendor" && registry_display(*key) == "HKLM\\SOFTWARE\\WOW6432Node\\OldVendor",
          "32-bit view parses and displays");
    key = parse_registry_path("HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{GONE-APP}");
    check(key && registry_problem(*key).empty(), "Uninstall entry is eligible");
    for (const char* refused : {"HKCU\\SOFTWARE\\Microsoft", "HKLM\\SOFTWARE\\Classes", "HKLM\\SOFTWARE\\Policies", "HKLM\\SOFTWARE\\Intel",
                                "HKCU\\SOFTWARE\\OldVendor\\Sub", "HKCU\\SOFTWARE\\ZeroDay Scanner",
                                "HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Windows Defender"}) {
        const auto parsed = parse_registry_path(refused);
        check(parsed && !registry_problem(*parsed).empty(), std::string("Refused key ") + refused);
    }
    for (const char* invalid : {"HKCR\\Foo\\Bar", "HKCU\\SYSTEM\\Foo", "HKCU\\SOFTWARE", "HKCU\\SOFTWARE\\WOW6432Node\\X", "HKLM\\SOFTWARE\\\\X",
                                "HKLM\\SOFTWARE\\A\\WOW6432Node", "HKLM\\SOFTWARE\\..", "HKU\\S-1-5-18\\SOFTWARE\\X"})
        check(!parse_registry_path(invalid).has_value(), std::string("Invalid key path ") + invalid);
    const std::vector<std::string> testRoot{"HKCU\\SOFTWARE\\ZeroDayScannerTests"};
    key = parse_registry_path("HKCU\\Software\\ZeroDayScannerTests\\fixture-1");
    check(key && registry_problem(*key, testRoot).empty(), "Test root child is eligible only with the test root");
    check(key && !registry_problem(*key).empty(), "Test root child is refused without the test root");
    key = parse_registry_path("HKCU\\Software\\ZeroDayScannerTests\\fixture-1\\deeper");
    check(key && !registry_problem(*key, testRoot).empty(), "Only direct children of the test root");

    // Journal recovery: never repeats an action.
    check(recovered_state(JournalState::pending) == JournalState::skipped, "Pending becomes skipped (not attempted)");
    check(recovered_state(JournalState::started) == JournalState::interrupted, "Started becomes interrupted (review)");
    check(recovered_state(JournalState::removed) == JournalState::removed, "Final states stay");
    check(!is_final(JournalState::started) && is_final(JournalState::interrupted), "Final states");
    for (const auto state : {JournalState::pending, JournalState::started, JournalState::removed, JournalState::partial, JournalState::skipped,
                             JournalState::failed, JournalState::interrupted, JournalState::restored})
        check(parse_journal_state(journal_state_name(state)) == state, "Journal state round trip");
    check(journal_state_for(Outcome::partial) == JournalState::partial, "Outcome maps to journal state");

    Tally tally;
    tally.add(Outcome::removed, 10);
    tally.add(Outcome::skipped, 0);
    tally.add(Outcome::partial, 5);
    check(tally.total() == 3 && tally.removed == 1 && tally.bytes_removed == 15, "Tally counts outcomes and bytes");

    std::cout << checks << " removal policy checks; " << failures << " failures\n";
    return failures ? 1 : 0;
}
