# Renderer integration point

A front end can assign a synchronous colour pass to a player's GameView. This is a C++ callback. It does not search for libraries or load code at runtime. No global registration, settings, allocation or shader comes with it.

The callback receives the current viewport dimensions in pixels and a borrowed view-projection matrix. It runs on the drawing thread after particles and glow, before world labels, the top layer and the HUD. The pass owns its own scratch resources. Preserve the destination depth buffer and restore any modified OpenGL state including the draw and read framebuffer, viewport, texture bindings, program, VAO, blend and depth settings. Copy from the current colour buffer before sampling it. Do not read and write the same attachment in one draw.

Leave the callback empty to retain the existing layer order. There is no identity pass installed by default. Register it only during active gameplay and clear it before releasing its resources. Camera textures, scripted views, editor overrides and a free camera bypass it. Split clients use independent views.

Test a normal fight with no callback, then use a diagnostic pass that replaces the 3D colour with a solid fill. The world labels and screen controls should retain their own colours over the fill. Compare a menu, a camera texture and a free camera with the original path. No game state or frame timing is exposed by this interface.
