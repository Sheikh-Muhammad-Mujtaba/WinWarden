// Dependency-folder policy tests (PLAN.md §11): folder detection, discovery skips,
// lockfile and package-manager classification, locations, warnings and ages.
// Synthetic data only; nothing touches the file system.
#include "core/dependency_folders.hpp"

#include <algorithm>
#include <iostream>
#include <string>

using namespace zeroday::deps;

namespace {
int failures = 0;
int checks = 0;
void check(bool condition, const std::string& name) {
    ++checks;
    if (!condition) { std::cerr << "FAIL: " << name << "\n"; ++failures; }
}

bool has(const Assessment& assessment, Warning warning) {
    return std::find(assessment.warnings.begin(), assessment.warnings.end(), warning) != assessment.warnings.end();
}

ProjectFiles project(std::initializer_list<const char*> names) {
    ProjectFiles files;
    std::int64_t time = 1000;
    for (const auto* name : names) note_project_entry(files, name, false, time += 1000);
    return files;
}
} // namespace

int main() {
    // Detection: node_modules always, extras only when asked; case-insensitive.
    {
        check(match_folder("node_modules", false) == Kind::node_modules, "node_modules detected");
        check(match_folder("Node_Modules", false) == Kind::node_modules, "Detection ignores case");
        check(!match_folder(".next", false).has_value(), "Extras are off by default");
        check(match_folder(".next", true) == Kind::next, ".next detected with extras");
        check(match_folder("__pycache__", true) == Kind::pycache && match_folder(".mypy_cache", true) == Kind::mypy_cache &&
              match_folder(".pytest_cache", true) == Kind::pytest_cache && match_folder(".parcel-cache", true) == Kind::parcel_cache &&
              match_folder(".turbo", true) == Kind::turbo && match_folder(".nuxt", true) == Kind::nuxt, "Every §11 extra is detected");
        check(!match_folder("node_modules2", true).has_value() && !match_folder("node_module", true).has_value() &&
              !match_folder("vendor", true).has_value() && !match_folder("", true).has_value(), "Similar names are not dependency folders");
        check(kind_folder(Kind::node_modules) == "node_modules" && !kind_regenerated_by(Kind::node_modules).empty(), "Kind labels");
        check(is_javascript(Kind::next) && !is_javascript(Kind::pycache), "Kind language");
    }

    // Discovery skips: system folders at a drive root, version control anywhere.
    {
        check(skip_during_discovery("Windows", true) && skip_during_discovery("System Volume Information", true) &&
              skip_during_discovery("$Recycle.Bin", true), "Drive-root system folders are not searched");
        check(!skip_during_discovery("Windows", false), "A nested folder named Windows is searched");
        check(skip_during_discovery(".git", false) && skip_during_discovery(".svn", false), "Version-control metadata is not searched");
        check(!skip_during_discovery("src", false) && !skip_during_discovery("Users", true), "Ordinary folders are searched");
    }

    // Lockfiles and package-manager guess.
    {
        const auto npm = project({"package.json", "package-lock.json", "README.md"});
        check(npm.package_json && npm.lockfiles.size() == 1 && npm.lockfiles[0] == Lockfile::npm, "npm lockfile found");
        check(guess_manager(npm, {}) == Manager::npm, "npm guessed from package-lock.json");
        check(guess_manager(project({"package.json", "yarn.lock"}), {}) == Manager::yarn, "Yarn guessed from yarn.lock");
        check(guess_manager(project({"package.json", "pnpm-lock.yaml"}), {}) == Manager::pnpm, "pnpm guessed from pnpm-lock.yaml");
        check(guess_manager(project({"package.json", "bun.lockb"}), {}) == Manager::bun &&
              guess_manager(project({"package.json", "bun.lock"}), {}) == Manager::bun, "Bun guessed from bun.lockb or bun.lock");
        check(guess_manager(project({"package.json", "npm-shrinkwrap.json"}), {}) == Manager::npm, "Shrinkwrap is an npm lockfile");
        check(guess_manager(project({"package.json", "package-lock.json", "pnpm-lock.yaml"}), {}) == Manager::pnpm,
              "pnpm lockfile wins over npm");
        check(project({"PACKAGE.JSON", "Yarn.Lock"}).lockfiles.size() == 1 && project({"PACKAGE.JSON"}).package_json, "File names ignore case");
        ProjectFiles dirNamed;
        note_project_entry(dirNamed, "package.json", true, 1);
        note_project_entry(dirNamed, "yarn.lock", true, 1);
        check(!dirNamed.package_json && dirNamed.lockfiles.empty(), "Folders named like project files are ignored");
        auto twice = project({"yarn.lock"});
        note_project_entry(twice, "yarn.lock", false, 99999);
        check(twice.lockfiles.size() == 1 && twice.newest_lockfile_ms == 99999, "Each lockfile is listed once with its newest time");
        check(project({"pyproject.toml"}).python_project && project({"requirements.txt"}).python_project, "Python manifests recognized");

        InstallMarkers markers;
        note_install_entry(markers, ".pnpm", true);
        check(markers.pnpm && guess_manager(project({"package.json"}), markers) == Manager::pnpm, "pnpm guessed from node_modules/.pnpm");
        InstallMarkers fileNamedPnpm;
        note_install_entry(fileNamedPnpm, ".pnpm", false);
        check(!fileNamedPnpm.pnpm, "A file named .pnpm is not a pnpm marker");
        InstallMarkers yarn;
        note_install_entry(yarn, ".yarn-integrity", false);
        check(guess_manager(project({"package.json"}), yarn) == Manager::yarn, "Yarn guessed from .yarn-integrity");
        InstallMarkers npmHidden;
        note_install_entry(npmHidden, ".package-lock.json", false);
        check(guess_manager(project({"package.json"}), npmHidden) == Manager::npm, "npm guessed from the hidden lockfile");
        check(guess_manager(project({"package.json"}), {}) == Manager::unknown, "No lockfile and no marker: unknown");
        check(guess_manager(project({"package.json", "yarn.lock"}), markers) == Manager::yarn, "Lockfile beats markers");
        check(manager_name(Manager::unknown) == "Unknown" && manager_install_command(Manager::pnpm) == "pnpm install", "Manager labels");
        check(lockfile_name(Lockfile::pnpm) == "pnpm-lock.yaml" && lockfile_name(Lockfile::bun_binary) == "bun.lockb", "Lockfile names");
    }

    // Locations: installed apps and editor extensions are never selectable.
    {
        check(classify_location("C:\\work\\app\\node_modules") == Location::project, "Project folder");
        check(classify_location("D:/src/site/node_modules") == Location::project, "Forward slashes");
        check(classify_location("C:\\Program Files\\nodejs\\node_modules") == Location::installed_app, "Program Files");
        check(classify_location("c:\\program files (x86)\\App\\resources\\app\\node_modules") == Location::installed_app, "Program Files (x86)");
        check(classify_location("C:\\Users\\a\\AppData\\Roaming\\npm\\node_modules") == Location::installed_app, "Global npm under AppData");
        check(classify_location("C:\\Users\\a\\.vscode\\extensions\\pub.ext-1.0.0\\node_modules") == Location::installed_app, "Editor extension");
        check(classify_location("C:\\Users\\a\\.cursor\\extensions\\x\\node_modules") == Location::installed_app, "Cursor extension");
        check(classify_location("C:\\Users\\a\\.vscode\\project\\node_modules") == Location::project, ".vscode without extensions is not an app");
        check(classify_location("D:\\Windows\\node_modules") == Location::installed_app, "Windows folder at a drive root");
        check(classify_location("D:\\code\\Windows\\node_modules") == Location::project, "Nested Windows folder is a project");
    }

    // Warnings and selectability.
    {
        const auto good = assess(Kind::node_modules, project({"package.json", "package-lock.json"}), {}, Location::project, false);
        check(good.warnings.empty() && good.selectable && !good.needs_explicit_tick, "Project with a lockfile has no warnings");
        const auto noLock = assess(Kind::node_modules, project({"package.json"}), {}, Location::project, false);
        check(has(noLock, Warning::no_lockfile) && noLock.selectable && !noLock.needs_explicit_tick, "Missing lockfile warns");
        const auto loose = assess(Kind::node_modules, project({"index.js"}), {}, Location::project, false);
        check(has(loose, Warning::no_manifest) && !has(loose, Warning::no_lockfile) && loose.needs_explicit_tick && loose.selectable,
              "Missing package.json warns and needs an explicit tick");
        const auto several = assess(Kind::node_modules, project({"package.json", "yarn.lock", "package-lock.json"}), {}, Location::project, false);
        check(has(several, Warning::several_lockfiles), "Several lockfiles warn");
        InstallMarkers pnpm;
        pnpm.pnpm = true;
        check(has(assess(Kind::node_modules, project({"package.json", "pnpm-lock.yaml"}), pnpm, Location::project, false), Warning::shared_store),
              "pnpm layout warns that removal may free less");
        const auto app = assess(Kind::node_modules, project({"package.json", "package-lock.json"}), {}, Location::installed_app, false);
        check(has(app, Warning::installed_app) && !app.selectable, "Installed apps are not selectable");
        check(has(assess(Kind::node_modules, project({"package.json", "yarn.lock"}), {}, Location::project, true), Warning::partly_measured),
              "Partly measured warns");
        const auto pycache = assess(Kind::pycache, project({}), {}, Location::project, false);
        check(pycache.warnings.empty() && !pycache.needs_explicit_tick, "Python caches need no manifest or lockfile");
        const auto next = assess(Kind::next, project({}), {}, Location::project, false);
        check(has(next, Warning::no_manifest) && next.needs_explicit_tick, ".next outside a JavaScript project needs an explicit tick");
        const auto nextOk = assess(Kind::next, project({"package.json"}), {}, Location::project, false);
        check(nextOk.warnings.empty(), ".next in a project: no lockfile warning (build caches do not use one)");
        for (std::size_t i = 0; i < kWarningCount; ++i) check(!warning_text(static_cast<Warning>(i)).empty(), "Warning text " + std::to_string(i));
    }

    // Ages.
    {
        constexpr std::int64_t now = 1800000000;  // seconds
        check(last_activity_ms({}) == 0 && last_activity_ms({5, 9, 3}) == 9, "Last activity is the newest time");
        check(age_days((now - 10 * 86400) * 1000, now) == 10, "Age in whole days");
        check(age_days(0, now) == 0 && age_days((now + 500) * 1000, now) == 0, "Unknown and future times are age 0");
    }

    std::cout << checks << " dependency folder checks; " << failures << " failures.\n";
    return failures ? 1 : 0;
}
