#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Duplicate file finder policy (PLAN.md §8). Portable: exclusion rules, path
// classes, wasted-space arithmetic and Smart select. Smart select only proposes
// a selection; nothing here (or anywhere in M14) removes a file.
namespace zeroday::dupes {

constexpr std::uint64_t kDefaultMinimumBytes = 64 * 1024;

struct Exclusions {
    bool secrets{true};           // .env, keys, certificates, credential files
    bool dependency_trees{true};  // node_modules, venv, __pycache__, target, ...
    bool code_projects{true};     // whole folders holding .git, package.json, *.sln, ...
    bool tool_data{true};         // .git, .vscode, AppData, Program Files, Windows, ...
    std::uint64_t minimum_bytes{kDefaultMinimumBytes};
};

// `installed_program`: Windows, Program Files, ProgramData and installed apps' folders;
// always skipped, whatever the rules say (protect::Exclusions).
// `program_file`: an executable or library (.exe, .dll, ...) outside Downloads, Desktop and Temp.
// Two identical copies of a program file are usually both needed (qmake.exe and qmake6.exe in a
// Qt SDK), so they are never offered; duplicated installers in Downloads still are.
enum class Reason { none, empty, too_small, secret, dependency_tree, code_project, tool_data, installed_program, program_file };
constexpr std::size_t kReasonCount = 9;

[[nodiscard]] std::string_view reason_label(Reason reason);

// File-level rules: empty, below the minimum size, or a secret/config file.
[[nodiscard]] Reason exclude_file(std::string_view file_name, std::uint64_t size, const Exclusions& rules);
// Folder-level rules by folder name (`at_drive_root`: the folder sits directly under a drive root).
[[nodiscard]] Reason exclude_folder(std::string_view folder_name, bool at_drive_root, const Exclusions& rules);
// An entry whose presence makes its folder a code project (skipped as a unit).
[[nodiscard]] bool is_project_marker(std::string_view entry_name, bool is_directory);

// Copies here are never pre-selected for removal: Windows, Program Files, AppData,
// version-control and package/vendor trees.
[[nodiscard]] bool is_protected_path(std::string_view path);
// Executables and libraries: .exe .dll .sys .ocx .drv .cpl .scr .com .efi .pyd .node .so .dylib .msi .msix .appx.
[[nodiscard]] bool is_program_file(std::string_view file_name);
// Downloads, Temp and Desktop: preferred places to remove a copy from.
[[nodiscard]] bool is_disposable_path(std::string_view path);

// Space a group would free if all but one copy were removed (an estimate).
[[nodiscard]] std::uint64_t wasted_bytes(std::uint64_t size, std::size_t copies);

struct Copy {
    std::string path;
    std::int64_t modified_ms{0};
    std::int64_t created_ms{0};
    bool protected_location{false};
    bool open_finding{false};  // a finding still needs review for this content
};

enum class Strategy { keep_newest, keep_oldest, keep_shortest_path, keep_preferred_folder, remove_from_downloads_first };
constexpr std::size_t kStrategyCount = 5;

[[nodiscard]] std::string_view strategy_name(Strategy strategy);

struct Selection {
    std::vector<bool> remove;  // same order as the copies
    std::size_t keep{0};       // the copy chosen to keep
    std::string reason;        // shown next to the group
};

// Picks one copy to keep and proposes removing the others, except copies in
// protected locations or with an open finding. Always keeps at least one copy.
// Tie-breakers, in order: newer modified, newer created, preferred-folder rank,
// fewer path segments, shorter path, then lexical path.
[[nodiscard]] Selection smart_select(const std::vector<Copy>& copies, Strategy strategy,
                                     const std::vector<std::string>& preferred_folders);

// The keep-one invariant: true when at least one copy is not marked for removal.
[[nodiscard]] bool keeps_one(const std::vector<bool>& remove);

// Rank of the first preferred folder containing `path` (case-insensitive prefix,
// either slash), or preferred_folders.size() when none matches.
[[nodiscard]] std::size_t preferred_rank(std::string_view path, const std::vector<std::string>& preferred_folders);

} // namespace zeroday::dupes
