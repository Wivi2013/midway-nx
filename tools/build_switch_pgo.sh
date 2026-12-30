# midway-nx: bash tools/build_switch_pgo.sh generate|use|clang LOG : the instrumented or the optimised (LTO + PGO) Switch build, each in
# its own folder (app/out/switch-pgo-<which>). clang (app/out/switch-clang): as the players' browsers build it, the game's code with
# Clang and the shaders beside the NRO; tools/payload takes the port's part from it. GCC's LTO link needs a temporary folder without spaces: this maps a FREE drive
# letter to out/tmp/lto, proves with a marker file that the letter really is that folder, and takes the letter away at the end.
# (2026-12-23: a fixed Y: was a network drive of the user's, and `subst` had failed without stopping anything.)
# `check` as the first argument only maps, proves and unmaps.
cd "$(dirname "$0")/.." || exit 1
case "$1" in generate|use|clang|check) ;; *) echo "usage: $0 generate|use|clang|check LOG"; exit 1;; esac
mkdir -p out/tmp/lto; mark="midway_$$_$RANDOM"; : > "out/tmp/lto/$mark"
export LTO_DIR="$(cygpath -w "$PWD/out/tmp/lto")"
L=$(powershell -NoProfile -Command '$used = [IO.DriveInfo]::GetDrives().Name + (Get-PSDrive -PSProvider FileSystem | % { $_.Name + ":\" }) + (Get-ChildItem HKCU:\Network -EA 0 | % { $_.PSChildName.ToUpper() + ":\" }); foreach ($c in "T","S","R","Q","P","O","N","M") { if ($used -notcontains "${c}:\") { subst "${c}:" $env:LTO_DIR; if ($LASTEXITCODE -eq 0) { $c }; break } }' | tr -d '\r\n')
[ -n "$L" ] || { rm -f "out/tmp/lto/$mark"; echo "no free drive letter, or subst failed"; exit 1; }
trap 'powershell -NoProfile -Command "subst ${L}: /D"' EXIT
powershell -NoProfile -Command "if (-not (Test-Path '${L}:\\$mark')) { exit 1 }" || { echo "${L}: is not out/tmp/lto: stopping"; exit 1; }
rm -f "out/tmp/lto/$mark"; echo "temporary folder: ${L}:\\ = $LTO_DIR"
[ "$1" = check ] && exit 0
export PY="$(cygpath -w "$LOCALAPPDATA/Programs/Python/Python313/python.exe")" JOBS="${JOBS:-10}" IN_PLACE=ON GUARD_FORMS=OFF
export PATH="$PATH:/c/devkitPro/msys2/usr/bin" TMP="${L}:\\" TEMP="${L}:\\" TMPDIR="${L}:\\"
B=app/out/switch-pgo-$1 PGO=$1 MORE=
if [ "$1" = clang ]; then
  B=app/out/switch-clang PGO=use RELEASE=ON MORE="-DBANJO_GAME_CLANG=ON -DBANJO_RENUT_RELEASE_SHADERS=ON"
  mkdir -p app/out/renut_switch_release; "$LOCALAPPDATA/Programs/Python/Python313/python.exe" tools/payload/shader_package.py empty app/out/renut_switch_release/shader_cache_switch.cpp || exit 1
fi
export BUILD_DIR="$(cygpath -w "$PWD/$B")" CMAKE_EXTRA="-DBANJO_PGO=$PGO -DBANJO_SWITCH_LTO=ON -DMIDWAY_RELEASE=${RELEASE:=OFF} $MORE"
# RELEASE=ON leaves the test-only settings out (sdk/include/rex/test_switches.h). A folder configured the other way is configured
# again, and a profile is only good for the kind of build it was trained with.
C="$B/CMakeCache.txt"
if [ -f "$C" ] && ! grep -q "^MIDWAY_RELEASE:BOOL=$RELEASE" "$C"; then
  VS="/c/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake"
  PATH="$VS/CMake/bin:$VS/Ninja:$PATH" cmake.exe "-DMIDWAY_RELEASE=$RELEASE" "$BUILD_DIR" > out/configure_release.log 2>&1 || { tail -5 out/configure_release.log; exit 1; }
  echo "configured with MIDWAY_RELEASE=$RELEASE"
fi
# Ninja does not see that a profile changed: with another one than this folder was built with, every object is made again.
if [ "$PGO" = use ]; then
  now=$(cat pgo-inplace/*.gcda | sha1sum | cut -c1-40)
  if [ -d "$B" ] && [ "$now" != "$(cat "$B/profile.sha1" 2>/dev/null)" ]; then
    echo "the profile is new: $(find "$B" -name '*.obj' -print -delete | wc -l) objects are made again"
  fi
  mkdir -p "$B"; echo "$now" > "$B/profile.sha1"
fi
time cmd //c "tools\\build_switch.bat" > "out/$2.log" 2>&1; r=$?; echo "exit $r"
grep -nE 'error:|FAILED|fatal' "out/$2.log" | head -12 | cut -c1-300; ls -la "$B/"*.nro; exit $r
