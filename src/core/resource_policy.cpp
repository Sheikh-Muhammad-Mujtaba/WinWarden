#include "core/resource_policy.hpp"

#include <algorithm>

namespace zeroday {
namespace {
// One core always stays free for the interface thread and the database writer.
constexpr unsigned kReservedCores = 1;
// Several concurrent readers keep SSD/NVMe queues busy; more gives little extra.
constexpr unsigned kSolidStateReaderCap = 8;
// A spinning disk slows down when several readers make the head jump around.
constexpr unsigned kRotationalReaders = 1;
// Unknown storage gets a cautious middle ground.
constexpr unsigned kUnknownDiskReaderCap = 4;
// Background work stays small so it never competes with what the user is doing.
constexpr unsigned kBackgroundReaderCap = 2;
constexpr unsigned kBatteryReaderCap = 2;
// Matches the existing 1 MiB read size; large sequential reads suit both disk kinds.
constexpr std::uint32_t kReadBuffer = 1024u * 1024u;
// Queue a few files per reader so readers never wait for the enumerator.
constexpr unsigned kQueuePerWorker = 4;
// Never plan to use more than this share of currently free memory.
constexpr std::uint64_t kFreeMemoryShareDivisor = 8;
constexpr std::uint64_t kMinimumBudget = 16ull * 1024u * 1024u;
} // namespace

ResourcePlan plan_resources(const SystemProfile& profile, WorkPriority priority, const ResourceOverrides& overrides) {
    ResourcePlan plan;
    const unsigned physical = std::max(1u, profile.physical_cores ? profile.physical_cores : profile.logical_cores);
    const unsigned cpu_cap = physical > kReservedCores ? physical - kReservedCores : 1u;
    unsigned workers = cpu_cap;
    switch (profile.target_disk) {
    case DiskKind::rotational:
        workers = kRotationalReaders;
        plan.reason = "Spinning disk: one reader avoids slow head movement";
        break;
    case DiskKind::solid_state:
        workers = std::min(cpu_cap, kSolidStateReaderCap);
        plan.reason = "Solid-state disk: parallel readers, one core kept free";
        break;
    case DiskKind::unknown:
        workers = std::min(cpu_cap, kUnknownDiskReaderCap);
        plan.reason = "Disk type unknown: moderate parallelism";
        break;
    }
    if (priority == WorkPriority::background) {
        workers = std::min(workers, kBackgroundReaderCap);
        plan.reason += "; background work kept small";
    }
    if (profile.on_battery || profile.battery_saver) {
        workers = std::min(workers, kBatteryReaderCap);
        plan.reason += "; on battery";
    }
    plan.read_buffer_bytes = kReadBuffer;
    const std::uint64_t budget = std::max<std::uint64_t>(kMinimumBudget, profile.free_ram_bytes / kFreeMemoryShareDivisor);
    // Each worker holds one read buffer; queued tasks are small. Shrink if memory is tight.
    const auto memory_cap = static_cast<unsigned>(std::max<std::uint64_t>(1, budget / kReadBuffer));
    if (memory_cap < workers) {
        workers = memory_cap;
        plan.reason += "; limited by free memory";
    }
    if (overrides.max_hash_workers > 0 && overrides.max_hash_workers < workers) {
        workers = overrides.max_hash_workers;
        plan.reason += "; capped in Settings";
    }
    plan.hash_workers = std::max(1u, workers);
    plan.queue_capacity = plan.hash_workers * kQueuePerWorker;
    plan.memory_budget_bytes = budget;
    return plan;
}

} // namespace zeroday
