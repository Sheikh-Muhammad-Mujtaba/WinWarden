#include "core/protected_locations.hpp"
#include "core/removal_policy.hpp"

#include <algorithm>
#include <array>

namespace zeroday::protect {
namespace {

struct RootFolder {
    std::string_view name;  // lower case
    Reason reason;
};

// Folders directly under any drive root that Windows, setup or installers own.
constexpr std::array<RootFolder, 18> kRootFolders{{
    {"windows", Reason::windows},
    {"$windows.~bt", Reason::windows},
    {"$windows.~ws", Reason::windows},
    {"$winreagent", Reason::windows},
    {"$sysreset", Reason::windows},
    {"windows.old", Reason::windows},
    {"recovery", Reason::windows},
    {"boot", Reason::windows},
    {"efi", Reason::windows},
    {"perflogs", Reason::windows},
    {"program files", Reason::installed_program},
    {"program files (x86)", Reason::installed_program},
    {"program files (arm)", Reason::installed_program},
    {"programdata", Reason::system_data},
    {"$recycle.bin", Reason::system_data},
    {"system volume information", Reason::system_data},
    {"config.msi", Reason::system_data},
    {"msocache", Reason::installed_program},
}};

constexpr std::array<std::string_view, 9> kRootFiles{
    "pagefile.sys", "hiberfil.sys", "swapfile.sys", "dumpstack.log", "dumpstack.log.tmp",
    "bootmgr", "bootnxt", "bootsect.bak", "memory.dmp"};

constexpr std::array<std::string_view, 19> kCacheFolders{
    "cache", "caches", ".cache", "cache2", "code cache", "gpucache", "shadercache", "grshadercache",
    "dawncache", "dawngraphitecache", "dawnwebgpucache", "d3dscache", "inetcache", "crashdumps",
    "crashpad", "temp", "tmp", "cachestorage", "blob_storage"};

// Folder names directly under a drive root that hold user data, never excluded as an "install folder".
constexpr std::array<std::string_view, 6> kUserRootFolders{"users", "documents", "downloads", "desktop", "data", "home"};

std::string lower(std::string_view text) {
    std::string out(text);
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

template <std::size_t N>
bool one_of(std::string_view value, const std::array<std::string_view, N>& list) {
    return std::find(list.begin(), list.end(), value) != list.end();
}

// Segments after the drive ("c:/a/b" -> {"a", "b"}); empty for a drive root or a non-drive path.
std::vector<std::string> below_drive(const std::string& normalized) {
    std::vector<std::string> parts;
    if (normalized.size() < 3 || normalized[1] != ':') return parts;
    std::size_t start = 3;
    while (start < normalized.size()) {
        const auto end = normalized.find('/', start);
        parts.push_back(normalized.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return parts;
}

} // namespace

std::string_view reason_name(Reason reason) {
    switch (reason) {
    case Reason::windows: return "windows";
    case Reason::installed_program: return "installed_program";
    case Reason::system_data: return "system_data";
    }
    return "";
}

std::string_view reason_label(Reason reason) {
    switch (reason) {
    case Reason::windows: return "Windows";
    case Reason::installed_program: return "Installed programs";
    case Reason::system_data: return "System data";
    }
    return "";
}

std::optional<Reason> drive_root_folder(std::string_view name) {
    const auto key = lower(name);
    for (const auto& folder : kRootFolders)
        if (folder.name == key) return folder.reason;
    return std::nullopt;
}

bool drive_root_system_file(std::string_view name) { return one_of(lower(name), kRootFiles); }

std::string_view drive_root_file_purpose(std::string_view name) {
    const auto key = lower(name);
    if (key == "pagefile.sys")
        return "Windows page file (virtual memory). Change its size in System > About > Advanced system settings > "
               "Performance Settings > Advanced > Virtual memory.";
    if (key == "hiberfil.sys")
        return "Windows hibernation file. Run \"powercfg /h off\" as administrator to remove it; this also turns off "
               "hibernation and Fast Startup.";
    if (key == "swapfile.sys") return "Windows swap file for Store apps. Windows manages its size.";
    if (key == "memory.dmp") return "Windows crash dump. Windows Disk Cleanup can remove it.";
    return {};
}

bool is_cache_folder_name(std::string_view name) { return one_of(lower(name), kCacheFolders); }

bool Exclusions::add(std::string_view path, Reason reason, const std::vector<std::string>& never_exclude) {
    const auto normalized = removal::normalize_path(path);
    if (normalized.empty() || !removal::is_local_drive_path(normalized) || removal::is_drive_root(normalized)) return false;
    const auto parts = below_drive(normalized);
    if (parts.empty()) return false;
    if (parts.size() == 1 && one_of(parts.front(), kUserRootFolders)) return false;
    for (const auto& keep : never_exclude)
        if (!keep.empty() && removal::within_root(keep, normalized)) return false;
    for (const auto& existing : roots_)
        if (removal::within_root(normalized, existing.path)) return true;  // already covered
    roots_.erase(std::remove_if(roots_.begin(), roots_.end(),
                                [&](const Root& existing) { return removal::within_root(existing.path, normalized); }),
                 roots_.end());
    roots_.push_back({normalized, reason});
    return true;
}

std::optional<Reason> Exclusions::folder_reason(std::string_view path) const {
    const auto normalized = removal::normalize_path(path);
    if (normalized.empty()) return std::nullopt;
    const auto parts = below_drive(normalized);
    if (!parts.empty())
        if (const auto reason = drive_root_folder(parts.front())) return reason;
    for (const auto& root : roots_)
        if (removal::within_root(normalized, root.path)) return root.reason;
    return std::nullopt;
}

} // namespace zeroday::protect
