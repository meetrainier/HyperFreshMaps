# Phase 1 Release baseline

Measured on Ubuntu 24.04.5 LTS, GCC 13.3.0, Intel Core i9-12950HX and approximately
62.5 GiB of RAM. The compiler used GEOS 3.12.1, PROJ 9.4.0, and Protobuf 3.21.12.
Each dataset had one warm-up and five measured single-process builds at zooms
14–17. Each trial used a fresh output directory and normal OS caches. The
reported time includes process startup, validation, tiling, and publication.
Conversion and independent decoding ran separately.

| Metric | Synthetic neighborhood | Monaco |
|---|---:|---:|
| Input geometry counts | 5 Polygon, 1 LineString | 1,645 MultiPolygon, 3,670 LineString |
| Input vertices, including closing ring positions | 32 | 36,077 |
| Tiles at zooms 14 / 15 / 16 / 17 | 2 / 3 / 5 / 5 | 5 / 13 / 35 / 103 |
| End-to-end time, median seconds | 0.0130 | 0.5478 |
| End-to-end time, min–max seconds | 0.0123–0.0145 | 0.5406–0.5603 |
| Tiles per second, median | 1,155 | 285 |
| Features per second, median | 462 | 9,702 |
| Peak RSS, median KiB | 22,852 | 58,044 |
| Total raw tile bytes | 3,228 | 1,755,154 |
| Min / max / mean tile size, bytes | 97 / 315 / 215.2 | 109 / 229,090 / 11,251.0 |
| Compiler invalid / discarded input features | 0 / 0 | 0 / 0 |
| Collapsed rings / lines | 0 / 0 | 2 / 4 |

Monaco conversion discarded 5,426 unsupported OGR records and one invalid
relation before benchmarking. The tested extract resolved to
`monaco-261226.osm.pbf` with SHA-256
`514edbb4f4c2c032a7cbc08687df3737942aaccba59094d17cf0ba96e79165a4`.

Reproduce with `make download-monaco prepare-monaco benchmark`, or run
`make benchmark BENCH_MONACO=` for the fixture only. The latter needs no
download. Each report records checksums, environment, input and tile counts,
per-trial measurements, and throughput and memory distributions under
`runs/benchmarks/phase1.*/benchmark.json`. The fixture has only six features,
so its timing includes a substantial share of fixed startup and I/O work.
