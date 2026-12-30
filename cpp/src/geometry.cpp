#include "geometry.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace hfm {
namespace {

std::int64_t area_twice(const GridPath& ring) {
    std::int64_t area = 0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const auto [x, y] = ring[i];
        const auto [next_x, next_y] = ring[(i + 1) % ring.size()];
        area += static_cast<std::int64_t>(x) * next_y - static_cast<std::int64_t>(y) * next_x;
    }
    return area;
}

GridPath quantize(GEOSContextHandle_t context, const GEOSGeometry* shape, TileKey key, bool ring) {
    const auto* coordinates = GEOSGeom_getCoordSeq_r(context, shape);
    unsigned size = 0;
    if (!coordinates || !GEOSCoordSeq_getSize_r(context, coordinates, &size)) {
        throw ValidationError("could not read clipped coordinates");
    }
    const double scale = std::ldexp(static_cast<double>(extent), key.z);
    const auto ordinate = [scale](double value, int tile_index) {
        // Round once on the common world grid. Ties go towards positive infinity.
        const double local = std::floor(value * scale + 0.5) - static_cast<double>(tile_index) * extent;
        if (!std::isfinite(local) || local < -buffer || local > extent + buffer) {
            throw ValidationError("clipped coordinate outside tile buffer");
        }
        return static_cast<std::int32_t>(local);
    };
    GridPath result;
    for (unsigned i = 0; i < size; ++i) {
        double x = 0;
        double y = 0;
        if (!GEOSCoordSeq_getXY_r(context, coordinates, i, &x, &y)) {
            throw ValidationError("could not read vertex from GEOS");
        }
        const GridPoint point{ordinate(x, key.x), ordinate(y, key.y)};
        if (result.empty() || result.back() != point) {
            result.push_back(point);
        }
    }
    if (ring && result.size() > 1 && result.front() == result.back()) {
        result.pop_back();
    }
    return result;
}

template<class Visit>
void visit_parts(GEOSContextHandle_t context, const GEOSGeometry* shape, int wanted, const Visit& visit) {
    const char empty = GEOSisEmpty_r(context, shape);
    const int type = GEOSGeomTypeId_r(context, shape);
    if (empty == 2 || type < 0) {
        throw ValidationError("could not read clipped geometry type");
    }
    if (empty) {
        return;
    }
    if (type == wanted) {
        visit(shape);
    } else if (type == GEOS_GEOMETRYCOLLECTION || type == GEOS_MULTIPOLYGON ||
               type == GEOS_MULTILINESTRING) {
        const int count = GEOSGetNumGeometries_r(context, shape);
        if (count < 0) {
            throw ValidationError("could not read clipped geometry components");
        }
        for (int i = 0; i < count; ++i) {
            const auto* part = GEOSGetGeometryN_r(context, shape, i);
            if (!part) {
                throw ValidationError("could not read clipped geometry part");
            }
            visit_parts(context, part, wanted, visit);
        }
    }
}

template<class Visit>
void visit_rings(GEOSContextHandle_t context, const GEOSGeometry* polygon, const Visit& visit) {
    const int holes = GEOSGetNumInteriorRings_r(context, polygon);
    if (holes < 0) {
        throw ValidationError("could not read clipped polygon holes");
    }
    for (int i = -1; i < holes; ++i) {
        const auto* ring = i < 0 ? GEOSGetExteriorRing_r(context, polygon)
                                 : GEOSGetInteriorRingN_r(context, polygon, i);
        if (!ring) {
            throw ValidationError("could not read clipped polygon ring");
        }
        visit(ring, i == -1);
    }
}

unsigned geos_size(std::size_t size) {
    if (size > std::numeric_limits<unsigned>::max()) {
        throw InputError("geometry exceeds GEOS component limits");
    }
    return static_cast<unsigned>(size);
}

} // namespace

Geos::Geos() : context_(GEOS_init_r()) {
    if (!context_) {
        throw std::runtime_error("could not initialize GEOS");
    }
}

Geos::~Geos() {
    GEOS_finish_r(context_);
}

void Geos::DestroyGeometry::operator()(GEOSGeometry* geometry) const {
    GEOSGeom_destroy_r(context, geometry);
}

Geos::Shape Geos::own(GEOSGeometry* geometry) const {
    if (!geometry) {
        throw ValidationError("GEOS geometry operation failed");
    }
    return Shape(geometry, {context_});
}

Geos::Shape Geos::make_path(const Path& path, bool ring) const {
    const unsigned size = geos_size(path.size());
    auto destroy = [this](GEOSCoordSequence* sequence) { GEOSCoordSeq_destroy_r(context_, sequence); };
    std::unique_ptr<GEOSCoordSequence, decltype(destroy)> coordinates(
        GEOSCoordSeq_create_r(context_, size, 2), destroy);
    if (!coordinates) {
        throw ValidationError("could not create GEOS coordinate sequence");
    }
    for (unsigned i = 0; i < size; ++i) {
        if (!GEOSCoordSeq_setXY_r(context_, coordinates.get(), i, path[i].x, path[i].y)) {
            throw ValidationError("could not populate GEOS coordinate sequence");
        }
    }
    // GEOS constructors take ownership of the supplied sequence.
    return own(ring ? GEOSGeom_createLinearRing_r(context_, coordinates.release())
                    : GEOSGeom_createLineString_r(context_, coordinates.release()));
}

Geos::Shape Geos::make(const Geometry& geometry) const {
    std::vector<Shape> parts;
    for (const auto& part : geometry.parts) {
        auto shell = make_path(part.front(), geometry.polygon);
        if (geometry.polygon) {
            std::vector<Shape> holes;
            for (std::size_t i = 1; i < part.size(); ++i) {
                holes.push_back(make_path(part[i], true));
            }
            const auto count = geos_size(holes.size());
            std::vector<GEOSGeometry*> raw(count);
            std::ranges::transform(holes, raw.begin(), [](Shape& hole) { return hole.release(); });
            // GEOS takes ownership of the shell and hole geometries, but not the pointer array.
            shell = own(GEOSGeom_createPolygon_r(context_, shell.release(), raw.data(), count));
        }
        parts.push_back(std::move(shell));
    }
    if (parts.size() == 1) {
        return std::move(parts.front());
    }
    const auto count = geos_size(parts.size());
    std::vector<GEOSGeometry*> raw(count);
    std::ranges::transform(parts, raw.begin(), [](Shape& part) { return part.release(); });
    return own(GEOSGeom_createCollection_r(context_, geometry.polygon ? GEOS_MULTIPOLYGON
                                                                     : GEOS_MULTILINESTRING,
                                           raw.data(), count));
}

Geos::Shape Geos::rectangle(Bounds bounds) const {
    return own(GEOSGeom_createRectangle_r(context_, bounds.min.x, bounds.min.y, bounds.max.x, bounds.max.y));
}

void Geos::validate(const Geometry& geometry) const {
    const auto shape = make(geometry);
    auto destroy = [this](char* reason) { GEOSFree_r(context_, reason); };
    if (GEOSisValid_r(context_, shape.get()) != 1) {
        const std::unique_ptr<char, decltype(destroy)> reason(GEOSisValidReason_r(context_, shape.get()), destroy);
        throw InputError(reason ? reason.get() : "invalid geometry");
    }
}

std::vector<GridPath> Geos::clip(const Geometry& geometry, const GEOSGeometry* box,
                                 TileKey key, BuildStats& stats) const {
    const auto shape = make(geometry);
    const auto clipped = own(GEOSIntersection_r(context_, shape.get(), box));
    std::vector<GridPath> paths;
    if (!geometry.polygon) {
        visit_parts(context_, clipped.get(), GEOS_LINESTRING, [&](const GEOSGeometry* line) {
            auto path = quantize(context_, line, key, false);
            if (path.size() >= 2) {
                paths.push_back(std::move(path));
            } else {
                ++stats.collapsed_lines;
            }
        });
        return paths;
    }

    // Count rings that collapse under direct snapping before GEOS resolves any
    // touching rings, splits shells or removes collapsed components.
    visit_parts(context_, clipped.get(), GEOS_POLYGON, [&](const GEOSGeometry* polygon) {
        visit_rings(context_, polygon, [&](const GEOSGeometry* ring, bool) {
            const auto path = quantize(context_, ring, key, true);
            if (path.size() < 3 || area_twice(path) == 0) {
                ++stats.collapsed_rings;
            }
        });
    });
    const double grid = std::ldexp(1.0 / extent, -key.z);
    const auto snapped = own(GEOSGeom_setPrecision_r(context_, clipped.get(), grid, GEOS_PREC_VALID_OUTPUT));
    visit_parts(context_, snapped.get(), GEOS_POLYGON, [&](const GEOSGeometry* polygon) {
        visit_rings(context_, polygon, [&](const GEOSGeometry* ring, bool exterior) {
            auto path = quantize(context_, ring, key, true);
            const auto area = area_twice(path);
            if (path.size() < 3 || area == 0) {
                throw ValidationError("polygon precision reduction left a degenerate ring");
            }
            if ((area > 0) != exterior) {
                std::ranges::reverse(path);
            }
            paths.push_back(std::move(path));
        });
    });
    return paths;
}

} // namespace hfm
