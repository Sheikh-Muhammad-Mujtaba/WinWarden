#include "core/domain.hpp"

#include <algorithm>
#include <stdexcept>

namespace zeroday {

std::uint64_t Counters::pending() const {
    return discovered - completed - skipped - failed;
}

std::string extension_category(std::string_view filename) {
    const auto separator = filename.find_last_of("/\\");
    if (separator != std::string_view::npos) filename.remove_prefix(separator + 1);
    const auto dot = filename.find_last_of('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 == filename.size()) return "[no extension]";
    std::string extension(filename.substr(dot));
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) {
        return static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
    });
    return extension;
}

bool valid_sha256(std::string_view digest) {
    return digest.size() == 64 && std::all_of(digest.begin(), digest.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

std::string history_label(const HashMatch& match) {
    if (match.current_malicious_indicator) return "Current known-malicious indicator match";
    if (match.seen_before) return "Seen before - review previous evidence";
    return "Not previously recorded";
}

ActionDecision can_request_action(const Finding& finding, FileAction action, const ActionContext& context) {
    if (action != FileAction::ignore && action != FileAction::quarantine &&
        action != FileAction::restore && action != FileAction::permanent_delete)
        return {false, "Unknown action"};
    if (!context.response_service_ready) return {false, "Response service is not implemented"};
    if (!context.explicitly_confirmed) return {false, "Explicit user confirmation is required"};
    if (action == FileAction::ignore) return {true, "Record scoped disposition; preserve evidence"};
    if (finding.kind != ArtifactKind::local_file) return {false, "This finding is not an actionable file"};
    if (!finding.sha256 || !valid_sha256(*finding.sha256)) return {false, "A complete file SHA-256 is required"};
    if (!context.identity_revalidated || !context.eligible_local_file)
        return {false, "File identity and platform eligibility must be revalidated"};
    if (finding.disposition == Disposition::deleted) return {false, "The recorded file was already deleted"};
    if (action == FileAction::restore && finding.disposition != Disposition::quarantined)
        return {false, "Only quarantined content can be restored"};
    if (action == FileAction::quarantine && finding.disposition == Disposition::quarantined)
        return {false, "The file is already quarantined"};
    return {true, "Domain gate passed; response service must perform final handle-based checks"};
}

void ScanStatistics::discover(std::string_view filename) {
    ++extensions_[extension_category(filename)].discovered;
    ++totals_.discovered;
}

void ScanStatistics::finish(std::string_view filename, Outcome outcome, bool fully_hashed,
                            std::uint64_t bytes_read) {
    if (outcome != Outcome::completed && outcome != Outcome::skipped && outcome != Outcome::failed)
        throw std::invalid_argument("Unknown completion outcome");
    if (fully_hashed && outcome != Outcome::completed)
        throw std::invalid_argument("This completion model counts hashes only for completed files");
    const auto it = extensions_.find(extension_category(filename));
    if (it == extensions_.end() || it->second.pending() == 0)
        throw std::logic_error("Cannot finish more files than were discovered in this extension category");
    const auto update = [=](Counters& counts) {
        switch (outcome) {
        case Outcome::completed: ++counts.completed; break;
        case Outcome::skipped: ++counts.skipped; break;
        case Outcome::failed: ++counts.failed; break;
        }
        if (fully_hashed) ++counts.hashed;
        counts.bytes_read += bytes_read;
    };
    update(it->second);
    update(totals_);
}

} // namespace zeroday
