#pragma once
// Docker cleanup policy (owner-approved 2026-12-11): portable rules for the Docker
// section of Storage & caches. No Qt, no process launch: the platform layer runs the
// Docker CLI with the exact argument lists built here, never through a shell.
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace zeroday::docker {

enum class Kind { container, image, volume, build_cache };

[[nodiscard]] std::string_view kind_name(Kind kind);
[[nodiscard]] std::optional<Kind> parse_kind(std::string_view name);

// Docker prints decimal human sizes ("0B", "1.114kB", "77.9MB", "2.631GB"). Text after
// the first space, such as " (virtual 77.9MB)" or " (94%)", is ignored.
[[nodiscard]] std::optional<std::uint64_t> parse_size(std::string_view text);

// Full 64-hex-digit object IDs, optionally with a "sha256:" prefix (images).
[[nodiscard]] bool valid_object_id(std::string_view id);
// Docker volume names: [A-Za-z0-9][A-Za-z0-9_.-]* up to 255 characters.
[[nodiscard]] bool valid_volume_name(std::string_view name);
// An image reference such as "registry:5000/team/app:1.2" (no spaces, never starts with '-').
[[nodiscard]] bool valid_image_ref(std::string_view ref);

struct Item {
    Kind kind = Kind::image;
    std::string id;       // object ID; the volume name for volumes; empty for build cache
    std::string name;     // what the user sees: repository:tag, container name, volume name
    std::string detail;   // status, image, driver...
    std::uint64_t bytes = 0;
    bool size_known = true;
    bool running = false;     // containers
    int users = 0;            // containers using an image, or links to a volume (-1: unknown)
    std::vector<std::string> refs;  // image tags ("repo:tag"); several when one image has many tags
};

// Why an item can't be selected, or empty when it can. Running containers must be
// stopped by the user first; nothing here stops or forces anything.
[[nodiscard]] std::string blocked_reason(const Item& item);

// The CLI arguments that remove one item, or empty when the item is not valid.
// Never --force for containers, images or volumes: Docker itself refuses an image a
// container uses or a volume a container mounts. Build cache uses `builder prune
// --force`, which removes only cache that no build is using.
[[nodiscard]] std::vector<std::string> removal_args(const Item& item);

// Order in which a confirmed batch runs: containers first, so images and volumes they
// used can be removed after them, then images, volumes and build cache.
[[nodiscard]] int removal_order(Kind kind);

} // namespace zeroday::docker
