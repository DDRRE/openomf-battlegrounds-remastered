# Two local input seats

The local two-player window uses one controller inventory. Each client receives its own input and draws its own view. The ordinary one-player launch uses an independent inventory.

## Windows controllers

The Windows players and the two-player window call `pad::select_driver()` before SDL initialization. On one Xbox Series X pad, Windows XInput reported both triggers, both sticks and all requested buttons. The SDL2 default path reported only the triggers in the same physical test. The Windows preference now uses SDL's XInput backend with RawInput and Windows.Gaming.Input disabled. This leaves Linux and the headless host unchanged. A pad still has to reach neutral after selection or a focus change.

Set `OPENBG_PAD_DRIVER=sdl` to keep SDL's original preferences for a device that needs another backend. Explicit SDL environment variables take precedence over the new defaults. Use `OPENBG_PAD_DRIVER=xinput` to force all three preferences for this process. The startup log records the preferences, which do not guarantee successful button delivery. F3 in the solo player displays mapped inputs and accepted game commands.

Check a physical device using a fresh press and release of each face button, each trigger, D-pad Up and Start. Rotate each stick fully, then let go. X and LT should each issue a left punch in the standard combat layout. Test a second pad, a late connection and a forced disconnect independently. The automated tests use virtual controllers so they cannot certify platform driver behavior.

## One focused parent

Construct one `pad::Seats` on the SDL thread in the parent. Give it only that window's focus events. Do not enable SDL background controller input. The parent owns the handles and pumps events once.

```cpp
#include "pad_seats.h"

pad::Seats seats(true);
// Optional lobby choice with exactly one mapped controller.
// seats.pair_with_keyboard(0);  // keyboard P1, pad P2

// In each parent input interval
SDL_Event e;
while (SDL_PollEvent(&e)) {
    seats.event(e);
    // Handle window and keyboard events here as usual.
}
seats.poll();
auto first = seats.take(0);
auto second = seats.take(1);
```

Send each packet only to its corresponding client. Drain each seat independently without blocking on the other. Call `take` once per interval even if a client is waiting, disconnected or in a menu. Continue sending unfocused packets on focus loss. `seats.focus(false)` also supports an explicit suspension. Use `seats.focus(true)` only after focus returns.

- Two pads can join in either order. Fresh Start selects the first available seat. An occupied pad's Start stays with that player. Spare pads cannot displace a seated controller.
- `seats.prefer(i)` selects the destination of the next fresh Start. This also allows an intentional switch from keyboard to pad. A disconnected seat otherwise gets priority over an unused seat.
- Call `seats.cancel_preference()` on Cancel or when abandoning a switch. Unassigned controllers do not send B to another player's menu. The parent owns cancellation.
- Allow voluntary changes only during local setup with `seats.set_lobby(true)`. On explicit confirmation, `seats.vacate(i)` releases one occupied seat, including a keyboard seat. It clears the pending preference and the seat's input history. The partner keeps playing. The freed seat is empty with no disconnect banner. Keep the network identity unchanged. Clear any held keyboard and mouse state for that seat in the parent.
- After a vacancy let all Start buttons come up, then use a fresh Start or Enter to assign a player. Do not repeatedly run the optional keyboard pairing helper. Call `seats.set_lobby(false)` when leaving the local lobby. This also cancels outstanding preferences. Outside the lobby, while unfocused or for an empty or invalid seat, `vacate` returns false without changing ownership.
- On a fresh Enter for an empty or waiting seat, call `seats.use_keyboard(i)` and consume the key, its repeats and release. One keyboard and mouse belong together. Send their events and held state only to the designated client while focused. Clear them on focus loss, link loss or reassignment. Never let both clients independently poll global keyboard state.
- `seats.player(i).raw()`, `.blocker()`, `.number()`, `.waiting()` and `.owner_epoch()` are available. Use the receiving client's blocker and readiness when that client applies its own thresholds. Parent-local `sample()` is unnecessary for packet delivery.

## One receiver per player

Construct a receiver for seat 0 or 1 instead of opening a controller subsystem in each child. Keep it alive for that parent session.

```cpp
pad::SeatClient local(1);  // second client
local.enable_startup_config(); // optional, before the first receive
auto &controller = local.player();

// Receive each complete packet in order before the normal input tick
local.receive(second);
// On a local timeout or closed channel, call local.lost() immediately.

// Full client
pad_menu.tick(controller, app, elapsed_ms);
// Alternatively in the standalone fight loop, clear the previous
// commands, add this seat's keyboard input if selected, then call
// controller.merge(controller.sample(), world.input);
```

`local.keyboard()` reports the focused keyboard seat. Each player keeps independent bindings, calibration, device state, menu, neutral gate and right-stick samples. For an entirely in-process test, use `seats.player(i)` directly in each menu or fight loop instead of taking packets. Never pump the two player objects independently.

### Optional launch settings

Give each child its own absolute `OPENBG_PROFILE_DIR` and optional `OPENBG_PAD_PROFILE` (1 to 4) and `OPENBG_PAD_BINDINGS` (for example `split`). Call `enable_startup_config()` only in a child with its own launch environment. The default receiver ignores those variables. For two stand-ins sharing a process, leave the option off and use `local.player().configure("split")` or another explicit mapping on each receiver.

The first accepted packet loads the settings once. Explicit bindings override the saved layout. A selected slot supplies calibration only when that first packet identifies a controller. A keyboard, waiting or empty seat gets the layout alone. A later pad starts with standard thresholds. Changing owners or losing the transport clears loaded calibration while retaining the layout. Select calibration in Controls to apply it to a new pad. Focus changes and packet gaps on the same connection preserve calibration. The option never opens hardware or changes a saved file.

## Handoff rules

`SeatPacket` is a fixed-size same-build local message. It has no SDL handles or machine identifiers. It carries seat, sequence, ownership generation, session pad number, focus, keyboard and waiting state, raw SDL button and axis levels and up to 128 ordered changes. Button fields use SDL controller button positions. Trigger levels are SDL controller axis values, not separate button bits. The client chooses thresholds.

Wrong-seat and duplicate packets are ignored. On overflow, a sequence gap, a changed owner or a focus transition, the receiver discards incomplete edge history and requires neutral before gameplay. On a transport timeout, call `lost()` even if the window is still focused. Reject incomplete messages. Create a fresh receiver when restarting the parent and its sequence counter. Never send these local messages over the game's network connection.

## Checks

Run `ctest -R gamepad --output-on-failure`. The tests use SDL virtual controllers and two independent receivers. They cover both pad orders, both keyboard reservations, a spare pad, reclaims, a held trigger, rapid taps versus chords, focus, dropped and duplicated messages, timeout and overflow. These checks exercise the input interface. They do not establish a working two-window match, LAN play or the feel of physical devices.
