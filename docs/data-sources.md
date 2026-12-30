# Data sources

## Original neighborhood

The fictional West Lafayette fixture uses a WGS84 azimuthal equidistant
projection centered on the nearest z=16 XYZ corner to longitude −86.91°,
latitude 40.43°. The generator defines shapes in local east/north meters.
The metadata records that origin, the 4 km square study area, the shuffle seed,
and expected IDs, coverage, and courtyard location. Exact-edge cases use
Web Mercator tile coordinates directly. No real buildings were copied.

## Monaco

```bash
source ./activate_hfm.sh
make download-monaco
make prepare-monaco
make demo-monaco
```

The downloader follows the Geofabrik latest URL once, records its final URL,
UTC acquisition time, byte size, and SHA-256, and validates the cached file on
subsequent runs. Input is `data/raw/monaco/source.osm.pbf` and acquisition
metadata is `data/raw/monaco/download.json`. Use a fresh output directory with
the downloader to acquire a different revision. [Geofabrik Monaco](https://download.geofabrik.de/europe/monaco.html)

Conversion uses GDAL's OSM driver to assemble ways and relations with holes,
then retains complete geographic features intersecting the configured box.
It extracts building and natural=water polygons and highway lines. IDs encode
the source, OSM object type, numeric ID, and output kind. GEOS-backed Shapely
validates decoded source geometry. GDAL's OSM handling and an additional
same-kind ring comparison suppress duplicate member outlines. The converter
report counts invalid, unsupported, duplicate, and outside-area records that
OGR exposes. Incomplete or unassembled input records may be omitted by GDAL
before this accounting. The report records the parameters, converter version,
GDAL version, source checksum, and emitted counts. The OSM PBF and tile PBF
use separate schemas. [GDAL OSM driver](https://gdal.org/en/stable/drivers/vector/osm.html)

## Optional West Lafayette extract

This explicitly downloads the Indiana PBF and writes a normalized local
study-area derivative. The statewide input can take substantial time and disk
space. The converter scans OGR layers and clips spatially only during tile
compilation.

```bash
source ./activate_hfm.sh
PYTHONPATH=python .venv-hfm/bin/python -m hfm.public_data download west-lafayette --out data/raw/indiana
PYTHONPATH=python .venv-hfm/bin/python -m hfm.public_data convert west-lafayette \
  --input data/raw/indiana/source.osm.pbf --out data/derived/west-lafayette.geojson
build/bin/hfm build --input data/derived/west-lafayette.geojson --out runs/west-lafayette
```

The bbox is west −86.94°, south 40.41°, east −86.89°, north 40.45°.
[Geofabrik Indiana](https://download.geofabrik.de/north-america/us/indiana.html)

## OpenStreetMap license

Credit **© OpenStreetMap contributors** and make the Open Database License
(ODbL) explicit when sharing OSM-derived data or maps. For distributed
derivative databases, follow the ODbL share-alike and access requirements.
For rendered maps, follow the OpenStreetMap attribution guidance. The OSM
datasets and derivatives stay outside version control.
[OpenStreetMap copyright and attribution](https://www.openstreetmap.org/copyright)
[ODbL 1.0](https://opendatacommons.org/licenses/odbl/1-0/)
