"""Run a fresh full build per trial with a Release compiler."""
from __future__ import annotations

import argparse
import hashlib
import importlib.metadata
import json
import platform
import statistics
import subprocess
import tempfile
import time
from pathlib import Path


def command(*args: str) -> str:
    return subprocess.check_output(args, text=True).strip()


def distribution(values: list[float]) -> dict:
    return {"min": min(values), "median": statistics.median(values), "max": max(values)}


def benchmark(executable: Path, source: Path, workspace: Path, trials: int, zooms: str) -> dict:
    samples: list[dict] = []
    previous = None
    conversion_file = source.with_suffix(".conversion.json")
    conversion = json.loads(conversion_file.read_text()) if conversion_file.is_file() else None
    for index in range(trials + 1):
        with tempfile.TemporaryDirectory(dir=workspace) as tmp:
            out = Path(tmp) / "map"
            start = time.perf_counter()
            result = subprocess.run([executable, "build", "--input", source, "--out", out, "--zooms", zooms],
                                    check=True, text=True, stdout=subprocess.PIPE)
            elapsed = time.perf_counter() - start
            summary = json.loads(result.stdout)
            inventory = (out / "inventory.json").read_bytes()
            if previous is not None and inventory != previous:
                raise ValueError("tile inventories differed between benchmark builds")
            previous = inventory
            sizes = [row["bytes"] for row in json.loads(inventory)["tiles"]]
            if index:
                summary.update(process_seconds=elapsed, tiles_per_second=summary["tiles_written"] / elapsed,
                               features_per_second=summary["features"] / elapsed)
                samples.append(summary)
    return {
        "input_sha256": hashlib.sha256(source.read_bytes()).hexdigest(),
        "inventory_sha256": hashlib.sha256(previous).hexdigest(),
        "source_conversion": conversion, "zooms": zooms, "samples": samples,
        "tile_size_bytes": {"min": min(sizes, default=0), "max": max(sizes, default=0),
                            "average": statistics.mean(sizes) if sizes else 0},
        "statistics": {field: distribution([sample[field] for sample in samples]) for field in
                       ("process_seconds", "tiles_per_second", "features_per_second", "peak_rss_kib")},
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--synthetic", type=Path, required=True)
    parser.add_argument("--monaco", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--trials", type=int, default=5)
    args = parser.parse_args()
    if args.trials < 1:
        parser.error("--trials must be positive")
    for source in (args.synthetic, args.monaco):
        if source and not source.is_file():
            parser.error(f"missing {source}; prepare the dataset before benchmarking")
    cache = args.exe.resolve().parent.parent / "CMakeCache.txt"
    if not cache.is_file() or "CMAKE_BUILD_TYPE:STRING=Release" not in cache.read_text().splitlines():
        parser.error("--exe must point to a CMake Release build")
    expected = args.synthetic.with_name("expected.json")
    seed = json.loads(expected.read_text()).get("seed") if expected.is_file() else None
    args.out.mkdir(parents=True, exist_ok=True)
    workspace = Path(tempfile.mkdtemp(prefix="phase1.", dir=args.out))
    cpu = next(line.partition(":")[2].strip() for line in Path("/proc/cpuinfo").read_text().splitlines()
               if line.startswith("model name"))
    datasets = {"synthetic": benchmark(args.exe, args.synthetic, workspace, args.trials, "14:17")}
    if args.monaco:
        datasets["monaco"] = benchmark(args.exe, args.monaco, workspace, args.trials, "14:17")
    report = {
        "schema_version": 1, "configuration": "Release", "git_head": command("git", "rev-parse", "HEAD"),
        "working_tree_dirty": bool(command("git", "status", "--porcelain")),
        "os": platform.freedesktop_os_release()["PRETTY_NAME"], "machine": platform.machine(),
        "cpu": cpu, "memory": Path("/proc/meminfo").read_text().splitlines()[0].partition(":")[2].strip(),
        "compiler": command("g++", "--version").splitlines()[0],
        "native_versions": {name: command("pkg-config", "--modversion", name) for name in ("geos", "proj", "protobuf")},
        "python_versions": {name: importlib.metadata.version(name) for name in
                            ("mapbox-vector-tile", "shapely", "pyproj")},
        "workers": 1, "fixture_seed": seed,
        "executable_sha256": hashlib.sha256(args.exe.read_bytes()).hexdigest(), "warmups": 1, "trials_per_dataset": args.trials,
        "process_timing": "subprocess launch through successful completion; ordinary OS cache",
        "datasets": datasets,
    }
    output = workspace / "benchmark.json"
    output.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print(output)


if __name__ == "__main__":
    main()
