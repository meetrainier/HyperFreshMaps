#!/bin/bash
# HyperFresh Maps Phase 1, Ubuntu 24.04. Run from the repository root.
set -Eeuo pipefail
die(){ printf 'ERROR: %s\n' "$*" >&2; exit 1; }
mode=install
ubuntu=0
for arg in "$@"; do
  case "$arg" in
    --ubuntu-only) ubuntu=1 ;;
    --dry-run|--check|--system-only|--user-only)
      [[ $mode == install ]] || die "Choose one mode."
      mode=${arg#--} ;;
    --help|-h)
      cat <<'HELP'
bash install_hyperfresh_phase1.sh [--ubuntu-only] [MODE]
Default: inspect the current toolchain, install missing packages with su,
then use the project's .venv-hfm and run C++ and Python smoke tests.
--ubuntu-only  Limit both APT stages to ubuntu.sources (avoids separate PPAs).
--dry-run      Local probes only. No password, network or persistent writes.
--check        Run verification only. Requires existing project environment.
--system-only  Check and install native tools/libraries only.
--user-only    Skip APT. Check native dependencies and set up project Python.
Run as your ordinary account to see your PATH and Conda installations.
A root invocation uses root's PATH and performs only the system stage.
Set CXX to one executable and CMAKE_PREFIX_PATH to colon-separated prefixes
for custom installations. Run with the same settings when building.
If build tools are missing, a second APT phase may follow tool installation.
HELP
      exit 0 ;;
    *) die "Unknown option $arg. See --help." ;;
  esac
done
source /etc/os-release
if [[ $ID != ubuntu || $VERSION_ID != 24.04 ]]; then
  [[ $mode == dry-run ]] || die "Only Ubuntu 24.04 is supported."
  echo "Diagnostic preview outside Ubuntu 24.04. Package names target Noble."
fi
if (( EUID == 0 )); then
  case $mode in
    install) mode=system-only ;;
    system-only|dry-run) ;;
    *) die "Run user checks as the project owner." ;;
  esac
fi
unset PYTHONHOME PYTHONPATH
venv="$PWD/.venv-hfm"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
if [[ $mode != system-only && $mode != dry-run ]]; then
  [[ -w . ]] || die "Choose a writable project directory."
  if [[ -e $venv || -L $venv ]]; then
    [[ ! -L $venv && -f $venv/.hfm-phase1 && -O $venv ]] || die "Existing .venv-hfm is unmanaged or owned by another user."
  fi
fi
declare -a missing=() conflicts=()
need(){
  printf 'MISSING  %-23s %s\n' "$1" "$2"
  local item
  for item in "${missing[@]}"; do [[ $item != "$1" ]] || return 0; done
  missing+=("$1")
}
bad(){ printf 'REVIEW   %s\n' "$*"; conflicts+=("$*"); }
ok(){ printf 'OK       %-23s %s\n' "$1" "$2"; }
version(){
  local raw
  raw=$("$@" 2>&1) || return 1
  [[ $raw =~ ([0-9]+\.[0-9]+(\.[0-9]+)?) ]] || return 1
  echo "${BASH_REMATCH[1]}"
}
tool(){
  local name=$1 pkg=$2 min=$3 flag=${4:---version} path ver
  path=$(type -P "$name") || { need "$pkg" "$name >= $min"; return 0; }
  if ver=$(version "$path" "$flag") && /usr/bin/dpkg --compare-versions "$ver" ge "$min"; then
    ok "$name $ver" "$path"
  else
    bad "$path version ${ver:-unknown}, need $min or later. Adjust PATH."
  fi
}
native(){
  missing=(); conflicts=()
  tool git git 2.25
  tool curl curl 7.68
  tool make make 4.2
  tool cmake cmake 3.20
  tool ctest cmake 3.20
  tool ninja ninja-build 1.10
  tool pkg-config pkg-config 0.29
  tool protoc protobuf-compiler 3.12
  tool ogrinfo gdal-bin 3.0
  tool ogr2ogr gdal-bin 3.0
  if type -P ogrinfo >/dev/null; then
    local formats driver
    formats=$(ogrinfo --formats 2>&1) || formats=''
    for driver in OSM GeoJSON; do
      if ! grep -Eq "^[[:space:]]*$driver " <<<"$formats"; then bad "GDAL lacks driver $driver. Check GDAL paths."; fi
    done
  fi
  if [[ -s /etc/ssl/certs/ca-certificates.crt ]]; then
    ok 'CA bundle' /etc/ssl/certs/ca-certificates.crt
  else need ca-certificates 'system trust bundle'; fi
  if type -P proj >/dev/null; then
    local banner
    banner=$(proj </dev/null 2>&1 || true)
    if [[ $banner =~ ([0-9]+\.[0-9]+(\.[0-9]+)?) ]] && /usr/bin/dpkg --compare-versions "${BASH_REMATCH[1]}" ge 8.0; then
      ok proj "$(type -P proj) ${banner%%$'\n'*}"
    else bad "Check proj version. Require PROJ 8.0 or later."; fi
  else need proj-bin 'PROJ command'; fi
  local compiler
  compiler=${CXX:-}
  if [[ -z $compiler ]]; then
    compiler=$(type -P g++ || type -P c++ || type -P clang++ || true)
  fi
  if [[ -z $compiler ]]; then
    need g++ 'C++20 compiler'
  elif ! cxx=$(type -P "$compiler") || [[ ! -x $cxx ]]; then
    bad "CXX=$compiler must be one executable"
  else
    cat > "$tmp/lang.cpp" <<'CPP'
#include <span>
#include <concepts>
static_assert(std::integral<int>);
int main(){ int a[1]{}; return std::span{a}[0]; }
CPP
    if "$cxx" -std=c++20 "$tmp/lang.cpp" -o "$tmp/lang" && "$tmp/lang"; then
      ok 'C++20 compile and run' "$cxx ($("$cxx" --version | head -n1))"
    else bad "$cxx failed C++20 compile/link/run. Check compiler and standard headers."; fi
  fi
  python_bin=''
  local candidate
  for candidate in python3.12 python3 /usr/bin/python3.12; do
    if type -P "$candidate" >/dev/null && "$candidate" -c 'import sys;sys.exit(sys.version_info[:2]!=(3,12))' 2>/dev/null; then
      python_bin=$(type -P "$candidate")
      break
    fi
  done
  if [[ -z $python_bin ]]; then
    need python3.12 'Python 3.12'
    need python3.12-venv 'venv support'
  elif "$python_bin" -c 'import venv,ensurepip; ensurepip.version()' >/dev/null 2>&1; then
    ok "$("$python_bin" --version)" "$python_bin with venv"
  elif [[ $python_bin == /usr/bin/* ]]; then
    need python3.12-venv 'venv support'
  else bad "$python_bin lacks venv/ensurepip. Select a complete Python 3.12 installation."; fi
}

# Query the same CMake package interfaces used by the smoke test.
libraries(){
  missing=(); conflicts=()
  mkdir -p "$tmp/probe"
  cat > "$tmp/probe/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 3.20)
project(Probe LANGUAGES CXX)
function(probe name min target pkg)
  find_package(${name} QUIET ${ARGN})
  if(TARGET ${target})
    set(ver "${${name}_VERSION}")
    if(NOT ver)
      set(ver "${${name}_VERSION_STRING}")
    endif()
    if(ver AND ver VERSION_LESS min)
      set(state old)
    else()
      set(state found)
    endif()
    if(NOT ver)
      set(ver "unknown-check-via-build")
    endif()
    file(APPEND "${CMAKE_BINARY_DIR}/report" "${state}|${pkg}|${name} ${ver} ${${name}_DIR} ${${name}_INCLUDE_DIRS}\n")
  else()
    file(APPEND "${CMAKE_BINARY_DIR}/report" "missing|${pkg}|${name} >= ${min}, target ${target}\n")
  endif()
endfunction()
file(WRITE "${CMAKE_BINARY_DIR}/report" "")
probe(GTest 1.11 GTest::gtest_main libgtest-dev)
probe(GEOS 3.10 GEOS::geos_c libgeos-dev CONFIG)
probe(PROJ 8.0 PROJ::proj libproj-dev CONFIG)
probe(Protobuf 3.12 protobuf::libprotobuf libprotobuf-dev MODULE)
probe(nlohmann_json 3.9 nlohmann_json::nlohmann_json nlohmann-json3-dev CONFIG)
CMAKE
  local state pkg desc
  cmake -S "$tmp/probe" -B "$tmp/probe-out" -G Ninja "-DCMAKE_CXX_COMPILER=$cxx" "-DProtobuf_PROTOC_EXECUTABLE=$(type -P protoc)" >"$tmp/config.log" || { cat "$tmp/config.log"; die "CMake probe failed."; }
  while IFS='|' read -r state pkg desc; do
    case "$state" in
      found) ok "$pkg" "$desc" ;;
      old) bad "$desc is too old. Adjust CMAKE_PREFIX_PATH." ;;
      missing) need "$pkg" "$desc" ;;
    esac
  done < "$tmp/probe-out/report"
}
install_missing(){
  (("${#conflicts[@]}" == 0)) || die "Resolve REVIEW entries first. No replacements attempted."
  (("${#missing[@]}")) || return 0
  printf 'Requested missing packages: %s\n' "${missing[*]}"
  [[ $mode == install || $mode == system-only ]] || die "APT disabled in this mode."
  local pkg status command
  for pkg in "${missing[@]}"; do
    status=$(/usr/bin/dpkg-query -W -f='${db:Status-Status}' "$pkg" 2>/dev/null || true)
    [[ $status != installed ]] || die "$pkg already installed but not usable. Check PATH or CMAKE_PREFIX_PATH."
  done
  # Only fixed package names and a numeric switch cross the privilege boundary.
  local root_code
  root_code=$(cat <<'ROOT'
set -eu
export PATH=/usr/sbin:/usr/bin:/sbin:/bin LC_ALL=C
cd /
apt=(/usr/bin/apt-get)
if [[ $1 == 1 ]]; then
  src=/etc/apt/sources.list.d/ubuntu.sources
  [[ -s $src ]] || { echo "Missing $src" >&2; exit 1; }
  apt+=(-o "Dir::Etc::sourcelist=$src" -o Dir::Etc::sourceparts=- -o APT::Get::List-Cleanup=0)
fi
shift
"${apt[@]}" update
opts=(--no-upgrade --no-remove --no-install-recommends install)
plan=$("${apt[@]}" -s "${opts[@]}" "$@") || { echo "$plan"; exit 1; }
echo "$plan"
if ! grep -Eq '^0 upgraded, [0-9]+ newly installed, 0 to remove' <<<"$plan" || grep -Eq '^Inst [^ ]+ \[|^Remv ' <<<"$plan"; then
  echo "Stopped. APT could change installed packages. Review the plan." >&2
  exit 1
fi
# Require manual confirmation of any additional packages offered by APT.
"${apt[@]}" "${opts[@]}" "$@"
ROOT
)
  if (( EUID == 0 )); then
    /bin/bash -c "$root_code" apt-stage "$ubuntu" "${missing[@]}"
  else
    printf -v command '%q ' /bin/bash -c "$root_code" apt-stage "$ubuntu" "${missing[@]}"
    echo "Enter the root password at the su prompt."
    /usr/bin/su --login --shell /bin/bash --command "$command" root || die "su or APT failed. See diagnostics above."
  fi
}
py="$venv/bin/python"
requirements=('pytest>=8.3,<10' 'mapbox-vector-tile>=2.2,<3' 'shapely>=2.0,<3' 'pyproj>=3.6,<4')
python_report(){
  "$py" - "${requirements[@]}" <<'PY'
from importlib.metadata import version, PackageNotFoundError
from pip._vendor.packaging.requirements import Requirement
import sys
assert sys.version_info[:2] == (3,12), "Expected Python 3.12 in .venv-hfm"
for text in sys.argv[1:]:
    req = Requirement(text)
    try:
        v = version(req.name)
    except PackageNotFoundError:
        print("MISSING ", text)
    else:
        print("OK      " if v in req.specifier else "REVIEW  ", req.name, v, text)
PY
}
if [[ $mode == dry-run ]]; then
  native
  if [[ -n ${cxx:-} && -x ${cxx:-} ]] && type -P cmake >/dev/null && type -P ninja >/dev/null && type -P protoc >/dev/null && ((${#conflicts[@]} == 0)); then
    libraries
  else echo "CMake library checks deferred until tools are available."; fi
  if [[ -x $py ]]; then python_report; else echo "Project environment absent. Planned: ${requirements[*]}"; fi
  exit 0
fi
native
if (( ${#missing[@]} || ${#conflicts[@]} )); then
  install_missing
  native
  (( ${#missing[@]} + ${#conflicts[@]} == 0 )) || die "Tool check still failing."
fi
libraries
if (( ${#missing[@]} || ${#conflicts[@]} )); then
  install_missing
  libraries
  (( ${#missing[@]} + ${#conflicts[@]} == 0 )) || die "Library check still failing."
fi
echo "Native dependencies detected. Running integration checks."
cat > "$tmp/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 3.20)
project(HfmCheck LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(GTest REQUIRED)
find_package(GEOS CONFIG REQUIRED)
find_package(PROJ CONFIG REQUIRED)
find_package(Protobuf REQUIRED MODULE)
find_package(nlohmann_json CONFIG REQUIRED)
protobuf_generate_cpp(SRC HDR test.proto)
add_executable(check_hfm main.cpp ${SRC} ${HDR})
target_include_directories(check_hfm PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(check_hfm PRIVATE GEOS::geos_c PROJ::proj protobuf::libprotobuf
  GTest::gtest_main nlohmann_json::nlohmann_json)
enable_testing()
add_test(NAME dependencies COMMAND check_hfm)
CMAKE
echo 'syntax = "proto3"; message Sample { string id = 1; }' > "$tmp/test.proto"
cat > "$tmp/main.cpp" <<'CPP'
#include <gtest/gtest.h>
#include <geos_c.h>
#include <proj.h>
#include <nlohmann/json.hpp>
#include "test.pb.h"
TEST(PhaseOne, Dependencies) {
  auto ctx = GEOS_init_r();
  ASSERT_NE(ctx, nullptr);
  GEOS_finish_r(ctx);
  auto p = proj_create_crs_to_crs(nullptr, "EPSG:4326", "EPSG:3857", nullptr);
  ASSERT_NE(p, nullptr);
  proj_destroy(p);
  Sample a, b;
  a.set_id(nlohmann::json::parse(R"({"id":"B1"})").at("id").get<std::string>());
  ASSERT_TRUE(b.ParseFromString(a.SerializeAsString()));
  EXPECT_EQ(b.id(), "B1");
}
CPP
cmake -S "$tmp" -B "$tmp/out" -G Ninja "-DCMAKE_CXX_COMPILER=$cxx" "-DProtobuf_PROTOC_EXECUTABLE=$(type -P protoc)"
cmake --build "$tmp/out" --parallel 2
ctest --test-dir "$tmp/out" --output-on-failure
if [[ $mode == system-only ]]; then
  echo 'Native checks passed. Run --user-only as the project owner.'
  exit 0
fi
if [[ ! -x $py ]]; then
  [[ $mode != check ]] || die "Project environment missing."
  if [[ ! -d $venv ]]; then mkdir "$venv"; touch "$venv/.hfm-phase1"; fi
  "$python_bin" -m venv "$venv"
fi
report=$(python_report)
echo "$report"
if grep -q '^REVIEW' <<<"$report"; then die 'Resolve incompatible project packages manually.'; fi
if grep -q '^MISSING' <<<"$report"; then
  [[ $mode != check ]] || die 'Python dependencies missing.'
  mapfile -t wanted < <(awk '$1=="MISSING" { print $2 }' <<<"$report")
  "$py" -m pip list --disable-pip-version-check --format=freeze > "$tmp/constraints.txt"
  "$py" -m pip --require-virtualenv install --only-binary=:all: -c "$tmp/constraints.txt" "${wanted[@]}"
fi
"$py" -m pip check
cat > "$tmp/test_geo.py" <<'PY'
import sys
import mapbox_vector_tile as mvt
from shapely.geometry import Point
from pyproj import Transformer

def test_geo():
    assert sys.version_info[:2] == (3, 12)
    assert Transformer.from_crs(4326, 3857, always_xy=True).transform(0, 0) == (0, 0)
    layer = {"name":"sample", "features":[{"geometry":Point(12, 34), "properties":{"source_id":"B1"}}]}
    feature = mvt.decode(mvt.encode(layer))["sample"]["features"][0]
    assert feature["properties"]["source_id"] == "B1"
PY
(cd "$tmp" && "$py" -m pytest -q test_geo.py)
if [[ $mode != check ]]; then
  mkdir -p build/phase1-env
  "$py" -m pip freeze > build/phase1-env/requirements.lock
  dpkg-query -W git curl make g++ cmake ninja-build pkg-config libgtest-dev libgeos-dev libproj-dev proj-data proj-bin libprotobuf-dev protobuf-compiler nlohmann-json3-dev gdal-bin python3.12 python3.12-venv ca-certificates 2>/dev/null > build/phase1-env/apt-versions.txt || true
fi
echo 'Phase 1 dependency checks passed. Activate with: source .venv-hfm/bin/activate'
