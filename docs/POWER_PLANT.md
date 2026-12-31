# Optional Power Plant deck lighting

Set `OPENBG_PLANT_RING=1` to enable the floor response around the central charge ring. Use Quality, reflections and native optics. The option defaults to off and can take values from 0 to 1.

When the opaque `PowerPlantBaseGeometry` mesh submits its `MainFloor` material, the final 3D optical pass can shade the nearby horizontal floor. It uses the floor height and the charge ring’s authored dimensions in world space. A short dark band grounds the inset skirt, with a faint cyan return farther out. The ring and fence use their usual draws. The pass leaves signed fighter depth, positive emission and the existing 2D draw path alone.

The return is an approximation. It uses the planar floor and ring dimensions and does not test secondary occlusion between the ring and deck. The optional setting does not enter a recording or affect a dedicated host.

For comparison, capture the same Power Plant fight on and off at both aspect ratios. Check the bottom edge of the ring, the cooler deck beyond it, the fighter’s outline and any bright effects over the floor. Check a different arena and Fast with the environment option set to confirm that the pass is inactive there.

## Fence brightness

Set `OPENBG_PLANT_FENCE=1` to reduce the persistent cyan fence beams to 52% of their authored output before the existing optical pass. The valid range is 0 to 1, with zero using the standard view. The renderer identifies the Power Plant beam objects and their BarEnergy image. The post flares, random wall bursts and central charger use their normal particle settings. The lower beam output can change the combined color where beam, armor and fireball glow overlap. Compare those moments in motion with the setting on and off.
