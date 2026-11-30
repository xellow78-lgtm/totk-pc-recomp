// Adapted from MacNativeGames games/totk/runtime/game_patches.c @ ebe621d (MIT, Copyright (c) 2026 MacNativeGames
// contributors): the player chain of its speed survey (world_survey.c player_actor), as in runtime/frame_rate.c
// player_pos.
// Master Cycle Zero summon: a wedge on the third page of the BotW Abilities mod's ability wheel (1.4.3 only).
//
// The BotW Abilities plugin (a mod's subsdk, layout plugin<N>) builds its wheel pages when the wheel opens. Its
// wheel-open code (plugin+0x61ebc) reads a provider pointer at plugin+0x3506a0 (.bss); nothing in the plugin writes that
// pointer, and when it is set the wheel gets a third page whose eight wedges come from the provider. The provider is
// six function pointers:
//   +0x00 fn() -> bool        NULL, or bit 0 set: the BotW page stays (plugin+0x61ed4)
//   +0x08 fn(cursor) -> char* the wedge's icon path, NULL for an empty wedge (plugin+0x61b7c)
//   +0x10 fn(cursor) -> bool  bit 0: the wedge can be picked (plugin+0x61b90)
//   +0x18 fn(cursor) -> bool  the second wedge flag; the BotW page passes 0 there (plugin+0x62324)
//   +0x20 fn(cursor) -> char16_t* the caption, NULL for the plugin's empty one (plugin+0x628f0)
//   +0x28 fn(cursor)          the pick, when the wheel closes on a pickable wedge and is not cancelled (plugin+0x62100)
// plugins_start (runtime/plugin_init.c) calls mastercycle_attach once the plugins' inits ran: it finds the plugin by
// the instructions that read the pointer and writes a provider whose functions live on the patch page.
//
// Wedge 0 summons MasterCycleZero, the actor the Master Cycle Zero mod adds to the romfs (its RSDB row and packs come
// through the mod merge; without them the game refuses the request and the log says so). The pick makes the request
// the plugin makes for its remote bombs (plugin+0x156ec): main+0x599670 (1.2.1: main+0xab92cc, the plugin's own
// address map) on the instance at [main+0x3ad7450] (1.2.1: [main+0x4722920]), with
//   x1 = &{actor name, 0}, x2 = &params, x3 = 0, w4 = 1, x5..x7 = 0, stack [0] = byte 0, [8] = &u32 result,
//   [16] = &qword out (the second word of the name pair, as the plugin passes it).
// params, 0x98 bytes, zero but for: +0x00 position, +0x0c rotation (3x3, rows), +0x30 scale (1, 1, 1),
// +0x40 a pointer to an empty string, +0x90 the byte 7. main+0x599670 reads the stack arguments at [x29+0x60..]
// after its 0x60-byte push, so they sit at the caller's sp, which this code lowers below the plugin's frame for the call.
// Link's actor keeps its position at +0x2b4 and its rotation at +0x2c0 (rows; +0x2c8 and +0x2e0 are the forward
// vector's x and z, which the plugin uses for its throw). The bike appears SPAWN_AHEAD metres in front of Link, a little
// above his feet, turned his way.
//
// This is stage 1 of the summon: one request per pick, no limit on bikes and no battery cost yet.
// TOTK_MASTER_CYCLE=0: no wedge. TOTK_MASTER_CYCLE_ACTOR=<name>: the wedge summons that actor instead.
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "cfg.h"
#include "host.h"
#include "layout.h"

#if __has_include("patches.h")
#include "patches.h"
#endif

#ifdef RT_PATCH_PAGE

#define HOST_ICON    (RT_PATCH_PAGE + 0xe70)
#define HOST_PICKABLE (RT_PATCH_PAGE + 0xe80)
#define HOST_FLAG2   (RT_PATCH_PAGE + 0xe90)
#define HOST_CAPTION (RT_PATCH_PAGE + 0xea0)
#define HOST_PICK    (RT_PATCH_PAGE + 0xeb0)

#define PROVIDER_SLOT 0x3506a0      // plugin .bss: the provider pointer
#define SPAWN_FN      0x599670      // main, 1.4.3
#define SPAWN_INST    0x3ad7450     // main, 1.4.3: the instance pointer
#define PLAYER_ROOT   0x3add238     // main, 1.4.3: as frame_rate.c player_pos
#define SPAWN_AHEAD   2.5f
#define SPAWN_UP      0.5f
#define BIKE_WEDGE    0

// Instructions of the BotW Abilities build this code knows, at plugin offsets: the loads of the provider pointer
// (adrp-relative, so the same words wherever the plugin is placed).
static const struct { uint32_t off, w[3]; } known[] = {
    {0x61b68, {0xf0001773, 0xd2800014, 0xf9435261}},
    {0x61ec4, {0xf9435000, 0xb4000260, 0x52800021}},
    {0x620fc, {0xf9435000, 0xf9401401, 0x2a1603e0}},
    {0x628d8, {0xf94352c0, 0xf9400401, 0x2a1403e0}},
};

typedef struct {
    uint64_t provider[6];
    char icon[48], name[32], empty[8];
    uint16_t caption[24];
} Block;
static Block *blk;   // guest-visible (mem_kernel_alloc)

static uint64_t u64_at(uint64_t a) { return *(volatile uint64_t *)(uintptr_t)a; }

static uint64_t guest(const void *p) { return (uint64_t)(uintptr_t)p; }

static void host_icon(Cpu *c) { c->x[0] = (uint32_t)c->x[0] == BIKE_WEDGE ? guest(blk->icon) : 0; }
static void host_pickable(Cpu *c) { c->x[0] = (uint32_t)c->x[0] == BIKE_WEDGE; }
static void host_flag2(Cpu *c) { c->x[0] = 0; }
static void host_caption(Cpu *c) { c->x[0] = (uint32_t)c->x[0] == BIKE_WEDGE ? guest(blk->caption) : 0; }

// Link's actor: the resident actor named "Player" (frame_rate.c player_pos, 1.4.3 root). 0 while there is none.
static uint64_t player_actor(void) {
    uint64_t module = MOD_MAIN_BASE + PLAYER_ROOT;
    if (!mem_guest_readable(module, 8) || !(module = u64_at(module)) || !mem_guest_readable(module + 0x1e8, 8)) return 0;
    uint64_t scene = u64_at(module + 0x1e8);
    if (!scene || !mem_guest_readable(scene + 0x50, 0x10)) return 0;
    int32_t count = *(volatile int32_t *)(uintptr_t)(scene + 0x50);
    if (count < 14 || count > 256) return 0;
    uint64_t comps = u64_at(scene + 0x58);
    if (!comps || !mem_guest_readable(comps + 13 * 8, 8)) return 0;
    uint64_t resident = u64_at(comps + 13 * 8);
    if (!resident || !mem_guest_readable(resident + 0x20, 0x10)) return 0;
    count = *(volatile int32_t *)(uintptr_t)(resident + 0x20);
    if (count < 1 || count > 64) return 0;
    uint64_t links = u64_at(resident + 0x28);
    if (!links || !mem_guest_readable(links, (uint64_t)count * 0x70)) return 0;
    for (int i = 0; i < count; i++) {
        uint64_t data = u64_at(links + (uint64_t)i * 0x70 + 8);
        if (!data || !mem_guest_readable(data + 0x40, 8)) continue;
        uint64_t actor = u64_at(data + 0x40);
        if (!actor || !mem_guest_readable(actor + 0x218, 8) || !mem_guest_readable(actor + 0x2b4, 0x30)) continue;
        uint64_t name = u64_at(actor + 0x218);
        if (name && mem_guest_readable(name, 7) && !memcmp((const void *)(uintptr_t)name, "Player", 7)) return actor;
    }
    return 0;
}

static void host_pick(Cpu *c) {
    static uint64_t picks;
    if ((uint32_t)c->x[0] != BIKE_WEDGE) return;
    uint64_t n = ++picks;
    uint64_t player = player_actor();
    if (!player) {
        rt_log("mastercycle: summon refused, Link's actor not found");
        return;
    }
    uint64_t slot = MOD_MAIN_BASE + SPAWN_INST, inst = mem_guest_readable(slot, 8) ? u64_at(slot) : 0;
    if (!inst || (inst & 7) || !mem_guest_readable(inst, 0x100)) {
        rt_log("mastercycle: summon refused, the actor creator at main+%#x is not set up (%#llx)", SPAWN_INST,
               (unsigned long long)inst);
        return;
    }
    float pos[3], rot[9];
    memcpy(pos, (const void *)(uintptr_t)(player + 0x2b4), sizeof pos);
    memcpy(rot, (const void *)(uintptr_t)(player + 0x2c0), sizeof rot);
    float fx = rot[2], fz = rot[8], len = sqrtf(fx * fx + fz * fz);
    if (!isfinite(pos[0]) || !isfinite(pos[1]) || !isfinite(pos[2]) || !isfinite(len) || len < 0.01f) {
        rt_log("mastercycle: summon refused, Link's position or facing is not usable");
        return;
    }
    pos[0] += fx / len * SPAWN_AHEAD, pos[1] += SPAWN_UP, pos[2] += fz / len * SPAWN_AHEAD;

    uint64_t sp0 = c->sp, frame = (sp0 - 0x200) & ~0xfull;
    uint8_t *f = (uint8_t *)(uintptr_t)frame;
    memset(f, 0, 0x100);
    uint64_t holder = frame + 0x40, out = frame + 0x48, result = frame + 0x50, params = frame + 0x60;
    *(uint64_t *)(f + 0x08) = result;   // stack argument 1
    *(uint64_t *)(f + 0x10) = out;      // stack argument 2; argument 0 is the zero byte at +0
    *(uint64_t *)(f + 0x40) = guest(blk->name);
    float *pf = (float *)(f + 0x60);
    memcpy(pf, pos, sizeof pos);
    memcpy(pf + 3, rot, sizeof rot);
    pf[12] = pf[13] = pf[14] = 1.0f;
    *(uint64_t *)(f + 0x60 + 0x40) = guest(blk->empty);
    f[0x60 + 0x90] = 7;

    c->sp = frame;
    uint64_t r = rt_call(c, MOD_MAIN_BASE + SPAWN_FN, 8, inst, holder, params, (uint64_t)0, (uint64_t)1, (uint64_t)0,
                         (uint64_t)0, (uint64_t)0);
    c->sp = sp0;
    rt_log("mastercycle: summon %llu: %s at %.1f %.1f %.1f, accepted %u, result %u", (unsigned long long)n, blk->name,
           pos[0], pos[1], pos[2], (unsigned)(r & 0xff), *(uint32_t *)(f + 0x50));
}

void mastercycle_attach(void) {
    if (!RT_V143) return;
    const char *e = cfg_get("TOTK_MASTER_CYCLE");
    if (e && !strcmp(e, "0")) return;
    for (int i = 0; i < ldr_count(); i++) {
        const RtLoaded *m = ldr_module(i);
        if (!m->plugin || m->size < PROVIDER_SLOT + 8) continue;
        int ok = 1;
        for (unsigned k = 0; ok && k < sizeof known / sizeof *known; k++)
            ok = !memcmp((const void *)(uintptr_t)(m->base + known[k].off), known[k].w, sizeof known[k].w);
        if (!ok) continue;
        uint64_t slot = m->base + PROVIDER_SLOT;
        if (u64_at(slot)) {
            rt_log("mastercycle: %s already has a wheel page provider (%#llx); no Master Cycle wedge", m->name,
                   (unsigned long long)u64_at(slot));
            return;
        }
        if (!blk && !(blk = mem_kernel_alloc(sizeof *blk, 16))) {
            rt_log("mastercycle: no guest memory for the wheel page");
            return;
        }
        strcpy(blk->icon, "UI/Tex/Icon/Obj_AmiiboItem.bntx");   // the Master Cycle Zero mod's icon
        // TOTK_MASTER_CYCLE_ACTOR: another actor to summon instead (a test of the request with a game actor)
        const char *actor = cfg_get("TOTK_MASTER_CYCLE_ACTOR");
        if (!actor || !*actor || strlen(actor) >= sizeof blk->name) actor = "MasterCycleZero";
        strcpy(blk->name, actor);
        const char *cap = "Master Cycle Zero";
        for (int k = 0; cap[k]; k++) blk->caption[k] = (uint8_t)cap[k];
        blk->provider[0] = 0;
        blk->provider[1] = HOST_ICON;
        blk->provider[2] = HOST_PICKABLE;
        blk->provider[3] = HOST_FLAG2;
        blk->provider[4] = HOST_CAPTION;
        blk->provider[5] = HOST_PICK;
        *(volatile uint64_t *)(uintptr_t)slot = guest(blk->provider);
        rt_log("mastercycle: Master Cycle Zero wedge on the third page of %s's wheel (BotW Abilities) "
               "(TOTK_MASTER_CYCLE=0: none)", m->name);
        return;
    }
    rt_log("mastercycle: no BotW Abilities plugin of the build this code knows; no Master Cycle wedge");
}

__attribute__((constructor)) static void mastercycle_register(void) {
    rt_register_host(HOST_ICON, host_icon);
    rt_register_host(HOST_PICKABLE, host_pickable);
    rt_register_host(HOST_FLAG2, host_flag2);
    rt_register_host(HOST_CAPTION, host_caption);
    rt_register_host(HOST_PICK, host_pick);
}

#else
void mastercycle_attach(void) {}
#endif
