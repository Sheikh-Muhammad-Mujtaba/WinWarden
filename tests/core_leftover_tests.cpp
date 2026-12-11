// Uninstalled-app leftover rules (PLAN.md §16): name matching, protected list,
// orphan detection and confidence. Synthetic data only; nothing touches the system.
#include "core/leftovers.hpp"

#include <iostream>
#include <set>
#include <utility>
#include <string>

using namespace zeroday::leftovers;

namespace {
int failures = 0;
int checks = 0;
void check(bool condition, const std::string& name) {
    ++checks;
    if (!condition) { std::cerr << "FAIL: " << name << "\n"; ++failures; }
}

InstalledApp app(const std::string& name, const std::string& publisher, const std::string& location, const std::string& uninstall) {
    InstalledApp a;
    a.name = name; a.publisher = publisher; a.install_location = location; a.uninstall_target = uninstall;
    return a;
}
} // namespace

int main() {
    const std::set<std::string> present = {"c:/apps/keeper", "c:/apps/keeper/unins.exe", "c:/windows/system32/msiexec.exe"};
    const Exists exists = [&present](const std::string& path) { return present.count(normalize_path(path)) > 0; };

    // Names.
    check(normalize_name("Acme Tools, Inc.") == "acme tools", "Company filler is dropped");
    check(names_match("Acme Tools", "ACME-TOOLS Inc"), "Equal after normalisation");
    check(names_match("Adobe", "Adobe Reader"), "Whole-word prefix matches");
    check(!names_match("Adobe", "Adobex Reader"), "Prefix inside a word does not match");
    check(!names_match("abc", "abc"), "Names under four characters never match");
    check(!names_match("Zip", "Zippy Tools"), "Short names never match loosely");

    // Protected names.
    for (const char* name : {"Microsoft", "Windows Defender", "Common Files", "WindowsApps", "NVIDIA Corporation", "Java",
                             "Microsoft Visual C++ 2019 Redistributable", ".NET", "Temp", "Classes", "WOW6432Node", "Intel", "!!!"})
        check(is_protected_name(name), std::string("Protected: ") + name);
    check(!is_protected_name("OldApp") && !is_protected_name("Acme Tools"), "Ordinary names are not protected");

    // Command lines.
    check(command_target("\"C:\\Program Files\\Old App\\unins000.exe\" /S") == "C:\\Program Files\\Old App\\unins000.exe", "Quoted command");
    check(command_target("C:\\Program Files\\Old App\\run.exe -x") == "C:\\Program Files\\Old App\\run.exe", "Unquoted path with spaces");
    check(command_target("MsiExec.exe /X{ABC}") == "MsiExec.exe", "Msiexec");
    check(path_within("C:\\Apps\\Keeper\\bin\\k.exe", "c:/apps/keeper/") && !path_within("C:\\Apps\\KeeperX", "C:\\Apps\\Keeper"), "Path containment is per folder");

    Inventory inv;
    inv.apps = {app("Keeper", "Keeper Software Inc.", "C:\\Apps\\Keeper", "C:\\Apps\\Keeper\\unins.exe"),
                app("Ghost Editor", "Ghostware LLC", "C:\\Gone\\Ghost", "C:\\Gone\\Ghost\\unins.exe"),
                app("Msi Thing", "Thingco", "", "C:\\Windows\\System32\\msiexec.exe")};
    inv.referenced_paths = {"C:\\Tools\\Svc\\svc.exe"};
    inv.running_paths = {"C:\\Tools\\Live\\live.exe"};

    const auto orphans = orphaned_apps(inv, exists);
    check(orphans.size() == 1 && orphans[0]->name == "Ghost Editor", "Only the entry with both targets missing is orphaned");
    InstalledApp sys = app("Hidden Update", "", "", "C:\\nope.exe"); sys.system_component = true;
    inv.apps.push_back(sys);
    check(orphaned_apps(inv, exists).size() == 1, "System components are not orphan candidates");

    const auto folder = [](const std::string& name, const std::string& path) { return Candidate{Kind::folder, name, path}; };
    auto a = assess(folder("Keeper", "C:\\ProgramData\\Keeper"), inv, exists);
    check(a.verdict == Verdict::excluded && a.excluded == ExcludeReason::installed_app, "Installed app's data folder is excluded");
    a = assess(folder("Keeper Software", "C:\\Users\\x\\AppData\\Roaming\\Keeper Software"), inv, exists);
    check(a.excluded == ExcludeReason::installed_app, "Publisher name match is excluded");
    a = assess(folder("Whatever", "C:\\Apps\\Keeper\\Whatever"), inv, exists);
    check(a.excluded == ExcludeReason::installed_app, "Folder inside an install location is excluded");
    a = assess(folder("Microsoft", "C:\\ProgramData\\Microsoft"), inv, exists);
    check(a.excluded == ExcludeReason::system_name, "Microsoft folder is excluded");
    // The app's own folders under its current and former name are never offered, even when the
    // former name is in the uninstalled-app history.
    inv.known_uninstalled.push_back("ZeroDay Scanner");
    for (const auto* own : {"ZeroDayScanner", "ZeroDay Scanner", "WinWarden"}) {
        const auto mine = assess(folder(own, std::string("C:\\Users\\x\\AppData\\Local\\") + own), inv, exists);
        check(mine.verdict == Verdict::excluded && is_own_name(own), std::string("Own folder never offered: ") + own);
    }
    check(!is_own_name("WinWardenHelper Tools") && !is_own_name("Zero"), "Only the app's exact names are its own");
    inv.known_uninstalled.pop_back();
    a = assess(folder("Svc", "C:\\Tools\\Svc"), inv, exists);
    check(a.excluded == ExcludeReason::referenced, "Folder a service starts a file from is excluded");
    a = assess(folder("Live", "C:\\Tools\\Live"), inv, exists);
    check(a.verdict == Verdict::protected_item && a.excluded == ExcludeReason::in_use, "Folder of a running process is protected, not offered");

    a = assess(folder("Ghost Editor", "C:\\ProgramData\\Ghost Editor"), inv, exists);
    check(a.verdict == Verdict::listed && a.confidence == Confidence::medium && !a.reasons.empty(), "Name of an orphaned entry gives medium");
    a = assess(Candidate{Kind::registry_key, "Ghostware", "HKCU\\SOFTWARE\\Ghostware"}, inv, exists);
    check(a.verdict == Verdict::listed && a.confidence == Confidence::medium, "Publisher of an orphaned entry gives medium for a key");
    a = assess(folder("Totally Unknown", "C:\\ProgramData\\Totally Unknown"), inv, exists);
    check(a.verdict == Verdict::listed && a.confidence == Confidence::low, "No evidence gives low");
    check(a.reasons.size() == 2 && a.reasons[1].find("scheduled tasks were not checked") != std::string::npos, "Low reasons disclose the scheduled-task gap");

    inv.known_uninstalled = {"Removed Earlier"};
    a = assess(folder("Removed Earlier", "C:\\ProgramData\\Removed Earlier"), inv, exists);
    check(a.confidence == Confidence::high, "Name of an app seen installed earlier gives high");

    // Orphan entries and Run entries.
    const auto entry = Candidate{Kind::uninstall_entry, "Ghost Editor", "HKLM\\...\\Ghost"};
    a = assess_missing_target(entry, inv, exists, "C:\\Gone\\Ghost\\unins.exe");
    check(a.verdict == Verdict::listed && a.confidence == Confidence::high, "Missing target gives high");
    a = assess_missing_target(entry, inv, exists, "C:\\Apps\\Keeper\\unins.exe");
    check(a.verdict == Verdict::excluded, "Existing target is not offered");
    a = assess_missing_target(Candidate{Kind::run_entry, "Live", "HKCU\\Run"}, inv, exists, "C:\\Tools\\Live\\live.exe");
    check(a.excluded == ExcludeReason::in_use && a.verdict == Verdict::excluded, "Run entry of a running process is not offered");
    a = assess_missing_target(Candidate{Kind::run_entry, "x", "HKCU\\Run"}, inv, exists, "");
    check(a.verdict == Verdict::listed, "Run entry naming no file is listed");

    // Microsoft Store / MSIX apps are installed even though they are not in the Uninstall keys
    // (owner's PC, 2026-12-11: Claude, ChatGPT/Codex and Python Install Manager were listed).
    {
        check(split_capitals("PythonManager") == "Python Manager" && split_capitals("OpenAIChat") == "Open AI Chat" &&
              split_capitals("Claude") == "Claude", "Product names split at capitals");
        const auto python = store_package_apps("PythonSoftwareFoundation.PythonManager_26.1.240.0_x64__3847v3x7pw1km",
                                               "Python Install Manager", "C:/Program Files/WindowsApps/PythonSoftwareFoundation.PythonManager_26");
        std::vector<std::string> names;
        for (const auto& entry : python) names.push_back(entry.name);
        check(names == std::vector<std::string>{"Python Install Manager", "Python Manager", "PythonManager", "PythonSoftwareFoundation"} &&
              python.front().publisher == "Python Software Foundation" && !python.front().system_component &&
              python.front().uninstall_target.empty(), "A Store package gives its display, product and publisher names");
        check(store_package_apps("Microsoft.VCLibs.140.00_14.0.33519.0_x64__8wekyb3d8bbwe", "@{Microsoft.VCLibs?ms-resource://x}", "C:/x")
                  .front().system_component, "Microsoft packages are system components; resource display names are skipped");
        check(store_package_apps("Microsoft.VCLibs.140.00_14_x64__8wekyb3d8bbwe", "@{res}", "C:/x").front().name == "00",
              "Product is the last dotted segment of the package name");
        Inventory store;
        const std::pair<const char*, const char*> packages[] = {
            {"Claude_18.57950.1.0_x64__pzs8sxrjxfjjc", "Claude"},
            {"OpenAI.Codex_26.1201.5006.0_x64__2p2nqsd0c76g0", "ChatGPT"},
            {"PythonSoftwareFoundation.PythonManager_26.1.240.0_x64__3847v3x7pw1km", "Python Install Manager"}};
        for (const auto& [package, display] : packages)
            for (auto& app : store_package_apps(package, display, "C:/Program Files/WindowsApps/pkg")) store.apps.push_back(std::move(app));
        for (const auto* name : {"Claude", "Codex", "OpenAI", "ChatGPT", "Python"}) {
            const auto r = assess(folder(name, std::string("C:/Users/x/AppData/Roaming/") + name), store, exists);
            check(r.verdict == Verdict::excluded && r.excluded == ExcludeReason::installed_app, std::string("Store app data is not a leftover: ") + name);
        }
        check(assess(folder("OldTool", "C:/Users/x/AppData/Roaming/OldTool"), store, exists).verdict == Verdict::listed,
              "Unrelated folders are still listed");
        check(orphaned_apps(store, exists).empty(), "Store apps are never orphan uninstall entries");
        // A folder that holds a PATH directory is in use.
        store.path_dirs.push_back("C:/Users/x/AppData/Local/Ollama/bin");
        const auto onPath = assess(folder("Ollama", "C:/Users/x/AppData/Local/Ollama"), store, exists);
        check(onPath.verdict == Verdict::excluded && onPath.excluded == ExcludeReason::referenced, "A folder on the PATH is not a leftover");
        check(assess(folder("OllamaOld", "C:/Users/x/AppData/Local/OllamaOld"), store, exists).verdict == Verdict::listed,
              "A sibling with a similar name is not on the PATH");
    }
    // Programs installed without a Windows install record (owner's PC, 2026-12-11: the
    // Antigravity settings folders were removed as leftovers while Antigravity was installed
    // in AppData\Local\Programs).
    {
        check(is_uninstaller_name("unins000.exe") && is_uninstaller_name("Uninstall.exe") && is_uninstaller_name("uninstall Foo.exe") &&
              is_uninstaller_name("MaintenanceTool.exe") && is_uninstaller_name("UNINST.EXE"), "Uninstaller names");
        check(!is_uninstaller_name("unins.exe") && !is_uninstaller_name("unins00a.exe") && !is_uninstaller_name("setup.exe") &&
              !is_uninstaller_name("uninstall.txt"), "Other names are not uninstallers");
        Inventory perUser;
        InstalledApp antigravity;
        antigravity.name = "Antigravity";
        antigravity.install_location = "C:/Users/x/AppData/Local/Programs/Antigravity";
        perUser.apps.push_back(antigravity);
        for (const auto* name : {"Antigravity", "Antigravity IDE"}) {
            const auto r = assess(folder(name, std::string("C:/Users/x/AppData/Roaming/") + name), perUser, exists);
            check(r.verdict == Verdict::excluded && r.excluded == ExcludeReason::installed_app, std::string("Per-user program data is not a leftover: ") + name);
        }
        const auto programs = assess(folder("Programs", "C:/Users/x/AppData/Local/Programs"), perUser, exists);
        check(programs.verdict == Verdict::excluded, "The folder holding per-user programs is never offered");
        check(orphaned_apps(perUser, exists).empty(), "Detected program folders are never orphan uninstall entries");
    }
    std::cout << checks << " leftover assertions; " << failures << " failures.\n";
    return failures ? 1 : 0;
}
