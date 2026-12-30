"""Acquire and normalize small OpenStreetMap study areas."""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.request
from collections import Counter
from datetime import UTC, datetime
from pathlib import Path
from typing import Any, Iterator

from shapely import normalize, to_wkb
from shapely.geometry import Polygon, box, mapping, shape
from shapely.geometry.base import BaseGeometry

ROOT = Path(__file__).resolve().parents[2]
ATTRIBUTION = "© OpenStreetMap contributors"
LICENSE = "https://opendatacommons.org/licenses/odbl/1-0/"
COPYRIGHT = "https://www.openstreetmap.org/copyright"


def write_json(path: Path, content: Any) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=path.parent, delete=False) as file:
        pending = Path(file.name)
        try:
            json.dump(content, file, indent=2, sort_keys=True, ensure_ascii=False, allow_nan=False)
            file.write("\n")
            file.close()
            pending.replace(path)
        finally:
            pending.unlink(missing_ok=True)


def sha256(path: Path) -> str:
    with path.open("rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def download(profile: dict, out: Path) -> dict:
    out.mkdir(parents=True, exist_ok=True)
    pbf = out / "source.osm.pbf"
    metadata = out / "download.json"
    if pbf.exists() and metadata.exists():
        previous = json.loads(metadata.read_text())
        if previous["source_url"] != profile["url"] or sha256(pbf) != previous["sha256"]:
            raise ValueError("cached source does not match provenance")
        return previous
    if pbf.exists() or metadata.exists():
        raise ValueError("incomplete download directory, use a fresh destination")
    with tempfile.TemporaryDirectory(dir=out) as stage:
        pending = Path(stage) / pbf.name
        with urllib.request.urlopen(profile["url"], timeout=60) as response, pending.open("wb") as file:
            shutil.copyfileobj(response, file)
            provenance = {
                "provider": "Geofabrik", "source_url": profile["url"], "resolved_url": response.url,
                "last_modified": response.headers.get("Last-Modified"),
                "downloaded_at": datetime.now(UTC).isoformat(), "bytes": file.tell(),
                "attribution": ATTRIBUTION, "copyright_url": COPYRIGHT, "license_url": LICENSE,
                "bbox": profile["bbox"], "source_crs": "EPSG:4326",
            }
        provenance["sha256"] = sha256(pending)
        pending.rename(pbf)
        write_json(metadata, provenance)
    return provenance


def ogr_records(source: Path, destination: Path, layer: str) -> Iterator[dict]:
    subprocess.run(
        ["ogr2ogr", "-f", "GeoJSONSeq", "-oo", "TAGS_FORMAT=JSON", "-lco",
         "COORDINATE_PRECISION=9", str(destination), str(source), layer],
        check=True, stdout=sys.stderr,
    )
    with destination.open(encoding="utf-8") as records:
        for line in records:
            if line.strip():
                yield json.loads(line)


def geometry_key(polygon: BaseGeometry) -> bytes:
    return to_wkb(normalize(polygon), byte_order=1)


def convert(source: Path, output: Path, bbox: list[float], namespace: str) -> dict:
    if len(bbox) != 4 or not all(math.isfinite(value) for value in bbox):
        raise ValueError("bbox needs four finite values")
    west, south, east, north = bbox
    if not (-180 <= west < east <= 180 and -85.0511287798066 <= south < north <= 85.0511287798066):
        raise ValueError("invalid WGS84 bounding box")
    area = box(*bbox)
    counts: Counter[str] = Counter()
    features: list[dict] = []
    relation_rings: set[tuple[str, bytes]] = set()
    invalid_ids: list[str] = []
    ids: set[str] = set()
    with tempfile.TemporaryDirectory() as tmp:
        for layer in ("multipolygons", "lines", "points", "multilinestrings", "other_relations"):
            for record in ogr_records(source, Path(tmp) / f"{layer}.geojsonl", layer):
                counts["ogr_records"] += 1
                if layer not in ("multipolygons", "lines"):
                    counts["unsupported"] += 1
                    continue
                fields = record["properties"]
                other_tags = fields.get("other_tags") or {}
                if isinstance(other_tags, str):
                    other_tags = json.loads(other_tags)
                tags = other_tags | {
                    key: value for key, value in fields.items() if value is not None and key != "other_tags"
                }
                kinds = []
                if layer == "lines" and tags.get("highway"):
                    kinds.append("road")
                if layer == "multipolygons":
                    if tags.get("building") not in (None, "", "no"):
                        kinds.append("building")
                    if tags.get("natural") == "water":
                        kinds.append("water")
                if not kinds:
                    counts["unsupported"] += 1
                    continue
                is_relation = layer == "multipolygons" and fields.get("osm_way_id") is None
                object_type = "relation" if is_relation else "way"
                osm_id = fields.get("osm_id") if is_relation or layer == "lines" else fields.get("osm_way_id")
                geometry = shape(record["geometry"]) if record.get("geometry") else None
                if not osm_id or geometry is None or geometry.is_empty or not geometry.is_valid:
                    counts["invalid"] += 1
                    invalid_ids.append(f"{object_type}:{osm_id}")
                    continue
                if not area.intersects(geometry):
                    counts["outside_bbox"] += 1
                    continue
                for kind in kinds:
                    ident = f"{namespace}:{object_type}:{osm_id}:{kind}"
                    props = {"kind": kind}
                    for key in ("name", "building", "highway", "natural", "water", "surface", "ref", "building:levels"):
                        if key in tags:
                            props[key] = tags[key]
                    height = re.fullmatch(r"\s*(\d+(?:\.\d+)?)\s*(m)?\s*", str(tags.get("height", "")))
                    if height and math.isfinite(float(height[1])) and float(height[1]) > 0:
                        props["height_m"] = float(height[1])
                    if ident in ids:
                        raise ValueError(f"duplicate OSM identifier from OGR: {ident}")
                    ids.add(ident)
                    features.append({"type": "Feature", "id": ident, "properties": props,
                                     "geometry": mapping(geometry)})
                    if is_relation:
                        polygons = geometry.geoms if geometry.geom_type == "MultiPolygon" else (geometry,)
                        for polygon in polygons:
                            for ring in (polygon.exterior, *polygon.interiors):
                                relation_rings.add((kind, geometry_key(Polygon(ring))))

    def keep(feature: dict) -> bool:
        kind = feature["properties"]["kind"]
        if kind == "road" or feature["id"].split(":")[1] != "way":
            return True
        geom = shape(feature["geometry"])
        polygons = geom.geoms if geom.geom_type == "MultiPolygon" else (geom,)
        duplicate = all((kind, geometry_key(Polygon(polygon.exterior))) in relation_rings
                        and not polygon.interiors for polygon in polygons)
        counts["duplicate_outlines"] += int(duplicate)
        return not duplicate

    features = sorted(filter(keep, features), key=lambda feature: feature["id"])
    write_json(output, {"type": "FeatureCollection", "features": features})
    report = {
        "schema_version": 1, "converter_version": 1, "bbox": bbox, "namespace": namespace,
        "gdal": subprocess.check_output(["ogr2ogr", "--version"], text=True).strip(),
        "spatial_policy": "assemble complete geometries, retain those intersecting bbox",
        "source_sha256": sha256(source), "output_sha256": sha256(output),
        "attribution": ATTRIBUTION, "copyright_url": COPYRIGHT, "license_url": LICENSE,
        "emitted": len(features), "by_kind": dict(Counter(row["properties"]["kind"] for row in features)),
        "invalid_ids": sorted(invalid_ids), "discarded": sum(counts[key] for key in
            ("invalid", "unsupported", "duplicate_outlines", "outside_bbox")),
        "counts": {key: counts[key] for key in
            ("ogr_records", "unsupported", "invalid", "outside_bbox", "duplicate_outlines")},
    }
    provenance = source.with_name("download.json")
    if provenance.is_file():
        download_info = json.loads(provenance.read_text())
        if download_info["sha256"] == report["source_sha256"]:
            report["download"] = download_info
    write_json(output.with_suffix(".conversion.json"), report)
    return report


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    profiles = json.loads((ROOT / "configs/public-data.json").read_text())
    sub = parser.add_subparsers(dest="command", required=True)
    grab = sub.add_parser("download")
    grab.add_argument("region", choices=profiles)
    grab.add_argument("--out", type=Path, required=True)
    normalize_cmd = sub.add_parser("convert")
    normalize_cmd.add_argument("region", choices=profiles)
    normalize_cmd.add_argument("--input", type=Path, required=True)
    normalize_cmd.add_argument("--out", type=Path, required=True)
    normalize_cmd.add_argument("--bbox", type=float, nargs=4)
    args = parser.parse_args()
    profile = profiles[args.region]
    if args.command == "download":
        result = download(profile, args.out)
    else:
        result = convert(args.input, args.out, args.bbox or profile["bbox"], "osm")
    print(json.dumps(result, indent=2, ensure_ascii=False))


if __name__ == "__main__":
    main()
