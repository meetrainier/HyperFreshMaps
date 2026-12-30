import json

from shapely.geometry import Point, shape

from hfm.public_data import convert
from hfm.verify import verify


def test_local_osm_complete_relation_and_way(cli, tmp_path):
    source = tmp_path / "local.osm"
    source.write_text("""<osm version="0.6" generator="HyperFresh Maps test">
    <node id="1" lat="43.730" lon="7.420"/><node id="2" lat="43.730" lon="7.421"/>
    <node id="3" lat="43.731" lon="7.421"/><node id="4" lat="43.731" lon="7.420"/>
    <node id="5" lat="43.7302" lon="7.4202"/><node id="6" lat="43.7302" lon="7.4208"/>
    <node id="7" lat="43.7308" lon="7.4208"/><node id="8" lat="43.7308" lon="7.4202"/>
    <way id="20"><nd ref="1"/><nd ref="2"/><nd ref="3"/><nd ref="4"/><nd ref="1"/>
      <tag k="building" v="yes"/></way>
    <way id="21"><nd ref="5"/><nd ref="6"/><nd ref="7"/><nd ref="8"/><nd ref="5"/></way>
    <way id="22"><nd ref="1"/><nd ref="2"/><tag k="highway" v="residential"/>
      <tag k="name" v="Example Road"/></way>
    <relation id="30"><member type="way" ref="20" role="outer"/>
      <member type="way" ref="21" role="inner"/><tag k="type" v="multipolygon"/>
      <tag k="building" v="yes"/><tag k="height" v="15 m"/></relation>
    </osm>""")
    normalized = tmp_path / "normalized.geojson"
    report = convert(source, normalized, [7.4205, 43.7299, 7.4211, 43.7311], "osm")
    features = {row["id"]: row for row in json.loads(normalized.read_text())["features"]}
    assert report["invalid_ids"] == []
    assert features.keys() == {"osm:relation:30:building", "osm:way:22:road"}
    building = features["osm:relation:30:building"]
    geom = shape(building["geometry"])
    assert geom.bounds[0] == 7.420
    assert not geom.covers(Point(7.4205, 43.7305))
    assert building["properties"]["height_m"] == 15
    assert features["osm:way:22:road"]["properties"]["name"] == "Example Road"
    out = tmp_path / "run"
    cli("build", "--input", normalized, "--out", out)
    assert verify(out / "inventory.json")["feature_fragments"].keys() == {"roads", "buildings"}
