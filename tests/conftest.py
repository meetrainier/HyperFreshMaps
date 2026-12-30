import json
import os
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]


@pytest.fixture
def city() -> Path:
    return ROOT / "fixtures/city"


@pytest.fixture
def cli():
    binary = os.environ.get("HFM_EXE", ROOT / "build/bin/hfm")

    def invoke(*args: object, check: bool = True) -> subprocess.CompletedProcess:
        return subprocess.run([str(binary), *(str(arg) for arg in args)], text=True,
                              capture_output=True, check=check)
    return invoke


@pytest.fixture
def build(cli, city, tmp_path):
    def run(name: str, output: str | None = None, *options: str):
        destination = tmp_path / (output or name)
        result = cli("build", "--input", city / f"{name}.geojson", "--out", destination, *options)
        return destination / "inventory.json", json.loads(result.stdout)
    return run
