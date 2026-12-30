"""Independently decode and check every tile referenced by a Phase 1 inventory."""
from __future__ import annotations

import argparse
import json
from collections import Counter
from pathlib import Path
from typing import Iterator

import mapbox_vector_tile
from shapely import get_coordinates
from shapely.geometry import shape

LAYER_KIND = {"buildings": "building", "roads": "road", "water": "water"}


def require(condition: bool, message: str) -> None:
    if not condition:
        raise ValueError(message)


def fingerprint(payload: bytes) -> str:
    hash_value = 14695981039346656037
    for byte in payload:
        hash_value = ((hash_value ^ byte) * 1099511628211) & ((1 << 64) - 1)
    return f"{hash_value:016x}"


def decoded_tiles(inventory: Path) -> Iterator[tuple[tuple[int, int, int], dict]]:
    root = inventory.parent.resolve()
    manifest = json.loads(inventory.read_text())
    require(manifest["schema_version"] == 1 and manifest["digest_algorithm"] == "fnv1a64",
            "unsupported inventory")
    previous = (-1, -1, -1)
    listed = set()
    for tile in manifest["tiles"]:
        z, x, y = key = tuple(tile[k] for k in ("z", "x", "y"))
        require(key > previous and 0 <= z <= 22 and 0 <= x < 2**z and 0 <= y < 2**z,
                f"invalid inventory order or key {key}")
        previous = key
        expected = f"tiles/{z}/{x}/{y}.pbf"
        path = root / expected
        require(tile["path"] == expected and path.resolve() == path, f"invalid tile path {key}")
        listed.add(path)
        payload = path.read_bytes()
        require(len(payload) == tile["bytes"] and fingerprint(payload) == tile["digest"],
                f"digest or length mismatch at {key}")
        decoded = mapbox_vector_tile.decode(payload, default_options={"y_coord_down": True})
        require(bool(decoded), f"empty tile {key}")
        require({layer: len(item["features"]) for layer, item in decoded.items()} == tile["feature_counts"],
                f"layer counts mismatch at {key}")
        yield key, decoded
    require(listed == set(root.glob("tiles/*/*/*.pbf")), "disk and inventory tile sets differ")


def verify(inventory: Path) -> dict:
    tiles = Counter()
    features = Counter()
    for key, layers in decoded_tiles(inventory):
        tiles[str(key[0])] += 1
        for layer, content in layers.items():
            require(layer in LAYER_KIND and content["extent"] == 4096 and content["version"] == 2,
                    f"invalid layer {key} {layer}")
            ids = set()
            for row in content["features"]:
                attrs = row["properties"]
                ident = attrs.get("source_id")
                context = f"{key} {layer} {ident}"
                require(isinstance(ident, str) and bool(ident) and ident not in ids, f"invalid ID {context}")
                ids.add(ident)
                require(attrs.get("kind") == LAYER_KIND[layer], f"unexpected kind {context}")
                if "height_m" in attrs:
                    require(type(attrs["height_m"]) in (int, float) and attrs["height_m"] > 0,
                            f"invalid height {context}")
                if "name" in attrs:
                    require(isinstance(attrs["name"], str), f"invalid name {context}")
                geom = shape(row["geometry"])
                require(not geom.is_empty and geom.is_valid, f"invalid geometry {context}")
                coordinates = get_coordinates(geom)
                require(bool(((coordinates >= -64) & (coordinates <= 4160)).all()),
                        f"out of buffer {context}")
                allowed = ("LineString", "MultiLineString") if layer == "roads" else ("Polygon", "MultiPolygon")
                require(geom.geom_type in allowed, f"unexpected geometry type {context}")
                if layer == "roads":
                    paths = geom.geoms if geom.geom_type == "MultiLineString" else [geom]
                else:
                    paths = []
                    polygons = geom.geoms if geom.geom_type == "MultiPolygon" else [geom]
                    for polygon in polygons:
                        require(polygon.exterior.is_ccw and all(not ring.is_ccw for ring in polygon.interiors),
                                f"invalid y-down winding {context}")
                        paths.extend([polygon.exterior, *polygon.interiors])
                for path in paths:
                    coordinates = list(path.coords)
                    require(all(a != b for a, b in zip(coordinates, coordinates[1:])),
                            f"adjacent duplicate vertices {context}")
                features[layer] += 1
    return {"tiles_per_zoom": dict(tiles), "feature_fragments": dict(features)}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--inventory", type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(verify(args.inventory), indent=2, sort_keys=True))
