#pragma once

#include <memory>

#include <geos_c.h>
#include <proj.h>

#include "hfm/tile.hpp"

namespace hfm {

class Projection {
public:
    Projection();
    Point world(double longitude, double latitude) const;

private:
    std::unique_ptr<PJ_CONTEXT, decltype(&proj_context_destroy)> context_;
    std::unique_ptr<PJ, decltype(&proj_destroy)> transform_;
};

struct GridPoint {
    std::int32_t x;
    std::int32_t y;
    bool operator==(const GridPoint&) const = default;
};

using GridPath = std::vector<GridPoint>;

class Geos {
public:
    Geos();
    ~Geos();
    Geos(const Geos&) = delete;
    Geos& operator=(const Geos&) = delete;

    struct DestroyGeometry {
        GEOSContextHandle_t context;
        void operator()(GEOSGeometry* geometry) const;
    };
    using Shape = std::unique_ptr<GEOSGeometry, DestroyGeometry>;

    Shape make(const Geometry& geometry) const;
    Shape rectangle(Bounds bounds) const;
    void validate(const Geometry& geometry) const;
    std::vector<GridPath> clip(const Geometry& geometry, const GEOSGeometry* box,
                               TileKey key, BuildStats& stats) const;

private:
    Shape own(GEOSGeometry* geometry) const;
    Shape make_path(const Path& path, bool ring) const;
    GEOSContextHandle_t context_;
};

struct TileFeature {
    const Feature* source;
    std::vector<GridPath> paths;
};

Tile encode(std::span<const TileFeature> features);

} // namespace hfm
