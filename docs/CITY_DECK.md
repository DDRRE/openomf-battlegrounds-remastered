# City deck reflections

The Quality renderer can give the fighting surface a brushed, reflective finish. Set `OPENBG_RELIT_DECK=1` before launching. The valid range is 0 to 2. Zero is the default. Start with 1 and use 2 to inspect the brightest reflection bands. The option requires reflections, the 3D player view, and the City arena. It works with or without the optional SDR grade and distant focus.

## Rendering

Only the opaque depth-writing passes of the City's `FightingSurface` actor mark the surface. A length-two normal carries the tag. Signed depth still describes the original surface. When a multisampled pixel contains a different surface or sky in any sample, the resolve drops the tag. Other passes decode the normal before use.

In the existing finish pass the shader reconstructs the world position, estimates the footprint of the fragment and changes the roughness using world coordinates and the authored material. Narrow light lobes approximate fixed rail posts, display lamps and flame bowls. If distant focus is active, the existing filtered skyline also supplies a little color. The shader avoids marked particle pixels and reduces the response over dark strips, saturated markings and bright plates. Menus and overlays keep their existing paths.

There is no additional render target, history, second camera or game-state dependency. Fixture lobes do not check every obstruction, reflect moving displays, or model the actual flame animation. Screen edges can lose some distant color. The ordinary finish remains available if the optional shader cannot compile. The source includes no images, third-party shaders or game data.

## Reproduction

1. Build the player with `OPENBG_RELIT` and start a local, scripted fight in City. Use a fixed seed, Quality and identical game settings. Capture once at 0 and once at 1. Repeat at 2 to check the high end. Include a projectile, a crossing opponent and a right-stick glance.
2. Compare the per-frame world trace and camera records. With `OPENBG_CAPTURE_DEPTH=1`, compare signed depth and effect radiance separately. In a third run use `OPENBG_CAPTURE_LAYERS=1` to identify the visible opaque surface. The diagnostic view itself disables the optional finish.
3. Check the red fighter indicator, side ramps and the rails. During a pure camera turn, the same highlights should follow the projected floor rather than the screen. Inspect grazing angles and the return to center at native resolution.
4. Compare the menu, a different arena, Fast, and a Quality view with both grade and distant focus off. A fixed backdrop inserted after the scene finish and before overlays can isolate the 2D draw from changes behind transparent HUD panels.
