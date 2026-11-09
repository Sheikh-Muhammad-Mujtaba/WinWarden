// HTML report rendering tests (PLAN.md §22). Synthetic data only.
#include "core/html_report.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#endif

using namespace zeroday::report;

namespace {
int failures = 0;
void check(bool condition, const std::string& name) {
    if (!condition) { std::cerr << "FAIL: " << name << "\n"; ++failures; }
}
bool contains(const std::string& text, std::string_view needle) { return text.find(needle) != std::string::npos; }
std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}
std::string render(const ReportData& data, const Options& options = {}) {
    std::ostringstream out;
    write_html(out, data, options);
    return out.str();
}

ReportData synthetic() {
    ReportData data;
    data.header = {"0.1.0-test", "2026-11-10T09:00:00Z", "11111111-2222-3333-4444-555555555555", "File system", "partial",
                   "2026-11-10T08:58:00.000Z", "2026-11-10T08:59:05.000Z", 65, true,
                   "Synthetic indicator feed, curated 2026-01-01", "Built-in rules shipped with ZeroDay Scanner 0.1.0-test"};
    data.system.os_name = "Windows 10 Pro";
    data.system.os_version = "22H2 (build 19045.6456)";
    data.system.architecture = "x86_64";
    data.system.computer = "DESKTOP-SYNTH01";
    data.system.user = "alice";
    data.system.cpu = "Synthetic CPU @ 3.00GHz";
    data.system.physical_cores = 4;
    data.system.logical_cores = 8;
    data.system.total_ram_bytes = 17179869184ULL;
    data.system.drives = {{"C:\\", "System", "NTFS", "Fixed", "Solid-state", 512110190592ULL, 123456789012ULL, true},
                          {"E:\\", "", "", "Optical", "", 0, 0, false}};
    data.system.graphics = {"Synthetic Graphics 600"};
    data.counts.discovered = 1234;
    data.counts.completed = 1200;
    data.counts.hashed = 1190;
    data.counts.skipped = 30;
    data.counts.failed = 4;
    data.counts.bytes_read = 987654321;
    Finding high;
    high.location = "C:\\Users\\alice\\Downloads\\invoice.pdf.exe";
    high.artifact_kind = "local_file";
    high.sha256 = std::string(64, 'a');
    high.size_bytes = 48128;
    high.evidence = "known_malicious_hash";
    high.verdict = "known_malicious";
    high.rule_id = "ioc-sha256";
    high.rule_version = "1";
    high.indicator = std::string(64, 'a');
    high.tier = "published";
    high.source = "Synthetic feed (CC0)";
    high.explanation = "Exact content matches a published indicator.";
    high.first_seen_utc = "2026-11-01T10:00:00Z";
    high.last_seen_utc = "2026-11-10T08:59:00Z";
    high.decision = "Quarantined";
    high.severity = Severity::high;
    Finding medium = high;
    medium.location = "C:\\Users\\alice\\AppData\\Local\\Temp\\setup.exe";
    medium.sha256 = std::string(64, 'b');
    medium.evidence = "on-disk";
    medium.verdict = "needs_review";
    medium.rule_id = "temp-executable";
    medium.indicator.clear();
    medium.tier = "heuristic";
    medium.source = "ZeroDay file rules";
    medium.explanation = "Executable in a temporary folder.";
    medium.decision.clear();
    medium.severity = Severity::medium;
    Finding trusted = medium;
    trusted.location = "C:\\Windows\\WinSxS\\amd64_x\\Windows.Data.Pdf.dll";
    trusted.sha256 = std::string(64, 'c');
    trusted.decision = "Marked as safe on 2026-11-09T12:00:00Z";
    trusted.severity = Severity::trusted;
    data.findings = {medium, high, trusted};
    data.total_findings = 3;
    data.coverage = {{"filesystem-hash", "completed", "All readable files hashed"},
                     {"locked-files", "skipped", "4 files were locked by another program"}};
    data.details.push_back({"File types", "Totals per extension.", {"Extension", "Discovered", "Bytes read"},
                            {{".exe", "12", "1.0 MiB"}, {".dll", "40", "8.0 MiB"}}, {false, true, true}, true});
    data.actions = {{"2026-11-10T09:00:00Z", "Quarantine", "C:\\Users\\alice\\Downloads\\invoice.pdf.exe", "completed", ""}};
    data.note = "Summary report includes extension totals and up to 1000 findings.";
    data.logo_data_uri = "data:image/svg+xml;base64,PHN2Zy8+";
    return data;
}

// Counts bytes without storing them, so memory reflects only the writer.
class CountingBuffer final : public std::streambuf {
public:
    std::size_t bytes = 0;
protected:
    std::streamsize xsputn(const char*, std::streamsize count) override { bytes += static_cast<std::size_t>(count); return count; }
    int_type overflow(int_type ch) override { ++bytes; return traits_type::not_eof(ch); }
};

std::size_t peakWorkingSet() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) return counters.PeakWorkingSetSize;
#endif
    return 0;
}

void escapingTests() {
    const auto hostile = escape_html("<script>alert('x')</script>\"&");
    check(!contains(hostile, "<script"), "Markup is escaped");
    check(hostile == "&lt;script&gt;alert(&#39;x&#39;)&lt;/script&gt;&quot;&amp;", "Exact entity escaping");
    check(escape_html("evil\xE2\x80\xAEgpj.exe") == "evil[U+202E]gpj.exe", "Right-to-left override is made visible");
    check(escape_html("a\x01" "b") == "a[U+0001]b", "Control characters are made visible");
    check(escape_html("bad\xFF" "byte") == "bad\xEF\xBF\xBD" "byte", "Invalid UTF-8 becomes U+FFFD");
    check(escape_html("\xC0\xAF") == "\xEF\xBF\xBD\xEF\xBF\xBD", "Overlong UTF-8 is rejected");
    check(escape_html("\xC3\x9Cnic\xC3\xB6" "de \xE6\x96\x87\xE4\xBB\xB6 \xF0\x9F\x93\x84") ==
              "\xC3\x9Cnic\xC3\xB6" "de \xE6\x96\x87\xE4\xBB\xB6 \xF0\x9F\x93\x84", "Valid Unicode is preserved");
    check(escape_html("line\nnext\ttab") == "line\nnext\ttab", "Newlines and tabs are kept");
}

void redactionTests() {
    const std::vector<std::string> names{"Dell", "DESKTOP-ABC"};
    check(redact_names("C:\\Users\\dell\\x", names, "[r]") == "C:\\Users\\[r]\\x", "Profile folder is redacted case-insensitively");
    check(redact_names("Modell dells dell", names, "[r]") == "Modell dells [r]", "Only whole words are redacted");
    check(redact_names("\\\\desktop-abc\\share", names, "[r]") == "\\\\[r]\\share", "Computer name inside a path");
    check(redact_names("", names, "[r]").empty(), "Empty text");
}

void policyTests() {
    check(classify_severity("known_malicious", "on-disk", "", true, true) == Severity::high, "Indicator match is High");
    check(classify_severity("needs_review", "known_malicious_hash", "", false, false) == Severity::high, "Hash match is High");
    check(classify_severity("needs_review", "on-disk", "heuristic", true, false) == Severity::trusted, "Trusted disposition");
    check(classify_severity("known_malicious", "on-disk", "", true, false) == Severity::high, "Trust never hides a match");
    check(classify_severity("needs_review", "on-disk", "heuristic-info", false, false) == Severity::info, "Informational tier");
    check(classify_severity("needs_review", "on-disk", "heuristic", false, false) == Severity::medium, "Default is Medium");
    check(format_bytes(0) == "0 bytes" && format_bytes(1) == "1 byte", "Small byte counts");
    check(format_bytes(1536) == "1.5 KiB" && format_bytes(17179869184ULL) == "16.0 GiB", "Binary units");
    check(format_duration(65) == "1 min 5 s" && format_duration(3725) == "1 h 2 min 5 s" && format_duration(7) == "7 s", "Durations");

    auto data = synthetic();
    const auto sentence = summary_sentence(data);
    check(contains(sentence, "1 finding matches published indicators"), "Summary leads with indicator matches");
    check(contains(sentence, "1 check did not complete"), "Summary names coverage gaps");
    data.findings.erase(data.findings.begin() + 1);
    check(contains(summary_sentence(data), "1 item needs review"), "Summary for review items");
    check(contains(summary_sentence(data), "does not prove"), "No-match summary is not a clean bill of health");
    data.header.state = "cancelled";
    check(summary_sentence(data).find("The scan was cancelled") == 0, "Cancelled scans say so first");
}

void snapshotTest(bool update) {
    const auto html = render(synthetic());
    const std::string golden = std::string(ZERODAY_GOLDEN_DIR) + "/report_synthetic.html";
    if (update) {
        std::ofstream(golden, std::ios::binary) << html;
        std::cout << "Updated " << golden << "\n";
    }
    std::ifstream in(golden, std::ios::binary);
    const std::string expected((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    check(!expected.empty(), "Golden file exists (run with --update-golden to create it)");
    check(html == expected, "Report matches the golden snapshot");

    check(html.rfind("<!DOCTYPE html>", 0) == 0, "Starts with a doctype");
    check(contains(html, "content=\"default-src 'none'; style-src 'unsafe-inline'; img-src data:\""), "Strict CSP");
    check(!contains(lower(html), "http:") && !contains(lower(html), "https:") && !contains(html, "//"), "No web references at all");
    check(!contains(lower(html), "<script") && !contains(lower(html), "<link") && !contains(lower(html), "<a ") &&
              !contains(lower(html), "@import") && !contains(lower(html), "url("), "No scripts, links or imports");
    check(contains(html, "C:\\Users\\alice\\Downloads\\invoice.pdf.exe"), "Complete paths are shown");
    check(contains(html, "DESKTOP-SYNTH01") && contains(html, ">alice<"), "Names shown when not redacted");
    check(html.find(">High (1)<") < html.find(">Medium (1)<") && html.find(">Medium (1)<") < html.find(">Trusted (1)<"),
          "Findings are grouped High, Medium, Trusted");
    check(contains(html, "class=\"state-skipped\">Skipped<"), "Coverage gaps are labelled in text");
    check(contains(html, "@media (prefers-color-scheme:dark)") && contains(html, "@media print"), "Dark and print styles");
}

void hostileTest() {
    auto data = synthetic();
    data.findings[0].location = "C:\\evil\\<script>alert(1)</script>\"onmouseover='x'.exe";
    data.findings[0].explanation = "<img src=x onerror=alert(1)>";
    data.findings[1].location = "C:\\" + std::string(5000, 'a') + "\\deep.exe";
    data.findings[2].location = "C:\\docs\\annual\xE2\x80\xAEtxt.exe";
    data.coverage[0].reason = "<iframe src=\"https://example.invalid\">";
    data.header.scan_types = "</title><script>x</script>";
    data.logo_data_uri = "javascript:alert(1)";
    data.details[0].rows.push_back({"<b>bold</b>", "1", "2"});
    const auto html = lower(render(data));
    check(!contains(html, "<script") && !contains(html, "<iframe") && !contains(html, "<img src=x") && !contains(html, "<b>bold"),
          "Hostile names render as text");
    check(contains(html, "&lt;script&gt;alert(1)&lt;/script&gt;&quot;onmouseover=&#39;x&#39;.exe"), "Hostile path is visible as text");
    check(!contains(html, "javascript:") && !contains(html, "<img"), "Non-data logo URIs are dropped");
    check(contains(html, std::string(5000, 'a')), "Very long paths are kept whole");
    check(contains(html, "annual[u+202e]txt.exe"), "Bidi override in a file name is exposed");
}

void redactReportTest() {
    const auto data = synthetic();
    Options options;
    options.redact = true;
    options.also_redact = {"ALICE-PROFILE"};
    auto withProfile = data;
    withProfile.findings[0].location = "C:\\Users\\alice-profile\\x.exe";
    const auto html = lower(render(withProfile, options));
    check(!contains(html, "alice") && !contains(html, "desktop-synth01"), "Redact removes computer and user names everywhere");
    check(contains(html, "c:\\users\\[redacted]\\downloads\\invoice.pdf.exe"), "Redacted paths keep their structure");
    check(contains(html, "computer and user names redacted"), "Redacted reports say so");
}

void largeReportTest() {
    ReportData data = synthetic();
    constexpr std::size_t kFindings = 60000;
    data.findings.reserve(kFindings);
    const auto sample = data.findings[1];
    for (std::size_t i = data.findings.size(); i < kFindings; ++i) {
        auto copy = sample;
        copy.location = "C:\\synthetic\\folder\\file-" + std::to_string(i) + ".exe";
        data.findings.push_back(std::move(copy));
    }
    const auto before = peakWorkingSet();
    CountingBuffer buffer;
    std::ostream out(&buffer);
    write_html(out, data, {});
    const auto after = peakWorkingSet();
    constexpr std::size_t kMinimumOutput = 40ULL * 1024 * 1024;
    constexpr std::size_t kMaxGrowth = 16ULL * 1024 * 1024;
    check(buffer.bytes > kMinimumOutput, "Large report produces the full output");
    if (before) check(after - before < kMaxGrowth, "Writer memory does not grow with output size");
}
} // namespace

int main(int argc, char** argv) {
    const bool update = argc > 1 && std::string_view(argv[1]) == "--update-golden";
    try {
        escapingTests();
        redactionTests();
        policyTests();
        snapshotTest(update);
        hostileTest();
        redactReportTest();
        largeReportTest();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: unexpected exception: " << error.what() << "\n";
        return 1;
    }
    if (failures) { std::cerr << failures << " report checks failed\n"; return 1; }
    std::cout << "HTML report checks passed\n";
    return 0;
}
