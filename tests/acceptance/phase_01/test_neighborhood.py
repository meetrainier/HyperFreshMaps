import json
import math

import pytest
from pyproj import Transformer
from shapely.affinity import translate
from shapely.geometry import Point, box, shape

from hfm.fixtures import generate
from hfm.verify import decoded_tiles, verify


def world_features(inventory, zoom=17):
    for key, layers in decoded_tiles(inventory):
        if key[0] != zoom:
            continue
        for layer in layers.values():
            for row in layer["features"]:
                geom = translate(shape(row["geometry"]), xoff=key[1] * 4096, yoff=key[2] * 4096)
                yield key, row["properties"], geom


def test_base_coverage_hole_and_seam(build, city):
    inventory, summary = build("base")
    assert set(verify(inventory)["tiles_per_zoom"]) == {"14", "15", "16", "17"}
    assert summary["geometry_counts"] == {"LineString": 1, "Polygon": 5}
    expected = json.loads((city / "expected.json").read_text())
    features = list(world_features(inventory))
    assert {props["source_id"] for _, props, _ in features} == set(expected["z17_base_ids"])
    for ident in ("B1", "B2"):
        count = sum(geom.intersection(box(tx * 4096, ty * 4096,
                                         (tx + 1) * 4096, (ty + 1) * 4096)).area > 0
                    for (_, tx, ty), props, geom in features if props["source_id"] == ident)
        assert count == expected["expected_core_coverage_z17"][ident]
    projection = Transformer.from_crs(4326, 3857, always_xy=True)
    radius = math.pi * 6378137
    px, py = projection.transform(*expected["courtyard_center_lon_lat"])
    scale = 2**17 * 4096 / (2 * radius)
    center = Point((px + radius) * scale, (radius - py) * scale)
    assert any(polygon.geom_type == "Polygon" and len(polygon.interiors) == 1
               and box(*polygon.bounds).covers(center) and not polygon.covers(center)
               for _, props, polygon in features if props["source_id"] == "B3")
    x, y = (coordinate * 2 for coordinate in expected["origin_z16_xyz_corner"])
    seam_endpoints = {"east": [], "west": []}
    for (_, tx, ty), props, line in features:
        if props["source_id"] != "R1" or tx not in (x - 1, x):
            continue
        core = box(tx * 4096, ty * 4096, (tx + 1) * 4096, (ty + 1) * 4096)
        unbuffered = line.intersection(core)
        if unbuffered.geom_type == "LineString" and not unbuffered.is_empty:
            seam_endpoints["east" if tx == x else "west"].extend(
                py for px, py in unbuffered.coords if abs(px - x * 4096) < 1e-9)
    assert seam_endpoints["east"] and seam_endpoints["west"]
    assert abs(seam_endpoints["east"][0] - seam_endpoints["west"][0]) <= 1
    assert abs(seam_endpoints["east"][0] - y * 4096) <= 1


def test_byte_determinism(build):
    inventories = [build("base", "one")[0], build("base", "two")[0], build("shuffled")[0]]
    expected = inventories[0].read_bytes()
    for inventory in inventories[1:]:
        assert inventory.read_bytes() == expected
        for item in json.loads(expected)["tiles"]:
            path = item["path"]
            assert (inventory.parent / path).read_bytes() == (inventories[0].parent / path).read_bytes()


@pytest.mark.parametrize("name", ["height", "move", "delete", "insert", "rename", "combined"])
def test_snapshots(name, build, city):
    inventory, _ = build(name)
    verify(inventory)
    source = json.loads((city / f"{name}.geojson").read_text())
    attrs = {row["id"]: row["properties"] for row in source["features"]}
    decoded = list(world_features(inventory))
    assert {props["source_id"] for _, props, _ in decoded} == attrs.keys()
    for _, props, _ in decoded:
        assert props == attrs[props["source_id"]] | {"source_id": props["source_id"]}
    if name in ("move", "combined"):
        original, _ = build("base")
        old = {key for key, props, _ in world_features(original) if props["source_id"] == "B2"}
        changed = {key for key, props, _ in decoded if props["source_id"] == "B2"}
        assert changed and old.isdisjoint(changed)


@pytest.mark.parametrize("name, count", [("inside", 1), ("two", 2), ("edge", 1)])
def test_unbuffered_polygon_coverage(name, count, build):
    inventory, _ = build(name)
    verify(inventory)
    core_areas = [geom.intersection(box(x * 4096, y * 4096, (x + 1) * 4096, (y + 1) * 4096)).area
                  for (_, x, y), _, geom in world_features(inventory)]
    assert sum(area > 0 for area in core_areas) == count
    if name == "edge":
        assert 0 in core_areas


def test_full_tile_multipart_and_road(build, city):
    area, _ = build("area")
    verify(area)
    x, y = (coordinate * 2 for coordinate in json.loads((city / "expected.json").read_text())
            ["origin_z16_xyz_corner"])
    core = box(x * 4096, y * 4096, (x + 1) * 4096, (y + 1) * 4096)
    assert any(key == (17, x, y) and geom.covers(core) for key, _, geom in world_features(area))
    multipart, _ = build("multipart")
    verify(multipart)
    assert any(geom.geom_type == "MultiPolygon" and len(geom.geoms) == 2
               for _, _, geom in world_features(multipart))
    roads, _ = build("roads")
    verify(roads)
    assert len({key for key, _, geom in world_features(roads) if geom.geom_type == "MultiLineString"}) >= 5


def test_collapse_and_empty_snapshots(build):
    tiny, summary = build("tiny")
    assert summary["collapsed_rings"] > 0
    assert not verify(tiny)["tiles_per_zoom"]
    sole, _ = build("sole")
    assert verify(sole)["tiles_per_zoom"]
    for name in ("sole-deleted", "empty"):
        inventory, summary = build(name)
        assert summary["tiles_rebuilt"] == 0
        assert not verify(inventory)["tiles_per_zoom"]


def test_fixture_reproduction(tmp_path, city):
    generate(tmp_path)
    assert {p.name: json.loads(p.read_text()) for p in tmp_path.iterdir()} == {
        p.name: json.loads(p.read_text()) for p in city.iterdir() if p.suffix in (".json", ".geojson")
    }


def test_known_geographic_reference():
    transform = Transformer.from_crs(4326, 3857, always_xy=True)
    x, y = transform.transform(0, 0)
    half = math.pi * 6378137
    assert ((x + half) / half, (half - y) / half) == (1, 1)
