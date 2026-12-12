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
