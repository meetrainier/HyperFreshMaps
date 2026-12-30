SHELL := /bin/bash
.DEFAULT_GOAL := build
PYTHON := $(CURDIR)/.venv-hfm/bin/python
HFM_PYTHON = PYTHONPATH="$(CURDIR)/python" "$(PYTHON)"
JOBS ?= 4
HFM := $(CURDIR)/build/bin/hfm
MONACO_SOURCE := data/raw/monaco/source.osm.pbf
MONACO_GEOJSON := data/derived/monaco.geojson
MONACO_ZOOMS := $(shell $(PYTHON) -c 'import json; print(json.load(open("configs/public-data.json"))["monaco"]["zooms"])' 2>/dev/null)
BENCH_MONACO ?= $(MONACO_GEOJSON)

.PHONY: doctor build release test demo-1 verify-1 verify-sanitizer download-monaco prepare-monaco demo-monaco benchmark clean

doctor:
	source ./activate_hfm.sh && bash ./install_hyperfresh_phase1.sh --check

build:
	source ./activate_hfm.sh && cmake --preset debug && cmake --build --preset debug --parallel $(JOBS)
	mkdir -p build/bin
	ln -sfn ../phase1-debug/bin/hfm build/bin/hfm

release:
	source ./activate_hfm.sh && cmake --preset release && cmake --build --preset release --parallel $(JOBS)

test: verify-1

verify-1: build
	source ./activate_hfm.sh && ctest --preset debug && HFM_EXE="$(HFM)" "$(PYTHON)" -m pytest

verify-sanitizer:
	source ./activate_hfm.sh && cmake --preset sanitizer && cmake --build --preset sanitizer --parallel $(JOBS)
	source ./activate_hfm.sh && ctest --preset sanitizer && UBSAN_OPTIONS=halt_on_error=1 HFM_EXE="$(CURDIR)/build/phase1-sanitizer/bin/hfm" "$(PYTHON)" -m pytest

demo-1: build
	source ./activate_hfm.sh && mkdir -p runs && 		run=$$(mktemp -d runs/example-1.XXXXXX) && 		$(HFM_PYTHON) -m hfm.fixtures --out "$$run/fixtures" && 		"$(HFM)" build --input "$$run/fixtures/base.geojson" --out "$$run/map" && 		"$(HFM)" inspect --inventory "$$run/map/inventory.json" --first && 		printf 'Demo inventory at %s\n' "$$run/map/inventory.json"

download-monaco:
	source ./activate_hfm.sh && $(HFM_PYTHON) -m hfm.public_data download monaco --out data/raw/monaco

prepare-monaco:
	source ./activate_hfm.sh && $(HFM_PYTHON) -m hfm.public_data convert monaco 		--input "$(MONACO_SOURCE)" --out "$(MONACO_GEOJSON)"

demo-monaco: build prepare-monaco
	source ./activate_hfm.sh && mkdir -p runs/monaco && 		run=$$(mktemp -d runs/monaco/run.XXXXXX) && 		cp data/derived/monaco.conversion.json "$$run/conversion.json" && 		"$(HFM)" build --input "$(MONACO_GEOJSON)" --zooms "$(MONACO_ZOOMS)" --out "$$run/map" && 		$(HFM_PYTHON) -m hfm.verify --inventory "$$run/map/inventory.json" && 		printf 'Monaco inventory at %s\n' "$$run/map/inventory.json"

benchmark: release
	source ./activate_hfm.sh && $(HFM_PYTHON) -m hfm.benchmark --exe build/phase1-release/bin/hfm 		--synthetic fixtures/city/base.geojson $(if $(BENCH_MONACO),--monaco "$(BENCH_MONACO)") 		--out runs/benchmarks

clean:
	$(RM) build/bin/hfm
	$(RM) -r build/phase1-debug build/phase1-release build/phase1-sanitizer
