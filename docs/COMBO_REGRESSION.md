# Local fighter input and airborne guidance

In solo Turbo Practice choose Milano and Pyros. Close the distance. Release forward, then press right kick and left kick. The target should leave the floor and the attacker should follow it. Step forward into a light right punch. Release, tap forward, release and press forward with left punch for the left Fire Spin. The approach and the punch side matter. A neutral heavy right punch uses a different recovery window.

A 2.172 retail trace placed the early left kick 36 device polls after the right kick. With input ages advancing on faster fighter updates, the port expired that edge before the fighter accepted it. Retaining the edge alone left a low hop because the victim's attack value had lost its owner. The original get-hit script uses that owner to guide the striker. The restored guide handles momentum and temporary gravity recovery when following an airborne fighter.

The popup predicate reads transferred vertical momentum above 0.01 or reaction 100/101. The guide is based on the 2.172 OMF routine at RVA 0x29a60. Its airborne branch also occurs in the 2.090 and 2.151 modules examined. This is a cross-version reference. The 2.123 installation remains the default.

Run game-world-tests for the threshold, copied-owner lifetime, airborne guidance, rapid input edges, pause, owner replacement and the inclusive 15-poll boundary. The queue contains observations the front end actually makes. A press and release entirely between observations cannot be recovered. Network, replay and unbuffered input retain their current history path.
