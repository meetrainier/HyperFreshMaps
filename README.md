# HyperFresh Maps

HyperFresh Maps compiles local geographic features into raw Mapbox Vector Tiles.
Phase 1 provides a standalone C++20 library, the `hfm` CLI, an independent Python
verifier, and OpenStreetMap conversion tools.

## Quick start on Ubuntu 24.04

Use Bash and the repository's Python 3.12 virtual environment. Start with the
existing environment when available.

```bash
source ./activate_hfm.sh
make doctor build demo-1 verify-1
make verify-sanitizer
```

The demo prints an inventory path under `runs/example-1.*/map/` and inspects its
first nonempty tile. Each run gets its own directory. The default tests build
isolated outputs and run offline. They include an original miniature OSM XML
conversion with a multipolygon and courtyard.

For a fresh environment, provision GCC/G++, CMake, Ninja, GNU Make, pkg-config,
GoogleTest, GEOS 3.12+, PROJ and its data, nlohmann JSON, Protobuf with the matching
`protoc`, GDAL/OGR command-line tools, and Python 3.12 with venv support. The CI
workflow lists the Ubuntu packages. Create the venv and install the verification
packages once.

```bash
python3.12 -m venv .venv-hfm
.venv-hfm/bin/python -m pip install -r requirements-phase1.txt
source ./activate_hfm.sh
```

The installer supports `--check` for verification and `--dry-run` for missing
dependencies. For runtime library conflicts, use the activated shell and check
`ldd build/bin/hfm` and `projinfo --searchpaths`. Reconfigure in a fresh build
tree if a cache came from another toolchain. The schema is vendored and
compilation performs no network downloads.

The CMake and Python commands below run the same verification.

```bash
cmake --preset debug
cmake --build --preset debug --parallel 4
ctest --preset debug
HFM_EXE="$PWD/build/phase1-debug/bin/hfm" .venv-hfm/bin/python -m pytest
cmake --preset sanitizer
cmake --build --preset sanitizer --parallel 4
ctest --preset sanitizer
UBSAN_OPTIONS=halt_on_error=1 HFM_EXE="$PWD/build/phase1-sanitizer/bin/hfm" .venv-hfm/bin/python -m pytest
```

## Compile and inspect

```bash
build/bin/hfm build --input fixtures/city/base.geojson --zooms 14:17 --out runs/manual-example
build/bin/hfm inspect --inventory runs/manual-example/inventory.json --first
build/bin/hfm inspect --inventory runs/manual-example/inventory.json --tile 17/33888/49412
PYTHONPATH=python .venv-hfm/bin/python -m hfm.verify --inventory runs/manual-example/inventory.json
```

Pick a `z/x/y` key from the inventory for targeted inspection. `hfm --help`
lists the command options. The build accepts a GeoJSON FeatureCollection using
WGS84 longitude/latitude, stable string IDs, and a `kind` of `building`,
`road`, or `water`. Building and water geometries can be Polygon or
MultiPolygon. Roads can be LineString or MultiLineString. Scalar properties
are preserved, including optional `name` and positive `height_m`. The feature
ID becomes the `source_id` property.

The default zoom range is 14–17. Supported zooms are 0–22. By default any invalid
feature fails the build. `--quarantine` discards invalid features with IDs and
reasons in the summary and log. Missing and duplicate IDs fail the collection.
Exit codes are 0 for success, 2 for invalid input, 3 for validation failure,
4 for a destination conflict, and 1 for unexpected errors. Commands emit JSON
on stdout and diagnostics on stderr.

```text
map/
  tiles/z/x/y.pbf
  inventory.json
  config.json
  input-provenance.json
  summary.json
  build.log
```

The compiler publishes the directory atomically at a fresh destination. The
inventory contains the sorted tile keys, relative paths, content fingerprints,
byte sizes, and feature counts. Inspection decodes the actual tile bytes and
reports layers, geometry types, IDs, attributes, and bounds in tile units.
The summary includes build counts, timing, and peak RSS.

## Original fixtures and public data

`fixtures/city/` contains a fictional neighborhood and focused cases for invalid,
tiny, multipart, full-tile, and boundary geometry. The expected facts and study
origin are in `fixtures/city/expected.json`. Regenerate with
`PYTHONPATH=python .venv-hfm/bin/python -m hfm.fixtures --out fixtures/city`.

The Monaco smoke test is opt-in and was executed during Phase 1. The extract,
normalized dataset, and tiles stay under ignored directories.

```bash
make download-monaco
make demo-monaco
make benchmark
```

Use `make benchmark BENCH_MONACO=` for the fixture-only Release benchmark.
`make clean` removes the three preset build trees and the stable CLI symlink.
See the [data sources](docs/data-sources.md), [architecture](docs/architecture.md),
[benchmark results](docs/benchmarks.md), and [verification status](docs/STATUS.md).

Phase 1 targets small regional inputs and uses an in-memory, single-process
compiler. Antimeridian-crossing segments and custom coordinate reference systems
are unsupported. Features near the edge of a source extract depend on the OSM
elements available in that extract.
