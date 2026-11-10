// System repairs (PLAN.md section 14, M23): the repair allow-list (RestoreHealth with an optional
// local source, sfc /scannow, chkdsk /f and /r), the confirmation rule, the fixed chkdsk answers,
// the stop policy, result reading on recorded sample text and the guided wizard state machine.
// Synthetic text only; no tool is run.
#include "core/maintenance.hpp"
#include "core/repair_wizard.hpp"

#include <algorithm>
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
bool contains(const std::string& text, const std::string& needle) { return text.find(needle) != std::string::npos; }
using Args = std::vector<std::string>;
RepairSource source(SourceKind kind, std::string path, int index) { return {kind, std::move(path), index}; }
} // namespace

int main() {
    {   // Two separate lists: four checks that change nothing, four repairs that do.
        const auto checks_list = allowed_commands();
        const auto repairs = repair_commands();
        check(checks_list.size() == 4 && repairs.size() == 4, "Four checks and four repairs");
        for (const auto& info : repairs) {
            const std::string key(info.key);
            check(info.changes_system && is_repair(info.id), "Repair changes the system: " + key);
            check(info.contacts_windows_update == (info.id == CommandId::dism_restore_health), "Only RestoreHealth contacts Windows Update: " + key);
            check(parse_repair_id(info.key) == info.id && !parse_command_id(info.key) && parse_any_command_id(info.key) == info.id, "Repair key parses only as a repair: " + key);
            check(info.executable.find('\\') == std::string_view::npos && info.executable.find('/') == std::string_view::npos, "Bare file name: " + key);
            check(!resolve_command(info.key, "").command && !resolve_command(info.key, "C").command, "The check resolver never resolves a repair: " + key);
        }
        for (const auto& info : checks_list) {
            check(!info.changes_system && !is_repair(info.id) && !parse_repair_id(info.key), "A check is not a repair: " + std::string(info.key));
            check(!resolve_repair(info.key, "").command && !resolve_repair(info.key, "C").command, "The repair resolver never resolves a check: " + std::string(info.key));
        }
    }
    {   // Exact argument vectors.
        const auto restore = resolve_repair("dism_restore_health", "");
        check(restore.command && restore.command->executable == "dism.exe" && restore.command->repair &&
                  restore.command->arguments == Args{"/Online", "/Cleanup-Image", "/RestoreHealth"}, "RestoreHealth vector without a source");
        const auto wim = resolve_repair("dism_restore_health", "", source(SourceKind::wim, "d:\\sources\\install.wim", 6));
        check(wim.command && wim.command->arguments == Args{"/Online", "/Cleanup-Image", "/RestoreHealth", "/Source:WIM:D:\\sources\\install.wim:6", "/LimitAccess"},
              "WIM source with index and /LimitAccess; drive letter upper-cased");
        const auto esd = resolve_repair("dism_restore_health", "", source(SourceKind::esd, "E:\\sources\\install.esd", 1));
        check(esd.command && esd.command->arguments == Args{"/Online", "/Cleanup-Image", "/RestoreHealth", "/Source:ESD:E:\\sources\\install.esd:1", "/LimitAccess"}, "ESD source");
        const auto folder = resolve_repair("dism_restore_health", "", source(SourceKind::folder, "C:\\mount\\Windows", 0));
        check(folder.command && folder.command->arguments == Args{"/Online", "/Cleanup-Image", "/RestoreHealth", "/Source:C:\\mount\\Windows", "/LimitAccess"}, "Folder source");
        const auto sfc = resolve_repair("sfc_scan_now", "");
        check(sfc.command && sfc.command->executable == "sfc.exe" && sfc.command->arguments == Args{"/scannow"}, "sfc /scannow vector");
        const auto f = resolve_repair("chkdsk_fix", "d");
        check(f.command && f.command->executable == "chkdsk.exe" && f.command->arguments == Args{"D:", "/f"} && f.command->drive == "D", "chkdsk /f vector");
        const auto r = resolve_repair("chkdsk_fix_bad_sectors", "C");
        check(r.command && r.command->arguments == Args{"C:", "/r"}, "chkdsk /r vector");
        check(command_text(*r.command) == "chkdsk.exe C: /r" && command_text(*restore.command) == "dism.exe /Online /Cleanup-Image /RestoreHealth", "Command text");
        for (const auto* x : {&restore, &wim, &esd, &folder, &sfc, &f, &r}) check(arguments_are_plain(*x->command), "Resolved repair is plain: " + command_text(*x->command));
    }
    {   // Anything else is rejected: unknown ids, near misses and injection.
        for (const auto* id : {"", "dism", "restore", "sfc", "sfc_scannow", "chkdsk_r", "chkdsk_repair_bad_sectors", "DISM_RESTORE_HEALTH",
                               "dism_restore_health ", " sfc_scan_now", "sfc_scan_now\n", "sfc_scan_now&calc", "sfc_scan_now;shutdown /r",
                               "chkdsk_fix|format C:", "chkdsk_fix /x", "cmd.exe", "powershell", "C:\\Windows\\System32\\sfc.exe", "..\\sfc.exe",
                               "dism_restore_health /Source:x", "fsutil", "chkntfs", "bcdedit", "shutdown"}) {
            check(!resolve_repair(id, "C").command && !resolve_repair(id, "").command, std::string("Rejected repair id: ") + id);
            check(!parse_repair_id(id), std::string("Not parsed: ") + id);
        }
        check(!resolve_repair(std::string("sfc_scan_now\0x", 14), "").command, "Embedded NUL in id");
    }
    {   // Drives: exactly one letter for chkdsk repairs, none for the others.
        for (const auto* id : {"chkdsk_fix", "chkdsk_fix_bad_sectors"}) {
            for (const auto* drive : {"", "CC", "C:", "C:\\", "c:", "\\\\?\\C:", "\\\\server\\share", "C /f", "C /r", "C /x", "C /f /r", "/f", "-f",
                                      "1", "?", " ", "C ", " C", "C\n", "C&D", "C|D", "C;D", "`C", "$C", "%C%", "\"C\"", "..", "\xC3\x84", "\\\\.\\C:"}) {
                check(!resolve_repair(id, drive).command, std::string(id) + " drive rejected: [" + drive + "]");
            }
            check(!resolve_repair(id, std::string("C\0", 2)).command, std::string(id) + " drive with NUL rejected");
            for (const char letter : {'A', 'C', 'z'}) check(resolve_repair(id, std::string(1, letter)).command.has_value(), std::string(id) + " letter accepted");
        }
        for (const auto* id : {"dism_restore_health", "sfc_scan_now"}) {
            check(!resolve_repair(id, "C").command && !resolve_repair(id, "C:").command, std::string("No drive for ") + id);
        }
        // A source is only for RestoreHealth.
        const auto image = source(SourceKind::wim, "D:\\sources\\install.wim", 1);
        check(!resolve_repair("sfc_scan_now", "", image).command && !resolve_repair("chkdsk_fix", "C", image).command, "A source is refused for sfc and chkdsk");
    }
    {   // Source paths: local, plain characters, right extension and index.
        const std::vector<RepairSource> bad{
            source(SourceKind::wim, "", 1), source(SourceKind::wim, "install.wim", 1), source(SourceKind::wim, "\\\\server\\share\\install.wim", 1),
            source(SourceKind::wim, "\\\\?\\C:\\install.wim", 1), source(SourceKind::wim, "C:install.wim", 1), source(SourceKind::wim, "C:/sources/install.wim", 1),
            source(SourceKind::wim, "C:\\my images\\install.wim", 1), source(SourceKind::wim, "C:\\a\"b\\install.wim", 1), source(SourceKind::wim, "C:\\..\\install.wim", 1),
            source(SourceKind::wim, "C:\\a\\..\\install.wim", 1), source(SourceKind::wim, "C:\\.\\install.wim", 1), source(SourceKind::wim, "C:\\install.wim:1", 1),
            source(SourceKind::wim, "C:\\install.wim /LimitAccess", 1), source(SourceKind::wim, "C:\\x&calc.wim", 1), source(SourceKind::wim, "C:\\x;y.wim", 1),
            source(SourceKind::wim, "C:\\a\\\\install.wim", 1), source(SourceKind::wim, "C:\\install.wi", 1), source(SourceKind::wim, "C:\\install.esd", 1),
            source(SourceKind::wim, "C:\\caf\xC3\xA9\\install.wim", 1), source(SourceKind::wim, "C:\\" + std::string(220, 'a') + ".wim", 1),
            source(SourceKind::wim, "C:\\install.wim", 0), source(SourceKind::wim, "C:\\install.wim", -1), source(SourceKind::wim, "C:\\install.wim", 1000),
            source(SourceKind::esd, "C:\\install.wim", 1), source(SourceKind::esd, "C:\\install.esd", 0), source(SourceKind::folder, "C:\\mount\\Windows", 1),
            source(SourceKind::folder, "C:\\install.wim", 0), source(SourceKind::folder, "C:\\", 0), source(SourceKind::folder, "C:\\mount\\Windows\\", 0),
            source(SourceKind::folder, "C:\\mount\\Windows.", 0), source(SourceKind::folder, "1:\\mount", 0), source(SourceKind::folder, "C:\\%windir%", 0),
            source(SourceKind::folder, "C:\\$Recycle", 0), source(SourceKind::none, "C:\\install.wim", 0), source(SourceKind::none, "", 3),
            source(SourceKind::wim, std::string("C:\\in\0stall.wim", 15), 1)};
        for (const auto& s : bad) {
            check(!source_problem(s).empty(), "Source refused: [" + s.path + "] " + std::to_string(s.index));
            check(!resolve_repair("dism_restore_health", "", s).command, "Source never resolves: [" + s.path + "]");
        }
        check(source_problem(source(SourceKind::wim, "D:\\sources\\install.wim", 999)).empty() && source_problem({}).empty() &&
              source_problem(source(SourceKind::folder, "C:\\RepairSource\\mount_1\\Windows", 0)).empty() &&
              source_problem(source(SourceKind::esd, "F:\\x-y_z.ESD", 2)).empty(), "Good sources accepted");
        check(parse_source_kind("wim") == SourceKind::wim && parse_source_kind("folder") == SourceKind::folder && !parse_source_kind("WIM") &&
              !parse_source_kind("") && !parse_source_kind("url"), "Source kinds parse exactly");
    }
    {   // A tampered repair is never plain.
        const auto base = *resolve_repair("chkdsk_fix", "D").command;
        for (const auto* extra : {"/r", "/x", "/scan", "/spotfix", "/offlinescanandfix", "&& calc", "E:"}) {
            auto bad = base;
            bad.arguments.emplace_back(extra);
            check(!arguments_are_plain(bad), std::string("Extra chkdsk argument rejected: ") + extra);
        }
        auto other = base;
        other.arguments = {"E:", "/f"};
        check(!arguments_are_plain(other), "Arguments naming another drive rejected");
        auto as_check = base;
        as_check.repair = false;
        check(!arguments_are_plain(as_check), "A repair presented as a check is rejected");
        auto read_only = *resolve_command("chkdsk_read_only", "D").command;
        read_only.repair = true;
        check(!arguments_are_plain(read_only), "A check presented as a repair is rejected");
        auto restore = *resolve_repair("dism_restore_health", "", source(SourceKind::wim, "D:\\sources\\install.wim", 1)).command;
        auto swapped = restore;
        swapped.arguments[3] = "/Source:WIM:D:\\other\\install.wim:1";
        check(!arguments_are_plain(swapped), "A source argument that differs from the validated source is rejected");
        auto dropped = restore;
        dropped.arguments.pop_back();
        check(!arguments_are_plain(dropped), "Dropping /LimitAccess is rejected");
        auto spaced = restore;
        spaced.source.path = "D:\\my sources\\install.wim";
        spaced.arguments[3] = "/Source:WIM:D:\\my sources\\install.wim:1";
        check(!arguments_are_plain(spaced), "A source with a space is rejected even if the vector matches");
        auto exe = *resolve_repair("sfc_scan_now", "").command;
        exe.executable = "cmd.exe";
        check(!arguments_are_plain(exe), "Another executable rejected");
        auto id = *resolve_repair("sfc_scan_now", "").command;
        id.id = CommandId::sfc_verify_only;
        check(!arguments_are_plain(id), "A mismatched command id is rejected");
    }
    {   // Disclosures name the exact command, the change, time, network and restart.
        const auto restore = *resolve_repair("dism_restore_health", "").command;
        const auto d = describe_repair(restore, false);
        check(d.command == "dism.exe /Online /Cleanup-Image /RestoreHealth" && d.contacts_windows_update && d.needs_update_ack && !d.needs_restart_ack &&
                  contains(d.network, "Windows Update") && contains(d.network, "Microsoft") && !d.changes.empty() && !d.duration.empty() &&
                  !d.restart.empty() && contains(d.stopping, "Cannot be safely stopped") && contains(d.power, "AC power") && d.answers.empty(),
              "RestoreHealth disclosure");
        const auto local = describe_repair(*resolve_repair("dism_restore_health", "", source(SourceKind::esd, "D:\\x.esd", 1)).command, false);
        check(!local.contacts_windows_update && !local.needs_update_ack && contains(local.network, "/LimitAccess") && contains(local.command, "/Source:ESD:"), "Local source disclosure");
        const auto sfc = describe_repair(*resolve_repair("sfc_scan_now", "").command, false);
        check(!sfc.contacts_windows_update && contains(sfc.network, "does not contact Windows Update") && contains(sfc.stopping, "Cannot be safely stopped") &&
                  contains(sfc.restart, "never restarts"), "sfc disclosure");
        const auto sys = describe_repair(*resolve_repair("chkdsk_fix", "C").command, true);
        check(sys.schedules_at_restart && !sys.may_schedule_at_restart && sys.needs_restart_ack && contains(sys.restart, "chkntfs /x C:") &&
                  contains(sys.restart, "next restart") && contains(sys.restart, "never restarts") && contains(sys.answers, "Y") && !sys.contacts_windows_update,
              "chkdsk on the Windows drive: scheduled, with cancel instructions");
        const auto data = describe_repair(*resolve_repair("chkdsk_fix_bad_sectors", "D").command, false);
        check(!data.schedules_at_restart && data.may_schedule_at_restart && data.needs_restart_ack && contains(data.restart, "chkntfs /x D:") &&
                  contains(data.answers, "N (no)") && contains(data.duration, "Hours") && contains(data.stopping, "first percentage"), "chkdsk /r on another drive");
    }
    {   // The confirmation must match the exact command and carry the required acknowledgements.
        const auto restore = *resolve_repair("dism_restore_health", "").command;
        Confirmation ok{command_text(restore), true, false};
        check(confirmation_problem(restore, false, ok).empty(), "RestoreHealth confirmed with the Windows Update acknowledgement");
        check(!confirmation_problem(restore, false, {}).empty(), "Missing confirmation refused");
        check(!confirmation_problem(restore, false, {command_text(restore), false, true}).empty(), "Missing Windows Update acknowledgement refused");
        check(!confirmation_problem(restore, false, {"dism.exe /Online /Cleanup-Image /ScanHealth", true, true}).empty(), "Confirming another command is refused");
        check(!confirmation_problem(restore, false, {command_text(restore) + " ", true, true}).empty(), "Near-miss confirmation text refused");
        const auto local = *resolve_repair("dism_restore_health", "", source(SourceKind::wim, "D:\\s\\install.wim", 2)).command;
        check(confirmation_problem(local, false, {command_text(local), false, false}).empty(), "A local source needs no Windows Update acknowledgement");
        check(!confirmation_problem(local, false, {command_text(restore), true, false}).empty(), "Confirming the Windows Update form does not cover the local-source form");
        const auto fix = *resolve_repair("chkdsk_fix", "C").command;
        const auto bad = *resolve_repair("chkdsk_fix_bad_sectors", "C").command;
        check(confirmation_problem(fix, true, {command_text(fix), false, true}).empty(), "chkdsk /f confirmed with the restart acknowledgement");
        check(!confirmation_problem(fix, true, {command_text(fix), true, false}).empty(), "chkdsk without the restart acknowledgement refused");
        check(!confirmation_problem(fix, false, {command_text(fix), false, false}).empty(), "chkdsk on another drive also needs the restart acknowledgement");
        check(!confirmation_problem(bad, true, {command_text(fix), false, true}).empty(), "Confirming /f does not start /r");
        check(!confirmation_problem(fix, true, {"chkdsk.exe D: /f", false, true}).empty(), "Confirming another drive is refused");
        const auto read_only = *resolve_command("sfc_verify_only", "").command;
        check(!confirmation_problem(read_only, false, {command_text(read_only), true, true}).empty(), "A check cannot pass as a confirmed repair");
        auto tampered = fix;
        tampered.arguments.emplace_back("/x");
        check(!confirmation_problem(tampered, true, {command_text(tampered), true, true}).empty(), "A tampered repair cannot be confirmed");
    }
    {   // Fixed chkdsk answers: never force a dismount; schedule only what the user confirmed.
        check(chkdsk_answers(CommandId::chkdsk_fix, true) == "Y\r\n" && chkdsk_answers(CommandId::chkdsk_fix_bad_sectors, true) == "Y\r\n", "Windows drive: schedule");
        check(chkdsk_answers(CommandId::chkdsk_fix, false) == "N\r\nY\r\n" && chkdsk_answers(CommandId::chkdsk_fix_bad_sectors, false) == "N\r\nY\r\n", "Other drive: no dismount, then schedule");
        for (const auto id : {CommandId::dism_restore_health, CommandId::sfc_scan_now, CommandId::chkdsk_read_only, CommandId::sfc_verify_only, CommandId::dism_check_health})
            check(chkdsk_answers(id, true).empty() && chkdsk_answers(id, false).empty(), "No stdin answers for other tools");
    }
    {   // Stop policy per tool.
        for (const auto& info : allowed_commands()) check(stop_policy(info.id) == StopPolicy::always, "Checks can always be stopped");
        check(stop_policy(CommandId::dism_restore_health) == StopPolicy::never && stop_policy(CommandId::sfc_scan_now) == StopPolicy::never, "DISM and sfc repairs cannot be stopped");
        check(stop_policy(CommandId::chkdsk_fix) == StopPolicy::until_work_starts && stop_policy(CommandId::chkdsk_fix_bad_sectors) == StopPolicy::until_work_starts,
              "chkdsk repairs only until they start working");
        check(shows_work_started("Progress: 0 of 100 done; Stage: 0%; Total: 0%") && shows_work_started("Gesamt: 5%") && shows_work_started("100%"),
              "A printed percentage means chkdsk is working");
        for (const auto* line : {"The type of the file system is NTFS.", "Volume label is Data.", "10 percent completed.", "%", "% done", ""})
            check(!shows_work_started(line), std::string("Not work yet: ") + line);
    }
    {   // Results as the tools state them.
        const auto restore = [](std::optional<std::uint32_t> code, const Args& lines) { return interpret_result(CommandId::dism_restore_health, code, false, lines); };
        auto r = restore(0, {"The restore operation completed successfully.", "The component store corruption was repaired.", "The operation completed successfully."});
        check(r.outcome == Outcome::repairs_reported && contains(r.text, "corruption was repaired") && !contains(r.text, "healthy"), "DISM repaired");
        r = restore(0, {"The restore operation completed successfully.", "The operation completed successfully."});
        check(r.outcome == Outcome::no_problems_reported && contains(r.text, "did not print that it repaired"), "DISM restore without a repair line");
        r = restore(0x800F081Fu, {"Error: 0x800f081f", "The source files could not be found."});
        check(r.outcome == Outcome::failed && contains(r.text, "0x800F081F") && contains(r.text, "local install image"), "DISM source files not found");
        r = restore(0, {"The component store cannot be repaired."});
        check(r.outcome == Outcome::not_repaired, "DISM cannot repair");
        check(restore(0, {"unrecognised"}).outcome == Outcome::inconclusive, "DISM unknown text is inconclusive");

        const auto sfc = [](std::uint32_t code, const Args& lines) { return interpret_result(CommandId::sfc_scan_now, code, false, lines); };
        check(sfc(0, {"Windows Resource Protection found corrupt files and successfully repaired them."}).outcome == Outcome::repairs_reported, "sfc repaired");
        check(sfc(0, {"Windows Resource Protection found corrupt files but was unable to fix some of them."}).outcome == Outcome::not_repaired, "sfc could not fix some");
        check(sfc(0, {"Windows Resource Protection did not find any integrity violations."}).outcome == Outcome::no_problems_reported, "sfc clean");
        check(sfc(0, {"There is a system repair pending which requires reboot to complete."}).outcome == Outcome::failed, "sfc pending reboot");
        check(sfc(1, {"Windows Resource Protection could not perform the requested operation."}).outcome == Outcome::failed, "sfc could not run");
        check(sfc(0, {}).outcome == Outcome::inconclusive && sfc(7, {}).outcome == Outcome::failed, "sfc without a message");

        const auto chk = [](std::uint32_t code, const Args& lines) { return interpret_result(CommandId::chkdsk_fix, code, false, lines); };
        auto c = chk(0, {"Cannot lock current drive.", "Chkdsk cannot run because the volume is in use by another process.  Would you like to schedule this volume to be checked the next time the system restarts? (Y/N) Y",
                         "This volume will be checked the next time the system restarts."});
        check(c.outcome == Outcome::scheduled_at_restart && contains(c.text, "chkntfs /x") && contains(c.text, "does not restart"), "chkdsk scheduled");
        check(chk(3, {"Chkdsk cannot run because the volume is in use by another process."}).outcome == Outcome::failed, "chkdsk in use and not scheduled");
        check(chk(0, {}).outcome == Outcome::no_problems_reported && chk(1, {}).outcome == Outcome::repairs_reported, "chkdsk 0 and 1 as documented");
        check(chk(2, {}).outcome == Outcome::inconclusive && chk(3, {}).outcome == Outcome::failed && chk(42, {}).outcome == Outcome::failed, "chkdsk 2, 3, undocumented");
        check(chk(3, {"Windows found problems with the file system."}).outcome == Outcome::not_repaired, "chkdsk 3 with problems is not repaired");
        const auto stopped = interpret_result(CommandId::chkdsk_fix_bad_sectors, 1, true, {});
        check(stopped.outcome == Outcome::cancelled && contains(stopped.text, "nothing was repaired"), "chkdsk stopped before work");
        check(interpret_result(CommandId::sfc_scan_now, std::nullopt, false, {}).outcome == Outcome::not_started, "Repair not started");
        for (const auto o : {Outcome::repairs_reported, Outcome::not_repaired, Outcome::scheduled_at_restart})
            check(parse_outcome(outcome_name(o)) == o, "Repair outcome names round-trip: " + std::string(outcome_name(o)));
        check(!parse_outcome("fixed") && !parse_outcome("healthy") && !parse_outcome("repaired"), "No fixed/healthy outcome");
    }
    {   // Wizard: clean path. Nothing runs without begin(); a repair step that is not needed is skipped.
        RepairWizard w;
        check(!w.active() && !w.begin(CommandId::dism_check_health), "An inactive wizard starts nothing");
        w.start();
        check(w.active() && w.current() == WizardStep::check_health && w.status(WizardStep::check_health).state == StepState::ready, "Starts at CheckHealth, ready");
        check(!w.begin(CommandId::dism_scan_health) && !w.begin(CommandId::sfc_scan_now) && !w.begin(CommandId::dism_restore_health), "Only the current step's command can begin");
        check(w.begin(CommandId::dism_check_health) && !w.can_skip() && !w.skip() && !w.begin(CommandId::dism_check_health), "Running step cannot be skipped or begun twice");
        w.record(Outcome::no_problems_reported);
        check(w.current() == WizardStep::scan_health && w.status(WizardStep::scan_health).state == StepState::ready, "ScanHealth is next and only ready (not started)");
        check(w.begin(CommandId::dism_scan_health), "ScanHealth begins on click");
        w.record(Outcome::no_problems_reported);
        check(w.status(WizardStep::restore_health).state == StepState::skipped && contains(w.status(WizardStep::restore_health).note, "Not needed") &&
                  w.current() == WizardStep::sfc_scan_now, "RestoreHealth skipped when DISM reported no corruption");
        check(!w.begin(CommandId::dism_restore_health) && w.begin(CommandId::sfc_scan_now), "sfc /scannow is the current step");
        w.record(Outcome::repairs_reported);
        check(w.current() == WizardStep::recheck && w.begin(CommandId::sfc_verify_only), "Re-check with sfc /verifyonly");
        w.record(Outcome::no_problems_reported);
        check(w.finished() && w.current() == WizardStep::summary && !w.can_skip() && !w.begin(CommandId::sfc_verify_only), "Summary reached; nothing more to run");
        check(w.restart_suggested() && w.repairs_ran(), "Restart suggested after a repair ran");
        const auto lines = w.summary_lines();
        check(lines.size() == 6 && contains(lines[2], "skipped") && contains(lines[3], "reported repairs") && contains(lines.back(), "does not restart"), "Summary lines");
        for (const auto& s : w.steps()) check(s.state != StepState::running, "No step left running");
    }
    {   // Wizard: corruption reported, failures and explicit skips.
        RepairWizard w;
        w.start();
        w.begin(CommandId::dism_check_health);
        w.record(Outcome::problems_reported);
        w.begin(CommandId::dism_scan_health);
        w.record(Outcome::inconclusive);
        check(w.corruption_reported() && w.current() == WizardStep::restore_health && w.status(WizardStep::restore_health).state == StepState::ready &&
                  contains(w.status(WizardStep::restore_health).note, "reported a component store problem"), "RestoreHealth suggested after reported corruption");
        check(w.begin(CommandId::dism_restore_health), "RestoreHealth begins on click");
        w.record(Outcome::failed);
        check(w.current() == WizardStep::restore_health && w.status(WizardStep::restore_health).state == StepState::needs_attention, "A failed repair stays current");
        w.record(Outcome::repairs_reported);
        check(w.status(WizardStep::restore_health).state == StepState::needs_attention, "A result without a running step is ignored");
        check(w.begin(CommandId::dism_restore_health), "A failed step can be run again");
        w.abort_begin();
        check(w.status(WizardStep::restore_health).state == StepState::needs_attention, "A run that did not start restores the previous state");
        check(w.skip() && w.status(WizardStep::restore_health).state == StepState::skipped && w.current() == WizardStep::sfc_scan_now, "Explicit skip moves on");
        check(w.skip() && w.current() == WizardStep::recheck && w.skip() && w.finished(), "Every remaining step can be skipped explicitly");
        check(!w.restart_suggested() && !w.repairs_ran(), "No restart suggested when no repair ran");
        const auto lines = w.summary_lines();
        check(lines.size() == 5 && contains(lines[3], "skipped") && contains(lines[4], "skipped"), "Skipped steps are listed as skipped, not clean");
        w.reset();
        check(!w.active() && w.status(WizardStep::check_health).state == StepState::waiting, "Reset clears the wizard");
    }
    {   // Wizard: checks without a result leave the repair decision to the user.
        RepairWizard w;
        w.start();
        w.begin(CommandId::dism_check_health);
        w.record(Outcome::cancelled);
        check(w.status(WizardStep::check_health).state == StepState::needs_attention && w.current() == WizardStep::check_health, "A stopped check stays current");
        w.skip();
        w.begin(CommandId::dism_scan_health);
        w.record(Outcome::not_started);
        w.skip();
        check(w.current() == WizardStep::restore_health && w.status(WizardStep::restore_health).state == StepState::ready &&
                  contains(w.status(WizardStep::restore_health).note, "no clear answer") && !w.corruption_reported(), "Unknown state: RestoreHealth offered, not assumed");
        check(w.begin(CommandId::dism_restore_health), "The user may run it");
        w.record(Outcome::no_problems_reported);
        check(w.current() == WizardStep::sfc_scan_now && w.repairs_ran(), "Then sfc /scannow");
        check(wizard_command(WizardStep::summary) == std::nullopt && wizard_command(WizardStep::recheck) == CommandId::sfc_verify_only &&
                  wizard_step_name(WizardStep::sfc_scan_now) == "sfc_scan_now" && step_state_name(StepState::needs_attention) == "needs_attention", "Names");
    }
    std::cout << checks << " repair policy checks; " << failures << " failures\n";
    return failures ? 1 : 0;
}
