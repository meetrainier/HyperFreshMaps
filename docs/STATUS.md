# Status

## Phase 1 — Standalone vector compiler

Implemented the reusable C++20 compiler, XYZ MVT writer and inspector,
deterministic fixture generator, public data tools, independent verifier,
Debug/Release/sanitizer presets, and offline CI test workflow. The CLI is
available at `build/bin/hfm` after `make build`.

### Environment and executed checks

The base revision was `53d1e7e` on branch `phase1`. Verified on Ubuntu 24.04.5
with GCC 13.3.0, CMake 3.28.3, GEOS 3.12.1, PROJ 9.4.0, Protobuf 3.21.12,
GDAL 3.8.4, GoogleTest 1.14.0, and Python 3.12.3 in the existing venv. Both
the CLI and C++ test binary resolved Ubuntu GEOS, PROJ, Protobuf and C++ runtime
libraries.

| Executed | Result |
|---|---|
| `source ./activate_hfm.sh && bash ./install_hyperfresh_phase1.sh --check` | Native and Python environment smoke tests passed |
| `make verify-1` | 4 C++ and 26 Python cases passed |
| `make verify-sanitizer` | 4 C++ and 26 Python cases passed under ASan/UBSan |
| `ctest --preset release` and `HFM_EXE=build/phase1-release/bin/hfm .venv-hfm/bin/python -m pytest -q` | 4 C++ and 26 Python cases passed |
| `make doctor demo-1 demo-monaco` from a fresh shell | Environment check passed and both demos completed |
| `make benchmark` | Five timed Release trials after one warm-up for each dataset |

The Ubuntu CI workflow is checked in. Its hosted run has not been executed.

### Acceptance

- [x] The synthetic demo writes 15 decodable tiles across zooms 14–17.
  At z=17 the decoded IDs are B1, B2, B3, B5, R1 and W1.
- [x] The independent decoder and Shapely recover B3's courtyard and exclude
  its documented center. R1's line fragments agree at the shared boundary
  within one tile unit after removal of the buffer.
- [x] Two clean builds and the shuffled snapshot produce identical inventories
  and tile bytes. C++ and a separate pyproj check both place (0°, 0°) at (1, 1)
  at z=1. Tests also check world endpoints.
- [x] Duplicate IDs, self-intersection, and nonfinite coordinates fail with
  source identifiers and no final directory. Tiny rings produce a collapse
  count. Empty inputs, a sole-feature deletion snapshot, multipart lines and
  polygons, edge touching, and a polygon covering an entire tile all pass.
- [x] The README covers offline fixture verification and an optional public
  smoke test. The real Monaco download, conversion, compilation, and independent
  tile verification ran successfully.

### Local artifacts

- Synthetic inventory at `runs/example-1.1WdwtE/map/inventory.json`. Fixture
  seed is 2601. The base output is 3,228 tile bytes.
- Monaco input at `data/raw/monaco/source.osm.pbf`, with download metadata
  beside it and conversion provenance at `data/derived/monaco.conversion.json`.
  The 709,327-byte download resolved to `monaco-261226.osm.pbf` and its
  SHA-256 is `514edbb4f4c2c032a7cbc08687df3737942aaccba59094d17cf0ba96e79165a4`.
  Conversion emitted 1,620 buildings, 3,670 roads, and 25 water features.
  One invalid relation and 5,426 unsupported records were discarded.
- Monaco inventory at `runs/monaco/run.xxpkw4/map/inventory.json`. All 156
  tiles independently decoded, totaling 1,755,154 raw tile bytes.
- Release report at `runs/benchmarks/phase1.sh9m5kw8/benchmark.json`.
  Median end-to-end times were 0.0130 seconds for the fixture and 0.5478
  seconds for Monaco. See [benchmarks](benchmarks.md) for throughput and RSS.

### Reproduction and limits

```bash
source ./activate_hfm.sh
make doctor build demo-1 verify-1 verify-sanitizer
make download-monaco demo-monaco benchmark
```

Indiana acquisition and extraction are opt-in and were not run. The compiler
keeps regional inputs and candidate keys in memory, uses no simplification,
and requires WGS84 GeoJSON without antimeridian-crossing segments. The OSM
converter works with geometries assembled by GDAL and reports the records
exposed by that driver. There are no previous on-disk interfaces to migrate.
Phase 2 is pending.
