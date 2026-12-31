# Audio tuner and marks

In a solo fight, **Ctrl+F2** opens the optional tuner. It is also available under **Pause → Options → Audio**. On a gamepad, select Audio, then choose the plug-in settings row. Use the D-pad to select and adjust rows, and the shoulder buttons for larger adjustments.

Rows marked **LIVE** can preview changes while the player is running. Supported choices depend on the plug-in and speaker layout. On a configured 7.1 ECLIPSE path, these include signed music depth, width, rear guard and the surround filter. The plug-in can also expose hit voicing, own-hit surround and the listening profile. The session mix has separate levels for the room return, crowd, announcer and rush when those routes are available.

**Save** writes the plug-in page to its configured INI. The four session levels stay in effect until the player closes. **Cancel** restores the values from when the panel opened. Restart-only values, such as the selected music engine or bass-routing setup, take effect the next time the device is opened. A stale file is never overwritten.

Set `OPENBG_AUDIO_MARKS=1` to enable **M** in solo play and in the tuner. The launcher sets this for playtests. Each press appends a numbered entry to `audio-marks.log` in `OPENBG_PROFILE_DIR`. It records the game frame, scene time, listener, mixer sample count, active loops, recent cue admissions, and recent music transitions. It contains no microphone or PCM capture. When reporting a glitch, include the mark number and what you heard.

Override the marker with `OPENBG_AUDIO_MARK_KEY` if you use M for a move. While marks are enabled, the chosen key is reserved. In the bundled WASD layout, **E** still performs right kick.

The tuner and cue routes use optional, size- and tag-checked extensions to the public audio table. Older modules keep their existing settings or stock sound. The host owns virtual controls, channel layout, linked gain bounds and output; plug-in processing runs on the existing audio device.
