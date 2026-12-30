# Phase 1 architecture

```mermaid
flowchart LR
    A[GeoJSON] --> B[Validate and normalize]
    B --> C[Project to Web Mercator]
    C --> D[Assign buffered XYZ candidates]
    D --> E[Clip and snap geometry]
    E --> F[Encode MVT]
    F --> G[Publish run directory]
    G --> H[C++ inspector]
    G --> I[Independent Python verifier]
```

The public C++ API in `cpp/include/hfm/tile.hpp` exposes normalized source
features, build configuration, XYZ keys, assignment, and tile compilation.
`compile_tile` consumes an ordered candidate list and returns bytes and layer
counts. It uses caller-owned statistics and performs no filesystem operations.
The CLI owns argument parsing. The output module owns run manifests and publication.

A PROJ transform normalizes coordinates to WGS84 longitude-first input and
EPSG:3857 output. At zoom `z`, the unrounded position is scaled into a square
of side `2^z` tiles, with the origin northwest. World endpoints may project to
the far edge of that square. Tile indices remain in `[0, 2^z − 1]`.

Per-feature bounding boxes conservatively enumerate candidates using the
64-unit buffer. GEOS intersects the feature with the expanded 4096-unit tile
rectangle in double precision. Only components matching the input dimension
are kept. Snap rounding uses one Web Mercator world grid at each zoom. Integer
rounding uses ties toward positive infinity before subtraction of the tile
origin. GEOS precision reduction resolves collapsed and touching polygon
components. The compiler counts rings that degenerate under direct snapping,
removes adjacent duplicate coordinates, and encodes clockwise shells and
counterclockwise holes in y-down coordinates. Geometry is unsimplified.

Layer order is buildings, roads, then water. Features sort by stable string ID,
attribute keys sort lexically, and value dictionaries sort by their JSON
representation. Canonical source identity accounts for all geometry and
rendered scalar properties, independent of feature and object key order.
FNV-1a 64-bit fingerprints identify content for this local workflow. The public
data acquisition and benchmark reports also record SHA-256 checksums.

Publication stages all files in a sibling directory and renames it into a new
destination with no replacement. A failed or competing build cannot replace
an existing run. Publication provides atomic visibility on supported Linux
filesystems. It does not provide a power-loss durability guarantee. Times and
peak RSS live in the run summary, independent of deterministic tile bytes
and inventories.

The verifier reads protobuf with mapbox-vector-tile and tests decoded shapes
with Shapely. Acceptance tests compare known fixture facts and verify shared
road boundaries after removing buffers. Byte comparisons use the same
executable and dependency versions. For comparisons across toolchains,
compare decoded IDs and attributes exactly, and compare seam or vertex
positions within one tile unit at the same zoom.

The assignment interface can later accept a spatial index. The per-key compiler
can later be reused by an incremental planner, workers, or a separate storage
backend. Phase 1 holds the source and candidate map in memory. Large geometries
at high zoom can generate many candidates.
