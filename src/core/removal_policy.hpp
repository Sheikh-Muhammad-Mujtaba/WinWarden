#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Batch removal policy (PLAN.md §8 "Removal action", AGENTS.md "File actions").
// Portable rules only: which page may remove what, the confirmation gate, the
// per-item plan for the chosen mode, path containment, registry key eligibility
// and the journal states. Nothing here touches the file system or the registry.
namespace zeroday::removal {

// The owner-approved sources of batch removal (AGENTS.md, 2026-11-09).
enum class Source {
    storage_usage,      // files the user picked in Storage usage
    duplicates,         // copies marked for removal in Duplicates
    cleanup_cache,      // cleanup-catalog cache/regenerable rules (old files inside the rule folders)
    ai_history,         // AI history items
    old_logs,           // old log files (never the log being written)
    dependency_folder,  // node_modules and other catalog-defined regenerable folders
    leftover_folder,    // uninstalled-app leftover folders
    leftover_registry,  // uninstalled-app leftover registry keys (backed up first)
};
constexpr std::size_t kSourceCount = 8;

// What one confirmed item removes.
enum class Target {
    file,             // one file
    folder_contents,  // matching files inside a catalog folder; the folder itself stays
    folder_tree,      // a whole folder; links inside are removed without being followed
    registry_key,     // a registry key with its subkeys and values, after a verified backup
};

enum class Mode { recycle_bin, permanent };

// What happens to one item in the chosen mode.
enum class Plan {
    recycle,               // moved to the Recycle Bin
    delete_permanently,    // deleted through handles; cannot be undone
    backup_then_delete,    // registry: exported to a verified backup, then deleted; restorable
    skip_no_recycle_bin,   // the volume has no Recycle Bin and permanent delete was not chosen
};

enum class Outcome { removed, partial, skipped, failed };

[[nodiscard]] std::string_view source_name(Source source);   // "storage_usage", ...
[[nodiscard]] std::string_view source_label(Source source);  // "Storage usage", ...
[[nodiscard]] std::optional<Source> parse_source(std::string_view name);
[[nodiscard]] std::string_view target_name(Target target);
[[nodiscard]] std::string_view mode_name(Mode mode);
[[nodiscard]] std::string_view plan_name(Plan plan);
[[nodiscard]] std::string_view outcome_name(Outcome outcome);

// The allow-list: each source removes exactly one kind of target.
[[nodiscard]] bool source_allows(Source source, Target target);

[[nodiscard]] Plan plan_for(Target target, Mode mode, bool volume_has_recycle_bin);
[[nodiscard]] bool runs(Plan plan);

// The confirmation popup's gate. The confirm button is enabled only for `ready`.
enum class Gate { ready, no_items, needs_acknowledgement, nothing_runnable };
struct GateInput {
    std::size_t items{0};
    std::size_t runnable{0};  // items whose plan runs in the chosen mode
    Mode mode{Mode::recycle_bin};
    bool acknowledged{false};  // "I understand this cannot be undone"
};
[[nodiscard]] Gate confirm_gate(const GateInput& input);
[[nodiscard]] std::string_view gate_text(Gate gate);

// ---- Paths -----------------------------------------------------------------------

// Lower-case (ASCII), '/' separators, no "\\?\" prefix, no trailing separator, "." and
// ".." segments resolved. Paths that would climb above their start become empty.
[[nodiscard]] std::string normalize_path(std::string_view path);
// `path` equals `root` or lies inside it. An empty root contains nothing.
[[nodiscard]] bool within_root(std::string_view path, std::string_view root);
// Strictly inside (not equal).
[[nodiscard]] bool strictly_inside(std::string_view path, std::string_view root);
// "c:" or "c:/" style drive roots: never removable as a whole.
[[nodiscard]] bool is_drive_root(std::string_view path);
// An absolute local drive path ("C:\..."), not UNC, device, stream or relative.
[[nodiscard]] bool is_local_drive_path(std::string_view path);
// Last path component (original case).
[[nodiscard]] std::string leaf_name(std::string_view path);
// The parent folder (original case, '/' separators), or empty.
[[nodiscard]] std::string parent_path(std::string_view path);

// Catalog-defined regenerable dependency folder names (node_modules and the §11 extras).
[[nodiscard]] bool is_regenerable_folder_name(std::string_view name);

// ---- Registry --------------------------------------------------------------------

enum class Hive { current_user, local_machine };
struct RegistryPath {
    Hive hive{Hive::current_user};
    bool view32{false};       // HKLM\SOFTWARE\WOW6432Node: the 32-bit view
    std::string subkey;       // below the hive, without WOW6432Node: "SOFTWARE\\Vendor"
    std::vector<std::string> parts;  // components of `subkey`
};
// Parses "HKCU\SOFTWARE\Vendor", "HKLM\SOFTWARE\WOW6432Node\Vendor",
// "HKEY_CURRENT_USER\Software\..." (case-insensitive hive and SOFTWARE).
[[nodiscard]] std::optional<RegistryPath> parse_registry_path(std::string_view text, std::string* error = nullptr);
// "HKCU\SOFTWARE\Vendor" / "HKLM\SOFTWARE\WOW6432Node\Vendor".
[[nodiscard]] std::string registry_display(const RegistryPath& path);
// Empty when the key may be removed: SOFTWARE\<Vendor> or
// SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\<Entry>, with an unprotected
// name, or a direct child of one of `extra_parents` (test roots only). Anything else,
// Windows/Microsoft/driver/shared-runtime names and this app's own key are refused.
[[nodiscard]] std::string registry_problem(const RegistryPath& path, const std::vector<std::string>& extra_parents = {});

// ---- Journal ---------------------------------------------------------------------

enum class JournalState { pending, started, removed, partial, skipped, failed, interrupted, restored };
[[nodiscard]] std::string_view journal_state_name(JournalState state);
[[nodiscard]] std::optional<JournalState> parse_journal_state(std::string_view name);
// After a crash: `pending` was never attempted (skipped), `started` may or may not have
// completed (interrupted, needs review). Recovery never repeats an action.
[[nodiscard]] JournalState recovered_state(JournalState state);
[[nodiscard]] bool is_final(JournalState state);
[[nodiscard]] JournalState journal_state_for(Outcome outcome);

struct Tally {
    std::size_t removed{0}, partial{0}, skipped{0}, failed{0};
    std::uint64_t bytes_removed{0};
    void add(Outcome outcome, std::uint64_t bytes);
    [[nodiscard]] std::size_t total() const { return removed + partial + skipped + failed; }
};

}  // namespace zeroday::removal
