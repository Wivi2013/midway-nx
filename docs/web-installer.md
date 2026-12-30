# The web installer

`installer/`: the page that makes the Switch version from the player's own disc image and title update 1, in the browser. After Gracemeria-NX's.

Rule: the repository, the page and its downloads hold nothing made from the game: no recompiled code, no function copies, no shaders, no icon.
`tools/payload/check_payload.py` stops a payload that breaks it.

## What the page does

1. Checks the disc image (`Default.xex` by its hash) and the update (`Default.xexp` by its hash; its header has media ID 0, so it cannot be matched to a disc by that).
2. Downloads the parts `release.json` names, each checked by its hash: the payload, the toolchain and Pyodide.
3. Builds (`build/pipeline.js`), every step in Web Workers:
   - the code generator (`sdk/tool/web`, this repository's own) writes the game's code, and `tools/post_codegen.py` runs over it in Pyodide, unchanged
   - the game's 167 shaders are read from `Skel_Init.mpak` in the image (`mpak.js`) and go through the steps of `tools/switch_shaders.ps1`: XenosRecomp, the
     changes to its HLSL, XenosRecomp again, SPIRV-Cross, the changes to the GLSL (`build/shader_stage.js`)
   - Clang compiles the game's code, lld links it with the port's prebuilt part, and `nro_build.js` makes the NRO with the icon from the disc
4. Writes the card's files, or a zip: the NRO, its settings and shaders, and the game's files read straight from the image (`core.js`, `cardEntries`).

A finished build is kept in the browser (`cache.js`), so writing a second card does not build again.

## Its parts

- **Payload** (`tools/payload/build_payload.py`): the port without game code as one object file (GCC, link-time optimisation, profile), the sources the game's
  code is compiled with, the libraries, and what the steps read: `activity.json` (which functions run often, by address) and the shard of each function.
- **Toolchain** (`tools/toolchain/`): the generator, clang and lld 19.1.5, XenosRecomp with DXC, SPIRV-Cross and uam in WebAssembly. clang, lld and DXC's parts are
  the same as Gracemeria-NX's; the generator, XenosRecomp and uam are built from this repository.
- **Site** (`tools/payload/stage_pages.py`): one folder with the page and the parts, as it is served.

```bash
RELEASE=ON bash tools/build_switch_pgo.sh clang LOG     # the port with the game's code by Clang
python tools/toolchain/pack_toolchain.py out/toolchain out/payload/midway-toolchain.zip --llvm 19.1.5 --emsdk 7.0.5
python tools/payload/build_payload.py --build-dir app/out/switch-clang --make-port-object --port-object out/payload/port.o \
    --toolchain out/payload/midway-toolchain.zip --out out/payload/midway-payload.zip --profile PROFILE
python tools/payload/check_payload.py out/payload/midway-payload.zip
python tools/payload/reference_build.py --payload out/payload/midway-payload.zip --out out/payload/reference   # the same build with native programs
python tools/payload/stage_pages.py out/payload/midway-payload.zip out/payload/midway-toolchain.zip PYODIDE_FOLDER SITE_FOLDER
```

`PROFILE` is the profile `app/generated` was made with, not the one the port was compiled with.
