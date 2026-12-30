# Building

Everything made from the game stays out of the repository (`.gitignore`): `app/assets`, `app/generated`, `out/`,
`app/out/`, `pgo-inplace/`.

## What you need

- Windows, LLVM clang and the Visual Studio Build Tools with CMake and Ninja (`tools/pc_env.bat` names the paths).
- devkitA64, libnx and deko3d from [devkitPro](https://devkitpro.org).
- Python 3 with `xxhash` (`PY` names the interpreter for the shader and Switch scripts).
- The shader tools, SPIRV-Cross and uam: `bash tools/deko3d_build_tools.sh [SPIRV-Cross source]`, into `out/deko3d_tools`.
- Microsoft's shader compiler, dxc: `dxc_2024_07_31.zip` from
  [its July 2024 release](https://github.com/microsoft/DirectXShaderCompiler/releases/tag/v1.8.2407). Copy `bin/x64` and
  `lib/x64` from the zip into `app/thirdparty/reblue-XenosRecomp/thirdparty/dxc-bin`. It is not in the repository.

## 1. The game

Make `app/assets` hold your extracted game: `default.xex`, `default.xexp` and the data folders. The port runs only with
both; their hashes are in [midway-notes.md](midway-notes.md).

## 2. The PC build

```bat
tools\build_host.bat
set RENUT=ON
tools\build_pc.bat
```

The first makes the code generator (`rexglue.exe`), the second generates the game's code, runs `tools/post_codegen.py`
over it and builds `app/out/pc/renut.exe`. Generating takes about 8 minutes (up to 8 cores; `RENUT_POST_CODEGEN_JOBS=1`: one). It happens again by itself when the
generator, `app/renut_manifest.toml` or `app/renut_config.toml` changes. After a change to a `tools/` step, run
`tools/codegen.ps1` and then `python tools/post_codegen.py` in full, never one step alone on a finished tree.

`python tools/midway_thread_state.py --gen app/generated --check` says whether this port's own patches are in the
generated code.

## 3. The shaders

A PC run writes every shader it meets to `out/renut_shader_dump`. Then:

```bat
powershell -File tools\switch_shaders.ps1
```

This makes the package the Switch build carries. The Switch cannot draw with a shader that is not in it, so run it again
after every PC run that met new ones, then build for the Switch.

## 4. The Switch build

The plain build, `app/out/switch/renut.nro`:

```bat
tools\build_switch.bat
```

The optimised one (link-time optimisation and a profile), `app/out/switch-pgo-use/renut.nro`:

```bash
bash tools/build_switch_pgo.sh generate LOG   # the instrumented NRO: play with it, it writes its counts
python tools/pgo_merge.py --help              # merges the counts into pgo-inplace/
bash tools/build_switch_pgo.sh use LOG        # the optimised NRO
python tools/pgo_profile_check.py app/out/switch-pgo-use
```

- GCC finds a function in the profile by its source file's path: build both NROs at the same path.
- The profile is made from the game running, so it is not in the repository. Without it the optimised build stops or runs
  slower: use the plain one, or train your own.
- The script takes a free drive letter while it links (GCC needs a temporary folder without spaces) and gives it back.

`RELEASE=ON` in front of the script leaves the test-only settings out (`sdk/include/rex/test_switches.h`): their code is gone, not only
switched off. Train and build with the same value. The build players make in their browser: [web-installer.md](web-installer.md).

`tools/build_switch_guard.bat` makes a slow build that checks every fast copy of a game function against the original.

## 5. Running it

- PC: `tools/run_pc.ps1`. Emulator: `tools/run_ryujinx.ps1`.
- The settings the NRO carries are `app/midway_switch_defaults.toml`; the player's file starts as `app/midway_switch.toml`.

## FFmpeg and libmspack (LGPL)

Both are built from their sources in `sdk/thirdparty` by the builds above. To use a changed version, change it there and
build again.
