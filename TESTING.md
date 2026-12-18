# Windows alpha smoke test

On a separate Windows x64 system, extract the ZIP to a path with spaces and
leave the original game directory in a separate location. Use a fresh Windows
user profile for the test. Start without installing development tools or a
Visual C++ redistributable. Compare the ZIP hash with its entry in SHA256SUMS.txt.

    Get-FileHash -Algorithm SHA256 .\OpenSWIV3D-0.1.0-alpha.11-windows-sdl-x64.zip

First run the extracted player with the game folder and --inspect.
Test the 17-mission DOS campaign first. Record the 25-mission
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
    In Modern and Arcade, choose Ground > Camera. Park and pan 90 degrees.
    Release the right stick and push the left stick up. Check that the
    buggy turns towards the view without camera overshoot. Hold left
    and verify a single turn. Reverse, brake, interrupt a return and
    check R3. Save, reload and replay mid-turn. Select Vehicle and verify
    hull-relative steering with free look. Classic Drive retains the
    right-stick steering fallback. Check assisted tracking, lock expiry
    and reacquisition only in Arcade.
    Repeat the camera and reverse checks with the ski in Arctic 1, the
    Land Speeder in Assault ALIEN00 and the Skimmer in ALIEN03. Hold the
    sticks through the ALIEN00 opening and confirm control starts at the
    parked Land Speeder. Check a vehicle exchange clears the old view.
    In mission one, choose Twin stick and Heli + hover > Camera in Modern
    and Arcade. Pan while hovering, then hold forward and pan again.
    Check that the nose catches up without sideways drift at rest.
    Strafe, reverse, tilt and centre with R3. Enable Invert look Y and
    pull back to look up. Check the buggy too. Confirm that movement
    and pan are unchanged and that the setting survives a restart.
    Repeat with the hovercraft in Mars 2. Check the radar, repair
    guide and primary fire against the view. Try a mid-turn save and
    replay, then return to Standard and verify the original controls.
13. Open Tactical map. Cycle zoom with left/right, then at 1x press up to
    reveal both exchanges. Verify the cyan H and yellow square. Return with B,
    resume and check that no input leaked through. Check that collecting a
    visible pickup removes its marker.

14. Follow the [original file checklist](docs/INSTALL.md#original-game-files)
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

18. Select Modern and take damage in the buggy. Below 40% follow the
    radar cross. Below 20% check the distance and pulse. Disable flashing,
    approach within 12 tiles and check the world marker. Recover above 40%.
    Compare with Enhanced Plus at the same position and health.
19. On Save replay select Mission, play over a minute and verify playback
    from the start. Select Auto full and reach results. Verify that mission
    file with the [replay command](docs/SAVES.md#mission-replays).
    Check both editions separately.

20. Change graphics with a custom selection of Modern assists. Check that
    each toggle persists, and that enabling Classic disables all assists.
21. On Game mode, cycle left and right through all three modes. Check that
    the cursor stays on Game mode and no confirmation appears. Open the list
    and choose Arcade with Enter/A. Check that Continue uses Arcade pilots
    and that the original profile and slots are isolated.
    Test a chain of five credited destructions and collect a bonus repair.
    Compare the original pickup total before and after.
22. Drive for at least ten seconds above half health, then reach defeat.
    From Session, preview Retry and load it. Confirm position, inventory
    and active Arcade rules. Return to Modern and verify the original pilot.

23. Launch with --frontend --native-menu and --alternate-game. Create a pilot,
    pause with Start and change Controls > Invert look Y. Save without quitting.
    Return to the main menu, load the slot and check the camera.
24. Start practice in each available vehicle. Restart and return to the menu.
    Verify that pilots, manual saves and retry files are unchanged. Switch
    editions, check the practice list, then switch back and check Continue.
25. In a mission, cycle Classic and Modern both ways in Gameplay. Verify
    that the mode list offers only those two modes. In an Arcade mission,
    check that all three assists work and Back returns to pause. Confirm
    that only the main menu lets you enter or leave Arcade.
    Open Pilots / DOS menu and press Esc at pilot selection to return.
    In a mission hold Esc to open pause, release and press Esc to resume.
    Check that F1 still opens DOS settings and Esc backs out of them.

26. Import an English-only profile. In the DOS menu select French and reopen
    that pilot. Check that Language still highlights French. Start a native
    practice session with a different Game language, then restore Pilot default.
27. Watch the demo, set camera motion to zero and check that it freezes.
    Mute effects and navigate with the D-pad. Check for silence. Restore
    effects and confirm move, select and adjustment sounds. Pause on a moving
    vehicle and check that gameplay stays still.
28. With CD music, preview a save, switch slots quickly, load and return to
    the menu. Verify that an unrelated disc or a damaged save is rejected.
    Switch editions twice and confirm audio and pilot isolation.
29. In Assault, use Continue after First Contact and check the Land Speeder
    inventory. At a vehicle exchange, suspend during the lift, resume, then
    check the launch direction and controls. In the last mission, stay near
    the boss through a volley, drone launch and return. Destroy the core,
    then all three parts. Check the score, results and ending.

30. Repeat the menu checks with keyboard and controller. Use the setup
    language list and **Settings > Game language** to switch through all
    eight translations. Check the home, pause, retry and records screens
    at normal and enlarged text sizes. Verify that pilot names stay intact.
31. Work on copies of alpha.10 profiles and slots, including Arcade. Check
    Continue, resume, save to a different slot and reload. Confirm the old
    file's hash is unchanged. Play an alpha.10 replay through its final tick.
32. In both campaigns, enter Classic, Modern and Arcade. Check mission
    entry, movement, firing and returning home. On the ski, aim sideways
    and watch for missing terrain near the middle of the screen.
33. Check enhanced wrecks, impact direction and lingering smoke. Reduce
    flashes and camera motion to zero and repeat. Confirm reduced lighting,
    no camera kick and no impact rumble.
34. Clear a mission. Check its medal and score in **Mission records**.
    Repeat it and confirm independent bests and unchanged pilot progress.
    Check that practice, defeat and cheats do not add a record.
35. Set OPENSWIV3D_FRAME_STATS=1 before launching the SDL player. Measure
    at least one minute of Smooth gameplay at 1280x720 with Enhanced Plus.
    Record the renderer, refresh rate, average FPS and 95th percentile frame
    interval. Report loading and briefing transitions separately.

Record the package SHA-256, Windows version, data edition and result for each
step. Include controller and audio hardware if you used them.
