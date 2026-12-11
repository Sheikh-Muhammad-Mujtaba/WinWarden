#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

// Uninstalled-app leftovers (PLAN.md §16). Portable policy only: name
// normalisation and matching, the protected list, orphan detection and the
// confidence rules. Nothing here reads the registry or the file system.
namespace zeroday::leftovers {

enum class Kind { folder, registry_key, uninstall_entry, run_entry };
enum class Confidence { high, medium, low };
// listed: shown and selectable; protected_item: shown but never selectable;
// excluded: not offered at all (counted by reason).
enum class Verdict { listed, protected_item, excluded };
enum class ExcludeReason { none, system_name, installed_app, referenced, in_use };

[[nodiscard]] std::string_view kind_name(Kind kind);
[[nodiscard]] std::string_view confidence_name(Confidence confidence);
[[nodiscard]] std::string_view exclude_reason_name(ExcludeReason reason);

struct InstalledApp {
    std::string name, publisher;
    std::string install_location;   // folder or empty
    std::string uninstall_target;   // executable the uninstall command runs, or empty
    std::string key;                // registry key name, for display
    bool system_component = false;  // SystemComponent=1 or an update/patch entry
    std::string registry_path;      // full key path ("HKLM\SOFTWARE\WOW6432Node\...\Uninstall\Name"), or empty
};

struct Inventory {
    std::vector<InstalledApp> apps;
    std::vector<std::string> referenced_paths;   // services, scheduled tasks and Run entries: files they start
    std::vector<std::string> running_paths;      // images of running processes
    std::vector<std::string> path_dirs;          // folders on the PATH: programs run from there
    std::vector<std::string> known_uninstalled;  // names seen installed earlier by this app (none are recorded yet)
};

struct Candidate {
    Kind kind = Kind::folder;
    std::string name;  // folder or key name
    std::string path;  // folder path, or registry path
};

struct Assessment {
    Verdict verdict = Verdict::excluded;
    ExcludeReason excluded = ExcludeReason::none;
    Confidence confidence = Confidence::low;
    std::vector<std::string> reasons;  // why it is listed, or why it was excluded
    std::string matched;               // the installed or earlier app the name matched
};

using Exists = std::function<bool(const std::string& path)>;

// Lower-case, '/' separators, no trailing separator.
[[nodiscard]] std::string normalize_path(std::string_view path);
[[nodiscard]] bool path_within(std::string_view child, std::string_view parent);  // equal or inside
// Lower-case alphanumeric tokens without company/architecture filler, joined by a space.
[[nodiscard]] std::string normalize_name(std::string_view name);
// Names match when equal, or one is the other's leading whole words and the shorter has at least 5 characters.
[[nodiscard]] bool names_match(std::string_view a, std::string_view b);
// Windows, Microsoft, drivers, shared runtimes and OS folders/keys: never offered.
[[nodiscard]] bool is_protected_name(std::string_view name);
// This app's own folders and keys, under its current or former name (WinWarden, ZeroDay
// Scanner): never offered, even though "ZeroDay Scanner" no longer appears as installed.
[[nodiscard]] bool is_own_name(std::string_view name);
// Microsoft Store / MSIX apps are not in the Uninstall keys. One package becomes several
// InstalledApp entries so folder names can match it: its display name (unless it is a
// resource reference), its product name as written and split at capitals, and its publisher.
// "PythonSoftwareFoundation.PythonManager_26.1.240.0_x64__3847v3x7pw1km" with display name
// "Python Install Manager" gives "Python Install Manager", "Python Manager", "PythonManager"
// and "PythonSoftwareFoundation", all with publisher "Python Software Foundation". Packages
// published by Microsoft or Windows are marked system components.
[[nodiscard]] std::vector<InstalledApp> store_package_apps(std::string_view full_name, std::string_view display_name,
                                                           std::string_view root_folder);
// A file whose name marks the folder as an installed program: an Inno Setup uninstaller
// (unins000.exe), "uninstall*.exe", "uninst.exe" or Qt's MaintenanceTool.exe.
[[nodiscard]] bool is_uninstaller_name(std::string_view file_name);

// "PythonManager" -> "Python Manager", "OpenAIChat" -> "Open AI Chat".
[[nodiscard]] std::string split_capitals(std::string_view text);

// The executable an uninstall or Run command line starts (quoted, up to ".exe", or first token).
[[nodiscard]] std::string command_target(std::string_view command);

// Installed apps whose install location and uninstall target are both gone.
[[nodiscard]] std::vector<const InstalledApp*> orphaned_apps(const Inventory& inventory, const Exists& exists);
// Folder or registry key candidate against the inventory.
[[nodiscard]] Assessment assess(const Candidate& candidate, const Inventory& inventory, const Exists& exists);
// Orphan uninstall entry or broken Run entry: the thing it points to is missing.
[[nodiscard]] Assessment assess_missing_target(const Candidate& candidate, const Inventory& inventory, const Exists& exists,
                                               std::string_view target);

} // namespace zeroday::leftovers
