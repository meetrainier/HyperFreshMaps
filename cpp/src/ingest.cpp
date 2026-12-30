#include "geometry.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <set>
#include <sstream>

namespace hfm {
namespace {

using Json = nlohmann::json;

Path read_path(const Json& coordinates, bool ring) {
    if (!coordinates.is_array() || coordinates.size() < (ring ? 4U : 2U)) {
        throw InputError(ring ? "ring needs at least four positions" : "line needs at least two positions");
    }
    Path path;
    for (const auto& position : coordinates) {
        if (!position.is_array() || (position.size() != 2 && position.size() != 3) ||
            !std::all_of(position.begin(), position.end(), [](const Json& v) {
                return v.is_number() && std::isfinite(v.get<double>());
            })) {
            throw InputError("expected a finite longitude/latitude position (optional altitude)");
        }
        const Point point{position[0].get<double>(), position[1].get<double>()};
        if (!path.empty() && std::abs(path.back().x - point.x) > 180.0) {
            throw InputError("dateline-crossing segment is unsupported, split it at the antimeridian");
        }
        path.push_back(point);
    }
    if (ring && (path.front().x != path.back().x || path.front().y != path.back().y)) {
        throw InputError("polygon ring must be closed");
    }
    return path;
}

std::vector<Path> polygon(const Json& coordinates) {
    if (!coordinates.is_array() || coordinates.empty()) {
        throw InputError("polygon must contain an exterior ring");
    }
    std::vector<Path> paths;
    for (const auto& ring : coordinates) {
        paths.push_back(read_path(ring, true));
    }
    return paths;
}

Geometry read_geometry(const std::string& type, const Json& coordinates, bool area) {
    Geometry geometry{area, {}};
    if (area && type == "Polygon") {
        geometry.parts.push_back(polygon(coordinates));
    } else if (!area && type == "LineString") {
        geometry.parts.push_back({read_path(coordinates, false)});
    } else if ((area && type == "MultiPolygon") || (!area && type == "MultiLineString")) {
        if (!coordinates.is_array() || coordinates.empty()) {
            throw InputError("multipart geometry must contain at least one part");
        }
        for (const auto& part : coordinates) {
            geometry.parts.push_back(area ? polygon(part) : std::vector<Path>{read_path(part, false)});
        }
    } else {
        throw InputError(area ? "building/water requires Polygon or MultiPolygon"
                             : "road requires LineString or MultiLineString");
    }
    return geometry;
}

Feature read_feature(const Json& row, std::string id, const Projection& projection,
                     const Geos& geos, std::string& type, std::uint64_t& vertices,
                     Json& canonical) {
    if (row.at("type") != "Feature" || row.contains("crs") || row.at("geometry").contains("crs")) {
        throw InputError("expected an RFC 7946 Feature with WGS84 coordinates");
    }
    const auto& attributes = row.at("properties");
    if (!attributes.is_object()) {
        throw InputError("properties must be an object");
    }
    const auto kind = attributes.at("kind").get<std::string>();
    Kind feature_kind;
    if (kind == "building") {
        feature_kind = Kind::building;
    } else if (kind == "road") {
        feature_kind = Kind::road;
    } else if (kind == "water") {
        feature_kind = Kind::water;
    } else {
        throw InputError("kind must be building, road or water");
    }
    if (attributes.contains("name") && !attributes["name"].is_string()) {
        throw InputError("name must be a string");
    }
    if (attributes.contains("height_m")) {
        const auto& height = attributes["height_m"];
        if (!height.is_number() || !std::isfinite(height.get<double>()) || height.get<double>() <= 0) {
            throw InputError("height_m must be a positive finite number");
        }
    }
    Json properties = {{"source_id", id}};
    for (auto it = attributes.begin(); it != attributes.end(); ++it) {
        if (it.key() != "source_id" && (it->is_string() || it->is_number() || it->is_boolean())) {
            properties[it.key()] = *it;
        }
    }
    const auto& source_geometry = row.at("geometry");
    type = source_geometry.at("type").get<std::string>();
    auto geometry = read_geometry(type, source_geometry.at("coordinates"), feature_kind != Kind::road);
    // Validate the source rings as well as the segments between projected vertices.
    geos.validate(geometry);
    Bounds bounds{{1, 1}, {0, 0}};
    Json coordinates = Json::array();
    for (auto& part : geometry.parts) {
        Json paths = Json::array();
        for (auto& path : part) {
            Json points = Json::array();
            vertices += path.size();
            for (auto& point : path) {
                points.push_back({point.x == 0.0 ? 0.0 : point.x, point.y == 0.0 ? 0.0 : point.y});
                point = projection.world(point.x, point.y);
                bounds.min.x = std::min(bounds.min.x, point.x);
                bounds.min.y = std::min(bounds.min.y, point.y);
                bounds.max.x = std::max(bounds.max.x, point.x);
                bounds.max.y = std::max(bounds.max.y, point.y);
            }
            paths.push_back(std::move(points));
        }
        coordinates.push_back(std::move(paths));
    }
    geos.validate(geometry);
    canonical = {{"type", type}, {"coordinates", std::move(coordinates)}, {"properties", properties}};
    return {std::move(id), feature_kind, std::move(geometry), bounds, std::move(properties)};
}

} // namespace

Source read_geojson(std::string_view bytes, bool quarantine) {
    try {
        const auto document = Json::parse(bytes);
        if (document.at("type") != "FeatureCollection" || !document.at("features").is_array()) {
            throw InputError("expected a GeoJSON FeatureCollection");
        }
        if (document.contains("crs")) {
            throw InputError("custom CRS is unsupported, reproject to RFC 7946 WGS84 longitude/latitude");
        }
        Source source;
        std::set<std::string> ids;
        Json canonical = Json::object();
        Projection projection;
        Geos geos;
        std::size_t row_number = 0;
        for (const auto& row : document["features"]) {
            ++row_number;
            // Missing and duplicate IDs are collection errors, even in quarantine mode.
            if (!row.is_object() || !row.contains("id") || !row["id"].is_string() ||
                row["id"].get_ref<const std::string&>().empty()) {
                throw InputError("feature " + std::to_string(row_number) + " needs a nonempty string id");
            }
            const auto id = row["id"].get<std::string>();
            if (!ids.insert(id).second) {
                throw InputError("duplicate feature id: " + id);
            }
            std::string error;
            try {
                std::string type;
                std::uint64_t vertices = 0;
                Json normalized;
                auto feature = read_feature(row, id, projection, geos, type, vertices, normalized);
                canonical[id] = std::move(normalized);
                ++source.geometry_counts[type];
                source.vertices += vertices;
                source.features.push_back(std::move(feature));
            } catch (const InputError& exception) {
                error = exception.what();
            } catch (const Json::exception& exception) {
                error = exception.what();
            }
            if (!error.empty()) {
                if (!quarantine) {
                    throw InputError("feature " + id + ": " + error);
                }
                source.rejected.push_back({{"id", id}, {"reason", error}});
            }
        }
        std::ranges::sort(source.features, {}, &Feature::id);
        std::sort(source.rejected.begin(), source.rejected.end(), [](const Json& a, const Json& b) { return a["id"] < b["id"]; });
        source.digest = digest(canonical.dump());
        return source;
    } catch (const Json::exception& error) {
        throw InputError(error.what());
    }
}

std::string digest(std::string_view bytes) {
    // Stable FNV-1a content fingerprint. This is not a cryptographic checksum.
    std::uint64_t value = 14695981039346656037ULL;
    for (unsigned char byte : bytes) {
        value = (value ^ byte) * 1099511628211ULL;
    }
    std::ostringstream hex;
    hex << std::hex << std::setw(16) << std::setfill('0') << value;
    return hex.str();
}

} // namespace hfm
