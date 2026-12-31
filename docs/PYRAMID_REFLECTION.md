# Neo Vegas pyramid reflection

The optional Quality reflection puts a warm, broken image of the pyramid on the authored fighting deck. Use the Neo Vegas reflections launcher or set OPENBG_RELIT_PYRAMID=1 with native optics, reflections and the City deck active. Ctrl+F10 switches the effect on and off during the session.

The reflection uses a world-space approximation of the pyramid. It takes its color from the visible facade when that information is available and uses a warm fallback as the facade leaves view. The effect rejects rays outside the estimated tower bounds before fetching the deck material. It runs in the existing last optical pass and uses neither frame history nor another camera.

Compare camera turns in both directions, an opponent crossing the deck and a nearby projectile. The reflection should follow the floor while fighters and the HUD retain their existing paths. The proxy does not trace every obstruction between the tower and the receiver. Lower-tier GPU timings remain open.
