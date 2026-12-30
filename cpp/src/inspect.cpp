#include "hfm/tile.hpp"
#include "vector_tile.pb.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <set>

namespace hfm {
namespace {

using Wire = vector_tile::Tile;
using Json = nlohmann::json;

Json attribute(const Wire::Value& value) {
    if (value.has_string_value()) return value.string_value();
    if (value.has_bool_value()) return value.bool_value();
    if (value.has_uint_value()) return value.uint_value();
    if (value.has_sint_value()) return value.sint_value();
    if (value.has_int_value()) return value.int_value();
    if (value.has_double_value() && std::isfinite(value.double_value())) return value.double_value();
    if (value.has_float_value() && std::isfinite(value.float_value())) return value.float_value();
    throw ValidationError("missing or invalid attribute value");
}

std::int64_t unzigzag(std::uint32_t value) {
    return (value & 1U) ? -static_cast<std::int64_t>(value / 2) - 1 : value / 2;
}

Json geometry(const Wire::Feature& feature, std::uint32_t tile_extent) {
    const bool polygon = feature.type() == Wire::POLYGON;
    if (!polygon && feature.type() != Wire::LINESTRING) {
        throw ValidationError("unsupported MVT geometry type");
    }
    const auto& commands = feature.geometry();
    std::int64_t x = 0, y = 0;
    std::array<std::int64_t, 4> bounds{INT64_MAX, INT64_MAX, INT64_MIN, INT64_MIN};
    int cursor = 0;
    const auto read = [&]() {
        if (cursor >= commands.size()) {
            throw ValidationError("truncated MVT geometry");
        }
        return commands.Get(cursor++);
    };
    const auto point = [&]() {
        x += unzigzag(read());
        y += unzigzag(read());
        if (x < -buffer || y < -buffer || x > tile_extent + buffer || y > tile_extent + buffer) {
            throw ValidationError("MVT coordinate exceeds Phase 1 buffer");
        }
        bounds[0] = std::min(bounds[0], x);
        bounds[1] = std::min(bounds[1], y);
        bounds[2] = std::max(bounds[2], x);
        bounds[3] = std::max(bounds[3], y);
    };
    if (commands.empty()) {
        throw ValidationError("missing MVT geometry");
    }
    while (cursor < commands.size()) {
        if (read() != 9U) throw ValidationError("expected MoveTo command");
        point();
        const auto line = read();
        const auto count = line >> 3;
        if ((line & 7U) != 2U || count < (polygon ? 2U : 1U) ||
            count > static_cast<unsigned>((commands.size() - cursor) / 2)) {
            throw ValidationError("invalid LineTo command");
        }
        for (std::uint32_t i = 0; i < count; ++i) point();
        if (polygon && read() != 15U) throw ValidationError("expected ClosePath command");
    }
    return bounds;
}

} // namespace

nlohmann::json inspect_tile(TileKey key, std::string_view bytes) {
    validate_key(key);
    Wire tile;
    if (bytes.size() > static_cast<std::size_t>(INT_MAX) ||
        !tile.ParseFromArray(bytes.data(), static_cast<int>(bytes.size())) || tile.layers_size() == 0) {
        throw ValidationError("invalid or empty MVT protobuf");
    }
    Json layers = Json::array();
    std::set<std::string> names;
    for (const auto& layer : tile.layers()) {
        if (layer.version() != 2 || layer.extent() != extent || layer.name().empty() ||
            !names.insert(layer.name()).second || layer.features_size() == 0) {
            throw ValidationError("invalid Phase 1 MVT layer");
        }
        Json features = Json::array();
        for (const auto& feature : layer.features()) {
            Json properties = Json::object();
            if (feature.tags_size() % 2) throw ValidationError("unpaired MVT tag index");
            for (int i = 0; i < feature.tags_size(); i += 2) {
                const auto k = feature.tags(i);
                const auto v = feature.tags(i + 1);
                if (k >= static_cast<unsigned>(layer.keys_size()) ||
                    v >= static_cast<unsigned>(layer.values_size())) {
                    throw ValidationError("MVT tag index out of range");
                }
                const auto& property = layer.keys(static_cast<int>(k));
                if (properties.contains(property)) throw ValidationError("duplicate MVT tag");
                properties[property] = attribute(layer.values(static_cast<int>(v)));
            }
            if (!properties.contains("source_id") || !properties["source_id"].is_string()) {
                throw ValidationError("missing MVT source_id");
            }
            features.push_back({{"source_id", properties["source_id"]}, {"attributes", properties},
                {"geometry_type", feature.type() == Wire::POLYGON ? "Polygon" : "LineString"},
                {"bounds", geometry(feature, layer.extent())}});
        }
        layers.push_back({{"name", layer.name()}, {"version", layer.version()},
                          {"extent", layer.extent()}, {"features", features}});
    }
    return {{"z", key.z}, {"x", key.x}, {"y", key.y}, {"layers", layers}};
}

} // namespace hfm
