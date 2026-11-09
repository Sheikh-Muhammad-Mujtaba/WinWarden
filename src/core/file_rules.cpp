#include "core/file_rules.hpp"

#include <algorithm>
#include <array>
#include <cctype>

namespace zeroday {
namespace {

std::string lower_ascii(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::string normalized_path(std::string_view path) {
    auto out = lower_ascii(path);
    std::replace(out.begin(), out.end(), '\\', '/');
    return out;
}

std::string_view file_name(std::string_view path) {
    const auto slash = path.find_last_of("/\\");
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

// Extension including the dot, or empty. A leading dot alone (".profile") is not one.
std::string_view final_extension(std::string_view name) {
    const auto dot = name.find_last_of('.');
    if (dot == std::string_view::npos || dot == 0) return {};
    return name.substr(dot);
}

template <std::size_t N>
bool contains(const std::array<std::string_view, N>& values, std::string_view value) {
    return std::find(values.begin(), values.end(), value) != values.end();
}

// Types a person opens by double-clicking. DLL/SYS are loaded, not opened, so a
// document-looking name before them is not a user lure.
constexpr std::array<std::string_view, 15> kLaunchable{
    ".exe", ".scr", ".com", ".pif", ".bat", ".cmd", ".js", ".jse", ".vbs", ".vbe",
    ".wsf", ".hta", ".ps1", ".lnk", ".msi"};
constexpr std::array<std::string_view, 16> kDecoy{
    ".pdf", ".doc", ".docx", ".xls", ".xlsx", ".ppt", ".pptx", ".txt",
    ".rtf", ".jpg", ".jpeg", ".png", ".gif", ".mp3", ".mp4", ".zip"};
constexpr std::array<std::string_view, 4> kExecutable{".exe", ".dll", ".sys", ".scr"};
constexpr std::array<std::string_view, 5> kScript{".bat", ".cmd", ".ps1", ".vbs", ".js"};
constexpr std::array<std::string_view, 3> kMacro{".xlsm", ".docm", ".pptm"};
constexpr std::size_t kMinPadding = 2;

bool is_space(char c) { return c == ' ' || c == '\t'; }

} // namespace

bool is_user_launchable_extension(std::string_view extension) {
    return contains(kLaunchable, lower_ascii(extension));
}

bool has_bidi_control(std::string_view name) {
    // U+202A..U+202E (E2 80 AA..AE) and U+2066..U+2069 (E2 81 A6..A9) in UTF-8.
    for (std::size_t i = 0; i + 2 < name.size(); ++i) {
        const auto a = static_cast<unsigned char>(name[i]);
        const auto b = static_cast<unsigned char>(name[i + 1]);
        const auto c = static_cast<unsigned char>(name[i + 2]);
        if (a != 0xE2) continue;
        if (b == 0x80 && c >= 0xAA && c <= 0xAE) return true;
        if (b == 0x81 && c >= 0xA6 && c <= 0xA9) return true;
    }
    return false;
}

bool is_windows_system_location(std::string_view path) {
    const auto folded = normalized_path(path);
    constexpr std::array<std::string_view, 4> kSystem{
        "/windows/winsxs/", "/windows/system32/", "/windows/syswow64/", "/windows/servicing/"};
    return std::any_of(kSystem.begin(), kSystem.end(),
                       [&](std::string_view part) { return folded.find(part) != std::string::npos; });
}

std::optional<FileRuleResult> classify_local_file(std::string_view path) {
    const auto folded = normalized_path(path);
    const std::string name(file_name(path));
    const auto lower_name = lower_ascii(name);
    const std::string ext(final_extension(lower_name));
    const bool executable = contains(kExecutable, ext);
    const bool script = contains(kScript, ext);

    if (folded.find("/start menu/programs/startup/") != std::string::npos && (executable || script)) {
        return FileRuleResult{"local-startup-executable-or-script", "persistence",
            "Executable or script is in a user startup location. Review whether this persistence is expected.",
            false};
    }

    if (is_user_launchable_extension(ext)) {
        if (has_bidi_control(name)) {
            return FileRuleResult{"bidi-control-in-launchable-name", "on-disk",
                "File name contains a Unicode direction-control character, which can make an executable "
                "look like a different file type.", true};
        }
        const auto stem = std::string_view(lower_name).substr(0, lower_name.size() - ext.size());
        std::size_t padding = 0;
        while (padding < stem.size() && is_space(stem[stem.size() - 1 - padding])) ++padding;
        const auto trimmed = stem.substr(0, stem.size() - padding);
        const auto decoy = final_extension(trimmed);
        if (!decoy.empty() && contains(kDecoy, decoy)) {
            if (padding >= kMinPadding) {
                return FileRuleResult{"padded-double-extension", "on-disk",
                    "File name hides its real launchable extension behind spaces after a document or "
                    "media extension.", true};
            }
            return FileRuleResult{"double-extension-executable-or-script", "on-disk",
                "File name ends in a document or media extension followed by a launchable extension "
                "(for example invoice.pdf.exe).", true};
        }
    }

    const bool temp_path = folded.find("/temp/") != std::string::npos || folded.find("/tmp/") != std::string::npos;
    if (temp_path && (executable || script)) {
        return FileRuleResult{"temp-executable-or-script", "on-disk",
            "Executable or script is located in a temporary directory. This can be legitimate, but deserves review.",
            true};
    }
    if (contains(kMacro, ext)) {
        return FileRuleResult{"macro-enabled-office-document", "on-disk",
            "Macro-enabled Office document. Review provenance before opening or enabling content.", false};
    }
    return std::nullopt;
}

} // namespace zeroday
