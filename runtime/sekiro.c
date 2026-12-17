// Sekiro posture (TotK 1.4.3): deflects and hits fill an enemy's posture, a full posture breaks it.
//
// Deflects. Every parry goes through the guard reaction lookup (point_attacker_verb, main+0x618918), which also gives
// the attacker. Two earlier sources were dropped: the AI query QueryIsOnHitFlagGuardJust was never asked by a Lynel,
// and the enemy's own hit list flag doubled deflects that lookup had counted.
// Hits. An enemy's life is [[life+0x1830]+8] and its maximum [[life+0x1838]+8] - [[life+0x1848]+8], with life the
// part at +0x2f8 of the actor's +0x228 table (the AI query QueryActorLife, main+0x25c0da4). A drop is a hit.
//
// Posture: a deflect adds a share of the bar set by the enemy's class and tier (DEFLECTS), a hit a fifth of that.
// After IDLE_MS without either it drains by REGEN a second. A first trial on a Lynel never got past 46: the record was
// dropped 10 s after the last parry and the drain, then 15 a second after 2.5 s, emptied it between attacks. A record
// now lives as long as its actor reads, and the drain waits a minute.
//
// Break. The deflect that fills the posture leaves a small or medium enemy at 1 life, so the Ending Blow (or any hit)
// kills it, and takes CUT of a large enemy's or a boss's maximum life; the attacker's verb from the guard reaction table is
// swapped for the stagger its species handles (point_attacker_verb). For 6 s after a break hits do OPEN of their
// damage; otherwise an enemy takes GUARDED of it (sekiro_tick).
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "cfg.h"
#include "host.h"
#include "input.h"
#include "platform/platform.h"

#define MAXP 100.0
#define REGEN 6.0        // per second, after IDLE_MS
#define IDLE_MS 60000    // a minute without a deflect or a hit
#define BIG_LIFE 1000    // with no name: maximum life from which an enemy counts as large
#define GUARDED 0.5       // the share of a hit's damage an enemy takes while its posture holds
#define OPEN 1.3          // and while it is staggered after a break
#define STAGGER_MS 6000   // how long a break leaves the enemy staggered
#define NACT 64          // the receive point tracks every actor with a life that gets hit, 20 and more in a camp

// Classes and tiers. An enemy's class comes from its actor name (species, below) and its tier from the name's tier word
// (Junior red, Middle blue, Senior black or white, Dark silver; Gold the golden tier and Gold_R the tyrant tier of the
// Challenge Mode mod); an enemy with no tier word (Depths of the Kingdom's Enemy_TAE*) gets its tier from its maximum
// life against TIER_LIFE of its class. Deflects to break a posture, by class and tier 1-6: DEFLECTS. A hit adds a fifth
// of a deflect. A break leaves a small or medium enemy at 1 life (the Ending Blow kills it) and takes CUT of a large
// one's or a boss's maximum (Ganondorf: a sixth less than a Lynel's share, his fight has phases). The bar sits HEAD metres above the feet.
enum { C_SMALL, C_MEDIUM, C_LARGE, C_BOSS, C_N };
static const char *const class_name[C_N] = {"small", "medium", "large", "boss"};
static const uint8_t DEFLECTS[C_N][6] = {{2, 2, 3, 3, 4, 5}, {3, 3, 4, 4, 5, 6}, {3, 4, 5, 6, 7, 8}, {4, 5, 6, 7, 8, 9}};
// Set from the base tiers' maximum life (a red Lynel 2000, blue 3000, white 4000, silver 5000; a red Bokoblin 25, blue
// 72, black 240), so that a Depths of the Kingdom enemy lands on the tier its life matches.
static const int TIER_LIFE[C_N][5] = {{50, 150, 400, 1000, 2500},
                                      {150, 500, 800, 2000, 4000},
                                      {2500, 3500, 4500, 6500, 12000},
                                      {800, 1500, 3000, 6000, 9000}};
static const double CUT[C_N] = {0, 0, 0.35, 0.15};
static const float HEAD[C_N] = {2.0f, 3.0f, 3.6f, 2.6f};

// The stagger a break gives, instead of the guard reaction table's verb for the parry. Only species whose AI handles
// the verb get one (the AI modules of each Pack/Actor/Enemy_*.pack, and BSA/InterruptSeqParam/EnemyBase for the
// humanoids, which run EnemyCommon.interruptseq with an InterruptSmashSetting): a Lynel has no InterruptSmash module and
// a smash only threw its body through walls; its interruptweakpointhit module plays StunStart, StunLoop and StunEnd.
// The others keep the table's verb: the break still cuts their life.
#define V_NONE 0
#define V_SMASH 154
#define V_WEAKPOINT 156
#define V_DOWN 188
// Longer prefixes first: the first match wins. Only species a player fights by parrying are listed (weapon users,
// Lynels, constructs, Phantom Ganon, Ganondorf); every other actor is left to the game (no posture, its damage as is):
// a Hinox, Talus, Frox, Molduga or Gleeok cannot be worn down by deflects, and halving their damage would only make
// them longer to kill, and Gloom Hands grab through a guard.
// deflects: a fixed number to break, for the bosses (the player's numbers: 15 for Ganondorf, 20 as the Demon King).
static const struct { const char *prefix; uint8_t cls; uint8_t verb; uint8_t deflects; } species[] = {
    {"Enemy_Ganondorf_Miasma", C_BOSS, V_NONE, 20}, {"Enemy_Ganondorf", C_BOSS, V_NONE, 15},
    {"Enemy_PhantomGanon", C_MEDIUM, V_NONE},
    {"Enemy_Bokoblin_Boss", C_MEDIUM, V_SMASH}, {"Enemy_Bokoblin_Bone", C_SMALL, V_NONE},
    {"Enemy_Bokoblin", C_SMALL, V_SMASH},       {"Enemy_Moriblin_Bone", C_MEDIUM, V_NONE},
    {"Enemy_Moriblin", C_MEDIUM, V_SMASH},      {"Enemy_Lizalfos_Bone", C_SMALL, V_NONE},
    {"Enemy_Lizalfos", C_SMALL, V_SMASH},       {"Enemy_Horablin_Bone", C_MEDIUM, V_NONE},
    {"Enemy_Horablin", C_MEDIUM, V_SMASH},      {"Enemy_Lynel_Bone", C_LARGE, V_NONE},
    {"Enemy_Lynel", C_LARGE, V_WEAKPOINT},      {"Enemy_Zonau_Robot", C_SMALL, V_SMASH},
    {"Enemy_Zonau_Golem", C_LARGE, V_NONE},     {"Enemy_Assassin", C_MEDIUM, V_NONE},
};
// Depths of the Kingdom: Enemy_TAE<number><letter>. The letter names the species of the themed sets 12-15 and 24-31
// (A Bokoblin, B Moblin, C Lynel, D Boss Bokoblin, E Horriblin, F Lizalfos, H Hinox); the others by number (the mod's
// compendium names, Mals ActorMsg/PictureBook). Returns 0 for the ones a player does not parry (Hinoxes, Armos Titans,
// Frox, Talus, Gleeoks, the Flux Construct, Wizzrobes, Kargaroks, Octoroks). Their AI is the mod's own, so only
// species whose base AI is known get a stagger verb.
static int tae_class(const char *n, uint8_t *cls, uint8_t *verb) {
    int num = 0, k = 0;
    while (n[k] >= '0' && n[k] <= '9') num = num * 10 + (n[k++] - '0');
    if (!k) return 0;
    char l = (num >= 12 && num <= 15) || (num >= 24 && num <= 31) ? n[k] : 0;   // Ruby Frox is 23F: no species letter
    *verb = V_NONE;
    switch (l) {
    case 'A': case 'F': *cls = C_SMALL, *verb = V_SMASH; return 1;
    case 'B': case 'D': case 'E': *cls = C_MEDIUM, *verb = V_SMASH; return 1;
    case 'C': *cls = C_LARGE, *verb = V_WEAKPOINT; return 1;
    case 0: break;
    default: return 0;                                                       // H: Spirit Hinox
    }
    switch (num) {
    case 0: if (n[k] == '_') return 0; *cls = C_MEDIUM; return 1;            // Hero's Shade (TAE00_*: Wizzrobes)
    case 3: case 6: *cls = C_MEDIUM; return 1;                               // Stal Boss Bokoblin, Stal Horriblin
    case 8: case 10: case 17: *cls = C_SMALL, *verb = V_SMASH; return 1;     // Abyssal Bokoblin, Lizalfos; Soldier
    case 9: *cls = C_MEDIUM, *verb = V_SMASH; return 1;                      // Abyssal Moblin
    case 11: case 16: *cls = C_LARGE, *verb = V_WEAKPOINT; return 1;         // Abyssal, Royal and Tainted Lynels
    case 4: case 18: *cls = C_LARGE; return 1;                               // Stal Lynel, Infamous Captain Construct
    default: return 0;
    }
}

typedef struct {
    uint64_t actor;
    double posture;
    int life, maxlife, place_logged;
    uint8_t cls, tier, verb, named, reclassed, other, fixed;   // fixed: deflects to break set by the species   // other: named, but not Enemy_* (an ore, a crate, a horse)   // named: the class came from the name (else from the life, until the name reads)
    uint64_t last_ms, deflect_ms, seen_ms, broken_ms;
    uint64_t tp_start;   // the skill (its g_tp_start) whose multiple this enemy has had
    uint64_t hp_ms;      // its last loss of life, for the numbers over its head (sekiro_bars)
} Enemy;

static int g_on, g_trace, g_boss_half;
static PlatMutex lock = PLAT_MUTEX_INIT;
static Enemy en[NACT];

// Reads. Asking the OS whether a page is there (VirtualQuery, plat_mem_readable) waits behind the port's own memory
// work: a few such calls a frame halved the frame rate in play. Pointers of live objects (the player, the parts of an
// actor whose first read succeeded) are read after the layout check alone (mem_guest_readable, no system call). A
// pointer that may be stale (an enemy not seen for a while, a word of a hit entry that may not be an actor at all) is
// read first with plat_mem_read, which copies or fails instead of faulting on a page the game gave back.
static int ok(uint64_t a, uint64_t n) { return a && !(a & 3) && mem_guest_readable(a, n); }
static int safe64(uint64_t a, uint64_t *v) { return a && !(a & 7) && mem_guest_readable(a, 8) && plat_mem_read(a, v, 8); }
static uint64_t rd64(uint64_t a) { return ok(a, 8) ? LD64(a) : 0; }
// The AI node and its actor are live while the game runs the query: the layout check is enough there, and it costs no
// OS call on the game thread.
static uint64_t live64(uint64_t a) { return a && !(a & 7) && mem_guest_readable(a, 8) ? LD64(a) : 0; }
static int rd32(uint64_t a, int *v) { if (!ok(a, 4)) return 0; *v = (int)LD32(a); return 1; }

static uint64_t part(uint64_t actor, uint32_t off) { uint64_t t = rd64(actor + 0x228); return t ? rd64(t + off) : 0; }

static int life_of(uint64_t actor, int *life, int *maxl) {
    uint64_t lc = part(actor, 0x2f8), a = lc ? rd64(lc + 0x1830) : 0, b = lc ? rd64(lc + 0x1838) : 0;
    uint64_t c = lc ? rd64(lc + 0x1848) : 0;
    int m0 = 0, m1 = 0;
    if (!a || !rd32(a + 8, life)) return 0;
    if (b) rd32(b + 8, &m0);
    if (c) rd32(c + 8, &m1);
    *maxl = m0 - m1 > 0 ? m0 - m1 : m0;
    return *maxl > 0;
}

static void set_life(uint64_t actor, int v) {
    uint64_t lc = part(actor, 0x2f8), a = lc ? rd64(lc + 0x1830) : 0;
    if (a && ok(a + 8, 4)) *(volatile uint32_t *)(uintptr_t)(a + 8) = (uint32_t)v;
}

// The actor's name. Where it is is learned from the player, whose name is "Player" (learn_name, from sekiro_tick): the
// word at +g_name_word of the actor is the C string itself (g_name_off < 0) or points at an object holding it at
// +g_name_off (a sead::SafeString keeps its text after its vtable).
static int g_name_word = -1, g_name_off = -1;
// Until the player is seen, names are read at +0x18: looks.c finds an armor actor's name there (a C string), and every
// actor shares that base. The player hook at main+0x1d05930 did not fire in play (no "sekiro: player" line in a whole
// session), so the search through the player's words never ran and no name was ever read.
#define NAME_WORD_DEFAULT 0x18
static int cstr_is(uint64_t p, const char *want) {
    size_t n = strlen(want) + 1;
    return p && mem_guest_readable(p, n) && !memcmp((const void *)(uintptr_t)p, want, n);
}
static void learn_name(uint64_t player) {
    for (int w = 0; w < 0x800; w += 8) {
        uint64_t p;
        if (!safe64(player + (uint64_t)w, &p) || !p) continue;
        if (cstr_is(p, "Player")) { g_name_word = w, g_name_off = -1; break; }
        if (p & 7 || !mem_guest_readable(p, 0x20)) continue;
        for (int o = 0; o < 0x20; o += 8) {
            uint64_t q;
            if (safe64(p + (uint64_t)o, &q) && cstr_is(q, "Player")) { g_name_word = w, g_name_off = o; break; }
        }
        if (g_name_word >= 0) break;
    }
    if (g_name_word < 0) rt_log("sekiro: the player's name was not found; classes and tiers come from life alone");
    else if (g_name_off < 0) rt_log("sekiro: an actor's name is at +%#x", g_name_word);
    else rt_log("sekiro: an actor's name is at [+%#x] +%#x", g_name_word, g_name_off);
}
static int name_of(uint64_t actor, char *buf, int n) {
    if (g_name_word < 0) return 0;
    uint64_t p;
    if (!safe64(actor + (uint64_t)g_name_word, &p) || !p) return 0;
    if (g_name_off >= 0 && !safe64(p + (uint64_t)g_name_off, &p)) return 0;
    if (!p || !mem_guest_readable(p, (uint64_t)n)) return 0;
    const char *s = (const char *)(uintptr_t)p;
    int i = 0;
    for (; i < n - 1 && s[i]; i++) {
        if (s[i] < 0x20 || s[i] > 0x7e) return 0;
        buf[i] = s[i];
    }
    buf[i] = 0;
    return i > 0;
}

// The class, tier and stagger verb of e, from its name if it reads, else from its maximum life.
static void classify(Enemy *e) {
    char nm[64];
    e->other = 0, e->fixed = 0;
    uint8_t cls = e->maxlife >= BIG_LIFE ? C_LARGE : C_SMALL, verb = cls == C_LARGE ? V_WEAKPOINT : V_SMASH, tier = 0;
    int named = name_of(e->actor, nm, sizeof nm);
    if (named && !strncmp(nm, "Enemy_TAE", 9)) e->other = !tae_class(nm + 9, &cls, &verb);
    else if (named) {
        unsigned i = 0;
        for (; i < sizeof species / sizeof species[0]; i++)
            if (!strncmp(nm, species[i].prefix, strlen(species[i].prefix))) break;
        if (i < sizeof species / sizeof species[0]) cls = species[i].cls, verb = species[i].verb, e->fixed = species[i].deflects;
        else cls = C_SMALL, verb = V_NONE, e->other = 1;   // not a species fought by parrying: left to the game
        tier = strstr(nm, "_Gold_R") ? 6 : strstr(nm, "_Gold") ? 5 : strstr(nm, "_Dark") ? 4 : strstr(nm, "_Senior") ? 3
               : strstr(nm, "_Middle") ? 2 : strstr(nm, "_Junior") ? 1 : 0;
    }
    if (!tier) {
        tier = 1;
        while (tier < 6 && e->maxlife >= TIER_LIFE[cls][tier - 1]) tier++;
    }
    e->cls = cls, e->tier = tier, e->verb = verb, e->named = (uint8_t)named;
    // Test aid (SEKIRO_BOSS_HALF=1): a boss with a fixed deflect count starts a little above half its life, so the
    // game's own 50% phase change comes after a hit or two instead of a whole first phase.
    if (g_boss_half && e->fixed && e->maxlife > 0 && e->life > e->maxlife / 2 + 200) {
        int to = e->maxlife / 2 + 200;
        set_life(e->actor, to);
        rt_log("sekiro: test: %s starts at %d of %d life (SEKIRO_BOSS_HALF)", named ? nm : "(no name)", to, e->maxlife);
        e->life = to;
    }
    if (named && e->other && g_trace) rt_log("sekiro: %s is left to the game", nm);
    if (!e->other && (g_trace || named))
        rt_log("sekiro: enemy %#llx %s: %s, tier %d, %d deflects, life %d", (unsigned long long)e->actor,
               named ? nm : "(no name)", class_name[cls], tier, e->fixed ? e->fixed : DEFLECTS[cls][tier - 1], e->maxlife);
}

static Enemy *find(uint64_t actor, int add) {
    Enemy *free_e = NULL, *oldest = &en[0];
    for (int i = 0; i < NACT; i++) {
        if (en[i].actor == actor) return &en[i];
        if (!en[i].actor && !free_e) free_e = &en[i];
        if (en[i].last_ms < oldest->last_ms) oldest = &en[i];   // the one longest without a deflect or a hit
    }
    if (!add) return NULL;
    Enemy *e = free_e ? free_e : oldest;
    memset(e, 0, sizeof *e);
    e->actor = actor;
    if (!life_of(actor, &e->life, &e->maxlife)) e->life = e->maxlife = 0;
    e->last_ms = e->seen_ms = plat_now_ms();
    classify(e);
    return e;
}

static int big(const Enemy *e) { return e->cls >= C_LARGE; }
static double per_deflect(const Enemy *e) { return MAXP / (e->fixed ? e->fixed : DEFLECTS[e->cls][e->tier ? e->tier - 1 : 0]); }

// A boss's half-life mark is the game's to reach. Bosses run a 50% event (BossCommon.StartEventOnConditionsMet:
// OnLife50Percent with ExecuteLifeReserveInvincibility, which holds the life at the mark while the phase change plays).
// A life written from here skips that hold: in a Challenge Mode Ganondorf fight a break cut his life from 7420 to 5770
// of 11000 and a staggered hit's extra damage wrote 5461, under the mark, and the game crashed soon after his second
// phase began (the crash was in the game's own code; the link is not proven). So for a boss a write from here never
// takes the life across the mark: going down it stops one above it (the game's own next hit crosses it), and once the
// game is at or under it a give-back never lifts it over again.
static int boss_mark(const Enemy *e, int maxl, int game_life, int to) {
    if (e->cls != C_BOSS && !e->fixed) return to;
    int half = maxl / 2;
    if (game_life > half && to <= half) return half + 1;
    if (game_life <= half && to > half) return game_life;
    return to;
}

static int deflect(Enemy *e, uint64_t now) {
    double add = per_deflect(e);
    e->deflect_ms = e->last_ms = now;
    if (e->posture + add >= MAXP - 0.01) {
        int life, maxl;
        e->posture = 0;
        e->broken_ms = now;
        if (life_of(e->actor, &life, &maxl)) {
            int to = big(e) ? life - (int)(maxl * CUT[e->cls]) : 1;
            if (to < 1) to = 1;
            to = boss_mark(e, maxl, life, to);
            if (to < life) set_life(e->actor, to);
            e->life = to < life ? to : life;
            rt_log("sekiro: posture broken, enemy %#llx broken, life %d -> %d of %d (%s, tier %d)", (unsigned long long)e->actor,
                   life, e->life, maxl, class_name[e->cls], e->tier);
        } else rt_log("sekiro: posture broken, enemy %#llx (life not readable)", (unsigned long long)e->actor);
        return 1;
    }
    e->posture += add;
    if (g_trace) rt_log("sekiro: deflect on %#llx, posture %.0f of %.0f", (unsigned long long)e->actor, e->posture, MAXP);
    return 0;
}

// The player, from the parry-request check main+0x1d05930 (x0, read by the player's state selectors every frame they
// run). The player's own hit list is read the same way as an enemy's: a first trial showed the enemies' AI never
// asked QueryIsOnHitFlagGuardJust (a Lynel parried six times was never seen), so the player's side is the source now.
static uint64_t g_player;
static void point_player(Cpu *c) {
    uint64_t p = c->x[0];
    if (p == g_player || !live64(p + 0x228)) return;
    g_player = p;
    rt_log("sekiro: player %#llx", (unsigned long long)p);
}

// The guard reaction lookup (main+0x618838 on): the row is the guard result's name, the column "Data"; the attacker's
// verb comes from the cell's AttackerActionVerb getter (main+0x1cb918c, +0x48) or, for a hit that forces a smash, its
// ActionVerbForceSmash getter. At main+0x618918 that verb is in w8 and the guard result in w25 (6: GuardJustSuccess,
// a parry). The attacker is the word among x19-x28 (and the object at +0x18 of x28) that leads to a life and is not
// the player. A parry counts as a deflect on it; the deflect that fills its posture gets its species' stagger verb
// (classify, species) instead of the table's.
static uint64_t actor_in(uint64_t v) {
    uint64_t t;
    int l, m;
    return v != g_player && safe64(v + 0x228, &t) && t && safe64(t + 0x2f8, &t) && t && life_of(v, &l, &m) && m > 0 &&
           m < 10000000 ? v : 0;
}
static void point_attacker_verb(Cpu *c) {
    if (!g_on || (uint32_t)c->x[25] != 6) return;
    // First trial: none of x19-x28 is an actor itself (they are the guard calculator's parts and the hit's record), so
    // the actor is a word inside one of them. The register and offset that lead to it are learned on the first parry
    // (a search of 0x200 bytes behind each register, logged) and tried first after that.
    static int lreg = -1, loff = -1;
    uint64_t now = plat_now_ms(), who = 0, v;
    if (lreg >= 0 && safe64(c->x[lreg] + (uint64_t)loff, &v)) who = actor_in(v);
    for (int r = 19; r <= 28 && !who; r++)
        for (int off = 0; off < 0x200 && !who; off += 8)
            if (safe64(c->x[r] + (uint64_t)off, &v) && (who = actor_in(v))) {
                if (lreg != r || loff != off) rt_log("sekiro: the attacker is at +%#x of x%d", off, r);
                lreg = r, loff = off;
            }
    static int logged;
    if (g_trace && logged < 12) {
        logged++;
        rt_log("sekiro: parry, table verb %u, attacker %#llx (x19-x28 %llx %llx %llx %llx %llx %llx %llx %llx %llx %llx)",
               (unsigned)c->x[8], (unsigned long long)who, (unsigned long long)c->x[19], (unsigned long long)c->x[20],
               (unsigned long long)c->x[21], (unsigned long long)c->x[22], (unsigned long long)c->x[23],
               (unsigned long long)c->x[24], (unsigned long long)c->x[25], (unsigned long long)c->x[26],
               (unsigned long long)c->x[27], (unsigned long long)c->x[28]);
    }
    if (!who) return;
    plat_mutex_lock(&lock);
    Enemy *e = find(who, 1);
    e->seen_ms = now;
    if (!e->other && now - e->deflect_ms > 150 && deflect(e, now) && e->verb != V_NONE) c->x[8] = e->verb;
    plat_mutex_unlock(&lock);
}

// ==== The posture bar
// The scene camera, noted by the replay (vk_dlaa.c, vk_dlaa_draw, which runs for every draw) from each scene draw: rows 3-6 of TotK's scene
// uniform block (c4 of the vertex stage, 0x940 bytes) are the view-projection, row-major, clip = row . (x, y, z, 1),
// with ndc y up (runtime/shaders/dlaa_mv.comp). The scene's depth target is the widest D32 one drawn to; shadow maps
// and reflections are narrower. The block is read at the replay, a frame or so after the game wrote it: close enough
// for a bar. Two copies, so the present thread never reads one half written.
static float g_cam[2][16];
static int g_cam_i = -1, g_bar, g_scan, g_bar_player;
static int g_hp;   // enemy_hp (default 1): an enemy's life and full life in numbers over its head (sekiro_bars)
static int g_tp_on;   // tp_skills: the Twilight Princess skills' damage (tp_command)
static uint32_t g_cam_w;
static int g_cam_scene;            // a camera named as the scene's has come: the widest-depth guesses are left out
static uint64_t g_cam_addr, g_cam_ms;   // the block last copied, and when
static int g_cam_busy;             // one replay thread copies at a time; another's draw of the same frame is skipped
// scene: vk_dlaa.c knows this draw belongs to the scene it follows (note_camera); 0: any draw into a D32 depth target,
// of which the widest one seen is taken for the scene's (shadow maps and reflections are narrower at the default
// settings), used only until a camera named as the scene's has come. One block is copied every CAM_MS at most: the
// game writes a frame's camera to one address and thousands of draws name it, and the copy asks the OS whether the
// block reads.
#define CAM_MS 4
// addr: the view-projection itself, 64 bytes (the block's rows 3-6, at +48 of the block).
void sekiro_camera(uint64_t addr, uint32_t depth_w, int scene) {
    if (!g_bar && !g_hp) return;
    if (!scene && (g_cam_scene || depth_w < g_cam_w)) return;
    uint64_t t = plat_now_ms();
    if (addr == __atomic_load_n(&g_cam_addr, __ATOMIC_RELAXED) && t - __atomic_load_n(&g_cam_ms, __ATOMIC_RELAXED) < CAM_MS) return;
    if (__atomic_exchange_n(&g_cam_busy, 1, __ATOMIC_ACQUIRE)) return;
    if (scene) g_cam_scene = 1;
    else if (depth_w > g_cam_w) g_cam_w = depth_w;
    __atomic_store_n(&g_cam_addr, addr, __ATOMIC_RELAXED), __atomic_store_n(&g_cam_ms, t, __ATOMIC_RELAXED);
    if (mem_guest_readable(addr, 64)) {
        int i = __atomic_load_n(&g_cam_i, __ATOMIC_RELAXED) == 0;
        memcpy(g_cam[i], (const void *)(uintptr_t)addr, 64);
        __atomic_store_n(&g_cam_i, i, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&g_cam_busy, 0, __ATOMIC_RELEASE);
}

// ndc of a world point; 0 behind the camera.
static int project(const float p[3], float *nx, float *ny) {
    int i = __atomic_load_n(&g_cam_i, __ATOMIC_ACQUIRE);
    if (i < 0) return 0;
    const float *m = g_cam[i];
    float c[4];
    for (int r = 0; r < 4; r++) c[r] = m[r * 4] * p[0] + m[r * 4 + 1] * p[1] + m[r * 4 + 2] * p[2] + m[r * 4 + 3];
    if (!(c[3] > 0.05f)) return 0;
    *nx = c[0] / c[3], *ny = c[1] / c[3];
    return *nx > -4 && *nx < 4 && *ny > -4 && *ny < 4;
}

// A sead::Matrix34f (rows of rotation x 3 then translation, 12 floats) at a: rows of unit length, square to each other.
static int mtx34(uint64_t a, float t[3]) {
    const float *m = (const float *)(uintptr_t)a;
    for (int r = 0; r < 3; r++) {
        float l = m[r * 4] * m[r * 4] + m[r * 4 + 1] * m[r * 4 + 1] + m[r * 4 + 2] * m[r * 4 + 2];
        if (!(l > 0.97f && l < 1.03f)) return 0;
        for (int q = r + 1; q < 3; q++)
            if (fabsf(m[r * 4] * m[q * 4] + m[r * 4 + 1] * m[q * 4 + 1] + m[r * 4 + 2] * m[q * 4 + 2]) > 0.03f) return 0;
    }
    t[0] = m[3], t[1] = m[7], t[2] = m[11];
    for (int k = 0; k < 3; k++)
        if (!(fabsf(t[k]) < 20000)) return 0;
    return fabsf(t[0]) + fabsf(t[1]) + fabsf(t[2]) > 1;
}

// An actor's matrix as place finds it (the 12 floats, rows of rotation with the translation in the fourth column).
static const struct { uint16_t word, off; } places_m[] = {{0x608, 0x150}, {0x238, 0x314}};
static int place_m(uint64_t actor, float m[12]) {
    float t[3];
    for (unsigned i = 0; i < sizeof places_m / sizeof places_m[0]; i++) {
        uint64_t p = live64(actor + places_m[i].word);
        if (p && !(p & 3) && mem_guest_readable(p + places_m[i].off, 48) && mtx34(p + places_m[i].off, t)) {
            memcpy(m, (const void *)(uintptr_t)(p + places_m[i].off), 48);
            return 1;
        }
    }
    return 0;
}

// TOTK_SEKIRO_POSSCAN=1 (test): where an actor keeps its place. Three looks a few seconds apart log every matrix in the
// player's first 0x1000 bytes and behind its first 0x100 words (0x400 bytes each) that lands on the screen.
static void posscan(uint64_t now) {
    static uint64_t t0;
    static int done;
    if (!g_player || __atomic_load_n(&g_cam_i, __ATOMIC_ACQUIRE) < 0 || done >= 3) return;
    if (!t0) t0 = now;
    if (now - t0 < (uint64_t)done * 4000) return;
    done++;
    int logged = 0;
    float t[3], nx, ny;
    if (mem_guest_readable(g_player, 0x1000))
        for (uint32_t o = 0; o + 48 <= 0x1000 && logged < 40; o += 4)
            if (mtx34(g_player + o, t) && project(t, &nx, &ny) && fabsf(nx) < 1.2f && fabsf(ny) < 1.2f)
                logged++, rt_log("sekiro: scan %d, player +%#x: (%.2f %.2f %.2f), ndc %.2f %.2f", done, o, t[0], t[1], t[2], nx, ny);
    for (uint32_t w = 0; w < 0x800 && logged < 80; w += 8) {
        uint64_t p;
        if (!safe64(g_player + w, &p) || (p & 3) || !mem_guest_readable(p, 0x400)) continue;
        for (uint32_t o = 0; o + 48 <= 0x400 && logged < 80; o += 4)
            if (mtx34(p + o, t) && project(t, &nx, &ny) && fabsf(nx) < 1.2f && fabsf(ny) < 1.2f)
                logged++, rt_log("sekiro: scan %d, player [+%#x] +%#x: (%.2f %.2f %.2f), ndc %.2f %.2f", done, w, o, t[0], t[1],
                                 t[2], nx, ny);
    }
    if (!logged) rt_log("sekiro: scan %d found no matrix on the screen", done);
}

// An actor's place: the translation of the matrix at +0x150 of the object at +0x608, or at +0x314 of the one at +0x238.
// The scan found both on the player (the same matrix: feet at the middle of the screen, 20 m apart after a walk); the
// second is tried when the first does not hold a matrix.
static const struct { uint16_t word, off; } places[] = {{0x608, 0x150}, {0x238, 0x314}};
static int place(uint64_t actor, float t[3]) {
    for (unsigned i = 0; i < sizeof places / sizeof places[0]; i++) {
        uint64_t p = live64(actor + places[i].word);
        if (p && !(p & 3) && mem_guest_readable(p + places[i].off, 48) && mtx34(p + places[i].off, t)) return 1;
    }
    return 0;
}

// The bars of this frame for the menu overlay (ui/menu.cpp, sekiro_draw): the enemies with posture, or broken in the
// last BAR_BROKEN_MS, in front of the camera, HEAD of its class above its feet.
#define BAR_BROKEN_MS 1500
#define HP_SHOW_MS 10000
int sekiro_bars(SekiroBar *out, int max) {
    if ((!g_on || !g_bar) && !g_hp) return 0;
    if (__atomic_load_n(&g_cam_i, __ATOMIC_ACQUIRE) < 0) return 0;
    uint64_t now = plat_now_ms();
    int n = 0;
    float t[3], nx, ny;
    plat_mutex_lock(&lock);
    for (int i = 0; i < NACT && n < max; i++) {
        Enemy *e = &en[i];
        int broken = e->broken_ms && now - e->broken_ms < BAR_BROKEN_MS;
        int bar = g_on && g_bar && (e->posture >= 0.5 || broken);
        // its life in numbers (enemy_hp): for HP_SHOW_MS after a hit or a deflect, and while its posture bar shows
        int hp = g_hp && e->life > 0 && e->maxlife > 0 && (bar || (e->hp_ms && now - e->hp_ms < HP_SHOW_MS));
        if (!e->actor || e->other || (!bar && !hp)) continue;
        int ok_place = place(e->actor, t);
        if (!e->place_logged) {
            e->place_logged = 1;
            if (ok_place) rt_log("sekiro: enemy %#llx at (%.1f %.1f %.1f)", (unsigned long long)e->actor, t[0], t[1], t[2]);
            else rt_log("sekiro: enemy %#llx has no place at either word; no bar", (unsigned long long)e->actor);
        }
        if (!ok_place) continue;
        t[1] += HEAD[e->cls];
        if (!project(t, &nx, &ny)) continue;
        out[n++] = (SekiroBar){nx, ny, broken ? 1.0f : (float)(e->posture / MAXP), broken, bar, hp ? e->life : 0,
                               hp ? e->maxlife : 0};
    }
    plat_mutex_unlock(&lock);
    if (g_bar_player && n < max && g_player && place(g_player, t)) {   // test: a half bar over Link
        t[1] += 2.0f;
        if (project(t, &nx, &ny)) out[n++] = (SekiroBar){nx, ny, 0.5f, 0, 1, 0, 0};
    }
    return n;
}

// ==== Kubikiribocho (private weapon mod, actor Weapon_Lsword_KB): the blade mends itself when it fells an enemy.
// The weapon Link carries is in a slot of his equipment handler (hand_weapon). A weapon's durability is its actor's life, read and written like an enemy's (life_of,
// set_life). A kill counts when a tracked enemy's life reaches 0 within KB_HIT_MS of the blade losing durability, which
// is how a blow of the blade itself shows: an enemy that dies to an arrow, a bomb or another weapon while the blade is
// only carried gives nothing. The gain is by the enemy's kind (kb_gain) and stops at the blade's maximum.
#define KB_NAME "Weapon_Lsword_KB"
#define KB_HIT_MS 1500
#define KB_MAX 150
#define KB_FUSE_MAX 50   // the most the fused part holds: the blade's MaxRecordExtraLife in its files
#define KB_SMALL 20
#define KB_MEDIUM 60
#define KB_LARGE 90
static int g_kb, g_kb_trace, g_durbar;
static char g_weapon[32];   // the weapon Link carries, "" none (kb_look), for the skills (tp_command)
static uint64_t g_weapon_actor;   // and its actor, 0 none
static int g_play;   // this look is in play: no screen of the game has the focus (sekiro_tick)
// An actor's equipment handler is its part +0x230 (the game reads it so at main+0x476570: [[actor+0x228]+0x230], and
// calls the handler's own methods on it, such as main+0x1b7004c). Every actor that carries equipment has one, an enemy
// too, so the handler a message names (point_equip_message) is usually not Link's: his is read from his own table.
#define EQUIP_PART 0x230
// Kinds by actor name, longer prefixes first (the names are the game's: Enemy_Giant is the Hinox, Enemy_Golem the
// Talus, Enemy_Mogurudo the Frox, Enemy_Sandworm the Molduga, Enemy_Drake the Gleeok, Enemy_Horablin the Horriblin,
// Enemy_Assassin the Yiga, Enemy_Treant the Evermean). The blade mends on the iron in blood, so only flesh feeds it.
// Nothing for: constructs (Enemy_Zonau_*: Soldier, Captain and Flux Constructs; Enemy_CDungeon: the Training
// Construct; Enemy_Kohga_Golem: Kohga's machines, though not Enemy_Kohga_GolemRider, the man in them), a Talus (rock),
// an Evermean (wood), a Chuchu (jelly), Phantom Ganon (gloom), and every Stal enemy (bones: "_Bone" in the name,
// kb_gain).
static const struct { const char *prefix; uint8_t gain; } kb_kinds[] = {
    {"Enemy_Mogurudo_Baby", KB_SMALL},   {"Enemy_Mogurudo", KB_LARGE},        {"Enemy_Lynel", KB_LARGE},
    {"Enemy_Giant", KB_LARGE},           {"Enemy_Sandworm", KB_LARGE},        {"Enemy_Drake", KB_LARGE},
    {"Enemy_DungeonBoss", KB_LARGE},     {"Enemy_MiddleBoss", KB_LARGE},      {"Enemy_Ganondorf", KB_LARGE},
    {"Enemy_Kohga_GolemRider", KB_LARGE}, {"Enemy_Assassin_Senior", KB_LARGE}, {"Enemy_Bokoblin_Boss", KB_MEDIUM},
    {"Enemy_Moriblin", KB_MEDIUM},       {"Enemy_Horablin", KB_MEDIUM},       {"Enemy_Assassin_Middle", KB_MEDIUM},
    {"Enemy_Zonau", 0},                  {"Enemy_CDungeon", 0},               {"Enemy_Kohga_Golem", 0},
    {"Enemy_Golem", 0},                  {"Enemy_Treant", 0},                 {"Enemy_Chuchu", 0},
    {"Enemy_PhantomGanon", 0},
};
// 0 for anything that is not an enemy (an ore, a crate, a horse) and for an enemy without flesh.
static int kb_gain(const char *nm) {
    if (strncmp(nm, "Enemy_", 6) || strstr(nm, "_Bone")) return 0;
    if (!strncmp(nm, "Enemy_TAE", 9)) {   // Depths of the Kingdom: by the species letter where it has one, else small
        uint8_t cls = C_SMALL, verb;
        tae_class(nm + 9, &cls, &verb);
        return cls >= C_LARGE ? KB_LARGE : cls == C_MEDIUM ? KB_MEDIUM : KB_SMALL;
    }
    for (unsigned i = 0; i < sizeof kb_kinds / sizeof kb_kinds[0]; i++)
        if (!strncmp(nm, kb_kinds[i].prefix, strlen(kb_kinds[i].prefix))) return kb_kinds[i].gain;
    return KB_SMALL;
}
// A slot of an equipment handler is a link to an actor, 0x18 bytes from +0x20: at +8 the link's record and at +0x10
// the id it was made for. The record holds that id at +0x48 while the link is good and the actor at +0x40, whose state
// word at +0x24 is 7 to 11 while it is being taken down (the game's own resolver, main+0xa15fc0 on). 0 if the slot
// is empty; else the actor.
static uint64_t link_actor(uint64_t entry) {
    uint64_t rec, a, t;
    int id = -1, rid = -1, st = 0;
    if (!safe64(entry + 8, &rec) || !rec || (rec & 7) || !rd32(entry + 0x10, &id) || id == -1) return 0;
    if (!rd32(rec + 0x48, &rid) || rid != id || !safe64(rec + 0x40, &a) || !a || (a & 7)) return 0;
    if (!rd32(a + 0x24, &st) || st < 2 || (st >= 7 && st < 12) || !safe64(a + 0x228, &t) || !t) return 0;
    return a;
}
static int equip_slot(uint64_t user, int slot, uint64_t *actor, char *nm, int n) {
    uint64_t a = link_actor(user + 0x20 + 0x18 * (uint64_t)slot);
    if (!a || !name_of(a, nm, n)) return 0;
    *actor = a;
    return 1;
}
// Any weapon that is not a bow or a shield (mods add kinds of their own, such as Weapon_LSaber_*).
static int melee(const char *nm) { return !strncmp(nm, "Weapon_", 7) && strncmp(nm, "Weapon_Bow", 10) && strncmp(nm, "Weapon_Shield", 13); }
// A weapon's durability. The life part's four numbers are the ones the AI query QueryActorLife hands out
// (main+0x25c0da4): the life [+0x1830], the maximum [+0x1838], the extra life [+0x1840] and what is taken off the
// maximum [+0x1848]. A weapon's own durability is the life; what is fused to it adds durability that is used up first
// and leaves the life alone meanwhile (a blade at 127 stays at 127 while the fused part wears), which is the extra
// life. The maximum is 0 when it does not read.
static int weapon_life(uint64_t actor, int *life, int *maxl, int *extra) {
    uint64_t lc = part(actor, 0x2f8), a = lc ? rd64(lc + 0x1830) : 0, b = lc ? rd64(lc + 0x1838) : 0;
    uint64_t x = lc ? rd64(lc + 0x1840) : 0;
    int m = 0;
    *extra = 0;
    if (!a || !rd32(a + 8, life)) return 0;
    if (b) rd32(b + 8, &m);
    if (x) rd32(x + 8, extra);
    if (*extra < 0) *extra = 0;
    *maxl = m > 0 ? m : 0;
    return 1;
}
static int shield(const char *nm) { return !strncmp(nm, "Weapon_Shield", 13); }
// One kind of equipment Link carries (a melee weapon, a shield): the slot of his equipment handler that held it last.
typedef struct {
    int (*is)(const char *nm);
    const char *what;
    int slot, shown;
    uint64_t last, last_actor;
} Carry;
static Carry carry_weapon = {melee, "weapon", -1, 0, 0, 0}, carry_shield = {shield, "shield", -1, 0, 0, 0};
// A kind Link carries: its actor, name, its own durability and maximum, and the durability of what is fused to it.
// Which slot holds it is looked for again whenever the remembered one stops holding one; a search that finds none
// logs every slot (the first dozen times for a weapon, the first two for a shield: Link often carries none), to show
// what the slots hold then.
static int carried(Carry *k, uint64_t *actor, char *nm, int n, int *life, int *maxl, int *extra) {
    int got = 0;
    uint64_t user = g_player ? part(g_player, EQUIP_PART) : 0;
    if (!user) return 0;
    if (k->slot >= 0 && equip_slot(user, k->slot, actor, nm, n) && k->is(nm)) got = 1;
    else {
        uint64_t now = plat_now_ms();
        if (now - k->last < 1000) return 0;   // a search asks the OS about each slot: once a second at most
        k->last = now, k->slot = -1;
        char names[8][48];
        int has[8];
        for (int i = 0; i < 8; i++) {
            uint64_t a;
            has[i] = equip_slot(user, i, &a, names[i], sizeof names[i]);
            if (has[i] && k->slot < 0 && k->is(names[i])) k->slot = i;
        }
        if (k->slot < 0 && k->shown < (k == &carry_weapon ? 12 : 2)) {
            k->shown++;
            rt_log("kubikiri: no %s in Link's equipment slots:", k->what);
            for (int i = 0; i < 8; i++)
                if (has[i]) rt_log("kubikiri:   slot %d: %s", i, names[i]);
        }
        got = k->slot >= 0 && equip_slot(user, k->slot, actor, nm, n);
    }
    if (!got) return 0;
    if (!weapon_life(*actor, life, maxl, extra)) {
        if (*actor != k->last_actor) k->last_actor = *actor, rt_log("kubikiri: %s is in slot %d, but its durability does not read", nm, k->slot);
        return 0;
    }
    if (*actor != k->last_actor) k->last_actor = *actor, rt_log("kubikiri: slot %d holds %s: durability %d of %d, fused part %d", k->slot, nm, *life, *maxl, *extra);
    if (*maxl <= 0) *maxl = *life;
    return 1;
}
static int hand_weapon(uint64_t *actor, char *nm, int n, int *life, int *maxl, int *extra) {
    return carried(&carry_weapon, actor, nm, n, life, maxl, extra);
}
// What is fused to a weapon: the weapon's part +0x428 keeps its attachments as links (the game walks them at
// main+0x1bf3e70: a list at +0x58 with its count at +8, its room at +0x18 and its entries at +0x10, 0xa8 bytes each
// with the link at +0x60). The first attachment's actor and name; 0 if nothing is fused.
static int fused_to(uint64_t weapon, char *nm, int n) {
    uint64_t p = part(weapon, 0x428), list, ents;
    int cnt = 0, room = 0;
    if (!p || !safe64(p + 0x58, &list) || !list || !rd32(list + 8, &cnt) || !rd32(list + 0x18, &room)) return 0;
    if (cnt > room) cnt = room;
    if (cnt <= 0 || cnt > 16 || !safe64(list + 0x10, &ents) || !ents) return 0;
    for (int i = 0; i < cnt; i++) {
        uint64_t a = link_actor(ents + 0xa8 * (uint64_t)i + 0x60);
        if (a && name_of(a, nm, n)) return 1;
    }
    return 0;
}
static void set_extra(uint64_t actor, int v) {
    uint64_t lc = part(actor, 0x2f8), x = lc ? rd64(lc + 0x1840) : 0;
    if (x && ok(x + 8, 4)) *(volatile uint32_t *)(uintptr_t)(x + 8) = (uint32_t)v;
}
// The blade, if it is that weapon.
static int kb_blade(uint64_t *actor, int *life, int *maxl, int *extra) {
    char nm[32];
    return hand_weapon(actor, nm, sizeof nm, life, maxl, extra) && !strcmp(nm, KB_NAME);
}
// The durability bars (ui/menu.cpp, durability_draw): what the last look found Link carrying, the weapon and the
// shield. Written by the game thread and read by the present thread a word at a time; a bar one look late or a frame
// torn between two values is of no consequence. A look is taken only in play (sekiro_tick), so a value older than
// 400 ms means a menu of the game is open, and the bars go.
typedef struct { volatile int life, max; volatile uint64_t ms; uint64_t actor; int top; } Bar;
static Bar g_bar_weapon, g_bar_shield;
static int bar_read(const Bar *b, int *life, int *maxl) {
    if (!g_durbar || !b->max || plat_now_ms() - b->ms > 400) return 0;
    *life = b->life, *maxl = b->max;
    return 1;
}
int durability_bar(int *life, int *maxl) { return bar_read(&g_bar_weapon, life, maxl); }
int shield_bar(int *life, int *maxl) { return bar_read(&g_bar_shield, life, maxl); }
// The bar's full length is the most this piece has shown: its maximum, more with a fused part.
static void bar_set(Bar *b, int held, uint64_t actor, int total, int maxl, uint64_t now) {
    if (!held) { b->max = 0; return; }
    if (actor != b->actor) b->actor = actor, b->top = 0;
    if (maxl > b->top) b->top = maxl;
    if (total > b->top) b->top = total;
    b->life = total, b->max = b->top, b->ms = now;
}
static uint64_t g_kb_hit_ms;   // when the blade last lost durability
static int g_kb_life = -1;     // its durability with the fused part's at the last look (-1: not in hand)
// Every look (sekiro_tick), before the enemies: the weapon in hand for the durability bar (its own durability plus
// the fused part's), and for the blade a drop in that sum is a blow struck with it.
static void kb_look(uint64_t now) {
    uint64_t a = 0;
    int life = 0, maxl = 0, extra = 0;
    char nm[32];
    int held = hand_weapon(&a, nm, sizeof nm, &life, &maxl, &extra);
    static char last[32];
    int total = life + extra;
    snprintf(g_weapon, sizeof g_weapon, "%s", held ? nm : "");
    g_weapon_actor = held ? a : 0;
    if (g_durbar && g_play) {
        bar_set(&g_bar_weapon, held, a, total, maxl, now);
        uint64_t sa = 0;
        int sl = 0, sm = 0, sx = 0;
        char sn[32];
        int sh = carried(&carry_shield, &sa, sn, sizeof sn, &sl, &sm, &sx);
        bar_set(&g_bar_shield, sh, sa, sh ? sl + sx : 0, sm, now);
    }
    if (held && strcmp(last, nm)) {   // a change of weapon: rare, and it shows the readout found Link's hand
        snprintf(last, sizeof last, "%s", nm);
        char fn[48];
        int f = fused_to(a, fn, sizeof fn);
        rt_log("kubikiri: in Link's hand: %s, durability %d of %d, fused part %d (%s)", nm, life, maxl, extra, f ? fn : "nothing fused");
    } else if (!held) last[0] = 0;
    if (!g_kb) return;
    if (!held || strcmp(nm, KB_NAME)) {
        if (g_kb_life >= 0 && g_kb_trace) rt_log("kubikiri: the blade is no longer in hand");
        g_kb_life = -1;
        return;
    }
    // A blow takes one from the fused part while it lasts and from the blade after: the sum of the two drops either way.
    if (g_kb_life < 0) rt_log("kubikiri: the blade is in hand, durability %d of %d, fused part %d", life, maxl, extra);
    else if (total < g_kb_life) {
        g_kb_hit_ms = now;
        if (g_kb_trace) rt_log("kubikiri: a blow, durability %d -> %d (blade %d, fused part %d)", g_kb_life, total, life, extra);
    } else if (total > g_kb_life && g_kb_trace) rt_log("kubikiri: durability %d -> %d (blade %d, fused part %d; not from here)", g_kb_life, total, life, extra);
    g_kb_life = total;
}
// A tracked enemy's life has just reached 0.
static void kb_kill(uint64_t enemy, uint64_t now) {
    char nm[64];
    uint64_t a;
    int life, maxl, extra;
    if (!name_of(enemy, nm, sizeof nm)) return;
    int gain = kb_gain(nm), struck = g_kb_hit_ms && now - g_kb_hit_ms <= KB_HIT_MS;
    if (!gain) {
        if (g_kb_trace && !strncmp(nm, "Enemy_", 6)) rt_log("kubikiri: %s fell: no flesh, nothing to mend on", nm);
        return;
    }
    if (!kb_blade(&a, &life, &maxl, &extra) || life <= 0) {
        if (g_kb_trace) rt_log("kubikiri: %s fell, the blade not in hand", nm);
        return;
    }
    if (!struck) {
        if (g_kb_trace) rt_log("kubikiri: %s fell, but not to the blade (no blow in the last %d ms)", nm, KB_HIT_MS);
        return;
    }
    // The blade's maximum is its file's MaxLife (KB_MAX), whatever the actor reports. What the blade cannot hold goes
    // to the fused part, if something is fused, up to KB_FUSE_MAX: the game grants a weapon's fuse durability once and
    // never again, so a part that has been worn out would otherwise stay at nothing through every later fuse.
    // Durability already over either limit is left alone.
    char fn[48] = "";
    int to = life + gain > KB_MAX ? KB_MAX : life + gain, over = life + gain - to, xto = extra;
    if (to < life) to = life, over = 0;
    if (over > 0 && fused_to(a, fn, sizeof fn)) xto = extra + over > KB_FUSE_MAX ? KB_FUSE_MAX : extra + over;
    if (xto < extra) xto = extra;
    if (to != life) set_life(a, to);
    if (xto != extra) set_extra(a, xto);
    if (g_kb_life >= 0) g_kb_life += to - life + xto - extra;   // the sum kb_look follows, so the gain is not taken for a change from elsewhere
    (void)maxl;
    if (xto != extra) rt_log("kubikiri: %s fell to the blade: durability %d -> %d of %d, fused part (%s) %d -> %d of %d (+%d)", nm, life, to, KB_MAX, fn, extra, xto, KB_FUSE_MAX, gain);
    else rt_log("kubikiri: %s fell to the blade: durability %d -> %d of %d (+%d)", nm, life, to, KB_MAX, gain);
}

// What an actor receives: the handler main+0x616e7c (x0, kept in x19, is the actor's part with the actor at +0x38; the
// guard reaction lookup of point_attacker_verb is inside it) runs on the actor that is hit, so an enemy the player hits
// is known from its first hit on, not only once it has attacked into a parry. At main+0x616f3c the part has passed the
// handler's first checks. The actor is live here: the layout check alone (live64), no OS call.
static void point_receive(Cpu *c) {
    if (!g_on && !g_kb && !g_tp_on && !g_hp) return;
    uint64_t a = live64(c->x[19] + 0x38);
    static uint64_t calls, last_log;
    calls++;
    if (!a || a == g_player || !live64(a + 0x228)) return;
    char an[16];
    if (name_of(a, an, sizeof an) && !strcmp(an, "Player")) {   // Link himself: remembered, never tracked
        if (!g_player) g_player = a, rt_log("sekiro: player %#llx (by name)", (unsigned long long)a);
        return;
    }
    int l, m;
    if (!life_of(a, &l, &m) || l <= 0 || m <= 0 || m >= 10000000) return;
    plat_mutex_lock(&lock);
    if (!find(a, 0)) {
        Enemy *e = find(a, 1);
        e->seen_ms = plat_now_ms();
    }
    plat_mutex_unlock(&lock);
    uint64_t now = plat_now_ms();
    if (g_trace && now - last_log > 10000) last_log = now, rt_log("sekiro: the receive handler ran %llu times", (unsigned long long)calls);
}

// Master Sword keep. The player's equipment handler (main+0xe25b90) takes its messages through a jump table at
// main+0xe26228 (w8 the message, [x19+0x3d0] the slot, slot 0 the weapon in hand). Three of them break the weapon in
// that slot with main+0x1b70854: 0x75e90002 (durability gone) asks main+0x1b7057c first, which for a weapon whose
// PouchContentParam SpecialDeal is MasterSword puts it to sleep instead (it sets PlayerStatus.IsMasterSwordSleeping;
// main+0xd610f4 gives the pouch Weapon_Sword_070_Broken while that flag is set); 0x75e90003 and 0x75e90010 (a thrown
// weapon, main+0x1b6a290) go straight to the break with no such check, so a Master Sword in hand that gets one of them
// would shatter like any weapon and leave the pouch for good. A player lost it that way in the Challenge Mode
// Ganondorf fight; which of the two messages did it is not known yet, hence the log. Here either message for the
// Master Sword in slot 0 becomes 0x75e90002, so the game's own Master Sword path runs.
// Slot 1 is the second weapon, which only the dual-wield mod fills (a copy made by name, with no pouch entry of its
// own). main+0x1b70854 maps the slot to a pouch category with main+0x1c93c30 (3 bow, 4 shield, anything else the
// weapons) and takes away the item at that category's EquipIndex: the weapon in Link's right hand. So a broken left
// sword cost the player the right-hand weapon, a Master Sword included (it shattered: slot 1 never gets the sleep). A
// break message for slot 1 becomes 0x75e90001, which the jump table sends to the handler's common end: nothing is
// taken, and the left sword stays in hand.
#define MSG_IGNORED 0x75e90001u
#define MSG_BROKEN 0x75e90002u
#define MSG_BROKEN_FORCED 0x75e90003u
#define MSG_BROKEN_THROWN 0x75e90010u
static int g_mskeep, g_name_tried;
static void point_equip_message(Cpu *c) {
    uint32_t msg = (uint32_t)c->x[8];
    if (msg != MSG_BROKEN && msg != MSG_BROKEN_FORCED && msg != MSG_BROKEN_THROWN) return;
    uint64_t user = c->x[19];
    int slot;
    if (!rd32(user + 0x3d0, &slot) || slot < 0 || slot >= 8) return;
    // The slot's entry is a link (link_actor). Until the Kubikiribocho work this read the link's record as if it were
    // the actor, so the name never read ("?" in every log line) and the Master Sword in hand was never recognised.
    uint64_t entry = user + 0x20 + 0x18 * (uint64_t)slot, actor = link_actor(entry);
    char name[64] = "?";
    if (!actor || !name_of(actor, name, sizeof name)) strcpy(name, "?");
    int keep = g_mskeep && slot == 0 && msg != MSG_BROKEN && !strcmp(name, "Weapon_Sword_070");
    int left = g_mskeep && slot == 1;
    rt_log("mastersword: break message %#x for slot %d (%s)%s", msg, slot, name,
           keep ? ": for the Master Sword in hand, run as running out of energy if it is a break"
                : left ? ": the second weapon's break ignored (it would take the right-hand weapon)" : "");
    if (!keep && !left) return;
    // 0x75e90003 and 0x75e90010 are not always breaks: their path first offers the slot to main+0x1b70964, which can
    // take it back without one (it returns 1; a forced 0x75e90003 on slot 0 came several times a minute in play with
    // nothing broken), and only when it declines does the break follow. That offer is made here, as the game would;
    // if it was taken, the message ends there. Otherwise the Master Sword's message becomes 0x75e90002 (its path puts
    // the sword to sleep) and the second weapon's ends without a break.
    int took = 0;
    if (msg != MSG_BROKEN) {
        uint64_t save[19];
        memcpy(save, c->x, sizeof save);
        took = (int)(rt_call(c, ldr_module(0)->base + 0x1b70964, 2, user, (uint64_t)slot) & 1);
        memcpy(c->x, save, sizeof save);
    }
    if (took) rt_log("mastersword: the slot was taken back without a break");
    c->x[8] = keep && !took ? MSG_BROKEN : MSG_IGNORED;
}

// ---- The Twilight Princess skills' trace (tp_trace, default 1 while their rules are being brought over from the
// Breath of the Wild build): which animation command Link plays, and what each hit takes off an enemy while he plays
// it, as the game counts it, before the posture's scaling. The log then shows each skill's command and its damage
// beside a plain swing's. The command is read as mastercycle.c reads it (player_as, as_command): Link's animation
// sequence component is [[[[player+0x228]+0x40]+0x18]+0x18], its commands an array at +0x20 with the count at +0x18,
// a command's name the string at +0x10 of the first.
static int g_tp_trace;
static char g_link_cmd[48];   // Link's command at the last look ("" none read)
static void link_command(char out[48]) {
    static const uint32_t step[] = {0x228, 0x40, 0x18, 0x18};
    uint64_t a = g_player, arr, e, name;
    int n = 0;
    out[0] = 0;
    for (unsigned i = 0; i < sizeof step / sizeof *step; i++)
        if (!a || !safe64(a + step[i], &a) || !a || (a & 7)) return;
    if (!rd32(a + 0x18, &n) || n <= 0 || !safe64(a + 0x20, &arr) || !safe64(arr, &e) || !safe64(e + 0x10, &name)) return;
    if (!name || !mem_guest_readable(name, 48)) return;
    memcpy(out, (const void *)(uintptr_t)name, 47);
    out[47] = 0;
}

// ---- The Twilight Princess skills' damage (tp_skills, default 1), as the Breath of the Wild build has it (its
// runtime/sekiro.c, the user's numbers of 2026-12-10): a skill's hit takes a multiple of a normal hit, Ending Blow
// x2, Helm Splitter x2.1, Back Slice x1.5, once on each enemy it reaches. In this game the mod's skills hit for what
// a plain swing does (play test 2026-12-16: 25 a hit for both with one sword), so the multiple is applied to the
// game's own count of the hit, after the fact like the posture's scaling: more life is taken off, down to 1 (life
// written from here does not fell an enemy; its next hit does).
// Which skill plays: the mod runs all four on the game's command CutAfterJump, and its clip's name was not found from
// the command's object (a search four pointers deep, play test 2026-12-16), so the commands before it say which (the same play test): a side hop (SideStep,
// CutAfterJumpSt, SideStepLand) is the Back Slice, a jump (Jump, CutJumpSt) the Helm Splitter; a back flip is the
// game's own attack; with neither, from the lock-on's stance it is the Ending Blow, unless the Master Sword is in
// its sheath as the command begins: the Mortal Draw (the user fires it while locked on too), whose damage is left as
// the mod has it. The Mortal Draw's own rules need the hit before the game applies it.
enum { TP_NONE, TP_BACK_SLICE, TP_HELM_SPLITTER, TP_ENDING_BLOW, TP_MORTAL_DRAW };
static const char *const TP_NAME[] = {"none", "Back Slice", "Helm Splitter", "Ending Blow", "Mortal Draw"};
// (the game's own attack on that command is recorded too, as "none")
static const float TP_MULT[] = {1.0f, 1.5f, 2.1f, 2.0f, 1.0f};
#define TP_BEFORE_MS 2000   // a side hop or a jump this long before the attack's command belongs to it
#define TP_AFTER_MS 300     // a hit seen this long after the command ended is still the skill's (30 looks a second)
#define TP_LONGEST_MS 3000
static struct { char cmd[24]; uint64_t ms; } tp_hist[8];   // the commands before this one, newest first
static int g_tp_skill;                 // the skill of the CutAfterJump that plays or last played
static uint64_t g_tp_start, g_tp_end;  // when its command began, and ended (0: it plays)
static void to_frame(const float m[12], const float w[3], float out[3]) {   // a world direction in the frame of m
    for (int k = 0; k < 3; k++) out[k] = w[0] * m[k] + w[1] * m[4 + k] + w[2] * m[8 + k];
}
static void tp_command(const char *cmd, uint64_t now) {
    if (g_tp_start && !g_tp_end) g_tp_end = now;
    if (!strcmp(cmd, "CutAfterJump")) {
        int skill = -1;
        for (unsigned i = 0; i < sizeof tp_hist / sizeof *tp_hist && skill < 0; i++) {
            const char *h = tp_hist[i].cmd;
            if (!*h || now - tp_hist[i].ms > TP_BEFORE_MS) break;
            if (!strncmp(h, "SideStep", 8) || !strcmp(h, "CutAfterJumpSt")) skill = TP_BACK_SLICE;
            else if (!strcmp(h, "Jump") || !strcmp(h, "CutJumpSt")) skill = TP_HELM_SPLITTER;
            else if (!strncmp(h, "BackFlip", 8)) skill = TP_NONE;
        }
        // The mod's skills are a sword's, one-handed or (from the animation file of 2026-12-16 on, which sends a
        // greatsword down the same branches) two-handed: with any other weapon the command is the game's own attack.
        if (strncmp(g_weapon, "Weapon_Sword_", 13) && strncmp(g_weapon, "Weapon_Lsword_", 14)) skill = TP_NONE;
        if (skill < 0) {
            // The Master Sword in its sheath as the command begins: the Mortal Draw. The sheath is fixed to Link, so
            // the sword's own y axis then lies the same way in his frame every time: (-0.98, 0.16 to 0.21, 0.06) in
            // five Mortal Draws of the play test of 2026-12-16 (Link did not move in them), against (-0.74 to -0.92,
            // 0.40 to 0.48, ...) in the hand before five Ending Blows (he leapt 4 to 7 m). Not read: no skill.
            // The sword's place must be the sheath's too, (-0.30 to -0.35, 0.75 to 0.78, 0.03) there: the axis alone
            // also fits a sword in the hand at a swing's end (a "Mortal Draw" right after CutS4, 2026-12-16).
            float lm[12], wm[12], y[3], ay[3], d[3], sp[3];
            int sheathed = 0;
            if (!strcmp(g_weapon, "Weapon_Sword_070") && g_weapon_actor && place_m(g_player, lm) &&
                place_m(g_weapon_actor, wm)) {
                y[0] = wm[1], y[1] = wm[5], y[2] = wm[9];
                to_frame(lm, y, ay);
                d[0] = wm[3] - lm[3], d[1] = wm[7] - lm[7], d[2] = wm[11] - lm[11];
                to_frame(lm, d, sp);
                sheathed = ay[0] < -0.95f && ay[1] < 0.30f && sp[0] > -0.42f && sp[0] < -0.24f && sp[1] > 0.68f &&
                           sp[1] < 0.85f && sp[2] > -0.06f && sp[2] < 0.12f;
            }
            skill = sheathed ? TP_MORTAL_DRAW : !strncmp(tp_hist[0].cmd, "LockOn", 6) ? TP_ENDING_BLOW : TP_NONE;
        }
        g_tp_skill = skill, g_tp_start = now, g_tp_end = 0;
        rt_log("tp: %s (after %s, %s; %s in hand)", TP_NAME[skill], *tp_hist[0].cmd ? tp_hist[0].cmd : "nothing",
               *tp_hist[1].cmd ? tp_hist[1].cmd : "nothing", *g_weapon ? g_weapon : "no weapon");
    }
    memmove(tp_hist + 1, tp_hist, sizeof tp_hist - sizeof *tp_hist);
    snprintf(tp_hist[0].cmd, sizeof tp_hist[0].cmd, "%s", cmd);
    tp_hist[0].ms = now;
}
// The record of a skill (tp_record, default 1 while the skills are being brought over): at every look while the
// attack's command plays, one line with what can be read of the motion. Link's bones are not known here, only actors'
// matrices, so the line has Link's place and facing in the world, the sword's place and two of its axes in Link's own
// frame (the sword's actor follows his hand while drawn and hangs in its sheath otherwise), and the nearest tracked
// enemy's place in Link's frame. From it: a sheathed sword against a drawn one at the start (the Mortal Draw against
// the Ending Blow), each skill's own motion, and how Link moves about the enemy in a Back Slice. The first
// TP_RECORDS skills of a run.
#define TP_RECORDS 80
static int g_tp_record, g_tp_recorded;
static void tp_record(uint64_t now) {
    static uint64_t of;   // the skill (its start) the count was last raised for
    float lm[12], wm[12], d[3], sp[3] = {0}, ay[3] = {0}, az[3] = {0}, ep[3] = {0}, t[3];
    if (!g_tp_record || !g_tp_start || g_tp_end || now - g_tp_start > TP_LONGEST_MS || !place_m(g_player, lm)) return;
    if (of != g_tp_start) {
        if (g_tp_recorded >= TP_RECORDS) return;
        of = g_tp_start, g_tp_recorded++;
    }
    int sword = g_weapon_actor && place_m(g_weapon_actor, wm), foe = 0;
    if (sword) {
        d[0] = wm[3] - lm[3], d[1] = wm[7] - lm[7], d[2] = wm[11] - lm[11];
        to_frame(lm, d, sp);
        float y[3] = {wm[1], wm[5], wm[9]}, z[3] = {wm[2], wm[6], wm[10]};
        to_frame(lm, y, ay), to_frame(lm, z, az);
    }
    float best = 1e9f;
    for (int i = 0; i < NACT; i++) {   // (read without the lock: a record line may show an enemy one look late)
        if (!en[i].actor || en[i].other || !place(en[i].actor, t)) continue;
        d[0] = t[0] - lm[3], d[1] = t[1] - lm[7], d[2] = t[2] - lm[11];
        float dd = d[0] * d[0] + d[2] * d[2];
        if (dd < best) best = dd, foe = 1, to_frame(lm, d, ep);
    }
    rt_log("tp: rec %d %s t %llu link %.2f %.2f %.2f face %.3f %.3f sword %d %.2f %.2f %.2f y %.2f %.2f %.2f z %.2f %.2f %.2f "
           "foe %d %.2f %.2f %.2f", g_tp_recorded, TP_NAME[g_tp_skill], (unsigned long long)(now - g_tp_start), lm[3], lm[7],
           lm[11], lm[2], lm[10], sword, sp[0], sp[1], sp[2], ay[0], ay[1], ay[2], az[0], az[1], az[2], foe, ep[0], ep[1],
           ep[2]);
}

// What a hit seen now is multiplied by: the skill's, while its command plays or has just ended.
static float tp_mult(uint64_t now, const char **what) {
    if (!g_tp_on || !g_tp_skill || now - g_tp_start > TP_LONGEST_MS || (g_tp_end && now - g_tp_end > TP_AFTER_MS)) return 1.0f;
    *what = TP_NAME[g_tp_skill];
    return TP_MULT[g_tp_skill];
}

// ---- The Back Slice's path (tp_back_slice, default 1): round the enemy to its far side, as the Breath of the Wild
// build has it (its runtime/sekiro.c bs_roll: half a circle about the enemy from where Link stands, the way his hop
// went, the radius closing to the end distance over the first 40 % of the way). The mod's own roll goes straight at
// the enemy and stops about 1 m in front of it (play test 2026-12-17).
//
// The enemy moves and turns while he rolls (a Lizalfos never stands), so nothing about the path is fixed when the roll
// begins: every frame the enemy's place and facing are taken again, and Link is steered from where he is then towards
// the point behind the enemy's back as it is then (bs_steer). A first version fixed the half circle about the enemy's
// first place and ran it by the clock: it ended behind where the enemy had been, and a slow-motion moment (Daruk's
// parry) left it behind. A second aimed at the side of the enemy away from where Link began; the back is where the
// enemy's own facing puts it.
//
// The enemy's facing needs its actor. An enemy the port already follows (one that was hit) is known. For any other,
// the actor is looked for once a roll among the words of Link's own parts (bs_seek, from sekiro_tick): the lock-on
// keeps its target there somewhere, and the word that is an enemy standing where the script says the target stands is
// it; the part and offset that gave it are tried first from then on. Found or not is logged. With no actor the point
// is the side of the enemy away from where Link began, as the Breath of the Wild build has it.
//
// How Link is moved: by the game itself, so walls and ledges stop him as they stop any roll. The dodge attack moves
// him by his character controller's forward speed along two rates, forward and side (the mod's dodge-attack script
// sets them every frame with ExecutePhysicsCctSetForwardAndSideRate, whose setters at main+0x298f4f8 and +0x298f528
// clamp to +-1 and store at +0x1c4 and +0x1c8 of the controller's data; the speed, metres a second, is at +0x1c0, set
// through main+0xb1638c, which also raises bit 2 of the word at +0x18 when it changes; the forward direction is at
// +0x1a8, set through main+0xb163c0, which raises that bit and bit 1 of the word at +0x2f4). Two inline points:
// BS_SET_POINT, the side setter's return (x8 the data), the last thing the script's node does, and BS_SPEED_POINT,
// the speed setter's return. What is written there stands until the game writes again.
//   - Rates alone, the wanted velocity over the game's own speed, past the setters' clamp: in play (2026-12-17) this
//     followed the path within 0.3 m when the Back Slice began on the ground (after SideStepLand).
//   - Begun in the air (straight from SideStep) the same rates moved him at the game's speed and no faster, as if
//     capped at 1. So when two steps in a row asked for more than 2.5 times the game's speed and he moved less than
//     half of what was asked, and the speed setter is seen to run for his controller, the speed is written too for
//     the rest of the roll (the wanted speed, with rates of length 1): tp_bs_speed, default 1. Not played yet.
// He is moved only while the game's own speed is above nothing: the clip's roll, however long slow motion makes it.
//
// What the script tells it, in the Back Slice's branch (the roll's marker frames, TPRollL or TPRollR; the edit of
// Player.scheduler.dodgeattack): the node that held the mod's rates (0.98, +-0.2) has the AS blackboard's
// DistanceXZtoLockOnTarget / 16 as its forward rate and keeps the side (+: Link's left), and a second node after it
// writes LockOnTargetDegDiff / 360 with a side of 0.3. The first pair is the sign of a Back Slice (bs_sign): no other
// branch of his writes a side of 0.2 with a forward rate that is not 0.98. Distance and angle from Link, who keeps the
// facing he began with, give the enemy's place each frame; of the two sides the angle allows, the one nearer the last
// place. An enemy the port already follows (one that was hit) near that place is taken at its own place instead.
// With tp_back_slice off the mod's rates are put back and the roll is the mod's.
//
// Not known before a play test, and logged for it (the first BS_LOGS rolls, "tp: bs"): what LockOnTargetDegDiff reads
// while he rolls (if it is not near 0 as the roll begins it is left out, and the distance alone corrects the place
// along the line to it), whether the speed write moves him in the air, and whether writing the forward direction
// once the roll is over turns him to the enemy (tp_bs_turn, default 1; the mod's roll keeps his first facing).
#define BS_POINT 0x298dee0
#define BS_SET_POINT 0x298f548
#define BS_SPEED_POINT 0xb163bc
#define BS_END_MS 4000       // the longest a roll is followed (slow motion included)
// The steering's numbers: with these a model of it (one step a frame, Link's place read up to a frame late, from 1.2 to
// 6 m away) ends within 1.2 m and 36 degrees of the point behind an enemy that moves at up to 5 m/s and turns to face
// him at up to 180 degrees a second. One that turns faster keeps its back ahead of him for the whole roll.
#define BS_K 14.0f           // a second: the speed asked for, for each metre of the way left
#define BS_RAMP 10.0f        // metres a second gained each 1/30 s
#define BS_VMAX 30.0f        // metres a second
#define BS_LOOK 0.45f        // radians: how far ahead on the circle he is aimed
#define BS_RATE_MAX 60.0f
#define BS_NEAR 0.6f         // the enemy this near or far ahead (metres): the path; otherwise the mod's roll
#define BS_FAR 6.0f
#define BS_LOGS 12
static int g_bs_on, g_bs_turn, g_bs_speed, g_bs_hosted;
static float g_bs_behind = 1.8f;      // metres past the enemy's middle (tp_bs_behind_cm)
static uint64_t g_bs_link;            // Link's controller data, once a Back Slice's sign was seen on it
static float g_bs_side;               // the side rate of the last sign (the mod's, put back with the path off)
static volatile unsigned g_bs_mover_all, g_bs_mover_link, g_bs_sets;
static struct {
    int on, n, lines, side;           // side: 1 his left, -1 his right
    int moved, mode, angle;           // mode 1: the speed is written too; angle: 1 used, -1 left out
    uint64_t data, start, last, log_ms, c_ms, deg_ms;
    float f0[2];                      // his facing as the roll began
    float c[2], cv[2];                // the enemy's place and its velocity
    float d0, d, deg;                 // the distance as it began; the latest distance and angle from the script
    int fresh_d;                      // a distance came since the place was last taken
    float r1, vprev, cmd[2], dl;      // the velocity asked for last; the angle left to the point, last
    float sgame, wspeed;              // the game's own speed value, latest; the speed written (mode 1)
    unsigned speed_sets;              // the speed setter's calls for this controller in this roll
    uint64_t foe;                     // the enemy's actor, 0 not known
    int sought;                       // bs_seek has looked for it
    float back[2];                    // from the enemy to the point behind it (its facing turned round; f0 with no actor)
    float pp[2], mprev, sprev;        // the step before: his place, the speed asked for, the game's speed
    int slow, capped, still;          // steps that fell short in a row; the rates are capped; steps at no speed
    float smax, far;
} bs;
static uint64_t cct_data(uint64_t actor) {
    uint64_t a = part(actor, 0x50);
    a = a ? rd64(a + 0x20) : 0, a = a ? rd64(a + 0x10) : 0, a = a ? rd64(a + 8) : 0, a = a ? rd64(a + 0x20) : 0;
    return a && ok(a + 0x1a8, 0x24) ? a : 0;
}
static int bs_sign(float f, float s) { return (s == 0.2f || s == -0.2f) && f > 0.03f && f < 1.0f && f != 0.98f; }
static float bs_wrap(float a) {   // into [0, 2 pi)
    a = fmodf(a, 2 * (float)M_PI);
    return a < 0 ? a + 2 * (float)M_PI : a;
}
// The followed enemy nearest a place, within `within` metres: its actor and place (read without the lock, as
// tp_record does: one look late at worst).
static uint64_t bs_foe(const float at[2], float within, float out[2]) {
    uint64_t who = 0;
    float best = within * within, t[3];
    for (int i = 0; i < NACT; i++) {
        if (!en[i].actor || en[i].other || !place(en[i].actor, t)) continue;
        float dx = t[0] - at[0], dz = t[2] - at[1], dd = dx * dx + dz * dz;
        if (dd < best) best = dd, who = en[i].actor, out[0] = t[0], out[1] = t[2];
    }
    return who;
}
// The enemy's place this frame, and the way to its back: its actor's own if that is known; else from the script's
// distance and angle about Link's place P and forward F, or along the line to the last place at the script's distance.
static void bs_place(const float P[2], const float F[2], uint64_t now) {
    float n[2] = {bs.c[0], bs.c[1]}, em[12], dt = (float)(now - bs.c_ms) / 1000.0f;
    int got = 0;
    if (bs.foe && place_m(bs.foe, em)) {
        float fl = sqrtf(em[2] * em[2] + em[10] * em[10]);
        n[0] = em[3], n[1] = em[11], got = 1;
        if (fl > 0.5f) bs.back[0] = -em[2] / fl, bs.back[1] = -em[10] / fl;   // (an actor faces along its z axis, as Link does)
    } else {
        bs.foe = 0;
    }
    if (!got && bs.fresh_d) {
        float pred[2] = {bs.c[0] + bs.cv[0] * dt, bs.c[1] + bs.cv[1] * dt};
        if (bs.angle > 0 && now - bs.deg_ms < 100) {
            float a = bs.deg * (float)M_PI / 180.0f, ca = cosf(a), sa = sinf(a), best = 1e9f;
            for (int k = 0; k < 2; k++, sa = -sa) {   // (F turned by the angle to either side)
                float dir[2] = {F[0] * ca - F[1] * sa, F[0] * sa + F[1] * ca};
                float q[2] = {P[0] + dir[0] * bs.d, P[1] + dir[1] * bs.d};
                float dd = (q[0] - pred[0]) * (q[0] - pred[0]) + (q[1] - pred[1]) * (q[1] - pred[1]);
                if (dd < best) best = dd, n[0] = q[0], n[1] = q[1];
            }
            got = best < 3.0f * 3.0f;   // (further than that from where it was a frame ago: not this enemy)
        }
        if (!got) {
            float lx = pred[0] - P[0], lz = pred[1] - P[1], ll = sqrtf(lx * lx + lz * lz);
            if (ll > 0.1f) n[0] = P[0] + lx / ll * bs.d, n[1] = P[1] + lz / ll * bs.d, got = 1;
        }
    }
    bs.fresh_d = 0;
    if (!got || dt <= 0.001f) return;
    float vx = (n[0] - bs.c[0]) / dt, vz = (n[1] - bs.c[1]) / dt, v = sqrtf(vx * vx + vz * vz);
    if (v > 12.0f) vx *= 12.0f / v, vz *= 12.0f / v;
    bs.cv[0] = 0.5f * bs.cv[0] + 0.5f * vx, bs.cv[1] = 0.5f * bs.cv[1] + 0.5f * vz;
    bs.c[0] = n[0], bs.c[1] = n[1], bs.c_ms = now;
}
// The velocity for this frame (metres a second, world x and z) from Link's place P: towards a point BS_LOOK ahead of
// him round the enemy, the way his hop went, and half of his gap to r1 nearer it (a spiral in; the Breath of the Wild
// build's radius is in after 40 % of its half turn); the point behind the enemy itself once he is nearly there: the
// enemy's place plus r1 along bs.back. An enemy that turns to face him moves that point on ahead of him; he keeps
// going the same way round after it. The enemy's own velocity is added, so he keeps up with one that walks. Returns
// the way left, in metres.
static float bs_steer(const float P[2], float dt_frames, float out[2]) {
    float rx = P[0] - bs.c[0], rz = P[1] - bs.c[1], r = sqrtf(rx * rx + rz * rz), ang = atan2f(rz, rx);
    float goal = atan2f(bs.back[1], bs.back[0]), sg = (float)bs.side;
    float dl = bs_wrap(sg * (goal - ang));
    if (dl > 1.5f * (float)M_PI && bs.dl < 0.6f) dl = 0;   // (he was nearly there and is just past the point)
    bs.dl = dl;
    // The aim: BS_LOOK further round, half of the gap to r1 closed (the radius is in by the time he is half way);
    // from inside r1, as far outside it as he is inside
    float look = dl < BS_LOOK ? dl : BS_LOOK, at = ang + sg * look;
    float rt = r > bs.r1 ? r + (bs.r1 - r) * 0.5f : 2 * bs.r1 - r, T[2];
    if (dl < 0.12f) T[0] = bs.c[0] + bs.r1 * bs.back[0], T[1] = bs.c[1] + bs.r1 * bs.back[1];
    else T[0] = bs.c[0] + rt * cosf(at), T[1] = bs.c[1] + rt * sinf(at);
    float left = dl * (r > bs.r1 ? r : bs.r1) + fabsf(r - bs.r1);
    float v = left > 0.1f ? BS_K * left : 0, cap = bs.vprev + BS_RAMP * dt_frames;
    if (v > cap) v = cap;
    if (v > BS_VMAX) v = BS_VMAX;
    bs.vprev = v;
    float tx = T[0] - P[0], tz = T[1] - P[1], tl = sqrtf(tx * tx + tz * tz);
    out[0] = bs.cv[0], out[1] = bs.cv[1];
    if (tl > 1e-3f) out[0] += tx / tl * v, out[1] += tz / tl * v;
    float m = sqrtf(out[0] * out[0] + out[1] * out[1]);
    if (m > BS_VMAX + 8.0f) out[0] *= (BS_VMAX + 8.0f) / m, out[1] *= (BS_VMAX + 8.0f) / m;
    return left;
}
// The enemy's actor for a roll that has none: the word among Link's own parts (the first BS_SEEK_BYTES of each of the
// BS_SEEK_PARTS pointers of his part table, and of his actor) that is an enemy (actor_in) standing within 1.2 m of
// where the script says the target stands; the nearest if several. From sekiro_tick, once a roll: about 70 000 checked
// reads. The part and offset that gave it are tried first the next time (learned: -1 the actor itself).
#define BS_SEEK_PARTS 0x400
#define BS_SEEK_BYTES 0x1000
static int g_bs_spart = -2, g_bs_soff;   // learned; -2 nothing yet
static uint64_t bs_seek_at(uint64_t base, int off, float *best) {
    uint64_t v;
    float t[3];
    if (!safe64(base + (uint64_t)off, &v) || v < 0x10000 || (v & 7) || !actor_in(v) || !place(v, t)) return 0;
    float dx = t[0] - bs.c[0], dz = t[2] - bs.c[1], dd = dx * dx + dz * dz;
    if (dd >= *best) return 0;
    *best = dd;
    return v;
}
static void bs_seek(void) {
    uint64_t table = 0, base, who = 0, v;
    float best = 1.2f * 1.2f;
    int n = bs.n, part_at = -2, off_at = 0;
    if (!g_player || !safe64(g_player + 0x228, &table) || !table) return;
    if (g_bs_spart > -2) {
        base = g_bs_spart < 0 ? g_player : 0;
        if (g_bs_spart >= 0 && !safe64(table + (uint64_t)g_bs_spart, &base)) base = 0;
        if (base && (who = bs_seek_at(base, g_bs_soff, &best))) part_at = g_bs_spart, off_at = g_bs_soff;
    }
    for (int p = -8; p < BS_SEEK_PARTS && !who; p += 8) {
        base = p < 0 ? g_player : 0;
        if (p >= 0 && (!safe64(table + (uint64_t)p, &base) || !base || (base & 7))) continue;
        for (int off = 0; off < BS_SEEK_BYTES; off += 8)
            if ((v = bs_seek_at(base, off, &best))) who = v, part_at = p < 0 ? -1 : p, off_at = off;
    }
    if (!bs.on || bs.n != n) return;   // (the roll ended meanwhile)
    if (!who) {
        rt_log("tp: bs %d: no word of Link's parts is an enemy at %.2f %.2f: the point is the side away from where he "
               "began", n, bs.c[0], bs.c[1]);
        return;
    }
    if (part_at != g_bs_spart || off_at != g_bs_soff)
        rt_log("tp: bs: the lock-on's target is at +%#x of %s%x of Link's", off_at, part_at < 0 ? "his actor, part -" : "part +",
               part_at < 0 ? 1 : part_at);
    g_bs_spart = part_at, g_bs_soff = off_at;
    bs.foe = who;
}
static void point_mover(Cpu *c) {   // (a count alone: the mover at main+0x298ded4 never ran for Link in play)
    uint64_t ctl = live64(c->x[2] + 0x58), impl = ctl ? live64(ctl + 8) : 0, data = impl ? live64(impl + 0x20) : 0;
    g_bs_mover_all++;
    if (data && data == g_bs_link) g_bs_mover_link++;
}
static void bs_touch(uint64_t data) {   // (what the speed setter does when the value changes)
    volatile uint32_t *w = (volatile uint32_t *)(uintptr_t)(data + 0x18);
    *w |= 2;
}
static void point_speed_set(Cpu *c) {
    uint64_t data = c->x[8];
    if (!bs.on || data != bs.data || !mem_guest_readable(data + 0x1a8, 0x24)) return;
    volatile float *S = (volatile float *)(uintptr_t)(data + 0x1c0);
    bs.sgame = *S, bs.speed_sets++;
    if (bs.sgame > bs.smax) bs.smax = bs.sgame;
    if (bs.mode && bs.sgame > 0.05f && bs.wspeed > 0.05f) *S = bs.wspeed, bs_touch(data);
}
static void point_side_set(Cpu *c) {
    uint64_t data = c->x[8];
    g_bs_sets++;
    if (!data || (data & 3) || !mem_guest_readable(data + 0x1a8, 0x24)) return;
    volatile float *F = (volatile float *)(uintptr_t)(data + 0x1a8), *S = F + 6, *fw = F + 7, *sd = F + 8;
    float f0 = *fw, s0 = *sd, lm[12];
    int sign = bs_sign(f0, s0), ang = s0 == 0.3f && f0 >= -1.0f && f0 <= 1.0f;
    if (!bs.on) {
        if (ang && data == g_bs_link) {   // (the angle's node, with no roll followed: the mod's rates back)
            *fw = 0.98f, *sd = g_bs_side;
            return;
        }
        if (!sign || !g_player || !place_m(g_player, lm)) return;
        // Whose controller: Link's by the way the setter's own caller goes from an actor (cct_data); if that way
        // gives nothing, the one that faces as he does while his command is the dodge attack's.
        uint64_t mine = cct_data(g_player);
        if (mine ? mine != data : strncmp(g_link_cmd, "CutAfterJump", 12) || F[0] * lm[2] + F[2] * lm[10] < 0.95f) return;
        g_bs_link = data, g_bs_side = s0;
        float d = f0 * 16.0f;
        *fw = 0.98f;   // (the mod's own rate, unless the path takes over below)
        float fx = lm[2], fz = lm[10], fl = sqrtf(fx * fx + fz * fz);
        if (!g_bs_on || d < BS_NEAR || d > BS_FAR || fl < 0.5f) return;
        fx /= fl, fz /= fl;
        static int rolls;
        memset(&bs, 0, sizeof bs);
        bs.dl = (float)M_PI;
        bs.on = 1, bs.n = ++rolls, bs.data = data, bs.side = s0 > 0 ? 1 : -1;
        bs.start = bs.last = bs.c_ms = plat_now_ms();
        bs.f0[0] = bs.back[0] = fx, bs.f0[1] = bs.back[1] = fz, bs.d0 = bs.d = d, bs.r1 = g_bs_behind, bs.sgame = *S;
        bs.c[0] = lm[3] + fx * d, bs.c[1] = lm[11] + fz * d;
        float fp[2];
        bs.foe = bs_foe(bs.c, 1.5f, fp);
        if (bs.foe) bs.c[0] = fp[0], bs.c[1] = fp[1];
        rt_log("tp: bs %d: the enemy %.2f m ahead at %.2f %.2f (%s), round it to Link's %s, to %.2f m behind its "
               "back; his facing %.2f %.2f", bs.n, d, bs.c[0], bs.c[1],
               bs.foe ? "an enemy the port follows" : "from the script, its actor to be looked for",
               bs.side > 0 ? "left" : "right", bs.r1, fx, fz);
    } else if (data != bs.data) {
        return;
    }
    uint64_t now = plat_now_ms(), t = now - bs.start;
    int there = place_m(g_player, lm);
    if (!there || t > BS_END_MS || (t > 300 && strncmp(g_link_cmd, "CutAfterJump", 12))) {
        float ex = there ? lm[3] - bs.c[0] : 0, ez = there ? lm[11] - bs.c[1] : 0;
        float gx = bs.c[0] + bs.r1 * bs.back[0] - (there ? lm[3] : 0), gz = bs.c[1] + bs.r1 * bs.back[1] - (there ? lm[11] : 0);
        rt_log("tp: bs %d: over after %llu ms: %.2f m from the enemy, %.2f m from the point behind its %s; the speed "
               "%s; the game's largest speed value %.3f; facing %.2f %.2f, the enemy lies %.2f %.2f from him", bs.n,
               (unsigned long long)t, sqrtf(ex * ex + ez * ez), sqrtf(gx * gx + gz * gz),
               bs.foe ? "back" : "far side (no actor)",
               bs.mode ? "was written" : bs.speed_sets ? "setter ran, not written" : "setter never ran", bs.smax,
               there ? lm[2] : 0, there ? lm[10] : 0, -ex, -ez);
        bs.on = 0;
        *fw = 1.0f, *sd = 0.0f;   // (the rates the script itself writes outside the marker)
        return;
    }
    float P[2] = {lm[3], lm[11]}, Fv[2] = {F[0], F[2]}, Fl = sqrtf(Fv[0] * Fv[0] + Fv[1] * Fv[1]);
    if (Fl < 0.9f || Fl > 1.1f) Fv[0] = lm[2], Fv[1] = lm[10], Fl = sqrtf(Fv[0] * Fv[0] + Fv[1] * Fv[1]);   // (his facing)
    if (Fl < 0.5f) return;
    Fv[0] /= Fl, Fv[1] /= Fl;
    // What the script said this time
    if (sign) bs.d = f0 * 16.0f, bs.fresh_d = 1;
    if (ang) {
        bs.deg = f0 * 360.0f, bs.deg_ms = now;
        if (!bs.angle) {   // (as the roll begins he faces the enemy: an angle far from 0 is not the one thought)
            bs.angle = fabsf(bs.deg) < 30.0f ? 1 : -1;
            if (bs.angle < 0) rt_log("tp: bs %d: LockOnTargetDegDiff reads %.1f as the roll begins: left out", bs.n, bs.deg);
        }
    }
    if (!bs.speed_sets) {   // (the speed setter has not run for him: the game's speed is what the field holds)
        bs.sgame = *S;
        if (bs.sgame > bs.smax) bs.smax = bs.sgame;
    }
    bs.mode = g_bs_speed && bs.capped && bs.speed_sets >= 2;
    // One step of the steering a frame: at the angle's node when the script sends one, else at every set
    float cmd[2] = {0, 0}, left = 0, wf = 0, ws = 0;
    int step = ang || !sign || bs.angle <= 0 || now - bs.deg_ms > 100;
    if (!step) {   // (the distance's node, the angle's still to come this frame: the rates asked for last stand)
        cmd[0] = bs.cmd[0], cmd[1] = bs.cmd[1];
    } else {
        float dtf = (float)(now - bs.last) * 0.03f;
        if (dtf > 0.5f && bs.mprev > 0) {   // (did the step before move him as asked: see the rates' cap above)
            float mx = P[0] - bs.pp[0], mz = P[1] - bs.pp[1], got = sqrtf(mx * mx + mz * mz) * 30.0f / dtf;
            bs.slow = bs.mprev > 2.5f * bs.sprev && got < 0.5f * bs.mprev ? bs.slow + 1 : 0;
            if (bs.slow >= 2 && !bs.capped) {
                bs.capped = 1;
                rt_log("tp: bs %d: asked for %.1f m/s at a game speed of %.2f, he made %.1f: the rates are capped%s",
                       bs.n, bs.mprev, bs.sprev, got, g_bs_speed && bs.speed_sets >= 2 ? ", the speed is written from here" : "");
            }
        }
        if (dtf > 3.0f) dtf = 3.0f;
        bs.last = now, bs.pp[0] = P[0], bs.pp[1] = P[1];
        bs_place(P, Fv, now);
        if (bs.sgame > 0.05f) {
            float Pc[2] = {P[0] + bs.cmd[0] / 30.0f, P[1] + bs.cmd[1] / 30.0f};   // (his place a frame on)
            left = bs_steer(Pc, dtf, cmd);
            bs.moved = 1;
            if (left > bs.far) bs.far = left;
        } else {
            bs.vprev = 0;
        }
        bs.cmd[0] = cmd[0], bs.cmd[1] = cmd[1];
        bs.mprev = bs.sgame > 0.05f ? sqrtf(cmd[0] * cmd[0] + cmd[1] * cmd[1]) : 0, bs.sprev = bs.sgame;
        bs.still = bs.sgame > 0.05f ? 0 : bs.still + 1;
    }
    float m = sqrtf(cmd[0] * cmd[0] + cmd[1] * cmd[1]);
    if (m > 0.05f && bs.sgame > 0.05f) {
        float along = cmd[0] * Fv[0] + cmd[1] * Fv[1], aside = cmd[0] * Fv[1] - cmd[1] * Fv[0];   // (his left is (Fz, -Fx))
        if (bs.mode) {
            wf = along / m, ws = aside / m, bs.wspeed = m;
            *S = m, bs_touch(data);
        } else {
            wf = along / bs.sgame, ws = aside / bs.sgame;
            float k = sqrtf(wf * wf + ws * ws);
            if (k > BS_RATE_MAX) wf *= BS_RATE_MAX / k, ws *= BS_RATE_MAX / k;
        }
    } else {
        bs.wspeed = 0;
    }
    *fw = wf, *sd = ws;
    // The roll is over (the game's speed has been at nothing for three steps after he was moved): face the enemy for
    // the slash
    if (g_bs_turn && bs.moved && bs.still >= 3) {
        float tx = bs.c[0] - P[0], tz = bs.c[1] - P[1], tl = sqrtf(tx * tx + tz * tz);
        if (tl > 0.3f) {
            F[0] = tx / tl, F[1] = 0, F[2] = tz / tl;
            bs_touch(data);
            *(volatile uint32_t *)(uintptr_t)(data + 0x2f4) |= 1;
        }
    }
    if (step && bs.n <= BS_LOGS && bs.lines < 70) {
        float fp[2] = {0, 0};
        uint64_t foe = bs.foe ? bs.foe : bs_foe(bs.c, 4.0f, fp);
        if (bs.foe) fp[0] = bs.c[0], fp[1] = bs.c[1];
        bs.lines++;
        rt_log("tp: bs %d t %llu at %.2f %.2f enemy %.2f %.2f moving %.1f %.1f back %.2f %.2f (script %.2f m %.1f "
               "deg%s; actor %s %.2f %.2f) left %.2f m; game speed %.3f sets %u; fwd %.2f %.2f facing %.2f %.2f; want "
               "%.1f %.1f -> %s rates %.2f %.2f", bs.n, (unsigned long long)t, P[0], P[1], bs.c[0], bs.c[1], bs.cv[0],
               bs.cv[1], bs.back[0], bs.back[1], bs.d, bs.deg, bs.angle > 0 ? "" : bs.angle < 0 ? " left out" : " none yet",
               bs.foe ? "target" : foe ? "near" : "none", fp[0], fp[1], left, bs.sgame, bs.speed_sets, F[0], F[2], lm[2],
               lm[10], cmd[0], cmd[1], bs.mode ? "speed and" : "", wf, ws);
    }
}

// Bullet time while Link aims a throw in the air (THROW_SLOW). The bow's node (ExecutePlayerBow, main+0x23bb4b8) asks
// the player's object (main+0xbd3698 of the node: actor part +0x3a8) for slow motion of kind 2 through main+0x1bd0ec0,
// which writes a request: kind at +0x1318, rate at +0x131c (-1: the kind's own), a flag byte at +0x1320 and "pending"
// at +0x1321; main+0x1bd0ef0 writes kind 0x11 the same way to end it, and +0x1324 holds the kind in force. The bow asks
// only when its test main+0x23bc7b8 passes: not busy (main+0x1bcc228), a move state in the air (main+0x1bccbc0: bits
// 0x24800a560 of states 0..0x21, or 0x83, 0xff), bit 31 of +0xae8 clear and main+0x1d02980 of the actor. The throw
// nodes have no such request, so it is made here at the entry of their update functions (ExecutePlayerThrowWeapon
// main+0x2414cac, ExecutePlayerThrowMaterial main+0x2413db8) under the bow's test without its height check, and ended
// when the test fails or the nodes stop running. The bow's stamina drain is started and stopped with it (below).
#define TS_WEAPON 0x2414cac
#define TS_MATERIAL 0x2413db8
#define TS_WEAPON_END 0x24151ac     // the leave functions of the two nodes
#define TS_MATERIAL_END 0x2414290
// Stamina, as the bow's node does it: main+0x1d0a500(actor, 4, 1) starts the bullet-time drain when the slow motion is
// asked for (main+0x23bce54) and main+0x1d0a1b0(actor, 4) stops it when the node is left (main+0x23bc104).
#define TS_DRAIN_ON 0x1d0a500
#define TS_DRAIN_OFF 0x1d0a1b0
static int g_ts_on, g_ts_ours, g_ts_drain;
static uint32_t g_ts_logs;
static uint64_t g_ts_obj, g_ts_seen_ms;
static void ts_request(uint64_t obj, uint32_t kind, float rate) {
    if (!ok(obj + 0x1318, 16)) return;
    *(volatile uint32_t *)(uintptr_t)(obj + 0x1318) = kind;
    *(volatile float *)(uintptr_t)(obj + 0x131c) = rate;
    *(volatile uint8_t *)(uintptr_t)(obj + 0x1320) = 0;
    *(volatile uint8_t *)(uintptr_t)(obj + 0x1321) = 1;
}
static void point_throw(Cpu *c) {
    uint64_t node = c->x[0], base = ldr_module(0)->base, save[19];
    if (!g_ts_on || !ok(node, 16)) return;
    memcpy(save, c->x, sizeof save);
    uint64_t obj = rt_call(c, base + 0xbd3698, 1, node), actor = rt_call(c, base + 0x6bc918, 1, node);
    if (obj && actor && ok(obj + 0xae8, 0x840)) {
        int busy = (int)(rt_call(c, base + 0x1bcc228, 1, obj) & 1);
        uint32_t state = (uint32_t)rt_call(c, base + 0x1bccbc0, 2, obj, (uint64_t)0);
        int held = (int)(rt_call(c, base + 0x1d02980, 1, actor) & 1);
        int air = state <= 0x21 ? (int)(0x24800a560ull >> state & 1) : state == 0x83 || state == 0xff;
        int may = !busy && air && held && !(LD32(obj + 0xae8) >> 31);
        uint32_t now = LD32(obj + 0x1324);
        g_ts_obj = obj, g_ts_seen_ms = plat_now_ms();
        if (may && now != 2 && !g_ts_ours) {
            ts_request(obj, 2, -1.0f), g_ts_ours = 1;
            if (g_ts_drain) rt_call(c, base + TS_DRAIN_ON, 3, actor, (uint64_t)4, (uint64_t)1);
            if (g_ts_logs++ < 8) rt_log("throw: slow motion asked for (move state %#x)", state);
        } else if (!may && g_ts_ours) {
            if (now == 2) ts_request(obj, 0x11, 0.0f);
            if (g_ts_drain) rt_call(c, base + TS_DRAIN_OFF, 2, actor, (uint64_t)4);
            g_ts_ours = 0;
            if (g_ts_logs++ < 24) rt_log("throw: slow motion ended (busy %d, move state %#x, test %d)", busy, state, held);
        }
    }
    memcpy(c->x, save, sizeof save);
}
static void point_throw_end(Cpu *c) {   // the node is left: the throw is over
    uint64_t node = c->x[0], base = ldr_module(0)->base, save[19];
    if (!g_ts_ours || !ok(node, 16)) return;
    memcpy(save, c->x, sizeof save);
    uint64_t actor = rt_call(c, base + 0x6bc918, 1, node);
    if (ok(g_ts_obj + 0x1318, 16) && LD32(g_ts_obj + 0x1324) == 2) ts_request(g_ts_obj, 0x11, 0.0f);
    if (g_ts_drain && actor) rt_call(c, base + TS_DRAIN_OFF, 2, actor, (uint64_t)4);
    g_ts_ours = 0;
    memcpy(c->x, save, sizeof save);
    if (g_ts_logs++ < 24) rt_log("throw: slow motion ended (the throw is over)");
}
static void ts_tick(void) {   // neither node has run for a while and none was left: end the slow motion at least
    if (!g_ts_ours || plat_now_ms() - g_ts_seen_ms < 500) return;
    if (ok(g_ts_obj + 0x1318, 16) && LD32(g_ts_obj + 0x1324) == 2) ts_request(g_ts_obj, 0x11, 0.0f);
    g_ts_ours = 0;
    rt_log("throw: slow motion ended by the timeout (the node was not left); the stamina drain may still be on");
}

// Every pad read: hits on the known enemies (a life drop) and the drain; an enemy whose actor no longer reads, or
// whose life is 0, is forgotten.
void sekiro_tick(void) {
    ts_tick();
    if (!g_on && !g_kb && !g_durbar && !g_tp_trace && !g_tp_on && !g_hp) return;
    uint64_t now = plat_now_ms();
    static uint64_t last;
    if (now - last < 33) return;         // 30 looks a second: a parry flag lasts a few frames, every read asks the OS
    double dt = last ? (double)(now - last) / 1000.0 : 0;
    last = now;
    if (g_scan) posscan(now);
    if (!g_name_tried && g_player) {   // names already come from NAME_WORD_DEFAULT; the player's shows they read
        char pn[32] = "?";
        g_name_tried = 1;
        if (!name_of(g_player, pn, sizeof pn)) learn_name(g_player);
        else rt_log("sekiro: names read at +%#x (the player is \"%s\")", g_name_word, pn);
    }
    g_play = !menu_cursor_game_menu();
    if (bs.on && !bs.foe && !bs.sought) bs.sought = 1, bs_seek();   // (the Back Slice's enemy, if it is not known)
    if (g_kb || g_durbar || g_tp_on) kb_look(now);
    if ((g_tp_trace || g_tp_on) && g_player) {
        char cmd[48];
        link_command(cmd);
        if (strcmp(cmd, g_link_cmd)) {
            memcpy(g_link_cmd, cmd, sizeof cmd);
            if (g_tp_trace) rt_log("tp: Link's animation command: %s", *cmd ? cmd : "(none)");
            if (g_tp_on) tp_command(cmd, now);
            // (the Back Slice's path: what the two points have seen so far, for the play test's log)
            if (g_bs_hosted && !strcmp(cmd, "CutAfterJump"))
                rt_log("tp: bs: side rate sets seen %u; the mover's calls %u, for Link's controller %u (data %#llx)",
                       g_bs_sets, g_bs_mover_all, g_bs_mover_link, (unsigned long long)g_bs_link);
        }
        tp_record(now);
    }
    plat_mutex_lock(&lock);
    for (int i = 0; i < NACT; i++) {
        Enemy *e = &en[i];
        if (!e->actor) continue;
        uint64_t t;
        // Deflects come from the guard reaction point alone: the enemy's own hit list flag (parried) also fired on
        // parries that point had counted, and reading it every look cost time for nothing.
        int life, maxl;
        int there = safe64(e->actor + 0x228, &t) && t && life_of(e->actor, &life, &maxl);
        if (!there || life <= 0) {
            if (g_kb && there && e->life > 0) kb_kill(e->actor, now);   // it still reads and its life has just run out: a kill
            memset(e, 0, sizeof *e);
            continue;
        }
        e->seen_ms = now;
        if (!e->named && !e->reclassed && g_name_word >= 0) e->reclassed = 1, e->maxlife = maxl, classify(e);
        if (g_tp_trace && e->life > 0 && life < e->life) {
            char en_name[48] = "?";
            name_of(e->actor, en_name, sizeof en_name);
            rt_log("tp: hit on %s: the game took %d (life %d -> %d of %d) while Link plays %s", en_name, e->life - life,
                   e->life, life, maxl, *g_link_cmd ? g_link_cmd : "(none)");
        }
        // A skill's hit: its multiple of the game's count, once for each enemy the skill reaches (tp_mult)
        const char *skill = NULL;
        float mult = life < e->life && life > 0 ? tp_mult(now, &skill) : 1.0f;
        if (life < e->life) e->hp_ms = now;
        if (mult != 1.0f && e->tp_start == g_tp_start) mult = 1.0f;
        if (mult != 1.0f) e->tp_start = g_tp_start;
        if (e->other || !g_on) {   // its damage and posture are the game's own (all of them with the posture off)
            if (mult != 1.0f) {
                int d = e->life - life, to = e->life - (int)(d * mult + 0.5);
                if (to < 1) to = 1;
                rt_log("tp: %s on %#llx: x%.1f, %d -> %d taken (life %d -> %d)", skill, (unsigned long long)e->actor, mult, d,
                       e->life - to, e->life, to);
                if (to != life) set_life(e->actor, to);
                life = to;
            }
            e->life = life, e->maxlife = maxl;
            continue;
        }
        {
            // A hit's damage, scaled after the fact: an enemy whose posture holds gets GUARDED of it back, a staggered
            // one loses OPEN of it (never below 1 life here; the next hit kills). A blow that took the last life cannot
            // be given back: the enemy is already dying.
            if (life < e->life && life > 0) {
                int d = e->life - life, to;
                int staggered = e->broken_ms && now - e->broken_ms < STAGGER_MS;
                if (mult != 1.0f) {
                    rt_log("tp: %s on %#llx: x%.1f of the game's %d, before the posture's share", skill,
                           (unsigned long long)e->actor, mult, d);
                    d = (int)(d * mult + 0.5);
                }
                to = staggered ? e->life - (int)(d * OPEN + 0.5) : e->life - (int)(d * GUARDED + 0.5);
                if (to < 1) to = 1;
                if (to > e->life) to = e->life;
                to = boss_mark(e, maxl, life, to);
                if (to != life) set_life(e->actor, to);
                if (g_trace) rt_log("sekiro: damage %d on %#llx %s, life %d -> %d", d, (unsigned long long)e->actor,
                                    staggered ? "staggered" : "guarded", e->life, to);
                life = to;
                e->posture += per_deflect(e) / 5;
                if (e->posture > MAXP - 1) e->posture = MAXP - 1;   // hits alone never break; the deflect does
                e->last_ms = now;
                if (g_trace) rt_log("sekiro: hit on %#llx, life %d -> %d, posture %.0f", (unsigned long long)e->actor,
                                    e->life, life, e->posture);
            }
            e->life = life, e->maxlife = maxl;
        }
        if (now - e->last_ms > IDLE_MS && e->posture > 0) {
            e->posture -= REGEN * dt;
            if (e->posture < 0) e->posture = 0;
        }
    }
    plat_mutex_unlock(&lock);
}

// A model part that is drawn without its drawing data (diagnostic and guard). main+0xbb120 takes a model's part
// (x0, 0x80 bytes, built at main+0x1ee9ac with +0x50..+0x7f zero) and loads x8 = [x0 + 0x50], then x28 = [x8 - 0x30].
// It tests x28 for null (cbz at 0xbb160 and 0xbb334) but not x8: with a mod's Light Dragon set near Link the game
// read through a null x8 there and closed (access violation reading 0xffffffffffffffd0). At 0xbb15c, before that
// load, a null x8 is pointed at 0x40 into a zeroed block, so the function takes its own path for a null x28, and the
// first few such parts are written to the log with the text their model's object points at, to name the model.
#define MP_POINT 0xbb15c
#define MP_LOGS 6
static uint8_t g_mp_zero[0x400];
static uint32_t g_mp_n;
static int g_mp_on, g_mp_lines;
static int mp_text(uint64_t a, char *out, int cap) {   // printable text of 5 characters or more at a, or 0
    uint8_t b[64];
    if (!a || a < 0x10000 || !plat_mem_read(a, b, sizeof b)) return 0;
    int n = 0;
    while (n < (int)sizeof b && n < cap - 1 && b[n] >= 0x20 && b[n] < 0x7f) { out[n] = (char)b[n]; n++; }
    out[n] = 0;
    return n >= 5 ? n : 0;
}
static void mp_names(const char *what, uint64_t obj, int depth) {   // text within two pointers of obj
    uint64_t w[64];
    char t[64];
    if (!obj || (obj & 7) || !plat_mem_read(obj, w, sizeof w)) return;
    for (int i = 0; i < 64 && g_mp_lines < 80; i++) {
        if (mp_text(w[i], t, sizeof t) || mp_text(w[i] + 2, t, sizeof t)) g_mp_lines++;
        if (mp_text(w[i], t, sizeof t)) rt_log("model: part guard:   %s +0x%x -> \"%s\"", what, i * 8, t);
        else if (mp_text(w[i] + 2, t, sizeof t)) rt_log("model: part guard:   %s +0x%x -> (+2) \"%s\"", what, i * 8, t);
        else if (depth && w[i] > 0x10000 && !(w[i] & 7)) {
            char sub[48];
            snprintf(sub, sizeof sub, "%s+0x%x", what, i * 8);
            mp_names(sub, w[i], depth - 1);
        }
    }
}
static void point_model_part(Cpu *c) {
    if (c->x[8]) return;
    uint64_t unit = c->x[0];
    c->x[8] = (uint64_t)(uintptr_t)(g_mp_zero + 0x140);
    uint32_t n = ++g_mp_n;
    if (n > MP_LOGS) { if (!(n & (n - 1))) rt_log("model: part guard: %u parts without drawing data so far", n); return; }
    uint64_t u[16] = {0}, parent = 0, list = 0, cnt = 0;
    int index = -1;
    if (plat_mem_read(unit, u, sizeof u)) parent = u[1];
    if (parent && plat_mem_read(parent + 0x168, &list, 8) && list)
        for (int i = 0; i < 256 && index < 0; i++) {
            uint64_t e = 0;
            if (!plat_mem_read(list + 8ull * i, &e, 8)) break;
            if (e == unit) index = i;
        }
    if (parent) plat_mem_read(parent + 0x20, &cnt, 8);
    rt_log("model: part guard: part %d (count word %016llx) of the model object %llx has no drawing data; part words "
           "+0x10 %016llx +0x18 %016llx +0x40 %016llx +0x48 %016llx +0x60 %016llx", index, (unsigned long long)cnt,
           (unsigned long long)parent, (unsigned long long)u[2], (unsigned long long)u[3], (unsigned long long)u[8],
           (unsigned long long)u[9], (unsigned long long)u[12]);
    if (n <= 2) mp_names("object", parent, 1);
}

// A mannequin with no shop behind it (guard). main+0x2136620 asks main+0x2136510 for the target of the actor's link
// named "ForSale" and hands it to main+0x2b05778 (x1), which reads [x1 + 0xf4] with no test for null. A mod places a
// mannequin (Mannequin_HOK_Upper, in the well under Zelda's house) with no links at all, and the game closed there
// reading 0xf4. At 0x2b0577c, before that read, a null x1 is pointed at a block whose word at +0xf4 is 0x7fffffff,
// the value the function itself takes for "no entries": it returns 0 and the caller goes on as for an empty list.
#define FS_POINT 0x2b0577c
static uint32_t g_fs_none[0x100];
static uint32_t g_fs_n;
static void point_forsale(Cpu *c) {
    if (c->x[1]) return;
    c->x[1] = (uint64_t)(uintptr_t)g_fs_none;
    uint32_t n = ++g_fs_n;
    if (!(n & (n - 1))) rt_log("mannequin guard: %u lookups for an actor with no ForSale link passed over (lr main+0x%llx)", n,
                               (unsigned long long)(c->x[30] - 0x7000000000ull));
}

void sekiro_init(void) {
    g_on = rt_knob("SEKIRO", "1") != 0, g_trace = rt_knob("SEKIRO_TRACE", "0") != 0;
    g_bar = g_on && rt_knob("SEKIRO_BAR", "1") != 0, g_scan = rt_knob("SEKIRO_POSSCAN", "0") != 0;
    g_bar_player = rt_knob("SEKIRO_BAR_PLAYER", "0") != 0;
    g_hp = rt_knob("ENEMY_HP", "1") != 0;
    g_boss_half = rt_knob("SEKIRO_BOSS_HALF", "0") != 0;
    // The player (for actor names) and the Master Sword keep work with the posture off too.
    rt_inline_host(0x1d05930, point_player);
    if (g_name_word < 0) g_name_word = NAME_WORD_DEFAULT, g_name_off = -1;
    // The Back Slice's path: the mover point is asked for whenever it is built in, because the edited dodge-attack
    // script hands its forward rate to point_mover in every case (with the path off, point_mover puts the mod's back).
    g_bs_on = rt_knob("TP_SKILLS", "1") != 0 && rt_knob("TP_BACK_SLICE", "1") != 0;
    g_bs_turn = rt_knob("TP_BS_TURN", "1") != 0;
    g_bs_speed = rt_knob("TP_BS_SPEED", "1") != 0;
    g_bs_behind = (float)rt_knob("TP_BS_BEHIND_CM", "180") / 100.0f;
    if (g_bs_behind < 0.8f || g_bs_behind > 4.0f) g_bs_behind = 1.8f;
    g_bs_hosted = rt_inline_host(BS_SET_POINT, point_side_set);
    int sp = rt_inline_host(BS_SPEED_POINT, point_speed_set);
    rt_inline_host(BS_POINT, point_mover);
    g_fs_none[0xf4 / 4] = 0x7fffffff;
    if (rt_knob("MANNEQUIN_GUARD", "1") != 0 && !rt_inline_host(FS_POINT, point_forsale))
        rt_log("mannequin guard: the point is not built in");
    g_ts_on = rt_knob("THROW_SLOW", "1") != 0;
    g_ts_drain = rt_knob("THROW_SLOW_STAMINA", "1") != 0;
    if (g_ts_on) {
        int a = rt_inline_host(TS_WEAPON, point_throw), b = rt_inline_host(TS_MATERIAL, point_throw);
        int e = rt_inline_host(TS_WEAPON_END, point_throw_end), f = rt_inline_host(TS_MATERIAL_END, point_throw_end);
        rt_log("throw: slow motion while aiming a throw in the air: on (points %s, stamina drain %d)",
               a && b && e && f ? "built in" : "not built in", g_ts_drain);
    }
    g_mp_on = rt_knob("MODEL_PART_GUARD", "1") != 0;
    if (g_mp_on && !rt_inline_host(MP_POINT, point_model_part)) rt_log("model: part guard: the point is not built in");
    else rt_log("model: part guard %s", g_mp_on ? "on" : "off (MODEL_PART_GUARD=0)");
    if (!g_bs_hosted) rt_log("tp: bs: the side rate point is not built in; with the edited dodge-attack script the Back Slice's roll is slow");
    else rt_log("tp: bs: the Back Slice goes round the enemy to %.2f m past it (%s; tp_bs_turn %d, tp_bs_speed %d, the "
                "speed point %s)", g_bs_behind, g_bs_on ? "on" : "off (TP_BACK_SLICE=0 or TP_SKILLS=0): the mod's own roll",
                g_bs_turn, g_bs_speed, sp ? "built in" : "not built in");
    g_mskeep = rt_knob("MS_KEEP", "1") != 0;
    if (!rt_inline_host(0xe26228, point_equip_message)) rt_log("mastersword: the equipment message point is not built in");
    else rt_log("mastersword: %s", g_mskeep ? "a forced or thrown break of the Master Sword in hand puts it to sleep, "
                                                "and a broken second (left) weapon no longer takes the right-hand one"
                                              : "off (MS_KEEP=0), break messages logged only");
    // The Kubikiribocho's mending needs the receive point (which enemies are being hit) and works with the posture off.
    g_kb = rt_knob("KUBIKIRI", "1") != 0, g_kb_trace = rt_knob("KUBIKIRI_TRACE", "0") != 0;
    g_tp_trace = rt_knob("TP_TRACE", "0") != 0;
    g_tp_on = rt_knob("TP_SKILLS", "1") != 0;
    g_tp_record = g_tp_on && rt_knob("TP_RECORD", "1") != 0;
    if (g_tp_on) rt_log("tp: the skills' damage on (Ending Blow x%.1f, Helm Splitter x%.1f, Back Slice x%.1f of the hit)",
                        TP_MULT[TP_ENDING_BLOW], TP_MULT[TP_HELM_SPLITTER], TP_MULT[TP_BACK_SLICE]);
    g_durbar = rt_knob("DURABILITY_BAR", "1") != 0;   // needs only the equipment message point, set above
    int recv = g_on || g_kb || g_tp_on || g_hp ? rt_inline_host(0x616f3c, point_receive) : 0;
    if (g_kb && !recv) g_kb = 0, rt_log("kubikiri: the receive point is not built in; the blade does not mend");
    else if (g_kb) rt_log("kubikiri: on (%s mends by %d, %d or %d when it fells an enemy)", KB_NAME, KB_SMALL, KB_MEDIUM, KB_LARGE);
    if (!g_on) { rt_log("sekiro: off (SEKIRO=0)"); return; }
    int n = rt_inline_host(0x618918, point_attacker_verb);
    if (!recv) rt_log("sekiro: the receive point is not built in; only parried enemies take less damage");
    if (!n) { rt_log("sekiro: the guard-reaction point is not built in; posture off"); g_on = 0; return; }
    rt_log("sekiro: posture on (deflects to break by class and tier; hits take %.0f%% of their damage, %.0f%% when staggered)",
           GUARDED * 100, OPEN * 100);
}
