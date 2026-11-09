#include "core/domain.hpp"
#include "core/file_rules.hpp"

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
        std::cout << "PASS: counting, hash-history semantics, response gates and file-name heuristics\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
