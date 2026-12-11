#include "core/duplicates.hpp"

#include <algorithm>
#include <array>
#include <numeric>

namespace zeroday::dupes {
namespace {

std::string lower(std::string_view text) {
    std::string out(text);
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

bool starts_with(std::string_view text, std::string_view prefix) { return text.substr(0, prefix.size()) == prefix; }
bool ends_with(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

template <std::size_t N>
bool one_of(std::string_view value, const std::array<std::string_view, N>& list) {
    return std::find(list.begin(), list.end(), value) != list.end();
}

// Lower-case path split into segments ("C:\\Users\\a" -> {"c:", "users", "a"}).
std::vector<std::string> segments(std::string_view path) {
    std::vector<std::string> out;
    std::string current;
    for (const char c : lower(path)) {
        if (c == '/' || c == '\\') {
            if (!current.empty()) out.push_back(std::move(current));
            current.clear();
        } else {
            current += c;
        }
    }
    if (!current.empty()) out.push_back(std::move(current));
    return out;
}

constexpr std::array<std::string_view, 11> kDependencyFolders{
    "node_modules", "bower_components", "vendor", ".venv", "venv", "__pycache__", ".next", ".nuxt", ".turbo", ".gradle", "target"};
constexpr std::array<std::string_view, 8> kToolFolders{
    ".git", ".svn", ".hg", ".idea", ".vscode", "appdata", "$recycle.bin", "system volume information"};
constexpr std::array<std::string_view, 4> kRootSystemFolders{"windows", "program files", "program files (x86)", "programdata"};
constexpr std::array<std::string_view, 7> kProjectFiles{
    "package.json", "pyproject.toml", "requirements.txt", "cargo.toml", "go.mod", "pom.xml", "cmakelists.txt"};
constexpr std::array<std::string_view, 6> kProtectedSegments{
    "appdata", ".git", ".svn", "node_modules", "vendor", "bower_components"};
constexpr std::array<std::string_view, 4> kDisposableSegments{"downloads", "desktop", "temp", "tmp"};

std::size_t path_depth(std::string_view path) { return segments(path).size(); }

} // namespace

std::string_view reason_label(Reason reason) {
    switch (reason) {
    case Reason::none: return "Included";
    case Reason::empty: return "Empty file";
    case Reason::too_small: return "Smaller than the minimum size";
    case Reason::secret: return "Secret or configuration file";
    case Reason::dependency_tree: return "Dependency or build folder";
    case Reason::code_project: return "Code project";
    case Reason::tool_data: return "System, program or tool data";
    case Reason::installed_program: return "Windows or an installed program (always skipped)";
    case Reason::program_file: return "Program file outside Downloads, Desktop and Temp (always skipped)";
    }
    return "";
}

Reason exclude_file(std::string_view file_name, std::uint64_t size, const Exclusions& rules) {
    if (size == 0) return Reason::empty;
    if (size < rules.minimum_bytes) return Reason::too_small;
    if (rules.secrets) {
        const auto name = lower(file_name);
        if (name == ".env" || starts_with(name, ".env.") || ends_with(name, ".pem") || ends_with(name, ".key") ||
            ends_with(name, ".pfx") || ends_with(name, ".p12") || starts_with(name, "id_rsa") || starts_with(name, "id_ed25519") ||
            starts_with(name, "id_ecdsa") || name == ".npmrc" || name == ".pypirc" || starts_with(name, "credentials"))
            return Reason::secret;
    }
    return Reason::none;
}

Reason exclude_folder(std::string_view folder_name, bool at_drive_root, const Exclusions& rules) {
    const auto name = lower(folder_name);
    if (rules.tool_data && (one_of(name, kToolFolders) || (at_drive_root && one_of(name, kRootSystemFolders))))
        return Reason::tool_data;
    if (rules.dependency_trees && one_of(name, kDependencyFolders)) return Reason::dependency_tree;
    return Reason::none;
}

bool is_project_marker(std::string_view entry_name, bool is_directory) {
    const auto name = lower(entry_name);
    if (is_directory) return name == ".git";
    return one_of(name, kProjectFiles) || starts_with(name, "build.gradle") || ends_with(name, ".sln") || ends_with(name, ".csproj");
}

bool is_protected_path(std::string_view path) {
    const auto parts = segments(path);
    if (parts.size() > 1 && one_of(parts[1], kRootSystemFolders)) return true;
    return std::any_of(parts.begin(), parts.end(), [](const std::string& part) { return one_of(part, kProtectedSegments); });
}

bool is_program_file(std::string_view file_name) {
    static constexpr std::array<std::string_view, 16> kProgramExtensions{
        ".exe", ".dll", ".sys", ".ocx", ".drv", ".cpl", ".scr", ".com", ".efi", ".pyd", ".node", ".so", ".dylib", ".msi", ".msix", ".appx"};
    const auto name = lower(file_name);
    const auto dot = name.rfind('.');
    if (dot == std::string::npos || dot == 0) return false;
    return one_of(std::string_view(name).substr(dot), kProgramExtensions);
}

bool is_disposable_path(std::string_view path) {
    const auto parts = segments(path);
    if (parts.size() < 2) return false;
    return std::any_of(parts.begin(), parts.end() - 1, [](const std::string& part) { return one_of(part, kDisposableSegments); });
}

std::uint64_t wasted_bytes(std::uint64_t size, std::size_t copies) { return copies > 1 ? size * (copies - 1) : 0; }

std::string_view strategy_name(Strategy strategy) {
    switch (strategy) {
    case Strategy::keep_newest: return "Keep the newest modified copy";
    case Strategy::keep_oldest: return "Keep the oldest modified copy";
    case Strategy::keep_shortest_path: return "Keep the copy with the shortest path";
    case Strategy::keep_preferred_folder: return "Keep the copy in a preferred folder";
    case Strategy::remove_from_downloads_first: return "Remove copies in Downloads, Desktop and Temp first";
    }
    return "";
}

std::size_t preferred_rank(std::string_view path, const std::vector<std::string>& preferred_folders) {
    const auto target = segments(path);
    for (std::size_t rank = 0; rank < preferred_folders.size(); ++rank) {
        const auto folder = segments(preferred_folders[rank]);
        if (!folder.empty() && folder.size() < target.size() && std::equal(folder.begin(), folder.end(), target.begin()))
            return rank;
    }
    return preferred_folders.size();
}

bool keeps_one(const std::vector<bool>& remove) {
    return !remove.empty() && std::any_of(remove.begin(), remove.end(), [](bool selected) { return !selected; });
}

Selection smart_select(const std::vector<Copy>& copies, Strategy strategy, const std::vector<std::string>& preferred_folders) {
    Selection selection;
    selection.remove.assign(copies.size(), false);
    if (copies.size() < 2) return selection;
    std::vector<std::size_t> rank(copies.size());
    for (std::size_t i = 0; i < copies.size(); ++i) rank[i] = preferred_rank(copies[i].path, preferred_folders);
    // Lexicographic "is a better copy to keep" ordering: strategy key, then the shown tie-breakers.
    const auto better = [&](std::size_t a, std::size_t b) {
        const auto& x = copies[a];
        const auto& y = copies[b];
        switch (strategy) {
        case Strategy::keep_newest:
            if (x.modified_ms != y.modified_ms) return x.modified_ms > y.modified_ms;
            break;
        case Strategy::keep_oldest:
            if (x.modified_ms != y.modified_ms) return x.modified_ms < y.modified_ms;
            break;
        case Strategy::keep_shortest_path: {
            const auto dx = path_depth(x.path), dy = path_depth(y.path);
            if (dx != dy) return dx < dy;
            if (x.path.size() != y.path.size()) return x.path.size() < y.path.size();
            break;
        }
        case Strategy::keep_preferred_folder:
            if (rank[a] != rank[b]) return rank[a] < rank[b];
            break;
        case Strategy::remove_from_downloads_first: {
            const bool ox = is_disposable_path(x.path), oy = is_disposable_path(y.path);
            if (ox != oy) return !ox;
            break;
        }
        }
        if (x.modified_ms != y.modified_ms) return x.modified_ms > y.modified_ms;
        if (x.created_ms != y.created_ms) return x.created_ms > y.created_ms;
        if (rank[a] != rank[b]) return rank[a] < rank[b];
        const auto dx = path_depth(x.path), dy = path_depth(y.path);
        if (dx != dy) return dx < dy;
        if (x.path.size() != y.path.size()) return x.path.size() < y.path.size();
        return x.path < y.path;
    };
    std::vector<std::size_t> order(copies.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    selection.keep = *std::min_element(order.begin(), order.end(), better);
    std::size_t held = 0;
    for (std::size_t i = 0; i < copies.size(); ++i) {
        if (i == selection.keep) continue;
        if (copies[i].protected_location || copies[i].open_finding) { ++held; continue; }
        selection.remove[i] = true;
    }
    selection.reason = std::string(strategy_name(strategy));
    if (held) selection.reason += "; " + std::to_string(held) + " protected or under-review copies left for you to decide";
    return selection;
}

} // namespace zeroday::dupes
