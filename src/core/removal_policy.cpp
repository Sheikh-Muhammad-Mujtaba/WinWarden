#include "core/removal_policy.hpp"

#include "core/dependency_folders.hpp"
#include "core/leftovers.hpp"

#include <algorithm>
#include <array>
#include <cctype>

namespace zeroday::removal {
namespace {

constexpr std::size_t kMaxRegistryName = 255;

struct SourceInfo {
    Source source;
    std::string_view name;
    std::string_view label;
    Target target;
};
constexpr std::array<SourceInfo, kSourceCount> kSources{{
    {Source::storage_usage, "storage_usage", "Storage usage", Target::file},
    {Source::duplicates, "duplicates", "Duplicates", Target::file},
    {Source::cleanup_cache, "cleanup_cache", "Storage & caches", Target::folder_contents},
    {Source::ai_history, "ai_history", "AI history", Target::file},
    {Source::old_logs, "old_logs", "Old logs", Target::file},
    {Source::dependency_folder, "dependency_folder", "node_modules", Target::folder_tree},
    {Source::leftover_folder, "leftover_folder", "Leftover folders", Target::folder_tree},
    {Source::leftover_registry, "leftover_registry", "Leftover registry keys", Target::registry_key},
}};

const SourceInfo& info(Source source) { return kSources[static_cast<std::size_t>(source)]; }

char lower(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }

std::string lowered(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), lower);
    return out;
}

bool iequals(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return lower(x) == lower(y); });
}

std::vector<std::string> split(std::string_view text, char separator) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start <= text.size()) {
        const auto end = text.find(separator, start);
        parts.emplace_back(text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return parts;
}

std::string slashes(std::string_view path) {
    std::string out(path);
    std::replace(out.begin(), out.end(), '\\', '/');
    return out;
}

bool valid_registry_name(std::string_view name) {
    if (name.empty() || name.size() > kMaxRegistryName || name == "." || name == "..") return false;
    return std::none_of(name.begin(), name.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20; });
}

}  // namespace

std::string_view source_name(Source source) { return info(source).name; }
std::string_view source_label(Source source) { return info(source).label; }

std::optional<Source> parse_source(std::string_view name) {
    for (const auto& item : kSources)
        if (item.name == name) return item.source;
    return std::nullopt;
}

std::string_view target_name(Target target) {
    switch (target) {
    case Target::file: return "file";
    case Target::folder_contents: return "folder_contents";
    case Target::folder_tree: return "folder_tree";
    case Target::registry_key: return "registry_key";
    }
    return "file";
}

std::string_view mode_name(Mode mode) { return mode == Mode::permanent ? "permanent" : "recycle_bin"; }

std::string_view plan_name(Plan plan) {
    switch (plan) {
    case Plan::recycle: return "recycle";
    case Plan::delete_permanently: return "delete_permanently";
    case Plan::backup_then_delete: return "backup_then_delete";
    case Plan::skip_no_recycle_bin: return "skip_no_recycle_bin";
    }
    return "skip_no_recycle_bin";
}

std::string_view outcome_name(Outcome outcome) {
    switch (outcome) {
    case Outcome::removed: return "removed";
    case Outcome::partial: return "partial";
    case Outcome::skipped: return "skipped";
    case Outcome::failed: return "failed";
    }
    return "failed";
}

bool source_allows(Source source, Target target) { return info(source).target == target; }

Plan plan_for(Target target, Mode mode, bool volume_has_recycle_bin) {
    if (target == Target::registry_key) return Plan::backup_then_delete;
    if (mode == Mode::permanent) return Plan::delete_permanently;
    return volume_has_recycle_bin ? Plan::recycle : Plan::skip_no_recycle_bin;
}

bool runs(Plan plan) { return plan != Plan::skip_no_recycle_bin; }

Gate confirm_gate(const GateInput& input) {
    if (input.items == 0) return Gate::no_items;
    if (input.mode == Mode::permanent && !input.acknowledged) return Gate::needs_acknowledgement;
    if (input.runnable == 0) return Gate::nothing_runnable;
    return Gate::ready;
}

std::string_view gate_text(Gate gate) {
    switch (gate) {
    case Gate::ready: return "Ready";
    case Gate::no_items: return "Nothing is selected.";
    case Gate::needs_acknowledgement: return "Confirm that permanent deletion cannot be undone.";
    case Gate::nothing_runnable: return "No listed item can be moved to the Recycle Bin; choose permanent delete or cancel.";
    }
    return "Nothing is selected.";
}

// ---- Paths -----------------------------------------------------------------------

std::string normalize_path(std::string_view path) {
    auto text = slashes(path);
    if (text.rfind("//?/", 0) == 0) text.erase(0, 4);
    const bool absolute_drive = text.size() >= 2 && text[1] == ':';
    std::vector<std::string> kept;
    std::string head;
    std::size_t start = 0;
    if (absolute_drive) {
        head = lowered(text.substr(0, 2));
        start = 2;
    }
    for (auto& part : split(std::string_view(text).substr(start), '/')) {
        if (part.empty() || part == ".") continue;
        if (part == "..") {
            if (kept.empty()) return {};
            kept.pop_back();
            continue;
        }
        kept.push_back(lowered(part));
    }
    std::string out = head;
    for (const auto& part : kept) {
        if (!out.empty() || absolute_drive) out += '/';
        out += part;
    }
    if (absolute_drive && kept.empty()) out += '/';
    return out;
}

bool within_root(std::string_view path, std::string_view root) {
    const auto p = normalize_path(path), r = normalize_path(root);
    if (p.empty() || r.empty()) return false;
    if (p == r) return true;
    const auto prefix = r.back() == '/' ? r : r + '/';
    return p.size() > prefix.size() && p.compare(0, prefix.size(), prefix) == 0;
}

bool strictly_inside(std::string_view path, std::string_view root) {
    return within_root(path, root) && normalize_path(path) != normalize_path(root);
}

bool is_drive_root(std::string_view path) {
    const auto p = normalize_path(path);
    return p.size() == 3 && p[1] == ':' && p[2] == '/';
}

bool is_local_drive_path(std::string_view path) {
    const auto text = slashes(path);
    if (text.size() < 3 || !std::isalpha(static_cast<unsigned char>(text[0])) || text[1] != ':' || text[2] != '/') return false;
    if (text.find(':', 2) != std::string::npos) return false;  // alternate data streams
    if (text.find('\0') != std::string::npos) return false;
    for (const auto& part : split(text.substr(3), '/')) {
        if (part == "..") return false;
        if (!part.empty() && (part.back() == ' ' || part.back() == '.') && part != ".") return false;  // ambiguous names
    }
    return true;
}

std::string leaf_name(std::string_view path) {
    auto text = slashes(path);
    while (text.size() > 1 && text.back() == '/') text.pop_back();
    const auto at = text.find_last_of('/');
    return at == std::string::npos ? text : text.substr(at + 1);
}

std::string parent_path(std::string_view path) {
    auto text = slashes(path);
    while (text.size() > 1 && text.back() == '/') text.pop_back();
    const auto at = text.find_last_of('/');
    if (at == std::string::npos) return {};
    if (at == 2 && text.size() > 1 && text[1] == ':') return text.substr(0, 3);
    return text.substr(0, at);
}

bool is_regenerable_folder_name(std::string_view name) { return deps::match_folder(name, true).has_value(); }

// ---- Registry --------------------------------------------------------------------

std::optional<RegistryPath> parse_registry_path(std::string_view text, std::string* error) {
    const auto fail = [error](const char* message) -> std::optional<RegistryPath> {
        if (error) *error = message;
        return std::nullopt;
    };
    auto parts = split(text, '\\');
    if (parts.size() < 3) return fail("Not a registry key path");
    RegistryPath path;
    if (iequals(parts[0], "HKCU") || iequals(parts[0], "HKEY_CURRENT_USER")) path.hive = Hive::current_user;
    else if (iequals(parts[0], "HKLM") || iequals(parts[0], "HKEY_LOCAL_MACHINE")) path.hive = Hive::local_machine;
    else return fail("Only HKCU and HKLM keys can be removed");
    if (!iequals(parts[1], "SOFTWARE")) return fail("Only keys under SOFTWARE can be removed");
    std::size_t next = 2;
    if (iequals(parts[next], "WOW6432Node")) {
        if (path.hive != Hive::local_machine) return fail("WOW6432Node is only used under HKLM");
        path.view32 = true;
        ++next;
    }
    path.parts.push_back("SOFTWARE");
    for (; next < parts.size(); ++next) {
        if (!valid_registry_name(parts[next])) return fail("Empty or invalid key name");
        if (iequals(parts[next], "WOW6432Node")) return fail("WOW6432Node may only follow SOFTWARE");
        path.parts.push_back(parts[next]);
    }
    if (path.parts.size() < 2) return fail("SOFTWARE itself can never be removed");
    for (std::size_t i = 0; i < path.parts.size(); ++i) {
        if (i) path.subkey += '\\';
        path.subkey += path.parts[i];
    }
    return path;
}

std::string registry_display(const RegistryPath& path) {
    std::string out = path.hive == Hive::current_user ? "HKCU\\SOFTWARE" : "HKLM\\SOFTWARE";
    if (path.view32) out += "\\WOW6432Node";
    for (std::size_t i = 1; i < path.parts.size(); ++i) out += '\\' + path.parts[i];
    return out;
}

std::string registry_problem(const RegistryPath& path, const std::vector<std::string>& extra_parents) {
    const auto& parts = path.parts;
    if (parts.size() < 2) return "SOFTWARE itself can never be removed";
    const auto leaf = parts.back();
    // Test roots: a direct child of an explicitly supplied parent (never used by the app).
    const auto display = registry_display(path);
    for (const auto& parent : extra_parents) {
        const auto parsed = parse_registry_path(parent);
        if (!parsed || parsed->hive != path.hive || parsed->view32 != path.view32) continue;
        if (parts.size() == parsed->parts.size() + 1 &&
            std::equal(parsed->parts.begin(), parsed->parts.end(), parts.begin(), [](const std::string& a, const std::string& b) { return iequals(a, b); }))
            return {};
    }
    const auto own = normalize_path(leaf);
    // WinWarden, and its names before the v0.3.0 rename (the old key may still hold settings).
    if (own == "winwarden" || own == "zeroday scanner" || own == "zerodayscanner" || own == "zerodayscannertests")
        return "This app's own settings key is never removed here";
    if (parts.size() == 2) {
        if (leftovers::is_protected_name(leaf)) return "Windows, Microsoft, driver and shared-runtime keys are never removed";
        return {};
    }
    static constexpr std::array<std::string_view, 5> kUninstall{"SOFTWARE", "Microsoft", "Windows", "CurrentVersion", "Uninstall"};
    if (parts.size() == kUninstall.size() + 1 &&
        std::equal(kUninstall.begin(), kUninstall.end(), parts.begin(), [](std::string_view a, const std::string& b) { return iequals(a, b); })) {
        if (leftovers::is_protected_name(leaf)) return "Windows and Microsoft uninstall entries are never removed";
        return {};
    }
    return "Only a vendor key directly under SOFTWARE or an uninstall entry can be removed (" + display + ")";
}

// ---- Journal ---------------------------------------------------------------------

std::string_view journal_state_name(JournalState state) {
    switch (state) {
    case JournalState::pending: return "pending";
    case JournalState::started: return "started";
    case JournalState::removed: return "removed";
    case JournalState::partial: return "partial";
    case JournalState::skipped: return "skipped";
    case JournalState::failed: return "failed";
    case JournalState::interrupted: return "interrupted";
    case JournalState::restored: return "restored";
    }
    return "failed";
}

std::optional<JournalState> parse_journal_state(std::string_view name) {
    for (const auto state : {JournalState::pending, JournalState::started, JournalState::removed, JournalState::partial, JournalState::skipped,
                             JournalState::failed, JournalState::interrupted, JournalState::restored})
        if (journal_state_name(state) == name) return state;
    return std::nullopt;
}

JournalState recovered_state(JournalState state) {
    if (state == JournalState::pending) return JournalState::skipped;
    if (state == JournalState::started) return JournalState::interrupted;
    return state;
}

bool is_final(JournalState state) { return state != JournalState::pending && state != JournalState::started; }

JournalState journal_state_for(Outcome outcome) {
    switch (outcome) {
    case Outcome::removed: return JournalState::removed;
    case Outcome::partial: return JournalState::partial;
    case Outcome::skipped: return JournalState::skipped;
    case Outcome::failed: return JournalState::failed;
    }
    return JournalState::failed;
}

void Tally::add(Outcome outcome, std::uint64_t bytes) {
    switch (outcome) {
    case Outcome::removed: ++removed; break;
    case Outcome::partial: ++partial; break;
    case Outcome::skipped: ++skipped; break;
    case Outcome::failed: ++failed; break;
    }
    bytes_removed += bytes;
}

}  // namespace zeroday::removal
