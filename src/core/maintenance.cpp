#include "core/maintenance.hpp"

#include <algorithm>
#include <array>
#include <cctype>

namespace zeroday::maintenance {
namespace {

constexpr std::array<CommandInfo, 4> kCommands{{
    {CommandId::dism_check_health, "dism_check_health", "Component store quick check",
     "DISM /Online /Cleanup-Image /CheckHealth. Reads the flags Windows already recorded; takes seconds.",
     "dism.exe", false, false, false},
    {CommandId::dism_scan_health, "dism_scan_health", "Component store full scan",
     "DISM /Online /Cleanup-Image /ScanHealth. Scans the component store without repairing; can take many minutes.",
     "dism.exe", false, false, false},
    {CommandId::sfc_verify_only, "sfc_verify_only", "System file check (verify only)",
     "sfc /verifyonly. Compares protected system files with Windows' own copies and repairs nothing.",
     "sfc.exe", false, false, false},
    {CommandId::chkdsk_read_only, "chkdsk_read_only", "Disk check (read-only)",
     "chkdsk X: with no repair switches. Reports file system problems on one local drive and fixes nothing.",
     "chkdsk.exe", true, false, false},
}};

constexpr std::array<CommandInfo, 4> kRepairs{{
    {CommandId::dism_restore_health, "dism_restore_health", "Repair component store",
     "DISM /Online /Cleanup-Image /RestoreHealth. Replaces damaged files in the Windows component store. Downloads "
     "replacement files from Windows Update unless you choose a local install image.",
     "dism.exe", false, true, true},
    {CommandId::sfc_scan_now, "sfc_scan_now", "Repair system files",
     "sfc /scannow. Checks protected Windows files and replaces damaged ones from the component store.",
     "sfc.exe", false, true, false},
    {CommandId::chkdsk_fix, "chkdsk_fix", "Fix disk errors",
     "chkdsk X: /f. Fixes file system errors on one local drive. A drive in use (always the Windows drive) is "
     "checked at the next restart instead.",
     "chkdsk.exe", true, true, false},
    {CommandId::chkdsk_fix_bad_sectors, "chkdsk_fix_bad_sectors", "Fix errors and scan for bad sectors",
     "chkdsk X: /r. Everything /f does, plus reads every sector and recovers readable data from bad ones. Can take hours.",
     "chkdsk.exe", true, true, false},
}};

char lower(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }

bool has(std::string_view text, std::string_view needle) {
    if (needle.empty() || text.size() < needle.size()) return false;
    return std::search(text.begin(), text.end(), needle.begin(), needle.end(),
                       [](char a, char b) { return lower(a) == lower(b); }) != text.end();
}
bool any_line_has(const std::vector<std::string>& lines, std::string_view needle) {
    return std::any_of(lines.begin(), lines.end(), [&](const std::string& l) { return has(l, needle); });
}

std::string hex(std::uint32_t value) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string text = "0x";
    for (int shift = 28; shift >= 0; shift -= 4) text.push_back(digits[(value >> shift) & 0xF]);
    return text;
}

std::string last_error_line(const std::vector<std::string>& lines) {
    // The newest line that mentions an error, plus the line after it (DISM prints the reason there).
    for (std::size_t i = lines.size(); i-- > 0;) {
        if (!has(lines[i], "error")) continue;
        std::string text = lines[i];
        if (i + 1 < lines.size()) text += " " + lines[i + 1];
        return text.size() > 300 ? text.substr(0, 300) : text;
    }
    return {};
}

enum class Said { nothing, clean, problems, failed };

Said dism_said(const std::vector<std::string>& lines) {
    if (any_line_has(lines, "No component store corruption detected")) return Said::clean;
    if (any_line_has(lines, "component store is repairable") || any_line_has(lines, "component store cannot be repaired"))
        return Said::problems;
    return Said::nothing;
}
Said sfc_said(const std::vector<std::string>& lines) {
    if (any_line_has(lines, "did not find any integrity violations")) return Said::clean;
    if (any_line_has(lines, "found integrity violations") || any_line_has(lines, "found corrupt files")) return Said::problems;
    if (any_line_has(lines, "could not perform the requested operation") || any_line_has(lines, "system repair pending"))
        return Said::failed;
    return Said::nothing;
}
Said chkdsk_said(const std::vector<std::string>& lines) {
    if (any_line_has(lines, "found no problems")) return Said::clean;
    if (any_line_has(lines, "found problems") || any_line_has(lines, "errors found") ||
        any_line_has(lines, "corruption in the file system") || any_line_has(lines, "found one or more errors"))
        return Said::problems;
    return Said::nothing;
}

bool valid_utf8(std::string_view text) {
    std::size_t i = 0;
    while (i < text.size()) {
        const auto c = static_cast<unsigned char>(text[i]);
        std::size_t extra = 0;
        if (c < 0x80) extra = 0;
        else if (c >= 0xC2 && c <= 0xDF) extra = 1;
        else if (c >= 0xE0 && c <= 0xEF) extra = 2;
        else if (c >= 0xF0 && c <= 0xF4) extra = 3;
        else return false;
        if (i + extra >= text.size() && extra != 0) return false;
        for (std::size_t k = 1; k <= extra; ++k)
            if ((static_cast<unsigned char>(text[i + k]) & 0xC0) != 0x80) return false;
        i += extra + 1;
    }
    return true;
}

std::string latin1_to_utf8(std::string_view text) {
    std::string out;
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x80) {
            out.push_back(c);
        } else {
            out.push_back(static_cast<char>(0xC0 | (u >> 6)));
            out.push_back(static_cast<char>(0x80 | (u & 0x3F)));
        }
    }
    return out;
}

} // namespace

std::span<const CommandInfo> allowed_commands() { return kCommands; }
std::span<const CommandInfo> repair_commands() { return kRepairs; }

const CommandInfo& command_info(CommandId id) {
    for (const auto& info : kCommands)
        if (info.id == id) return info;
    for (const auto& info : kRepairs)
        if (info.id == id) return info;
    return kCommands[0];
}

bool is_repair(CommandId id) {
    return std::any_of(kRepairs.begin(), kRepairs.end(), [id](const CommandInfo& info) { return info.id == id; });
}

std::optional<CommandId> parse_command_id(std::string_view key) {
    for (const auto& info : kCommands)
        if (info.key == key) return info.id;
    return std::nullopt;
}

std::optional<CommandId> parse_repair_id(std::string_view key) {
    for (const auto& info : kRepairs)
        if (info.key == key) return info.id;
    return std::nullopt;
}

std::optional<CommandId> parse_any_command_id(std::string_view key) {
    if (const auto id = parse_command_id(key)) return id;
    return parse_repair_id(key);
}

std::optional<SourceKind> parse_source_kind(std::string_view name) {
    for (const auto kind : {SourceKind::none, SourceKind::wim, SourceKind::esd, SourceKind::folder})
        if (source_kind_name(kind) == name) return kind;
    return std::nullopt;
}

std::string_view source_kind_name(SourceKind kind) {
    switch (kind) {
    case SourceKind::none: return "none";
    case SourceKind::wim: return "wim";
    case SourceKind::esd: return "esd";
    case SourceKind::folder: return "folder";
    }
    return "none";
}

std::string source_problem(const RepairSource& source) {
    if (source.kind == SourceKind::none)
        return source.path.empty() && source.index == 0 ? std::string() : "No source was chosen, so no path or index may be given.";
    const auto& path = source.path;
    if (path.empty()) return "Choose the install image or the Windows folder of a mounted image.";
    if (path.size() > 200) return "The source path is longer than 200 characters.";
    const auto letter = static_cast<unsigned char>(path[0]);
    if (path.size() < 4 || !((letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z')) || path[1] != ':' || path[2] != '\\')
        return "The source must be on a local drive and start with a drive letter, such as D:\\sources\\install.wim.";
    for (std::size_t i = 3; i < path.size(); ++i) {
        const auto c = static_cast<unsigned char>(path[i]);
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '\\' || c == '.' || c == '_' || c == '-';
        if (!ok)
            return "The source path contains a space or a character this app does not pass to DISM. Copy the image to a "
                   "simple folder such as C:\\RepairSource\\install.wim and choose it there.";
    }
    // Components: none empty (no "\\" or trailing "\"), none "." or "..", none ending with '.'.
    std::size_t begin = 3;
    while (begin <= path.size()) {
        const auto end = std::min(path.find('\\', begin), path.size());
        const std::string_view part(path.data() + begin, end - begin);
        if (part.empty()) return "The source path has an empty folder name.";
        if (part == "." || part == ".." || part.back() == '.') return "The source path must not contain '.' or '..' folder names.";
        begin = end + 1;
    }
    const auto ends_with = [&](std::string_view suffix) {
        return path.size() > suffix.size() && std::equal(suffix.rbegin(), suffix.rend(), path.rbegin(),
                                                         [](char a, char b) { return lower(a) == lower(b); });
    };
    if (source.kind == SourceKind::folder) {
        if (source.index != 0) return "A folder source has no image index.";
        if (ends_with(".wim") || ends_with(".esd")) return "That is an image file; choose WIM or ESD instead of a folder.";
        return {};
    }
    if (source.kind == SourceKind::wim && !ends_with(".wim")) return "A WIM source must be a .wim file.";
    if (source.kind == SourceKind::esd && !ends_with(".esd")) return "An ESD source must be a .esd file.";
    if (source.index < 1 || source.index > 999) return "Choose the image index (1 to 999) that matches your Windows edition.";
    return {};
}

std::string drive_letter_problem(std::string_view drive) {
    if (drive.empty()) return "Choose a drive letter.";
    if (drive.size() != 1) return "A drive must be given as a single letter such as C.";
    const auto c = static_cast<unsigned char>(drive[0]);
    if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))) return "A drive must be a letter from A to Z.";
    return {};
}

ResolveResult resolve_command(std::string_view key, std::string_view drive) {
    const auto id = parse_command_id(key);
    if (!id) return {std::nullopt, "That command is not on the allow-list."};
    const auto& info = command_info(*id);
    ResolvedCommand command;
    command.id = *id;
    command.key = std::string(info.key);
    command.executable = std::string(info.executable);
    if (info.needs_drive) {
        if (const auto problem = drive_letter_problem(drive); !problem.empty()) return {std::nullopt, problem};
        command.drive = std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(drive[0]))));
    } else if (!drive.empty()) {
        return {std::nullopt, "This command does not take a drive."};
    }
    switch (*id) {
    case CommandId::dism_check_health: command.arguments = {"/Online", "/Cleanup-Image", "/CheckHealth"}; break;
    case CommandId::dism_scan_health: command.arguments = {"/Online", "/Cleanup-Image", "/ScanHealth"}; break;
    case CommandId::sfc_verify_only: command.arguments = {"/verifyonly"}; break;
    case CommandId::chkdsk_read_only: command.arguments = {command.drive + ":"}; break;
    default: return {std::nullopt, "That command is not on the allow-list."};  // repairs are never resolved here
    }
    return {std::move(command), {}};
}

ResolveResult resolve_repair(std::string_view key, std::string_view drive, const RepairSource& source) {
    const auto id = parse_repair_id(key);
    if (!id) return {std::nullopt, "That repair is not on the allow-list."};
    const auto& info = command_info(*id);
    ResolvedCommand command;
    command.id = *id;
    command.key = std::string(info.key);
    command.executable = std::string(info.executable);
    command.repair = true;
    if (info.needs_drive) {
        if (const auto problem = drive_letter_problem(drive); !problem.empty()) return {std::nullopt, problem};
        command.drive = std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(drive[0]))));
    } else if (!drive.empty()) {
        return {std::nullopt, "This repair does not take a drive."};
    }
    if (*id != CommandId::dism_restore_health && !(source == RepairSource{}))
        return {std::nullopt, "Only the component store repair can use an install image as its source."};
    switch (*id) {
    case CommandId::dism_restore_health: {
        command.arguments = {"/Online", "/Cleanup-Image", "/RestoreHealth"};
        if (const auto problem = source_problem(source); !problem.empty()) return {std::nullopt, problem};
        if (source.kind != SourceKind::none) {
            command.source = source;
            auto path = source.path;
            path[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(path[0])));
            command.source.path = path;
            if (source.kind == SourceKind::folder) command.arguments.push_back("/Source:" + path);
            else command.arguments.push_back(std::string("/Source:") + (source.kind == SourceKind::wim ? "WIM:" : "ESD:") + path + ":" +
                                              std::to_string(source.index));
            command.arguments.emplace_back("/LimitAccess");
        }
        break;
    }
    case CommandId::sfc_scan_now: command.arguments = {"/scannow"}; break;
    case CommandId::chkdsk_fix: command.arguments = {command.drive + ":", "/f"}; break;
    case CommandId::chkdsk_fix_bad_sectors: command.arguments = {command.drive + ":", "/r"}; break;
    default: return {std::nullopt, "That repair is not on the allow-list."};
    }
    return {std::move(command), {}};
}

std::string command_text(const ResolvedCommand& command) {
    std::string text = command.executable;
    for (const auto& argument : command.arguments) text += " " + argument;
    return text;
}

bool arguments_are_plain(const ResolvedCommand& command) {
    const auto expected = command.repair ? resolve_repair(command.key, command.drive, command.source)
                                         : resolve_command(command.key, command.drive);
    if (!expected.command || expected.command->id != command.id || expected.command->arguments != command.arguments ||
        expected.command->executable != command.executable || expected.command->drive != command.drive ||
        !(expected.command->source == command.source))
        return false;
    for (const auto& argument : command.arguments) {
        if (argument.empty()) return false;
        for (const char c : argument) {
            const auto u = static_cast<unsigned char>(c);
            if (u >= 0x80 || !(std::isalnum(u) || c == '/' || c == '-' || c == ':' || c == '\\' || c == '.' || c == '_')) return false;
        }
    }
    return true;
}

RepairDisclosure describe_repair(const ResolvedCommand& command, bool system_volume) {
    RepairDisclosure d;
    d.command = command_text(command);
    d.power = "Keep a laptop on AC power and do not shut down, restart or sleep the PC until it finishes.";
    const std::string drive = command.drive + ":";
    switch (command.id) {
    case CommandId::dism_restore_health: {
        const bool local = command.source.kind != SourceKind::none;
        d.changes = "Repairs the Windows component store (the WinSxS store that sfc and Windows Update use). It replaces damaged "
                    "component files; it does not touch your documents, settings or apps.";
        d.duration = "Usually 10 to 30 minutes, sometimes more than an hour. The percentage can stay still for a long time; that is normal.";
        d.network = local ? "Uses only the install image you chose (/Source with /LimitAccess), so DISM does not contact Windows Update. "
                            "The image must match your Windows version and edition."
                          : "Contacts Windows Update (Microsoft's servers, not ZeroDay Scanner's) to download replacement files. "
                            "ZeroDay Scanner itself sends nothing. If Windows Update is unavailable or blocked by policy, DISM fails "
                            "(often with 0x800F081F); then choose a local install image as the source.";
        d.restart = "No restart is needed to run it, and ZeroDay Scanner never restarts the PC. Windows may finish some repairs at the next restart.";
        d.contacts_windows_update = !local;
        d.needs_update_ack = !local;
        break;
    }
    case CommandId::sfc_scan_now:
        d.changes = "Checks every protected Windows system file and replaces damaged or changed ones with the copy from the component "
                    "store. If DISM reported a component store problem, repair that first.";
        d.duration = "Usually 10 to 30 minutes.";
        d.network = "Works offline from the local component store; it does not contact Windows Update.";
        d.restart = "Some replaced files are only put in place at the next restart; sfc says so when that happens. ZeroDay Scanner never restarts the PC.";
        break;
    case CommandId::chkdsk_fix:
    case CommandId::chkdsk_fix_bad_sectors: {
        const bool sectors = command.id == CommandId::chkdsk_fix_bad_sectors;
        d.changes = std::string(sectors ? "Fixes file system errors on " + drive + " and reads every sector, moving readable data off bad ones. "
                                        : "Fixes file system errors on " + drive + " ") +
                    "It needs the drive to itself: programs with files open on it may fail or lose unsaved work, so save and close them first.";
        d.duration = sectors ? "Hours: every sector is read. On a large hard disk it can take most of a day; SSDs are faster."
                             : "Minutes to an hour, depending on the drive's size and number of files.";
        d.network = "Runs offline; nothing is sent anywhere.";
        const std::string cancel = " To cancel a scheduled check before restarting, run \"chkntfs /x " + drive +
                                   "\" in an administrator command prompt. ZeroDay Scanner never restarts the PC.";
        if (system_volume) {
            d.restart = drive + " holds the running Windows, so chkdsk cannot lock it now. It will be scheduled to run at the next "
                        "restart, before Windows starts; nothing is repaired until you restart." + cancel;
            d.answers = "chkdsk asks whether to schedule the check for the next restart; ZeroDay Scanner answers Y (yes), because you confirmed it here.";
            d.schedules_at_restart = true;
        } else {
            d.restart = "If " + drive + " is not in use, chkdsk repairs it now. If it is in use, chkdsk schedules the check for the next "
                        "restart instead." + cancel;
            d.answers = "If the drive is in use, chkdsk asks whether to force a dismount: ZeroDay Scanner answers N (no), because that "
                        "would break open files. chkdsk then asks whether to check the drive at the next restart: the app answers Y (yes).";
            d.may_schedule_at_restart = true;
        }
        d.needs_restart_ack = true;
        break;
    }
    default:
        d.changes = "This is a read-only check, not a repair.";
        break;
    }
    d.stopping = stop_explanation(command.id);
    return d;
}

std::string confirmation_problem(const ResolvedCommand& command, bool system_volume, const Confirmation& confirmation) {
    if (!command.repair || !is_repair(command.id) || !arguments_are_plain(command)) return "That repair is not on the allow-list.";
    if (confirmation.command_text.empty()) return "The repair was not confirmed.";
    if (confirmation.command_text != command_text(command))
        return "The confirmed command does not match the command that would run, so nothing was started. Review it again.";
    const auto disclosure = describe_repair(command, system_volume);
    if (disclosure.needs_update_ack && !confirmation.windows_update_acknowledged)
        return "Confirm that this repair may contact Windows Update, or choose a local install image.";
    if (disclosure.needs_restart_ack && !confirmation.restart_acknowledged)
        return "Confirm that the disk repair may be scheduled for the next restart.";
    return {};
}

std::string chkdsk_answers(CommandId id, bool system_volume) {
    if (id != CommandId::chkdsk_fix && id != CommandId::chkdsk_fix_bad_sectors) return {};
    return system_volume ? std::string("Y\r\n") : std::string("N\r\nY\r\n");
}

StopPolicy stop_policy(CommandId id) {
    switch (id) {
    case CommandId::dism_restore_health:
    case CommandId::sfc_scan_now: return StopPolicy::never;
    case CommandId::chkdsk_fix:
    case CommandId::chkdsk_fix_bad_sectors: return StopPolicy::until_work_starts;
    default: return StopPolicy::always;
    }
}

std::string stop_explanation(CommandId id) {
    switch (id) {
    case CommandId::dism_restore_health:
        return "Cannot be safely stopped: ending DISM in the middle of a repair can leave the component store partly repaired. "
               "There is no Stop button, and the app will not close while it runs.";
    case CommandId::sfc_scan_now:
        return "Cannot be safely stopped: the repair is done by the Windows Modules Installer service, and ending sfc does not "
               "reliably stop it part-way. There is no Stop button, and the app will not close while it runs.";
    case CommandId::chkdsk_fix:
    case CommandId::chkdsk_fix_bad_sectors:
        return "Can be stopped only until chkdsk starts checking the drive (before it prints its first percentage); stopping then "
               "changes nothing. After that it cannot be safely stopped, because ending chkdsk during a repair can leave the file "
               "system worse. A check scheduled for the restart is cancelled with chkntfs /x, not here.";
    default:
        return "Safe to stop: this check is read-only, so stopping it does not change Windows.";
    }
}

bool shows_work_started(std::string_view line) {
    for (std::size_t i = 1; i < line.size(); ++i)
        if (line[i] == '%' && std::isdigit(static_cast<unsigned char>(line[i - 1]))) return true;
    return false;
}

std::string_view outcome_name(Outcome outcome) {
    switch (outcome) {
    case Outcome::no_problems_reported: return "no_problems_reported";
    case Outcome::problems_reported: return "problems_reported";
    case Outcome::inconclusive: return "inconclusive";
    case Outcome::failed: return "failed";
    case Outcome::cancelled: return "cancelled";
    case Outcome::not_started: return "not_started";
    case Outcome::repairs_reported: return "repairs_reported";
    case Outcome::not_repaired: return "not_repaired";
    case Outcome::scheduled_at_restart: return "scheduled_at_restart";
    }
    return "failed";
}

std::optional<Outcome> parse_outcome(std::string_view name) {
    for (const auto o : {Outcome::no_problems_reported, Outcome::problems_reported, Outcome::inconclusive, Outcome::failed,
                         Outcome::cancelled, Outcome::not_started, Outcome::repairs_reported, Outcome::not_repaired,
                         Outcome::scheduled_at_restart})
        if (outcome_name(o) == name) return o;
    return std::nullopt;
}

namespace {

Interpretation interpret_repair(CommandId id, std::optional<std::uint32_t> exit_code, bool cancelled,
                                const std::vector<std::string>& lines) {
    if (cancelled)
        return {Outcome::cancelled, "Stopped before chkdsk started checking the drive, so nothing was repaired and there is no result."};
    if (!exit_code)
        return {Outcome::not_started, "The tool did not start, so nothing was repaired and nothing on this computer was changed."};
    const auto code = *exit_code;
    const std::string code_text = "exit code " + std::to_string(code) + " (" + hex(code) + ")";
    const auto with_error = [&](std::string text) {
        if (const auto error = last_error_line(lines); !error.empty()) text += " Last error line: " + error;
        return text;
    };

    if (id == CommandId::dism_restore_health) {
        if (any_line_has(lines, "component store cannot be repaired"))
            return {Outcome::not_repaired, "DISM reported that the component store cannot be repaired (" + code_text + "). Read the log and dism.log."};
        if (code != 0) {
            std::string text = "DISM did not finish the repair: " + code_text + ".";
            if (code == 0x800F081Fu || code == 0x800F0906u || code == 0x800F0907u)
                text += " DISM documents this as: the source files could not be found or downloaded. Try a local install image that "
                        "matches this Windows version as the source.";
            return {Outcome::failed, with_error(text)};
        }
        if (any_line_has(lines, "component store corruption was repaired"))
            return {Outcome::repairs_reported, "DISM reported that the component store corruption was repaired."};
        if (any_line_has(lines, "restore operation completed successfully"))
            return {Outcome::no_problems_reported, "DISM reported that the restore operation completed successfully. It did not print that it repaired anything."};
        return {Outcome::inconclusive, "DISM finished with exit code 0 but printed no result line this app recognises. Read the log."};
    }

    if (id == CommandId::sfc_scan_now) {
        if (any_line_has(lines, "unable to fix some of them") || any_line_has(lines, "unable to fix"))
            return {Outcome::not_repaired, "sfc reported that it found corrupt files but was unable to fix some of them. Details are in CBS.log."};
        if (any_line_has(lines, "successfully repaired"))
            return {Outcome::repairs_reported, "sfc reported that it found corrupt files and successfully repaired them. Details are in CBS.log; "
                                               "some repairs take effect after a restart."};
        if (any_line_has(lines, "system repair pending"))
            return {Outcome::failed, "sfc said a system repair is pending and needs a restart first. Restart Windows, then run it again. Nothing was repaired."};
        if (any_line_has(lines, "could not perform the requested operation"))
            return {Outcome::failed, "sfc could not perform the requested operation (" + code_text + "). Nothing was repaired. Read the log."};
        if (any_line_has(lines, "did not find any integrity violations"))
            return {Outcome::no_problems_reported, "sfc reported that it did not find any integrity violations, so it repaired nothing."};
        if (code != 0) return {Outcome::failed, with_error("sfc did not finish: " + code_text + ".")};
        return {Outcome::inconclusive, "sfc finished with exit code 0 but printed no result line this app recognises. Read the log and CBS.log."};
    }

    // chkdsk /f or /r. The scheduling message wins: then nothing ran yet.
    if (any_line_has(lines, "will be checked the next time the system restarts"))
        return {Outcome::scheduled_at_restart, "chkdsk said this volume will be checked the next time the system restarts. Nothing has been "
                                               "repaired yet, and ZeroDay Scanner does not restart the PC. To cancel it, run chkntfs /x "
                                               "with the drive letter in an administrator command prompt before restarting."};
    if (any_line_has(lines, "cannot lock current drive") || any_line_has(lines, "volume is in use by another process"))
        return {Outcome::failed, "chkdsk could not lock the drive and did not schedule a check (" + code_text + "). Nothing was repaired. Read the log."};
    switch (code) {
    case 0:
        return {Outcome::no_problems_reported, "chkdsk finished with exit code 0, which it documents as no errors found. Nothing needed repair."};
    case 1:
        return {Outcome::repairs_reported, "chkdsk finished with exit code 1, which it documents as errors found and fixed. Read the log for what it changed."};
    case 2:
        return {Outcome::inconclusive, "chkdsk finished with exit code 2, which it documents as disk cleanup performed. That is not an error report; read the log."};
    case 3:
        if (chkdsk_said(lines) == Said::problems)
            return {Outcome::not_repaired, "chkdsk reported problems it could not fix (exit code 3). Read the log."};
        return {Outcome::failed, "chkdsk finished with exit code 3 (it documents this as: could not check the disk, or errors could not be fixed). Read the log."};
    default: break;
    }
    return {Outcome::failed, "chkdsk finished with " + code_text + ", which it does not document as a result. Read the log."};
}

} // namespace

Interpretation interpret_result(CommandId id, std::optional<std::uint32_t> exit_code, bool cancelled,
                                const std::vector<std::string>& lines) {
    if (is_repair(id)) return interpret_repair(id, exit_code, cancelled, lines);
    const auto& info = command_info(id);
    const std::string tool(info.executable.substr(0, info.executable.size() - 4));
    if (cancelled)
        return {Outcome::cancelled, "Stopped before " + tool + " finished, so there is no result. This check does not change Windows; run it again to get a result."};
    if (!exit_code)
        return {Outcome::not_started, "The tool did not start, so there is no result. Nothing on this computer was changed."};
    const auto code = *exit_code;
    const std::string code_text = "exit code " + std::to_string(code) + " (" + hex(code) + ")";

    if (id == CommandId::chkdsk_read_only) {
        const auto said = chkdsk_said(lines);
        switch (code) {
        case 0:
            return {Outcome::no_problems_reported, "chkdsk finished with exit code 0, which it documents as no errors found. Read-only run; nothing was repaired."};
        case 1:
            return {Outcome::problems_reported, "chkdsk finished with exit code 1 (errors found and fixed). A read-only run should not repair anything; read the log."};
        case 2:
            return {Outcome::inconclusive, "chkdsk finished with exit code 2 (it documents this as cleanup performed, or not performed because repairs were not requested). That is not an error report; read the log."};
        case 3:
            if (said == Said::clean) return {Outcome::no_problems_reported, "chkdsk printed that it found no problems (exit code 3). Read the log."};
            if (said == Said::problems)
                return {Outcome::problems_reported, "chkdsk reported problems on this drive (exit code 3: errors were not fixed because this was a read-only run). Nothing was repaired."};
            return {Outcome::failed, "chkdsk finished with exit code 3 (it documents this as: could not check the disk, or errors were not fixed). Read the log."};
        default: break;
        }
        return {Outcome::failed, "chkdsk finished with " + code_text + ", which it does not document as a result. Read the log."};
    }

    const bool is_sfc = id == CommandId::sfc_verify_only;
    const Said said = is_sfc ? sfc_said(lines) : dism_said(lines);
    const std::string quoted = is_sfc ? "sfc" : "DISM";
    if (said == Said::problems) {
        std::string text = quoted + " reported ";
        text += is_sfc ? "integrity violations (details are in CBS.log)" : "a component store problem";
        text += code == 0 ? "." : " (" + code_text + ").";
        text += " Nothing was repaired by this check.";
        return {Outcome::problems_reported, text};
    }
    if (said == Said::failed) return {Outcome::failed, "sfc could not perform the verification (" + code_text + "). Read the log."};
    if (code != 0) {
        auto text = quoted + " did not finish: " + code_text + ".";
        if (const auto error = last_error_line(lines); !error.empty()) text += " Last error line: " + error;
        return {Outcome::failed, text};
    }
    if (said == Said::clean) {
        return {Outcome::no_problems_reported,
                is_sfc ? "sfc reported that it did not find any integrity violations."
                       : "DISM reported that no component store corruption was detected."};
    }
    return {Outcome::inconclusive, quoted + " finished with exit code 0 but printed no result line this app recognises. Read the log."};
}

std::optional<int> parse_progress(std::string_view line) {
    const auto number_before = [](std::string_view text, std::size_t end) -> std::optional<int> {
        std::size_t begin = end;
        while (begin > 0 && (std::isdigit(static_cast<unsigned char>(text[begin - 1])) || text[begin - 1] == '.')) --begin;
        if (begin == end) return std::nullopt;
        int whole = 0;
        for (auto i = begin; i < end && text[i] != '.'; ++i) {
            whole = whole * 10 + (text[i] - '0');
            if (whole > 100) return std::nullopt;
        }
        return whole;
    };
    const auto pos = line.find('%');
    if (pos == std::string_view::npos) {
        const auto word = line.find(" percent completed");
        if (word == std::string_view::npos) return std::nullopt;
        return number_before(line, word);
    }
    // DISM: "[====   12.5%   ]"
    if (line.front() == '[' && line.back() == ']') return number_before(line, pos);
    // chkdsk: "Progress: 5 of 100 done; Stage: 3%; Total: 1%"
    if (const auto total = line.find("Total:"); total != std::string_view::npos) {
        const auto percent = line.find('%', total);
        if (percent != std::string_view::npos) return number_before(line, percent);
    }
    // sfc: "Verification 12% complete."
    if (has(line.substr(pos), "% complete")) return number_before(line, pos);
    return std::nullopt;
}

OutputDecoder::OutputDecoder(Legacy legacy, std::size_t max_line_bytes) : legacy_(std::move(legacy)), max_line_(max_line_bytes) {}

void OutputDecoder::feed(std::string_view bytes, const Sink& sink) {
    if (mode_ == Mode::unknown) {
        head_.append(bytes);
        detect(false, sink);
        return;
    }
    if (mode_ == Mode::utf16le) consume_utf16(bytes, sink);
    else consume_narrow(bytes, sink);
}

void OutputDecoder::detect(bool final, const Sink& sink) {
    const auto b = [&](std::size_t i) { return static_cast<unsigned char>(head_[i]); };
    std::size_t skip = 0;
    Mode mode = Mode::unknown;
    if (head_.size() >= 2 && b(0) == 0xFF && b(1) == 0xFE) {
        mode = Mode::utf16le;
        skip = 2;
    } else if (head_.size() >= 3 && b(0) == 0xEF && b(1) == 0xBB && b(2) == 0xBF) {
        mode = Mode::narrow;
        skip = 3;
    } else if (head_.size() >= 2 && b(1) == 0 && b(0) != 0) {
        mode = Mode::utf16le;
    } else if (!final && !head_.empty() && b(0) == 0xEF && head_.size() < 3) {
        return;  // maybe a UTF-8 BOM
    } else if (!final && head_.size() < 2) {
        return;  // not enough bytes to decide
    } else if (!head_.empty()) {
        mode = Mode::narrow;
    } else {
        return;
    }
    mode_ = mode;
    const std::string pending = head_.substr(skip);
    head_.clear();
    if (mode_ == Mode::utf16le) consume_utf16(pending, sink);
    else consume_narrow(pending, sink);
}

void OutputDecoder::consume_narrow(std::string_view bytes, const Sink& sink) {
    for (const char c : bytes) {
        if (c == '\n' || c == '\r') {
            end_line(sink);
            continue;
        }
        if (c == '\0') continue;
        if (line_.size() >= max_line_) {
            truncated_ = true;
            continue;
        }
        line_.push_back(c);
    }
}

void OutputDecoder::consume_utf16(std::string_view bytes, const Sink& sink) {
    std::string data = std::move(carry_);
    carry_.clear();
    data.append(bytes);
    const auto count = data.size() / 2;
    for (std::size_t i = 0; i < count; ++i) {
        const auto unit = static_cast<char16_t>(static_cast<unsigned char>(data[2 * i]) |
                                                (static_cast<unsigned char>(data[2 * i + 1]) << 8));
        if (high_surrogate_ != 0) {
            const auto high = high_surrogate_;
            high_surrogate_ = 0;
            if (unit >= 0xDC00 && unit <= 0xDFFF) {
                add_codepoint(0x10000U + ((static_cast<char32_t>(high) - 0xD800U) << 10) + (static_cast<char32_t>(unit) - 0xDC00U), sink);
                continue;
            }
            add_codepoint(0xFFFD, sink);
        }
        if (unit >= 0xD800 && unit <= 0xDBFF) {
            high_surrogate_ = unit;
            continue;
        }
        if (unit >= 0xDC00 && unit <= 0xDFFF) {
            add_codepoint(0xFFFD, sink);
            continue;
        }
        add_codepoint(unit, sink);
    }
    if (data.size() % 2 != 0) carry_.push_back(data.back());
}

void OutputDecoder::add_codepoint(char32_t cp, const Sink& sink) {
    if (cp == U'\n' || cp == U'\r') {
        end_line(sink);
        return;
    }
    if (cp == 0) return;
    if (line_.size() >= max_line_) {
        truncated_ = true;
        return;
    }
    if (cp < 0x80) {
        line_.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        line_.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        line_.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        line_.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        line_.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        line_.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        line_.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        line_.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        line_.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        line_.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

void OutputDecoder::end_line(const Sink& sink) {
    std::string text = std::move(line_);
    line_.clear();
    const bool cut = truncated_;
    truncated_ = false;
    if (mode_ == Mode::narrow && !valid_utf8(text)) text = legacy_ ? legacy_(text) : latin1_to_utf8(text);
    for (auto& c : text)
        if (static_cast<unsigned char>(c) < 0x20) c = ' ';
    while (!text.empty() && text.back() == ' ') text.pop_back();
    if (text.empty()) return;
    if (cut) text += " [line shortened]";
    sink(std::move(text));
}

void OutputDecoder::finish(const Sink& sink) {
    if (mode_ == Mode::unknown) detect(true, sink);
    if (high_surrogate_ != 0) {
        high_surrogate_ = 0;
        add_codepoint(0xFFFD, sink);
    }
    carry_.clear();
    end_line(sink);
}

} // namespace zeroday::maintenance
