#include "core/html_report.hpp"

#include <algorithm>
#include <array>
#include <cstdio>

namespace zeroday::report {
namespace {

constexpr std::string_view kReplacement = "\xEF\xBF\xBD";  // U+FFFD
constexpr unsigned kBytesPerUnit = 1024;
constexpr int kSecondsPerMinute = 60;
constexpr int kSecondsPerHour = 3600;

bool is_word_byte(unsigned char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0x80;
}

unsigned char ascii_lower(unsigned char c) { return (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c + 32) : c; }

bool is_hidden_codepoint(char32_t cp) {
    // C0/C1 controls and every Unicode bidirectional formatting character.
    if ((cp < 0x20 && cp != '\t' && cp != '\n') || cp == 0x7F || (cp >= 0x80 && cp <= 0x9F)) return true;
    return cp == 0x061C || cp == 0x200E || cp == 0x200F || (cp >= 0x202A && cp <= 0x202E) ||
           (cp >= 0x2066 && cp <= 0x2069);
}

void append_marker(std::string& out, char32_t cp) {
    std::array<char, 16> buffer{};
    std::snprintf(buffer.data(), buffer.size(), "[U+%04X]", static_cast<unsigned>(cp));
    out += buffer.data();
}

// Decodes one UTF-8 sequence starting at `i`; returns its length, 0 when invalid.
std::size_t decode_utf8(std::string_view text, std::size_t i, char32_t& cp) {
    const auto lead = static_cast<unsigned char>(text[i]);
    std::size_t length = 0;
    char32_t minimum = 0;
    if (lead >= 0xC2 && lead <= 0xDF) { length = 2; cp = lead & 0x1F; minimum = 0x80; }
    else if (lead >= 0xE0 && lead <= 0xEF) { length = 3; cp = lead & 0x0F; minimum = 0x800; }
    else if (lead >= 0xF0 && lead <= 0xF4) { length = 4; cp = lead & 0x07; minimum = 0x10000; }
    else return 0;
    if (i + length > text.size()) return 0;
    for (std::size_t k = 1; k < length; ++k) {
        const auto next = static_cast<unsigned char>(text[i + k]);
        if ((next & 0xC0) != 0x80) return 0;
        cp = (cp << 6) | (next & 0x3F);
    }
    if (cp < minimum || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return 0;
    return length;
}

std::string format_count(std::uint64_t value) {
    auto digits = std::to_string(value);
    for (auto at = static_cast<std::ptrdiff_t>(digits.size()) - 3; at > 0; at -= 3)
        digits.insert(static_cast<std::size_t>(at), ",");
    return digits;
}

std::string plural(std::uint64_t count, std::string_view one, std::string_view many) {
    return format_count(count) + " " + std::string(count == 1 ? one : many);
}

bool valid_logo(std::string_view uri) {
    constexpr std::array<std::string_view, 2> kPrefixes{"data:image/svg+xml;base64,", "data:image/png;base64,"};
    for (const auto prefix : kPrefixes) {
        if (uri.substr(0, prefix.size()) != prefix || uri.size() == prefix.size()) continue;
        return std::all_of(uri.begin() + static_cast<std::ptrdiff_t>(prefix.size()), uri.end(), [](char c) {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '+' || c == '/' || c == '=';
        });
    }
    return false;
}

std::string_view severity_class(Severity severity) {
    switch (severity) {
    case Severity::high: return "high";
    case Severity::medium: return "medium";
    case Severity::info: return "info";
    case Severity::trusted: return "trusted";
    }
    return "medium";
}

std::string_view state_label(std::string_view state) {
    if (state == "completed") return "Completed";
    if (state == "partial") return "Partial";
    if (state == "skipped") return "Skipped";
    if (state == "unsupported") return "Unsupported";
    if (state == "failed") return "Failed";
    if (state == "cancelled") return "Cancelled";
    if (state == "interrupted") return "Interrupted";
    return state;
}

constexpr std::string_view kStyle = R"CSS(
:root{--bg:#f6f7f9;--panel:#fff;--text:#16181d;--muted:#555c68;--line:#d9dde3;--accent:#2457c5;
--high:#b42318;--high-bg:#fdecea;--medium:#8a5300;--medium-bg:#fff4e0;--info:#1f5fa8;--info-bg:#e8f1fb;
--trusted:#2b6b3a;--trusted-bg:#e7f4ea;--mono:Consolas,"Cascadia Mono","Courier New",monospace}
@media (prefers-color-scheme:dark){:root{--bg:#121417;--panel:#1b1e23;--text:#e8eaed;--muted:#a3a9b3;
--line:#2f343c;--accent:#7aa7ff;--high:#ff8a80;--high-bg:#3a1714;--medium:#ffc266;--medium-bg:#352610;
--info:#8cc4ff;--info-bg:#132a42;--trusted:#86d29a;--trusted-bg:#14301c}}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--text);font:15px/1.5 "Segoe UI",system-ui,sans-serif}
header.top{display:flex;gap:16px;align-items:center;padding:20px 24px;background:var(--panel);border-bottom:1px solid var(--line)}
header.top img{width:44px;height:44px}
h1{font-size:22px;margin:0}h2{font-size:18px;margin:0;display:inline}h3{font-size:15px;margin:18px 0 8px}
.sub{margin:2px 0 0;color:var(--muted)}
.badge{margin-left:auto;padding:4px 10px;border:1px solid var(--line);border-radius:999px;font-size:13px;color:var(--muted)}
main{max-width:1180px;margin:0 auto;padding:20px 24px 40px}
section,details{background:var(--panel);border:1px solid var(--line);border-radius:8px;padding:16px 18px;margin:0 0 16px}
summary{cursor:pointer}summary::marker{color:var(--muted)}
details[open]>summary{margin-bottom:12px}
.lead{font-size:16px;margin:8px 0 14px}
.tiles{display:flex;flex-wrap:wrap;gap:10px;margin:0 0 14px}
.tile{min-width:120px;padding:8px 12px;border-radius:6px;border:1px solid var(--line)}
.tile b{display:block;font-size:20px}
dl.kv{display:grid;grid-template-columns:minmax(140px,max-content) 1fr;gap:4px 16px;margin:0}
dl.kv dt{color:var(--muted)}dl.kv dd{margin:0;min-width:0;overflow-wrap:anywhere}
table{border-collapse:collapse;width:100%;font-size:14px}
th,td{text-align:left;padding:6px 8px;border-bottom:1px solid var(--line);vertical-align:top;overflow-wrap:anywhere}
th{color:var(--muted);font-weight:600}td.num,th.num{text-align:right;white-space:nowrap}
.mono,.path{font-family:var(--mono);font-size:13px}
.path{margin:6px 0;font-size:14px;font-weight:600;overflow-wrap:anywhere;word-break:break-all}
.note{color:var(--muted);margin:0 0 10px}
.finding{border:1px solid var(--line);border-left:4px solid var(--medium);border-radius:6px;padding:10px 14px;margin:0 0 10px}
.finding.high{border-left-color:var(--high)}.finding.info{border-left-color:var(--info)}.finding.trusted{border-left-color:var(--trusted)}
.sev{display:inline-block;padding:1px 8px;border-radius:4px;font-size:12px;font-weight:700;letter-spacing:.02em}
.sev.high{color:var(--high);background:var(--high-bg)}.sev.medium{color:var(--medium);background:var(--medium-bg)}
.sev.info{color:var(--info);background:var(--info-bg)}.sev.trusted{color:var(--trusted);background:var(--trusted-bg)}
.rule{color:var(--muted);margin-left:8px}
.state-completed{color:var(--trusted)}.state-failed,.state-cancelled,.state-interrupted{color:var(--high)}
.state-partial,.state-skipped,.state-unsupported{color:var(--medium)}
footer{max-width:1180px;margin:0 auto;padding:0 24px 32px;color:var(--muted);font-size:13px}
@media print{body{background:#fff;color:#000;font-size:11pt}header.top{border:0}
section,details{border:0;padding:0;margin:0 0 14pt}#findings,#coverage{break-before:page}
.finding,tr{break-inside:avoid}summary::marker{content:""}}
)CSS";

class Writer {
public:
    Writer(std::ostream& out, const ReportData& data, const Options& options) : out_(out), data_(data), options_(options) {
        if (options.redact) {
            if (!data.system.user.empty()) names_.push_back(data.system.user);
            if (!data.system.computer.empty()) names_.push_back(data.system.computer);
            for (const auto& name : options.also_redact)
                if (!name.empty()) names_.push_back(name);
            std::sort(names_.begin(), names_.end(), [](const auto& a, const auto& b) { return a.size() > b.size(); });
        }
    }

    void write() {
        head();
        top();
        out_ << "<main>\n";
        summary();
        scan();
        system();
        findings();
        coverage();
        for (const auto& table : data_.details) details(table);
        actions();
        out_ << "</main>\n";
        footer();
        out_ << "</body>\n</html>\n";
    }

private:
    std::string text(std::string_view value) const {
        if (names_.empty()) return escape_html(value);
        return escape_html(redact_names(value, names_, "[redacted]"));
    }

    void item(std::string_view label, std::string_view value, bool mono = false) {
        if (value.empty()) return;
        out_ << "<dt>" << text(label) << "</dt><dd" << (mono ? " class=\"mono\"" : "") << ">" << text(value) << "</dd>\n";
    }

    void head() {
        out_ << "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n"
                "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; style-src 'unsafe-inline'; img-src data:\">\n"
                "<meta name=\"referrer\" content=\"no-referrer\">\n"
                "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
                "<meta name=\"color-scheme\" content=\"light dark\">\n"
                "<meta name=\"generator\" content=\"ZeroDay Scanner " << text(data_.header.app_version) << "\">\n"
             << "<title>ZeroDay Scanner report - " << text(data_.header.scan_types) << " - "
             << text(data_.header.generated_utc) << "</title>\n<style>" << kStyle << "</style>\n</head>\n<body>\n";
    }

    void top() {
        out_ << "<header class=\"top\">\n";
        if (valid_logo(data_.logo_data_uri)) out_ << "<img alt=\"\" src=\"" << data_.logo_data_uri << "\">\n";
        out_ << "<div><h1>ZeroDay Scanner report</h1><p class=\"sub\">" << text(data_.header.scan_types)
             << " &middot; generated " << text(data_.header.generated_utc) << " UTC</p></div>\n";
        if (options_.redact) out_ << "<span class=\"badge\">Computer and user names redacted</span>\n";
        out_ << "</header>\n";
    }

    std::array<std::uint64_t, 4> severity_counts() const {
        std::array<std::uint64_t, 4> counts{};
        for (const auto& finding : data_.findings) ++counts[static_cast<std::size_t>(finding.severity)];
        return counts;
    }

    void summary() {
        out_ << "<section id=\"summary\">\n<h2>Summary</h2>\n<p class=\"lead\">" << text(summary_sentence(data_)) << "</p>\n";
        const auto counts = severity_counts();
        out_ << "<div class=\"tiles\">\n";
        for (const auto severity : {Severity::high, Severity::medium, Severity::info, Severity::trusted}) {
            out_ << "<div class=\"tile\"><span class=\"sev " << severity_class(severity) << "\">" << severity_label(severity)
                 << "</span><b>" << format_count(counts[static_cast<std::size_t>(severity)]) << "</b></div>\n";
        }
        out_ << "</div>\n<dl class=\"kv\">\n";
        const auto count = [&](std::string_view label, const std::optional<std::uint64_t>& value) {
            if (value) item(label, format_count(*value));
        };
        count("Files discovered", data_.counts.discovered);
        count("Completed", data_.counts.completed);
        count("Hashed (SHA-256)", data_.counts.hashed);
        count("Skipped", data_.counts.skipped);
        count("Failed", data_.counts.failed);
        count("Items checked", data_.counts.checked);
        if (data_.counts.bytes_read) item("Bytes read", format_bytes(*data_.counts.bytes_read));
        const auto gaps = std::count_if(data_.coverage.begin(), data_.coverage.end(),
                                        [](const auto& row) { return row.state != "completed"; });
        item("Checks not completed", format_count(static_cast<std::uint64_t>(gaps)));
        out_ << "</dl>\n";
        if (!data_.note.empty()) out_ << "<p class=\"note\">" << text(data_.note) << "</p>\n";
        out_ << "</section>\n";
    }

    void scan() {
        const auto& h = data_.header;
        out_ << "<details open id=\"scan\"><summary><h2>Scan</h2></summary>\n<dl class=\"kv\">\n";
        item("App version", h.app_version);
        item("Report generated (UTC)", h.generated_utc);
        item("Scan ID", h.scan_id, true);
        item("Scan type", h.scan_types);
        item("Result", std::string(state_label(h.state)));
        item("Started (UTC)", h.started_utc);
        item("Finished (UTC)", h.finished_utc);
        if (h.duration_seconds) item("Duration", format_duration(*h.duration_seconds));
        item("Rights", h.administrator ? "Administrator"
                                       : "Limited mode (not elevated): some protected locations may be unreadable");
        item("Indicator feed", h.indicator_feed);
        item("Rule versions", h.rule_versions);
        out_ << "</dl>\n</details>\n";
    }

    void system() {
        const auto& s = data_.system;
        out_ << "<details open id=\"system\"><summary><h2>This system</h2></summary>\n"
                "<p class=\"note\">Read locally when the report was saved. Nothing was sent anywhere.</p>\n<dl class=\"kv\">\n";
        item("Operating system", s.os_name);
        item("Version", s.os_version);
        item("Architecture", s.architecture);
        item("Computer name", options_.redact ? std::string("Hidden (redacted)") : s.computer);
        item("User name", options_.redact ? std::string("Hidden (redacted)") : s.user);
        std::string cpu = s.cpu;
        if (s.physical_cores || s.logical_cores) {
            cpu += (cpu.empty() ? "" : ", ") + std::to_string(s.physical_cores) + " cores / " +
                   std::to_string(s.logical_cores) + " logical processors";
        }
        item("Processor", cpu);
        if (s.total_ram_bytes) item("Memory", format_bytes(s.total_ram_bytes));
        for (const auto& adapter : s.graphics) item("Graphics", adapter);
        out_ << "</dl>\n";
        if (!s.drives.empty()) {
            out_ << "<h3>Local drives</h3>\n<table><thead><tr><th>Drive</th><th>Label</th><th>File system</th><th>Type</th>"
                    "<th>Disk</th><th class=\"num\">Size</th><th class=\"num\">Free</th></tr></thead><tbody>\n";
            for (const auto& d : s.drives) {
                out_ << "<tr><td class=\"mono\">" << text(d.root) << "</td><td>" << text(d.label) << "</td><td>"
                     << text(d.file_system) << "</td><td>" << text(d.kind) << "</td><td>" << text(d.disk) << "</td>";
                if (d.ready) out_ << "<td class=\"num\">" << format_bytes(d.total_bytes) << "</td><td class=\"num\">" << format_bytes(d.free_bytes) << "</td>";
                else out_ << "<td class=\"num\" colspan=\"2\">Not ready</td>";
                out_ << "</tr>\n";
            }
            out_ << "</tbody></table>\n";
        }
        out_ << "</details>\n";
    }

    void finding(const Finding& f) {
        const auto cls = severity_class(f.severity);
        out_ << "<article class=\"finding " << cls << "\">\n<div><span class=\"sev " << cls << "\">" << severity_label(f.severity)
             << "</span><span class=\"rule\">" << text(f.rule_id);
        if (!f.rule_version.empty()) out_ << " v" << text(f.rule_version);
        out_ << "</span></div>\n<p class=\"path\">" << text(f.location.empty() ? std::string("(no location recorded)") : f.location) << "</p>\n";
        if (!f.explanation.empty()) out_ << "<p>" << text(f.explanation) << "</p>\n";
        out_ << "<dl class=\"kv\">\n";
        item("SHA-256", f.sha256, true);
        if (f.size_bytes) item("Size", format_bytes(*f.size_bytes) + " (" + format_count(*f.size_bytes) + " bytes)");
        item("Artifact", f.artifact_kind);
        item("Evidence", f.evidence);
        item("Verdict", f.verdict);
        item("Indicator", f.indicator, true);
        item("Indicator tier", f.tier);
        item("Source", f.source);
        item("First seen (UTC)", f.first_seen_utc);
        item("Last seen (UTC)", f.last_seen_utc);
        item("Your decision", f.decision.empty() ? std::string("None recorded") : f.decision);
        out_ << "</dl>\n</article>\n";
    }

    void findings() {
        out_ << "<details open id=\"findings\"><summary><h2>Findings (" << format_count(data_.findings.size()) << ")</h2></summary>\n";
        if (data_.total_findings && *data_.total_findings > data_.findings.size()) {
            out_ << "<p class=\"note\">This report lists " << format_count(data_.findings.size()) << " of "
                 << format_count(*data_.total_findings) << " findings. The rest remain in the local database.</p>\n";
        }
        if (data_.findings.empty()) out_ << "<p>No findings were recorded in the checks that ran.</p>\n";
        for (const auto severity : {Severity::high, Severity::medium, Severity::info, Severity::trusted}) {
            const auto count = std::count_if(data_.findings.begin(), data_.findings.end(),
                                             [&](const auto& f) { return f.severity == severity; });
            if (count == 0) continue;
            out_ << "<h3>" << severity_label(severity) << " (" << format_count(static_cast<std::uint64_t>(count)) << ")</h3>\n";
            for (const auto& f : data_.findings)
                if (f.severity == severity) finding(f);
        }
        out_ << "<p class=\"note\">A SHA-256 identifies file content, not maliciousness. \"Trusted\" means you marked "
                "that exact content as safe; it is your decision, not a verdict, and never hides a published indicator match.</p>\n"
                "</details>\n";
    }

    void coverage() {
        out_ << "<details open id=\"coverage\"><summary><h2>Coverage</h2></summary>\n"
                "<p class=\"note\">Skipped, unsupported, failed and cancelled checks were not checked; they are not clean results.</p>\n";
        if (data_.coverage.empty()) { out_ << "<p>No coverage records were saved for this scan.</p>\n</details>\n"; return; }
        out_ << "<table><thead><tr><th>Check</th><th>State</th><th>Reason</th></tr></thead><tbody>\n";
        for (const auto& row : data_.coverage) {
            out_ << "<tr><td>" << text(row.check) << "</td><td class=\"state-" << text(row.state) << "\">"
                 << text(state_label(row.state)) << "</td><td>" << text(row.reason) << "</td></tr>\n";
        }
        out_ << "</tbody></table>\n</details>\n";
    }

    void details(const Table& table) {
        out_ << "<details open><summary><h2>" << text(table.title) << "</h2></summary>\n";
        if (!table.note.empty()) out_ << "<p class=\"note\">" << text(table.note) << "</p>\n";
        if (table.rows.empty()) { out_ << "<p>Nothing was recorded.</p>\n</details>\n"; return; }
        const auto numeric = [&](std::size_t column) { return column < table.numeric.size() && table.numeric[column]; };
        out_ << "<table><thead><tr>";
        for (std::size_t c = 0; c < table.columns.size(); ++c)
            out_ << "<th" << (numeric(c) ? " class=\"num\"" : "") << ">" << text(table.columns[c]) << "</th>";
        out_ << "</tr></thead><tbody>\n";
        for (const auto& row : table.rows) {
            out_ << "<tr>";
            for (std::size_t c = 0; c < row.size(); ++c) {
                const char* cls = numeric(c) ? " class=\"num\"" : (c == 0 && table.monospace_first ? " class=\"mono\"" : "");
                out_ << "<td" << cls << ">" << text(row[c]) << "</td>";
            }
            out_ << "</tr>\n";
        }
        out_ << "</tbody></table>\n</details>\n";
    }

    void actions() {
        out_ << "<details open id=\"actions\"><summary><h2>Actions taken</h2></summary>\n";
        if (data_.actions.empty()) { out_ << "<p>No quarantine, restore or delete actions were recorded for this scan.</p>\n</details>\n"; return; }
        out_ << "<table><thead><tr><th>Time (UTC)</th><th>Action</th><th>Item</th><th>Outcome</th><th>Detail</th></tr></thead><tbody>\n";
        for (const auto& a : data_.actions) {
            out_ << "<tr><td>" << text(a.time_utc) << "</td><td>" << text(a.action) << "</td><td class=\"mono\">"
                 << text(a.target) << "</td><td>" << text(a.state) << "</td><td>" << text(a.detail) << "</td></tr>\n";
        }
        out_ << "</tbody></table>\n</details>\n";
    }

    void footer() {
        out_ << "<footer><p>Generated locally by ZeroDay Scanner. This file was not uploaded anywhere. It contains full "
                "paths and system details; share it only with people you trust. Findings are reasons to review, not proof "
                "of infection, and a clean result covers only the checks that completed.</p></footer>\n";
    }

    std::ostream& out_;
    const ReportData& data_;
    const Options& options_;
    std::vector<std::string> names_;
};

} // namespace

std::string_view severity_label(Severity severity) {
    switch (severity) {
    case Severity::high: return "High";
    case Severity::medium: return "Medium";
    case Severity::info: return "Info";
    case Severity::trusted: return "Trusted";
    }
    return "Medium";
}

Severity classify_severity(std::string_view verdict, std::string_view evidence, std::string_view tier, bool trusted,
                           bool trust_conflict) {
    if (verdict == "known_malicious" || evidence == "known_malicious_hash") return Severity::high;
    if (trusted && !trust_conflict) return Severity::trusted;
    if (verdict == "benign" || verdict == "known_benign" || tier == "heuristic-info") return Severity::info;
    return Severity::medium;
}

std::string escape_html(std::string_view text) {
    std::string out;
    out.reserve(text.size() + text.size() / 8);
    for (std::size_t i = 0; i < text.size();) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c < 0x80) {
            switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default:
                if (is_hidden_codepoint(c)) append_marker(out, c);
                else out += static_cast<char>(c);
            }
            ++i;
            continue;
        }
        char32_t cp = 0;
        const auto length = decode_utf8(text, i, cp);
        if (length == 0) { out += kReplacement; ++i; continue; }
        if (is_hidden_codepoint(cp)) append_marker(out, cp);
        else out.append(text.substr(i, length));
        i += length;
    }
    return out;
}

std::string redact_names(std::string_view text, const std::vector<std::string>& names, std::string_view replacement) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        bool replaced = false;
        if (i == 0 || !is_word_byte(static_cast<unsigned char>(text[i - 1]))) {
            for (const auto& name : names) {
                if (name.empty() || i + name.size() > text.size()) continue;
                bool same = true;
                for (std::size_t k = 0; k < name.size() && same; ++k)
                    same = ascii_lower(static_cast<unsigned char>(text[i + k])) == ascii_lower(static_cast<unsigned char>(name[k]));
                const auto end = i + name.size();
                if (same && (end == text.size() || !is_word_byte(static_cast<unsigned char>(text[end])))) {
                    out += replacement;
                    i = end;
                    replaced = true;
                    break;
                }
            }
        }
        if (!replaced) out += text[i++];
    }
    return out;
}

std::string format_bytes(std::uint64_t bytes) {
    constexpr std::array<std::string_view, 6> kUnits{"bytes", "KiB", "MiB", "GiB", "TiB", "PiB"};
    if (bytes < kBytesPerUnit) return std::to_string(bytes) + (bytes == 1 ? " byte" : " bytes");
    auto value = static_cast<double>(bytes);
    std::size_t unit = 0;
    while (value >= kBytesPerUnit && unit + 1 < kUnits.size()) { value /= kBytesPerUnit; ++unit; }
    std::array<char, 32> buffer{};
    std::snprintf(buffer.data(), buffer.size(), "%.1f ", value);
    return std::string(buffer.data()) + std::string(kUnits[unit]);
}

std::string format_duration(std::int64_t seconds) {
    if (seconds < 0) return "Unknown";
    const auto hours = seconds / kSecondsPerHour;
    const auto minutes = (seconds % kSecondsPerHour) / kSecondsPerMinute;
    const auto rest = seconds % kSecondsPerMinute;
    std::string out;
    if (hours) out += std::to_string(hours) + " h ";
    if (hours || minutes) out += std::to_string(minutes) + " min ";
    out += std::to_string(rest) + " s";
    return out;
}

std::string summary_sentence(const ReportData& data) {
    std::uint64_t high = 0, medium = 0;
    for (const auto& f : data.findings) {
        if (f.severity == Severity::high) ++high;
        else if (f.severity == Severity::medium) ++medium;
    }
    const auto gaps = static_cast<std::uint64_t>(std::count_if(
        data.coverage.begin(), data.coverage.end(), [](const auto& row) { return row.state != "completed"; }));
    std::string out;
    if (data.header.state == "cancelled") out += "The scan was cancelled before it finished. ";
    else if (data.header.state == "failed" || data.header.state == "interrupted") out += "The scan did not finish. ";
    if (high) {
        out += plural(high, "finding matches", "findings match") +
               " published indicators. Review each one below; its evidence and source are listed with it.";
    } else if (medium) {
        out += plural(medium, "item needs", "items need") +
               " review. None matches a published indicator; these are reasons to look, not verdicts.";
    } else {
        out += "Nothing needs review in the checks that completed.";
    }
    if (gaps) out += " " + plural(gaps, "check", "checks") + " did not complete, so those areas were not checked (see Coverage).";
    if (!high) out += " This does not prove the system is free of malware.";
    return out;
}

void write_html(std::ostream& out, const ReportData& data, const Options& options) {
    Writer(out, data, options).write();
}

} // namespace zeroday::report
