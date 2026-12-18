# OpenSWIV3D

OpenSWIV3D is an unofficial native reimplementation of SWIV 3D for DOS.
You need your own game files. The alpha.11 prerelease supports the
17-mission original and the 25-mission **SWIV 3D Assault** campaign.
See [tested editions](docs/INSTALL.md#check-a-game-directory) for the campaign IDs.

**[Download alpha.11 for Windows](https://github.com/jckhng/OpenSWIV3D/releases/tag/v0.1.0-alpha.11)** · [Build from source](BUILDING.md)

## Gameplay preview · alpha.10

[![Helicopter combat, buggy targeting and the Assault Land Speeder][poster]][clip]

[Download gameplay clip][clip] (MP4, 15 seconds, 8.2 MB, silent)

[poster]: https://raw.githubusercontent.com/jckhng/OpenSWIV3D/301136e33a3dd09f4a4941aa3210b133cc874273/OpenSWIV3D-preview.jpg
[clip]: https://raw.githubusercontent.com/jckhng/OpenSWIV3D/301136e33a3dd09f4a4941aa3210b133cc874273/OpenSWIV3D-alpha10-gameplay.mp4

## Play on Windows with alpha.11

1. Back up existing pilots and settings. Extract the entire
   `OpenSWIV3D-0.1.0-alpha.11-windows-sdl-x64.zip` package to a writable folder.
2. Open **OpenSWIV3D.exe**. Choose the original game folder, the Assault
   disc folder or both. Add a CD cue sheet if you want music. Select
   **Check and play**.
3. Choose **New campaign** and create a pilot. Use the arrow keys to fly
   and turn, comma and period to strafe, and Space to fire.

If OpenGL is unavailable, try `Play-Software.cmd`. The separate
`OpenSWIV3D-0.1.0-alpha.11-windows-x64.zip` package uses Win32 software rendering.
See [installation and CD music](docs/INSTALL.md) for the file checklist and launch options.

## New in alpha.11

Choose from eight native menu languages, manage pilots and replay completed
missions from **Mission records**. Arcade now offers checkpoint retries after
defeat. Enhanced Plus adds longer burning wrecks, directional sparks and
smoother terrain rendering. [See the changelog](CHANGELOG.md).

## Game modes and settings

Classic gameplay, original graphics and original timing are the defaults.
Press **Esc** or **Select/Back** at pilot selection to open the native menu.
Try **Practice** to drive or fly without affecting your campaign.
During a mission, press **Esc**, **Start** or **Alt+N** to pause and change
settings. **F1** opens the original DOS settings.

- **Modern** keeps the original combat rules and adds camera-relative steering
  and optional guides for objectives, pickups and repairs.
- **Arcade** adds assisted targeting, destruction bonuses and recovery saves.
  It uses separate pilots.
- Choose **Enhanced** graphics for 720p widescreen and smooth motion with
  any game mode. Change the game language under **Settings > Game language**.

## Guides

- [Game modes, assists and practice](docs/GAMEPLAY.md) · [Controls and camera](docs/CONTROLS.md)
- [Language, graphics and audio](docs/SETTINGS.md) · [Pilots, saves and replays](docs/SAVES.md)
- [Known limitations and bug reports](docs/GAMEPLAY.md#alpha-limitations) · [Changelog](CHANGELOG.md)
- [Development](docs/DEVELOPMENT.md) · [Testing](TESTING.md) · [Release audit](docs/RELEASE_AUDIT.md)

## License and credits

We used [DOS RE Harness](https://github.com/jckhng/dos-re-harness) to compare
OpenSWIV3D's game state, rendered frames and audio with captures of the
original game running in DOSBox-X. Neither tool is required to play.

Project-authored code and documentation use MIT. libsmacker retains LGPL 2.1
or later. Original game resources and trademarks retain their owners' rights.
See [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md).
