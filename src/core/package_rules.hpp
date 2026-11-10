#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Malicious / obfuscated package scanner policy (PLAN.md §10). Portable: no Qt,
// no file system, no network. Everything here is static text analysis; nothing
// is executed, required, imported or contacted. Encoded text may be decoded in
// memory, bounded, for display only.
namespace zeroday::pkg {

constexpr std::string_view kRuleSetVersion = "1";

enum class Ecosystem { npm, python, editor_extension };
// weak: obfuscation or naming alone; medium: worth a look; strong: install-time execution,
// decode-then-execute, or sensitive access plus egress.
enum class Strength { weak, medium, strong };
enum class Verdict { none, needs_review, known_malicious };
// high is reserved for an exact offline IOC match; heuristics never exceed medium.
enum class Severity { none, low, medium, high };

[[nodiscard]] std::string_view ecosystem_name(Ecosystem ecosystem);
[[nodiscard]] std::string_view strength_name(Strength strength);
[[nodiscard]] std::string_view severity_name(Severity severity);

// Rule ids (all version kRuleSetVersion).
namespace rule {
constexpr std::string_view ioc = "package.ioc.known_malicious";
constexpr std::string_view install_exec = "package.install_script.exec";
constexpr std::string_view install_shell = "package.install_script.shell";
constexpr std::string_view decode_exec = "package.decode_exec";
constexpr std::string_view sensitive_egress = "package.sensitive_access_egress";
constexpr std::string_view native_drop = "package.native_drop";
constexpr std::string_view pth_exec = "package.python.pth_exec";
constexpr std::string_view hex_identifiers = "package.obfuscation.hex_identifiers";
constexpr std::string_view encoded_literal = "package.obfuscation.encoded_literal";
constexpr std::string_view typosquat = "package.typosquat";
} // namespace rule

// Plain-language "why" for a rule id; empty for an unknown id.
[[nodiscard]] std::string_view rule_description(std::string_view rule_id);

struct Signal {
    std::string rule;
    Strength strength{Strength::weak};
    std::string file;         // path relative to the package folder, forward slashes
    std::size_t offset{0};    // byte offset of the match inside the file (0 for manifest fields)
    std::string excerpt;      // printable, bounded
    std::string detail;       // what exactly matched, plus any bounded decode preview
};

// ---- Text helpers --------------------------------------------------------------------

[[nodiscard]] double shannon_entropy(std::string_view text);
// A printable single-line excerpt around [offset, offset+length), at most `max_chars` long.
[[nodiscard]] std::string excerpt_of(std::string_view text, std::size_t offset, std::size_t length, std::size_t max_chars = 120);
// Decodes base64 (or hex when it looks like hex) in memory, at most `max_output` bytes, and at most
// `max_depth` nested layers. Returns printable text for display, or "binary data (N bytes)".
// Never written to disk or executed. Empty when `encoded` is not decodable.
[[nodiscard]] std::string decode_preview(std::string_view encoded, std::size_t max_output = 96, int max_depth = 2);

// ---- Files -------------------------------------------------------------------------------

enum class FileKind { javascript, python, shell, powershell, batch, pth, manifest, other };
[[nodiscard]] FileKind classify_file(std::string_view file_name);
// Files the scanner reads: code and install-time scripts, never images, maps, docs or archives.
[[nodiscard]] bool is_scannable(std::string_view file_name);

// ---- package.json -------------------------------------------------------------------------

struct Manifest {
    bool valid{false};
    std::string name;
    std::string version;
    // Only preinstall / install / postinstall, the scripts npm runs when a package is installed.
    std::vector<std::pair<std::string, std::string>> install_scripts;
};
[[nodiscard]] Manifest parse_package_json(std::string_view text);
// The local file an install command runs (for example "node scripts/setup.js"), if any.
[[nodiscard]] std::optional<std::string> install_script_target(std::string_view command);
// Signals for one install-time command line.
[[nodiscard]] std::vector<Signal> scan_install_command(std::string_view script_name, std::string_view command,
                                                      std::string_view file);

// ---- Source text ---------------------------------------------------------------------------

// Signals for one source file. `install_time`: the file is run by an install script (or is
// setup.py), which makes a native drop more relevant.
[[nodiscard]] std::vector<Signal> scan_text(std::string_view relative_file, std::string_view text, bool install_time);

// ---- Names ---------------------------------------------------------------------------------

// The popular package a name is one edit away from (not equal to), if any.
[[nodiscard]] std::optional<std::string> typosquat_of(Ecosystem ecosystem, std::string_view name);
[[nodiscard]] std::size_t edit_distance(std::string_view a, std::string_view b);  // Damerau-Levenshtein (adjacent swaps)
[[nodiscard]] std::size_t popular_name_count();

// ---- Offline IOC list ------------------------------------------------------------------------

struct IocEntry {
    Ecosystem ecosystem{Ecosystem::npm};
    std::string name;
    std::string version;    // "*" matches any version
    std::string reference;  // where the entry comes from (advisory id, URL or "synthetic")
    std::string note;
};

// Line format: `ecosystem|name|version|reference|note`; ecosystem is npm, python or editor.
// Header comments `# key: value` carry as-of, source, license and synthetic (true/false).
struct IocList {
    std::vector<IocEntry> entries;
    std::string as_of, source, license;
    bool synthetic{true};  // unless the list says otherwise, it is treated as test data
    std::string error;     // non-empty when parsing failed
    [[nodiscard]] const IocEntry* match(Ecosystem ecosystem, std::string_view name, std::string_view version) const;
};
[[nodiscard]] IocList parse_ioc_list(std::string_view text);

// ---- Classification --------------------------------------------------------------------------

struct Assessment {
    Verdict verdict{Verdict::none};
    Severity severity{Severity::none};
    std::string rule;      // the rule that decided (the strongest signal's rule, or the IOC rule)
    std::string summary;   // one sentence for the UI, never "malicious" unless an IOC matched
    std::size_t strong{0}, medium{0}, weak{0};  // distinct rules per strength
};
// Signals of one package (all files). Weak signals alone are `low`; any strong or medium signal
// is `medium` needs_review; only an IOC match is `high` known_malicious. Minified or obfuscated
// code alone never reaches medium.
[[nodiscard]] Assessment assess(const std::vector<Signal>& all_signals, bool ioc_match);
// Findings (the Findings page) are created for medium and high only.
[[nodiscard]] bool flows_to_findings(const Assessment& assessment);

} // namespace zeroday::pkg
