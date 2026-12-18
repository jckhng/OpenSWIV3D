# OpenSWIV3D 0.1.0-alpha.11

- Open OpenSWIV3D.exe to configure either or both campaigns and optional CD
  music. Return to Game folders to change the installation.
- Choose from eight languages for native menus. Rename and delete pilots
  from Manage pilots.
- Retry a recent checkpoint in Arcade after defeat. Mission records track
  best scores, times and medals and let you replay completed missions
  without moving your campaign checkpoint.
- Improve impact effects, burning wreckage, shadows and terrain stability
  in enhanced graphics. Fix a gap in the widescreen ski view.
- Improve Smooth frame pacing on Windows OpenGL. Occasional stalls remain.
  Back up pilots, settings and saves before upgrading from alpha.10.

# OpenSWIV3D 0.1.0-alpha.10

- Support the tested 25-mission SWIV 3D Assault campaign. Correct the
  First Contact handoff, vehicle exchanges, water handling and boosters.
  Restore the final boss's drone attack cycle and scoring.
- Choose Classic, Modern or Arcade from the Game mode list. Modern adds
  optional assists and camera-relative controls. Switch Classic and Modern
  during play. Choose Arcade at the main menu to load its separate pilots.
- Keep the cursor on the selected mode or campaign when pilots reload.
  Hide the gold objective diamond when the targeting reticle takes over.
- Start a campaign, continue a pilot, practise with a vehicle or switch
  between configured editions from the native menu.
- Press Esc at pilot selection, the DOS main menu or during play to open
  the native menu. F1 still opens the original settings during play.
- Adjust settings during play, including camera controls and inverted look.
  Choose the game language independently of the pilot's saved language.

# OpenSWIV3D 0.1.0-alpha.9

Windows x64 testing prerelease. Original presentation remains the default.

- Open the Assault disc folder or GAMEDATA directly. Check required data,
  optional briefing captions and CD music tracks with --inspect.
- Inspect installed campaigns and isolate unfamiliar data sets by content ID.
- Add experimental support for the 25-mission SWIV 3D Assault campaign,
  its CD music, movie sequence, Land Speeder and Skimmer.
- Save recent gameplay, watch a silent replay or verify and export a frame
  from the command line.
- Enhanced Plus adds mipmapped terrain, haze and staggered scenery detail
  changes. Smooth presentation compensates for late frame starts.
- Alt+N and controller Select/Back open shared settings in both hosts.
  XInput now shares mapping, deadzones, inversion and pilot entry with SDL2.
- Enhanced and Enhanced Plus provide two widescreen presets. Higher resolutions
  keep terrain textures aligned during camera motion.
- Keep targeting and objective rings aligned in widescreen and clip pickup
  lines at the edges of enhanced views.
- New settings and the Balanced mix use 10% CD music and 100% effects.
  Saved levels are preserved. The Original mix restores full volume for both.
- Twin stick enables analog movement and strafing on the left stick, turning
  on the right, RT for primary fire, LT for special and LB/RB for weapon cycling.
- Ground controls add left-stick steering and braking under throttle for the
  buggy and ski. Drive + aim lets the right stick direct primary fire.
- The paused tactical map shows current objectives, pickup locations and
  vehicle exchanges. Zoom and toggle station visibility with the D-pad.
- Smooth interpolation, object rendering and the HUD reuse the game's fixed
  slot numbering to avoid per-entity allocations. Smooth playback rechecks
  presentation deadlines after simulation work.
- Textured terrain at higher resolutions keeps the same grid during turns and
  samples every terrain row across the draw distance. Banked turns now keep
  visible terrain below a ridge covered. Enhanced terrain and models use
  per-pixel depth testing for intersecting foliage, buildings and pads.
- Smooth OpenGL presentation reuses command buffers and requests adaptive
  VSync where supported. Briefings skip elapsed scanlines from earlier play.
- Play.cmd and Play.sh remember the game and optional CD location locally.
- The mission pause screen adds restart and three suspend slots with previews.
  Slot one reads the previous save format. Back up saves before testing.
- High combat effects add rotor wash, follow-up explosions, persistent
  wreckage, impact audio and SDL2 controller vibration. Suspend format 4
  retains destruction sites and reads previous versions.
- Fix a vehicle exchange lock at the western First Contact station and
  overlapping shadow edges at enhanced resolutions.
- The Windows SDL2 ZIP includes OpenGL and software launchers. A separate
  Windows ZIP uses the Win32 software host. Both packages link the C/C++
  runtime statically, including the movie decoder.

Physical controller and H700 testing, clean installation, broader audio
and timing checks and earned normal-inventory progression remain open.

# OpenSWIV3D 0.1.0-alpha.8

Windows x64 testing prerelease. Supply your own original SWIV 3D files.
Use Play.cmd with the installed game directory and optionally its CD CUE.
Keep backups of existing pilots and settings before testing.

## Optional enhancements

- Use the Native menu for independent music, effects and master levels,
  fullscreen, smooth presentation, HUD and text sizes, and camera and flash controls.
- Select 640x480, 1280x960 or 1280x720 widescreen, longer draw distances,
  distance fog, combat effects, warm lighting and textured replacement trees.
- Load an external scenery pack at launch. Resume keeps the selected pack.
- Suspend a mission and resume it after restarting the game. This slot is
  separate from the original pilot checkpoint used by Continue.
- Build the optional SDL2 host with OpenGL ES on Linux for controller
  configuration and handheld testing.

Original settings remain the defaults. Gameplay retains its original tick
rate. The renderer now caches terrain lookups, avoids unused depth work,
expands the palette once per software frame and reduces GLES batch overhead.

## Test scope and open checks

The candidate targets Windows x64. Automated checks cover software and
offscreen GLES rendering, recorded DOS frames, controlled audio, settings,
suspend and resume, save and reload, Continue from a supplied checkpoint,
and death and retry. Validation uses selected scenes and scripted inputs.

Earned first-mission clearance and uninterrupted completion of all 17
missions with normal inventory remain unverified. Timing varies with the
host. Smooth mode targets 60 fps and can miss frames. Physical controllers,
a clean Windows installation and H700/muOS hardware require further testing.
Keep the experimental handheld test kit separate from the Windows release.

## Candidate files

- `OpenSWIV3D-0.1.0-alpha.8-windows-x64.zip`
- `OpenSWIV3D-0.1.0-alpha.8-source.zip`
- `SHA256SUMS.txt`
- `release-index.json`

# OpenSWIV3D 0.1.0-alpha.7

Prepared on 15 November 2026 as a public Windows x64 testing alpha.

This revision extracts private frontend input handlers and bounded mission
initialization methods. Controller defaults use named device kinds and button
scans. Added regressions cover raw-key ownership, menu confirmation timing,
default controller records, custom mapping reload and legacy profile fallback.
The controller-default enum/integer compiler warning is resolved.

Source and Windows archives are prepared locally for testing.
Public Git history uses the owner-approved GitHub noreply identity.
Project-authored source and documentation use MIT. The decoder retains
its LGPL 2.1-or-later license.

## Release files

- `OpenSWIV3D-0.1.0-alpha.7-windows-x64.zip`
- `OpenSWIV3D-0.1.0-alpha.7-source.zip`
- `SHA256SUMS.txt`
- `release-index.json`

Users supply an original SWIV 3D installation. CD music requires the user's
CUE and referenced BIN image. See README for launch commands and controls.

## Implemented scope

Original opening movies, animated pilot/menu presentation, setup and keyboard
remapping lead into native mission simulation. Combat includes enemies,
pickups, upgrades, special weapons, vehicle changes and bosses. Campaign
dispatch covers seventeen missions, results, checkpoint profiles and ending
presentation. Windows supports keyboard, mouse and XInput adapters.

The portable player builds independently of the reverse-engineering tools.
Linux supports the core and headless replay. `--final-only` retains compact
replay captures while executing every update and render.

## Validation

- Independent source builds pass eleven synthetic CTests on each of Windows
  and Linux, plus original-resource movie and retained-session checks.
- The extracted Windows player passes save/reload across processes and
  Continue from a declared compatible later-mission checkpoint.
- The fixed normal-inventory recording reaches first-mission death.
  Menu navigation then restarts the mission in the same process, with working
  movement/fire. Reloading the death profile in a further process also passes.
- Fixed original comparisons cover selected startup, menus, gameplay,
  vehicles, bosses and ending routes. Controlled audio comparisons pass
  within their recorded boundaries.
- Maintenance comparisons cover 111 menu frames, ten modal frames and the
  controlled first mission frame. The 105504-frame controlled audio replay
  has zero differing stereo samples.
- The owner reports first-mission play through death with no fault found
  and original-like music/effects balance.

## Open checks

- Earned first-mission clearance with normal inventory and uninterrupted play
  through all seventeen missions remain unverified. The existing fixed
  recordings do not clear the first mission with the starting loadout.
  Later Continue coverage uses a supplied checkpoint.
- Desktop input delivery, window-close saving and a separate clean-Windows
  installation need further checks. Short automation taps at pilot selection
  produced no visible transition during the latest desktop attempt.
- Physical controllers retain injected-input coverage. Broader controls,
  vehicle/beam rendering and presentation branches need further coverage.
- Cold autonomous movie handoff audio alignment and physical IRQ/VGA/CD
  timing retain measured differences or coverage limits.

Record the version, Windows version, original data edition, mission, craft,
controller and reproduction steps when reporting a problem. See TESTING.md
for the interactive smoke procedure.
