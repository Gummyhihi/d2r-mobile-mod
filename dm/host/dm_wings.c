// Wings phase 1: boss / super-unique kills drop a "wing charm".
//   Carrier: a magic Grand Charm (cm3), item level 90 + tier (91..95 marks the tier),
//   spawned on the ground next to the corpse with the same parameter block dm_rift.c
//   builds for 0x656780, then given fixed stats through the original set-stat
//   0x5bc1f0 (the same call dm_kills/diag use on units and items).
//   v2: stats are added to the item's BASE stat entries (not the totals, which
//   would double-count rolled affixes), and the item is then identified through
//   the original identify 0x78acf0 so the server broadcasts the item update
//   (0x9c/0x9d) and the client tooltip actually shows the wing stats. Setting
//   the identified flag by hand (v1) left the client copy without the stats.
//   v2 also rescues charms dropped by v1: every 25 ticks the player's own items
//   are scanned for a wing charm (cm3, quality 4, ilvl 91..95) whose stats are
//   missing; it is stamped once and force-broadcast by clearing the identified
//   flag and re-identifying through 0x78acf0.
//   Detection mirrors dm_kills.c: server monster table, seen alive first, mode 0/12
//   on a later tick = died once. Boss-rush spawns and rift-swept units never drop.
//   Rates (phase 1 test values): act boss 100%, super unique 20%.
//   Tier: base by act (1,1,2,2,3) + difficulty (0/1/2), capped at 5.
//   Toggle: Custom page key "wings" (default on); DM_WINGS=0 forces off for tests.
//   Notice: original system notice (dm_game_notice) with key dmWingsDrop.
// No original save bytes are touched: the charm is a normal item the game saves itself.
#include "dm_wings.h"
#include "dm.h"
#include "dm_port.h"
#include "dm_bossrush.h"
#include "dm_custom.h"
#include "dm_i18n.h"
#include "dm_rift.h"
#include "dm_unit.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint8_t *B;
static uint64_t rd(uint64_t a) { return a ? *(volatile uint64_t *)(uintptr_t)a : 0; }
static int gs(uint64_t u, int st) { return ((int (*)(uint64_t, int, int))(B + DA(0x5b9290)))(u, st, 0); }
static void ss(uint64_t u, int st, int v) { ((void (*)(uint64_t, int, int, int))(B + DA(0x5bc1f0)))(u, st, v, 0); }
static uint64_t tables(uint64_t G) { return rd((uint64_t)(uintptr_t)(B + DA(0x2d64a18) + *(uint8_t *)(uintptr_t)(G + 0x106) * 16)); }
// Base entry of a stat (stat table [unit+0x88], base array +0x30, count +0x38,
// entries {stat<<16|layer, value}); same read as dm_rift.c gsb. ss() writes this
// base array, so wing stats must be added here, not on top of the gs() total.
static int gsb(uint64_t u, int st) { uint64_t sl = rd(u + 0x88); const uint32_t *a = sl ? (const uint32_t *)(uintptr_t)rd(sl + 0x30) : NULL; uint64_t n = sl ? rd(sl + 0x38) : 0;
    if (!a || n > 4096) return 0; for (uint64_t i = 0; i < n; i++) if (a[i * 2] == (uint32_t)st << 16) return (int)a[i * 2 + 1]; return 0; }
static int cm3_cls(uint64_t G) {
    uint64_t T = tables(G), ix = T ? rd(T + 0x258) : 0, ar = ix ? rd(ix) : 0, cnt = ix ? rd(ix + 8) : 0;
    uint32_t code; memcpy(&code, "cm3 ", 4);
    for (uint64_t k = 0; ar && k < cnt; k++) if (*(uint32_t *)(uintptr_t)(ar + k * 8) == code) return *(int32_t *)(uintptr_t)(ar + k * 8 + 4);
    return -1;
}

// Act bosses by class id (same ids as dm_kills.c rows), with their act.
static const struct { int cls, act; } k_boss[] = { {156,1}, {211,2}, {242,3}, {243,4}, {544,5} };
static int boss_act(int cls) { for (unsigned i = 0; i < sizeof k_boss / sizeof *k_boss; i++) if (k_boss[i].cls == cls) return k_boss[i].act; return 0; }
static int act_of_level(int lv) {   // level id ranges per act (towns included)
    if (lv >= 1 && lv <= 39) return 1; if (lv >= 40 && lv <= 75) return 2;
    if (lv >= 76 && lv <= 102) return 3; if (lv >= 103 && lv <= 108) return 4;
    if (lv >= 109 && lv <= 140) return 5; return 0;
}
static int tier_of(int act, int diff) {
    static const int base[6] = { 0, 1, 1, 2, 2, 3 };
    int t = base[act < 1 ? 1 : act > 5 ? 5 : act] + diff;
    return t < 1 ? 1 : t > 5 ? 5 : t;
}

// Wing stats per tier. Stat ids are ItemStatCost ids; life/mana are fixed point x256
// (same scale the game uses for stat 6/7 on units). Magic affixes rolled by the game
// add their own small bonus on top; these fixed stats are the wing itself.
typedef struct { int16_t stat; int32_t val; } wstat;
static const wstat k_t1[] = { {0,5},{2,5},{3,10},{7,30<<8},{39,5},{41,5},{43,5},{45,5},{93,5} };
static const wstat k_t2[] = { {0,10},{1,10},{2,10},{3,15},{7,50<<8},{9,30<<8},{31,50},{39,10},{41,10},{43,10},{45,10},{93,10},{79,10} };
static const wstat k_t3[] = { {0,15},{1,15},{2,15},{3,20},{7,80<<8},{9,50<<8},{31,100},{39,15},{41,15},{43,15},{45,15},{93,15},{96,10},{105,10},{79,15},{25,15} };
static const wstat k_t4[] = { {0,20},{1,20},{2,20},{3,25},{7,120<<8},{9,80<<8},{31,200},{39,20},{41,20},{43,20},{45,20},{93,20},{96,15},{105,15},{99,15},{79,25},{25,25},{19,200} };
static const wstat k_t5[] = { {0,25},{1,25},{2,25},{3,30},{7,180<<8},{9,120<<8},{31,300},{39,25},{41,25},{43,25},{45,25},{93,25},{96,20},{105,20},{99,20},{102,20},{79,40},{78,40},{25,40},{19,300} };
static const struct { const wstat *s; int n; } k_tier[6] = {
    {0,0}, {k_t1,9}, {k_t2,13}, {k_t3,16}, {k_t4,18}, {k_t5,20}
};

static uint32_t g_rng;
static int rnd100(void) {
    if (!g_rng) g_rng = (uint32_t)time(NULL) ^ 0x9e3779b9u;
    g_rng ^= g_rng << 13; g_rng ^= g_rng >> 17; g_rng ^= g_rng << 5;
    return (int)(g_rng % 100);
}

// Stamp the tier stats onto a charm and make the client see them: add to the
// base entries, then clear the identified flag and run the original identify
// 0x78acf0(game, player, item), which sets the flag and broadcasts the item
// update itself (same path as free identify in diag.c; no position check).
static void stamp_wing(uint64_t G, uint64_t player, uint64_t it, int tier, const char *why) {
    for (int i = 0; i < k_tier[tier].n; i++) {
        int st = k_tier[tier].s[i].stat;
        ss(it, st, gsb(it, st) + k_tier[tier].s[i].val);
    }
    uint64_t d = rd(it + 0x10);
    if (d) *(uint32_t *)(uintptr_t)(d + 0x18) &= ~0x10u;   // force re-identify broadcast
    int r = ((int (*)(uint64_t, uint64_t, uint64_t))(B + DA(0x78acf0)))(G, player, it);
    LOG("wings: stamped tier %d on charm id %u (%s), identify -> %d, str readback %d, life readback %d",
        tier, *(uint32_t *)(uintptr_t)(it + 8), why, r, gs(it, 0), gs(it, 7) >> 8);
}

// Spawn the charm next to the corpse and stamp the tier stats on it.
// Parameter block follows dm_rift.c give_item2; position/room come from the dead
// unit instead of the player so the charm lands where the boss fell.
static int drop_wing(uint64_t G, uint64_t player, uint64_t corpse, int tier) {
    int cls = cm3_cls(G);
    if (cls < 0) { LOG("wings: item code cm3 not found"); return 0; }
    int32_t p0[2] = { 0, 0 }, p1[2] = { 0, 0 };
    ((void (*)(uint64_t, int32_t *))(B + DA(0x5c84f0)))(corpse, p0);
    uint64_t pth = rd(corpse + 0x38), room0 = pth ? rd(pth + 0x20) : 0;
    uint64_t room = ((uint64_t (*)(uint64_t, uint64_t, int32_t *, int32_t *, int))(B + DA(0x6529e0)))(G, room0, p0, p1, 1);
    if (!room) { LOG("wings: no ground room next to corpse"); return 0; }
    uint8_t prm[0xd8]; memset(prm, 0, sizeof prm);
    *(uint64_t *)(prm + 0) = player; *(uint64_t *)(prm + 0x10) = G;
    *(int32_t *)(prm + 0x18) = 90 + tier;              // item level marks the tier
    *(int32_t *)(prm + 0x20) = cls; *(int32_t *)(prm + 0x24) = 3;
    *(int32_t *)(prm + 0x28) = p1[0]; *(int32_t *)(prm + 0x2c) = p1[1];
    *(uint64_t *)(prm + 0x30) = room; *(uint16_t *)(prm + 0x38) = 1;
    *(uint16_t *)(prm + 0x3a) = *(uint16_t *)(uintptr_t)(G + 0x128);
    *(int32_t *)(prm + 0x40) = 4;                      // quality 4 = magic
    uint64_t it = ((uint64_t (*)(uint64_t, void *, int))(B + DA(0x656780)))(G, prm, 0);
    if (!it) { LOG("wings: charm spawn failed (tier %d)", tier); return 0; }
    uint64_t d = rd(it + 0x10);
    LOG("wings: dropped tier %d charm id %u (quality %d ilvl %d)",
        tier, *(uint32_t *)(uintptr_t)(it + 8), d ? *(int32_t *)(uintptr_t)d : -1,
        d ? *(int32_t *)(uintptr_t)(d + 0x38) : -1);
    stamp_wing(G, player, it, tier, "fresh drop");
    char line[160];
    snprintf(line, sizeof line, dm_str(B, "dmWingsDrop"), tier);
    dm_game_notice(B, line);
    return 1;
}

static struct { uint32_t id; uint8_t dead, skip; } E[128];
static int nE;
static uint32_t g_fixed[64]; static int g_nfixed;   // charm ids already rescue-stamped this run

// Rescue pass for v1 charms (and any wing charm whose stats did not stick):
// scan the player's own items (container [player+0x90], magic 0x01020304, first
// item +0x10, next = item data +0xb0; mode 0 = stored, page data+0x55:
// 0 inventory / 3 cube / 4 stash -- same layout as dm_runeword.c). A wing charm
// is cm3 + quality 4 + ilvl 91..95. If its strength/life totals are below the
// tier values, the wing stats are missing: stamp once per item id per run.
static void rescue_scan(uint64_t G, uint64_t player) {
    int cls = cm3_cls(G); if (cls < 0) return;
    uint64_t inv = rd(player + 0x90);
    if (!inv || *(uint32_t *)(uintptr_t)inv != 0x01020304u) return;
    for (uint64_t it = rd(inv + 0x10), k = 0; it && k < 1024; k++) {
        uint64_t d = rd(it + 0x10); if (!d) break;
        uint64_t next = rd(d + 0xb0);
        int ilvl = *(int32_t *)(uintptr_t)(d + 0x38);
        if ((int)*(uint32_t *)(uintptr_t)(it + 4) == cls && *(uint32_t *)(uintptr_t)(it + 0xc) == 0
            && *(int32_t *)(uintptr_t)d == 4 && ilvl >= 91 && ilvl <= 95) {
            int tier = ilvl - 90;
            int want_str = k_tier[tier].s[0].val;                 // first entry is strength
            int want_life = 0;
            for (int i = 0; i < k_tier[tier].n; i++) if (k_tier[tier].s[i].stat == 7) want_life = k_tier[tier].s[i].val;
            uint32_t id = *(uint32_t *)(uintptr_t)(it + 8);
            int done = 0; for (int i = 0; i < g_nfixed; i++) done |= g_fixed[i] == id;
            if (!done && (gs(it, 0) < want_str || gs(it, 7) < want_life)) {
                if (g_nfixed < (int)(sizeof g_fixed / sizeof *g_fixed)) g_fixed[g_nfixed++] = id;
                LOG("wings: rescue charm id %u tier %d page %u (str %d want %d, life %d want %d)",
                    id, tier, *(uint8_t *)(uintptr_t)(d + 0x55), gs(it, 0), want_str, gs(it, 7) >> 8, want_life >> 8);
                stamp_wing(G, player, it, tier, "rescue");
            }
        }
        it = next;
    }
}
static uint64_t g_G; static uint32_t g_last_t;

void dm_wings_tick(uint64_t G, uint64_t player, uint8_t *main_base) {
    B = main_base; if (!G || !player || !B) return;
    { const char *e = getenv("DM_WINGS"); if (e && e[0] == '0') return; }
    if (!dm_custom_get("wings")) return;
    uint32_t t = *(volatile uint32_t *)(uintptr_t)(G + 0x170);
    if (G != g_G || t < g_last_t) { g_G = G; nE = 0; g_nfixed = 0; }   // new run (same test as dm_kills)
    if (t % 25 == 0) rescue_scan(G, player);
    g_last_t = t;
    int diff = *(uint8_t *)(uintptr_t)(G + 0x104); if (diff > 2) return;
    for (int b = 0; b < 128; b++) for (uint64_t u = rd(G + 0x2230 + 1 * 0x400 + 8 * b); u; u = rd(u + 0x158)) {
        int cls = (int)*(uint32_t *)(uintptr_t)(u + 4);
        int act = boss_act(cls), is_su = 0;
        if (!act) {
            uint64_t md = rd(u + 0x10);
            if (!md || !(*(uint8_t *)(uintptr_t)(md + 0x1a) & 2)) continue;   // not a super unique
            is_su = 1;
        }
        uint32_t id = *(uint32_t *)(uintptr_t)(u + 8), m = *(uint32_t *)(uintptr_t)(u + 0xc);
        int dead = m == 0 || m == 12;
        int e = 0; while (e < nE && E[e].id != id) e++;
        if (e == nE) {
            if (nE == (int)(sizeof E / sizeof *E)) { memmove(E, E + 1, sizeof E - sizeof *E); nE--; e--; }
            memset(&E[e], 0, sizeof *E); E[e].id = id; nE++;
            E[e].skip = (uint8_t)(dead || dm_bossrush_owns(id));
            E[e].dead = (uint8_t)dead;
            LOG("wings: tick %u saw %s cls %d id %u mode %u%s", t, is_su ? "superunique" : "act boss", cls, id, m, E[e].skip ? " (skip)" : "");
        }
        if (E[e].skip || E[e].dead || !dead) continue;
        E[e].dead = 1;
        if (dm_rift_swept(id)) { LOG("wings: id %u swept by rift, no drop", id); continue; }
        if (is_su) {
            act = act_of_level(dm_unit_level(player));
            if (!act) act = 1;
            int roll = rnd100();
            LOG("wings: superunique cls %d died, roll %d (need <20)", cls, roll);
            if (roll >= 20) continue;
        }
        drop_wing(G, player, u, tier_of(act, diff));
    }
}
