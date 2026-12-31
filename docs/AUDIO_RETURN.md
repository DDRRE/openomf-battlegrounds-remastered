# Optional positional return

To build the test interface, set `-DOPENBG_AUDIO_EXTENSIONS=ON` when configuring CMake. The default build has no runtime loader. Leave `OPENBG_AUDIO_PLUGIN` unset for the built-in mix. To test a module, set it to the absolute path of a trusted local library. That library runs in the player's process.

The player queries a versioned function table. It validates the ABI and advertised size before reading additional entries. A module may decline a voice or a device. The built-in mixer owns playback, voice lifetimes, direct audio and the output device. The extension contributes a positional return. Read [the ABI](../engine/app/openbg_audio_v1.h), [scene data](../engine/app/openbg_scene_v1.h) and [7.1 layout](../engine/app/openbg_surround_v1.h) for the entry points.

A missing library or a failed handshake should leave the direct sound available. Exercise those cases before testing an active module. Compare the same scripted fight with a silent return in both layouts. There is no module binary in the source tree.
