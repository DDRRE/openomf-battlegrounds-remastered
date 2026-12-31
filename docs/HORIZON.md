# Horizon focus

The Quality renderer offers an optional depth of field effect during play in Neo Vegas. Ctrl+F11 cycles off, gentle, full and off. OPENBG_DOF=0.62 starts at gentle and 1 starts at full. The original camera, focus, controls and output remain available. Fast and Classic skip this pass. The two-screen client inherits the launch value for each seat.

The arena has separate authored scenery and combat surfaces. Only opaque batches from FillerBuildings and CityBackDrop can contribute defocused light. In the original City data CityBackDrop is a blended pass and the visible contributor is FillerBuildings. Floor, robots, sky and all unclassified objects remain sharp even if their distance is greater than the skyline. The near part of the buildings stays in focus. Revisit the scene classification and exclusion radius before enabling a different arena.

The circle of confusion grows from 980 units along the ray from the eye. It fades in beyond an 880-unit horizontal radius from the centre of the arena, beyond the corners of the fighting area. A stationary camera turn cannot make a building drift in and out of focus. A separate R8 render target protects the nearest geometry and any visible effect subsample. The resolve keeps the most protected subsample. During bloom reduction an extra half-size target stores linear colour weighted by the remaining valid coverage. A fixed aperture normalises by that weight with a gradual falloff near the protected region. It cannot sample colour from an excluded fighter. All HUD and menu drawing follows the 3D pass. Missing framebuffer support falls back to the ordinary Quality view.

### Comparing changes

Capture the same inputs, seed, data and frame number with the effect off and on. OPENBG_CAPTURE_DEPTH=1 adds little-endian float32 planes to requested screenshots, with the same top-down layout as the PNG. The .z.f32 plane stores signed axial depth, negative for fighters, zero for empty samples. The .effect.f32 plane stores peak emitted RGB in Quality. The optional .protect.f32 plane uses one for excluded pixels and zero for maximum defocus.

OPENBG_GPU_TIMES=1 emits delayed GL timestamp differences in microseconds. Columns after frame number cover geometry, multisample resolve, lighting, downsampling and final composition. Timing includes any gaps between GPU commands. These partial timings do not measure end-to-end latency or guarantee a frame rate. The normal renderer performs no timing readback.
