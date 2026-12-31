# Right-stick camera

Regular play defaults to Swivel / Rear view. Move the stick and release it to return. Hold an unassigned right-stick click to look behind you. To change the right stick in the main player, open Controls from the main menu or pause screen, then press Up once from the first binding. Left and Right choose the mode. A applies it for this session and B cancels. Each player on a split display has an independent setting. The setting lives outside saved layout and calibration slots.

The right stick still moves the pointer in menus. In a match, hold it sideways to glance and release to return. The original fighter camera keeps moving as usual. In fixed-angle modes the cyan notch marks the original picture centre. A glance does not aim a shot. Movement, facing, block direction, opponent selection and all six combat actions remain fighter-relative. A sound's bearing follows the original listener even when the view is turned. Shared speakers follow P1.

| Setting | Range |
| --- | --- |
| Swivel / Rear view | Look sideways or vertically. Hold the stick click for the reverse angle. |
| Evade / Jump | Sideways to evade, down to crouch and up to jump. |
| Original view | Authored fighter camera. |
| Flick look | Up to 18 degrees. Eases home in 280 ms after release. |
| Glance 18 deg | Up to 18 degrees to either side. Start here on a split display. |
| Glance 25 deg | More side coverage. A nearby robot can overlap the HUD. |
| Glance by FOV | Half of this player's horizontal field of view less ten degrees. About 33 degrees on a 16 to 9 screen at the original lens. |

Ctrl+F8 cycles camera choices in the solo player and standalone fight while a camera mode is selected. Fixed-angle glances use a 200 ms return. The control must return to centre after a camera cut, handoff or interruption. No stick click is reserved.

For automated comparisons, use `OPENBG_GLANCE=swivel`, `flick`, `off`, `18`, `25` or `cap`. Use `OPENBG_GLANCE_LEFT` and `OPENBG_GLANCE_RIGHT` to override separate split-screen seats. The engineering-only `55` and `hold` settings allow the player robot to leave the view. They are excluded from normal cycling. `OPENBG_GLANCE_TRACE=1` records the view transform, current command and existing target fields without requesting a new target. Use it in a test profile only.

## Regression checks

- Run the controller, view and seat queue tests. Apply opposing glances in a two-seat script, unplug one pad mid-glance and keep the partner moving. The absent player must issue no commands or camera input. The held replacement waits for radial neutral.
- Compare the same match from the same seed at 4 to 3 and 16 to 9. Preserve original camera position, actor facing, input history, selected target and timestamps, simulation state, random stream and audio. Test a camera cut while holding the stick.
- Inspect a target's health bar on the first turned frame and through return. Its screen position is adjusted on a copy of the displayed marker. The simulation and its world-to-screen callback keep using the authored camera.
- A fixed HUD element with the same horizontal centre as a marker is a specific regression risk. Check energy, score, labels and portraits. A tag already hidden by the original scripts cannot be recovered by this view offset.
