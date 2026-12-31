# Reviewing the player changes

These are source-build options for maintainers and testers. The menu player, the standalone fight, the two-player parent and the headless match host are separate executables. Start with a matching build of all four in one directory.

**Compatibility.** This tree advertises protocol 4. Both peers must agree on the protocol, game data and add-ons. The protocol change distinguishes two players using the same fighter. It also covers their statistics and child objects. Keep that change together on the host and clients. Network tests should include two identical robots with different health histories.

## Build the player targets

Use the toolchain, game data and dependency setup from the [upstream build instructions](../UPSTREAM.md#building). Point `DATA` at the Data directory in your installation with the sibling Engine directory available. Here is a shell example for a single-configuration generator.

```sh
cmake -S engine -B build/player -DCMAKE_BUILD_TYPE=Release \
  -DOPENBG_PLAYERS_ONLY=ON -DOPENBG_RELIT=ON \
  -DOPENBG_AUDIO_EXTENSIONS=ON -DOPENBG_DATA_DIR="$DATA"
cmake --build build/player --parallel
ctest --test-dir build/player --output-on-failure
```

Use a second build directory with the last two features set to OFF to test the minimal player path. `OPENBG_PLAYERS_ONLY` skips editor dependencies. The [host build](../deploy/match/README.md) can also omit SDL and graphics libraries. The full data test checks the upstream installation inventory, so record additional packages and version differences.

## First run

Choose a new absolute directory for the profile to keep the test separate from other sessions.

```sh
mkdir -p "$PWD/local-player-profile"
export OPENBG_PROFILE_DIR="$PWD/local-player-profile"
./build/player/openbg "$DATA" --no-mods
```

Use the [controller guide](GAMEPAD.md) to verify menu navigation, the Controls entry, remapping, loss and reconnect. The SDL controller path is on by default. Set `OPENBG_GAMEPAD=0` to disable it. On Windows, `OPENBG_PAD_DRIVER=sdl` keeps SDL's original driver preferences. Test the ordinary pointer and keyboard paths too.

## Compare the 3D scene

Classic is the initial mode in the ordinary player. Use these settings in a separate process to exercise the optional OpenGL path.

```sh
OPENBG_RELIT=quality OPENBG_NATIVE_FX=1 OPENBG_RELIT_DETAIL=1 \
OPENBG_CONTACT=1 OPENBG_ARENA_LIGHTS=1 OPENBG_CITY_LIGHTS=1 \
OPENBG_DOF=3 OPENBG_RELIT_DECK=1 \
./build/player/openbg "$DATA" --no-mods --launch Practice --choose Milano,Pyros
```

The [scene finish](SCENE_FINISH.md) runs on the world before 2D composition. [Distant building focus](HORIZON.md) and [deck reflections](CITY_DECK.md) are specific to Neo Vegas. For an isolated bloom comparison keep the renderer, camera, paint and input fixed and change `OPENBG_OPTICAL_BLOOM` between 0 and 1. Compare the whole frame, including lamps, armor, fine floor detail, the opponent silhouette and bright projectiles. Check menus, counters and prompts separately. Preserve the sharpening notice with any build that includes the optional renderer.

## Try camera and movement changes

The ordinary [side glance](LOOK.md) is independent of steering. For the movement experiment, start a separate local practice through the menu executable.

```sh
OPENBG_PRACTICE_CONTROLS=look ./build/player/openbg "$DATA" \
  --no-mods --launch Practice --choose Elizabeth,Jaguar
```

Center both sticks and press the left stick to cycle. If a stick click already has an action, the action keeps it. The launch values can also select a mode directly.

| Value | What changes |
| --- | --- |
| `original` | Ordinary steering and camera |
| `look` | Right stick looks around while movement stays original |
| `strafe` | Left stick moves relative to fighter facing, including lateral travel |
| `free` | Left stick takes its travel direction from the view at the start of the move |

In the three experimental views, center the right stick and click it to follow a visible opponent. Click again or move the stick to release. Following affects the view alone. A held movement retains its initial view offset until the left stick centers. The D-pad keeps ordinary turns and move commands. Attacks use the original directional input even when the character travels sideways. A turn animation can slide during a strafe. Check releasing after a slow partial pull, side punches, jumps, pause, focus loss and controller replacement. The extra travel request is limited to one local human in unrecorded Practice. It is inactive in network games and replays.

## Two players and sound

Run `openbg-couch "$DATA"` with the three companion binaries available. Join the two seats with two controllers or a controller and keyboard. Each view has a distinct client identity and profile. Start in the [local room](COUCH_RULES.md) and check that each view tracks its own fighter. Disconnect one controller during play. The other player must keep moving. For a LAN test, run a [matching host](../deploy/match/README.md) and use `--join HOST:PORT`. The paired path needs two places and distinct names. For input routing and its failure cases see [local seats](LOCAL_SEATS.md).

Only the primary view outputs sound. See [optional audio](OPTIONAL_AUDIO.md) for the built-in multichannel renderer and external module interface. Run every basic gameplay route at least once without an audio module.
