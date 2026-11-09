#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Dependency-folder finder policy (PLAN.md §11). Portable: which folder names
// are regenerable dependency folders, how discovery treats them, lockfile and
// package-manager classification, location classes, warnings and ages.
// Nothing here (or anywhere in M16) removes a folder.
namespace zeroday::deps {

// node_modules is always searched; the others are the optional extras of §11,
// off by default.
enum class Kind { node_modules, next, nuxt, turbo, parcel_cache, pycache, pytest_cache, mypy_cache };
constexpr std::size_t kKindCount = 8;

[[nodiscard]] std::string_view kind_folder(Kind kind);  // "node_modules", ".next", ...
// The command that re-creates the folder, shown to the user.
[[nodiscard]] std::string_view kind_regenerated_by(Kind kind);
[[nodiscard]] bool is_javascript(Kind kind);

// The dependency folder a directory name denotes (case-insensitive), if any.
// Extras are matched only when `include_extras` is set.
[[nodiscard]] std::optional<Kind> match_folder(std::string_view name, bool include_extras);

// Folders discovery never enters: Windows at a drive root, the Recycle Bin,
// System Volume Information and version-control metadata. Counted as excluded.
[[nodiscard]] bool skip_during_discovery(std::string_view name, bool at_drive_root);

// ---- Project files ----------------------------------------------------------------

enum class Lockfile { npm, npm_shrinkwrap, yarn, pnpm, bun_binary, bun_text };
constexpr std::size_t kLockfileCount = 6;
[[nodiscard]] std::string_view lockfile_name(Lockfile lockfile);  // "package-lock.json", ...

enum class Manager { unknown, npm, yarn, pnpm, bun };
[[nodiscard]] std::string_view manager_name(Manager manager);
[[nodiscard]] std::string_view manager_install_command(Manager manager);

// What the project folder (the parent of the dependency folder) holds.
struct ProjectFiles {
    bool package_json{false};
    bool python_project{false};  // pyproject.toml, setup.py, setup.cfg or requirements.txt
    std::vector<Lockfile> lockfiles;
    std::int64_t manifest_modified_ms{0};
    std::int64_t newest_lockfile_ms{0};
};
// Folds one entry of the project folder into `files`.
void note_project_entry(ProjectFiles& files, std::string_view name, bool directory, std::int64_t modified_ms);

// Markers package managers leave at the top of node_modules.
struct InstallMarkers {
    bool pnpm{false};  // .pnpm folder or .modules.yaml
    bool yarn{false};  // .yarn-state.yml or .yarn-integrity
    bool npm{false};   // .package-lock.json (npm 7+ hidden lockfile)
    bool bun{false};   // .bun-tag or .cache/bun (not always present)
};
void note_install_entry(InstallMarkers& markers, std::string_view name, bool directory);

// Lockfiles decide first (pnpm, yarn, bun, npm); markers inside node_modules are
// the fallback. Several different lockfiles or markers give the first match.
[[nodiscard]] Manager guess_manager(const ProjectFiles& files, const InstallMarkers& markers);

// ---- Location and warnings ---------------------------------------------------------

// installed_app: under Windows, Program Files, ProgramData or AppData, or inside an
// editor's extensions folder (.vscode\extensions and similar). Those folders belong
// to an installed program or tool; `npm install` in a project does not re-create
// them, so they are never selectable.
enum class Location { project, installed_app };
[[nodiscard]] Location classify_location(std::string_view path);

enum class Warning {
    no_lockfile,        // a reinstall may resolve different versions
    no_manifest,        // no package.json: may not be regenerable; needs an explicit tick
    several_lockfiles,  // more than one package manager's lockfile
    shared_store,       // pnpm: files are hard links into a shared store; removal may free less
    installed_app,      // part of an installed app or tool: not selectable
    partly_measured,    // some folders inside could not be read, or the scan was stopped
};
constexpr std::size_t kWarningCount = 6;
[[nodiscard]] std::string_view warning_text(Warning warning);

struct Assessment {
    std::vector<Warning> warnings;
    bool selectable{true};            // false for installed apps
    bool needs_explicit_tick{false};  // outside a recognizable project: never bulk-selected
};
[[nodiscard]] Assessment assess(Kind kind, const ProjectFiles& files, const InstallMarkers& markers, Location location,
                                bool partly_measured);

// ---- Age ---------------------------------------------------------------------------

// The newest of the given modified times (UTC ms); 0 when none is known.
[[nodiscard]] std::int64_t last_activity_ms(const std::vector<std::int64_t>& modified_ms);
// Whole days between `then_ms` and `now_secs`; 0 for unknown or future times.
[[nodiscard]] std::int64_t age_days(std::int64_t then_ms, std::int64_t now_secs);

} // namespace zeroday::deps
