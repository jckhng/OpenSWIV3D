# H700 / muOS hardware test

This experimental kit requires 64-bit ARM Linux, SDL2, an OpenGL ES 3.0
driver, a working audio device and your own SWIV 3D installation. It has
no bundled SDL or firmware libraries. Driver and runtime compatibility
on physical hardware are pending.

1. Extract into a fresh writable directory that allows execution. Keep the
   player, decoder library, h700.ini and both scripts together. If necessary,
   run `chmod +x swiv3d_player` in that folder.
2. Put your original files in `game/` beside the player. Use the original
   uppercase filenames, including GLOBAL.BD, SOUNDS.BD, SWIV.CFG and ANIMS.
   Alternatively pass the game directory as the first argument and the
   optional CD CUE path as the second.
3. From the kit directory run `sh ./Test.sh` in your device's SDL environment.
   For ordinary play run `sh ./Play.sh`. First launch creates settings
   in userdata. Existing preferences take priority over h700.ini.
4. Confirm movies, the moving menu background, sound and name entry.
   Use Select/Back for Native Options. Start with the H700 preset at
   640x480, smooth motion and original distance. Choose Keyboard in the
   game's pilot setup for D-pad controls.
5. Play for at least five minutes. Turn, strafe, fire and trigger explosions.
   Check for stalls, tearing, input delay and audio dropouts. Confirm
   Select/Back opens settings without activating a game command. Suspend
   during a mission, relaunch, resume and confirm movement and audio.
6. Exit normally. Record the device model, firmware, settings, session length,
   and any issues. The test log in userdata contains the GPU driver and
   short windows of presentation rate, 95th-percentile and worst frame
   intervals in milliseconds. Compare steady gameplay with the 16.67 ms
   target separately from loading, menus and movies. Reports measure time
   between completed host presentations. They cannot verify panel scanout.

If startup fails, inspect the log. A missing library requires a compatible
runtime or a rebuild against the firmware SDK. To isolate graphics issues,
change `renderer=gles` to `renderer=software` in userdata/settings.ini.
Review logs for local paths before sharing. Keep personal profiles,
suspend files and original resources private.
