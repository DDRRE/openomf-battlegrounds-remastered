# Pick the output layout

Stereo is the default. Set `OPENBG_AUDIO_CHANNELS=8` for a 7.1 device. The player requests eight channels from SDL and falls back to stereo when the request fails. To see the layout actually opened, set `OPENBG_AUDIO_LOG=1`.

The eight channels are front left, front right, center, subwoofer, back left, back right, side left and side right. A mono sound with a position moves between adjacent speakers using its angle from the listener. Stereo sources and the interface stay in front. The subwoofer channel receives no separate signal here. A receiver may still redirect bass.

`OPENBG_AUDIO_MARGIN_DB` attenuates the whole 7.1 mix by 0 to 12 dB. Zero is the default. The offline capture is interleaved float32 at the active channel count. Try the same fight in stereo and 7.1 with music off, then compare cue times, fighter states and the azimuth of a passing opponent.
