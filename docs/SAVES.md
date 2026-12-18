# Pilots, saves and replays

[OpenSWIV3D](../README.md) · alpha.11 prerelease

## Pilots and Continue

Use the window close button or Exit to save. The launcher stores original
campaign pilots in `%LOCALAPPDATA%\OpenSWIV3D\SWIV.CFG`.
Assault uses a separate [campaign folder](INSTALL.md#check-a-game-directory).
The player reads the original files in place.
Continue reloads the saved mission checkpoint from its beginning. A pilot who
has never cleared the first mission receives the start option on relaunch.

See [Arcade rules](GAMEPLAY.md#arcade-rules) for separate pilots and automatic retries.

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
This build writes version 12 suspends for Classic and Modern and version
13 for Arcade. Both include the mission statistics and camera state.
Versions 1–11 remain readable with their respective rules. Older saves
start tracking scenery, enemies and destruction chains on resume.
Keep separate saves if you switch to an older build.

[Mission records](GAMEPLAY.md#mission-records) are stored in
`mission-records.txt` beside the manual slots. Back up this file to keep
medals, personal bests and mission replay access.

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
