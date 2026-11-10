// System health allow-list (PLAN.md section 14, M22): only four read-only commands can be resolved;
// everything else is rejected. Also exit-code/output interpretation on recorded sample text, progress
// parsing and the UTF-16 / UTF-8 / legacy output decoder. Synthetic text only; no tool is run.
#include "core/maintenance.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace zeroday::maintenance;

namespace {
int failures = 0;
int checks = 0;
void check(bool condition, const std::string& name) {
    ++checks;
    if (!condition) { std::cerr << "FAIL: " << name << "\n"; ++failures; }
}

std::string utf16(const std::string& ascii, bool bom) {
    std::string out;
    if (bom) out += "\xFF\xFE";
    for (const char c : ascii) {
        out.push_back(c);
        out.push_back('\0');
    }
    return out;
}

std::vector<std::string> decode(const std::vector<std::string>& chunks, OutputDecoder* decoder = nullptr) {
    OutputDecoder local;
    OutputDecoder& d = decoder ? *decoder : local;
    std::vector<std::string> lines;
    const auto sink = [&](std::string&& line) { lines.push_back(std::move(line)); };
    for (const auto& chunk : chunks) d.feed(chunk, sink);
    d.finish(sink);
    return lines;
}
} // namespace

int main() {
    {   // The allow-list is exactly these four read-only commands.
        const auto list = allowed_commands();
        check(list.size() == 4, "Four commands");
        for (const auto& info : list) {
            check(!info.changes_system && !info.contacts_windows_update, std::string("Read-only, local: ") + std::string(info.key));
            check(info.executable.find('\\') == std::string_view::npos && info.executable.find('/') == std::string_view::npos,
                  "Executable is a bare file name");
            check(parse_command_id(info.key) == info.id, "Key round-trips");
        }
        const auto a = resolve_command("dism_check_health", "");
        check(a.command && a.command->executable == "dism.exe" &&
              a.command->arguments == std::vector<std::string>{"/Online", "/Cleanup-Image", "/CheckHealth"}, "CheckHealth vector");
        const auto b = resolve_command("dism_scan_health", "");
        check(b.command && b.command->arguments == std::vector<std::string>{"/Online", "/Cleanup-Image", "/ScanHealth"}, "ScanHealth vector");
        const auto c = resolve_command("sfc_verify_only", "");
        check(c.command && c.command->executable == "sfc.exe" && c.command->arguments == std::vector<std::string>{"/verifyonly"}, "sfc vector");
        const auto d = resolve_command("chkdsk_read_only", "c");
        check(d.command && d.command->executable == "chkdsk.exe" && d.command->arguments == std::vector<std::string>{"C:"} && d.command->drive == "C",
              "chkdsk vector uses the upper-case letter and no switches");
        check(command_text(*d.command) == "chkdsk.exe C:", "Command text");
        check(command_text(*a.command) == "dism.exe /Online /Cleanup-Image /CheckHealth", "DISM command text");
        for (const auto* r : {&a, &b, &c, &d}) check(arguments_are_plain(*r->command), "Resolved arguments are plain");
    }
    {   // Anything off the list is rejected: unknown ids, repair commands, near misses, injection.
        for (const auto* id : {"", "dism", "dism_restore_health", "sfc_scannow", "chkdsk_fix", "chkdsk_repair_bad_sectors", "DISM_CHECK_HEALTH",
                               "dism_check_health ", " dism_check_health", "dism_check_health\n", "dism_check_health&calc", "dism.exe", "cmd.exe",
                               "powershell", "..\\..\\Windows\\System32\\cmd.exe", "C:\\Windows\\System32\\dism.exe", "dism_check_health /RestoreHealth",
                               "sfc_verify_only;sfc /scannow", "chkdsk_read_only|whoami"}) {
            const auto r = resolve_command(id, "C");
            check(!r.command && !r.problem.empty(), std::string("Rejected id: ") + id);
            check(!parse_command_id(id), std::string("Not parsed: ") + id);
        }
        check(!resolve_command(std::string("chkdsk_read_only\0x", 18), "C").command, "Embedded NUL in id");
    }
    {   // chkdsk needs exactly one letter; other commands take none.
        for (const auto* drive : {"", "CC", "C:", "C:\\", "C:/", "c:", "\\\\?\\C:", "\\\\server\\share", "//server/share", "C: /f", "C /f", "C /r", "C /x",
                                  "C /scan", "/f", "-f", "1", "?", " ", "C ", " C", "C\n", "C&D", "C|D", "C;D", "C>x", "`C", "$C", "%C%", "\"C\"", "'C'",
                                  "..", ".", "C:..", "\xC3\x84", "\xEF\xBC\xA3", "CD", "Volume{1234}", "\\\\.\\C:"}) {
            const std::string text(drive);
            const auto r = resolve_command("chkdsk_read_only", text);
            check(!r.command, "chkdsk drive rejected: [" + text + "]");
            check(!drive_letter_problem(text).empty() || text.empty(), "Drive problem reported: [" + text + "]");
        }
        check(!resolve_command("chkdsk_read_only", std::string("C\0", 2)).command, "Drive with embedded NUL rejected");
        check(!resolve_command("chkdsk_read_only", "").command, "chkdsk needs a drive");
        for (const char letter : {'A', 'C', 'Z', 'a', 'z'}) {
            const auto r = resolve_command("chkdsk_read_only", std::string(1, letter));
            check(r.command && r.command->arguments.size() == 1 && r.command->arguments[0].size() == 2 && r.command->arguments[0][1] == ':',
                  std::string("Single letter accepted: ") + letter);
        }
        for (const auto* id : {"dism_check_health", "dism_scan_health", "sfc_verify_only"}) {
            check(!resolve_command(id, "C").command, std::string("A drive is refused for ") + id);
            check(!resolve_command(id, "C:").command, std::string("A drive-like value is refused for ") + id);
        }
    }
    {   // A tampered resolved command is not "plain": extra arguments, repair switches, other drives.
        auto base = *resolve_command("chkdsk_read_only", "D").command;
        check(arguments_are_plain(base), "Untouched command is plain");
        for (const auto* extra : {"/f", "/r", "/x", "/scan", "/spotfix", "/offlinescanandfix", "&& calc", "D:\\"}) {
            auto bad = base;
            bad.arguments.emplace_back(extra);
            check(!arguments_are_plain(bad), std::string("Extra argument rejected: ") + extra);
        }
        auto repair = base;
        repair.arguments = {"D:", "/f"};
        check(!arguments_are_plain(repair), "chkdsk /f rejected");
        auto other = base;
        other.arguments = {"E:"};
        check(!arguments_are_plain(other), "Arguments naming another drive rejected");
        auto dism = *resolve_command("dism_check_health", "").command;
        dism.arguments = {"/Online", "/Cleanup-Image", "/RestoreHealth"};
        check(!arguments_are_plain(dism), "DISM /RestoreHealth rejected");
        dism.arguments = {"/Online", "/Cleanup-Image", "/CheckHealth", "/Source:C:\\x"};
        check(!arguments_are_plain(dism), "DISM /Source rejected");
        auto sfc = *resolve_command("sfc_verify_only", "").command;
        sfc.arguments = {"/scannow"};
        check(!arguments_are_plain(sfc), "sfc /scannow rejected");
        sfc = *resolve_command("sfc_verify_only", "").command;
        sfc.executable = "cmd.exe";
        check(!arguments_are_plain(sfc), "A different executable rejected");
        sfc.executable = "C:\\Windows\\System32\\sfc.exe";
        check(!arguments_are_plain(sfc), "A path instead of a file name rejected");
        sfc = *resolve_command("sfc_verify_only", "").command;
        sfc.key = "unknown";
        check(!arguments_are_plain(sfc), "Unknown key rejected");
    }
    {   // Results come from the exit code and the tool's own words.
        const auto dism_clean = interpret_result(CommandId::dism_check_health, 0, false,
                                                 {"Deployment Image Servicing and Management tool", "No component store corruption detected.", "The operation completed successfully."});
        check(dism_clean.outcome == Outcome::no_problems_reported && dism_clean.text.find("no component store corruption") != std::string::npos, "DISM clean");
        check(dism_clean.text.find("fixed") == std::string::npos && dism_clean.text.find("healthy") == std::string::npos, "DISM clean never says fixed or healthy");
        const auto dism_bad = interpret_result(CommandId::dism_scan_health, 0, false, {"The component store is repairable.", "The operation completed successfully."});
        check(dism_bad.outcome == Outcome::problems_reported && dism_bad.text.find("Nothing was repaired") != std::string::npos, "DISM repairable");
        const auto dism_fail = interpret_result(CommandId::dism_check_health, 740, false, {"Error: 740", "Elevated permissions are required to run DISM."});
        check(dism_fail.outcome == Outcome::failed && dism_fail.text.find("740") != std::string::npos && dism_fail.text.find("Elevated") != std::string::npos, "DISM needs elevation");
        check(interpret_result(CommandId::dism_check_health, 0, false, {"nothing recognisable"}).outcome == Outcome::inconclusive, "Unknown DISM text is inconclusive");
        const auto dism_code = interpret_result(CommandId::dism_scan_health, 0x800F081Fu, false, {});
        check(dism_code.outcome == Outcome::failed && dism_code.text.find("0x800F081F") != std::string::npos, "Hex exit code shown");

        check(interpret_result(CommandId::sfc_verify_only, 0, false, {"Windows Resource Protection did not find any integrity violations."}).outcome == Outcome::no_problems_reported, "sfc clean");
        const auto sfc_bad = interpret_result(CommandId::sfc_verify_only, 0, false, {"Windows Resource Protection found integrity violations.", "Details are included in the CBS.Log"});
        check(sfc_bad.outcome == Outcome::problems_reported && sfc_bad.text.find("CBS.log") != std::string::npos, "sfc violations");
        check(interpret_result(CommandId::sfc_verify_only, 1, false, {"Windows Resource Protection could not perform the requested operation."}).outcome == Outcome::failed, "sfc could not run");
        check(interpret_result(CommandId::sfc_verify_only, 0, false, {"There is a system repair pending which requires reboot to complete."}).outcome == Outcome::failed, "sfc repair pending");
        check(interpret_result(CommandId::sfc_verify_only, 5, false, {}).outcome == Outcome::failed, "sfc undocumented code without message fails");
        check(interpret_result(CommandId::sfc_verify_only, 0, false, {}).outcome == Outcome::inconclusive, "sfc exit 0 without a message is inconclusive");

        check(interpret_result(CommandId::chkdsk_read_only, 0, false, {}).outcome == Outcome::no_problems_reported, "chkdsk 0");
        check(interpret_result(CommandId::chkdsk_read_only, 1, false, {}).outcome == Outcome::problems_reported, "chkdsk 1 is reported as the tool documents");
        check(interpret_result(CommandId::chkdsk_read_only, 2, false, {}).outcome == Outcome::inconclusive, "chkdsk 2 is not an error report");
        check(interpret_result(CommandId::chkdsk_read_only, 3, false, {}).outcome == Outcome::failed, "chkdsk 3 without a message");
        check(interpret_result(CommandId::chkdsk_read_only, 3, false, {"Windows found problems with the file system."}).outcome == Outcome::problems_reported, "chkdsk 3 with problems");
        check(interpret_result(CommandId::chkdsk_read_only, 3, false, {"Windows has scanned the file system and found no problems."}).outcome == Outcome::no_problems_reported, "chkdsk 3 says no problems");
        check(interpret_result(CommandId::chkdsk_read_only, 9, false, {}).outcome == Outcome::failed, "chkdsk undocumented code fails");

        const auto stopped = interpret_result(CommandId::dism_scan_health, 1, true, {"No component store corruption detected."});
        check(stopped.outcome == Outcome::cancelled && stopped.text.find("no result") != std::string::npos, "Cancelled wins over any partial text");
        check(interpret_result(CommandId::sfc_verify_only, std::nullopt, false, {}).outcome == Outcome::not_started, "Not started");
        check(parse_outcome(outcome_name(Outcome::inconclusive)) == Outcome::inconclusive && !parse_outcome("fixed"), "Outcome names round-trip");
    }
    {   // Progress parsing on recorded sample lines.
        check(parse_progress("[==========================100.0%==========================]") == 100, "DISM 100");
        check(parse_progress("[===                        6.5%                           ]") == 6, "DISM 6.5");
        check(parse_progress("[                           0.0%                           ]") == 0, "DISM 0");
        check(parse_progress("Verification 45% complete.") == 45, "sfc");
        check(parse_progress("Progress: 3456 of 100000 done; Stage: 3%; Total: 12%") == 12, "chkdsk total");
        check(parse_progress("37 percent completed.") == 37, "chkdsk percent completed");
        check(!parse_progress("Stage 1: Examining basic file system structure ..."), "Stage line is not progress");
        check(!parse_progress("Beginning system scan.  This process will take some time."), "Plain line is not progress");
        check(!parse_progress("100% of the files were scanned") , "A bare percent in prose is not progress");
        check(!parse_progress("") && !parse_progress("%") && !parse_progress("[%]"), "Degenerate lines");
        check(parse_progress("Verification 999% complete.") == std::nullopt, "Absurd percentage ignored");
    }
    {   // Decoder: UTF-8, UTF-16 with and without BOM, chunk boundaries, bare CR, legacy bytes.
        check(decode({"Hello\r\nWorld\n"}) == std::vector<std::string>{"Hello", "World"}, "UTF-8 lines");
        check(decode({"[==  10.0%  ]\r[==  20.0%  ]\r[==  30.0%  ]\r\n"}).size() == 3, "Bare CR redraw lines are separate");
        check(decode({"a\r\r\n\r\n\r\nb"}) == std::vector<std::string>{"a", "b"}, "Empty lines are dropped");
        const auto wide = utf16("Beginning system scan.\r\r\nVerification 5% complete.\r\r\n", true);
        OutputDecoder bom;
        check(decode({wide}, &bom) == std::vector<std::string>{"Beginning system scan.", "Verification 5% complete."} && bom.utf16(), "UTF-16 with BOM");
        OutputDecoder bare;
        check(decode({utf16("Windows Resource Protection did not find any integrity violations.\r\n", false)}, &bare) ==
                  std::vector<std::string>{"Windows Resource Protection did not find any integrity violations."} && bare.utf16(), "UTF-16 without BOM");
        // Split at every byte position, including inside a code unit.
        const auto whole = utf16("Line one\r\nLine two\r\n", true);
        bool all_same = true;
        for (std::size_t split = 1; split < whole.size(); ++split)
            if (decode({whole.substr(0, split), whole.substr(split)}) != std::vector<std::string>{"Line one", "Line two"}) all_same = false;
        check(all_same, "UTF-16 chunks may split anywhere");
        std::string one_byte_at_a_time;
        std::vector<std::string> bytes;
        for (const char c : whole) bytes.emplace_back(1, c);
        check(decode(bytes) == std::vector<std::string>{"Line one", "Line two"}, "UTF-16 one byte at a time");
        std::vector<std::string> narrow_bytes;
        for (const char c : std::string("Plain text\r\nNext\r\n")) narrow_bytes.emplace_back(1, c);
        check(decode(narrow_bytes) == std::vector<std::string>{"Plain text", "Next"}, "UTF-8 one byte at a time");
        // Non-ASCII UTF-16 including a surrogate pair (U+1F600) and U+00E9.
        const std::string emoji("\xFF\xFE" "\xE9\x00" "\x3D\xD8\x00\xDE" "\r\x00\n\x00", 12);
        const auto lines = decode({emoji});
        check(lines.size() == 1 && lines[0] == "\xC3\xA9\xF0\x9F\x98\x80", "UTF-16 surrogate pair decodes to UTF-8");
        check(decode({"\xEF\xBB\xBF" "caf\xC3\xA9\r\n"}) == std::vector<std::string>{"caf\xC3\xA9"}, "UTF-8 with BOM");
        check(decode({"caf\xC3\xA9\n"}) == std::vector<std::string>{"caf\xC3\xA9"}, "Valid UTF-8 is kept");
        check(decode({"caf\xE9\n"}) == std::vector<std::string>{"caf\xC3\xA9"}, "Legacy bytes fall back to Latin-1 by default");
        OutputDecoder oem([](std::string_view text) { return std::string("[oem:") + std::string(text) + "]"; });
        check(decode({"bad \xFF byte\n"}, &oem) == std::vector<std::string>{"[oem:bad \xFF byte]"}, "Legacy decoder is used for invalid UTF-8");
        check(decode({"no newline at the end"}) == std::vector<std::string>{"no newline at the end"}, "Last line without a newline");
        check(decode({"ctl\x01\x02 chars\t\r\n"}) == std::vector<std::string>{"ctl   chars"}, "Control characters become spaces and trailing blanks are trimmed");
        check(decode({"x"}) == std::vector<std::string>{"x"} && decode({""}).empty() && decode({}).empty(), "Tiny and empty streams");
        OutputDecoder shortener({}, 20);
        const auto cut = decode({std::string(500, 'a') + "\nnext\n"}, &shortener);
        check(cut.size() == 2 && cut[0].size() < 60 && cut[0].find("[line shortened]") != std::string::npos && cut[1] == "next", "Long lines are bounded");
        const std::string lone_high("\xFF\xFE" "\x3D\xD8" "A\x00", 6);
        check(decode({lone_high}).size() == 1, "A lone surrogate does not break decoding");
        const std::string junk("\x00\x00\x00\x01\x02\xFF\xFE\x00", 8);
        (void)decode({junk});
        check(true, "Binary junk does not crash");
    }
    std::cout << checks << " maintenance policy checks; " << failures << " failures\n";
    return failures ? 1 : 0;
}
