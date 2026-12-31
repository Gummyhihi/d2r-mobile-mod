// Wings (phase 1): act bosses / super uniques drop a Grand Charm carrying wing stats.
// The charm is the carrier only; the visible wings are a later phase.
#pragma once
#include <stdint.h>
void dm_wings_tick(uint64_t game, uint64_t player, uint8_t *main_base);   // server tick (diag.c, after dm_kills_tick)
