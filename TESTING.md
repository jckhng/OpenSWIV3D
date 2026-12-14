# Windows alpha smoke test

On a separate Windows x64 system, extract the ZIP to a path with spaces and
leave the original game directory in a separate location. Use a fresh Windows
user profile for the test. Start without installing development tools or a
Visual C++ redistributable. Compare the ZIP hash with its .sha256 file.

    Get-FileHash -Algorithm SHA256 .\OpenSWIV3D-0.1.0-alpha.9-windows-sdl-x64.zip

First run the extracted player with the game folder and --inspect.
Test the 17-mission DOS campaign first. Record the experimental 25-mission
Assault campaign separately if available. A successful inspection checks
the data and loader. Continue with the interactive checks below.

1. Run `Play.cmd` with the game directory. Confirm the introduction plays
   and pilot selection opens.
2. Create a keyboard pilot, start a new game and let the first mission draw.
   Confirm that the image stays visible, the helicopter responds, and firing
   produces a visible shot and audible effect.
3. Close the window. Confirm that `%LOCALAPPDATA%\OpenSWIV3D\SWIV.CFG`
   was created. Relaunch, reselect the same pilot and start the mission again.
   A pilot who has never cleared the first mission receives the start option.
4. With a pilot that has a later-mission checkpoint, close and relaunch, then
   use Continue. Confirm that it loads that saved mission from its beginning.
   Record whether the checkpoint came from play or a supplied compatible CFG.
5. Die during a mission, acknowledge the Game Over panel, then start or Continue
   with the same pilot. Confirm that mission initialization and controls work.
6. Confirm that the original `SWIV.CFG` is unchanged. Try the optional
   CUE path and record whether CD music plays if the image is available.

7. Relaunch Play.cmd without arguments. Check the remembered installation.
   Repeat with a different folder or without a CUE and check the new paths.
8. In fullscreen, open Alt+N and choose Enhanced and Balanced. Confirm that
   switching graphics preserves audio and changing the mix preserves master.
   Repeat with a controller and check that closing the menu does not fire.
9. Save into slot two. Relaunch, check its preview, load and fly. Cancel a
   restart, then confirm it. Check movement and audio, then verify slot one
   was preserved and a cancelled overwrite left slot two intact.
10. With a Keyboard pilot and a mapped controller, strafe and move with the
    left stick while turning with the right. Check RT for fire, LT for special,
    LB/RB for weapon cycling and X/Y for strafing. Disconnect and reconnect.
    Switch to Pilot and verify the old bindings. Reload and check the selection.
11. In Enhanced Plus, fly toward a ridge and turn slowly in both directions.
    Bank in both directions. Watch the slopes for black triangles and the
    crest for sudden shape changes.
12. In mission three, steer and accelerate the buggy with the left stick.
    Hold X at full throttle, then release it. In Controller > Ground, try
    Drive + aim, steer left while aiming right and check the radar and shots.
    Release the right stick to centre fire. Compare with Classic steering.
13. Open Tactical map. Cycle zoom with left/right, then at 1x press up to
    reveal both exchanges. Verify the cyan H and yellow square. Return with B,
    resume and check that no input leaked through. Check that collecting a
    visible pickup removes its marker.

14. Follow the [original file checklist](README.md#original-game-files)
    in a fresh folder for each edition. Run `--inspect` and record the data ID.
    Expect 17 missions and 14 movies for DOS, or 25 missions and 17 required
    movies for Assault. The tested Assault disc reports 18 with `LOSE.SMK`.
    Test the installed layout and the disc layout with `GAMEDATA` and `ANIMS`
    side by side. Check that selecting the disc root and `GAMEDATA` returns
    the same ID, and that `--inspect --cd-cue FILE` accepts the matching CD.
    Check the first briefing has captions with the `.SCR` files in place.
    Start a new pilot with the matching CUE. Confirm
    the original pilot stays unchanged. Check Continue into First Contact,
    automatic handoff to the Land Speeder and Skimmer water travel. Enter
    the western exchange from the west and verify you can drive away. Check
    suspension and resumption in both vehicles. Check both outcomes of
    Rough Justice. Record controlled results separately from earned clears.
15. Fly for over 30 seconds. Open Select/Back, Save replay and Watch replay.
    Wait for verification. Resume and check position, inventory and input.
    Save another clip, interrupt playback with Esc and resume again.
16. At 720p turn slowly near trees and fly across a ridge. Compare Point,
    Bilinear and Mipmapped for shimmer and frame time. Compare On and Haze
    for distant scenery transitions. Check HUD clarity and water motion.

17. For the Windows SDL2 build, start with Play.cmd and repeat with
    Play-Software.cmd. Confirm both launchers find the same pilot after
    relaunch and that both can load a suspend saved by the other renderer.

Record the package SHA-256, Windows version, data edition and result for each
step. Include controller and audio hardware if you used them.
