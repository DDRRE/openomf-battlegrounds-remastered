# Optional player audio interface

An ordinary build plays the game with its own mixer. No separate audio module or settings file is required. Build players with `-DOPENBG_AUDIO_EXTENSIONS=ON` to include the external loader. It is off by default. The standard stereo path and the native multichannel renderer are available without any module.

## Try a module

A native module executes inside the player. Only use a trusted, locally selected library that matches the player's architecture. Set `OPENBG_AUDIO_PLUGIN` to its absolute path in the environment of that launch. The loader does no directory search. When testing an editable configuration, use a disposable copy and pass its absolute path in `OPENBG_AUDIO_CONFIG`. If the module is missing or declines the interface, the built-in mixer still plays the direct sound. Unset the variable to compare with the built-in path.

| Launch setting | Behavior |
| --- | --- |
| `OPENBG_AUDIO_CHANNELS=8` | Request 7.1, with stereo fallback. The default is stereo. |
| `OPENBG_AUDIO_MARGIN_DB=1.25` | Example of a linked output trim on all eight channels. Legal values are 0 through 12. The default is 0 and stereo is unchanged. |
| `OPENBG_AUDIO_LOG=1` | Print the requested and obtained layout, mixer rate and effect diagnostics. |
| `OPENBG_AUDIO_WET=0` | Suppress the positional return. The [program interface](../engine/app/openbg_program_v1.h) is independent. |
| `OPENBG_AUDIO_BASS=redirect` | Request the optional 7.1 positional crossover. By default the mains are full range. Leave this unset when another stage manages bass. |

The native channel order is FL, FR, FC, LFE, BL, BR, SL, SR. Without program processing, non-positional stereo stays on the front pair. The device can use a different physical sample rate from the mixer. The second local view runs its normal sound decisions and mixes silently. Only the primary listener owns the module.

In the menu player open **Options → Audio**. A module that returns valid settings can add one labeled entry. The player draws the dialog, including the optional badge. Use the mouse or the D-pad and confirm button to edit. Cancel discards the draft. Save writes the next launch's configuration. A changed file invalidates a stale draft. Close and reopen before retrying. Original sound controls remain available independently.

## Implement the interface

Use the [C declarations](../engine/app/openbg_audio_v1.h) for the exact layouts. Export `openbg_audio_query_v1` with C linkage and return a pointer to a static table for the requested ABI, or null. Set the base size to the entire table size. The prefixes below are append-only. Inspect sizes, tags and versions before accessing an optional tail. A 64-bit base-only module needs only the common prefix and its five functions.

1. `create` receives the output rate and maximum block size. Its instance belongs to a single mixer. `destroy` runs after that mixer stops.
2. `prepare` runs on the game thread after sound selection. Copy any needed values into the opaque 1,024-byte plan. Borrowed addresses must expire on return. Returning zero declines this effect.
3. The audio thread calls `voice` for active voices and `render` once per output block. The result is an interleaved float return in a cleared buffer. The player adds direct sound and limits the combined output. Keep allocation, locks, file access, waiting and game callbacks off this thread. Neither exceptions nor owned memory may cross the ABI.
4. The [scene](../engine/app/openbg_scene_v1.h), [surround](../engine/app/openbg_surround_v1.h) and [program](../engine/app/openbg_program_v1.h) headers describe later interfaces. The eight-channel player requires a compatible surround return to enable effects. The program hook receives a separate audience stream and can receive stereo program audio in 7.1.
5. [Settings](../engine/app/openbg_settings_v1.h) are bounded to 12 rows and eight labels per choice. On a successful read, supply unique field IDs, validated values, defaults and a revision. A numeric row may have a distinct Off position at zero. A save must revalidate the revision and values and preserve unrelated settings. Return 1 for success, −1 for a stale revision, or 0 for failure. The active mixer keeps its original settings.
6. An optional [badge](../engine/app/openbg_badge_v1.h) uses immutable square RGBA8 artwork, 1 to 512 pixels on each side, top-down with straight alpha. The module owns the bytes until unload. This needs no additional export or file decoder.

## Regression checks

With extensions enabled, `ctest --test-dir build/player -R audio-settings --output-on-failure` exercises schema and draft validation. Also try launching without a module, with a base-only stereo implementation, and with a settings-capable module. Check full cancellation, stale saves, restart persistence and both device layouts. Use the same game inputs to compare selected cues and simulation state. Test channel positions and levels separately on actual speakers.
