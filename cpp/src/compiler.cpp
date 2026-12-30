#include "geometry.hpp"

#include <algorithm>
#include <cmath>

namespace hfm {

void BuildConfig::validate() const {
    if (min_zoom < 0 || max_zoom < min_zoom || max_zoom > hfm::max_zoom) {
        throw InputError("zooms must satisfy 0 <= min <= max <= " + std::to_string(hfm::max_zoom));
    }
}

void validate_key(TileKey key) {
    if (key.z < 0 || key.z > max_zoom) {
        throw InputError("tile zoom outside supported range");
    }
    const int side = 1 << key.z;
    if (key.x < 0 || key.y < 0 || key.x >= side || key.y >= side) {
        throw InputError("tile x and y must be within the XYZ grid at the selected zoom");
    }
}

std::string tile_path(TileKey key) {
    validate_key(key);
    return "tiles/" + std::to_string(key.z) + "/" + std::to_string(key.x) + "/" +
           std::to_string(key.y) + ".pbf";
}

Candidates assign_tiles(std::span<const Feature> features, const BuildConfig& config) {
    config.validate();
    Candidates result;
    constexpr double margin = static_cast<double>(buffer) / extent;
    for (int zoom = config.min_zoom; zoom <= config.max_zoom; ++zoom) {
        const int side = 1 << zoom;
        const auto index = [side](double coordinate, double offset) {
            // Include tiles whose inclusive buffered boundary exactly meets a feature.
            const auto limit = std::nextafter(coordinate * side + offset,
                offset < 0 ? -INFINITY : INFINITY);
            return std::clamp(static_cast<int>(std::floor(limit)), 0, side - 1);
        };
        for (const auto& feature : features) {
            const int min_x = index(feature.bounds.min.x, -margin);
            const int min_y = index(feature.bounds.min.y, -margin);
            const int max_x = index(feature.bounds.max.x, margin);
            const int max_y = index(feature.bounds.max.y, margin);
            for (int x = min_x; x <= max_x; ++x) {
                for (int y = min_y; y <= max_y; ++y) {
                    result[{zoom, x, y}].push_back(&feature);
                }
            }
        }
    }
    return result;
}

Tile compile_tile(TileKey key, std::span<const Feature* const> features, BuildStats& stats) {
    validate_key(key);
    ++stats.tiles_rebuilt;
    const double side = std::ldexp(1.0, key.z);
    constexpr double margin = static_cast<double>(buffer) / extent;
    Geos geos;
    const auto box = geos.rectangle({{(key.x - margin) / side, (key.y - margin) / side},
                                    {(key.x + 1 + margin) / side, (key.y + 1 + margin) / side}});
    std::vector<TileFeature> fragments;
    for (const auto* feature : features) {
        try {
            auto paths = geos.clip(feature->geometry, box.get(), key, stats);
            if (!paths.empty()) {
                fragments.push_back({feature, std::move(paths)});
            }
        } catch (const ValidationError& error) {
            throw ValidationError("feature " + feature->id + ", " + tile_path(key) + ": " + error.what());
        }
    }
    auto tile = encode(fragments);
    if (!tile.bytes.empty()) {
        ++stats.tiles_written;
        stats.tile_bytes += tile.bytes.size();
    }
    return tile;
}

} // namespace hfm
