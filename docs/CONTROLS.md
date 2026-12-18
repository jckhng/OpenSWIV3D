# Keyboard and controller setup

[OpenSWIV3D](../README.md) · alpha.10 prerelease

## Keyboard

Create a pilot, choose Keyboard and use the bindings shown in Setup.
The default keyboard uses the arrow keys to fly and turn, comma and period to
strafe, and Space to fire the primary weapon. Press **Esc** to open the
native pause menu. Press **Esc** again at the top level to resume, or choose
**Main menu** to leave the mission. **F1** opens the original DOS settings.
The **Pause** key opens the original pause panel and a fresh key resumes.

Hold keypad minus or plus during play to resize the viewport.

## Controller setup

Press **Start**, **Select/Back** or **Alt+N** during a mission to pause.

Win32 and SDL2 support the same in-game controls. Use up/down to select,
left/right to adjust, A/Enter to activate and B/Escape to return.
Mission clocks and gameplay audio pause while the menu is open.

The Controls submenu configures each gameplay action, left/right stick
deadzones and independent inversion for both axes of each stick. Turn on
**Controls > Invert look Y** to pull back to look up and push forward to
look down on all camera-enabled vehicles. Left/right cycles bindings,
including None.

## Twin stick

**Twin stick** is the default for XInput and SDL2 mapped controllers, including
when the pilot uses Keyboard. Push the left stick forward or back to move,
left or right to strafe. Turn the helicopter with the right stick.

| Twin stick control | Action |
| --- | --- |
| RT or A | Fire |
| LT or B | Special |
| LB / RB | Previous / next weapon |
| X / Y | Strafe left / right in flight. X brakes in Drive modes. |

For the buggy, ski, Land Speeder and Skimmer, choose **Controls > Ground**
while using Twin stick.

- **Camera** (Modern and Arcade default) and **Vehicle** select
  [ground steering](#ground-steering) on all four vehicles.
- **Drive** (Classic default) steers and accelerates with the left stick.
  The right stick also steers when the left stick is centred horizontally.
  Hold X to brake in Drive, Camera or Vehicle. This follows Strafe left.
- **Drive + aim** reserves right stick X for aiming primary fire up to 90
  degrees either side. The dotted line on the radar shows the offset.
  Release the stick to fire forward. Specials retain their original behavior.
- **Classic** keeps the previous right-stick steering and brake behavior.

Choose **Controls > Stick layout > Pilot** for the original axis assignments,
shoulder strafing and X/Y weapon cycling. Custom button mappings are preserved.
Reset controls restores Twin stick. Settings version 17 moves the old
default Start binding from Abort to native pause. Back up your settings before switching back to an older build.

## Helicopter and hovercraft camera

In Modern or Arcade with Twin stick, choose **Controls > Heli + hover > Camera**.
The default is **Standard**. Classic and Pilot always use Standard.

Pan and tilt with the right stick. The craft turns to face the view
and the camera holds its direction when you release the stick. Push the
left stick up to fly towards the view, down to back away, or sideways to
strafe. Click R3 to centre the view on the nose and reset tilt unless R3
has another binding. The radar and repair guide turn with the view.

Primary fire follows the horizontal camera heading while the nose catches
up. Tilt only changes the view. Arcade also assists primary fire against
nearby visible targets in that direction. Specials keep their usual controls.

## Ground steering

Modern and Arcade default to **Controls > Ground > Camera** with Twin
stick. This applies to the buggy, ski, Land Speeder and Skimmer.
Pan or tilt with the right stick. When parked, the view stays where
you leave it. Push up on the left stick to turn and drive towards that
view. Push left or right to head towards that side of the screen. The
vehicle keeps its turning rate and momentum. Hold the stick steady to keep
your chosen course, even as the camera comes back behind the vehicle.
Change stick direction or release and push again to pick a new course.

Pull back to reverse. While moving, release the right stick to let the
camera return after a short pause. Click R3 to recenter unless you have
rebound it. Select **Vehicle** to steer relative to the vehicle while keeping
the orbit camera. Modern retains the original primary fire direction.
