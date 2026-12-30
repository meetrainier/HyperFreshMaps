#include "geometry.hpp"
#include "vector_tile.pb.h"

#include <array>
#include <limits>
#include <set>

namespace hfm {
namespace {

using Wire = vector_tile::Tile;
using Json = nlohmann::json;

std::uint32_t delta(std::int32_t current, std::int32_t previous) {
    const auto distance = static_cast<std::int64_t>(current) - previous;
    if (distance < -std::numeric_limits<std::int32_t>::max() ||
        distance > std::numeric_limits<std::int32_t>::max()) {
        throw ValidationError("MVT delta is outside the supported integer range");
    }
    return static_cast<std::uint32_t>(distance < 0 ? -2 * distance - 1 : 2 * distance);
}

void encode_paths(Wire::Feature& encoded, const TileFeature& feature, bool area) {
    GridPoint cursor{0, 0};
    const auto add_point = [&](GridPoint point) {
        encoded.add_geometry(delta(point.x, cursor.x));
        encoded.add_geometry(delta(point.y, cursor.y));
        cursor = point;
    };
    for (const auto& path : feature.paths) {
        if (path.size() < (area ? 3U : 2U) || path.size() - 1 > (UINT32_MAX >> 3)) {
            throw ValidationError("MVT path vertex count is out of range");
        }
        encoded.add_geometry((1U << 3) | 1U); // MoveTo
        add_point(path.front());
        encoded.add_geometry((static_cast<std::uint32_t>(path.size() - 1) << 3) | 2U); // LineTo
        for (std::size_t i = 1; i < path.size(); ++i) {
            add_point(path[i]);
        }
        if (area) {
            encoded.add_geometry((1U << 3) | 7U); // ClosePath does not move the delta cursor.
        }
    }
}

void encode_value(Wire::Value& value, const Json& attribute) {
    if (attribute.is_string()) {
        value.set_string_value(attribute.get<std::string>());
    } else if (attribute.is_boolean()) {
        value.set_bool_value(attribute.get<bool>());
    } else if (attribute.is_number_unsigned()) {
        value.set_uint_value(attribute.get<std::uint64_t>());
    } else if (attribute.is_number_integer()) {
        value.set_sint_value(attribute.get<std::int64_t>());
    } else if (attribute.is_number_float()) {
        value.set_double_value(attribute.get<double>());
    } else {
        throw ValidationError("unsupported MVT attribute type");
    }
}

std::uint32_t index_of(std::size_t index) {
    if (index > UINT32_MAX) {
        throw ValidationError("MVT dictionary exceeds its index range");
    }
    return static_cast<std::uint32_t>(index);
}

} // namespace

Tile encode(std::span<const TileFeature> features) {
    Tile result;
    Wire tile;
    constexpr std::array layers{std::pair{Kind::building, "buildings"}, std::pair{Kind::road, "roads"},
                                std::pair{Kind::water, "water"}};
    for (const auto& [kind, name] : layers) {
        std::set<std::string> keys;
        std::map<std::string, Json> values;
        for (const auto& feature : features) {
            if (feature.source->kind != kind) {
                continue;
            }
            for (const auto& [key, value] : feature.source->properties.items()) {
                keys.insert(key);
                values.try_emplace(value.dump(), value);
            }
        }
        if (keys.empty()) {
            continue;
        }

        auto& layer = *tile.add_layers();
        layer.set_name(name);
        layer.set_extent(extent);
        layer.set_version(2);
        std::map<std::string, std::uint32_t> key_indexes;
        std::map<std::string, std::uint32_t> value_indexes;
        for (const auto& key : keys) {
            key_indexes.emplace(key, index_of(key_indexes.size()));
            layer.add_keys(key);
        }
        for (const auto& [repr, value] : values) {
            value_indexes.emplace(repr, index_of(value_indexes.size()));
            encode_value(*layer.add_values(), value);
        }
        for (const auto& feature : features) {
            if (feature.source->kind != kind) {
                continue;
            }
            auto& encoded = *layer.add_features();
            const bool area = kind != Kind::road;
            encoded.set_type(area ? Wire::POLYGON : Wire::LINESTRING);
            for (const auto& [key, value] : feature.source->properties.items()) {
                encoded.add_tags(key_indexes.at(key));
                encoded.add_tags(value_indexes.at(value.dump()));
            }
            encode_paths(encoded, feature, area);
        }
        result.feature_counts[name] = static_cast<std::uint64_t>(layer.features_size());
    }
    if (tile.layers_size() && !tile.SerializeToString(&result.bytes)) {
        throw ValidationError("could not serialize MVT tile");
    }
    return result;
}

} // namespace hfm
