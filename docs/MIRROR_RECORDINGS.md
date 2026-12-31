# Mirror recordings

New local OpenBG recordings distinguish each fighter and its recorded dependents by their owning match slot. Replay uses the recorded contact states and suppresses an extra live contact against a fighter driven by such a recording. Live combat and network messages use their existing rules.

Record a fresh mirror match to exercise the fix. An older recording that stored both fighters under one identity can still open, but information lost in the old recording cannot be recovered. Use this build to play the new slot-scoped recordings. Recordings created by the original game and earlier OpenBG builds still use the legacy reader path.

## Checks

- Move one fighter well away from an identical opponent, then land a special. Both positions and the split health values should survive playback.
- Load an older match with distinct fighters and check its playback and exit.
