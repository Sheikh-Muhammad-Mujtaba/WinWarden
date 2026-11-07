#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace zeroday {

enum class Evidence { reference, configured, attempted, dns_record, contacted, persistence, file_pattern, on_disk };
enum class Verdict { unclassified, needs_review, known_malicious, known_benign };
enum class Disposition { none, ignored, quarantined, deleted };
enum class ArtifactKind { local_file, browser_record, registry_record, network_endpoint };
enum class FileAction { ignore, quarantine, restore, permanent_delete };
enum class Outcome { completed, skipped, failed };

struct Finding {
    std::string id;
    ArtifactKind kind{ArtifactKind::local_file};
    std::optional<std::string> sha256;
    Evidence evidence{Evidence::reference};
    Verdict verdict{Verdict::unclassified};
    Disposition disposition{Disposition::none};
};

struct HashMatch {
    bool seen_before{false};
    bool current_malicious_indicator{false};
    Verdict previous_verdict{Verdict::unclassified};
};

struct ActionDecision {
    bool allowed{false};
    std::string reason;
};

// A preliminary domain gate only. OS handle/identity/path checks are still required.
struct ActionContext {
    bool response_service_ready{false};
    bool explicitly_confirmed{false};
    bool identity_revalidated{false};
    bool eligible_local_file{false};
};

struct Counters {
    std::uint64_t discovered{0};
    std::uint64_t completed{0};
    std::uint64_t skipped{0};
    std::uint64_t failed{0};
    std::uint64_t hashed{0};
    std::uint64_t bytes_read{0};
    [[nodiscard]] std::uint64_t pending() const;
};

// Caller owns deduplication and thread synchronization; one observation per file identity.
class ScanStatistics {
public:
    void discover(std::string_view filename);
    void finish(std::string_view filename, Outcome outcome, bool fully_hashed = false,
                std::uint64_t bytes_read = 0);
    [[nodiscard]] const Counters& totals() const { return totals_; }
    [[nodiscard]] const std::map<std::string, Counters>& extensions() const { return extensions_; }
private:
    Counters totals_;
    std::map<std::string, Counters> extensions_;
};

[[nodiscard]] std::string extension_category(std::string_view filename);
[[nodiscard]] bool valid_sha256(std::string_view digest);
[[nodiscard]] std::string history_label(const HashMatch& match);
[[nodiscard]] ActionDecision can_request_action(const Finding& finding, FileAction action,
                                               const ActionContext& context);

} // namespace zeroday
