# One Must Fall: Battlegrounds Remastered

**Help [OpenOMF Battlegrounds](https://github.com/kadima-tech/openomf-battlegrounds) reach parity and stability first. Then modernize the game.**

![Gold Pyros catches an upside-down training opponent with Fire Spin. The counter reads 4 Hits.](docs/gallery/four-hits.png)

## That kick is supposed to take me with it

I know this combo by feel. Walk right up to the other robot, let go of forward and hit **B**, then **A**.

My opponent went flying. I was still on the floor.

We ran the 2.172 original in Turbo Practice and fed the same button changes to OpenOMF. Turbo was eating the second kick. Once we fixed the input clock, Pyros did a little hop. Still wrong.

The giveaway was on the receiving end. When the engine copied the hit, it lost track of who threw the kick. The victim’s script needed that information to pull the attacker into the air. Give it back, restore the airborne movement, and **both machines go up**.

Catch them with a punch in midair, light the jets and watch the counter roll over to **4 Hits**.

To try it, pick **Milano / Pyros** and use the Standard or Pairs layout. Press neutral **B**, neutral **A**, then **forward + Y** for the advancing punch. Release, tap forward, release, then hit **forward + X** for left Fire Spin. [Why the timing matters](docs/COMBO_REGRESSION.md)

## I’ve wanted this remaster for years

On February 22, 2022, at 6:09 AM, I saved two screenshots of the same fireball. I was trying to get the whole training room to feel hot.

| The original game | My 2022 ReShade preset |
| --- | --- |
| ![Pyros fires across the grey training floor](docs/gallery/practice-original.png) | ![The same shot with gold armor, sharper tiles and light around the ceiling panels](docs/gallery/practice-reshade.png) |

Back then I could work on the picture after the game drew it. Now we can get at the light itself. Watch what happens to the floor between Pyros and the blast.

![The native Ultra renderer lights the floor under a Super Fireball in Practice](docs/gallery/practice.png)

*OpenOMF, running the original game data with Ultra enabled. The engine finishes the 3D scene before it draws the HUD.*

## Give Jaguar the 24-karat paint job

I want a strip of neon to travel down Jaguar’s back the way a streetlight slides across the hood of a polished car. I still need to see Katana winding up a punch.

Our design council started with real game frames and used AI to imagine the remaster at full tilt. Each image opens at full size.

| Council concept · AI-generated | In game · Ultra |
| --- | --- |
| ![Dream of a neon skyline reflected across the deck](docs/gallery/concept-vegas.png) | ![Neo Vegas, with gold plate catching the blue light from the deck](docs/gallery/neo-vegas.png) |
| ![Dream of a claw raised against a sunset pyramid](docs/gallery/concept-desert.png) | ![The Desert, with sunlight on Jaguar’s raised claws](docs/gallery/desert.png) |
| ![Dream of fire rolling across a polished training floor](docs/gallery/concept-practice.png) | ![Jaguar rushes past his sparring partner on twin jets](docs/gallery/practice-rush.png) |
| ![Dream of an ice arena above a deep blue chasm](docs/gallery/concept-arctic.png) | ![Iceberg, with patches of rough ice under gold armor](docs/gallery/iceberg.png) |

The gap I keep coming back to is the deck in Neo Vegas. In the concept you can follow the lights all the way across the wet floor. In a fight, the reflection has to hold together when the camera turns and a robot walks through it. [The pyramid experiment](docs/PYRAMID_REFLECTION.md) shows how far we’ve taken that idea.

## Play the fork

This is an **alpha source build**. You need your own copy of *One Must Fall: Battlegrounds*. See the [upstream setup guide](UPSTREAM.md#you-need-the-game) for where to put the files. **2.123** is the baseline. We also test against **2.172**, including the combo above. [Known gaps](PLACEHOLDERS.md) are still being investigated.

After [setting up the toolchain](UPSTREAM.md#building), open a shell at the checkout root. This example uses Ninja. Point `DATA` at the installed Data folder, with Engine alongside it.

~~~sh
DATA="/path/to/Battlegrounds/Data"
cmake -S engine -B build/player -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DOPENBG_PLAYERS_ONLY=ON \
  -DOPENBG_RELIT=ON -DOPENBG_DATA_DIR="$DATA"
cmake --build build/player --parallel
./build/player/openbg "$DATA" --no-mods
~~~

Start with **Single Player → Practice**. Under **Options → Video**, check **Enable Ultra graphics** and open **Ultra settings**. Switch it off to compare the same arena in Classic. Try changing the paint and projectile lighting separately.

- **Couch night.** Run `openbg-couch` to set up [two players](docs/LOCAL_SEATS.md), pick [house rules](docs/COUCH_RULES.md) and run it back. For network play, use matching protocol 4 builds, game data and mods on both ends.
- **On a pad.** Move the right stick to look around. Hold the stick button to look behind you if you haven’t bound it to an attack. [Map the buttons](docs/GAMEPAD.md) or try paired triggers. [Replay controls](docs/REPLAY_REVIEW.md) let you step through a close call.
- **On speakers.** The built-in mixer works on its own. A [compatible audio plug-in](docs/OPTIONAL_AUDIO.md) can add [live tuning](docs/AUDIO_TUNER.md) for hits, crowd and room sound. The separate Flakoustics binary is optional.

## What goes back to OpenOMF

Upstream has merged the music handoff, original cursor and icon, widescreen loading doors, and other parity fixes. The Pyros parity PR is still under review. Controller support and extension interfaces have their own proposals. This branch keeps the remaster’s Ultra visuals and FlakAudio mix. Upstream’s launcher still installs 2.123. Our later-version checks use an existing 2.172 installation.

To [report a difference](CONTRIBUTING.md), include your build, speed, pilot, robot and arena. If you can, record both versions and tell us exactly when you **let go** of a direction. That detail can turn a heavy punch into a light one.

## Proudly developed by AI

**This remaster is fully developed by AI using frontier models, with human care and supervision.** The agents trace the engine, write the code and run the tests. I set the direction and play the builds. A test could tell me Pyros had left the ground. I could tell you that little hop was wrong.

Thanks to the **kadima-tech** maintainers and contributors for getting these robots moving again. Diversions Entertainment made *One Must Fall: Battlegrounds* in 2003. This independent fan project requires a copy of that game. The rights holders retain ownership of all game assets.

[MIT license](LICENSE) · [Third-party notices](THIRD_PARTY_NOTICES.md) · [Sharpening license](engine/OPTICS-NOTICES.txt) · [Upstream README](UPSTREAM.md)
