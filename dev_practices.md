# HyperFresh Maps development on Ubuntu 24.04

## First use after updating the scripts

Keep the scripts and this guide in the repository root beside .gitignore, build/ and .venv-hfm/. Preserve those existing files and directories. Save the new installer under its original name, replacing the older script. Check for browser-added suffixes before copying.

~~~bash
cd ~/repos/HyperFreshMaps
chmod +x install_hyperfresh_phase1.sh
bash ./install_hyperfresh_phase1.sh --check
~~~

Your previous run passed the native and Python checks. Start with this verification. It does not use su, install software or recreate the virtual environment. Expect a successful CTest run, pip check and pytest. The installer uses a temporary CMake build.

## Daily development

Use a dedicated Bash terminal. If the prompt shows (base), run conda deactivate first. Repeat for nested Conda environments. Deactivate any unrelated Python venv. For a disposable session inside an existing terminal, start a child shell after deactivating Conda.

~~~bash
cd ~/repos/HyperFreshMaps
bash --noprofile --norc
~~~

In that child shell run the following commands.

~~~bash
source ./activate_hfm.sh
command -v python g++ cmake projinfo codex
python -V
projinfo EPSG:4326 >/dev/null && echo "PROJ lookup passed"
bash ./install_hyperfresh_phase1.sh --check
codex
~~~

Use source so the current shell and its child processes inherit the settings. The full check is optional for routine sessions. Tell Codex to use .venv-hfm, the Ubuntu C++20 toolchain, and this guide. If a new terminal or agent starts with different settings, source the script again in that Bash session.

When done, quit Codex and run **exit** in the child shell. This restores the parent environment. Alternatively close the dedicated terminal. Python's deactivate alone does not restore all compiler, PROJ and library variables. Avoid adding these project settings to .bashrc.

## Why these settings matter

- Ubuntu's C++ libraries required GLIBCXX_3.4.31 and 3.4.32. The previously selected Miniconda runtime provided only through 3.4.29. The scripts remove inherited library and compiler overrides. Activation prioritizes .venv-hfm/bin, /usr/bin and /bin, keeping the original PATH afterward for user-installed tools such as Codex.
- The reported PROJ search path included a vcpkg build directory. Both PROJ_DATA and the legacy PROJ_LIB point to /usr/share/proj. The installer checks the database and looks up EPSG:4326 and EPSG:3857. Keep pyproj's own packaged database intact.
- The installer runs in its own process and limits PATH to /usr/bin:/bin by default. This deliberately excludes custom tools from discovery. Use --custom-env only for an intentionally configured alternate toolchain. It can reintroduce the original conflicts.
- Keep .venv-hfm/ and build/ ignored. Commit the two scripts and this guide. Avoid reusing a CMake cache created under Conda. Choose a fresh build directory such as build/ubuntu-native when configuring project code.

## Maintenance and troubleshooting

Run these from the repository root as your ordinary user. Choose one command according to the task.

~~~bash
# Preview only
bash ./install_hyperfresh_phase1.sh --dry-run
# Complete only the user setup if native dependencies are present
bash ./install_hyperfresh_phase1.sh --user-only
# Install missing dependencies using Ubuntu sources, excluding separate QGIS sources
bash ./install_hyperfresh_phase1.sh --ubuntu-only
~~~

The last command may request the root password through su when native packages are missing. It preserves repository signature checks. APT simulation stops on proposed upgrades or removals. The separate QGIS signing key issue remains independent. Existing incompatible packages are reported for review.

For unexpected library paths run these checks inside the activated shell.

~~~bash
type -a g++ cmake python projinfo
echo "$PROJ_DATA"
ls -lh /usr/share/proj/proj.db
projinfo --searchpaths
ldd /usr/bin/projinfo | grep -E 'libproj|libstdc'
python -c 'import sys, pyproj; print(sys.executable, pyproj.datadir.get_data_dir())'
~~~

For a failing compiled application inspect its exact binary with ldd and readelf -d to check for embedded RPATH or RUNPATH. Reconfigure in a new directory if paths still reference Miniconda. Do not replace system libraries or delete Conda, LAStools or container data.
