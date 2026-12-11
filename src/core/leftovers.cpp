#include "core/leftovers.hpp"

#include <algorithm>
#include <cctype>
#include <iterator>

namespace zeroday::leftovers {
namespace {

constexpr std::size_t kMinLooseMatch = 5;
constexpr std::size_t kMinNameLength = 4;

char lower(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }
bool alnum(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; }
bool starts_with(std::string_view text, std::string_view prefix) { return text.substr(0, prefix.size()) == prefix; }

template <std::size_t N>
bool contains(const std::string_view (&list)[N], std::string_view value) {
    return std::find(std::begin(list), std::end(list), value) != std::end(list);
}

constexpr std::string_view kFiller[] = {"inc", "llc", "ltd", "corp", "corporation", "co", "software", "the",
                                        "x64", "x86", "64bit", "32bit", "gmbh", "limited"};

// Exact normalised names: system folders and keys, drivers, shared runtimes.
constexpr std::string_view kProtectedExact[] = {
    "common files", "windowsapps", "windows nt", "windows defender", "windows mail", "windows media player",
    "windows photo viewer", "windows portable devices", "windows security", "windowspowershell", "internet explorer",
    "msbuild", "reference assemblies", "dotnet", "net", "modifiablewindowsapps", "package cache", "packages",
    "usoprivate", "usoshared", "softwaredistribution", "ssh", "systemcertificates", "regid", "classes", "policies",
    "wow6432node", "clients", "registeredapplications", "odbc", "java", "javasoft", "jreinstall", "jdk", "jre",
    "nvidia corporation", "nvidia", "amd", "ati technologies", "ati", "intel", "realtek", "qualcomm", "synaptics",
    "driverstore", "drivers", "temp", "tmp", "programs", "comms", "connecteddevices", "d3dscache", "virtualstore",
    "history", "publishers", "low", "placeholdertilelogofolder", "diagnostics", "crashdumps", "desktop", "recycle bin",
    "system volume information"};

constexpr std::string_view kProtectedPrefix[] = {"microsoft", "windows", "vc redist", "vcredist", "visual c",
                                                 "net core", "net framework", "asp net"};

} // namespace

std::string_view kind_name(Kind kind) {
    switch (kind) {
    case Kind::folder: return "folder";
    case Kind::registry_key: return "registry_key";
    case Kind::uninstall_entry: return "uninstall_entry";
    case Kind::run_entry: return "run_entry";
    }
    return "folder";
}

std::string_view confidence_name(Confidence confidence) {
    switch (confidence) {
    case Confidence::high: return "high";
    case Confidence::medium: return "medium";
    case Confidence::low: return "low";
    }
    return "low";
}

std::string_view exclude_reason_name(ExcludeReason reason) {
    switch (reason) {
    case ExcludeReason::none: return "none";
    case ExcludeReason::system_name: return "system_name";
    case ExcludeReason::installed_app: return "installed_app";
    case ExcludeReason::referenced: return "referenced";
    case ExcludeReason::in_use: return "in_use";
    }
    return "none";
}

std::string normalize_path(std::string_view path) {
    std::string out;
    out.reserve(path.size());
    for (const char c : path) out += c == '\\' ? '/' : lower(c);
    while (out.size() > 1 && out.back() == '/') out.pop_back();
    return out;
}

bool path_within(std::string_view child, std::string_view parent) {
    const auto c = normalize_path(child);
    const auto p = normalize_path(parent);
    if (p.empty()) return false;
    if (c == p) return true;
    return c.size() > p.size() && starts_with(c, p) && (p.back() == '/' || c[p.size()] == '/');
}

std::string normalize_name(std::string_view name) {
    std::string out, current;
    const auto flush = [&] {
        if (!current.empty() && !contains(kFiller, current)) out += (out.empty() ? "" : " ") + current;
        current.clear();
    };
    for (const char c : name) {
        if (alnum(c)) current += lower(c);
        else flush();
    }
    flush();
    return out;
}

bool names_match(std::string_view a, std::string_view b) {
    const auto na = normalize_name(a);
    const auto nb = normalize_name(b);
    if (na.size() < kMinNameLength || nb.size() < kMinNameLength) return false;
    if (na == nb) return true;
    const auto& shorter = na.size() <= nb.size() ? na : nb;
    const auto& longer = na.size() <= nb.size() ? nb : na;
    // Whole-word prefix: "adobe" matches "adobe reader", not "adobex".
    return shorter.size() >= kMinLooseMatch && starts_with(longer, shorter) && longer[shorter.size()] == ' ';
}

bool is_protected_name(std::string_view name) {
    const auto n = normalize_name(name);
    if (n.empty()) return true;  // nothing readable in the name: not something to offer
    if (contains(kProtectedExact, n)) return true;
    return std::any_of(std::begin(kProtectedPrefix), std::end(kProtectedPrefix),
                       [&n](std::string_view prefix) { return starts_with(n, prefix); });
}

bool is_own_name(std::string_view name) {
    const auto n = normalize_name(name);
    return n == "winwarden" || n == "zeroday scanner" || n == "zerodayscanner";
}

bool is_uninstaller_name(std::string_view file_name) {
    std::string name(file_name);
    for (auto& c : name) c = lower(c);
    if (name.size() < 5 || name.compare(name.size() - 4, 4, ".exe") != 0) return false;
    const auto stem = name.substr(0, name.size() - 4);
    if (stem == "uninst" || stem == "maintenancetool" || stem.rfind("uninstall", 0) == 0) return true;
    return stem.size() == 8 && stem.rfind("unins", 0) == 0 &&
           std::all_of(stem.begin() + 5, stem.end(), [](char c) { return c >= '0' && c <= '9'; });
}

std::string split_capitals(std::string_view text) {
    const auto upper = [](char c) { return c >= 'A' && c <= 'Z'; };
    const auto lower_or_digit = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (i > 0 && upper(c) && out.back() != ' ' &&
            (lower_or_digit(text[i - 1]) || (upper(text[i - 1]) && i + 1 < text.size() && text[i + 1] >= 'a' && text[i + 1] <= 'z')))
            out += ' ';
        out += c;
    }
    return out;
}

std::vector<InstalledApp> store_package_apps(std::string_view full_name, std::string_view display_name, std::string_view root_folder) {
    const auto name = full_name.substr(0, full_name.find('_'));
    if (name.empty()) return {};
    const auto dot = name.rfind('.');
    const auto product = dot == std::string_view::npos ? name : name.substr(dot + 1);
    const auto publisher_raw = dot == std::string_view::npos ? std::string_view{} : name.substr(0, name.find('.'));
    const auto publisher = split_capitals(publisher_raw);
    const auto lowered = normalize_name(publisher_raw);
    const bool system = lowered == "microsoft" || lowered == "microsoftwindows" || lowered == "windows";
    std::vector<std::string> names;
    const auto add = [&names](std::string value) {
        if (!value.empty() && std::find(names.begin(), names.end(), value) == names.end()) names.push_back(std::move(value));
    };
    // "@{...}" and "ms-resource:" display names are resource references, not readable names.
    if (!display_name.empty() && display_name.front() != '@' && display_name.rfind("ms-resource:", 0) != 0) add(std::string(display_name));
    add(split_capitals(product));
    add(std::string(product));
    add(std::string(publisher_raw));
    std::vector<InstalledApp> apps;
    for (auto& entry : names) {
        InstalledApp app;
        app.name = std::move(entry);
        app.publisher = publisher;
        app.install_location = std::string(root_folder);
        app.key = std::string(full_name);
        app.system_component = system;
        apps.push_back(std::move(app));
    }
    return apps;
}

std::string command_target(std::string_view command) {
    std::size_t start = 0;
    while (start < command.size() && std::isspace(static_cast<unsigned char>(command[start]))) ++start;
    command.remove_prefix(start);
    if (command.empty()) return {};
    if (command.front() == '"') {
        const auto close = command.find('"', 1);
        return std::string(command.substr(1, close == std::string_view::npos ? std::string_view::npos : close - 1));
    }
    std::string lowered;
    for (const char c : command) lowered += lower(c);
    if (const auto exe = lowered.find(".exe"); exe != std::string::npos) return std::string(command.substr(0, exe + 4));
    return std::string(command.substr(0, command.find(' ')));
}

std::vector<const InstalledApp*> orphaned_apps(const Inventory& inventory, const Exists& exists) {
    std::vector<const InstalledApp*> out;
    for (const auto& app : inventory.apps) {
        if (app.system_component || app.name.empty()) continue;
        if (app.uninstall_target.empty() || exists(app.uninstall_target)) continue;
        if (!app.install_location.empty() && exists(app.install_location)) continue;
        out.push_back(&app);
    }
    return out;
}

Assessment assess(const Candidate& candidate, const Inventory& inventory, const Exists& exists) {
    Assessment result;
    const auto exclude = [&result](ExcludeReason why, std::string reason) {
        result.verdict = Verdict::excluded;
        result.excluded = why;
        result.reasons = {std::move(reason)};
        return result;
    };
    if (is_protected_name(candidate.name))
        return exclude(ExcludeReason::system_name, "Windows, Microsoft, driver, shared runtime or system name");
    if (is_own_name(candidate.name))
        return exclude(ExcludeReason::installed_app, "WinWarden's own data or settings (current or former name)");

    const auto orphans = orphaned_apps(inventory, exists);
    const auto orphaned = [&orphans](const InstalledApp& app) { return std::find(orphans.begin(), orphans.end(), &app) != orphans.end(); };

    for (const auto& app : inventory.apps) {
        if (orphaned(app) || app.name.empty()) continue;
        const bool owns = candidate.kind == Kind::folder && !app.install_location.empty() &&
                          (path_within(candidate.path, app.install_location) || path_within(app.install_location, candidate.path));
        if (owns) {
            result.matched = app.name;
            return exclude(ExcludeReason::installed_app, "Holds or is the install location of installed app " + app.name);
        }
        if (names_match(candidate.name, app.name) || (!app.publisher.empty() && names_match(candidate.name, app.publisher))) {
            result.matched = app.name;
            return exclude(ExcludeReason::installed_app, "Name matches installed app " + app.name);
        }
    }
    if (candidate.kind == Kind::folder) {
        for (const auto& ref : inventory.referenced_paths)
            if (path_within(ref, candidate.path))
                return exclude(ExcludeReason::referenced, "A service, scheduled task or startup entry starts a file inside it");
        for (const auto& dir : inventory.path_dirs)
            if (path_within(dir, candidate.path))
                return exclude(ExcludeReason::referenced, "A folder inside it is on the PATH, so programs run from it");
        for (const auto& running : inventory.running_paths) {
            if (!path_within(running, candidate.path)) continue;
            result.verdict = Verdict::protected_item;
            result.excluded = ExcludeReason::in_use;
            result.reasons = {"A running process was started from this folder; it is skipped while that program runs"};
            return result;
        }
    }

    result.verdict = Verdict::listed;
    for (const auto& earlier : inventory.known_uninstalled) {
        if (!names_match(candidate.name, earlier)) continue;
        result.confidence = Confidence::high;
        result.matched = earlier;
        result.reasons = {"Name matches " + earlier + ", which this app saw installed earlier and which is no longer installed"};
        return result;
    }
    for (const auto* app : orphans) {
        if (!names_match(candidate.name, app->name) && (app->publisher.empty() || !names_match(candidate.name, app->publisher))) continue;
        result.confidence = Confidence::medium;
        result.matched = app->name;
        result.reasons = {"Name matches " + app->name + ", whose uninstall entry points to files that no longer exist",
                          "No installed app, service, startup entry or running process references it"};
        return result;
    }
    result.confidence = Confidence::low;
    result.reasons = {"No installed app matches this name, but nothing shows it was left behind",
                      "Services, startup entries and running processes do not reference it; scheduled tasks were not checked"};
    return result;
}

Assessment assess_missing_target(const Candidate& candidate, const Inventory& inventory, const Exists& exists, std::string_view target) {
    Assessment result;
    if (candidate.kind != Kind::run_entry && is_protected_name(candidate.name)) {
        result.excluded = ExcludeReason::system_name;
        result.reasons = {"Windows, Microsoft, driver or shared runtime entry"};
        return result;
    }
    if (!target.empty() && exists(std::string(target))) {
        result.excluded = ExcludeReason::installed_app;
        result.reasons = {"Its target still exists"};
        return result;
    }
    for (const auto& running : inventory.running_paths) {
        if (target.empty() || normalize_path(running) != normalize_path(target)) continue;
        result.excluded = ExcludeReason::in_use;
        result.reasons = {"A process is running from this path"};
        return result;
    }
    result.verdict = Verdict::listed;
    result.confidence = Confidence::high;
    result.reasons = {target.empty() ? std::string("It names no file") : "It points to " + std::string(target) + ", which does not exist"};
    return result;
}

} // namespace zeroday::leftovers
