# Optional SDR scene finish

The Quality renderer accepts process-local options. The additional effects are off by default. They do not edit renderer preferences or save data.

| Option | Effect |
| --- | --- |
| `OPENBG_RELIT_GRADE` | A strength from 0 to 1. Raises the darkest environmental tones, separates midtones, preserves warm painted highlights and adjusts surface detail. |
| `OPENBG_RELIT_DETAIL` | Set to 1 for the original highest mip on adjustable arena material images. Set to 0 to keep the ordinary texture detail setting. If omitted it follows whether the grade is enabled. |
| `OPENBG_NATIVE_FX` | Set to 1 to enable a separate floating-point optical finish. Its edge and tone processing replace the simpler grade. |
| `OPENBG_OPTICAL_BLOOM` | Blend both optical diffusion stages from 0 to 1 in the native finish. Defaults to 1. |
| `OPENBG_ARENA_LIGHTS` | Use authored emitters for the scene. Light spill and the particle shoulder use the world buffers before optical processing. |
| `OPENBG_CONTACT` | Add contact shadows for fighters. |
| `OPENBG_RELIT_DECK` | Enable reflected fixture light on the Neo Vegas deck. See [City deck](CITY_DECK.md). |

The 3D view must be the spawned, user-controlled fighter camera. The front end also requires an active game view, excluding its menu and controller panels. Scene cameras, offscreen cameras, debug views, layer-ID captures, replays, the editor camera, Classic and Fast use their existing presentation. The native HUD and menu layers are drawn separately after the scene finish. Translucent elements can show different scene colors through them.

## Processing order

The simple grade reuses four neighbors in the scene finish. Quality enables the native optics and arena camera blur by default. Set `OPENBG_MOTION_BLUR=0` or use Ctrl+Shift+F8 to disable the blur. The player camera uses the original lens unless `OPENBG_FOV` is set. Its number is the horizontal field of view at 4:3. To include the highest-detail arena materials, set `OPENBG_RELIT_DETAIL=1` or enable the simple grade as a fallback. For the other choices see [horizon](HORIZON.md).

1. Resolve the multisample scene and preserve normals, depth and the additive light attachment. Materials, small shadows, screen reflections, lit particles and the distance lens operate on the world before the optical finish.
2. Seek edges, sharpen in linear RGB, enhance local detail with depth rejection and filter along edges. The sampling phase stays fixed to avoid a half-pixel oscillation at rest.
3. Diffuse light in two passes. The first uses seven spatial scales and a bounded tone curve. The second expands and scatters linear light in five scales. Each has its own exposure meter driven by the world step. At initialization and after leaving the player view, restart from the current scene. The GPU reuses the original reduction buffers once their scene consumers are finished. No camera pixels are read back for adaptation.
4. Separate local tones, apply the tint, adjust midtone contrast and vibrance, and restore the projection depth before the existing interface. Low optical contrast in dark vents and the visible radiance of hot particles receive separate treatment.
5. Classic and Fast bypass the optical path. If the auxiliary programs fail to compile, the selected regular finish stays available. The display is SDR. A floating-point intermediate preserves highlight detail through processing.

For a source comparison, see `engine/app/relit_optics.h` and [the sharpening notice](../engine/OPTICS-NOTICES.txt). This implementation uses the engine's own surfaces and lighting. It does not load an external injector, a preset file or an effect compiler.

## Reproduction

1. Use the same locally installed data and a separate profile for testing. Set `OPENBG_RELIT=quality`, `OPENBG_SEED=1701`, `OPENBG_GAMEPAD=1` and a 1600 × 1200 window. Keep all other lighting settings fixed.
2. For the front end in hidden screenshot mode use `--no-mods --launch Practice --choose Milano,Pyros --size 1600x1200 --frames 1610 --screenshot frame.png`. Set `SHOTS=30,128,1455,1520,1578,1597`. The scripted pad is enabled only in this capture mode.
3. Set `OPENBG_PAD_CAPTURE=a@48,a@108,a@160,a@280,a@405,a@505,a@606,dpdown@1010-1250,dpdown@1460-1462,dpup@1465-1469,x@1465-1469,y@1465-1469`. Run with both options at 0, detail alone at 1 and both at 1. Use a different output directory for each.
4. Verify menu frames 30 and 128 match. Compare floor seams at 1455, the rising projectile at 1520, the hit at 1578 and its decay. Inspect the shoulder highlight, thin metal contours and seams in motion. Review a cool arena with the same settings.
5. For a stricter interface check, use a test build that clears only the resolved color buffer to the same fixed value immediately after the finish and before world overlays, keeping depth intact. Compare the entire frame with both options off and on. Repeat against a contrasting fill to include partially transparent pixels.
6. Compare `OPENBG_GLANCE_TRACE=1` and `OPENBG_INPUT_TRACE=1` across runs. With `OPENBG_CAPTURE_DEPTH=1` inspect signed depth and emitted radiance separately. A finer background seen through a flame may change the final RGB without changing the emitter. GPU timestamp samples alone do not measure input latency.

The source does not bundle images, presets or third-party shader code.

## Projectile light in Practice and Power Plant

Quality fight views in Practice and Power Plant retain more of each large projectile’s authored sphere projection on arena geometry. The renderer scales the prior damping to 12% of its strength in these two views. The original radius, radial profile, tint and hit-light damping still apply. The fireball keeps its existing texture, additive emission and optical detail path.

Compare five consecutive poses through the Pyros Super Fireball in each arena against the same Classic 3D frames with the 2022 effects applied. Check the lit floor, the underlit armour edges, the centre and a frame before the move. The flat tops of the authored Practice floor strips preserve their pale opaque layer. The bevel and additive reflection retain the warmer finish.

The Practice strip fix applies to the opaque #60-WL material on FightingSurface. A geometric normal from world-position derivatives selects the flat face without using a screen-space region or the smoothed lighting normal. Test the strips before launch, in flight, and at impact, including a right-stick glance.

## Practice overhead panels

The opaque FloorTrimLight texture in Material #41 keeps its three authored lights and receives a modest source trim in Quality. The existing boost still applies to the windows. The panel correction is scoped to the Practice HighDetail actor and leaves projectile emission, floor materials and the 2D interface on their existing paths.

Compare the ceiling panel center, diffuser and dark lip before the shot and on impact. During flight use a panel outside the projectile halo. The optical pass can adapt slightly to the different amount of light entering the view.
