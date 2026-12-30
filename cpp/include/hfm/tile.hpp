#pragma once

#include <compare>
#include <cstdint>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace hfm {

struct InputError : std::runtime_error { using std::runtime_error::runtime_error; };
struct ValidationError : std::runtime_error { using std::runtime_error::runtime_error; };
struct OutputConflict : std::runtime_error { using std::runtime_error::runtime_error; };

inline constexpr int extent = 4096;
inline constexpr int buffer = 64;
inline constexpr int max_zoom = 22;
inline constexpr double max_latitude = 85.0511287798066;

struct Point {
    double x{};
    double y{};
};
using Path = std::vector<Point>;

struct Bounds {
    Point min;
    Point max;
};

// Paths use fractions of the Web Mercator world, measured east and south.
struct Geometry {
    bool polygon{};
    // Each polygon has a shell followed by holes. Each line part has one path.
    std::vector<std::vector<Path>> parts;
};

enum class Kind { building, road, water };

struct Feature {
    std::string id;
    Kind kind;
    Geometry geometry;
    Bounds bounds;
    nlohmann::json properties; // Sorted scalar MVT attributes including source_id.
};

struct TileKey {
    int z{};
    int x{};
    int y{};
    auto operator<=>(const TileKey&) const = default;
};

struct BuildConfig {
    int min_zoom = 14;
    int max_zoom = 17;
    bool quarantine = false;
    void validate() const;
};

struct BuildStats {
    std::uint64_t tiles_considered{};
    std::uint64_t tiles_rebuilt{};
    std::uint64_t tiles_written{};
    std::uint64_t tile_bytes{};
    std::uint64_t collapsed_rings{};
    std::uint64_t collapsed_lines{};
};

struct Source {
    std::vector<Feature> features;
    nlohmann::json rejected = nlohmann::json::array();
    std::string digest;
    std::map<std::string, std::uint64_t> geometry_counts;
    std::uint64_t vertices{};
};

struct Tile {
    std::string bytes;
    std::map<std::string, std::uint64_t> feature_counts;
};

Point xyz(double longitude, double latitude, int zoom);
void validate_key(TileKey key);
std::string tile_path(TileKey key);
std::string digest(std::string_view bytes);
Source read_geojson(std::string_view bytes, bool quarantine = false);

// The source owns the features referenced by the candidate lists.
using Candidates = std::map<TileKey, std::vector<const Feature*>>;
Candidates assign_tiles(std::span<const Feature> features, const BuildConfig& config);
// Features must be valid, with unique IDs, ordered lexicographically by ID.
Tile compile_tile(TileKey key, std::span<const Feature* const> features, BuildStats& stats);
nlohmann::json inspect_tile(TileKey key, std::string_view bytes);

} // namespace hfm
