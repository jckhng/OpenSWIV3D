# OpenSWIV3D

OpenSWIV3D is an unofficial native reimplementation of the DOS version of
SWIV 3D. It loads the game files from your own original installation.

This branch contains **alpha.10 in development**. It adds Modern and Arcade
modes, vehicle practice, native menus and a game language selector.
For the published Windows build, see the [alpha.9 prerelease](https://github.com/jckhng/OpenSWIV3D/releases/tag/v0.1.0-alpha.9)
and its [matching instructions](https://github.com/jckhng/OpenSWIV3D/blob/v0.1.0-alpha.9/README.md).

The original 17-mission campaign is the primary target. Support for the
25-mission **SWIV 3D Assault** campaign is **experimental**. Original graphics and
timing are the defaults. See [BUILDING.md](BUILDING.md) for build instructions
and [CHANGELOG.md](CHANGELOG.md) for the validation scope and limitations.
The separate H700 test kit includes HANDHELD.md for device testing.

## Play on Windows

1. Extract the entire ZIP to a writable folder.
2. Locate the folder containing `GLOBAL.BD` and `DEMO.SLV`, or the disc
   folder containing `GAMEDATA` and `ANIMS`. See the [file checklist](#original-game-files).
3. Drag that directory onto `Play.cmd`, or run the command below in PowerShell
   from the extracted folder.

```powershell
.\Play.cmd 'D:\Games\SWIV'
```

In the **Windows SDL2** ZIP, `Play.cmd` requests desktop OpenGL. If it
cannot open a window, try `Play-Software.cmd` with the same arguments.
These launchers share your settings and pilots. The **Windows Win32** ZIP
uses the native Windows software player. Both ZIPs include the movie decoder
and use a statically linked C/C++ runtime. Back up existing pilots and
settings before trying the alpha.

Pass your original CD image's CUE file as a second argument to enable CD music.
Keep the referenced BIN file beside the CUE.

```powershell
.\Play.cmd 'D:\Games\SWIV' 'D:\Games\SWIV-CD\swiv3d.cue'
```

Once the launcher has opened your installation, double-click Play.cmd to
reuse it. To change locations, pass the folder again. Supplying only a folder
clears the remembered CD path. These paths are private, saved beside the
original campaign's profile in `installation.txt`. Delete it to forget the paths.

Create a pilot, choose Keyboard and use the bindings shown in Setup.
The default keyboard uses the arrow keys to fly and turn, comma and period to
strafe, and Space to fire the primary weapon. Pause opens the pause panel and
a fresh key resumes. Escape opens the mission-abort confirmation with No
selected. Use the window close button or Exit to save. The launcher stores
original campaign pilots in `%LOCALAPPDATA%\OpenSWIV3D\SWIV.CFG`.
Assault uses a separate [campaign folder](#check-a-game-directory).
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

Classic starts with the original menus. Modern and Arcade start at the
native main menu. Press **Alt+N** or **Select/Back** at the original pilot
selection or main menu to open it. Choose **Pilots / DOS menu** to return.

- **New campaign** opens name entry with Keyboard controls. Twin stick
  works with this pilot. **Continue** lists active pilots and save slots.
- **Practice** starts a mission with a temporary pilot. Choose Helicopter,
  Buggy, Ski or Hovercraft. Assault also offers Land Speeder and Skimmer.
  Practice leaves campaign pilots, manual saves and Arcade retries alone.
- **Game mode** changes the rules. **Campaign** switches between two
  configured editions in the same window. Each keeps its own preferences
  and progress. The selected mode carries across the switch.

To configure both editions for a session, run the player directly.

```powershell
.\swiv3d_player.exe 'D:\Games\SWIV' --frontend --native-menu --alternate-game 'D:\Games\SWIV 3D Assault'
```

Use `--cd-cue FILE` and `--alternate-cue FILE` for the respective discs.
`--native-menu` and `--dos-menu` override the default starting menu.

During a mission press **Start**, **Select/Back** or **Alt+N** to pause.
Choose Controls, Graphics, Audio, Gameplay or Accessibility directly. From
the main menu these pages are under **Settings**. Use arrows or the D-pad
to navigate, left/right to adjust, Enter/A to select and Esc/B to go back.
Settings apply and save immediately. Choose Resume or press Alt+N to play.
The main menu runs the installation's demo in the background. Set
**Accessibility > Camera motion** to zero to freeze it. The pause menu
shows a still frame. Navigation sounds follow the master and effects levels.

### Game language

On the native main menu choose **Settings > Game language**. Left/right
cycles through the translations in the selected edition. The override
applies to campaigns started or continued from this menu and to practice.
It leaves pilot preferences alone. Loading a save keeps its recorded language.
Native menus remain in English.

**Pilot default** uses the pilot's own language for campaigns. To set it,
open **Pilots / DOS menu**, select the pilot and choose **Setup > Language**.
The original and experimental Assault data sets tested here include English,
French, German, Spanish, Italian, Polish, Czech and Portuguese. The game
checks the installed text tables even when an imported configuration hides
some languages. No configuration edits are required.

**Graphics** and **Gameplay** are independent. You can use original graphics
with Modern assists, or Enhanced Plus with Classic gameplay.

| Graphics | Resolution | Motion | Range | Fog | Effects, lighting and scenery |
| --- | --- | --- | --- | --- | --- |
| Original | 320x400 | Original | 1x | Off | Original, lights off |
| Enhanced | 1280x720 | Smooth | 1.5x | On | Low |
| Enhanced Plus | 1280x720 | Smooth | 2x | Haze | High |
| Handheld | 640x480 | Smooth | 1x | Off | Original, lights off |

### Gameplay

Choose **Game mode** on the main menu or **Gameplay > Mode** during play.

| Mode | Rules and assists | Pilots and saves |
| --- | --- | --- |
| Classic (default) | Original rules and HUD | Shared with Modern |
| Modern | Original combat rules, camera-relative ground steering and three optional HUD assists | Shared with Classic |
| Arcade | Modern controls and HUD, camera-assisted targeting, destruction bonuses, ground armour and recovery saves | Separate for each edition |

Switch between Classic and Modern during play. Enabling an assist in Classic
selects Modern. Switching into or out of Arcade asks for confirmation,
ends the active mission and reloads the pilot list. Save first to resume
later. You may need to create a separate Arcade pilot.

**Objective guide** adds the distance in map tiles to the target selected by
the original compass. A gold diamond marks that target within 20 tiles.
**Pickup markers** put white chevrons over nearby available items within 10
tiles. Toggle each assist independently. Critical repair information takes
priority over the objective distance.

**Repair guide** points to supplies when you need them. Below 40%
health a green cross on the radar points towards an active repair pickup.
Below 20% the cross pulses and the HUD shows an approximate distance in
map tiles. Set **Flashes** to zero to disable the pulse. A second cross
marks the pickup on screen within 12 tiles. Guidance clears on recovery.

Airborne vehicles get a direct bearing across map boundaries. Ground vehicles
get a direction along a short route that avoids sharp height changes and
damaging water. The route estimates terrain passability. Buildings, enemies
and vehicle handling can still block it. The guide ignores hidden rewards
and pickups already being collected.

### Helicopter and hovercraft camera

In Modern or Arcade with Twin stick, choose **Controls > Heli + hover > Camera**.
The default is **Standard**. Classic and Pilot always use Standard.

Pan and tilt with the right stick. The craft turns to face the view
and the camera holds its direction when you release the stick. Push the
left stick up to fly towards the view, down to back away, or sideways to
strafe. Click R3 to centre the view on the nose and reset tilt unless R3
has another binding. The radar and repair guide turn with the view.

Primary fire follows the horizontal camera heading while the nose catches
up. Tilt only changes the view. Arcade also assists primary fire against
nearby visible targets in that direction. Specials keep their usual controls.

### Ground steering

Modern and Arcade default to **Controls > Ground > Camera** with Twin
stick. This applies to the buggy, ski, Land Speeder and Skimmer.
Pan or tilt with the right stick. When parked, the view stays where
you leave it. Push up on the left stick to turn and drive towards that
view. Push left or right to head towards that side of the screen. The
vehicle keeps its turning rate and momentum. Hold the stick steady to keep
your chosen course, even as the camera comes back behind the vehicle.
Change stick direction or release and push again to pick a new course.

Pull back to reverse. While moving, release the right stick to let the
camera return after a short pause. Click R3 to recenter unless you have
rebound it. Select **Vehicle** to steer relative to the vehicle while keeping
the orbit camera. Modern retains the original primary fire direction.

### Arcade rules

With Camera or Vehicle ground controls, hold fire to select a nearby enemy
or destructible objective in the
direction you are looking. Pan to change targets. Keep firing while the
camera returns and the turret can continue tracking the same target
behind you. A ring marks the target and a dotted radar line with a
diamond shows its bearing. With no target, primary fire follows your
view horizontally. Release fire for a second to drop the lock.

In the buggy, keyboard and Pilot use automatic selection ahead. **Drive + aim** and
**Classic** keep manual control. Specials are unchanged.

- Link scored destructions within three seconds. Each additional hit adds
  25% to its score, up to double points from the fifth hit onwards.
- Every fourth credited destruction can drop a small repair when damaged.
  Drops require a repair model and spare object slots. Bonus repairs do
  not count towards mission pickup or secret totals.
- Ordinary supplies have 50% more pickup range. Objective items retain
  their original range. Ground vehicles take up to 25% less collision
  damage. Water and other environmental hazards still apply.
- After ten seconds, Arcade can remember a position while you have control
  and at least half health. It refreshes that position at most every 30
  seconds. Defeat saves the latest eligible position to **Retry**.
  Open **Save / Load** or **Continue > Load save slot**, select **Retry** with left/right and
  choose **Load mission**. Check the preview first. If a run had no eligible
  position, the previous retry file remains. Continue follows the original
  campaign rules.

Arcade uses an `arcade` subfolder for its pilot file, manual slots, retry
checkpoint and replays. Each edition keeps its own settings. Classic and
Modern cannot load Arcade snapshots, and vice versa.

### Audio and display

Graphics presets preserve audio, window, scaling, accessibility and controller
choices. New installations use the **Balanced** mix with CD music at 10%,
effects and movies at 100%, and master volume at 100%. Existing settings
are preserved. The **Original** mix restores music and effects to 100%.
Both mixes preserve master volume. Each control changes in ten-percent steps.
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
Smooth mode uses adaptive VSync on OpenGL drivers that support it. Late frames
can tear briefly. Other drivers use standard VSync.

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
Off, including the Original and Handheld presets. **Haze** uses a softer distance
curve and staggers replacement model detail changes across groups of objects.

**Terrain filter** controls textured terrain at enhanced resolutions. Point
keeps sharp texels. Bilinear blends neighbouring colours in the game palette.
Mipmapped also blends smaller textures into the distance to reduce shimmer.
Animated water retains full texture resolution. Enhanced Plus selects
Mipmapped and Haze. Try Bilinear or Point if frame times rise.

Native > Display > Combat effects on Windows and the Combat effects row in
SDL2 Native Options select Original, Low or High. Enhanced effects add layered
fire and smoke, impact sparks, dust and tumbling, terrain-bouncing fragments.
The original artwork supplies the fire and smoke. The flash control also
scales enhanced fire and sparks.

High also adds rotor dust over land and spray over water during low helicopter
flight. Destroyed scenery leaves scorch marks and fragments at the 16 most
recent sites. Smaller follow-up blasts and smoke use the existing particle
budget. These effects do no damage and add no collision geometry. Nearby
destruction adds a short sound at the effects volume and a brief vibration on
compatible SDL2 controllers. Select Low or Original to disable these additions.

Low draws up to 96 particles with a half-frame coverage budget. High draws up
to 256 with a two-frame coverage budget. Both use distance
culling and world-depth occlusion. New preferences and the Original/Handheld
presets select Original. Handheld frame times require device measurements.

Native > Display > Lighting on Windows and the Lighting row in SDL2 Native
Options select Off, Low or High. Short-lived explosion, impact and muzzle
lights brighten nearby terrain and textured models using the scene's original
palette shading. Low samples up to four lights and High samples up to twelve.
Lights use a warm palette gain, with intensity
controlled by the flash setting.
Lighting defaults to Off, including the Original and Handheld presets.

Native > Display > Scenery on Windows and the Scenery row in SDL2 Native
Options select Original, Low or High. Low and High enable the built-in
textured broadleaf and conifer trees with cutout foliage. Low uses
simplified meshes. High switches to simpler meshes at distance. Original
and Handheld presets select Original.

External packs can replace model meshes, model texture tiles and flame/smoke
effect frames. Select a directory with `--asset-pack DIRECTORY`, then choose
Low or High scenery. Omitted resources use the installed game's artwork.
Pack geometry uses the original actor transforms and collision data.
See [Asset packs](docs/ASSET_PACKS.md) for the manifest and file formats.

At higher resolutions, textured terrain uses every map row and a fixed
triangle grid. Turning the camera preserves the shape of nearby ridges.
Original-resolution rendering follows the recovered DOS raster path.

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

Choose **Save / Load** during play or **Continue > Load save slot** on
the main menu. Choose a slot with left/right. **Save mission** lets you
keep playing after saving.
Occupied slots show a preview, level and elapsed mission time when compatible.
**Suspend and quit** saves one slot and exits. **Load mission** restores it.
**Restart mission** returns to the current mission's entry craft and inventory.
Restart, overwriting a slot and replacing a live mission require confirmation.
The original Pause key and pilot Continue action still work independently.

The three manual files are suspend.os3, suspend-2.os3 and suspend-3.os3 beside
settings.ini. Earlier suspend files remain in slot one. Windows uses
%LOCALAPPDATA%\OpenSWIV3D and the handheld launcher uses userdata. Each
successful suspend replaces the selected slot atomically. The snapshot includes the
retained mission, inventory, actors, vehicle changeover, camera, frontend,
game clocks, software audio, visual-particle state and combat-light lifetimes. Native host preferences use settings.ini.
The original Continue action reloads the pilot's mission checkpoint.

Resume requires matching original game resources and, when CD music was
active, the matching CUE/BIN pair. Unsupported, damaged or mismatched snapshots
produce an error and preserve the running session. The interactive player
checks the CD image in the background. It reuses the result while the image
path, size and modification time match. Restart after replacing disc files.
This build writes version 10
suspends for Classic and Modern and version 11 for Arcade. Both store the
ground and flight camera state. Earlier versions 1–9 remain readable with
their respective rules. Keep separate saves if you switch to an older build.

## SDL2 handheld development

The `native-options` branch includes an optional SDL2 host and an indexed-color
GLES 3.0 renderer targeting H700/muOS at 640x480 and 60 fps. See BUILDING.md
for native and AArch64 builds, the launcher and D-pad controls. Synthetic input
and offscreen pixel comparisons pass on the development host. Physical H700
driver compatibility and sustained performance remain unverified.

Both hosts support the same in-game controls.
Use up/down to select, left/right to adjust, A/Enter to activate and B/Escape to
return. The screen provides audio levels, fullscreen, scaling, motion, resolution
and draw distance, plus optional distance fog. The Handheld preset targets handheld displays.
Mission clocks and gameplay audio pause while the menu is open.

The Controls submenu configures each gameplay action, left/right stick
deadzones and independent inversion for both axes of each stick. Turn on
**Controls > Invert look Y** to pull back to look up and push forward to
look down on all camera-enabled vehicles. Left/right cycles bindings,
including None.
**Twin stick** is the default for XInput and SDL2 mapped controllers, including
when the pilot uses Keyboard. Push the left stick forward or back to move,
left or right to strafe. Turn the helicopter with the right stick.

| Twin stick control | Action |
| --- | --- |
| RT or A | Fire |
| LT or B | Special |
| LB / RB | Previous / next weapon |
| X / Y | Strafe left / right in flight. X brakes in Drive modes. |

For the buggy, ski, Land Speeder and Skimmer, choose **Controls > Ground**
while using Twin stick.

- **Camera** (Modern and Arcade default) and **Vehicle** select
  [ground steering](#ground-steering) on all four vehicles.
- **Drive** (Classic default) steers and accelerates with the left stick.
  The right stick also steers when the left stick is centred horizontally.
  Hold X to brake in Drive, Camera or Vehicle. This follows Strafe left.
- **Drive + aim** reserves right stick X for aiming primary fire up to 90
  degrees either side. The dotted line on the radar shows the offset.
  Release the stick to fire forward. Specials retain their original behavior.
- **Classic** keeps the previous right-stick steering and brake behavior.

Open **Tactical map** from the mission pause screen with Select/Back or Alt+N.
The map centres on your vehicle, with north up and a white heading line.
Left/right or A cycles 1x, 2x and 4x zoom. Up/down switches between discovered
and all available vehicle stations. A cyan H marks a helicopter and a yellow
square marks a ground vehicle. Green crosses show nearby or previously spotted
pickups still on the map. Orange diamonds show the current objective group.
B or Esc returns to pause. Discovery resets on mission load, restart or
resume from a slot and does not change the save format.

Choose **Controls > Stick layout > Pilot** for the original axis assignments,
shoulder strafing and X/Y weapon cycling. Custom button mappings are preserved.
Reset controls restores Twin stick. Settings version 17 moves the old
default Start binding from Abort to native pause. Back up your settings before switching back to an older build.

## Original game files

Use your own copy of SWIV 3D. Keep each edition in its own folder. Files with
the same names can contain different levels and models. OpenSWIV3D includes
the player and movie decoder. It needs no original executable, installer,
DOS drivers, emulator or 3Dfx patch.

**Installed copy** — Select the folder containing `GLOBAL.BD` and `ANIMS`.

**Assault disc** — Mount the data track or extract it locally. Select the
folder containing both `GAMEDATA` and `ANIMS`. You can also select `GAMEDATA`
itself. Keep the two folders together. A ZIP or BIN file on its own cannot
be used as the game folder.

```text
SWIV 3D Assault/
    GAMEDATA/    GLOBAL.BD, SOUNDS.BD, SWIV.CFG, DEMO.SLV and all 25 levels
    ANIMS/       SMK movies and SCR caption scripts
```

For a disc mounted as drive D, start with `.\Play.cmd 'D:\'`. For a local
copy with CD music, pass both paths.

```powershell
.\Play.cmd 'D:\Games\SWIV 3D Assault' 'D:\Images\SWIV 3D Assault.cue'
```

Use uppercase filenames on case-sensitive systems. A local `GLOBAL.BD`
takes priority over `GAMEDATA/GLOBAL.BD`. If the archive folder has its
own `ANIMS`, it takes priority over a sibling `ANIMS`. Avoid combining
partial installations.

### Required files

For the disc layout, “Game folder” means `GAMEDATA`. Ranges include both
endpoints. Use the matching files from one edition.

| Location | Both editions | Additional files for 25-mission Assault |
| --- | --- | --- |
| Game folder | `GLOBAL.BD`, `SOUNDS.BD`, `SWIV.CFG`, `DEMO.SLV` | |
| Game folder | `TERRAN00.SLV` through `TERRAN06.SLV`, `TERRANBS.SLV` | `ALIEN00.SLV` through `ALIEN07.SLV` |
| Game folder | `ARCTIC01.SLV` through `ARCTIC03.SLV`, `LUNAR01.SLV`, `MARS01.SLV` through `MARS05.SLV` | |
| `ANIMS/` | `INTRO1.SMK`, `INTRO2.SMK`, `BR_TER0.SMK` through `BR_TER6.SMK`, `BR_TERB.SMK` | `IPLAY.SMK` |
| `ANIMS/` | `END_TER.SMK`, `END_ART.SMK`, `END_LUN.SMK`, `OUTRO.SMK` | `END_MAR.SMK`, `WIN.SMK` |

Keep the original `SWIV.CFG` in place. It supplies the initial configuration
and may contain pilots. The launcher saves changes in a separate user folder.

### Optional files

- **Briefing captions** use `ANIMS/BR_TER0.SCR` through `BR_TER6.SCR`.
  Keep all seven for the complete presentation. Movies can play without them.
- **Assault loss movies** play when present. The tested disc includes
  `ANIMS/LOSE.SMK` and omits `ANIMS/ADEATH.SMK`. Missing loss movies are skipped.
- **CD music** needs the matching mixed-mode `.cue` and the single binary image
  named in its `FILE` entry. The reader supports one `BINARY` file with
  `MODE1/2352` and `AUDIO` tracks. A data-only ISO has no music tracks.
  Pass the CUE as the second launcher argument. The extracted game files
  above are still required. Sound effects work without the disc image.

## Check a game directory

From the extracted Windows package, run this before creating a pilot.

```powershell
.\swiv3d_player.exe 'D:\Games\SWIV' --inspect
```

On Linux use `./swiv3d_player /path/to/SWIV --inspect` with the decoder
library on the library search path. Check the mission count and ID to
identify the data, especially when the box title varies by region.

| Tested data | Campaign ID | Missions | Required movies |
| --- | --- | ---: | ---: |
| Original DOS | `3f1df9c6b160d3bb` | 17 | 14 |
| Assault, experimental | `7aa41bb8077f5626` | 25 | 17 |

The movie count also includes any optional loss movies found, so the tested
Assault disc reports 18. The demo is separate from the mission count.

To check music as well, supply the matching disc image.

```powershell
.\swiv3d_player.exe 'D:\Games\SWIV 3D Assault' --inspect --cd-cue 'D:\Images\SWIV 3D Assault.cue'
```

Inspection checks the campaign table, required files, terrain resources
and movie headers. Missing or empty briefing captions produce a warning.
With `--cd-cue` the player also opens the binary image and reads the start
of each music track used by the menus and campaign. A nonzero exit indicates
a failed check. Check the reported file or track against the same edition.
Inspection does not verify pilot contents or full movie and audio playback.
An unfamiliar ID can indicate mixed or untested data even if inspection passes.

The original DOS campaign uses the base save folder. Other campaigns use
`campaigns/<id>` under that folder for pilots, settings, suspend slots and
clips. Check the ID if an existing pilot seems to be missing.

### SWIV 3D Assault (experimental)

The 1997 campaign adds eight missions after Mars. First Contact starts
with a scripted flight before handing over the Land Speeder. The Skimmer
can cross water. The new vehicles, scripted scenes, station exchanges and
final boss are still under development. Enhanced haze uses the campaign
fog colours. A missing optional loss movie is skipped.

## Mission replays

Open **Replays** during a mission. Use left/right on **Save replay**
or **Watch replay** to choose the recording length, then Enter/A to save or
watch. Both rows use the same selection. **Replays** on the main menu
lists saved campaign and practice recordings for the active rules and edition.

- **Last clip** is the default. Save replaces `last.osr` with up to about
  one minute of recent play.
- **Mission** saves the uninterrupted attempt so far as `mission-N.osr`
  using the zero-based mission number.
- **Auto full** also replaces that mission file when results appear, including
  after a defeat. Copy any recording you want to keep before another attempt.

Files go beside `settings.ini` or in its `arcade` subfolder. Restarting, loading a suspend or leaving
recordable gameplay starts a new recording. The native pause menu preserves
it. Save manually before quitting. Older input history is limited to 32 MiB.
If the attempt exceeds that limit you can still save the last clip.

**Watch replay** runs a silent, separate session and checks its final
mission state. Press Esc or Select/Back to stop early. Resume to return
to your live mission. The clip includes a snapshot with pilot data and
recorded controls. Keep it private and use the same build and game data.

To verify a clip without opening a window, run the following command with
your clip path. Include the same `--cd-cue FILE` if you used CD music.

~~~powershell
.\swiv3d_player.exe 'D:\Games\SWIV' --replay .\last.osr
~~~

Append `--frame 120 shot.ppm` to export the first recorded render at or
after update 120 to a new file. Add `--native-settings FILE` for enhanced
visuals. The export uses software rendering at simulation updates, so
interpolated display frames and host timing may differ.

## Alpha limitations

- A normal-inventory clear and carry into the next mission, and an
  uninterrupted run through all 17 missions, are unverified. Controlled
  boss, vehicle and successor tests cover selected later-game paths.
- Exact mixed audio, display and interrupt timing are still under
  investigation. XInput has injected-input coverage. Physical controllers
  need playtesting.
- The Windows x64 build uses Win32 by default. The optional SDL2 host
  supports Linux GLES and a separate Windows desktop OpenGL build. Handheld testing is pending.
- Further original shortcut, menu and presentation branches need coverage.
  Queued menu confirmation has the original four-draw guard. Editor input
  and cancellation follow their owner-specific rules.

For a bug report, include the version, Windows version, original data edition,
mission, craft, controller type, and steps to reproduce. Keep original files,
personal profiles and captures private.

[Build from source](BUILDING.md) | [Distribution notices](NOTICE.md)

The source/privacy and license review is recorded in
[docs/RELEASE_AUDIT.md](docs/RELEASE_AUDIT.md).

## License and credits

We used [DOS RE Harness](https://github.com/jckhng/dos-re-harness) to compare
OpenSWIV3D's game state, rendered frames and audio with captures of the
original game running in DOSBox-X. Neither tool is required to play.

Project-authored code and documentation use MIT. libsmacker retains LGPL 2.1
or later. Original game resources and trademarks retain their owners' rights.
See [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md).

Contributors can find source ownership, testing and release preparation in
[docs/DEVELOPMENT.md](docs/DEVELOPMENT.md).
