# Installation and game files

[OpenSWIV3D](../README.md) · alpha.11 prerelease

## Play on Windows

1. Extract the entire ZIP to a writable folder.
2. Locate the folder containing `GLOBAL.BD` and `DEMO.SLV`, or the disc
   folder containing `GAMEDATA` and `ANIMS`. See the [file checklist](#original-game-files).
3. Open **OpenSWIV3D.exe** or **Play.cmd**. Choose the game folder and,
   optionally, a CD cue sheet. Choose **Check and play** to validate and save.
   You can also drag a single folder onto **Play.cmd** or run it in PowerShell.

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
reuse it. Choose **Game folders** on the main menu to change paths. If a
saved installation prevents startup, run `.\OpenSWIV3D.exe --setup`.
Passing a single folder to Play.cmd replaces the list and clears CD music. These paths are private, saved beside the
original campaign's profile in `installation.txt`. Delete it to forget the paths.

## Use both campaigns

In **Game folders**, add the other edition in the second section. Each
edition can use its own cue sheet. Use **Campaign** on the main menu to
switch. Clear both fields in the second section to forget it.

For a temporary two-edition session, run the player directly.

```powershell
.\swiv3d_player.exe 'D:\Games\SWIV' --frontend --native-menu --alternate-game 'D:\Games\SWIV 3D Assault'
```

Use `--cd-cue FILE` and `--alternate-cue FILE` for the respective discs.
`--native-menu` and `--dos-menu` override the default starting menu.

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
| Assault | `7aa41bb8077f5626` | 25 | 17 |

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

### SWIV 3D Assault

The 1997 campaign adds eight missions after Mars. First Contact starts
with a scripted flight before handing over the Land Speeder. The Skimmer
can cross water. Exchange pads take control briefly while switching
vehicles. Enhanced haze uses the campaign fog colours. A missing optional
loss movie is skipped.

## SDL2 handheld development

The optional SDL2 host includes an indexed-color GLES 3.0 renderer targeting
H700/muOS at 640x480 and 60 fps. See [BUILDING.md](../BUILDING.md) for native
and AArch64 builds, the launcher and D-pad controls. Synthetic input
and offscreen pixel comparisons pass on the development host. Physical H700
driver compatibility and sustained performance remain unverified.

The separate H700 test kit includes `HANDHELD.md` for device testing.
