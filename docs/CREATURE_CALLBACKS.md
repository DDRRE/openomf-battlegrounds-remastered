# Later creature callbacks

The one-argument and boolean hit-evade signatures are distinct, as are the saved state and an instant method running on top of it. Match the saved method name with its original case. Vector yaw is in radians. The offset is added after rounding the atan2 result to float.

The pending uninterruptible state notification sets a transient server bookkeeping latch in the examined builds. This registration acknowledges the call only. The actual interrupt decision still uses the saved state's NoInterrupt bit. The port does not simulate a full server latch here.


## Stock data coverage

The 2.123 compiled fighter classes for all eight robots call GetYRotation
from the shared wall-hit state. Core 2.123 registers its callback at
0x2014ff30. The 2.172 callback at 0x2014deb0 uses the same radians offset
with float bits 0x3fc90fe0.

IsCurrentStateName and PendingUninterruptibleState are absent from the
compiled class calls in the 2.123 data. Both calls occur in the compiled
classes of the two later tested versions. The registrations let the same
player interpret those script calls while keeping 2.123 as the baseline.
