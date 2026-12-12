# OpenSWIV3D

OpenSWIV3D is an unofficial native reimplementation of the DOS version of
SWIV 3D. It loads the game files from your own original installation.

Version 0.1.0-alpha.8 adds optional enhancements. Original graphics and
timing are the defaults. See [BUILDING.md](BUILDING.md) for build instructions
and [CHANGELOG.md](CHANGELOG.md) for the validation scope and limitations.
The separate H700 test kit includes HANDHELD.md for device testing.

## Play on Windows

1. Extract the entire ZIP to a writable folder.
2. Locate your original game directory containing `GLOBAL.BD`, `SOUNDS.BD`,
   `SWIV.CFG`, the `.SLV` level files, and the `ANIMS` directory.
3. Drag that directory onto `Play.cmd`, or run the command below in PowerShell
   from the extracted folder.

```powershell
.\Play.cmd 'D:\Games\SWIV'
```

Pass your original CD image's CUE file as a second argument to enable CD music.
Keep the referenced BIN file beside the CUE.

```powershell
.\Play.cmd 'D:\Games\SWIV' 'D:\Games\SWIV-CD\swiv3d.cue'
```

Create a pilot, choose Keyboard and use the bindings shown in Setup.
The default keyboard uses the arrow keys to fly and turn, comma and period to
strafe, and Space to fire the primary weapon. Pause opens the pause panel and
a fresh key resumes. Escape opens the mission-abort confirmation with No
selected. Use the window close button or Exit to save. The launcher stores
pilots in `%LOCALAPPDATA%\OpenSWIV3D\SWIV.CFG`.
The player reads the original files in place.
Continue reloads the saved mission checkpoint from its beginning. A pilot who
has never cleared the first mission receives the start option on relaunch.

## Test later missions

At New Player, enter `SWIV!AndLetDie`, press Enter, then enter an ordinary
pilot name. Choose Test Levels from the main menu. F12 opens the original
three-page equipment menu during test play. Test Levels resets inventory for
each mission and follows the original test-mode profile rules.

Hold keypad minus or plus during play to resize the viewport.

## Native host options

The Windows game window has a **Native** menu for independent master, CD-music
and effects/movie volume in ten-percent steps. All three default to 100 percent.
Alt+N opens this menu from the keyboard.
These output gains follow device interpolation and filtering and precede final
clipping. The original in-game effects control also applies.

The Display submenu provides borderless fullscreen and scaling. **Alt+Enter**
toggles fullscreen. Aspect scaling follows the rendered view. Stretch fills the window.
Return to windowed mode with Alt+Enter to access the menu bar.

Display > Motion > Smooth (60 fps) enables independently paced presentation
with interpolated actor positions, orientation, rotors and camera transforms.
Original timing is the default. Smooth mode retains the original approximately
40-Hz gameplay logic and adds up to one simulation tick of visual delay, about
25 ms. Teleports and vehicle/scene changes reset interpolation. Movies retain
their authored frame timing. Actual display cadence depends on host performance.

Display > Resolution selects Original, 640x480, 1280x960 or 1280x720 world rendering.
1280x720 provides a 16:9 view with wider horizontal visibility. HUD artwork keeps
its intended proportions and follows its screen anchors. Menus use a centred
4:3 layout. Select Aspect scaling for the intended proportions.
The enhanced resolutions use square pixels and retain scaled original HUD,
menu and message artwork. Display > Draw distance selects Original (1x),
Extended (1.5x) or Far (2x) terrain/object visibility. AI activation uses the
original proximity rules.

Native > Display > Distance fog on Windows and the Distance fog row in SDL2
Native Options enable a gradual, palette-matched fade toward the scene
background. It starts halfway through the selected range and reaches the
background before the far cutoff. Terrain, models, sprites and beams share
the world-depth pass. HUD and menu overlays draw afterward. Fog defaults to
Off, including the Original and H700 presets.

Native > Display > Combat effects on Windows and the Combat effects row in
SDL2 Native Options select Original, Low or High. Enhanced effects add layered
fire and smoke, impact sparks, dust and tumbling, terrain-bouncing fragments.
The original artwork supplies the fire and smoke. The flash control also
scales enhanced fire and sparks.

Low draws up to 96 particles with a half-frame coverage budget. High draws up
to 256 with a two-frame coverage budget. Both use bounded lifetimes, distance
culling and world-depth occlusion. New preferences and the Original/H700
presets select Original. Handheld frame times require device measurements.

Native > Display > Lighting on Windows and the Lighting row in SDL2 Native
Options select Off, Low or High. Short-lived explosion, impact and muzzle
lights brighten nearby terrain and textured models using the scene's original
palette shading. Low samples up to four lights and High samples up to twelve.
Lights use a warm palette gain, with intensity
controlled by the flash setting.
Lighting defaults to Off, including the Original and H700 presets.

Native > Display > Scenery on Windows and the Scenery row in SDL2 Native
Options select Original, Low or High. Low and High enable the built-in
textured broadleaf and conifer trees with cutout foliage. Low uses
simplified meshes. High switches to simpler meshes at distance. Original
and H700 presets select Original.

External packs can replace model meshes, model texture tiles and flame/smoke
effect frames. Select a directory with `--asset-pack DIRECTORY`, then choose
Low or High scenery. Omitted resources use the installed game's artwork.
Pack geometry uses the original actor transforms and collision data.
See [Asset packs](docs/ASSET_PACKS.md) for the manifest and file formats.

Higher resolutions use perspective-correct terrain sampling with independent
texture and material coordinates. This stabilizes ground detail during camera
movement. Original-resolution rendering follows the recovered DOS raster path.

Resolution and distance can be combined with Smooth (60 fps). Higher resolutions
increase software-rendering cost. Start with 640x480 for the 60 fps target.
Both 1280x720 and 1280x960 can exceed that budget in demanding scenes.

Native > Accessibility on Windows provides HUD and text sizes of 100%, 125%
and 150%, plus camera motion and flash levels from 0% through 100%. SDL2 builds
provide the same settings under Native Options > Accessibility. Long menus and
labels fit their available space. Enlarged inventories show an overflow icon.
Camera motion scales banking, chase-camera drift and ground-effect excursions.
Flash intensity scales model hit flashes and terrain lighting, including ground pulses.
All four defaults are 100%.

Windowed size/position, fullscreen, scaling, motion, resolution, draw distance,
accessibility settings and output levels are saved on normal exit in `%LOCALAPPDATA%\OpenSWIV3D\settings.ini`. Pilot data uses `SWIV.CFG`.
The host pauses its clock while native menus or window resizing are active.

For an isolated preferences file, launch the player directly with
`--native-settings FILE`. This option applies to interactive playback.

## Suspend a mission

Open **Native > Session** on Windows or **Native Options > Session** on SDL2.
Select **Suspend and quit** during a mission. On the next launch, open the same
menu and select **Resume mission**. Controller Select/Back opens Native Options
on SDL2. Alt+N opens native options from the keyboard.

One slot, `suspend.os3`, lives beside settings.ini. Windows uses
%LOCALAPPDATA%\OpenSWIV3D and the handheld launcher uses userdata. Each
successful suspend replaces that slot atomically. The snapshot includes the
retained mission, inventory, actors, vehicle changeover, camera, frontend,
game clocks, software audio, visual-particle state and combat-light lifetimes. Native host preferences use settings.ini.
The original Continue action reloads the pilot's mission checkpoint.

Resume requires matching original game resources and, when CD music was
active, the matching CUE/BIN pair. Unsupported, damaged or mismatched snapshots
produce an error and preserve the running session. Save-format version 3 adds
combat-light history to version 2's visual particles and RNG. Versions 1 and 2
load with fresh light histories. Version 1 also starts a fresh particle history.
Later builds may require a compatible format reader.

## SDL2 handheld development

The `native-options` branch includes an optional SDL2 host and an indexed-color
GLES 3.0 renderer targeting H700/muOS at 640x480 and 60 fps. See BUILDING.md
for native and AArch64 builds, the launcher and D-pad controls. Synthetic input
and offscreen pixel comparisons pass on the development host. Physical H700
driver compatibility and sustained performance remain unverified.

SDL2 builds open **Native Options** with controller Select/Back or **Alt+N**.
Use up/down to select, left/right to adjust, A/Enter to activate and B/Escape to
return. The screen provides audio levels, fullscreen, scaling, motion, resolution
and draw distance, plus optional distance fog. Original and H700 presets select the graphics settings.
The H700 preset selects 640x480, smooth presentation and original draw distance.
Settings save on normal exit. Game clocks and audio pause while it is open.

The Controller submenu configures each gameplay action, left/right stick
deadzones and left X, left Y and right X inversion. Left/right cycles bindings, including None.
Reset controls restores defaults. Digital actions follow the pilot's current
keyboard bindings. Select Keyboard in the original setup for D-pad flight, or
Joystick for analog flight with the original axis assignments. Settings version
1 loads default controller options. Versions 1 and 2 load default accessibility
settings. Normal exit saves settings version 7.

## Alpha limitations

- A normal-inventory clear and carry into the next mission, and an
  uninterrupted run through all 17 missions, are unverified. Controlled
  boss, vehicle and successor tests cover selected later-game paths.
- Exact mixed audio, display and interrupt timing are still under
  investigation. XInput has injected-input coverage. Physical controllers
  need playtesting.
- The Windows x64 build uses Win32 by default. The optional SDL2 host
  supports interactive play on Linux. Handheld testing is pending.
- Further original shortcut, menu and presentation branches need coverage.
  Queued menu confirmation has the original four-draw guard. Editor input
  and cancellation follow their owner-specific rules.

For a bug report, include the version, Windows version, original data edition,
mission, craft, controller type, and steps to reproduce. Keep original files,
personal profiles and captures private.

[Build from source](BUILDING.md) | [Distribution notices](NOTICE.md)

The source/privacy and license review is recorded in
[docs/RELEASE_AUDIT.md](docs/RELEASE_AUDIT.md).

## License

Project-authored code and documentation use MIT. libsmacker retains LGPL 2.1
or later. Original game resources and trademarks retain their owners' rights.
See [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md).

Contributors can find source ownership, testing and release preparation in
[docs/DEVELOPMENT.md](docs/DEVELOPMENT.md).
