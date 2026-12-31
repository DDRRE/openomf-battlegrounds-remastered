# Quality reflections and metallic paint

Quality fight cameras use geometry reflections and metallic armor by default when the game's Reflections setting is enabled. The arena tree comes from opaque render triangles and is rebuilt when the baked scenery changes. The fighter tree uses the vertices already posed for the current draw, including animated attachments. Each ray takes the nearest hit, so the visible part of an off-screen wall or fighter can replace a light behind it.

Hits the camera can see use the lit scene where depth agrees. Off-screen arena hits use a small atlas of the existing base texture mips and a material colour. Fighter hits outside the screen use the fighter's paint colour. A miss uses the environment map. Authored paint weights keep the stronger metallic response and shallow bevel lighting on plates instead of dark joints. Gold pigment is classified in the original texture before scene lighting, so a cyan lamp cannot make a gold plate switch to a different metal. The reflected silhouettes on the Neo Vegas deck also test for intervening opaque arena geometry.

The rays run in the existing OpenGL shading pass. They cover static opaque arena batches and posed fighters. Neo Vegas also traces single-stage additive layers in front of the closest opaque hit. These let illuminated windows and signs contribute when outside the camera, and do not act as occluders. Moving scenery and transparent particles still use their ordinary drawing paths. Off-screen lighting uses a single reflection and low-resolution material textures. Long or unusually complex traces have a bounded range and traversal cost. Unsupported texture buffers fall back to the screen-space reflection path. The 2D overlays are drawn after the scene.

## Local comparisons

- `OPENBG_RELIT_DEBUG=4` shows the nearest geometry hit for fighter surfaces. Cyan is arena, red is fighter, black is a miss, and magenta indicates a traversal limit. On the fallback renderer this view shows a confidence-weighted screen-space hit.
- `OPENBG_RELIT_DEBUG=9` shows rays that intersected both scene trees. Red means fighter one blocked the arena, yellow means a later fighter blocked it, and cyan means the arena was closer. A ray can hit another part of the receiving fighter.
- `OPENBG_RELIT_DEBUG=10` shows the added off-screen contribution from Neo Vegas's additive layers. A fighter in front of a window cuts out its reflected light.
- `OPENBG_REFLECTION_GEOMETRY=0` reproduces the screen-space comparison with the same material finish. `OPENBG_ARMOR_REFLECTIONS` sets the material strength, default 0.85. In native optics `OPENBG_FIGHTER_PAINT_SPECULAR` sets the original animated specular overlay, default 0.82.
- Neo Vegas gold reference uses Milano, Jaguar Paint4, and Katana. Compare the same camera during both flick directions, during opponent movement and before and after a projectile. Depth, paint, particles and gameplay traces should serialize identically across a geometry toggle.
