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
//   v3: the identify broadcast does NOT carry the stamped stats to the client
//   copy (measured: tier 1 charm gave +50 life in inventory, 163 -> 113 in the
//   cube, yet the tooltip showed only the rolled affix). So the client copy is
//   stamped too, the same way dm_world.c writes stat 72 to the client copy for
//   durability: scan the client item table (main+0x2d603a0, type 4) every
//   5 ticks and stamp any wing charm whose IAS (stat 93, which charms never
//   roll) is below the tier value. Server tick and client frame run on the
//   same thread (dm_potpick.c), so touching the client copy here is the same
//   pattern the durability sync uses from the client pump. The server rescue
//   check also switched to the IAS marker, so a high strength/life affix can
//   no longer mask missing wing stats.
//   Detection mirrors dm_kills.c: server monster table, seen alive first, mode 0/12
//   on a later tick = died once. Boss-rush spawns and rift-swept units never drop.
//   Rates (phase 1 test values): act boss 100%, super unique 20%.
//   Tier: base by act (1,1,2,2,3) + difficulty (0/1/2), capped at 5.
//   v4: the client copy still did not show the lines (life 163 proved the
//   stats apply, tooltip showed only the rolled affix), so the description
//   builder evidently does not read custom stats off the item. The wing lines
//   are appended to the tooltip text itself at submission time.
//   v5: still nothing on device, and the tooltip box was not docked to the
//   side panel either, so it is unclear the OBS_TOOLTIP callback ran at all
//   (or that the edited dm_cursor.c was in the build). dm_wings.c now
//   registers its own OBS_TOOLTIP callback from the tick (wrapping the
//   original dm_ui_tooltip_obs, so docking still runs; the v4 dm_cursor.c
//   edit may stay or go, the append is idempotent), identifies the charm by
//   recorded wing-charm ids (rescue/client scans) instead of only by the
//   client unit lookup, tries both text slots (regs[1] / regs[5]), and
//   posts a repeating diagnostic notice until a tooltip append succeeds:
//   "Wings v5 t<tier> gate<0/1> tip<hit>/<calls> st<stage> <code>".
//   Stage: 1 no cursor item, 2 hovered item is not cm3, 3 cm3 not
//   recognised as a wing charm, 4 appended. If the product has no
//   OBS_TOOLTIP gate (gate0), hovering the charm posts a one-line stat
//   summary notice instead.
//   v6: tooltip lines show, but the character page only moved for life
//   (113 <-> 163 cube/inventory; Str/Dex/Vit/resists unchanged). Either
//   the player's totals snapshot the item stats at move time and never
//   re-merge the stamped entries, or the server totals have them and the
//   client display does not. Every 25 ticks the tick now rewrites the
//   player's base Strength entry with its own value on both the server
//   and client player, which runs the original totals recompute
//   (0x5bc1f0 -> 0x5bbcd0), and the diagnostic notice reports server /
//   client totals: "Wings v6 S<srv>/<cli> D.. V.. F.. L<client life>".
//   v7: measured S41/36 D47/42 V73/63 F71/66 with the charm in inventory
//   and 36/42/63/66 on both sides with it in the cube: the server totals
//   are fully right, only the client display totals lack the wing stats
//   (its equipment snapshot never picks up the stamped entries). So the
//   tick mirrors the server-client total difference for every wing stat
//   into the client player's base entries every 25 ticks; primary stats
//   first, then derived ones (life/mana/AR/defense) by the remaining
//   difference, so formula effects are not double-counted. Moving the
//   charm to the cube drops the server totals and the mirror subtracts
//   back out. Client base entries are never saved. Tooltip lines are
//   also appended in reverse now: the widget draws the appended block
//   bottom-up, so this displays Wing Tier first.
//   v8: visible wings. The tick publishes dm_wing_view (active tier = highest
//   wing charm in the inventory proper, mode 0 / page 0, so cube/stash/belt
//   do not count; client player feet/head projected with the game's own
//   main+0x90d110, the same projection dm_world.c uses for map goals).
//   The iOS front end (dm_wing_hud.m) draws a flapping wing layer behind
//   the character from wingart/wing_t<tier>_<frame>.png. Overlay only:
//   no engine sprite is touched, so other players / replays never see it.
//   v9: v8 never drew: active_tier read mode/page from data+0x45/0x46;
//   the real layout (rescue_scan above, dm_runeword.c) is mode = unit+0xc,
//   page = data+0x55, so the active tier stayed 0. Fixed; the diag notice
//   now ends with T<active tier> F<front-end status> (dm_wings_front_status).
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
#include "dm_cursor_item.h"
#include "dm_uiscreen.h"
#include <stdatomic.h>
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

static int tier_stat(int tier, int stat) {
    for (int i = 0; i < k_tier[tier].n; i++) if (k_tier[tier].s[i].stat == stat) return k_tier[tier].s[i].val;
    return 0;
}
static void stamp_stats(uint64_t it, int tier) {
    for (int i = 0; i < k_tier[tier].n; i++) {
        int st = k_tier[tier].s[i].stat;
        ss(it, st, gsb(it, st) + k_tier[tier].s[i].val);
    }
}
// Stamp the CLIENT copy of a wing charm (tooltip reads this copy). IAS is the
// marker: a plain grand charm never rolls it, so below-tier IAS = wing stats
// missing on this copy. No once-only guard: if a later item update overwrites
// the client copy, the next scan sees the marker missing and stamps again;
// if the stamp stuck, the marker is present and this is a no-op.
static void client_stamp_item(uint64_t it, int tier, const char *why) {
    int want = tier_stat(tier, 93);
    if (!want || gs(it, 93) >= want) return;
    stamp_stats(it, tier);
    LOG("wings: client-stamped tier %d on charm id %u mode %u (%s), ias readback %d, str %d, life %d",
        tier, *(uint32_t *)(uintptr_t)(it + 8), *(uint32_t *)(uintptr_t)(it + 0xc), why,
        gs(it, 93), gs(it, 0), gs(it, 7) >> 8);
}
static uint64_t client_find_item(uint32_t id) {   // same lookup as dm_world.c w_find(4, id)
    return ((uint64_t (*)(uint64_t, uint32_t, uint32_t, uint32_t))(B + DA(0x45f5f0)))(
        (uint64_t)(uintptr_t)(B + DA(0x2d603a0) + 4 * 0x400), id & 0x7f, id, 4);
}

// Wing charm ids seen by the rescue/client scans, with their tier: the
// tooltip identifies the hovered charm by id from this list.
static struct { uint32_t id; uint8_t tier; } g_wing[64]; static int g_nwing;
static void remember_wing(uint32_t id, int tier) {
    if (!id || tier < 1 || tier > 5) return;
    for (int i = 0; i < g_nwing; i++) if (g_wing[i].id == id) { g_wing[i].tier = (uint8_t)tier; return; }
    if (g_nwing < (int)(sizeof g_wing / sizeof *g_wing)) { g_wing[g_nwing].id = id; g_wing[g_nwing].tier = (uint8_t)tier; g_nwing++; }
}
static int wing_tier_of(uint32_t id) {
    for (int i = 0; i < g_nwing; i++) if (g_wing[i].id == id) return g_wing[i].tier;
    return 0;
}
static int g_tip_calls, g_tip_hit, g_tip_stage; static char g_tip_code[8];

// Tooltip lines for the wing stats, appended to the description text the
// game submits (OBS_TOOLTIP gate, regs[1] = text; dm_cursor.c calls this
// before its docking/measure pass so the box height includes the lines).
// The hovered item comes from dm_cursor_item (the game's own hover object);
// the tier is read off the client copy, same identification as client_scan.
static const struct { int16_t stat; const char *fmt; } k_line[] = {
    {0, "+%d to Strength"}, {1, "+%d to Energy"}, {2, "+%d to Dexterity"},
    {3, "+%d to Vitality"}, {7, "+%d to Life"}, {9, "+%d to Mana"},
    {19, "+%d to Attack Rating"}, {25, "+%d%% Enhanced Damage"},
    {31, "+%d Defense"},
    {39, "Fire Resist +%d%%"}, {41, "Lightning Resist +%d%%"},
    {43, "Cold Resist +%d%%"}, {45, "Poison Resist +%d%%"},
    {78, "%d%% Better Chance of Getting Magic Items"},
    {79, "%d%% Extra Gold from Monsters"},
    {93, "%d%% Increased Attack Speed"}, {96, "%d%% Faster Run/Walk"},
    {99, "%d%% Faster Hit Recovery"}, {102, "%d%% Faster Block Rate"},
    {105, "%d%% Faster Cast Rate"},
};
void dm_wings_tooltip(const uint64_t *regs) {
    g_tip_calls++;
    if (!regs) return;
    // Text slot: regs[1] is the submitted text, regs[5] a second text;
    // append to whichever carries the item description.
    int slot = 1;
    const char *txt = (const char *)(uintptr_t)regs[1];
    if (!txt || (!strstr(txt, "Charm") && !strchr(txt, '\n'))) {
        uint64_t p5 = regs[5];
        if (p5 > 0x10000 && p5 < 0x800000000000ull) {
            const char *t5 = (const char *)(uintptr_t)p5;
            if (strstr(t5, "Charm") || strchr(t5, '\n')) { slot = 5; txt = t5; }
        }
    }
    if (!txt) return;
    if (strstr(txt, "Wing Tier")) { g_tip_stage = 4; return; }   // already appended
    int tier = 0;
    dm_cursor_item_info ci;
    if (!dm_cursor_item(&ci)) {
        g_tip_stage = 1;
        if (g_nwing == 1 && strstr(txt, "Grand Charm")) tier = g_wing[0].tier;
        if (!tier) return;
    } else {
        snprintf(g_tip_code, sizeof g_tip_code, "%s", ci.code);
        if (strcmp(ci.code, "cm3")) { g_tip_stage = 2; return; }
        tier = wing_tier_of(ci.id);
        if (!tier && B) {
            uint64_t cit = client_find_item(ci.id);
            uint64_t d = cit ? rd(cit + 0x10) : 0;
            int ilvl = d ? *(int32_t *)(uintptr_t)(d + 0x38) : 0;
            if (d && *(int32_t *)(uintptr_t)d == 4 && ilvl >= 91 && ilvl <= 95) tier = ilvl - 90;
        }
        if (!tier && g_nwing == 1 && strstr(txt, "Grand Charm")) tier = g_wing[0].tier;
        if (!tier) { g_tip_stage = 3; return; }
    }
    static char buf[2048];
    int n = snprintf(buf, sizeof buf, "%s", txt);
    for (int i = k_tier[tier].n - 1; i >= 0 && n > 0 && n < (int)sizeof buf - 96; i--) {
        int st = k_tier[tier].s[i].stat, v = k_tier[tier].s[i].val;
        if (st == 7 || st == 9) v >>= 8;   // life/mana fixed point
        for (unsigned j = 0; j < sizeof k_line / sizeof *k_line; j++)
            if (k_line[j].stat == st) {
                n += snprintf(buf + n, sizeof buf - n, "\n\xee\x81\xbe" "3");
                n += snprintf(buf + n, sizeof buf - n, k_line[j].fmt, v);
                break;
            }
    }
    if (n > 0 && n < (int)sizeof buf - 32)
        n += snprintf(buf + n, sizeof buf - n, "\n\xee\x81\xbe" "4Wing Tier %d", tier);
    if (n > 0 && n < (int)sizeof buf) {
        ((uint64_t *)(uintptr_t)regs)[slot] = (uint64_t)(uintptr_t)buf;
        g_tip_hit++; g_tip_stage = 4;
    }
}
// Own OBS_TOOLTIP callback, registered from the tick: append first, then
// the original dm_cursor.c handler (docking + occupied-area note). If the
// v4 dm_cursor.c edit is still in the build it calls dm_wings_tooltip
// again inside dm_ui_tooltip_obs; the "Wing Tier" check makes that a no-op.
static void wings_tip_obs(const uint64_t *regs) {
    void dm_ui_tooltip_obs(const uint64_t *);
    dm_wings_tooltip(regs);
    dm_ui_tooltip_obs(regs);
}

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
    stamp_stats(it, tier);
    uint64_t d = rd(it + 0x10);
    if (d) *(uint32_t *)(uintptr_t)(d + 0x18) &= ~0x10u;   // force re-identify broadcast
    int r = ((int (*)(uint64_t, uint64_t, uint64_t))(B + DA(0x78acf0)))(G, player, it);
    LOG("wings: stamped tier %d on charm id %u (%s), identify -> %d, str readback %d, life readback %d",
        tier, *(uint32_t *)(uintptr_t)(it + 8), why, r, gs(it, 0), gs(it, 7) >> 8);
    uint64_t cit = client_find_item(*(uint32_t *)(uintptr_t)(it + 8));
    if (cit) client_stamp_item(cit, tier, why);   // may not exist yet on a fresh drop; client_scan catches it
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
    remember_wing(*(uint32_t *)(uintptr_t)(it + 8), tier);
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
// is cm3 + quality 4 + ilvl 91..95. If its IAS total is below the tier value
// (charms never roll IAS), the wing stats are missing: stamp once per id.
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
            remember_wing(*(uint32_t *)(uintptr_t)(it + 8), tier);
            int want_ias = tier_stat(tier, 93);
            uint32_t id = *(uint32_t *)(uintptr_t)(it + 8);
            int done = 0; for (int i = 0; i < g_nfixed; i++) done |= g_fixed[i] == id;
            if (!done && gs(it, 93) < want_ias) {
                if (g_nfixed < (int)(sizeof g_fixed / sizeof *g_fixed)) g_fixed[g_nfixed++] = id;
                LOG("wings: rescue charm id %u tier %d page %u (ias %d want %d, str %d, life %d)",
                    id, tier, *(uint8_t *)(uintptr_t)(d + 0x55), gs(it, 93), want_ias, gs(it, 0), gs(it, 7) >> 8);
                stamp_wing(G, player, it, tier, "rescue");
            }
        }
        it = next;
    }
}
// Client-copy pass: every client item unit (type 4 buckets at
// main+0x2d603a0 + 4*0x400, next = unit+0x158, same walk as dm_world.c /
// dm_pouch.c) that is a wing charm gets its client copy stamped if the IAS
// marker is missing. Covers ground, inventory, cube and stash copies, and
// re-stamps if an item update overwrote the copy after an earlier stamp.
// Diagnostic notice (v5): posted from the tick until a tooltip append
// succeeds, at most 4 times per run, ~15 s apart.
static int g_diag_n; static uint32_t g_diag_at, g_first_t; static int g_tip_reg;
static uint64_t g_player;
static uint64_t cli_player(void) {
    return ((uint64_t (*)(uint32_t))(B + DA(0x45f9d0)))(*(uint32_t *)(B + DA(0x2d20e4c)));
}
// Mirror server totals into the client player's base entries (v7, see
// header). Primary stats first; derived stats by remaining difference.
static void mirror_client(uint64_t player) {
    uint64_t cp = cli_player();
    if (!player || !cp || cp == player) return;
    static const int pri[] = { 0, 1, 2, 3, 25, 39, 41, 43, 45, 78, 79, 93, 96, 99, 102, 105 };
    static const int der[] = { 7, 9, 19, 31 };
    for (unsigned i = 0; i < sizeof pri / sizeof *pri; i++) {
        int st = pri[i], d = gs(player, st) - gs(cp, st);
        if (d) ss(cp, st, gsb(cp, st) + d);
    }
    for (unsigned i = 0; i < sizeof der / sizeof *der; i++) {
        int st = der[i], d = gs(player, st) - gs(cp, st);
        if (d) ss(cp, st, gsb(cp, st) + d);
    }
}
static int g_wv_tier; static _Atomic int g_front_status;
void dm_wings_front_status(int code) { atomic_store(&g_front_status, code); }
static void wings_diag(uint32_t t) {
    if (!g_first_t) g_first_t = t;
    if (g_diag_n >= 8 || t - g_first_t < 25) return;
    if (g_diag_n && t - g_diag_at < 375) return;
    g_diag_n++; g_diag_at = t;
    uint64_t cp = cli_player();
    char line[160];
    snprintf(line, sizeof line, "Wings v10 S%d/%d D%d/%d V%d/%d F%d/%d L%d T%d F%d",
             g_player ? gs(g_player, 0) : -1, cp ? gs(cp, 0) : -1,
             g_player ? gs(g_player, 2) : -1, cp ? gs(cp, 2) : -1,
             g_player ? gs(g_player, 3) : -1, cp ? gs(cp, 3) : -1,
             g_player ? gs(g_player, 39) : -1, cp ? gs(cp, 39) : -1,
             cp ? gs(cp, 7) >> 8 : -1, g_wv_tier, atomic_load(&g_front_status));
    dm_game_notice(B, line);
    LOG("wings: %s (known charms %d, tip %d/%d st%d)", line, g_nwing, g_tip_hit, g_tip_calls, g_tip_stage);
}
// Fallback when the product has no OBS_TOOLTIP gate: hovering a wing
// charm posts its stat summary as a notice, once per hover.
static const char *k_summary[6] = { "",
    "Wing Tier 1: +5 Str +5 Dex +10 Vit +30 Life, Res +5, IAS +5%",
    "Wing Tier 2: +10 Str/Energy/Dex +15 Vit +50 Life +30 Mana +50 Def, Res +10, IAS +10%, Gold +10%",
    "Wing Tier 3: +15 Str/Energy/Dex +20 Vit +80 Life +50 Mana +100 Def, Res +15, IAS/FRW/FCR +10/15/10%, ED +15%",
    "Wing Tier 4: +20 Str/Energy/Dex +25 Vit +120 Life +80 Mana +200 Def, Res +20, IAS/FRW/FCR/FHR +15/20/15/15%, AR +200",
    "Wing Tier 5: +25 Str/Energy/Dex +30 Vit +180 Life +120 Mana +300 Def, Res +25, IAS/FRW/FCR/FHR/FBR +25/20/20/20/20%, MF/Gold +40%, AR +300" };
static uint32_t g_hover_id;
static void wings_hover_fallback(void) {
    if (gate_obs_present(OBS_TOOLTIP)) return;
    dm_cursor_item_info ci;
    int tier = dm_cursor_item(&ci) && !strcmp(ci.code, "cm3") ? wing_tier_of(ci.id) : 0;
    if (!tier) { g_hover_id = 0; return; }
    if (ci.id == g_hover_id) return;
    g_hover_id = ci.id;
    dm_game_notice(B, k_summary[tier]);
}

// ---- visible wings view (v8) ----
// Active tier: highest wing charm in the inventory proper (mode 0, page 0).
// Same container walk as rescue_scan; cheap enough every 5 ticks so moving
// the charm to the cube drops the wings within a fifth of a second.
static int active_tier(uint64_t G, uint64_t player) {
    int cls = cm3_cls(G); if (cls < 0) return 0;
    uint64_t inv = rd(player + 0x90);
    if (!inv || *(uint32_t *)(uintptr_t)inv != 0x01020304u) return 0;
    int best = 0;
    for (uint64_t it = rd(inv + 0x10), k = 0; it && k < 1024; k++) {
        uint64_t d = rd(it + 0x10); if (!d) break;
        uint64_t next = rd(d + 0xb0);
        int ilvl = *(int32_t *)(uintptr_t)(d + 0x38);
        if ((int)*(uint32_t *)(uintptr_t)(it + 4) == cls && *(int32_t *)(uintptr_t)d == 4
            && ilvl >= 91 && ilvl <= 95
            && *(uint32_t *)(uintptr_t)(it + 0xc) == 0 && *(uint8_t *)(uintptr_t)(d + 0x55) == 0   // mode 0, page 0 = inventory (v9 fix)
            && ilvl - 90 > best) best = ilvl - 90;
        it = next;
    }
    return best;
}
static _Atomic int g_wv_seq;
static dm_wing_view g_wv;
static int g_wv_log_tier = -1;
int dm_wings_view(dm_wing_view *out) {
    for (int t = 0; t < 4; t++) {
        uint32_t a = atomic_load(&g_wv_seq); if (a & 1) continue;
        *out = g_wv;
        if (atomic_load(&g_wv_seq) == a) return out->tier;
    }
    out->tier = 0; return 0;
}
static void publish_view(int tier) {
    dm_wing_view v; memset(&v, 0, sizeof v);
    uint64_t cp = tier ? cli_player() : 0;
    int W = 0, H = 0;
    uint64_t scene = cp ? rd((uint64_t)(uintptr_t)(B + DA(0x2e2a698))) : 0;
    if (cp && scene && dm_uiscreen_ingame() && dm_screen_real(&W, &H) && W > 0 && H > 0) {
        float f[2], hd[2];
        int (*proj)(uint64_t, uint64_t, float *, int) = (int (*)(uint64_t, uint64_t, float *, int))(B + DA(0x90d110));
        if (proj(scene, cp, f, 0) && proj(scene, cp, hd, 1)) {
            v.tier = tier;
            v.mode = (int)*(uint32_t *)(uintptr_t)(cp + 0xc);
            v.sx = f[0] / W;
            v.sy = (f[1] + dm_ui_proj_dy()) / H;
            v.hy = (hd[1] + dm_ui_proj_dy()) / H;
        }
    }
    atomic_fetch_add(&g_wv_seq, 1); g_wv = v; atomic_fetch_add(&g_wv_seq, 1);
    if (v.tier != g_wv_log_tier) {
        g_wv_log_tier = v.tier;
        LOG("wings: view tier %d mode %d feet %.3f,%.3f head %.3f", v.tier, v.mode, v.sx, v.sy, v.hy);
    }
}
static void client_scan(uint64_t G) {
    int cls = cm3_cls(G); if (cls < 0) return;
    for (int b = 0; b < 128; b++) {
        int guard = 0;
        for (uint64_t u = rd((uint64_t)(uintptr_t)(B + DA(0x2d603a0) + 4 * 0x400 + 8 * b));
             u && guard < 4096; u = rd(u + 0x158), guard++) {
            if (*(uint32_t *)(uintptr_t)u != 4) continue;
            if ((int)*(uint32_t *)(uintptr_t)(u + 4) != cls) continue;
            uint64_t d = rd(u + 0x10); if (!d) continue;
            int ilvl = *(int32_t *)(uintptr_t)(d + 0x38);
            if (*(int32_t *)(uintptr_t)d != 4 || ilvl < 91 || ilvl > 95) continue;
            client_stamp_item(u, ilvl - 90, "client scan");
            remember_wing(*(uint32_t *)(uintptr_t)(u + 8), ilvl - 90);
        }
    }
    // Same pass over the client player's own container list (inventory /
    // cube / stash), in case a stored copy is not in the unit table above.
    uint64_t pl = cli_player();
    uint64_t inv = pl ? rd(pl + 0x90) : 0;
    if (!inv || *(uint32_t *)(uintptr_t)inv != 0x01020304u) return;
    for (uint64_t it = rd(inv + 0x10), k = 0; it && k < 1024; k++) {
        uint64_t d = rd(it + 0x10); if (!d) break;
        uint64_t next = rd(d + 0xb0);
        int ilvl = *(int32_t *)(uintptr_t)(d + 0x38);
        if ((int)*(uint32_t *)(uintptr_t)(it + 4) == cls && *(int32_t *)(uintptr_t)d == 4
            && ilvl >= 91 && ilvl <= 95) {
            client_stamp_item(it, ilvl - 90, "client inventory");
            remember_wing(*(uint32_t *)(uintptr_t)(it + 8), ilvl - 90);
        }
        it = next;
    }
}
static uint64_t g_G; static uint32_t g_last_t;

void dm_wings_tick(uint64_t G, uint64_t player, uint8_t *main_base) {
    B = main_base; if (!G || !player || !B) return;
    if (!g_tip_reg) {   // own tooltip callback (v5), before the toggle check
        g_tip_reg = 1;
        if (gate_obs_present(OBS_TOOLTIP)) gate_obs_set(OBS_TOOLTIP, wings_tip_obs);
        LOG("wings: tooltip gate present %d", gate_obs_present(OBS_TOOLTIP));
    }
    { const char *e = getenv("DM_WINGS"); if (e && e[0] == '0') { publish_view(0); return; } }
    if (!dm_custom_get("wings")) { publish_view(0); return; }
    uint32_t t = *(volatile uint32_t *)(uintptr_t)(G + 0x170);
    if (G != g_G || t < g_last_t) { g_G = G; nE = 0; g_nfixed = 0; g_diag_n = 0; g_first_t = 0; g_hover_id = 0; g_wv_tier = 0; g_wv_log_tier = -1; }   // new run (same test as dm_kills)
    g_player = player;
    if (t % 25 == 0) { rescue_scan(G, player); if (g_nwing) mirror_client(player); }
    if (t % 5 == 0) { client_scan(G); wings_hover_fallback(); g_wv_tier = active_tier(G, player); }
    publish_view(g_wv_tier);
    wings_diag(t);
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
