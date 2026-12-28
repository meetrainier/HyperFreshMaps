#!/bin/bash
# Source this file in a dedicated Bash session. Do not change caller shell options.
if [[ ${BASH_SOURCE[0]} == "$0" ]]; then
  echo 'Use: source ./activate_hfm.sh' >&2
  exit 2
fi
_hfm_activate_environment() {
  local root envdir
  root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P) || return 1
  envdir="$root/.venv-hfm"
  if [[ ! -r $envdir/bin/activate || ! -x $envdir/bin/python ]]; then
    echo 'Missing .venv-hfm. Run the installer from the repository root.' >&2
    return 1
  fi
  if [[ ! -s /usr/share/proj/proj.db || ! -r /usr/share/proj/proj.db ]]; then
    echo 'Missing or unreadable /usr/share/proj/proj.db. Check proj-data.' >&2
    return 1
  fi
  if [[ -n ${VIRTUAL_ENV:-} && $VIRTUAL_ENV != "$envdir" ]]; then
    echo 'Deactivate the other Python virtual environment first.' >&2
    return 1
  fi
  if [[ ${HFM_ROOT:-} == "$root" && ${VIRTUAL_ENV:-} == "$envdir" && $PATH == "$envdir/bin:/usr/bin:/bin:"* ]]; then
    echo "Already active: $root"
    return 0
  fi
  if [[ -n ${VIRTUAL_ENV:-} ]] && declare -F deactivate >/dev/null; then deactivate; fi
  unset LD_LIBRARY_PATH LD_PRELOAD LIBRARY_PATH CPATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH
  unset CMAKE_PREFIX_PATH CMAKE_TOOLCHAIN_FILE CMAKE_LIBRARY_PATH CMAKE_INCLUDE_PATH
  unset PKG_CONFIG_PATH PKG_CONFIG_LIBDIR CFLAGS CXXFLAGS LDFLAGS CPPFLAGS
  unset PYTHONHOME PYTHONPATH PROJ_AUX_DB GDAL_DATA GDAL_DRIVER_PATH
  export HFM_ROOT="$root" CC=/usr/bin/gcc CXX=/usr/bin/g++
  export PROJ_DATA=/usr/share/proj PROJ_LIB=/usr/share/proj PYTHONNOUSERSITE=1
  # Keep user-installed tools such as Codex reachable after Ubuntu tools.
  export PATH="/usr/bin:/bin:$PATH"
  source "$envdir/bin/activate" || return 1
  hash -r
  echo "HyperFresh Maps active in $root"
  echo "Python: $(command -v python) | C++: $CXX | PROJ: $PROJ_DATA"
}
if _hfm_activate_environment; then
  unset -f _hfm_activate_environment
else
  unset -f _hfm_activate_environment
  return 1
fi
