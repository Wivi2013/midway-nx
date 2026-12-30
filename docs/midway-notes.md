# Battlestations: Midway port notes

- Title ID 534307D9, media 44F57A0A, XDK 2.0.4314, plain Direct3D 9 (not link-time optimised), read from the header.
- `Default.xex` sha256: `56279c8fe25f8ff3bcc60828b09ef13287bc730c598e797d292ccca56583d5ce`.
- Title Update #1 is built in: `Default.xexp` sha256 `27c10ea147bb1676cb514f80d80409c60a3c00ef9ab975c4c7eff866f3927bfb`, 0.0.0.1 to 0.0.1.1.
  It replaces nearly the whole program (addresses differ from the disc's), so the port runs only with it.
- Middleware named in the program: Bink, FMOD, Lua 5.0.2.

## Taken from mcla-nx (2026-12-27)

The app without Katamari's movie hook and stage diagnostic, `no_renderer_stubs.cpp`, the clock files that do nothing,
`MmQueryAllocationSize` for addresses inside an allocation, `midway_log_frames_every_s`, `run_pc.ps1`, `build_pc.bat`.
The renderer's general fixes (see below). Not taken yet: `plume_deko3d.cpp` (its CPU boost is still there: remove it before a Switch build).

## Code generation (2026-12-27)

- Complete, 0 unresolved, no warnings. 4 tail-jump targets added in `app/config/renut_funcs.toml`, 52 pointer-only functions in
  `app/overrides.toml` (`tools/pointer_fixpoint.py`, second pass none).
- `built_ptr_scan` 0. `code_pointer_scan` 3 (0x8278B584, 0x8278B594, 0x8278B5A4): import stubs.
- setjmp 0x8256B690, longjmp 0x8256B570 (Lua's errors use them).
- Not done: jump table check, `wide_pointer_scan`, the calling-convention censuses, the three register options (off).

## PC build and first boots (2026-12-27)

- `post_codegen.py` 17 minutes, `tools/build_pc.bat` 20 minutes from nothing. `unhooked_d3d_check`: none.
- First boot stopped after 0.5 s: call to null from 0x823C360C (lr 0x823CBC64). The PC had no sound output, the driver could not
  be registered, and the game calls its XAudio object (0x82845A24, +0x3C) without checking it. Fixed in
  `sdk/src/audio/sdl/sdl_audio_driver.cpp`: with no output, SDL's silent device (`SDL_DUMMYAUDIO`, on for Windows).
- Boot 3 (60 s, muted, emulated GPU, no input): both Eidos logo movies, title screen from 18 s, about 60 frames a second, no crash.
  The four folders it cannot open (`d:\particles`, `d:\effects`) are not in the extracted copy; no effect seen so far.
- `work/scripts/build_and_run.sh NAME SECONDS`, `sheet.py NAME` (one picture of a run's captures).
- Run `menu1` (105 s, `--input_script=20:START,33:A,45:A,57:A,69:A,81:A,93:A`): main menu, US Campaign, mission and difficulty pages, the first
  mission ("Stationed at Pearl") up to the PT boat with its HUD. No crash; picture right by eye. 60 frames a second in the menus, 53.8 in
  the last 10 s (loading included), 20.8 in the 10 s that load the mission. One capture (90 s) is all black, before the mission shows:
  not looked into. Two "BaseHeap::Release failed because address is not a region start" at the first load: not looked into.
- Not tested: steering, shooting, planes, submarines, finishing a mission, saving and loading, the story movies, sound by ear.

## The native renderer at XDK 2.0.4314 (2026-12-27)

The game links plain Direct3D 9 at 0x8239E000-0x823C0000, its four draw functions apart from it (0x8257BF90, 0x8257C490,
0x8257CA78, 0x8257CE60). Functions take the public arguments. No hook table exists for 4314: found against XDK 6995
(mcla-nx) by the state tables, then by order and content, then by content alone (some object files are linked in another
order), then by reading. `work/scripts/move_renderer.py` writes the moved files from the untouched base.

- Game data: render state table 0x827A4228 (100 states: no Buffer2Frames), sampler state table 0x827A46D8, global qword
  0x827A4060, VdGlobalDevice slot 0x820005DC, full viewport 0x82026540, format table 0x82026418, HiZ owner 0x82841330,
  no-large-pages flag 0x828940AC, caps 0x820275B0, GetCurrentThreadId 0x825799B0, XMemFree 0x82579990.
- Device layout against the base's (5632): with 100 render states the tables end at 0x400, so the constants start there (not
  0x480) and every later field is 0x80 lower, to the end: 0x5680 bytes, BehaviorFlags 0x5678. 158 fields measured in the
  code of paired functions agree; the unpaired ones follow the rule.
- `tools/hook_arg_audit.py`: 18 flagged, each read, none needs a wrapper.
- Occlusion queries: object device +0, type +4, fence +20, counter blocks +24, their number +144. `GetData` (0x823B3AD8) is
  answered by the port for type 9: its original waits for counters only the GPU writes.
- Not hooked because they only touch the device's memory or go on to hooked functions: SetClipPlane, SetVertex/PixelShaderConstantF
  and I, the getters, the LockRect / LockBox forms, GetDeviceCaps.
- Not read further: 0x823A3138 and 0x823A31D0 (BlockUntilIdle, then the owner thread), called from 0x8253FA28 / 0x8253FA78.
- Shaders: none in `default.xex`, but all on the disc, compiled: 167 different ones in `mpak/Skel_Init.mpak` (`fshaders/bin/*.shd` with two each, `*.vso`, `*.pso`), the same
  bytes as the 167 captured from runs, so the port's package has every one of them (found 2026-12-29; before that this note said, wrongly, that the game compiles them itself).
  The pack's format and the reader: `installer/mpak.js`. A capture's file name is the XXH3-64 of the shader. The program also links the Direct3D compiler and has the source
  text of Bink's own movie shaders; no run has met those, but not every story movie has been played.
- General fixes taken from mcla-nx: Vulkan by default on the PC, the 16-bit EXPAND texture formats as floats, alpha to
  coverage with a colour exponent bias, the console boost while compiling shaders off.
- The renderer numbers the device's 64-byte chunks: two lower here too (`kChainHeadChunks` 28, first fetch chunk 16).

## First pictures with the native renderer (2026-12-27)

- Run `native1`: no crash, 167 shaders captured (82 pixel, 85 vertex; the containers are version 0x11). The next build translated all
  of them; `native2` skips no draw. Same input as `menu1`; `work/scripts/pair_sheet.py menu1 RUN` puts the captures side by side.
- **Too dark** (up to 22 levels of 255): the game loads a gamma ramp (64 -> 331/1023, 128 -> 590/1023). `banjo_renut_game_gamma` is on by
  default now (present.cpp, the Switch defaults). Title screen against the emulated GPU: mean difference 0.25 (`work/scripts/tone.py`).
- **Water flat as a mirror**: the game draws its waves into a 256x512 8_8_8_8 target (PS F5659428B7991B53), resolves it (0x0A3C1000, tiled)
  and reads that memory as vertex stream 1 of the water grid (VS 18A2A9B91C0090D3, 131072 vertices in tiled order). Renut kept
  the resolve on the host. `midway_renut_stream_resolves` (draw.cpp) now has the GPU write that picture as the vertex stream
  right after the resolve (`stream_resolve_cs`), and the water draws bind that buffer: the same frame's waves, no CPU copy.
  `midway_renut_stream_resolves_gpu` false goes back to the copy through guest memory (a frame or two late).
  `midway_renut_stream_resolves_verify` compares every stream with the texture's own bytes: 1792 streams, 234.9 million words,
  0 different, while driving the boat and turning the camera (run `gpuwaves_move`).
  Render thread 2.48 -> 1.88 ms a frame, GPU 4.03 -> 4.04 (PC, 10 s of the first mission, one run each way).
  If the game's CPU writes that memory itself the draws go back to guest memory; only 16 sampled words are watched.
  The shader's deko3d form gives the same words too: 2048 streams, 268 million words, 0 different (Ryujinx, run `emu2`). On deko3d these draws take the full path, not the fast one.
- The black capture at 90 s is the mission's story text fading in, not a fault.
- `work/scripts/move_renderer.py --write` starts from the base: it would undo the two fixes above (gpu.cmake, backend/video.cpp and video.h hold part of the waves).
- Not tested: everything past the start of the first mission, so more shaders are still to be captured.

## The Switch build (2026-12-27)

`tools/build_switch.bat` makes `app/out/switch/renut.nro` (54.6 MB, 8.5 minutes from nothing, JOBS=10). Runs in Ryujinx (below); not on the console yet.

- Settings: `app/midway_switch_defaults.toml` (fixed, compiled in) and `app/midway_switch.toml` (the player's, written as `midway-nx.toml`),
  from mcla-nx's: 1280x720 in both modes, no SMAA, no forwarder of its own. Not tuned for this game. Katamari's two are gone.
- Clocks: `plume_deko3d.cpp` has no CPU boost during compiles any more, and the two boost keys are false. None of the 988 objects names
  a clkrst, apm, pcv or boost function. Since build 18 libnx's own apm calls are cut at the link too (below).
- From mcla-nx: GPU submissions of more than 0x200 entries go in parts (needed without a firmware, Ryujinx).
- Shaders: `tools/switch_shaders.ps1` (PY = Python 3.13; 17 s): 167, 0 failed. Again after every PC run that captured new ones and the
  PC build after it: the Switch cannot draw with a shader that is not in the package.
- Tools: SPIRV-Cross and uam in `out/deko3d_tools`, copied from mcla-nx (the same uam source).
- Checks: `fixed_ctx_check` 0 of 23,613 functions, `deko3d_temp_audit` 0 of 167, `arm_forms_check` all claims hold.
- No icon (libnx's default): the game's own is its art. No Opus, no FFmpeg with nvtegra.
- Ryujinx: `tools/run_ryujinx.ps1` with a data folder of its own, `out/ryu-data/midway-nx` (sound off, handheld). It needs the owner's
  `prod.keys` in its `system` folder, put there by the owner. `game` on its SD will be a LINK to `../game`: remove the link before
  deleting that folder. `work/scripts/emu_toml.py`, then `emu.sh NAME SECONDS SHOT_AT`.

### Ryujinx (2026-12-27)

- `emu1` (150 s): logos, title, menus, up to the difficulty page, about 60 frames a second. Title screen against the PC: mean difference
  0.01-0.16 of 255. `emu2` (200 s, `--midway_renut_stream_resolves_verify`): the first mission, driving the PT boat about 50 s and turning the
  camera; picture right by eye. No crash in either; the same two "BaseHeap::Release failed" and missing folders as on the PC.
- In the mission the emulator showed 33-44 frames a second and the render thread 22-30 ms a frame, with the wave check on (it compares
  131,072 words a frame on the CPU). Emulator figures are not measurements: the console decides.
- Input that reaches the mission: `40:START,58:A,66:A,74:A,82:A,90:A,110:A,120:A` (then `130:LSUP@60` drives).

### The garbage at the top of the sky (2026-12-27)

- Looking straight up showed a star of coloured noise (native renderer, PC and Ryujinx; not the emulated one). The sky (4096x1024, 8_8_8_8, 13 levels)
  is flagged stacked with ONE slice, and `StoredSlices` (render/texture_layout.cpp) padded stacks to 4: every level after the first mip was read
  from the wrong place. In the game's own bytes the levels follow unpadded (each against the one before it halved: 0.15 of 255; padded: 33-108).
  A stack of one now stores one. Stacks of 2 or more keep the padding: not seen in this game, not checked.
- `banjo_renut_diag_draw_log_s` now also prints each sampled texture's six fetch words.

## Speed: fast copies, LTO and PGO (2026-12-27)

- The game's main thread is the limit: 93-97 % of a core in Ryujinx, about 9 ms of work a frame on a Ryzen 5700X. Flat profile, no single hot function.
  `work/scripts/pcprof.py CSV THREAD_INDEX` lists a thread's functions from `logs/perfil_pc.csv` (`--nfsmw_perfil_pc_desde_s=97 --nfsmw_perfil_pc_duracion_s=45`).
  About 18 % of its time on the PC is the port's own wait before the controller is read, not the game's work.
- `localized_bulk.txt`: 517 copies. `hand.txt` / `localized.txt`: memcpy (82561A30) and memset (82563450), found by the base's natives finder (not in this tree any more).
- PC guard, first mission: 52.8 million calls compared, 517 of 517 copies on, memcpy and memset 0 differences. Five were taken out because they
  differed in the first check (their addresses are in the list's header); why was not looked into.
- **The NRO to use is `app/out/switch-pgo-use/renut.nro`.** `app/out/switch` is the plain build from before the sky fix.
  Order: `build_switch_pgo.sh generate LOG`, train in Ryujinx (`BUILD=switch-pgo-generate`), move the old `pgo-inplace/*.gcda` away,
  `pgo_merge.py`, `build_switch_pgo.sh use LOG`. Nothing that moves lines in the sources may change between the first and the last.
- Build time: `BANJO_SWITCH_LTO_JOBS` 12 (was 4; 16 threads, 32 GB), JOBS=14: the optimised build took 5 min 40 s. The codegen is about 19 minutes on one core;
  `renut_cycle.sh` ran it twice until today.
- Ryujinx: the test emulator's sound must be a real output (`SDL3`, volume 0, and `audio_mute = true`). With `Dummy` the audio thread spun all the time
  (65-75 % of a core) and the mission ran at 35-43.
- Measured in Ryujinx, first mission, one run each, game seconds 127-177 on the same route: the first LTO + PGO build without copies (`emu5`) 58, 40, 58, 48, 33;
  with the copies (`emu7`) 60, 57, 50, 60, 60. A longer sail with the camera swinging (`emu8`, 130 s after the mission's start): 12 of 13 ten-second windows
  at 59-60, one at 53.8; slowest 1 % of frames 21-28 ms. The mission's first ten seconds still hitch (up to 1.8 s) and the story text runs at 15: both on every build.
  Not a measurement of the console: Ryujinx runs on the PC's own processor and graphics card.

## Quick settings menu (2026-12-27, from Gracemeria-NX)

- L and + open it, + closes it. Pages General, Graphics, Menu, Achievements. Five styles of this game's own (the Ace Combat ones are gone): Radar (default since 2026-12-30), Bridge,
  Chart, FlightDeck, Periscope. Radar is an amber 1940s plan position indicator, 8 turns a minute, echoes fade by exp(-1.9 turns): `CurrentStyle`, `DrawStyleDecor` and the selection in `DrawSettingsRows`. The chart's paper is never under 90 % solid.
  `app/src/game_menu.cpp/.h`, `game_menu_text.h`, `renut_engine/Fps.h`, fonts: Saira Condensed in `app/thirdparty/menu_fonts` (SIL OFL), Cousine and Karla from Dear ImGui's folder.
- Rows taken out, as there: four-core mode (now always on: `threading_switch.cpp`), Joy-Con sideways and its stick, right-stick throttle, frame
  generation, MAKO scaler, menu colour and font, and the player control pages (`[input_pN]` in the settings file still works).
- One value for handheld and TV: resolution, dynamic resolution, anti-aliasing, MSAA. The TV key follows the handheld one, also at start.
- Rumble strength 25 % by default (the game's own rumble was sent whole before), with a pulse on the controller when it is changed. FPS counter off by default, changes at once.
- Different from Gracemeria on purpose: the frame cap is for the whole game and starts at "Game" (there it is 30 in flight, 60 in menus, 30 in cutscenes, through
  that game's own functions); no game region row; no CPU/GPU clock requests (this port never touches the clocks); no analog triggers.
- The PC build does not show this menu in its window. Test in Ryujinx: `menu_diag_open_at_s`, `menu_diag_keys`, `work/scripts/emu_shots.sh`.
- The periscope's destroyer is Wivi2013's own line art (`work/art/destroyer.webp`), cut at the waterline: `work/scripts/ship_art.py` writes `app/src/game_menu_ship.h`.

## The first console run (2026-12-27): speed and dark water

- Console, handheld, first build: 14-27 frames a second in the missions. The GPU is the limit: 31-60 ms a frame (33.3 is the budget for 30), the render
  thread 2-12 ms. In the heaviest seconds (1500-1900 draws a frame) the GPU is below the frame's time and the processor limits too.
- Changed: MSAA off by default (was 4x), frame cap 30 (the original's), dynamic resolution on, 540-720 lines, 30 ms of GPU. All three are in the menu.
- Shadow atlas (`midway_shadow_atlas`): the game draws four 1536x1536 shadow maps a frame into one target and copies each into a quarter of a
  3072x3072 texture. Now each is drawn in its quarter at once, no copies. The order is learnt from three identical frames; a frame that differs makes the
  copies after all and learns again. deko3d only: test in Ryujinx. Log: `[midway] shadow atlas:`.
- Dark water: seen in the attack part of the first mission, in the console video only. NOT reproduced: the PC (60, 20 and 15 frames a second, boat moving,
  camera swinging) and Ryujinx show none. What the video shows fits the game's own shadow test: dark areas end at the borders of the shadow
  distances and in straight lines. `map > z` is false for an empty texel (1.0) when the water is past the map's far end (z = 1), which draws it as shaded.
  `tools/midway_shadow_far.py` keeps z just under 1 in the 20 shaders that read the shadow maps. The console decides whether this was the cause.
- `work/scripts/m1.sh`, `emu_m1.sh`: the first mission with steering on the PC and in Ryujinx.
- Checked in Ryujinx with the new optimised NRO (profile recorded again, `out/pgo_train3`): `fin1`, first mission, 30.0 in every ten seconds after its first ten (23);
  `low1`, second mission, 540 lines asked, the atlas broken on purpose every 997 maps: shadows right each time it went back. Nothing here is measured on the console yet.
- `out/console/midway-nx` also gets the emulator's `deko3d_shaders.bin`, `.idx` and `pipeline_list.bin` (first two missions), for fewer compiles at a mission's start.
- Menu hotkey on the console: an older `midway-nx.toml` without `input_menu_combo` fell back to A+B+X+Y+L+R (confirmed on the console). L+PLUS is now the default in
  `midway_switch_defaults.toml` and in `switch_input_driver.cpp`. An old settings file also keeps `msaa_level = 4`. Pressing L and + in Ryujinx by posted
  window messages (`work/scripts/ryukeys.ps1`) does not reach the emulator: that press is not tested.

## The second console run (2026-12-27): still slow, still dark water

- The card kept its old `midway-nx.toml` (MSAA 4x / 2x). In the attack 13.8-21 frames a second; the game's main thread is about 98 % busy (50-72 ms a frame), the
  render thread mostly idle: the processor is the limit there, the GPU second (35-42 ms at 2x MSAA).
- Main thread in the attack: rendering 56 % (submission 23, the four shadow gathers 21, scenery set-up `sub_8219E4E0` with sky, water and reflection 8), simulation 17.
- `midway_shadow_alternate` (OFF): shadow maps left out every second frame. The farthest alone saves nothing measurable in Ryujinx. Leaving out maps 1 and 2 as well made moving ships blink
  (tested against their own shadow of the frame before); measured with 48 consecutive frames (`banjo_video_s`), odd against even.
  `midway_particle_steps`: the particles' time step is at least 1/30 s.
- The 10 s report costs the game thread 214 ms: `renut_report_pacing_only = true` in the test settings.
- Dark water: straight-edged wedge that opens and closes as the camera turns, in shadow maps 1 and 2 at once. Not seen on the PC nor in Ryujinx, also
  not with the attack's sun and full turns. Checked and good: matrices, casters, receiver depth, map borders, clipping state. One odd thing found: the game draws a small
  mesh whose place is NaN (2700 indices) into every shadow map. The PC drops it; a GPU that does not would write clamp(NaN) = 0, the nearest depth.
  `tools/midway_nan_position.py` moves such vertices outside the view in all 85 vertex shaders. NOT proven to be the cause: only the console can tell.
- `midway_report` (off by default): L and - save the picture, the shadow maps and the picture again to `reports/`. In Ryujinx: a file `reports/report.go`.
- `work/scripts/emu_attack.sh`: the whole first mission in Ryujinx with the autopilot. The Switch's `std::thread` has no `detach` (it aborts).
- Final build of the second round (profile through the attack, `out/pgo_train4`): `final1`, whole first mission in Ryujinx to the attack, no crash; attack 28.5-30 frames a second
  with the main thread at 82-87 % of a PC core, so the console is likely still under 30 there. Not measured on the console. The L and - press itself is not tested, only the file trigger.

## The third console run (2026-12-28) and the draw worker

The run: 30 frames a second in calm water, 18-25 in the worst of the attack. The game's main thread filled 94-99 % of its core; all the
others together about half a core. The GPU took 28-36 ms a frame in the same moments, so it is close behind as the next limit.

Where the main thread's time went in the attack: the lists of the four shadow maps 21 %, of the reflection and the view 8 %, drawing all the
lists 23 %, the simulation 29 %.

`midway_draw_worker` (app/src/cpu/midway_draw_worker.cpp, on): a pass is drawn on another core as soon as its list is complete, while the
main thread makes the next lists; `sub_8253CE58` waits for it. The draws and their order are the same.

What the two sides share was measured with a recorder of every guest load and store of the main thread (`RENUT_RACE_CENSUS`,
app/src/cpu/race_census.cpp; `work/scripts/build_race.sh`, `race_attack.sh`, `race_pairs.py`; `RACE_STREAM=1` for "pass i's drawing against the
listing of the passes after it"). 14,000 mission frames: one kind of reference count (`sub_824BE988`), matrices made on first use, the
cameras' flags, nothing else. Drawing during the simulation instead would NOT be safe: the simulation rewrites the objects' matrices.
Measured in the first mission only: another mission may share more. `midway_draw_worker = false` is the game's own way, to compare.

A function that gets a hook must be known to the code generator's last steps (tools/direct_calls.py, tools/localize_native.py): the calls to a
function without one go past the hook. So a new hook of a function nobody hooked before needs a full `renut_cycle.sh`.

The dark water: the console's report picture shows a black triangle in shadow maps 1-3, its tip at the map's centre. The Switch's GPU draws a
triangle with a corner that is no number, the shadow casters write depth 0 (nearest) for it, and all water under it is dark.
tools/midway_nan_position.py leaves such triangles out.

Checked (build `build_nx_use10`, shaders with the triangle fix; the previous console build is kept in out/console_old/final1): the first mission in Ryujinx to
the second part of the attack, 11 minutes, no crash. In the attack a frame's drawing is 5-11 ms on the worker and the main thread waits 1.4-5.7 ms of
that (0 waits at a lock); the main thread's load is 62-77 % of a PC core there, 82-87 % before (it counts the frame limiter's spinning, and routes
differ). At the docks after it 85 %, with little drawing: the simulation. 48 consecutive frames in the attack: no flicker. NOT measured on the
console; the triangle never appears in Ryujinx, so its fix is not proven either. The old training data (`pgo_train4`) was used.
Next, if the main thread is still the limit: the four shadow maps' lists (21 %) beside the view's. What those share must be measured first.

## The fourth console run (2026-12-28, build `build_nx_use10`): the water is right, the GPU got slower

The dark water is gone: the triangle fix was the right cause. But the same first mission, at the same places, against the run three hours before:
calm start 26-30 ms a frame on the GPU at 648-720 lines before, 34-42 ms at 540 lines after; after the first film 16-20 ms at 720 before, 28-32 ms after.
The game thread waited for the GPU 0.7-0.9 s of every second. Fewer lines did not help: the cost did not depend on the picture's size.
Two things changed in that build: the triangle fix and the draw worker (same draws, same order, 4 submissions a frame). The fix's first form put a `discard` in every shadow
pixel shader: compiled for the state the game uses, 8C44C5BA and DE678214 had none before (SPH word 0 E1A0070F, 128 bytes; with it FDC00701, 192 bytes), and it added a
test to all 85 vertex shaders. I took that for the cause: WRONG, the next run without it was just as slow (fifth run, below).

New form (tools/midway_nan_position.py): only the 5 casters' vertex shaders have the test, and a bad corner goes to (0, 0, 0, -1e30), so clipping leaves nothing of its triangle;
a NaN depth is written as 1 (farthest) with `1 - clamp(1 - x)`. The pixel shaders have the flags and size they had before the first form.

Shadow depth cannot come from the rasterizer: the maps are perspective ones (w up to 1e5), the depth written is linear, and many casters lie before 0 and are clamped
(`out/tmp/console4/zd.cpp` over the recorded casters).

The four shadow lists on several cores: the recorder's map/map pairs show about 50 pairs of functions that share list pools, scene nodes, culling state and per-object
matrices between the maps. Much more than the drawing did; not started.

Build `build_nx_use11` (console folder; the one before is in out/console_old/final2). Checked in Ryujinx: with a corner in 389 broken on purpose in every shadow caster
(shader package on the card, `out/tmp/console4/p_fix`), no stray triangle in the shadow maps; two runs of the first mission through the attack, no crash. The emulator's frame rates of
that day are no measure: another program was using the PC. `out/console/midway-nx-measure.toml` switches on the GPU profile by shader and the main thread's sampler
(program for the addresses: out/tmp/console4/use11.elf).

## The fifth console run (2026-12-28, build `build_nx_use11`): the water is one draw of 17-22 ms

As slow as build 10, so the shadow shaders' `discard` was not the cause. The draw worker is not either: the emulator counts the same draws in each pass with it on, off and
in build 7. Why build 7's run showed 8-14 ms less is not explained (it had no profile by shader).

The measuring run's GPU profile, ms a frame: calm 27-38, attack 39-48. The water alone (VS 18A2A9B91C0090D3, PS 04F9842B59F3D74F, ONE draw) 11.5-18 calm, 18-22 attack.
Smoke (PS 79E8F233FB5ED8AE, 3-5 draws, plain blending over most of the screen) 0.5-1 calm, 6-12 attack. All four shadow maps 2-4, reflection 3-4, resolves 2, HUD and present 0.8.

The water is a grid laid over the screen (`work/scripts/water_grid.py` on a dump of the draw): 256 columns, 512 rows, 260610 triangles, 86 % of them on screen. Columns
5-6 pixels apart at 1280x720, rows 0.7-1. Triangles thinner than a pixel are still shaded in 2x2 blocks: that is why fewer lines did not help.

- `midway_water_rows` (draw.cpp, `water_grid`): every Nth row from the game's own points. PC GPU, same scene (`midway_water_rows_cycle`): 0.705 ms all rows, 0.48 every 2nd,
  0.395 every 3rd, 0.367 every 4th. Every 2nd looks as before; from every 3rd the small waves grow together at 720 lines. So 0 (default) = every 2nd, every 3rd at 620 lines or fewer.
- `tools/midway_water_gather.py` (Switch shaders): the four shadow samples of the water are one textureGather.

Build `build_nx_use12` (console folder; build 11 is in out/console_old/final3). Ryujinx: two runs of the first mission, no crash, the pictures as before. The second ran aground before
the attack, so the attack was not played. The atlas step in the water's shader file is 1/3072, as the one read needs (the log's `psconst` shows the game's registers, without the
shader's own constants). `out/console/midway-nx-measure.toml` now has `midway_water_rows_cycle`. Addresses: out/tmp/console5/use12.elf.

Next for the attack: the smoke (6-12 ms: drawn at half size, or less overdraw), and the main thread (83-90 % of its core at 17 frames a second, no function above 4.2 %:
only whole jobs moved to other cores will help, the shadow lists first).

## The sixth console run (2026-12-28, build `build_nx_use12`): the smoke at the end of the first mission

Calm water holds 30. The attack 25-29, the last part in the smoke 19-20: there the GPU takes 39-42 ms a frame AND the main thread 44-47 ms (plus 2.4-5 ms waiting for the draw
worker). Both have to come down for 30.

The smoke on the GPU (PS 79E8F233FB5ED8AE): 2-8 draws one after another, many layers over most of the screen, premultiplied (ONE / INVSRCALPHA), depth test without write; the shader
fades itself out in front of nearer things by the scene's depth.
- `midway_smoke_lines` (render/midway_smoke.cpp, draw.cpp `namespace midway_smoke`): those draws go to a target of 360 lines (288 while the 3D image has 620 or fewer) without a depth
  test, and one pass lays it over the scene before the next other draw, clear or resolve (shaders/host/midway_smoke_ps.hlsl: at an edge in depth only the smoke texels of the
  pixel's own depth count, so no halo). PC GPU in the attack: 0.7-0.9 ms as the game, 0.2-0.4 + 0.05-0.1 ms small. `midway_smoke_cycle` compares them in a measuring run.
- The fast path (FastDrawLocked) takes a change of shader by itself with the Switch's settings: it drew the smoke past the redirect until the shader was put on its list of special ones.
  The log says "smoke: drawn at N lines" once when it works.

The main thread in that part (PC sampler):
- `midway_tangent_memo` (midway_particles.cpp): sub_825625C0 is tan(); every effect asks it twice a frame for its distance test (sub_824A38E0), always the same two arguments (half the field
  of view, a constant). About 10 % of the PC's main thread there, less on the console (its samples of build 11: 1-3 %). The last 8 answers are kept: 6.6 million compared, 0 different.
- `midway_particle_one_step`: under 30 frames a second an effect had two 1/30 s steps in some frames; now one of the whole time due.

Build `build_nx_use13` (console folder; build 12 is in out/console_old/final4; addresses: out/tmp/console6/use13.elf). Ryujinx: the first mission through the whole attack to the
periscope film, no crash, the smoke at 360 lines (the emulator is fast enough for 720, so 288 was only seen on the PC). Nothing of it is measured on the console yet.

Next for the main thread: sub_822DFC18 steps every effect of the mission in one loop (sub_822DF838 each), 11 % of the main thread in the attack on the PC: a whole job
for another core, if what it shares with the rest is measured first (race_census.cpp). Then the four shadow lists.

## The seventh console run (2026-12-28, build `build_nx_use13`): the game's main thread

Calm 30. The attack 23-29 (main thread 28-39 ms a frame), the last part in the smoke 18-21: main thread 45-50 ms, 89-96 % of a core, waiting 1-4.6 ms for the draw worker. The main
thread is allowed on all three cores already, but one thread runs on one core at a time: only whole jobs given to other threads help.

The effects (smoke, fire, spray, tracers) on several cores: `app/src/cpu/midway_effects.cpp`, setting `midway_effect_helpers` (default 2, 0 = as the game).
- Updates (sub_822DFC18): the game's loop runs, an effect's update (sub_824A3F98) is noted, then the game thread and the helpers share the noted ones. First updates run at once
  (they allocate). "Is it over" (sub_824A3EC8) is asked before the frame's update instead of after: a finished effect goes one frame later.
- Distances (sub_8249FA60 asks sub_824A38E0): worked out ahead by all, the loop is handed the answers.
- What effects share was recorded with `RACE_EFFECTS=1` (race_census.cpp): the random generator (0x82891068), the "current effect" word (0x8288FD44) and three counts of living
  particles (0x82890D84, 0x82890D88, 0x8288FD50). A helper has its own generator and word: `tools/midway_thread_state.py`, last step of post_codegen.py, puts their offsets
  behind thread variables (midway_crew.h). It has to change the generator's inlined copies (`inl_sub_`) too: 8249EED0 and 8249EEE8 add to the current effect's totals; it stops
  if a fixed one is left. The counts are the helper's own too and
  added to the game's after each round (nothing reads them, but the PC's self-check took a count stepped by another thread for a fault of a fast copy, and switched that off).
- The number of effects is the game's: about 90 in the calm, 1200-3000 in the attack at 60 frames, with helpers or without.
- Not shared out: the particles' vertices (sub_8249EF00: all append to one buffer) and the shadow lists (sub_8253D398).

What these jobs cost on the console's main thread (samples of build 11's measuring run, last part, 42.6 ms a frame): updates 4.3 ms, distances 2.2, vertices 1.9, the shadow and view
lists 5.9 or more. So the effects' split can give back about 4 ms of it at best; the lists are the next and larger job.

Checks of the split. PC: the attack and its last part, no crash, 0 calls asked out of order, the self-check 280,000 calls without a difference; pictures as before. Ryujinx (e14b): the
whole attack to the periscope film, no crash, smoke at 360 lines (the first run, e14, ran into a pier before the attack: a new NRO's first start is slow and the timed steering misses).
Build `build_nx_use14` (console folder; build 13 is in out/console_old/final5; addresses: out/tmp/console7/use14.elf). Nothing of it is measured on the console yet: the log's line
"[midway] effects: 300 frames ..." gives the ms of both jobs a frame. To compare, `midway_effect_helpers = 0`.

## The eighth console run (2026-12-28, build `build_nx_use14`): the units and the physics

Calm 30, the attack 26-30, the last part in the smoke 22.9-29.4: main thread 28-39.5 ms a frame, 2-4 ms of it waiting for the draw worker. All cores together 146-180 % of 400.
The main thread's ms in the last part (samples): the units' own turns 7.7, the physics 7.0 (a fixed step of 0.05 s: slow frames make more steps), the lists 11.4 (shadow maps
6.4), sound 3.0, effects now 2.

Build 15 spreads the simulation (`app/src/cpu/midway_units.cpp`, crew in midway_effects.cpp, midway_crew.h):
- sub_822E5A68, the physics: the planes' and ships' bodies of a step are shared out, and so is showing them between two steps. `midway_share_physics`.
- sub_8232ED80, the units' turns: a job is a ship with all that stands on it (one tree of matrices, one store of ammunition), a shell, or all the planes (they keep each other's
  distance, in pair records two planes write); a plane's gunners are a job of their own after the planes'. `midway_share_units`.
- What turns share otherwise (`RACE_UNITS=1`, race_census.cpp; `work/scripts/race_calls.py`, `race_group.py`): others' matrices, only read, made before the round; and rare actions: a
  hit, a shot, a new effect, a unit's end, who aims at whom. Those functions stand in `tools/midway_shared_functions.txt`; `tools/midway_thread_state.py` puts a lock at their start
  (midway::UnitsGuard, nothing but a test while no turns are shared). The line test against a ship's shape works in fixed memory (0x827D22E0): each helper has its own.
- The frame's sound update runs while the main thread waits for the draw worker (`midway_sound_in_wait`).
- A third helper prefers core 3, where the process has it (that core was 55 % idle on the console, and the game's threads did not use it).
- The log, every 300 frames: "[midway] units, a frame: ..." with the jobs' time on all cores, the longest job and the waits at the lock. `midway_unit_times = true` adds who holds it.
- Found with the recorder (runs guard2, guard3) and closed: the script engine (0x8247F000-0x82485000: a job that enters it keeps the lock until it ends, UnitsHold), a formation's
  turn (82287E50: goes through its list of ships while a sunk one is taken out), a gun's list of targets (821FB478, 821FCAE8). 821FCAE8 took the lock 330 times a frame for lists that
  are empty: it now returns at once (midway::NoEntries), which also saves the game a block of its heap taken and given back each time.
- Left as they are, on purpose: a gun's reset of its ship's timer, a plane's gunners after the planes (the recorder does not know that order), fixed scratch the recorder sees because it
  runs all turns on one thread. A second random generator lies behind the first (+2504): each helper has both.
- `ninja -d explain` (in renut_cycle.sh and build_race.sh) showed why every PC build generated the game's code again: each build folder remembers the time of codegen.build.stamp, and the
  other folder's build changed it. The scripts give it the generator's time first: 3 minutes instead of 25.

THE PC BUILD CANNOT TIME THIS: its self-checks step global counters at every call (g_rex_r1_checked, g_rex_lr_write_checked), which the threads then fight over: a turn takes 2.5 to 8
times as long shared. Ryujinx can: in the attack 16.7 ms of turns were done in 6.4 ms.

Still on the main thread alone: the four shadow maps' lists and the view's. What the shadow maps share is known (`RACE_LISTS=2`): the matrices made when first asked, the particles'
vertices (sub_8249EF00: one buffer), the record array at 0x82890000+10460 and the current pass.

The base's update of 2026-12-29 (4ed568fb; copy to read in work/base-latest) is NOT in this port. Its claims (no render thread, "about 40 % less CPU" in their game) are not measured here.

Build `build_nx_use15` (console folder; build 14 is in out/console_old/final6; addresses: out/tmp/console8/use15.elf). PC: the attack without a crash or a difference (share3, locks2).
Ryujinx (e15b): 640 s, the attack, the periscope film and the mini-sub; in the attack 9.1 ms of turns done in 3.8. Ryujinx has no core 3 for the game, so the third helper has only run
on the PC. NOT measured on the console. To compare there: `midway_share_units = false`, `midway_share_physics = false`, `midway_effect_helpers = 2` (no thread on core 3).
Next: the shadow maps' lists (up to 3 ms), then hand-written versions of what the console's samples show on top, then single pieces of the base's update, each kept only if it measures better.

## The ninth console run (2026-12-29, build `build_nx_use15`): the shared units

Logs in out/tmp/console9 (`tab.py`: ten-second table; `load.py`: main thread's ms against the number of effects). The user: runs a lot better. No crash in about 6 minutes.
- Calm 30. The attack 27.3-29.7 fps, the smoke 24.6-28.8, the last 20 s 22.4 and 20.8 (main thread 35-41 ms). Build 13: attack 23-28, smoke 18-25.
- At about 400 effects the main thread takes 26-30 ms (build 14: 29-34), at 500-580 27-28 except in the last 20 s (build 14: 33-39). All cores 199-232 % (build 14: 142-180). Core 3 idle 41 %, was 55.
- Build 14's run is NOT a fair comparison for the GPU: its GPU times were about a third lower, menus included; builds 11-13 and 15 agree with each other. Clock state is not in the log
  (clkrst not used). The user (2026-12-29): these lower clocks are the ones they chose as the BASE. Judge every build at them; build 14 ran at higher ones.
- Units: turns 5.1 ms on the wall for 15.4 ms on all cores, of which 7.3 ms is waiting for the units' lock: about half. Physics 4.7 ms (was 7.0).
- A hitch of 80-120 ms exactly every 3.0 s in the attack (game thread, no waits in it): not explained yet. The 99th percentile there is 65-113 ms, build 14's 53-76.
Next, in this order: who holds the lock (`midway_unit_times = true`), the 3 s hitch, the shadow lists, then hand-written functions.

## Build 16 (2026-12-29): the three-second hitch and the units' lock

**The hitch is the music.** Every 3 s the mission's think (820FC3F0 -> 82340F58 -> 82340C40 -> 822F00C8 -> Lua) runs `luaCheckMusic`, which wants the nearest enemy to choose between the calm and the
action music. The scripts' `luaSortByDistance` (scripts/global/commandhelpers.lua) puts the whole list in order for that: for each place it looks at every unit left, N * N / 2 distances, each two calls of
`GetPosition` (sub_82300820), each a new table that grows three times. Two changes, both in app/src/cpu/midway_frame_cuts.cpp, both under `midway_fast_scripts` (default on):
- Asked for the nearest only, the search stops after its first round: the first round IS the nearest and the same one (last of equals), so the answer does not change. `ScriptLoaded` (from sub_8248E810, the
  loader) puts the words into the script's text before it is compiled, in the room of a comment in that function: same size. A script it does not know is left alone, with a warning in the log.
- `GetPosition` in C++: the table is made with its four places at once and nothing is asked twice. r3 is the lua_State itself, NOT an object that holds it.
`midway_diag_scripts` (PC): writes every script the game loads to logs/scripts (plain text; game data, never into git) and answers each GetPosition both ways, logging DIFFERENCE and the ms of each.

**The lock** (PC, held per frame): 0.16 -> 0.04 ms. The list insertion of 8226DBA0 is locked alone, not the function; 82287E50 (formations) are jobs of their own that run before all others, without the lock;
82282A30 (engine sounds) is in C++ (`EngineSound`), its search runs after the round; 822DF2F0 asks without it when there is nothing. A waiting thread now sleeps 20 us after two yields: the helpers' priority is
above the game thread's, so their yields never let it finish what it held.

Checked: PC run `hitch4` (470 s, attack on from before 400 s, 0 DIFFERENCE, no crash): the script is gone from the 3 s frames (was +6 ms on the PC). GetPosition both ways: 64 calls compared, all in the CALM part, 0 wrong,
0.12 -> 0.02 ms for 12 calls. Ryujinx run `e16` against `e15b`, attack: waiting for the lock 1.0-2.5 -> 0.1-1.2 ms on all cores, turns on all cores 6-8.4 -> 5.2-7.1 ms, turns on the wall about the same (3.0-3.7).
Both runs still show 50-65 ms at the 99th percentile there: they save a picture every second. NOT measured on the console. Console folder: build 16 (`build_nx_use16`), symbols out/tmp/console9/use16.elf, build 15 in out/console_old/final7.
To compare: `midway_fast_scripts = false`.

## The tenth console run (2026-12-29, build `build_nx_use16`): the hitch is gone
- The user: "the stutter is gone". About 7.5 min, no crash. Longest frame in the attack 53-70 ms (build 15: 80-120), 99th percentile 42-57 ms. Attack 27.8-29.9 fps, its last stretch 21-28.
- In that last stretch the GPU takes 30-38 ms as well: work on the processor alone does not hold 30 there.
- Waiting for the units' lock 0.05-0.9 ms in the attack, up to 2.8 at the end; turns 3.1-5.4 ms on the wall for 6.8-14.4 on all cores. Processor 205-229 % of 400. (No samples in this run.)

## Build 17 (2026-12-29): hand-written functions
Chosen from the only console run with samples (build 11, the last five blocks, 42.6 ms a frame): what each view draws took 7-8 ms of the game thread, spread over some fifteen tiny functions.
- **`app/src/cpu/midway_lists.cpp`** (`midway_fast_lists`): the walk over the scene for each view (sub_824CBEE8; ten lists a frame) with everything under it for the three common kinds of object (methods +32:
  824D1DA0 model, 824D9168 group, 824C61A0 node). Other kinds go to the game's own functions. Objects are fetched ahead; a mesh's depth takes one column of the matrix product. Put in by `FAST` of tools/midway_thread_state.py.
- **`midway_particles.cpp`** (`midway_fast_particles`): one particle's movement and squares (sub_824A8C78), and fmod(x, 1) (sub_82562438), which the game divides bit by bit.
Two traps: on Windows guest addresses from 0xE0000000 lie 4 KB further (`rex::memory::GuestPtr`), and whoever writes vertices by hand must mark the pages (`MarkStoreCardsAt`), or the renderer keeps its old copy.
Bytes 20-31 of a particle's vertex are unused: the game leaves there what its stack held. A copied note (sub_8254D218) does not carry its last word.
Checks (PC): `midway_diag_lists` finds every list without writing, then by the game or by the writing C++ at random, and compares every note; `midway_diag_particles` makes every particle both ways.
**Trap three, found by measuring:** the first version was 10-20 % SLOWER than the recompiled code. `rex::runtime::ResolveIndirectFunction` takes a lock and searches a map; it was asked once an object and once a particle.
`app/src/cpu/midway_call.h` keeps the answers without a lock; the units' turns (midway_units.cpp), which asked it from several cores at once, use it too.
Measured with `midway_time_lists` (the game's code and the C++ in turn, a hundred lists each, in ONE run; two runs differ by more than the gain). Ryujinx run `e17u`, attack, us a list, about ten lists a frame:
the game's code 750-880, lists in C++ 730-880, particles in C++ 680-770, both 640-760: 10-15 %, some 1 ms a frame on the PC's processor. Run `e17t` is the slow version. NOT measured on the console.
Console folder: build 17 (`build_nx_use17`), symbols out/tmp/console10/use17.elf, build 16 in out/console_old/final8. `out/console/midway-nx-measure.toml` now measures the game thread (`midway_time_lists`, stack samples);
its older form for the GPU (water rows, smoke) is in final8. To compare: `midway_fast_lists = false`, `midway_fast_particles = false`.
Checked on the final code (PC run `lists6`, 470 s, attack included): lists: 211828 with 19736326 meshes, 0 wrong (83417 meshes below other kinds left out); particles: 28700000, 3144911 with two squares, 7094399 not seen, 0 wrong. (The one DIFFERENCE line of sub_824AF370 is the copies' self-check seeing a register nobody reads.)

## The source cleaned (2026-12-29), build 18
The user: remove what is not used, and everything that touches clkrst and APM. Everything as it was: `out/source_before_cleanup.tar`.
- Clocks: the clock files, the boost keys and the clock columns of the performance report are gone. libnx's `appletInitialize` opened an APM session by itself:
  `--wrap` (sdk/cmake/rexglue_switch.cmake) sends `apmInitialize`, `apmExit` and `apmSetPerformanceConfiguration` to empty functions in runtime_switch.cpp.
- Gone: the second renderer (`app/src/me`, but for four files), the other games' hooks, options and hand-written functions, NVK / Mesa, BOLT, RenderDoc, Tracy, the SDK's tests,
  the folders `natives/` and `shaders/`, some 600 tools, the libraries' own tests, examples and documents. Kept though nothing attaches them here: the unhooked Direct3D handlers (Pacific may use them).
- Shader and pipeline files are in `shaders/` next to the NRO (`ShaderFile`, banjo_renut_tuning.cpp; the Switch only): deko3d_shaders.bin and .idx, pipeline_list.bin, deko3d.log, captured shaders.
  The first start moves an older build's files there; one that `shaders/` has already is left where it was.
- `banjo_profiler.log` is now `midway_profiler.log`.
- The player's data (saves, achievements) is in `userdata/`, not `renut/`: renamed whole at the first start; if that fails the old folder stays in use (OnConfigurePaths, renut_app.h).
- **The PGO profile no longer fits the hottest draw path.** `tools/pgo_profile_check.py` counts functions whose lines only moved as changed (harmless). Really lost in draw.cpp: `FastDrawLocked`, `DrawStateLockedInner`,
  `ClearTargetsLocked`, `ResolveTargetsLocked` (the water and smoke work changed them, before the cleanup: the same with build 17's lines put back). Train it again: `out/tmp/console2/chain2.sh`.
- Checked: PC run `clean1` (470 s, attack included): 212,253 scene lists and 26,100,000 particles compared, 0 wrong. The NRO is 58,964,165 bytes (build 17: 61,614,277) and holds no apm or clkrst code of libnx.
- Ryujinx run `e18` (10 min, attack included): no crash, speed as build 17's `e17u` or a little better. An old layout (files next to the NRO, `renut/`) moved by itself; saves identical byte for byte. `midway_profiler.log`
  was not written there (its sampler was off): only its name in the NRO is checked.
- Console folder: build 18 (`build_nx_use18`), symbols out/tmp/console11/use18.elf, build 17 in out/console_old/final9. NOT run on the console.

## The Pacific chart menu's new background, build 19 (2026-12-29)

- `DrawStyleDecor`, `Decor::kChart` (game_menu.cpp): the tracks of the Japanese submarines at Midway, redrawn from a scan Wivi2013 gave, in place of the atoll, the pencilled
  course and the compass rose. The numbers are the scan's pixels (640 by 425). `out/tmp/console11/menu_preview.py` (Python 3.10) draws the same numbers without a build.
  The boats' numbers on the northern track are not legible on the scan and are left out.
- The PGO profile was trained again on this source (`build_nx_gen5`, run `train5`, out/pgo_train5; the one before is in out/pgo_old4).
- Ninja does not see a changed profile: the first try rebuilt one file and would have kept the old counts. `tools/build_switch_pgo.sh use` now compares pgo-inplace with the build
  folder's `profile.sha1` and makes every object again when they differ. A build that is stopped leaves its link running, and devkitPro's cygwin-console-helper can hold the libraries open.
- The profile fits: 0 functions lost in both draw.cpp files. Attack in Ryujinx, `e19` against `e18` (two minutes each): render thread 12.29 -> 10.66 ms, drawing 7.28 -> 6.40, units'
  turns in all 4.89 -> 4.09, physics 2.48 -> 2.15, effects 0.88 -> 0.70, 99th percentile 56.8 -> 51.9 ms. No crash.
- The build in the console folder (`build_nx_use19b`) differs from the one `e19` played only in three label lines of the menu; it ran 112 s with the menu open (`menu19b`).
  Symbols out/tmp/console11/use19.elf, build 18 in out/console_old/final10. NOT run on the console.

## The code generator's time (2026-12-29)

- `rexglue` takes 8 s. The rest was `tools/post_codegen.py`: 115 Python steps one after the other on one core, each reading the whole 138 MB again: 1141 s in the log, 21 min 49 s on a
  busy PC. Now 7 min 52 s with 8 jobs: no undo steps on fresh code, the file-by-file steps on shares of the tree at once (`tools/pass_groups.py`), and quicker whole-tree steps.
- From Gracemeria-NX, but only its speed changes, hunk by hunk: Midway's steps are newer in places (`localize_native`, `call_reloads`, `store_cards`), so never copy its files whole.
- Proof: the same fresh code through the old steps and the new ones, all 1283 files identical. Repeat that after a change to a step (a copy of the tree, jobs 1 against 8).
- `midway_thread_state.py`: 26 s -> 5.6 s, and its undo now also takes `ScriptLoaded` out. Build 19 has that call twice; the second finds its work done and does nothing.
- Slowest now: `localize_native` 54 s, `reg_liveness` 37 s, `call_reloads` 30 s. On code that was processed before, the steps run one at a time as they did.
- `app/generated` as it is now (build 19's) is not what a fresh run gives: 409 of 1283 files differ, with the old steps as well. Its stamp says `mixed`: the steps ran again over code
  they had been over, and the hooks and the profile changed since. The next full generation therefore needs a new training run before an optimised build that counts.

## Where we stopped on 2026-12-29, for the release

The user plans the release for 2026-12-30 and then Pacific. In order:

1. Build 19's console logs (the user tests it): the smoke at the end of the attack above all.
2. The release build without the test switches (82 definitions, 117 reads in 24 files), behind one build option, with its own training: about an hour. Generate the code fresh before it
   (8 minutes), since `app/generated` is not what a fresh run gives.
3. The web installer: works so far are the disc and update checks, reading the shaders, the generator and all its steps in the browser. Missing: the payload (the port without game code)
   and its check, translating the shaders, compiling and linking the game's code (clang and lld for the browser exist in Gracemeria-NX), writing the card or a zip, the page's buttons.
   A build from the browser has no profile for the game's functions: its speed must be seen on the console before a release.
4. Before the first commit: the user's GitHub noreply address, a look for game code and names in the repository, the README.

## Build 19 on the console (2026-12-30)

One run of 7.7 min, handheld, 4 cores, no crash. Calm 30.0. The attack 26.6-30.0 fps; the smoke at its end 25.7 and 25.2 (build 13: 18-25, build 15: 22.4 and 20.8,
build 16: 21-28 over its last stretch).

- The limit there is now the graphics chip: 36-38 ms a frame (mean, at the 540 line floor), the main thread 85 % of its core. All cores 211-236 % of 400.
- One stall of 984 ms in the attack: the SD card took 1473 ms for a 16 KB read of `PearlHarbour.fsb`, and the render thread stood still for 981 ms at the same moment.
  The cause: the user recorded a video, and the console was saving it (its file is stamped 08:26:59, the read ended 08:27:00.6). Not a fault of the port. The second video, 08:29:34, cost 60 ms.
- Both videos and the screenshot: picture right by eye (a frame every 3 s). The overlay shows 1020 MHz CPU, 307 MHz GPU, 1331 MHz memory.
- A start at 08:17 (log time) five minutes earlier stops in the middle of a log line after 0.4 s: the user closed it.

## Release work, 2026-12-30: where it stands

- Test switches out of a release build: done (`RELEASE=ON`). Code generated fresh. `out/tmp/release/chain1.sh`: instrumented build, training run `train6`, build `build_nx_rel1`.
- Then: put `out/tmp/build_switch_pgo.new.sh` in place of `tools/build_switch_pgo.sh` (never while it runs), make `tools/payload/deko3d_variants_prepare.txt` from the training run's
  `deko3d_variants.txt`, and run `out/tmp/release/chain2.sh` (Clang build, payload, its check, a reference NRO).
- The page: all of its code is written. Its shader step gives the PC's bytes for all 167 (`out/tmp/web/shader_test.mjs`). Not run yet: compiling, linking, the whole page
  (`stage_pages.py` into `out/tmp/site`, preview server "site", `/test.html`).
- What git would take: 9281 files, 222 MB, no game file, recompiled code or personal detail found (`out/tmp/repo_scan.py`).

## The players' build, 2026-12-30

- `tools/payload/build_payload.py`: the project's folder has spaces in its name, so the words of `build.ninja` are now read with their quotes and `$ ` escapes. The build folder keeps GCC's finished objects with `-flto-incremental=lto-cache` (relative on purpose: a path with spaces breaks it), for `BANJO_GAME_CLANG` only. `dlc_install.cpp` reads a generated header but GCC compiles it: `KEPT_IN_PORT`.
- `tools/deko3d_variant_cache.py --export-variants` makes `tools/payload/deko3d_variants_prepare.txt` from pipeline lists and `banjo_deko3d_variant_log`: 665 variants of 100 shaders.
- Reference program from the payload with native LLVM, first mission through the attack in the emulator with only the page's shader files: 640 s, no crash, no shader compiled during play, picture right by eye. The PC was busy: its frame rates say nothing.
- No game object reads `tpidr_el0`.
- First whole build in the browser: failed at 733 s, `tools/midway_shared_functions.txt` was not in the payload (`RECOMPILE_INPUTS`). Check for such gaps without the browser: the generator and all passes run natively in a folder with only the payload's files (`out/tmp/release/subset.sh`, 10 min); every generated file must equal `app/generated` except stamps and timings.
- That check also found `pgo_cold_copies.py` ignoring the payload's `activity.json` (it wanted .gcda files): fixed, the header is the same again (89 of 516 copies).

## Publishing the installer page (2026-12-30, as in Gracemeria-NX)

- `.github/workflows/installer-page.yml` runs `tools/payload/publish_pages.py` on a push that touches the page, on a published release, or by hand. It takes
  `midway-payload.zip` from the newest release and `midway-toolchain.zip` from the release tagged `toolchain-<id named in the payload>`. Pages source: GitHub Actions.
- The toolchain release goes up first: the payload's release starts the page, and the page needs both. A new payload with the same toolchain needs only its own release.
- The toolchain is built on this PC (`tools/toolchain`) and uploaded by hand: Gracemeria's `toolchain.yml` was not copied.
- Dry run with the real payload and toolchain: the same files as the locally staged site.
- The whole build in the browser from the disc and the update: about 13 minutes on a 16-thread PC, of which 10 are code generation and shaders and 3 compiling (7 since 1.0.1, below).

## The release build on the console (2026-12-30)

- The browser-made build with the amber Radar, first mission, 9 minutes at 1020/307/1331: 28.3 fps on average (build 19: 28.0), no crash. 665 shader variants
  prepared in 1.0 s; one more compiled near the end, in the background. Only the first mission is in the log.

## The Iowa Mission Pack (2026-12-30; the user: works on the console too, by just putting the file there)

- The package goes as it is into `dlc/` beside the NRO; read in place. It is off at first: Downloadable Content > Iowa Mission Pack > Enabled > Apply and Save
  Changes, and the game goes back to its title screen. "Raid on Truk" is then the fifth Ship Challenge, unlocked.
- The installer page takes it as an optional file (`readDlc` in `installer/core.js`) and writes it unchanged to `dlc/`.
- It holds no shaders of its own. The mission needed 19 shader variants the prepared list lacks (89 ms each on the PC): drops to 13 fps while they compile. Any mission
  outside the training run may do the same the first time; its `pipeline_list.bin` can extend `tools/payload/deko3d_variants_prepare.txt`.
- Seen: the P-38 part and the map. Not seen: the Iowa herself (phase 3, after the airfields), the Sibuyan map.

## The installer's passes on every core (2026-12-30; the user: it runs on one core and is terribly slow)

- Of the 611 s of "Preparing it for the Switch", 14 passes that need the whole program (who calls whom) took about 575 s, one after the other in one Python.
- `tools/ranks.py`: such a pass runs in every helper at once, each with its share of the shards and copies; `gather()` gives all of them what each found. The
  passes in `RANKED` (`tools/pass_groups.py`) do this only in the browser (`installer/build/localize.js`); `post_codegen.py` on the PC runs them as before.
  With one share `gather(x)` is `[x]`.
- All 84 passes are now one run in the helpers, without going back to the whole tree between them. Reading the port's sources for hooks (11 s, in three passes) is
  shared out and kept (`ranks.kept`).
- Every share must make the same `gather()` calls in the same order: a call inside a condition that differs between shares stops the build ("the shares are in
  different steps"). A pass that reads a file of another share does not belong in `RANKED` without an exchange (`Index.share` in `localize_native.py`).
- Checked: every converted pass alone, and all of them together, against the unchanged ones: the same files byte for byte.
- The whole build in the browser on the same 16-thread PC (8 helpers): 438 s instead of 827 s; "Preparing" 222 s instead of 611 s, compiling 200 s as before. The
  finished NRO differs from 1.0.0's in one byte, the version. A computer with fewer threads or less memory gets fewer helpers and gains less.
- The page works with a payload from before this (1.0.0) as well: then as slow as it was.
- The icon box (a picture of one's own for the console's menu) is `installer/icon.js`; the picture replaces the one in the finished NRO.
