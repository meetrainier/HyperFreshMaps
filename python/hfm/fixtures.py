"""Generate the original Phase 1 neighborhood and focused geometry fixtures."""
from __future__ import annotations

import argparse
import copy
import json
import math
import random
from pathlib import Path

from pyproj import CRS, Transformer

SEED = 2601
HALF_WORLD = math.pi * 6378137
INVERSE = Transformer.from_crs(3857, 4326, always_xy=True)
FORWARD = Transformer.from_crs(4326, 3857, always_xy=True)


def collection(features: list[dict]) -> dict:
    return {"type": "FeatureCollection", "features": features}


def rectangle(x: float, y: float, xmax: float, ymax: float) -> list[tuple[float, float]]:
    return [(x, y), (xmax, y), (xmax, ymax), (x, ymax), (x, y)]


def feature(ident: str, kind: str, geometry: str, coordinates: list, **attrs: object) -> dict:
    return {"type": "Feature", "id": ident, "properties": {"kind": kind, **attrs},
            "geometry": {"type": geometry, "coordinates": coordinates}}


def generate(destination: Path) -> None:
    merc_x, merc_y = FORWARD.transform(-86.91, 40.43)
    side = 2**16
    corner_x = round((merc_x + HALF_WORLD) * side / (2 * HALF_WORLD))
    corner_y = round((HALF_WORLD - merc_y) * side / (2 * HALF_WORLD))
    x0 = HALF_WORLD * (2 * corner_x / side - 1)
    y0 = HALF_WORLD * (1 - 2 * corner_y / side)
    lon, lat = INVERSE.transform(x0, y0)
    local_crs = CRS.from_proj4(f"+proj=aeqd +lon_0={lon} +lat_0={lat} +datum=WGS84 +units=m")
    local = Transformer.from_crs(local_crs, 4326, always_xy=True)

    def geographic(path: list[tuple[float, float]]) -> list:
        return [local.transform(x, y) for x, y in path]

    def building(ident: str, bounds: tuple, height: float, *holes: list) -> dict:
        return feature(ident, "building", "Polygon",
                       [geographic(rectangle(*bounds)), *(geographic(hole) for hole in holes)],
                       height_m=height)

    base = [
        building("B1", (-90, 40, -60, 60), 12),
        building("B2", (-12, -8, 12, 8), 9),
        building("B3", (50, 50, 90, 90), 15, rectangle(60, 60, 80, 80)),
        building("B5", (-1300, 800, -1270, 830), 10),
        feature("R1", "road", "LineString", geographic([(-200, -25), (200, 25)]), name="Maple Lane"),
        feature("W1", "water", "Polygon", [geographic(rectangle(100, -160, 190, -80))]),
    ]
    higher = copy.deepcopy(base[0])
    higher["properties"]["height_m"] = 24
    moved = building("B2", (1188, -8, 1212, 8), 9)
    inserted = building("B4", (-80, -95, -55, -70), 18)
    renamed = copy.deepcopy(base[4])
    renamed["properties"]["name"] = "Sycamore Lane"
    shuffled = base.copy()
    random.Random(SEED).shuffle(shuffled)
    width = 2 * HALF_WORLD / (2**17)

    def tile_offsets(path: list[tuple[float, float]]) -> list:
        # Integer tile offsets here remain exact in the projected coordinate system.
        return [INVERSE.transform(x0 + x * width, y0 - y * width) for x, y in path]

    area = feature("COVER", "building", "Polygon", [tile_offsets(rectangle(-0.1, -0.1, 1.1, 1.1))])
    exact_edge = feature("EDGE", "building", "Polygon", [tile_offsets(rectangle(0, 0.2, 0.3, 0.4))])
    inside = feature("INSIDE", "building", "Polygon",
                     [tile_offsets([(0.3, 0.3), (0.4, 0.3), (0.5, 0.3), (0.5, 0.3),
                                    (0.5, 0.4), (0.3, 0.4), (0.3, 0.3)])])
    two = feature("TWO", "building", "Polygon", [tile_offsets(rectangle(0.9, 0.4, 1.1, 0.6))])
    multi = feature("MP", "water", "MultiPolygon",
                    [[tile_offsets(rectangle(*bounds))] for bounds in
                     ((0.1, 0.1, 0.2, 0.2), (0.4, 0.4, 0.5, 0.5))])
    multilines = feature("ML", "road", "MultiLineString",
                         [tile_offsets([(-2.5, 0.5), (2.5, 0.5)]),
                          tile_offsets([(-2.5, 0.6), (2.5, 0.6)])])
    invalid = feature("BOW", "building", "Polygon",
                      [geographic([(24, 24), (34, 34), (34, 24), (24, 34), (24, 24)])])
    nonfinite = feature("NONFINITE", "road", "LineString", [["NaN", lat], [lon, lat]])
    tiny = building("TINY", (100, 100, 100.0001, 100.0001), 1)
    snapshots = {
        "base": base, "height": [higher, *base[1:]], "move": [base[0], moved, *base[2:]],
        "delete": [item for item in base if item["id"] != "B3"], "insert": [*base, inserted],
        "rename": [*base[:4], renamed, base[5]],
        "combined": [higher, moved, inserted, base[3], renamed, base[5]], "shuffled": shuffled,
        "area": [area], "edge": [exact_edge], "inside": [inside], "two": [two],
        "multipart": [multi], "roads": [multilines], "invalid": [invalid],
        "nonfinite": [nonfinite], "duplicate": [base[0], base[0]],
        "tiny": [tiny], "sole": [base[0]], "sole-deleted": [], "empty": [],
    }
    destination.mkdir(parents=True, exist_ok=True)
    for name, rows in snapshots.items():
        (destination / f"{name}.geojson").write_text(json.dumps(collection(rows), indent=2) + "\n")
    expected = {
        "seed": SEED, "origin_z16_xyz_corner": [corner_x, corner_y], "origin_lon_lat": [lon, lat],
        "local_projection": "WGS84 azimuthal equidistant, centered at the published corner",
        "local_study_bounds_m": [-2000, -2000, 2000, 2000], "courtyard_center_lon_lat": local.transform(70, 70),
        "z17_base_ids": ["B1", "B2", "B3", "B5", "R1", "W1"],
        "expected_core_coverage_z17": {"B1": 1, "B2": 4, "INSIDE": 1, "TWO": 2, "EDGE": 1},
        "facts": ["B3 excludes its courtyard center. R1 crosses the z17 boundary at the origin.",
                  "COVER contains an entire tile. MP contains two separate polygons in one tile.",
                  "TINY has positive source area but collapses when snapped to the tile grid.",
                  "BOW self-intersects. NONFINITE supplies a string because NaN is not valid JSON.",
                  "SOLE is B1 alone. SOLE-DELETED has an empty tile inventory."],
    }
    (destination / "expected.json").write_text(json.dumps(expected, indent=2) + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    generate(parser.parse_args().out)
