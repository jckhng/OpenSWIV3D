# Menus and gameplay

[OpenSWIV3D](../README.md) · alpha.11 prerelease

## Native host options

Opening the Windows player without arguments starts the native main menu.
A direct launch with a game path in Classic starts the original menus. Press **Esc**, **Alt+N** or **Select/Back** at the original pilot
selection or main menu to open it. Choose **Original DOS menu** to return.

- **New campaign** creates a keyboard pilot compatible with twin stick.
  Type a name and press Enter or pick letters with the D-pad and A.
  X erases a letter. Select **Start** to launch.
- **Manage pilots** renames or deletes pilots, including completed ones.
  Deletion removes the pilot and its checkpoints. Manual saves and shared mission records remain.
- **Continue** lists active pilots. **Load save slot** and **Replays** also
  work directly from the main menu. Click to select, scroll to move between
  rows and right-click to go back.
- **Practice** starts a mission with a temporary pilot. Choose Helicopter,
  Buggy, Ski or Hovercraft. Assault also offers Land Speeder and Skimmer.
  Practice leaves campaign pilots, manual saves and Arcade retries alone.
- **Game mode** changes the rules. **Campaign** switches between two
  configured editions in the same window. Each keeps its own preferences
  and progress. The selected mode carries across the switch.

See [installation](INSTALL.md#use-both-campaigns) to configure both editions.

## Mission records

Choose **Mission records** on the main menu to see completed missions.
Select one to review the medal and personal bests. **Replay mission** uses
a temporary pilot with the mission's starting inventory. It can improve
your records without advancing or replacing your campaign. Vehicle practice,
losses and cheat-mode missions do not unlock records.

Existing pilots unlock earlier missions immediately. Personal bests and medals
start with this build. Each edition keeps separate records for
Arcade and for the shared Classic/Modern rules. Pilots using the same rules
share records. Best score, fastest time, destruction, enemies, secrets and
longest chain can come from different attempts. Destruction measures your
share of the mission's destructible scenery. Enemies count separately.
The chain resets after three seconds without a credited destruction.

Medals reward a single completed attempt. The highest earned medal stays.

| Medal | Requirement |
| --- | --- |
| Bronze | Clear the mission |
| Silver | Chain 3, destroy 50% of scenery, or find all secrets on a mission with secrets |
| Gold | Chain 6, destroy 80% of scenery, or combine all secrets with a chain of 3 |

## Pause and change settings

During a mission press **Esc**, **Start**, **Select/Back** or **Alt+N** to pause.
Choose Controls, Graphics, Audio, Gameplay or Accessibility directly. From
the main menu these pages are under **Settings**. Use arrows or the D-pad
to navigate, left/right to adjust, Enter/A to select and Esc/B to go back.
Settings apply and save immediately. Press Esc at the pause menu to resume.
The main menu runs the installation's demo in the background. Set
**Accessibility > Camera motion** to zero to freeze it. The pause menu
shows a still frame. Navigation sounds follow the master and effects levels.

See [language, graphics and audio](SETTINGS.md) and [vehicle controls](CONTROLS.md).

## Game modes

On the main menu, highlight **Game mode** and press left or right to
cycle through all three modes immediately. Enter/A opens the list instead.
Use the arrows or D-pad to highlight a mode, then press Enter/A to apply
it or Esc/B to go back. Arcade loads its own pilots automatically.

| Mode | Rules and assists | Pilots and saves |
| --- | --- | --- |
| Classic (default) | Original rules and HUD | Shared with Modern |
| Modern | Original combat rules, camera-relative ground steering and three optional HUD assists | Shared with Classic |
| Arcade | Modern controls and HUD, camera-assisted targeting, destruction bonuses, ground armour and recovery saves | Separate for each edition |

During play, **Gameplay > Game mode** switches immediately between Classic
and Modern. Enabling an assist in Classic selects Modern. Arcade uses
separate pilots, so enter or leave it from the main menu. During an Arcade
mission, **Gameplay** still lets you adjust all three HUD assists.
Save before returning to the main menu if you want to resume later.

### HUD assists

**Objective guide** adds the distance in map tiles to the target selected by
the original compass. Within 20 tiles, a small gold diamond marks the
target until the targeting reticle appears on it.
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

### Arcade rules

With Camera or Vehicle ground controls, hold fire to select a nearby enemy
or destructible objective in the direction you are looking. Pan to change
targets. Keep firing as the camera returns to track the same target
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
  Choose **Retry checkpoint** after defeat to resume that attempt. A quick
  second defeat offers the same checkpoint. **Restart mission** restores
  the starting vehicle and inventory. **Main menu** returns home and
  **View results** continues through the original results sequence.
  If you die before a safe point, the previous file remains available under
  **Load save slot > Retry**. Check its preview before loading. The defeat
  menu only offers a checkpoint from the current attempt.

Arcade uses an `arcade` subfolder for its pilot file, manual slots, retry
checkpoint and replays. Each edition keeps its own settings. Classic and
Modern cannot load Arcade snapshots, and vice versa.

## Tactical map

Open **Tactical map** from the pause menu with Esc, Select/Back or Alt+N.
The map centres on your vehicle, with north up and a white heading line.
Left/right or A cycles 1x, 2x and 4x zoom. Up/down switches between discovered
and all available vehicle stations. A cyan H marks a helicopter and a yellow
square marks a ground vehicle. Green crosses show nearby or previously spotted
pickups still on the map. Orange diamonds show the current objective group.
B or Esc returns to pause. Discovery resets on mission load, restart or
resume from a slot and does not change the save format.

## Test later missions

At New Player, enter `SWIV!AndLetDie`, press Enter, then enter an ordinary
pilot name. Choose Test Levels from the main menu. F12 opens the original
three-page equipment menu during test play. Test Levels resets inventory for
each mission and follows the original test-mode profile rules.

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
