# Language, graphics and audio

[OpenSWIV3D](../README.md) · alpha.11 prerelease

Press **Esc**, **Alt+N** or **Select/Back** at pilot selection and choose
**Settings**. During play, press **Esc** or **Start** to open the pause menu.

## Game language

On the native main menu choose **Settings > Game language**. Left/right
cycles through the translations in the selected edition. The override
applies to campaigns started or continued from this menu and to practice.
It leaves pilot preferences alone. Loading a save keeps its recorded language.
Native menus update immediately. The Windows folder picker also has a
language selector. The original DOS menus and mission text use the installed
translations. Native menus reuse matching labels from the installed game
and add translations for new options.

**Pilot default** uses the pilot's own language for campaigns. To set it,
open **Original DOS menu**, select the pilot and choose **Setup > Language**.
The original and Assault data sets tested here include English,
French, German, Spanish, Italian, Polish, Czech and Portuguese. The game
checks the installed text tables even when an imported configuration hides
some languages. No configuration edits are required.

To contribute a correction, edit `reimplementation/translations/menus.tsv`
in UTF-8, keeping the English key and all eight tab-separated columns.
Rebuild with CMake and run the native menu tests. The game font supports
DOS code page 852 for Polish and Czech and 850 for the other languages.

## Graphics presets

**Graphics** and **Gameplay** are independent. You can use original graphics
with Modern assists, or Enhanced Plus with Classic gameplay.

| Graphics | Resolution | Motion | Range | Fog | Effects, lighting and scenery |
| --- | --- | --- | --- | --- | --- |
| Original | 320x400 | Original | 1x | Off | Original, lights off |
| Enhanced | 1280x720 | Smooth | 1.5x | On | Low |
| Enhanced Plus | 1280x720 | Smooth | 2x | Haze | High |
| Handheld | 640x480 | Smooth | 1x | Off | Original, lights off |

## Audio and display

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

## Motion, resolution and draw distance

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

At higher resolutions, textured terrain uses every map row and a fixed
triangle grid. Detailed terrain and model vertices share the fractional
camera position so landing surfaces stay aligned while turning. Vehicle
shadows check ridge depth across their width. Extended and Far include
objects near the corners of a widescreen view.
Original-resolution rendering follows the recovered DOS raster path.

Resolution and distance can be combined with Smooth (60 fps). Higher resolutions
increase software-rendering cost. Start with 640x480 for the 60 fps target.
Both 1280x720 and 1280x960 can exceed that budget in demanding scenes.

## Terrain and fog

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

## Combat effects and lighting

Native > Display > Combat effects on Windows and the Combat effects row in
SDL2 Native Options select Original, Low or High. Enhanced effects add layered
fire and smoke, impact sparks, dust and tumbling, terrain-bouncing fragments.
The original artwork supplies the fire and smoke. The flash control also
scales enhanced fire and sparks.

High also adds rotor dust over land and spray over water during low helicopter
flight. Destroyed scenery leaves scorch marks and fragments at the 16 most
recent sites. Shading gives the marks a crater rim without changing terrain
height or collisions. Large wrecks can burn for ten seconds. Secondary
blasts, lingering smoke and directional sparks use the existing particle
budget. Set lighting to High for a fading glow. Nearby destruction adds a
short sound, a small camera kick and vibration on compatible SDL2 controllers.
Camera motion scales the kick and rumble together. Set it to zero to disable
both. These effects do no damage.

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

## Scenery and asset packs

Native > Display > Scenery on Windows and the Scenery row in SDL2 Native
Options select Original, Low or High. Low and High enable the built-in
textured broadleaf and conifer trees with cutout foliage. Low uses
simplified meshes. High switches to simpler meshes at distance. Original
and Handheld presets select Original.

External packs can replace model meshes, model texture tiles and flame/smoke
effect frames. Select a directory with `--asset-pack DIRECTORY`, then choose
Low or High scenery. Omitted resources use the installed game's artwork.
Pack geometry uses the original actor transforms and collision data.
See [Asset packs](ASSET_PACKS.md) for the manifest and file formats.

## Accessibility

Native > Accessibility on Windows provides HUD and text sizes of 100%, 125%
and 150%, plus camera motion and flash levels from 0% through 100%. SDL2 builds
provide the same settings under Native Options > Accessibility. Long menus and
labels fit their available space. Enlarged inventories show an overflow icon.
Camera motion scales banking, chase-camera drift and ground-effect excursions.
Flash intensity scales model hit flashes and terrain lighting, including ground pulses.
All four defaults are 100%.

## Preferences

Windowed size/position, fullscreen, scaling, motion, resolution, draw distance,
accessibility settings and output levels are saved on normal exit in `%LOCALAPPDATA%\OpenSWIV3D\settings.ini`. Pilot data uses `SWIV.CFG`.
The host pauses its clock while native menus or window resizing are active.

For an isolated preferences file, launch the player directly with
`--native-settings FILE`. This option applies to interactive playback.
