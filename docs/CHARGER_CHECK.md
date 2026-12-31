# Checking the Practice energy charger

Start solo Practice, spend some energy and walk onto a charging pad. Stay inside it without attacking. The first contact following a long gap primes the clock. Repeated contacts less than 500 ms apart restore energy. Walk away and verify that the same boost stops.

The original engine attaches the per-actor copy of a unique material as a child and also stores it in the property list. The charger calls FindChildByName to install its ProcessForce callback. The port keeps that material in the force system. Returning the shared template or creating another copy would leave the contact callback disconnected.

The fallback only runs for an affector with a file, after ordinary child lookup failed, and only examines referenced unique materials. No timer or recharge rate is hard-coded in this fix.
