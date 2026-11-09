#pragma once

#include <cstdint>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

// Self-contained HTML scan reports (PLAN.md §22). Portable: no Qt, no I/O
// besides the caller's stream. Every value is escaped; the output contains no
// scripts, external links, fonts or images apart from an optional data: logo.
namespace zeroday::report {

enum class Severity { high, medium, info, trusted };

[[nodiscard]] std::string_view severity_label(Severity severity);

// Review priority shared by the findings list and the report. A user's "Mark as
// safe" never outranks a published indicator match (`trust_conflict`).
[[nodiscard]] Severity classify_severity(std::string_view verdict, std::string_view evidence,
                                         std::string_view tier, bool trusted, bool trust_conflict);

struct Drive {
    std::string root;         // "C:\"
    std::string label;        // volume label, may be empty
    std::string file_system;  // "NTFS", may be empty
    std::string kind;         // "Fixed", "Removable", ...
    std::string disk;         // "Solid-state", "Spinning disk", "Unknown"
    std::uint64_t total_bytes{0};
    std::uint64_t free_bytes{0};
    bool ready{false};
};

struct SystemInfo {
    std::string os_name;       // "Windows 10 Pro"
    std::string os_version;    // "10.0.19045"
    std::string architecture;  // "x86_64"
    std::string computer;      // removed by the redact option
    std::string user;          // removed by the redact option
    std::string cpu;
    unsigned physical_cores{0};
    unsigned logical_cores{0};
    std::uint64_t total_ram_bytes{0};
    std::vector<Drive> drives;
    std::vector<std::string> graphics;
};

struct Header {
    std::string app_version;
    std::string generated_utc;
    std::string scan_id;
    std::string scan_types;     // "File system", "Registry", ...
    std::string state;          // completed, partial, cancelled, failed
    std::string started_utc;
    std::string finished_utc;
    std::optional<std::int64_t> duration_seconds;
    bool administrator{false};
    std::string indicator_feed;  // "Adfection IOC list (CC0), curated 2025-..."
    std::string rule_versions;   // "file rules 3; Candiru YARA 1.21.0"
};

struct Counts {
    std::optional<std::uint64_t> discovered, completed, hashed, skipped, failed, checked;
    std::optional<std::uint64_t> bytes_read;
};

struct Finding {
    std::string location;  // complete path, registry key, URL host, endpoint ...
    std::string artifact_kind;
    std::string sha256;
    std::optional<std::uint64_t> size_bytes;
    std::string evidence;
    std::string verdict;
    std::string rule_id;
    std::string rule_version;
    std::string indicator;
    std::string tier;
    std::string source;  // indicator provenance
    std::string explanation;
    std::string first_seen_utc;
    std::string last_seen_utc;
    std::string decision;  // "Ignored", "Marked as safe on ...", "Quarantined", ...
    Severity severity{Severity::medium};
};

struct CoverageRow {
    std::string check;
    std::string state;  // completed, partial, skipped, unsupported, failed, cancelled
    std::string reason;
};

// A titled table for per-scan-type details (extensions, network observations,
// later duplicates, cleanup, storage usage, packages, leftovers, health).
struct Table {
    std::string title;
    std::string note;
    std::vector<std::string> columns;
    std::vector<std::vector<std::string>> rows;
    std::vector<bool> numeric;  // right-align these columns; may be shorter than columns
    bool monospace_first{false};
};

struct ActionRow {
    std::string time_utc;
    std::string action;
    std::string target;
    std::string state;
    std::string detail;
};

struct ReportData {
    Header header;
    SystemInfo system;
    Counts counts;
    std::vector<Finding> findings;
    std::optional<std::uint64_t> total_findings;  // set when `findings` is a subset
    std::vector<CoverageRow> coverage;
    std::vector<Table> details;
    std::vector<ActionRow> actions;
    std::string note;           // e.g. how the inventory was summarised
    std::string logo_data_uri;  // only data:image/svg+xml or data:image/png base64 are used
};

struct Options {
    // Replaces the computer and user names everywhere they occur in the report,
    // including inside paths such as C:\Users\<name>\...
    bool redact{false};
    // Other spellings to hide as well, such as the profile folder name when it
    // differs from the sign-in name. Used only when `redact` is set.
    std::vector<std::string> also_redact;
};

// Escapes text for HTML element content and quoted attributes. Invalid UTF-8
// becomes U+FFFD, control characters and bidirectional overrides are shown as
// visible [U+XXXX] markers so a hostile name cannot disguise itself.
[[nodiscard]] std::string escape_html(std::string_view text);

// Whole-word, ASCII case-insensitive replacement of each name with `replacement`.
// Word boundaries are any byte that is not an ASCII letter, digit or UTF-8 byte.
[[nodiscard]] std::string redact_names(std::string_view text, const std::vector<std::string>& names,
                                       std::string_view replacement);

[[nodiscard]] std::string format_bytes(std::uint64_t bytes);
[[nodiscard]] std::string format_duration(std::int64_t seconds);

// The plain-language summary sentence at the top of the report.
[[nodiscard]] std::string summary_sentence(const ReportData& data);

// Streams the report; memory use does not grow with the size of the output.
void write_html(std::ostream& out, const ReportData& data, const Options& options);

} // namespace zeroday::report
