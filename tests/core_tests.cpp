#include "core/domain.hpp"
#include "core/file_rules.hpp"
#include "core/scan_profiles.hpp"
#include "core/resource_policy.hpp"
#include "core/notification_policy.hpp"
#include "core/protected_locations.hpp"
#include "core/storage_usage.hpp"
#include "core/duplicates.hpp"
#include <algorithm>

#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
template<class Function> void must_throw(Function function, const char* message) {
    try { function(); } catch (const std::exception&) { return; }
    throw std::runtime_error(message);
}
}

int main() {
    using namespace zeroday;
    try {
        require(extension_category("C:\\folder.with.dot\\RUN.EXE") == ".exe", "Windows extension normalization");
        require(extension_category("/tmp/sample.BAT") == ".bat", "Script extension normalization");
        require(extension_category("sheet.XLS") == ".xls", "Document extension normalization");
        require(extension_category(".profile") == "[no extension]", "Dotfile classification");
        require(extension_category("/a.b/README") == "[no extension]", "Parent dots must not count");
        require(!valid_sha256("abc"), "Reject partial fingerprint");
        require(!valid_sha256(std::string(64, 'z')), "Reject non-hex fingerprint");
        require(valid_sha256(std::string(64, 'a')), "Accept canonical fingerprint");

        ScanStatistics stats;
        stats.discover("one.EXE"); stats.discover("two.exe");
        stats.discover("three.xls"); stats.discover("four.bat");
        stats.finish("one.EXE", Outcome::completed, true, 4096);
        stats.finish("two.exe", Outcome::skipped);
        stats.finish("three.xls", Outcome::failed, false, 128);
        require(stats.totals().discovered == 4 && stats.totals().pending() == 1, "Pending count survives partial scan");
        require(stats.totals().completed == 1 && stats.totals().hashed == 1, "Completed and hashed are separate");
        require(stats.totals().bytes_read == 4224, "Count actual bytes even on failed read");
        require(stats.extensions().at(".exe").discovered == 2, "Case-insensitive extension grouping");
        must_throw([&] { stats.finish("five.exe", Outcome::completed); }, "Reject overcount");
        must_throw([&] { stats.finish("four.bat", Outcome::failed, true); }, "Reject invalid hash outcome");
        require(stats.totals().pending() == 1, "Invalid completion must not mutate counters");

        const auto repeat = history_label({true, false, Verdict::known_malicious});
        require(repeat.find("Seen before") == 0, "Historical malicious verdict is not current proof");
        require(history_label({false, false, Verdict::unclassified}) == "Not previously recorded", "Unknown is not benign");
        require(history_label({true, true, Verdict::unclassified}).find("Current") == 0, "Current IOC evidence is explicit");

        Finding finding{"fixture", ArtifactKind::local_file, std::string(64, 'b'),
                        Evidence::file_pattern, Verdict::needs_review, Disposition::none};
        ActionContext context;
        require(!can_request_action(finding, FileAction::permanent_delete, context).allowed, "Actions disabled by default");
        context = {true, false, true, true};
        require(!can_request_action(finding, FileAction::quarantine, context).allowed, "Require confirmation");
        context = {true, true, false, true};
        require(!can_request_action(finding, FileAction::permanent_delete, context).allowed, "Require fresh identity");
        context = {true, true, true, true};
        require(!can_request_action(finding, static_cast<FileAction>(99), context).allowed, "Reject unknown action");
        require(can_request_action(finding, FileAction::quarantine, context).allowed, "Eligible domain request");
        require(!can_request_action(finding, FileAction::restore, context).allowed, "Restore requires quarantine");
        finding.kind = ArtifactKind::browser_record;
        require(!can_request_action(finding, FileAction::permanent_delete, context).allowed, "Never delete browser database for artifact match");
        require(can_request_action(finding, FileAction::ignore, context).allowed, "Scoped ignore can apply to non-file findings");
        require(finding.verdict == Verdict::needs_review, "Disposition policy preserves evidence verdict");
        finding.kind = ArtifactKind::local_file;
        finding.disposition = Disposition::deleted;
        require(!can_request_action(finding, FileAction::permanent_delete, context).allowed, "Reject repeat delete");
        // File-name heuristics: Windows dotted names are not lures (2026-11-09 false positive).
        require(!classify_local_file(
            "C:/Windows/WinSxS/wow64_microsoft-windows-data-pdf_31bf3856ad364e35_10.0.19041.7807_none/Windows.Data.Pdf.dll"),
            "Windows.Data.Pdf.dll is not a double-extension lure");
        require(!classify_local_file("D:/lib/report.pdf.sys"), "Drivers are not user-launched lures");
        const auto lure = classify_local_file("C:/Users/x/Downloads/Invoice.PDF.exe");
        require(lure && lure->rule_id == "double-extension-executable-or-script" && lure->name_only,
            "invoice.pdf.exe is a double-extension lure");
        const auto padded = classify_local_file("C:/Users/x/Downloads/invoice.pdf      .scr");
        require(padded && padded->rule_id == "padded-double-extension", "Padding before real extension");
        const auto bidi = classify_local_file("C:/Users/x/Downloads/photo\xE2\x80\xAEgpj.exe");
        require(bidi && bidi->rule_id == "bidi-control-in-launchable-name", "Right-to-left override in name");
        require(!classify_local_file("C:/Users/x/notes.v2.exe"), "Non-decoy inner extension is not a lure");
        require(!classify_local_file("C:/Users/x/.exe"), "Dot-only name is not a double extension");
        const auto startup = classify_local_file(
            "C:/Users/x/AppData/Roaming/Microsoft/Windows/Start Menu/Programs/Startup/run.cmd");
        require(startup && startup->evidence == "persistence" && !startup->name_only, "Startup persistence");
        const auto temp = classify_local_file("C:\\Users\\x\\AppData\\Local\\Temp\\setup.exe");
        require(temp && temp->rule_id == "temp-executable-or-script", "Temp executable with backslashes");
        const auto macro = classify_local_file("C:/Users/x/Documents/budget.XLSM");
        require(macro && macro->rule_id == "macro-enabled-office-document", "Macro document");
        require(is_windows_system_location("C:\\Windows\\WinSxS\\a\\b.dll"), "WinSxS is a system location");
        require(is_windows_system_location("c:/windows/system32/kernel32.dll"), "System32 is a system location");
        require(!is_windows_system_location("C:/Users/x/Windows/System32Copy/a.dll"), "Lookalike folder is not system");
        require(!has_bidi_control("plain-name.exe"), "Plain ASCII has no direction controls");
        require(is_user_launchable_extension(".LNK") && !is_user_launchable_extension(".dll"), "Launchable set");
        // Scan profiles and job planning (Scan center, M8).
        require(built_in_profiles().size() == 4 && built_in_profiles().front().id == "quick", "Built-in profiles");
        for (const auto& profile : built_in_profiles())
            require(!profile.checks.empty() && profile.built_in, "Built-in profile has checks");
        require(parse_check("network") == CheckKind::network && !parse_check("delete"), "Only known checks parse");
        require(check_name(CheckKind::filesystem) == "filesystem", "Check names round-trip");
        const auto valid = validate_profile("My checks", {"network", "registry", "registry"});
        require(valid.ok && valid.checks.size() == 2 && valid.checks.front() == CheckKind::registry,
                "Custom profile is de-duplicated and ordered");
        require(!validate_profile("   ", {"registry"}).ok, "Blank profile name refused");
        require(!validate_profile(std::string(61, 'n'), {"registry"}).ok, "Long profile name refused");
        require(!validate_profile("bad\nname", {"registry"}).ok, "Control characters refused");
        require(!validate_profile("Empty", {}).ok, "Profile needs a check");
        require(!validate_profile("Unknown", {"format-disk"}).ok, "Unknown check refused");
        const auto jobs = plan_jobs({{CheckKind::network, CheckKind::filesystem, CheckKind::registry, CheckKind::patterns},
                                     {"C:/", "D:/"}, false});
        require(jobs.size() == 6, "Target checks expand per target");
        require(jobs.front().kind == CheckKind::registry && jobs.back().kind == CheckKind::network,
                "Quick checks first, network last");
        require(jobs[1].kind == CheckKind::filesystem && jobs[1].target == "C:/" && jobs[2].target == "D:/",
                "Filesystem per drive");
        require(!jobs[3].skip_reason.empty() && jobs[3].kind == CheckKind::patterns,
                "Unavailable pattern engine is an explicit skip");
        const auto missing = plan_jobs({{CheckKind::filesystem}, {}, true});
        require(missing.size() == 1 && !missing.front().skip_reason.empty(),
                "Missing target is recorded, not silently dropped");
        // Resource governor (M10): workers follow cores, disk type, power and memory.
        constexpr std::uint64_t GiB = 1024ull * 1024 * 1024;
        SystemProfile machine{16, 8, 32 * GiB, 16 * GiB, false, false, DiskKind::solid_state};
        auto plan = plan_resources(machine, WorkPriority::foreground);
        require(plan.hash_workers == 7 && plan.queue_capacity == 28, "SSD uses physical cores minus one");
        machine.physical_cores = 32;
        require(plan_resources(machine, WorkPriority::foreground).hash_workers == 8, "SSD readers are capped");
        machine.target_disk = DiskKind::rotational;
        require(plan_resources(machine, WorkPriority::foreground).hash_workers == 1, "Spinning disk uses one reader");
        machine.target_disk = DiskKind::solid_state;
        require(plan_resources(machine, WorkPriority::background).hash_workers == 2, "Background work stays small");
        machine.on_battery = true;
        require(plan_resources(machine, WorkPriority::foreground).hash_workers == 2, "Battery limits readers");
        machine.on_battery = false;
        machine.free_ram_bytes = 0;
        require(plan_resources(machine, WorkPriority::foreground).hash_workers == 8, "Minimum memory budget still allows readers");
        require(plan_resources(machine, WorkPriority::foreground, {3}).hash_workers <= 3, "Settings override caps workers");
        SystemProfile single{1, 1, GiB, GiB / 2, false, false, DiskKind::unknown};
        require(plan_resources(single, WorkPriority::foreground).hash_workers == 1, "Single core still makes progress");
        require(!plan_resources(single, WorkPriority::foreground).reason.empty(), "Plan explains itself");
        // Notification pop-up policy (M11).
        NoticePreferences prefs;
        require(decide_popup(NoticeKind::findings, NoticeSeverity::warning, prefs, 12 * 60, -1).show, "Default prefs show a pop-up");
        require(!decide_popup(NoticeKind::findings, NoticeSeverity::warning, prefs, 12 * 60, 2000).show, "Pop-ups within 10 s are folded");
        require(decide_popup(NoticeKind::findings, NoticeSeverity::warning, prefs, 12 * 60, kMinPopupGapMs).show, "Gap boundary allows a pop-up");
        prefs.popups[static_cast<std::size_t>(NoticeKind::scan_finished)] = false;
        require(!decide_popup(NoticeKind::scan_finished, NoticeSeverity::info, prefs, 12 * 60, -1).show, "Disabled kind has no pop-up");
        prefs.minimum = NoticeSeverity::high;
        require(!decide_popup(NoticeKind::findings, NoticeSeverity::warning, prefs, 12 * 60, -1).show, "Below minimum severity");
        require(decide_popup(NoticeKind::known_malicious, NoticeSeverity::high, prefs, 12 * 60, -1).show, "High severity passes");
        prefs.quiet_hours = true;
        require(!decide_popup(NoticeKind::known_malicious, NoticeSeverity::high, prefs, 23 * 60, -1).show, "Quiet hours at night");
        require(!decide_popup(NoticeKind::known_malicious, NoticeSeverity::high, prefs, 3 * 60, -1).show, "Quiet hours wrap past midnight");
        require(decide_popup(NoticeKind::known_malicious, NoticeSeverity::high, prefs, 7 * 60, -1).show, "Quiet hours end is exclusive");
        require(in_quiet_hours(60, 0, 120) && !in_quiet_hours(120, 0, 120) && !in_quiet_hours(5, 10, 10), "Quiet-hour ranges");
        require(parse_notice_kind("known_malicious") == NoticeKind::known_malicious && !parse_notice_kind("other"), "Notice kinds parse");
        require(notice_kind_name(NoticeKind::check_failed) == "check_failed", "Notice kind names round-trip");
        // Protected locations: never scanned by space scans (Storage usage, Duplicates).
        {
            using namespace zeroday::protect;
            require(drive_root_folder("Windows") == Reason::windows && drive_root_folder("PROGRAM FILES (X86)") == Reason::installed_program,
                    "Windows and Program Files are protected at a drive root");
            require(drive_root_folder("ProgramData") == Reason::system_data && drive_root_folder("$Recycle.Bin") == Reason::system_data &&
                    drive_root_folder("System Volume Information") == Reason::system_data, "System data folders are protected");
            require(!drive_root_folder("Users") && !drive_root_folder("Games") && !drive_root_folder("Projects"), "User folders are not protected");
            require(drive_root_system_file("pagefile.sys") && drive_root_system_file("HIBERFIL.SYS") && !drive_root_system_file("notes.txt"),
                    "Page and hibernation files are Windows files");
            require(is_cache_folder_name("GPUCache") && is_cache_folder_name("Code Cache") && is_cache_folder_name("Temp") &&
                    !is_cache_folder_name("Documents"), "Cache folder names");
            Exclusions exclusions;
            const std::vector<std::string> keep{"C:/Users/Alex", "C:/Users/Alex/Documents"};
            require(exclusions.add("D:/Games/Steam", Reason::installed_program, keep), "An app's install folder is protected");
            require(!exclusions.add("C://", Reason::installed_program, keep), "A drive root is never excluded");
            require(!exclusions.add("C:/Users", Reason::installed_program, keep), "The Users folder is never excluded");
            require(!exclusions.add("C:/Users/Alex", Reason::installed_program, keep), "The user profile is never excluded");
            require(!exclusions.add("D:/Documents", Reason::installed_program, keep), "A user-data folder at a drive root is never excluded");
            require(exclusions.add("C:/Users/Alex/AppData/Local/Programs/Tool", Reason::installed_program, keep),
                    "A per-user program folder is protected");
            require(!exclusions.add("relative/path", Reason::installed_program, keep), "Relative paths are refused");
            require(exclusions.folder_reason("d:/games/steam/steamapps") == Reason::installed_program, "Inside an install folder, any case");
            require(!exclusions.folder_reason("D:/Games/SteamBackup"), "A sibling with a longer name is not inside");
            require(exclusions.folder_reason("E:/Windows/System32") == Reason::windows, "Windows folder on any drive");
            require(!exclusions.folder_reason("C:/Users/Alex/Videos"), "User folders are scanned");
            require(exclusions.add("D:/Games", Reason::installed_program, keep) && exclusions.roots().size() == 2,
                    "A wider root replaces the roots inside it");
        }
        // Storage usage aggregation (M13).
        {
            using namespace zeroday::storage;
            require(categorize("Movie.MKV", false, false) == Category::videos, "Video by extension, any case");
            require(categorize("setup.exe", true, false) == Category::installers, "Executable in Downloads is an installer");
            require(categorize("setup.exe", false, false) == Category::executables, "Executable elsewhere is a program");
            require(categorize("app.msi", false, false) == Category::installers, "MSI is an installer anywhere");
            require(categorize("photo.jpg", false, true) == Category::system, "Windows folder is System");
            require(categorize("pagefile.sys", false, false) == Category::system, "Page file is System");
            require(categorize("index.ts", false, false) == Category::code, ".ts is code, not video");
            require(categorize("data_0", false, false, true) == Category::cache, "Files in a cache folder are cache");
            require(categorize("helper.exe", false, false, true) == Category::executables, "Programs in a cache folder keep their type");
            require(categorize("setup.TMP", false, false) == Category::cache && categorize("crash.dmp", false, false) == Category::cache,
                    "Temporary extensions are cache");
            require(categorize("install.log", false, false) == Category::logs && categorize("trace.etl", false, false) == Category::logs,
                    "Logs by extension");
            require(category_name(Category::cache) == "cache" && category_label(Category::logs) == "Logs", "New type names");
            require(categorize("README", false, false) == Category::other && categorize(".bashrc", false, false) == Category::other,
                    "No extension is Other");
            require(bucket_for(1023) == Bucket::tiny && bucket_for(1024) == Bucket::small && bucket_for(1024 * 1024) == Bucket::medium,
                    "Bucket boundaries at 1 KiB and 1 MiB");
            require(bucket_for(100ULL * 1024 * 1024) == Bucket::large && bucket_for(1024ULL * 1024 * 1024) == Bucket::huge,
                    "Bucket boundaries at 100 MiB and 1 GiB");
            const std::string drive_root_purpose_for_test(zeroday::protect::drive_root_file_purpose("PAGEFILE.SYS"));
            require(!drive_root_purpose_for_test.empty() && zeroday::protect::drive_root_file_purpose("notes.txt").empty(), "Purpose text for Windows files");
            Analyzer analyzer("C:\\Data", '\\', 3, 2);
            const auto docs = analyzer.add_folder(analyzer.root(), "Docs");
            const auto deep = analyzer.add_folder(docs, "Deep");
            const auto other = analyzer.add_folder(analyzer.root(), "Other");
            analyzer.add_file(docs, "a.pdf", 5000, 8192, 1, Category::documents, 11);
            analyzer.add_file(deep, "b.mp4", 900000, 901120, 2, Category::videos, 12);
            analyzer.add_file(deep, "link-to-b.mp4", 900000, 901120, 2, Category::videos, 12);  // hard link
            analyzer.add_file(other, "c.txt", 10, 4096, 3, Category::documents, 13);
            analyzer.add_file(other, "d.txt", 20, 4096, 4, Category::documents, 14);
            analyzer.add_file(other, "cloud.docx", 70000, 0, 5, Category::documents, 15, true);
            analyzer.add_unreadable(other, "Access denied: not counted");
            analyzer.finish();
            const auto& s = analyzer.summary();
            require(s.total.files == 5 && s.hard_link_duplicates == 1, "Hard-linked file counted once");
            require(s.total.logical_bytes == 975030 && s.total.on_disk_bytes == 917504, "Logical and on-disk totals differ");
            require(s.placeholders == 1 && s.placeholder_logical_bytes == 70000, "Cloud placeholder counted, not on disk");
            require(!s.complete() && s.unreadable_folders == 1, "Unreadable folder makes totals incomplete");
            require(analyzer.folder(docs).total.logical_bytes == 905000 && analyzer.folder(docs).total.files == 2, "Folder totals include sub-folders");
            require(analyzer.folder(analyzer.root()).total.files == 5, "Root total matches summary");
            require(analyzer.path_of(deep) == "C:\\Data\\Docs\\Deep", "Folder paths are rebuilt");
            {
                Analyzer empties("C:\\Data");
                const auto a = empties.add_folder(empties.root(), "A");
                const auto aInner = empties.add_folder(a, "Inner");
                const auto b = empties.add_folder(empties.root(), "B");
                const auto c = empties.add_folder(empties.root(), "C");
                const auto d = empties.add_folder(empties.root(), "D");
                const auto e = empties.add_folder(empties.root(), "E");
                empties.add_file(b, "x.txt", 1, 4096, 1, Category::documents, 1);
                empties.add_skipped_link(c);
                empties.add_protected_folder(d, "Program Files", "Installed programs");
                empties.add_unreadable(e, "Access denied: not counted");
                empties.add_protected_file(empties.root(), "pagefile.sys", 4096, drive_root_purpose_for_test);
                empties.finish();
                const auto list = empties.empty_folders(10);
                require(list.size() == 1 && list[0] == a, "Only truly empty folders, outermost only");
                require(empties.summary().protected_files_skipped == 1 && empties.summary().protected_file_bytes == 4096 &&
                        empties.protected_skipped().size() == 2 && empties.protected_skipped()[1].bytes == 4096,
                        "Windows files at a drive root are reported with their size");
                require(aInner != 0 && empties.summary().protected_folders_skipped == 1 && empties.protected_skipped().size() == 2 &&
                        empties.protected_skipped()[0].path == "C:\\Data\\D\\Program Files", "Protected folders are recorded as skipped");
            }
            const auto top = analyzer.largest_files();
            require(top.size() == 3 && top[0].path == "C:\\Data\\Docs\\Deep\\b.mp4" && top[1].logical_bytes == 70000,
                    "Largest files bounded and sorted");
            require(analyzer.largest_in(Category::documents).size() == 2, "Per-category list bounded");
            require(analyzer.largest_in(Bucket::tiny).size() == 2, "Per-bucket list");
            require(s.categories[static_cast<std::size_t>(Category::documents)].files == 4, "Category totals are not bounded");
            require(s.buckets[static_cast<std::size_t>(Bucket::tiny)].files == 2, "Bucket totals");
            const auto kids = analyzer.children(analyzer.root());
            require(kids.size() == 2 && kids[0] == docs, "Children sorted by size");
            require(analyzer.most_small_files(1).front() == other, "Folder with the most small files");
            require(analyzer.largest_folders(10).size() == 3, "Largest folders exclude the root");
            IdSet ids;
            for (std::uint64_t id = 1; id <= 5000; ++id) require(ids.insert(id * 7919), "New IDs are inserted");
            require(!ids.insert(7919) && ids.insert(0) && ids.size() == 5000, "Duplicate IDs rejected, zero ignored");
        }
        // Duplicate finder policy (M14).
        {
            using namespace zeroday::dupes;
            const Exclusions rules;
            require(exclude_file("a.bin", 0, rules) == Reason::empty, "Empty files are skipped");
            require(exclude_file("a.bin", kDefaultMinimumBytes - 1, rules) == Reason::too_small, "Below the minimum size");
            for (const auto* secret : {".env", ".env.local", "server.PEM", "tls.key", "cert.pfx", "id_rsa", "id_rsa.pub", ".npmrc", ".pypirc", "credentials.json"})
                require(exclude_file(secret, kDefaultMinimumBytes, rules) == Reason::secret, (std::string("Secret excluded: ") + secret).c_str());
            require(exclude_file("environment.txt", kDefaultMinimumBytes, rules) == Reason::none, "Ordinary file included");
            Exclusions open = rules;
            open.secrets = false;
            require(exclude_file(".env", kDefaultMinimumBytes, open) == Reason::none, "Secret rule can be turned off");
            require(exclude_folder("node_modules", false, rules) == Reason::dependency_tree, "node_modules excluded");
            require(exclude_folder("__pycache__", false, rules) == Reason::dependency_tree, "__pycache__ excluded");
            require(exclude_folder(".git", false, rules) == Reason::tool_data && exclude_folder("AppData", false, rules) == Reason::tool_data,
                    "Tool data excluded");
            require(exclude_folder("Windows", true, rules) == Reason::tool_data && exclude_folder("Windows", false, rules) == Reason::none,
                    "Windows only at a drive root");
            require(exclude_folder("Program Files (x86)", true, rules) == Reason::tool_data, "Program Files excluded at a drive root");
            require(exclude_folder("Photos", false, rules) == Reason::none, "Ordinary folder included");
            require(is_project_marker("package.json", false) && is_project_marker(".git", true) && is_project_marker("App.sln", false) &&
                    is_project_marker("build.gradle.kts", false) && is_project_marker("CMakeLists.txt", false), "Project markers");
            require(!is_project_marker(".git", false) && !is_project_marker("notes.json", false), "Not project markers");
            require(is_program_file("qmake.EXE") && is_program_file("Qt6Core.dll") && is_program_file("mod.pyd") &&
                    !is_program_file("photo.jpg") && !is_program_file("base.apk") && !is_program_file("exe"), "Program file extensions");
            require(is_protected_path("C:\\Windows\\System32\\a.dll") && is_protected_path("C:\\Users\\a\\AppData\\x.bin") &&
                    is_protected_path("D:\\code\\node_modules\\x.js") && !is_protected_path("D:\\Photos\\a.jpg"), "Protected paths");
            require(is_disposable_path("C:\\Users\\a\\Downloads\\a.zip") && is_disposable_path("C:\\Users\\a\\Desktop\\a.zip") &&
                    !is_disposable_path("C:\\Users\\a\\Documents\\a.zip") && !is_disposable_path("C:\\Downloads"), "Disposable paths");
            require(wasted_bytes(100, 3) == 200 && wasted_bytes(100, 1) == 0, "Wasted bytes keep one copy");
            const std::vector<Copy> copies{
                {"C:\\Users\\a\\Downloads\\photo.jpg", 3000, 3000, false, false},
                {"D:\\Archive\\2020\\photo.jpg", 1000, 1000, false, false},
                {"D:\\Photos\\photo.jpg", 2000, 500, false, false},
            };
            auto chosen = smart_select(copies, Strategy::keep_newest, {});
            require(chosen.keep == 0 && !chosen.remove[0] && chosen.remove[1] && chosen.remove[2], "Keep newest");
            chosen = smart_select(copies, Strategy::keep_oldest, {});
            require(chosen.keep == 1 && keeps_one(chosen.remove), "Keep oldest");
            chosen = smart_select(copies, Strategy::keep_shortest_path, {});
            require(chosen.keep == 2, "Keep shortest path");
            chosen = smart_select(copies, Strategy::keep_preferred_folder, {"d:/archive"});
            require(chosen.keep == 1, "Keep preferred folder (case-insensitive, either slash)");
            chosen = smart_select(copies, Strategy::remove_from_downloads_first, {});
            require(chosen.keep == 2 && chosen.remove[0], "Remove from Downloads first, newest of the rest kept");
            const std::vector<Copy> tied{{"D:\\b\\x.bin", 5, 5, false, false}, {"D:\\a\\x.bin", 5, 5, false, false}};
            require(smart_select(tied, Strategy::keep_newest, {}).keep == 1, "Lexical path breaks a full tie");
            std::vector<Copy> guarded = copies;
            guarded[1].protected_location = true;
            chosen = smart_select(guarded, Strategy::keep_newest, {});
            require(!chosen.remove[1] && chosen.remove[2] && chosen.reason.find("protected") != std::string::npos,
                    "Protected copies are never pre-selected");
            std::vector<Copy> review = copies;
            for (auto& copy : review) copy.open_finding = true;
            chosen = smart_select(review, Strategy::keep_newest, {});
            require(std::none_of(chosen.remove.begin(), chosen.remove.end(), [](bool r) { return r; }), "Open findings are never pre-selected");
            require(!keeps_one({true, true}) && !keeps_one({}) && keeps_one({true, false}), "Keep-one invariant");
            require(smart_select({copies[0]}, Strategy::keep_newest, {}).remove == std::vector<bool>{false}, "A single copy is kept");
        }
        std::cout << "PASS: counting, hash-history, response gates, file-name heuristics, scan planning, resource and notification policy, storage usage, duplicates\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
