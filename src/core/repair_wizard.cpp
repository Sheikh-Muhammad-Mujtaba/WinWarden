#include "core/repair_wizard.hpp"

#include <array>

namespace zeroday::maintenance {
namespace {

constexpr std::array<WizardStep, 6> kOrder{WizardStep::check_health, WizardStep::scan_health, WizardStep::restore_health,
                                           WizardStep::sfc_scan_now, WizardStep::recheck, WizardStep::summary};

bool has_result(Outcome outcome) {
    return outcome != Outcome::failed && outcome != Outcome::not_started && outcome != Outcome::cancelled;
}

std::string_view step_title(WizardStep step) {
    switch (step) {
    case WizardStep::check_health: return "Component store quick check (DISM /CheckHealth)";
    case WizardStep::scan_health: return "Component store full scan (DISM /ScanHealth)";
    case WizardStep::restore_health: return "Repair component store (DISM /RestoreHealth)";
    case WizardStep::sfc_scan_now: return "Repair system files (sfc /scannow)";
    case WizardStep::recheck: return "Re-check system files (sfc /verifyonly)";
    case WizardStep::summary: return "Summary";
    }
    return "";
}

std::string_view outcome_words(Outcome outcome) {
    switch (outcome) {
    case Outcome::no_problems_reported: return "the tool reported no problems";
    case Outcome::problems_reported: return "the tool reported problems";
    case Outcome::inconclusive: return "no clear result";
    case Outcome::failed: return "did not finish";
    case Outcome::cancelled: return "stopped, no result";
    case Outcome::not_started: return "did not start";
    case Outcome::repairs_reported: return "the tool reported repairs";
    case Outcome::not_repaired: return "the tool reported problems it could not repair";
    case Outcome::scheduled_at_restart: return "scheduled for the next restart";
    }
    return "no clear result";
}

} // namespace

std::string_view wizard_step_name(WizardStep step) {
    switch (step) {
    case WizardStep::check_health: return "check_health";
    case WizardStep::scan_health: return "scan_health";
    case WizardStep::restore_health: return "restore_health";
    case WizardStep::sfc_scan_now: return "sfc_scan_now";
    case WizardStep::recheck: return "recheck";
    case WizardStep::summary: return "summary";
    }
    return "summary";
}

std::string_view step_state_name(StepState state) {
    switch (state) {
    case StepState::waiting: return "waiting";
    case StepState::ready: return "ready";
    case StepState::running: return "running";
    case StepState::done: return "done";
    case StepState::needs_attention: return "needs_attention";
    case StepState::skipped: return "skipped";
    }
    return "waiting";
}

std::optional<CommandId> wizard_command(WizardStep step) {
    switch (step) {
    case WizardStep::check_health: return CommandId::dism_check_health;
    case WizardStep::scan_health: return CommandId::dism_scan_health;
    case WizardStep::restore_health: return CommandId::dism_restore_health;
    case WizardStep::sfc_scan_now: return CommandId::sfc_scan_now;
    case WizardStep::recheck: return CommandId::sfc_verify_only;
    case WizardStep::summary: return std::nullopt;
    }
    return std::nullopt;
}

void RepairWizard::reset() {
    active_ = false;
    current_ = WizardStep::check_health;
    before_begin_ = StepState::ready;
    steps_.clear();
    for (const auto step : kOrder) steps_.push_back({step, StepState::waiting, std::nullopt, {}});
}

void RepairWizard::start() {
    reset();
    active_ = true;
    auto& first = at(WizardStep::check_health);
    first.state = StepState::ready;
    first.note = "Read-only. Reads the corruption flags Windows already recorded; takes seconds.";
}

WizardStepStatus& RepairWizard::at(WizardStep step) { return steps_[static_cast<std::size_t>(step)]; }
const WizardStepStatus& RepairWizard::status(WizardStep step) const { return steps_[static_cast<std::size_t>(step)]; }

bool RepairWizard::begin(CommandId id) {
    if (!active_ || current_ == WizardStep::summary) return false;
    auto& step = at(current_);
    if (step.state != StepState::ready && step.state != StepState::needs_attention) return false;
    if (wizard_command(current_) != id) return false;
    before_begin_ = step.state;
    step.state = StepState::running;
    return true;
}

void RepairWizard::abort_begin() {
    if (!active_) return;
    auto& step = at(current_);
    if (step.state == StepState::running) step.state = before_begin_;
}

void RepairWizard::record(Outcome outcome) {
    if (!active_) return;
    auto& step = at(current_);
    if (step.state != StepState::running) return;
    step.outcome = outcome;
    if (!has_result(outcome)) {
        step.state = StepState::needs_attention;
        step.note = "This step gave no result. Run it again, or skip it; a skipped step is not counted as clean.";
        return;
    }
    step.state = StepState::done;
    step.note.clear();
    advance();
}

bool RepairWizard::can_skip() const {
    if (!active_ || current_ == WizardStep::summary) return false;
    const auto state = status(current_).state;
    return state == StepState::ready || state == StepState::needs_attention;
}

bool RepairWizard::skip() {
    if (!can_skip()) return false;
    auto& step = at(current_);
    step.state = StepState::skipped;
    step.note = "Skipped by you. There is no result for this step.";
    advance();
    return true;
}

bool RepairWizard::corruption_reported() const {
    for (const auto step : {WizardStep::check_health, WizardStep::scan_health}) {
        const auto& s = status(step);
        if (s.state == StepState::done && s.outcome == Outcome::problems_reported) return true;
    }
    return false;
}

bool RepairWizard::repairs_ran() const {
    for (const auto step : {WizardStep::restore_health, WizardStep::sfc_scan_now})
        if (status(step).state == StepState::done) return true;
    return false;
}

void RepairWizard::advance() {
    for (;;) {
        const auto index = static_cast<std::size_t>(current_);
        if (index + 1 >= kOrder.size()) return;
        current_ = kOrder[index + 1];
        auto& next = at(current_);
        next.state = StepState::ready;
        switch (current_) {
        case WizardStep::scan_health:
            next.note = "Read-only. Scans the whole component store; can take many minutes.";
            return;
        case WizardStep::restore_health: {
            const auto& scan = status(WizardStep::scan_health);
            const bool scan_clean = scan.state == StepState::done && scan.outcome == Outcome::no_problems_reported;
            if (corruption_reported()) {
                next.note = "DISM reported a component store problem, so this repair is suggested. It asks for confirmation first.";
                return;
            }
            if (scan_clean) {
                next.state = StepState::skipped;
                next.note = "Not needed: DISM reported no component store corruption. You can still run it from Repairs.";
                continue;
            }
            next.note = "DISM gave no clear answer, so you decide: run this repair (it asks for confirmation) or skip it.";
            return;
        }
        case WizardStep::sfc_scan_now:
            next.note = "Repairs protected system files from the component store. It asks for confirmation first.";
            return;
        case WizardStep::recheck:
            next.note = "Read-only. Checks the system files again without repairing anything.";
            return;
        case WizardStep::summary:
            next.note.clear();
            return;
        default:
            return;
        }
    }
}

std::vector<std::string> RepairWizard::summary_lines() const {
    std::vector<std::string> lines;
    for (const auto& s : steps_) {
        if (s.step == WizardStep::summary) continue;
        std::string line(step_title(s.step));
        line += ": ";
        switch (s.state) {
        case StepState::done: line += s.outcome ? std::string(outcome_words(*s.outcome)) : std::string("finished"); break;
        case StepState::skipped: line += "skipped. " + s.note; break;
        case StepState::needs_attention: line += "no result"; break;
        case StepState::running: line += "running"; break;
        case StepState::ready:
        case StepState::waiting: line += "not run"; break;
        }
        lines.push_back(std::move(line));
    }
    if (restart_suggested())
        lines.emplace_back("Restart Windows when convenient: some repaired files are only replaced at restart. ZeroDay Scanner does not restart the PC.");
    return lines;
}

} // namespace zeroday::maintenance
