// Wings: act bosses / super uniques drop a Grand Charm carrying wing stats.
// The charm is the carrier; v8/v9 draws the visible wings in the iOS front end
// (dm/ios/Sources/dm_wing_hud.m) while a wing charm sits in the inventory.
#pragma once
#include <stdint.h>
void dm_wings_tick(uint64_t game, uint64_t player, uint8_t *main_base);   // server tick (diag.c, after dm_kills_tick)
// Visible-wings view, published by the tick (seqlock, same pattern as
// dm_map_goals), read by the front end every frame.
//   tier: highest wing charm tier active in the inventory (mode 0, page 0),
//         0 = no wings to draw
//   mode: client player mode (1/5 idle, 2 walk, 3 run, 6 run-to-target,
//         7+ attack/cast...) -- the front end picks the flap speed from it
//   sx/sy: player feet on screen, normalized to the real frame (y down)
//   hy:    player head y, same normalization (sy - hy = character height)
typedef struct { int tier, mode; float sx, sy, hy; } dm_wing_view;
int dm_wings_view(dm_wing_view *out);   // returns tier (0 = draw nothing)
void dm_wings_front_status(int code);   // front end reports back for the diag notice:
                                        // 0 never called, 1 art missing, 2 showing,
                                        // 3 tier 0, 4 bad coords/map, 5 panel hidden
