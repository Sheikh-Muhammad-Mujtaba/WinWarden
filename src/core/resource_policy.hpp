#pragma once

#include <cstdint>
#include <string>

namespace zeroday {

enum class DiskKind { unknown, solid_state, rotational };
enum class WorkPriority { foreground, background };

// What the machine looks like right now (PLAN.md §20). Filled by the platform layer.
struct SystemProfile {
    unsigned logical_cores{1};
    unsigned physical_cores{1};
    std::uint64_t total_ram_bytes{0};
    std::uint64_t free_ram_bytes{0};
    bool on_battery{false};
    bool battery_saver{false};
    DiskKind target_disk{DiskKind::unknown};
};

// How much parallel work a scan may use. Every limit has a named reason.
struct ResourcePlan {
    unsigned hash_workers{1};          // threads reading and hashing files
    unsigned queue_capacity{1};        // files waiting to be hashed (backpressure)
    std::uint32_t read_buffer_bytes{0};
    std::uint64_t memory_budget_bytes{0};
    std::string reason;                // plain-language explanation shown in Settings
};

struct ResourceOverrides {
    unsigned max_hash_workers{0};  // 0 = automatic
};

[[nodiscard]] ResourcePlan plan_resources(const SystemProfile& profile, WorkPriority priority,
                                          const ResourceOverrides& overrides = {});

} // namespace zeroday
