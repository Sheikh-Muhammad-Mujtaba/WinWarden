#pragma once
#include "core/maintenance.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace zeroday::maintenance {

// Guided "Repair Windows" wizard (PLAN.md section 14, M23): CheckHealth, ScanHealth, RestoreHealth
// only if DISM reported corruption (or gave no clear answer), sfc /scannow, then a read-only re-check
// and a summary with a restart suggestion. Pure state machine: it never runs anything. Every step
// starts only when the user clicks Run (begin), and a repair step still needs its own confirmation
// in the app. A step whose tool did not give a result stays current until the user runs it again
// or explicitly skips it; a skipped or failed step is never counted as clean.
enum class WizardStep { check_health, scan_health, restore_health, sfc_scan_now, recheck, summary };
enum class StepState { waiting, ready, running, done, needs_attention, skipped };

struct WizardStepStatus {
    WizardStep step{};
    StepState state = StepState::waiting;
    std::optional<Outcome> outcome;
    std::string note;   // why it was skipped, or what the user can do next
};

[[nodiscard]] std::string_view wizard_step_name(WizardStep step);
[[nodiscard]] std::string_view step_state_name(StepState state);
// The allow-listed command for a step (summary has none).
[[nodiscard]] std::optional<CommandId> wizard_command(WizardStep step);

class RepairWizard {
public:
    RepairWizard() { reset(); }

    void reset();                    // inactive, every step waiting
    void start();                    // active; CheckHealth is ready
    [[nodiscard]] bool active() const { return active_; }
    [[nodiscard]] bool finished() const { return active_ && current_ == WizardStep::summary; }
    [[nodiscard]] WizardStep current() const { return current_; }
    [[nodiscard]] const std::vector<WizardStepStatus>& steps() const { return steps_; }
    [[nodiscard]] const WizardStepStatus& status(WizardStep step) const;

    // The user clicked Run for the current step and `id` is that step's command: the step is now
    // running. False (nothing changes) for any other command, an inactive wizard, a step that is
    // already running, or the summary.
    bool begin(CommandId id);
    // The started run did not actually start (refused before launch): back to its previous state.
    void abort_begin();
    // The running step finished with this outcome. Results come from interpret_result only.
    void record(Outcome outcome);
    // The user explicitly skips the current step (not while it runs, not the summary).
    bool skip();
    [[nodiscard]] bool can_skip() const;

    [[nodiscard]] bool corruption_reported() const;   // CheckHealth or ScanHealth said problems_reported
    [[nodiscard]] bool repairs_ran() const;           // RestoreHealth or sfc /scannow finished with a result
    [[nodiscard]] bool restart_suggested() const { return repairs_ran(); }
    // Plain-language summary lines, one per step, worded from the stored outcomes.
    [[nodiscard]] std::vector<std::string> summary_lines() const;

private:
    WizardStepStatus& at(WizardStep step);
    void advance();
    bool active_ = false;
    WizardStep current_ = WizardStep::check_health;
    StepState before_begin_ = StepState::ready;
    std::vector<WizardStepStatus> steps_;
};

} // namespace zeroday::maintenance
