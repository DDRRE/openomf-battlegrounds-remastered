# Playing with a controller

Plug in at any time. **You can play immediately.** With one mapped controller the game selects it automatically. With several connected at launch, press Start on the one you want. Release the buttons and let both sticks centre. There is one local fighter. Keyboard directions take priority on each axis.

If the active controller disconnects, press **Start** on any available controller to take over. The integrated player also offers **Enter** to continue on keyboard and mouse. After choosing keyboard, connecting a pad leaves that choice in place until you select one. A fresh Start on another pad can switch the active controller outside the editor. The claiming press is consumed. Release held controls before playing. A controller retains its number until unplugged.

## Menus in OpenBG

Use the D-pad or left stick for buttons and lists. A chooses, B goes back and Start opens the in-game menu. A on the main menu defaults to Single Player. A on the pause menu defaults to Resume. Use the right stick as a cursor, A to click or drag a slider handle and the bumpers to scroll. In match rules, move the focus between rows, press Right to browse values and A to apply one. B returns to the rows. LB and RB change sections. Use the pointer for any mouse-only buttons. Text entry still uses the keyboard.

For optional adjustments, press **Up** from Single Player or Resume to focus **Controls**, then **A** to open it. Down returns to the original button. The top face button (Y on Xbox) also opens Controls for the pad that pressed it on the main or pause screen. In a fight it still performs its assigned action. The editor stays with its owner.

Choose **X** for Standard, **Y** for Split or **L3** for Pairs. Each preset replaces the draft button assignments and keeps calibration. Up/down selects a row and left/right changes it. RB shows moves with the displayed assignments. LB opens Profiles. Return to bindings and press A to apply for this session or B to cancel. Menu controls stay fixed. In online play the game may keep running under a menu.

### Testing and calibration

Press **Start** in Gamepad to test your draft layout, including A, B and both bumpers. The dots show raw stick travel, the grid shows the selected direction and the six action panels show the mapped inputs. Trigger markers indicate the press and release thresholds. Nothing in this test sends attacks or movement to your fighter. Press Start again to go back.

In Draft, Standard or Split, move the left stick forward from half to full travel. The signed stick preview scales the travel outside the release radius. Both positions can still read Forward because the fighter takes digital commands. A positive turn means right. A positive forward value means advance. D-pad directions override the stick for play.

If input is blocked, check the pad number and the release message. For example, **Release LT** means the left trigger is still registering. Check its travel with Test inputs. A joystick reported without a mapping needs SDL controller configuration. The game never guesses a button order for an unknown device.

Press **Back / Select** in Gamepad to adjust calibration. Use the D-pad to choose a threshold and change its percentage of total travel. Try Start to test the changes. X resets calibration, A keeps the edits in the draft and B undoes them. Apply the draft with A on the bindings page. Calibration lasts for the session.

Ordinary session adjustments follow the local player. For different thresholds on two similar controllers, load a named calibration from Profiles. These thresholds reset on disconnect. Check each replacement in Test inputs.

Movement starts at 48% and releases below 32% by default. Trigger actions start at 45% and release below 25%. The menu cursor ignores the inner 24% of the right stick. If drift prevents normal controls from activating, release the digital buttons and press Y at the main or pause menu. Calibration stays accessible so you can raise the resting thresholds.

### Optional local profiles

The player can keep four named slots when the launcher supplies an absolute `OPENBG_PROFILE_DIR`. Without a directory, settings remain in memory. Each slot contains a button layout and five thresholds. No hardware ID is stored. A name like BLUE or SPARE lets you distinguish identical controllers yourself.

1. Make your draft in Controls. Press **LB** for Profiles. Choose a slot with up/down. Left/right selects Both, Layout only or Calibration only. A new slot needs Both.
2. Press **X** to save. Left/right moves through the name, up/down changes a character, X makes a space and Y clears the name. A reviews and a second A confirms. B backs out. Saving leaves the current fighter unchanged. Cancelling the draft later keeps the saved file.
3. To load a slot, press **A** on it. Test the draft with Start, then A in Controls applies it. Loading a layout alone keeps your current calibration. Saving a layout alone preserves the calibration already stored in that slot. The same separation works in reverse.
4. When a controller using loaded calibration disconnects, its layout stays active. The replacement gets default thresholds until you load its own calibration. A pending overwrite closes on disconnect.

Only explicit saves write to `Gamepads/slot-1.txt` through `slot-4.txt` beneath the profile directory. An unreadable or newer slot cannot be overwritten here. If a change or write failure blocks a save, reopen Profiles and check the slot or choose another one. Game progress is separate.

### Comparing layouts without changing play

Inside **Test inputs**, press **Back / Select** to cycle through your draft, Standard, Split, Stick only, RT + stick and LT + stick. The last three are experiments inside this screen. They cannot be applied to the fighter. Press Start to return with your draft intact.

In the stick experiments, move the right stick to an upper corner for a punch or a lower corner for a kick. The side selects the limb. A jumps and B evades. A single stick cannot request both punches or both kicks this way. In the RT and LT variants, hold the indicated trigger before moving the stick to attack. The display calls an unmodified stick **Look** to show when the camera could have the input. The actual camera stays unchanged.

Try a pan, press the trigger with the stick still out, then centre the stick. Move it to a corner, release the trigger there and check the return to Look. The counter shows the time spent waiting for two centred samples after a change of role while the stick was deflected. The screen reports sample time, which excludes physical device and display latency.

## Right stick in regular fights

Regular play starts with **Swivel / Rear view**. Move the right stick to look and release it to return. Hold the stick click to look behind you. If the click has a combat assignment, that assignment wins. Open **Controls**, press Up from the first binding to select **Right stick** and use Left or Right to choose a mode. From Swivel, Left selects **Flick look**, another Left selects **Evade / Jump** and Right from Swivel selects **Original view**. Press A to apply for this session or B to cancel.

Flick left or right to look up to 18° sideways. Hold to keep looking. Release and the camera eases back over 280 ms. A quick full flick takes about 103 ms to reach its peak, even when you let go early. The tick above the fight points back to your usual view. Your camera still follows your fighter at the same elevation. Steering, attacks and sound direction stay with the fighter.

A launcher can set `OPENBG_GLANCE=flick` for regular fights. The existing Ctrl+F8 shortcut cycles Original, 18°, 25°, field-of-view limit, Flick look and Swivel. Movement Lab uses its own camera choice while active.

### Evade / Jump

To use RS for defence, open **Controls** and press Up from the first row to **Right stick**. From **Flick look**, press Left once to select **Evade / Jump**. Press **Start** for a live preview, then **Start** to return. Apply with **A** or cancel with **B**. To restore Flick look later, select Right stick, press Right once from Evade / Jump and apply.

| Right stick | Action |
| --- | --- |
| Left / right | Hold to evade on that side. A direct left-to-right or right-to-left switch is possible. |
| Down | Hold to crouch, even while the left stick is steering. |
| Up | Push once to jump. Steer with the left stick for a directional jump. Centre RS before the next jump. |

Push clearly past halfway. Diagonals leave the choice open until one axis dominates. Centre the stick to change axes. A brief sideways tap can end before a fighter starts stepping. Holding Up cannot queue a second jump. Timing and eligibility still come from your fighter.

An evade or crouch temporarily replaces left-stick direction. Turning resumes one input sample after release, so standing up cannot accidentally start a sidestep. A held D-pad or keyboard direction takes priority over these moves. Existing jump and duck buttons stay active. If one takes over, centre RS to rearm. Punches, kicks, trigger pairs and stick-click bindings keep their assignments.

`OPENBG_GLANCE=evade` assigns the stick to defence for this session. The stick still controls the menu cursor. Movement Lab starts in its own camera mode. Selecting Evade / Jump from Controls takes precedence over the lab while that option is active. Ctrl+F8 only cycles camera choices.

## Optional movement trial in Solo Practice

Start the full player with `--launch Practice` and set `OPENBG_PRACTICE_CONTROLS=flick` to try **Flick look** first. Use `OPENBG_PRACTICE_CONTROLS=look` for the earlier four choices starting at **Free look**, or leave the variable unset for ordinary play. The trial is limited to local, unrecorded Practice.

In **Flick look**, flick the right stick to glance around your fighter. Hold it to keep looking or release it to ease back over 280 ms. A quick full sideways flick reaches 18° in about 103 ms even if you released early. Vertical travel is about 7.6° each way. For a wider view that stays where you leave it, choose **Free look**.

Centre both sticks and release the D-pad and keyboard directions. Click **L3** to advance through these modes. A click while steering queues the change until you release. Click again before releasing to cancel it.

| Mode | Left stick | Right stick |
| --- | --- | --- |
| Flick look (optional) | Turn and advance as usual | Flick to glance, release to return |
| Free look | Turn and advance as usual | Look around your fighter |
| Strafe | Move sideways or forward relative to your fighter | Look around your fighter |
| Free movement | Start moving relative to the view when the stick engages | Pan without redirecting a held move |
| Original | Turn and advance as usual | Use the original camera |

In Free movement, hold forward and pan. Your path stays the same until you centre the left stick and press forward again. **The D-pad always uses the original directions.** Use it for deliberate turns and special moves. After using the D-pad or keyboard to take over movement, centre the left stick before moving with it again.

In any mode except Original, centre the right stick and click **R3** to follow a visible opponent. Click again or pan to release. If no rival is visible, the click resets the view. Following can end when a rival disappears. It never turns your fighter or aims an attack. If a stick click already has a combat binding, that binding wins.

**Try a side strike.** Hold the left stick right and press right punch, then try the opposite side. The original move recogniser still reads the direction you pressed. Even when the camera makes you travel towards an opponent, a sideways input can produce a side strike that misses. Centre the stick and compare a neutral punch. Existing animations can slide during sideways travel.

## Fighting

| Control | Standard | Split | Pairs |
| --- | --- | --- | --- |
| X / Y (west / north) | Left / right punch | Left / right punch | Left / right punch |
| A / B (south / east) | Left / right kick | Jump / evade | Left / right kick |
| LB / RB | Evade / jump | Left / right punch | Evade / jump |
| LT / RT | Left / right punch | Left / right kick | Both punches / both kicks |
| Stick clicks | Unbound | Unbound | Unbound |

**Pairs** sends both punches together while you hold LT and both kicks together while you hold RT. Use X or Y when a move needs one fist. Try forward + LT at close range for a throw. For Warlord, double-tap a direction yourself and press RT on the second tap. The game checks distance, timing and eligibility. To change just one trigger on a custom layout, edit its row instead of selecting a preset.

Up advances, down backs up and left/right turn. Both D-pad and left stick feed the game's eight directions plus neutral. D-pad wins over the stick. The stick uses a radial dead zone with separate engage and release thresholds. Triggers are digital actions with separate press and release thresholds. Duck and evade share one game action.

Try Split for separate fingers on the four limbs. For a side strike, press left with LB or right with RB. A punch by itself selects a limb. Close in, then press forward and both punches together to try a throw. For Jaguar, try back then forward with LB for a concussion bolt, or double-tap forward with RB on the second tap for a leap. For Warlord, double-tap up, down, left or right with LT and RT together on the second tap to change both weapons. The game still decides whether a sequence succeeds.

After a solo tournament loss, wait for **Press any key to continue**, release any held attack and press A. The tournament can choose different opponents. For a local two-player rematch, see [Play again](COUCH_RULES.md).

In **openbg-fight** hold Back (Select) and press Start to exit. This standalone player has no pause or bindings screen.

## Optional launch settings

Set `OPENBG_GAMEPAD=0` to disable controller support. Both ordinary players can start with a saved profile by setting `OPENBG_PAD_PROFILE` to 1, 2, 3 or 4. With no active pad at launch, only the layout loads. A later guest never inherits the saved thresholds. Nothing loads automatically just because a slot exists.

A launcher can set `OPENBG_PAD_DEFAULT=pairs` for unconfigured players. A selected profile or an explicit binding list takes precedence. Set `OPENBG_PAD_BINDINGS=split` or `OPENBG_PAD_BINDINGS=pairs` to select a preset explicitly. An explicit mapping overrides the saved button layout. To customize a layout, use comma-separated assignments, such as `x=rp,y=lp,ls=jump` for Standard or `split,rs=duck,lt=none` for Split. Use lowercase with no spaces. Invalid settings fall back to Standard.

- Buttons are `x y a b lb rb lt rt ls rs`. The last two mean stick clicks.
- Actions are `lp rp lk rk jump evade duck none pp kk`. The first four mean left/right punch and left/right kick. Use `lt=pp,rt=kk` to request both punches and both kicks on those triggers.
- For devices unknown to SDL2, use its `SDL_GAMECONTROLLERCONFIG` mapping support.

## Checks

Build the `gamepad-tests` target and run `ctest -R gamepad --output-on-failure` in the build directory. Virtual tests require SDL 2.0.14 or later. Configure `OPENBG_DATA_DIR` with your original Data directory for the additional move tests, or run `gamepad-tests "<Data directory>"`. These tests use virtual devices without opening video or audio. Headless and screenshot modes of both players leave controller support off.
