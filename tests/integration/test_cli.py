import json
from concurrent.futures import ThreadPoolExecutor

import pytest


@pytest.mark.parametrize("name, ident", [("duplicate", "B1"), ("invalid", "BOW"), ("nonfinite", "NONFINITE")])
def test_bad_input_keeps_destination_absent(name, ident, cli, city, tmp_path):
    out = tmp_path / "output"
    result = cli("build", "--input", city / f"{name}.geojson", "--out", out, check=False)
    assert result.returncode == 2 and ident in result.stderr
    assert not out.exists()
    assert list(tmp_path.iterdir()) == []


def test_quarantine_and_zoom(build):
    inventory, summary = build("invalid", "filtered", "--quarantine", "--zooms", "17:17")
    assert summary["invalid_features"] == summary["discarded_features"] == 1
    assert summary["quarantined"][0]["id"] == "BOW"
    assert json.loads(inventory.read_text())["tiles"] == []


def test_inspect_and_path_validation(cli, build):
    inventory, _ = build("base")
    result = json.loads(cli("inspect", "--inventory", inventory, "--first").stdout)
    selector = "/".join(str(result[key]) for key in ("z", "x", "y"))
    assert result == json.loads(cli("inspect", "--inventory", inventory, "--tile", selector).stdout)
    assert all(item["attributes"]["source_id"] == item["source_id"] and len(item["bounds"]) == 4
               for layer in result["layers"] for item in layer["features"])
    manifest = json.loads(inventory.read_text())
    manifest["tiles"][0]["path"] = "../outside.pbf"
    inventory.write_text(json.dumps(manifest))
    assert cli("inspect", "--inventory", inventory, "--first", check=False).returncode == 3


def test_conflicting_writers(cli, city, tmp_path):
    out = tmp_path / "new"
    def attempt(_):
        return cli("build", "--input", city / "base.geojson", "--out", out, check=False)
    with ThreadPoolExecutor(2) as pool:
        results = list(pool.map(attempt, range(2)))
    assert sorted(result.returncode for result in results) == [0, 4]
    assert list(tmp_path.iterdir()) == [out]
    cli("inspect", "--inventory", out / "inventory.json", "--first")


@pytest.mark.parametrize("position", [[181, 0], [0, 86], [-179, 1]])
def test_bad_coordinates(position, cli, tmp_path):
    input_path = tmp_path / "input.geojson"
    input_path.write_text(json.dumps({"type": "FeatureCollection", "features": [
        {"type": "Feature", "id": "point-test", "properties": {"kind": "road"},
         "geometry": {"type": "LineString", "coordinates": [[179, 0], position]}}
    ]}))
    result = cli("build", "--input", input_path, "--out", tmp_path / "out", check=False)
    assert result.returncode == 2 and "point-test" in result.stderr


def test_custom_crs(cli, tmp_path):
    source = tmp_path / "source.geojson"
    source.write_text('{"type":"FeatureCollection","features":[],"crs":{"name":"EPSG:3857"}}')
    result = cli("build", "--input", source, "--out", tmp_path / "out", check=False)
    assert result.returncode == 2 and "CRS" in result.stderr
