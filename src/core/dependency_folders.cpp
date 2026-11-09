#include "core/dependency_folders.hpp"

#include <algorithm>
#include <array>

namespace zeroday::deps {
namespace {

constexpr std::int64_t kMsPerSecond = 1000;
constexpr std::int64_t kSecondsPerDay = 86400;

std::string lower(std::string_view text) {
    std::string out(text);
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

// Lower-case path split into segments ("C:\\Users\\a" -> {"c:", "users", "a"}).
std::vector<std::string> segments(std::string_view path) {
    std::vector<std::string> out;
    std::string current;
    for (const char c : lower(path)) {
        if (c == '/' || c == '\\') {
            if (!current.empty()) out.push_back(std::move(current));
            current.clear();
        } else {
            current += c;
        }
    }
    if (!current.empty()) out.push_back(std::move(current));
    return out;
}

template <std::size_t N>
bool one_of(std::string_view value, const std::array<std::string_view, N>& list) {
    return std::find(list.begin(), list.end(), value) != list.end();
}

struct KindInfo {
    Kind kind;
    std::string_view folder;
    std::string_view regenerated_by;
    bool javascript;
};

constexpr std::array<KindInfo, kKindCount> kKinds{{
    {Kind::node_modules, "node_modules", "npm install, npm ci, yarn, pnpm install or bun install", true},
    {Kind::next, ".next", "next build or next dev", true},
    {Kind::nuxt, ".nuxt", "nuxt build or nuxt dev", true},
    {Kind::turbo, ".turbo", "the next turbo run", true},
    {Kind::parcel_cache, ".parcel-cache", "the next parcel build", true},
    {Kind::pycache, "__pycache__", "Python, the next time the code runs", false},
    {Kind::pytest_cache, ".pytest_cache", "the next pytest run", false},
    {Kind::mypy_cache, ".mypy_cache", "the next mypy run", false},
}};

constexpr std::array<std::string_view, kLockfileCount> kLockfiles{
    "package-lock.json", "npm-shrinkwrap.json", "yarn.lock", "pnpm-lock.yaml", "bun.lockb", "bun.lock"};

constexpr std::array<std::string_view, 4> kRootSkips{"windows", "$recycle.bin", "system volume information", "recovery"};
constexpr std::array<std::string_view, 4> kAnySkips{".git", ".svn", ".hg", "$recycle.bin"};
constexpr std::array<std::string_view, 4> kRootInstalled{"windows", "program files", "program files (x86)", "programdata"};
constexpr std::array<std::string_view, 6> kEditorFolders{".vscode", ".vscode-insiders", ".vscode-server", ".cursor", ".windsurf", ".vscode-oss"};
constexpr std::array<std::string_view, 4> kPythonManifests{"pyproject.toml", "setup.py", "setup.cfg", "requirements.txt"};

} // namespace

std::string_view kind_folder(Kind kind) { return kKinds[static_cast<std::size_t>(kind)].folder; }
std::string_view kind_regenerated_by(Kind kind) { return kKinds[static_cast<std::size_t>(kind)].regenerated_by; }
bool is_javascript(Kind kind) { return kKinds[static_cast<std::size_t>(kind)].javascript; }

std::optional<Kind> match_folder(std::string_view name, bool include_extras) {
    const auto folder = lower(name);
    for (const auto& info : kKinds) {
        if (folder != info.folder) continue;
        if (info.kind != Kind::node_modules && !include_extras) return std::nullopt;
        return info.kind;
    }
    return std::nullopt;
}

bool skip_during_discovery(std::string_view name, bool at_drive_root) {
    const auto folder = lower(name);
    return one_of(folder, kAnySkips) || (at_drive_root && one_of(folder, kRootSkips));
}

std::string_view lockfile_name(Lockfile lockfile) { return kLockfiles[static_cast<std::size_t>(lockfile)]; }

std::string_view manager_name(Manager manager) {
    switch (manager) {
    case Manager::npm: return "npm";
    case Manager::yarn: return "Yarn";
    case Manager::pnpm: return "pnpm";
    case Manager::bun: return "Bun";
    case Manager::unknown: break;
    }
    return "Unknown";
}

std::string_view manager_install_command(Manager manager) {
    switch (manager) {
    case Manager::npm: return "npm ci (or npm install)";
    case Manager::yarn: return "yarn install";
    case Manager::pnpm: return "pnpm install";
    case Manager::bun: return "bun install";
    case Manager::unknown: break;
    }
    return "the project's install command";
}

void note_project_entry(ProjectFiles& files, std::string_view name, bool directory, std::int64_t modified_ms) {
    if (directory) return;
    const auto file = lower(name);
    if (file == "package.json") {
        files.package_json = true;
        files.manifest_modified_ms = modified_ms;
        return;
    }
    if (one_of(file, kPythonManifests)) {
        files.python_project = true;
        files.manifest_modified_ms = std::max(files.manifest_modified_ms, modified_ms);
        return;
    }
    for (std::size_t i = 0; i < kLockfiles.size(); ++i) {
        if (file != kLockfiles[i]) continue;
        const auto lockfile = static_cast<Lockfile>(i);
        if (std::find(files.lockfiles.begin(), files.lockfiles.end(), lockfile) == files.lockfiles.end())
            files.lockfiles.push_back(lockfile);
        files.newest_lockfile_ms = std::max(files.newest_lockfile_ms, modified_ms);
        return;
    }
}

void note_install_entry(InstallMarkers& markers, std::string_view name, bool directory) {
    const auto entry = lower(name);
    if ((directory && entry == ".pnpm") || (!directory && entry == ".modules.yaml")) markers.pnpm = true;
    else if (!directory && (entry == ".yarn-state.yml" || entry == ".yarn-integrity")) markers.yarn = true;
    else if (!directory && entry == ".package-lock.json") markers.npm = true;
    else if (!directory && entry == ".bun-tag") markers.bun = true;
}

Manager guess_manager(const ProjectFiles& files, const InstallMarkers& markers) {
    const auto has = [&](Lockfile lockfile) {
        return std::find(files.lockfiles.begin(), files.lockfiles.end(), lockfile) != files.lockfiles.end();
    };
    if (has(Lockfile::pnpm)) return Manager::pnpm;
    if (has(Lockfile::yarn)) return Manager::yarn;
    if (has(Lockfile::bun_binary) || has(Lockfile::bun_text)) return Manager::bun;
    if (has(Lockfile::npm) || has(Lockfile::npm_shrinkwrap)) return Manager::npm;
    if (markers.pnpm) return Manager::pnpm;
    if (markers.yarn) return Manager::yarn;
    if (markers.bun) return Manager::bun;
    if (markers.npm) return Manager::npm;
    return Manager::unknown;
}

Location classify_location(std::string_view path) {
    const auto parts = segments(path);
    if (parts.size() > 1 && parts[0].size() == 2 && parts[0][1] == ':' && one_of(std::string_view(parts[1]), kRootInstalled))
        return Location::installed_app;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (parts[i] == "appdata") return Location::installed_app;
        if (i + 1 < parts.size() && one_of(std::string_view(parts[i]), kEditorFolders) && parts[i + 1] == "extensions")
            return Location::installed_app;
    }
    return Location::project;
}

std::string_view warning_text(Warning warning) {
    switch (warning) {
    case Warning::no_lockfile: return "No lockfile: reinstalling may resolve different versions";
    case Warning::no_manifest: return "No project manifest beside it: it may not be re-creatable";
    case Warning::several_lockfiles: return "Lockfiles of more than one package manager";
    case Warning::shared_store: return "pnpm layout: many files are hard links to pnpm's shared store, so removing it may free much less";
    case Warning::installed_app: return "Part of an installed app or tool; a project install does not re-create it";
    case Warning::partly_measured: return "Partly measured: the size is a lower bound";
    }
    return "";
}

Assessment assess(Kind kind, const ProjectFiles& files, const InstallMarkers& markers, Location location, bool partly_measured) {
    Assessment out;
    if (location == Location::installed_app) {
        out.warnings.push_back(Warning::installed_app);
        out.selectable = false;
    }
    if (kind == Kind::node_modules) {
        if (!files.package_json) {
            out.warnings.push_back(Warning::no_manifest);
            out.needs_explicit_tick = true;
        } else if (files.lockfiles.empty()) {
            out.warnings.push_back(Warning::no_lockfile);
        }
        if (files.lockfiles.size() > 1) out.warnings.push_back(Warning::several_lockfiles);
        if (markers.pnpm || guess_manager(files, markers) == Manager::pnpm) out.warnings.push_back(Warning::shared_store);
    } else if (is_javascript(kind) && !files.package_json) {
        // Framework build caches outside a JavaScript project are not recognizable.
        out.warnings.push_back(Warning::no_manifest);
        out.needs_explicit_tick = true;
    }
    if (partly_measured) out.warnings.push_back(Warning::partly_measured);
    return out;
}

std::int64_t last_activity_ms(const std::vector<std::int64_t>& modified_ms) {
    std::int64_t newest = 0;
    for (const auto value : modified_ms) newest = std::max(newest, value);
    return newest;
}

std::int64_t age_days(std::int64_t then_ms, std::int64_t now_secs) {
    if (then_ms <= 0) return 0;
    const auto then_secs = then_ms / kMsPerSecond;
    return now_secs > then_secs ? (now_secs - then_secs) / kSecondsPerDay : 0;
}

} // namespace zeroday::deps
