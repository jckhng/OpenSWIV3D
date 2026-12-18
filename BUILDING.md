# Build OpenSWIV3D

The source builds independently of the DOS RE Harness. Tests registered with
CTest use synthetic fixtures and need no game files.

## Windows x64

Use CMake 3.21 or later with Visual Studio 2022 C++ Build Tools and the Windows
SDK. Python 3.9 or later is required for the ZIP packager. These Win32
instructions use the statically linked Microsoft C/C++ runtime.

```powershell
cmake -S reimplementation -B build -G 'Visual Studio 17 2022' -A x64 -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
python tools/package_alpha.py windows --build-dir build/Release --out-dir dist
```

Keep `swiv3d_smacker.dll` beside `swiv3d_player.exe`. The packaged
`Play.cmd` starts the interactive player and selects a separate profile.

## Headless replay

The player accepts a frontend script, held-input movie and fresh output directory.
Use `--campaign` for retained menus, combat and mission transitions. Supply
`--profile` with a separate writable CFG path for save/reload checks. An existing
profile selects its first pilot and starts or continues that pilot's checkpoint.

```powershell
.\build\Release\swiv3d_player.exe 'D:\Games\SWIV' startup.input.txt flight.input.txt replay-output --campaign --final-only --profile qa\SWIV.CFG
```

`--final-only` retains initial and final captures while simulating and rendering
every update. The default retains a capture after every input segment. Headless
replay skips movies and uses scripted key edges. Desktop input, window output
and physical audio-device scheduling require interactive checks.

## Linux core and tests

```sh
cmake -S reimplementation -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

## Visibility and world depth

Distance fog is optional in the native display controls. It applies a smooth
distance curve from 50% to 90% of the selected draw range. Palette lookup and
ordered dithering fade toward the background colour. The existing draw ranges
are 1x, 1.5x and 2x. Physical H700 measurements will guide further range changes.
The original AI activation rules govern simulation.

Terrain strips and model triangles carry interpolated camera-space depth.
Sprites and beams use representative depth, and transparent samples preserve
the background depth. Shadow blending retains terrain depth. The fog pass
precedes HUD, target markers and menu overlays.

RenderTiming can request DepthOutput::world independently of fog.
MissionFrame::depth supplies 16-bit world-depth estimates for software output.
RasterScene carries optional 24.8 depth attributes alongside its original
span commands. GlesRenderer::depth provides diagnostic readback. These values
describe the world pass, with zero for uncovered background. They provide
presentation depth estimates for later effects.

The GLES backend uses RG16UI indexed/depth targets when depth is requested.
Its ordinary path uses R8UI targets. At 640x480 the software depth plane uses
600 KiB and the two GPU indexed/depth targets use 2400 KiB in total. Fog adds
one full-frame pass and its background copy. Background-dependent overlays
also retain world depth. The shared palette table is cached with level assets.

swiv3d_visibility_tests accepts --resources GAME STARTUP OUTPUT for fixed
headings, all draw ranges, pixel captures, command/batch counts and software
render/command-generation timings. It also compares controlled gameplay state,
the next committed frames and PCM after repeated visibility previews.
swiv3d_gpu_tests --resources compares colour and depth across all test levels.
Development-host timings and offscreen Mesa checks require physical-device
qualification for the handheld performance target.

## High-resolution terrain sampling

Higher resolutions use a fixed triangle mesh for textured terrain. All map
rows are sampled. The renderer traverses cells outwards from the eye and
clips projected triangles against the far plane. Each column tracks uncovered
intervals below its crest so that later cells can fill gaps during banked turns.
UV and material coordinates use separate values. TerrainSample reconstructs texels with signed floor division and camera
depth from 24-bit reciprocal values. Coordinates are anchored to the camera's
128-unit world block, preserving the terrain's 128-unit texture period.

The original packed UV accumulator carries negative UV increments into material
bits. The recovered original-resolution path retains its arithmetic. The
high-resolution command path uses terrain_perspective, with the same analytic
sampling on CPU and GLES. Its world depth also uses reciprocal interpolation.

swiv3d_visibility_tests --plane GAME STARTUP OUTPUT compares encoded U/V
textures against world-space ray/plane intersections at quarter-unit camera
steps. It covers original, 640x480 and 1280x960 output, plus lateral movement,
tilt and constant material selection at 1280x720. A ridged heightfield tests
peak visibility and depth continuity through heading changes. Focused GPU controls
exercise legacy packed carry and independent high-resolution material sampling.
Resource comparisons cover terrain, lighting, fog, scenery and overlays.

## Enhanced combat effects

The native Combat effects setting provides Original, Low and High choices.
Preferences version 5 introduced combat_effects with original, low and high.
Versions 1 through 4 load Original by default.

Each mission owns a deterministic visual particle pool with a dedicated RNG.
Original combat events feed layered fire/smoke, sparks, dust and cosmetic
debris. The pool advances at the mission tick rate, and presentation
interpolates positions and rotation. Debris bounces against terrain.
Lifetime is bounded below 2.8 seconds. The canonical pool has 384 slots and
admits up to 96 particles per tick. Emission work exits at these limits.

Low draws up to 96 particles and half a framebuffer of clipped quad coverage.
High draws up to 256 and two framebuffers of coverage. Radius limits are 48
and 64 pixels, with aspect preserved. Near particles receive budget priority
and selected particles composite back to front. Depth testing handles
terrain/object occlusion. Particles compose over the fogged world with
distance-attenuated opacity. HUD and menu overlays follow.

Fire and smoke reuse original atlas frames and the level's flame blend bank.
Their transparency groups use the original 32-step and 16-step ranges.
Dust uses a cached palette blend table. The existing flash control scales
enhanced fire and sparks. Geometry, lifetime, RNG and budgets are independent
of presentation quality.

swiv3d_effects_tests runs synthetic determinism, lifetime, occlusion, budget,
combat-observation and checkpoint checks. Its --resources GAME STARTUP OUTPUT
mode compares 240 committed updates and 480 previews, controlled audio,
complete retained state and retry cleanup. It also emits original-resource
captures and particle-only stress timings with frame copies outside the timer.
The GLES resource tests compare original and enhanced rendering in all test
levels and controlled continuous sessions. Hardware cadence needs device checks.

## Localized combat lighting

Windows Native > Display > Lighting and the SDL2 Lighting row select Off, Low
or High. Settings version 6 stores lighting as off, low or high. Versions 1
through 5 and the Original/H700 presets select Off.

Combat firing, impact and explosion events feed a separate 24-light pool.
Co-located events merge, and stronger events can replace weaker fading lights
when the pool is full. Muzzle flashes live for three mission ticks. Impact
lights live for six, and explosions for sixteen through twenty-four. Light
history uses integer updates and interpolation supplies presentation fades.
The existing flash-intensity setting scales lighting from zero to full.

Low samples up to four lights and High up to twelve. Radius is capped at
256 or 512 world units respectively, then scaled to two thirds for display.
Lights closest to the camera's world target receive priority. Squared-distance
falloff bounds the affected region and world seams wrap. Combined light
strength approaches a 24-unit ceiling before flash scaling and palette lookup. Terrain and textured-model
vertices carry a separate light interpolant. A cached 17x256 lookup adds warm RGB to the shaded palette colour,
mapped back into the installed palette. Material shade indices and light gain
use independent values. Masked textures preserve transparent samples. Fog
follows the material/light composition. Software and GLES share the lookup
and an optional eight-byte light value/step alongside each indexed span.

swiv3d_lighting_tests covers placement, wrap, falloff, flash intensity, quality
budgets, merging, expiry and checkpoint validation. Its --resources GAME
STARTUP OUTPUT mode checks natural firing/explosions, repeated previews,
canonical state, controlled PCM, complete snapshots and retry cleanup. It
records six saturated-light rendering measurements and paired captures.
swiv3d_gpu_tests --resources covers fixed levels and continuous sessions with
lighting, particles and fog combinations. Hardware cadence needs device checks.

## Optional asset packs and scenery

Settings version 7 adds scenery=original, low or high. Older settings and the
Original/H700 presets select Original. The native Scenery controls activate
built-in authored tree meshes or the directory selected by --asset-pack.
docs/ASSET_PACKS.md specifies manifest version 1, meshes, RGB and RGBA model textures,
effect masks, fallback, LOD and licensing metadata.

AssetPack owns immutable decoded presentation resources. Original model
tables, collision bounds, health, terrain, RNG and game resources retain their
canonical storage. Model overrides use the actor's position and attitude.
Replacement 3D meshes bypass the original billboard-facing flag. Rendering
retains original terrain/effect transforms and geometry ordering.

RGB and RGBA tiles use the level palette and a cached indexed shade table.
Transparent texels leave colour and depth unchanged. Baked textures and effect frames live in a separate derived
RasterAssets cache. Software and GLES consume the same texture addresses.
The cache is rebuilt for a different pack, base resource identity or mission.
The cache is excluded from snapshots. Menu resume keeps the current asset pack.
After a restart, pass the same external directory to reproduce its visuals.
The version-3 gameplay suspend format remains compatible.

swiv3d_asset_pack_tests covers missing/malformed packs, target and path
validation, mesh/texture/effect decoding, fallback, immutable baking and LOD.
--resources GAME STARTUP OUTPUT exports the authored trees into a synthetic
external pack, compares its rendering with the built-in source, checks 120
committed updates and 240 paired previews against full state and PCM, and
records complete-frame costs. The GPU resource checks cover all levels with
external packs and continuous sessions with built-in scenery. Handheld frame
times require physical device measurements.

## Mission suspend files

The shared menu offers three suspend slots. Open Save slots during a mission
or Session in the frontend. Slot one uses suspend.os3 and slots two and three
use suspend-2.os3 and suspend-3.os3 beside the native settings file. --native-settings FILE selects an isolated slot directory
as well as the preferences file.

The player also accepts an explicit snapshot at startup.

```sh
swiv3d_player GAME --resume FILE --profile USERDATA/SWIV.CFG --cd-cue MUSIC.cue
```

The profile argument selects the destination for subsequent pilot saves. Its
default for explicit resume is SWIV.CFG beside the snapshot. Supply the CD cue
when the snapshot includes CD playback and the cue is outside GAME. Resource
content and the CUE/BIN content must match the saved fingerprints.

Headless replays can save at their final boundary and continue in a new process.

```sh
swiv3d_player GAME STARTUP HEAD.input HEAD-output --campaign --suspend mission.os3
swiv3d_player GAME --resume mission.os3 TAIL.input TAIL-output --campaign
```

Snapshot version 3 adds combat-light positions, intensity and lifetime.
Version 2 adds the visual particle pool, RNG, ages and interpolation history.
The reader accepts versions 1 and 2 with empty light history, and version 1
with an empty visual particle pool. The versioned
snapshot stores actors, allocation order, effects/RNG state,
timers, sparse level mutations, frontend records, camera/interpolation history,
mixer buffers, resampling/filter history, virtual DMA/IRQ state and CD cursor.
Renderer resources are rebuilt from the installed game files. Host output
queues restart at resume, and physical output latency needs device measurement.
Atomic replacement protects the prior slot on failed or abandoned writes.
File flush and replacement guarantees depend on the host filesystem.

swiv3d_suspend_tests runs synthetic codec and atomic-write regressions through
CTest. Optional --save-fixture GAME STARTUP OUTPUT CASE and
--resume-fixture GAME FILE OUTPUT [CUE] resource modes compare continuation
state, frames and PCM in separate processes. The checked scenarios cover combat,
ground vehicles, paused/abort panels, CD music, raster caches and an in-progress
station changeover. Resource fixtures belong in a private work directory.

## SDL2/OpenGL host

Install SDL2 development headers with an SDL2 CMake package or pkg-config. The Linux GPU backend requests
native OpenGL ES 3.0 through SDL2/EGL. An SDL2 Windows build requests desktop
OpenGL 3.3. The default Windows build continues to use its Win32 host.

For a Windows SDL2 development build, point SDL2_DIR at the directory containing
SDL2Config.cmake. With a shared SDL2 build, place the matching SDL2.dll beside
the player and decoder. Run these commands from the repository root.

    cmake -S reimplementation -B build-sdl -A x64 -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded -DSWIV3D_SDL_HOST=ON -DSDL2_DIR="PATH/TO/SDL2/CMAKE"
    cmake --build build-sdl --config Release --parallel
    ctest --test-dir build-sdl -C Release --output-on-failure
    .\build-sdl\Release\swiv3d_desktop_gl_tests.exe
    .\build-sdl\Release\swiv3d_player.exe "GAME" --frontend --profile "USER/SWIV.CFG" --opengl

The desktop test requires an OpenGL display and uses a hidden window. Add
--resources GAME STARTUP to exercise real levels. The --opengl player flag
applies for one launch and preserves the renderer stored in settings.ini.
The --software flag forces CPU rendering for one launch. To package the
shared SDL2 build with both launchers, place the matching SDL2.dll in the
Release directory and supply its upstream license text. Windows packaging
rejects embedded absolute source and PDB paths. If a local SDL2 build fails
this check, use a matching upstream runtime or rebuild with relative source
paths and no linker debug information.

    python tools/package_alpha.py windows-sdl --build-dir build-sdl/Release --sdl-license PATH/TO/SDL2/LICENSE.txt --out-dir dist

The SDL2 ZIP includes the library and its license. Keep the C/C++ runtime
static for both Windows packages, including the decoder. Packaging checks for
common Visual C++ redistributable DLL names. Check each binary with
`dumpbin /dependents` and test the ZIP on a fresh Windows system.

Use the following commands for a Linux SDL2 host.

```sh
cmake -S reimplementation -B build-sdl -DCMAKE_BUILD_TYPE=Release -DSWIV3D_SDL_HOST=ON
cmake --build build-sdl --parallel
ctest --test-dir build-sdl --output-on-failure
```

For offscreen GLES checks, install EGL development headers and add
`-DSWIV3D_GPU_TESTS=ON`. The additional test uses surfaceless Mesa. Resource
comparisons accept an original installation and a frontend startup script.

```sh
LIBGL_ALWAYS_SOFTWARE=1 EGL_PLATFORM=surfaceless ./build-sdl/swiv3d_gpu_tests --resources "$game" startup.input.txt
```

### AArch64 handheld target

H700/muOS is the minimum hardware acceptance target, with 1 GB RAM and a
640x480 display at 60 Hz. GLES 3.0 driver support and sustained frame times
still need verification on a physical device. Cross-compilation and emulated
CPU tests cover build portability and input handling.

Use an AArch64 GCC toolchain and SDL2 development files matching the firmware
runtime. With a Debian-style multiarch toolchain, select target pkg-config files
explicitly to avoid linking host libraries.

```sh
PKG_CONFIG_LIBDIR=/usr/lib/aarch64-linux-gnu/pkgconfig:/usr/share/pkgconfig \
cmake -S reimplementation -B build-aarch64 \
  -DCMAKE_TOOLCHAIN_FILE=cmake/aarch64-linux.cmake \
  -DCMAKE_BUILD_TYPE=Release -DSWIV3D_SDL_HOST=ON
cmake --build build-aarch64 --parallel
```

For a dedicated SDK, also set `CMAKE_SYSROOT` and select its pkg-config
directory. Match its libc baseline to the target firmware.

Copy `swiv3d_player`, `libswiv3d_smacker.so` and `ports/linux/Play.sh` and
`h700.ini` into one writable folder. Keep SDL2 and its dependencies available
on the device. Retain NOTICE.md, LICENSE and the corresponding libsmacker
source and COPYING alongside a redistributed build. The decoder remains a
replaceable shared library. Rebuild it with signed plain char on GCC/Clang.

Place your original installation under `game`, or pass its directory to the
launcher. An optional second argument supplies the CD CUE file.

```sh
sh ./Play.sh /path/to/SWIV /path/to/swiv3d.cue
```

For the optional device test kit, run the following from the source root.

```sh
python3 tools/package_alpha.py h700 --build-dir build-aarch64 --out-dir dist
```

The kit requires a matching AArch64 runtime. It includes the decoder source
and a standalone CMake target. See HANDHELD.md in the kit. Set
`OPENSWIV3D_FRAME_STATS=1` to log SDL present intervals. A report covers
two seconds or 240 intervals, whichever comes first. A resolution change
starts a new sample window. These are host presentation times, including
swap waits, with no measurement of panel scanout.

The launcher creates `userdata/settings.ini` from the H700 preset once and
stores pilots in `userdata/SWIV.CFG`. The preset enables GLES, 640x480,
smooth presentation, fullscreen and original draw distance. Edit that settings
file for SDL host options. `renderer=software` selects CPU rendering.
SDL2 host builds open Native Options with controller Select/Back or Alt+N.
Esc opens the native menu at pilot selection, the DOS main menu and during play.
Up/down selects a row, left/right changes a value, A/Enter activates and B/Escape
returns. Changes in the menu save immediately. The screen is available during movies, menus
and missions. Gameplay pauses and menu cues use the effects level.
Version 18 adds optional game_language, the zero-based resource language ID.
Omitting it preserves the pilot default. The language list is read from
the game archive and checked against the character pages and text groups.
Controller/mouse buttons held at dismissal become available after release.
The external native settings file supplies startup preferences.

Controls provides per-action bindings, left/right stick deadzones and
independent X and Y inversion on both sticks. Left/right cycles each
binding and None clears it. Reset controls restores the defaults. Select/Back
opens native options. Frontend controls use the standard navigation bindings.
Gameplay actions follow the pilot's keyboard mapping. Assign each gameplay button to the
desired actions, clearing conflicts when changing its role. Twin stick maps
left X to strafe, left Y to travel and right X to turn. Centered axes allow
digital input. Pilot uses the original controller type and assignments.
These settings leave the pilot record unchanged. Deadzones use SDL's raw axis range, from 0
through 30000. Inversion applies to analog axes. Native settings version 1 loads
the default controller options. Version 2 loads the stored controller mappings.
Both load default accessibility settings. Versions 1 through 3 load distance fog as Off. Version 8
adds pad_layout=twin or pilot. Version 9 migrates the previous Twin stick
defaults to separate triggers and shoulder weapon cycling. Custom assignments
are preserved.

Native Options > Accessibility adjusts HUD and text sizes in 25% steps from
100% to 150%, and camera motion and flashes from 0% to 100%. The default Windows
host provides these settings under Native > Accessibility. Reset accessibility
restores all four to 100%. Long menus fit the viewport. Text labels fit their
available width. Enlarged inventory stacks use the original overflow icon.
Camera motion scales banking, chase-camera drift and ground-effect excursions.
Flash intensity scales model hit flashes and terrain lighting, including ground pulses.
The player applies these preferences to preview presentation.

Keyboard and controller edges queue until simulation dispatch, preserving short
taps and ordered name entry. Focus loss and controller removal clear pending
input. Original weapon firing phases still determine when a held fire input
produces a projectile.

The D-pad navigates menus and controls the vehicle with Keyboard selected.
A confirms or fires, B cancels or uses the special weapon, and Start opens
native pause by default. RT fires and LT uses the special. Twin stick uses LB/RB to cycle
weapons and X/Y to strafe. Pilot swaps those pairs. In name entry, A/right appends a letter,
up/down cycles the current letter or digit, X/left deletes, and Start confirms.
An SDL game-controller mapping file named `gamecontrollerdb.txt` beside the
player is optional. Raw joystick axes, the first hat and buttons 0-3 provide
a fallback mapping. Physical handheld mappings require a device check.
