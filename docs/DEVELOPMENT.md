# Development

Run build and packaging commands from the repository root. BUILDING.md
contains Windows and Linux commands. TESTING.md records the interactive
smoke procedure, and CHANGELOG.md describes the alpha's validation scope.

## Source ownership

`reimplementation/` owns the portable C++17 implementation and native hosts.
`src/input_script.cpp` and `src/campaign.cpp` coordinate retained frontend,
mission, movie and profile transitions. `src/mission.cpp`, combat/vehicle
modules and rendering modules own the simulation and presentation.
`src/profile_file.cpp` handles filesystem profile I/O. Windows window, input
and audio adapters are in the corresponding `*_win32.cpp` files.

`Frontend::Impl::press` dispatches raw input to editors and mission shortcuts.
Its private menu handler normalizes aliases before cancellation or confirmation.
`Mission::Impl::load_level` and `setup_player` own level loading and initial
player construction within the retained mission state.

`src/native_options.cpp` owns native preference parsing and atomic replacement.
The window adapter exposes native menu choices and host-clock reset events.
The launchers request local installation path storage separately from graphics
options. The player reads these paths as data and never executes their contents.
The three display paths share aspect fitting in `src/native_options.hpp`.
`src/atomic_file.cpp` handles temporary writes and replacement for native
settings and suspend files. `src/suspend.cpp` restores game state and preserves
the active host asset pack when resuming through the menu.
`src/native_menu.cpp` owns the shared pause, options and slot screens.
Both hosts route Esc, Select/Back and Alt+N to these screens. The controller adapter
in pad_input.cpp maps device buttons to gameplay bindings and menu input.
Save previews render an isolated restored mission without modifying the active one. The player suspends game clocks,
pauses queued audio and filters held device buttons through release on return.
`src/output_levels.hpp` supplies output-only gain values to the audio boundary.
Compatibility channel progression and IRQ work are evaluated before those gains.

`src/motion.hpp` owns presentation pacing and interpolation of visual snapshots.
The native host commits rendering and gameplay feedback at the original tick
rate in smooth mode. Extra `RenderPass::preview` renders use copied world/camera
state. They preserve profile, input, hit-flash consumption, menu transitions,
audio-event dispatch and compatibility clocks. Simulation frequency remains
approximately 40 Hz. A higher-rate simulation needs explicit retiming of
physics, collision, AI, weapon and effect lifetimes.

`include/swiv3d/render_options.hpp` defines supported raster dimensions and visual
range limits. `src/mission_render.cpp` rasterizes the world at those dimensions.
`src/overlay_surface.hpp` maps original artwork coordinates onto the selected
framebuffer. Alpha blending evaluates each destination pixel's background.
Enhanced native presentation uses preview passes. Software presentation retains
the original committed render/state/audio path. The GLES host uses committed
feedback passes to update cameras, target markers, hit consumption and HUD
heading without allocating a framebuffer. Its preview passes emit indexed
raster commands through `include/swiv3d/raster.hpp`. `src/gles_renderer.cpp`
rasterizes those commands into an integer framebuffer with original palette
lookup tables. Background-dependent spans are grouped only while their reads
and writes remain independent. `AlphaPresenter::blend_box` sends menu panels
as indexed rectangles through the overlay surface, with an inclusive right edge
and exclusive bottom edge. Video-destination blending evaluates the original
per-pixel read-plane order. SDL2 presentation, device input and queued audio
stay behind the existing host interfaces. Movies and original-format captures use their
resource dimensions.

`third_party/libsmacker` retains its upstream identity, license and dated
local change notes. The player links it as a replaceable shared library.
Preserve those notices and ship matching decoder source with Windows builds.

Preserve recovered integer widths, update/render ordering, shared storage,
clock domains and resource decoding. Inspect existing callers and tests
before changing behavior. Run focused regressions and the complete synthetic
CTest suite. Original-resource tests require a developer-supplied installation.
Report controlled fixtures and live play separately when describing coverage.

## Regression checks

Run the synthetic CTest baseline using the commands in BUILDING.md. With an
original installation available, also run the retained controller/session and
movie-resource checks from the repository root.

```powershell
$game = Read-Host 'Original game directory'
.\build\Release\swiv3d_controller_session.exe $game
.\build\Release\swiv3d_cutscene_tests.exe --resources $game
```

The corresponding Linux commands use the build directory from BUILDING.md.

```sh
./build/swiv3d_controller_session "$game"
./build/swiv3d_cutscene_tests --resources "$game"
```

Set `game` to the original installation directory before running the Linux
commands. Private reference comparisons use fixed original captures and the
same declared input conditions for each revision. Record the compared state,
pixels, palette or PCM and retain a negative control with each comparison.

## Private reference work

Original-reference experiments use a separate private DOS RE Harness workspace.
Local data paths, original resources, profiles, captures, emulator state and
machine-specific configuration belong under ignored `.work/` directories.
The runtime and ordinary source build use this standalone repository.

## Release preparation

```powershell
python tools/package_alpha.py source --out-dir dist
python tools/package_alpha.py windows --build-dir build/Release --out-dir dist
```

Packaging uses fresh output paths and an explicit runtime file list. The
source packager includes C/C++ files under src, include and tests. Compare
the ZIP contents against the reviewed Git tree before distribution.
The archives include license notices and corresponding decoder source.
Review staged files and Git history for imported resources, personal paths
and local configuration before pushing the repository.

For alpha.11, tag the reviewed commit `v0.1.0-alpha.11` and prepare the
GitHub prerelease `OpenSWIV3D 0.1.0-alpha.11`. Include the source, Windows
SDL2 and Windows Win32 ZIPs, SHA256SUMS.txt and release-index.json. Check their
hashes against the prepared release before publication. GitHub-generated
source archives come from the committed tree. Keep the H700 diagnostic
kit separate while physical testing is pending.

Include the [known limitations](GAMEPLAY.md#alpha-limitations) in the release notes.
