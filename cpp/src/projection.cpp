#include "geometry.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hfm {

Projection::Projection()
    : context_(proj_context_create(), proj_context_destroy),
      transform_(nullptr, proj_destroy) {
    if (!context_) {
        throw std::runtime_error("could not initialize PROJ");
    }
    proj_context_set_enable_network(context_.get(), false);
    std::unique_ptr<PJ, decltype(&proj_destroy)> raw(
        proj_create_crs_to_crs(context_.get(), "EPSG:4326", "EPSG:3857", nullptr),
        proj_destroy);
    if (raw) {
        transform_.reset(proj_normalize_for_visualization(context_.get(), raw.get()));
    }
    if (!transform_) {
        throw std::runtime_error("could not create WGS84 to Web Mercator transform");
    }
}

Point Projection::world(double longitude, double latitude) const {
    if (!std::isfinite(longitude) || !std::isfinite(latitude) ||
        std::abs(longitude) > 180.0 || std::abs(latitude) > max_latitude) {
        throw InputError("coordinate outside RFC 7946 longitude/Web Mercator latitude range");
    }
    const auto projected = proj_trans(transform_.get(), PJ_FWD,
                                      proj_coord(longitude, latitude, 0, 0));
    if (!std::isfinite(projected.xy.x) || !std::isfinite(projected.xy.y)) {
        throw InputError("Web Mercator projection failed");
    }
    constexpr double half_world_m = std::numbers::pi * 6378137.0;
    // Endpoints are inclusive in world space. Tile assignment clamps their indices.
    const double x = std::clamp(0.5 + projected.xy.x / (2 * half_world_m), 0.0, 1.0);
    const double y = std::clamp(0.5 - projected.xy.y / (2 * half_world_m), 0.0, 1.0);
    return {longitude == -180.0 ? 0.0 : longitude == 180.0 ? 1.0 : x,
            latitude == max_latitude ? 0.0 : latitude == -max_latitude ? 1.0 : y};
}

Point xyz(double longitude, double latitude, int zoom) {
    validate_key({zoom, 0, 0});
    const auto p = Projection().world(longitude, latitude);
    const double side = std::ldexp(1.0, zoom);
    return {p.x * side, p.y * side};
}

} // namespace hfm
