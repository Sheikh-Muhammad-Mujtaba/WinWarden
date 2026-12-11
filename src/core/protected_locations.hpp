#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Locations that space scans never enter (Storage usage, Duplicates). Windows itself,
// installed programs and OS-managed data are left out so their files are never listed,
// and so can never be picked for removal by accident. Skipped locations are reported
// as skipped, not as measured or clean. Portable rules only; callers supply the real
// Windows and Program Files folders and install locations of this PC.
namespace zeroday::protect {

enum class Reason {
    windows,            // the Windows folder and drive-root Windows data (recovery, update staging)
    installed_program,  // Program Files, per-user Programs, WindowsApps, an app's install folder
    system_data,        // ProgramData, Recycle Bin, System Volume Information, page/hibernation files
};
constexpr std::size_t kReasonCount = 3;

[[nodiscard]] std::string_view reason_name(Reason reason);   // "windows", ...
[[nodiscard]] std::string_view reason_label(Reason reason);  // "Windows", ...

// A folder directly under a drive root that Windows or installers own
// ("Windows", "Program Files", "$Recycle.Bin", "System Volume Information", ...).
[[nodiscard]] std::optional<Reason> drive_root_folder(std::string_view name);
// A file directly under a drive root that Windows owns (pagefile.sys, hiberfil.sys, bootmgr, ...).
[[nodiscard]] bool drive_root_system_file(std::string_view name);
// What a drive-root Windows file is for and how to change its size, or empty.
[[nodiscard]] std::string_view drive_root_file_purpose(std::string_view name);

// A folder name that holds regenerable cache or temporary data ("Cache", "GPUCache", "Temp", ...).
[[nodiscard]] bool is_cache_folder_name(std::string_view name);

struct Root {
    std::string path;  // normalized (lower case, '/' separators)
    Reason reason{Reason::installed_program};
};

// The protected roots of one PC. Paths are compared case-insensitively.
class Exclusions {
public:
    // Adds `path` unless it is too broad to exclude safely: a drive root, a folder
    // directly under a drive root other than the fixed system ones, or one of
    // `never_exclude` (the user profile, Users, Desktop, Documents, Downloads, ...)
    // or a folder that contains one of them. Returns whether it was added.
    bool add(std::string_view path, Reason reason, const std::vector<std::string>& never_exclude = {});
    // The reason when `path` equals or lies inside a protected root, or a drive-root rule matches.
    [[nodiscard]] std::optional<Reason> folder_reason(std::string_view path) const;
    [[nodiscard]] const std::vector<Root>& roots() const { return roots_; }

private:
    std::vector<Root> roots_;
};

} // namespace zeroday::protect
