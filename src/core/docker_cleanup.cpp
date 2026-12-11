#include "core/docker_cleanup.hpp"

#include <cctype>
#include <cmath>
#include <cstdlib>

namespace zeroday::docker {
namespace {

constexpr std::size_t kHexIdLength = 64;
constexpr std::size_t kMaxVolumeName = 255;
constexpr std::string_view kSha256Prefix = "sha256:";

bool is_hex(char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; }
bool is_alnum(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; }

} // namespace

std::string_view kind_name(Kind kind) {
    switch (kind) {
    case Kind::container: return "container";
    case Kind::image: return "image";
    case Kind::volume: return "volume";
    case Kind::build_cache: return "build_cache";
    }
    return "image";
}

std::optional<Kind> parse_kind(std::string_view name) {
    for (const auto kind : {Kind::container, Kind::image, Kind::volume, Kind::build_cache})
        if (kind_name(kind) == name) return kind;
    return std::nullopt;
}

std::optional<std::uint64_t> parse_size(std::string_view text) {
    while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
    if (const auto space = text.find(' '); space != std::string_view::npos) text = text.substr(0, space);
    std::size_t digits = 0;
    while (digits < text.size() && (std::isdigit(static_cast<unsigned char>(text[digits])) != 0 || text[digits] == '.')) ++digits;
    if (digits == 0) return std::nullopt;
    const std::string number(text.substr(0, digits));
    char* end = nullptr;
    const double value = std::strtod(number.c_str(), &end);
    if (end != number.c_str() + number.size() || !std::isfinite(value) || value < 0) return std::nullopt;
    const auto unit = text.substr(digits);
    double scale = 0;
    if (unit == "B") scale = 1;
    else if (unit == "kB" || unit == "KB") scale = 1e3;
    else if (unit == "MB") scale = 1e6;
    else if (unit == "GB") scale = 1e9;
    else if (unit == "TB") scale = 1e12;
    else if (unit == "PB") scale = 1e15;
    else return std::nullopt;
    return static_cast<std::uint64_t>(std::llround(value * scale));
}

bool valid_object_id(std::string_view id) {
    if (id.substr(0, kSha256Prefix.size()) == kSha256Prefix) id.remove_prefix(kSha256Prefix.size());
    if (id.size() != kHexIdLength) return false;
    for (const char c : id) if (!is_hex(c)) return false;
    return true;
}

bool valid_volume_name(std::string_view name) {
    if (name.empty() || name.size() > kMaxVolumeName || !is_alnum(name.front())) return false;
    for (const char c : name) if (!is_alnum(c) && c != '_' && c != '.' && c != '-') return false;
    return true;
}

bool valid_image_ref(std::string_view ref) {
    constexpr std::size_t kMaxRef = 512;
    if (ref.empty() || ref.size() > kMaxRef || ref.front() == '-') return false;
    for (const char c : ref)
        if (!is_alnum(c) && c != '.' && c != '_' && c != '-' && c != '/' && c != ':' && c != '@') return false;
    return true;
}

std::string blocked_reason(const Item& item) {
    if (item.kind == Kind::container && item.running) return "Running. Stop it in Docker Desktop first.";
    if (item.kind == Kind::build_cache && item.bytes == 0) return "No unused build cache.";
    return {};
}

std::vector<std::string> removal_args(const Item& item) {
    switch (item.kind) {
    case Kind::container:
        if (!valid_object_id(item.id)) return {};
        return {"container", "rm", item.id};
    case Kind::image: {
        if (!valid_object_id(item.id)) return {};
        // Removing an image by ID fails without --force when it has several tags; removing
        // every tag instead deletes it the same way and still refuses one a container uses.
        if (item.refs.size() <= 1) return {"image", "rm", item.id};
        std::vector<std::string> args{"image", "rm"};
        for (const auto& ref : item.refs) {
            if (!valid_image_ref(ref)) return {};
            args.push_back(ref);
        }
        return args;
    }
    case Kind::volume:
        if (!valid_volume_name(item.id)) return {};
        return {"volume", "rm", item.id};
    case Kind::build_cache:
        return {"builder", "prune", "--force"};
    }
    return {};
}

int removal_order(Kind kind) {
    switch (kind) {
    case Kind::container: return 0;
    case Kind::image: return 1;
    case Kind::volume: return 2;
    case Kind::build_cache: return 3;
    }
    return 3;
}

} // namespace zeroday::docker
