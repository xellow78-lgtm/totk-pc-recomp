// The port's settings as rows of TotK 1.4.3's own options screen (SystemOption_00, the title menu's and the pause
// menu's "Options"): the game builds, draws, moves the cursor over and plays the sounds of these rows like its own;
// the port only gives it the rows, their texts and their values.
//
// How the game's screen works (1.4.3 main, read from the code):
//  - The rows come from UI/OptionSetTable/OptionSetTable.game__ui__OptionSetTable.bgyml (in the bootup pack), held
//    as a list at +0x5e8 of the object at main+0x3a82e70: { u32 count; Item *items } with 0x28-byte items:
//      +0x00 u32 OptionType (IsUseAmiibo 0 .. IsUseApp; None, a separator's, is -1; it numbers the texts below)
//      +0x04 u32 ButtonType (0 Toggle, 1 Selection, 2 Button, 3 Separator), +0x08 u32 the item's index in the list
//      +0x10 u32 choice count, +0x18 u32 *choices (ChoiceType values; their names at main+0x3718f18)
//      +0x20 u32 the GameData key of the value (a hash), +0x24 u32 CheckGameData (0: always shown)
//    main+0x2089c14 counts the shown items and main+0x2089cb4 returns the i-th; the screen's builder (main+0x218bb10)
//    clones the template rows (Pa_ToggleBtn_00, Pa_SelectBtn_00, Pa_Separator_00) once per item.
//  - Texts: LayoutMsg/SystemOption_00 through main+0xba42c0 (handle, &archive, &label, 1): a row's label "10%02d"
//    (OptionType), a choice "10%02d_%02d" (OptionType, choice index), the description "%04d" (OptionType).
//  - Values: GameData by the item's key. The toggle row reads it with main+0x9eee70 (bool) and writes it with
//    main+0x923d20; the selection row reads an enum (main+0x980288, the hash of the choice's name, main+0x7d4310) and
//    writes it with main+0x170210.
// The patch set "gamemenu" (recomp/patches-v143.txt) sends those calls of the screen to the host functions below: the
// list count adds the port's items to the list (once), and the texts and values of the port's items come from the
// port's settings (cfg.h) and its text catalog (ui_text.h). Everything else goes on to the game's functions.
//
// TOTK_GAME_MENU (the patch set's switch, default 1): 0 leaves the game's options screen as it is.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "cheats.h"
#include "cpu.h"
#include "dispatch.h"
#include "host.h"
#include "layout.h"
#include "input.h"
#include "input_map.h"
#include "mods.h"
#include "platform/platform.h"
#include "ui_text.h"
#if __has_include("patches.h")
#include "patches.h"
#endif

#ifdef RT_PATCH_PAGE
#define G(off) (MOD_MAIN_BASE + (off))
#define G_LIST_COUNT G(0x2089c14ull)
#define G_MSG_GET G(0xba42c0ull)
#define G_GET_BOOL G(0x9eee70ull)
#define G_SET_BOOL G(0x923d20ull)
#define G_GET_ENUM G(0x980288ull)
#define G_SET_ENUM G(0x170210ull)
#define G_NAME_HASH G(0x7d4310ull)
#define G_CHOICE_NAMES G(0x3718f18ull)   // const char *[20]: UseAmiibo .. UnuseApp
#define N_CHOICE_NAMES 20

#define HOST_LIST (RT_PATCH_PAGE + 0xe00)
#define HOST_MSG (RT_PATCH_PAGE + 0xe10)
#define HOST_GET_BOOL (RT_PATCH_PAGE + 0xe20)
#define HOST_SET_BOOL (RT_PATCH_PAGE + 0xe30)
#define HOST_GET_ENUM (RT_PATCH_PAGE + 0xe40)
#define HOST_SET_ENUM (RT_PATCH_PAGE + 0xe50)

#define ITEM_SIZE 0x28
#define TYPE_BASE 20               // the port's OptionType values: past the game's 17 (port_text reads up to 999)
#define KEY_BASE 0x50430000u       // the port's GameData keys ("PC"): no hash the game's data uses
#define MAX_CHOICES N_CHOICE_NAMES // a selection's choice is a ChoiceType value: distinct names up to 20

static uint64_t rd64(uint64_t a) { uint64_t v; memcpy(&v, (const void *)(uintptr_t)a, 8); return v; }
static uint32_t rd32(uint64_t a) { uint32_t v; memcpy(&v, (const void *)(uintptr_t)a, 4); return v; }
static void wr32(uint64_t a, uint32_t v) { memcpy((void *)(uintptr_t)a, &v, 4); }
static void wr64(uint64_t a, uint64_t v) { memcpy((void *)(uintptr_t)a, &v, 8); }

static int live_mode(void);
#include "game_menu_rows.h"

// ---- the list: the game's items, then a separator, the page row and the rows of the page it names
// The game's own list stays where the game keeps it (g_game_items, g_game_n); the merged copy (g_items) is made once,
// big enough for every page, and rewritten when the options screen is built (the builder's count call).
//
// TOTK_GAME_MENU_LIVE picks how a page picked in the page row shows. 0: the next time the screen is built (close
// Options and open it again). 1: at once. Then the builder gets every page's rows, so the screen makes enough buttons
// of each kind for any page, and once the screen has placed them (live_apply) the list keeps the current page's rows
// only, the screen's slot table follows it, the buttons nobody uses go out of sight, and the screen places and binds
// the rest again with its own functions.
#define SITE_BUILDER G(0x218bba4ull)   // the builder's call of the list count (recomp/patches-v143.txt, gamemenu)
#define SITE_SETUP G(0x218c5fcull)     // the open pass's call (main+0x218c5c0): it binds the buttons right after
#define SITE_REBIND G(0x218d41cull)    // the rebind pass's call (main+0x218d3e0): the same
#define G_SCREEN_REBIND G(0x218d3e0ull)
#define G_SCREEN_LAYOUT G(0x218c2c4ull)
#define G_PANE_FIND G(0x406760ull)                    // (pane, "path") -> the pane of that name below it, or 0
#define G_NAME_BTN_WIDTH G(0x2c79734ull)              // "N_BtnWidth_00"
#define G_NAME_BTN_SPACE G(0x2c9259dull)              // "N_BtnSpace_00"
#define G_NAME_SEP_WIDTH G(0x2c36e84ull)              // "Pa_Separator_00/N_SeparatorWidth_00"
static int g_live = -1;
static uint64_t g_screen;   // the options screen, as the builder holds it (x20 at SITE_BUILDER)

static int live_mode(void) {
    if (g_live < 0) {
        const char *v = cfg_get("TOTK_GAME_MENU_LIVE");
        g_live = v && *v ? atoi(v) : 0;
        if (g_live < 0 || g_live > 1) g_live = 0;
    }
    return g_live;
}
static uint64_t g_items, g_game_items, g_list;
static int g_item_row[1024];   // the port's item k - g_game_n: its row
static uint32_t g_game_n, *g_choices;
static PlatMutex g_lock = PLAT_MUTEX_INIT;

static void put_item(uint8_t *it, int r, uint32_t index) {
    const Row *row = &rows[r];
    // a separator's OptionType is None (-1), as the game's are; +8 numbers the items in list order
    wr32((uint64_t)(uintptr_t)it + 0x00, row->kind == ROW_SEPARATOR ? 0xffffffffu : (uint32_t)(TYPE_BASE + r));
    wr32((uint64_t)(uintptr_t)it + 0x04, (uint32_t)row->kind);
    wr32((uint64_t)(uintptr_t)it + 0x08, index);
    wr32((uint64_t)(uintptr_t)it + 0x0c, 0);
    wr32((uint64_t)(uintptr_t)it + 0x10, row->kind == ROW_CHOICE ? (uint32_t)row->n : 0);
    wr32((uint64_t)(uintptr_t)it + 0x14, 0);
    wr64((uint64_t)(uintptr_t)it + 0x18, row->kind == ROW_CHOICE ? (uint64_t)(uintptr_t)g_choices : 0);
    wr32((uint64_t)(uintptr_t)it + 0x20, row->kind == ROW_SEPARATOR ? 0 : KEY_BASE + (uint32_t)r);
    wr32((uint64_t)(uintptr_t)it + 0x24, 0);
}

static int row_on_page(int r) { return rows[r].page < 0 || rows[r].page == g_page; }

// Writes the game's items and the port's rows into g_items: every page's rows (all) or the page's own.
static uint32_t fill_list(uint64_t list, int all) {
    uint8_t *items = (uint8_t *)(uintptr_t)g_items;
    memcpy(items, (const void *)(uintptr_t)g_game_items, (size_t)g_game_n * ITEM_SIZE);
    uint32_t k = g_game_n;
    for (int r = 0; r < n_rows; r++)
        if (all || row_on_page(r)) {
            put_item(items + (size_t)k * ITEM_SIZE, r, k);
            if (k - g_game_n < sizeof g_item_row / sizeof *g_item_row) g_item_row[k - g_game_n] = r;
            k++;
        }
    wr64(list + 8, g_items);
    wr32(list, k);
    return k;
}

static int g_fresh;   // the screen was built with every page's rows and live_apply has not run on it yet

static void extend(uint64_t list, int building) {
    if (!list) return;
    plat_mutex_lock(&g_lock);
    uint64_t now = rd64(list + 8);
    if (now != g_items || !g_items) {   // the game's own list (first use, or the game loaded it again)
        g_game_items = now;
        g_game_n = rd32(list);
        static int logged;
        if (!logged++) {
            rt_log("game menu: the options list has %u items at %#llx", g_game_n, (unsigned long long)now);
            for (uint32_t i = 0; i < g_game_n && i < 32; i++) {
                const uint32_t *w = (const uint32_t *)(uintptr_t)(now + (uint64_t)i * ITEM_SIZE);
                rt_log("game menu:  item %2u: type %u button %u +8 %#x +c %#x choices %u +20 %#x +24 %#x", i, w[0], w[1],
                       w[2], w[3], w[4], w[8], w[9]);
            }
        }
        if (!n_rows) rows_init();
        static uint32_t cap;
        if (g_items && cap < g_game_n + (uint32_t)n_rows) g_items = 0;   // (never: the game's list does not grow)
        if (!g_items) {
            cap = g_game_n + (uint32_t)n_rows;
            g_items = (uint64_t)(uintptr_t)mem_kernel_alloc((uint64_t)cap * ITEM_SIZE, 16);
            g_choices = mem_kernel_alloc(MAX_CHOICES * 4, 16);
            if (!g_items || !g_choices) {
                g_items = 0;
                plat_mutex_unlock(&g_lock);
                rt_log("game menu: no memory for the options list");
                return;
            }
            for (int i = 0; i < MAX_CHOICES; i++) g_choices[i] = (uint32_t)i;
        }
        building = 1;
    }
    if (building) {
        if (g_page_next != g_page) g_page = g_page_next;
        uint32_t k = fill_list(list, live_mode());
        static int last_page = -2;
        if (last_page != g_page) {
            rt_log("game menu: page %d, %u rows of the port's settings after the game's %u", g_page, k - g_game_n,
                   g_game_n);
            last_page = g_page;
        }
    }
    plat_mutex_unlock(&g_lock);
}

// ---- live paging (TOTK_GAME_MENU_LIVE 1)
// The screen (main+0x218bb10 builds it) keeps, per shown item in list order, a slot {ButtonType, the index among the
// buttons of that type} at +0x1e8 (count +0x1e0), and its buttons at +0x1b8 (toggles, count +0x1b0), +0x1c8
// (selections, +0x1c0), +0x1d8 (separators, +0x1d0) and +0x1a8 (the one Button). Its layout pass (main+0x218c2c4)
// walks the slots from the top of the slide area (+0x1fc) down and adds each slot's offset to the y of the button's
// pane (a button's: [[button+0x20]+0x18]; a separator's: [separator+0x18]); it also sets the scroll range (+0x204)
// and the scroll bar and clears the scroll offset (+0x200). Scrolling (main+0x218cd84) adds the same amount to every
// slot's pane. The binding passes give the k-th shown item of a type the k-th button of that type.
// So the first live_apply after a build reads back where each pane sits without its offset (base), and every
// live_apply puts the panes of the new slots at their base, the others far below and invisible, and runs the
// screen's layout pass again; the pane offsets (+0x34 the translation's y, +0x58 the flags: bit 0 visible, bit 4 the
// matrix to update) are nn::ui2d::Pane's.
#define MAX_BUTTONS 1024
typedef struct {
    uint64_t pane;
    float base;
    uint8_t visible;
} Slot;
static Slot g_slot[4][MAX_BUTTONS];   // by ButtonType and the index among the buttons of that type
static uint32_t g_game_slots;         // the screen's slots of the game's own items (the shown ones)
static int g_in_apply;

static float rdf(uint64_t a) { float v; memcpy(&v, (const void *)(uintptr_t)a, 4); return v; }
static void wrf(uint64_t a, float v) { memcpy((void *)(uintptr_t)a, &v, 4); }

static uint64_t slot_object(uint64_t s, uint32_t kind, uint32_t index) {
    static const uint32_t arrays[4] = {0x1b0, 0x1c0, 0, 0x1d0};
    if (kind == 2) return rd64(s + 0x1a8);
    if (kind > 3 || index >= rd32(s + arrays[kind])) return 0;
    return rd64(rd64(s + arrays[kind] + 8) + 8ull * index);
}

static float pane_height(Cpu *c, uint64_t pane, uint64_t name) {
    uint64_t p = pane ? rt_call(c, G_PANE_FIND, 2, pane, name) : 0;
    return p ? rdf(p + 0x54) : 0.0f;
}

// Reads back each slot pane's base from the layout the screen made: the same walk as main+0x218c2c4.
static int live_capture(Cpu *c, uint64_t s) {
    memset(g_slot, 0, sizeof g_slot);
    uint32_t n = rd32(s + 0x1e0);
    uint64_t tab = rd64(s + 0x1e8);
    if (!n || !tab || n < (uint32_t)n_rows) return 0;
    g_game_slots = n - (uint32_t)n_rows;   // every port row is shown (CheckGameData 0)
    float space = pane_height(c, rd64(s + 0x28), G_NAME_BTN_SPACE);
    float sep = pane_height(c, rd64(s + 0x28), G_NAME_SEP_WIDTH);
    float y = rdf(s + 0x1fc), scroll = rdf(s + 0x200);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t kind = rd32(tab + 8ull * i), index = rd32(tab + 8ull * i + 4);
        if (kind > 3) {   // the layout pass places nothing for these but still steps by the spacing
            y -= space;
            continue;
        }
        uint64_t o = slot_object(s, kind, index), pane = 0;
        float at;
        if (kind == 3) {
            y -= sep;
            at = y + sep * 0.5f;
            pane = o ? rd64(o + 0x18) : 0;
        } else {
            float h = o ? pane_height(c, rd64(o + 0x20), G_NAME_BTN_WIDTH) : 0.0f;
            y -= h;
            at = y + h * 0.5f;
            pane = o && rd64(o + 0x20) ? rd64(rd64(o + 0x20) + 0x18) : 0;
        }
        y -= space;
        if (pane && index < MAX_BUTTONS) {
            Slot *sl = &g_slot[kind][index];
            sl->pane = pane;
            sl->base = rdf(pane + 0x34) - at - scroll;
            sl->visible = *(uint8_t *)(uintptr_t)(pane + 0x58) & 1;
        }
    }
    return 1;
}

static void pane_put(const Slot *sl, float y, int visible) {
    uint8_t *flags = (uint8_t *)(uintptr_t)(sl->pane + 0x58);
    wrf(sl->pane + 0x34, y);
    *flags = (uint8_t)((*flags & ~1u) | (visible ? 1u : 0u) | 0x10u);
}

// Shows the current page in the screen s: the list, the slots, the panes, the layout; then binds the buttons again
// unless the caller is about to (the open pass and the rebind pass bind right after their count call).
static void live_apply(Cpu *c, uint64_t s, int bind) {
    if (!s || !g_list || !g_items || g_in_apply) return;
    g_in_apply = 1;
    plat_mutex_lock(&g_lock);
    int ok = 1;
    if (g_fresh) {
        ok = live_capture(c, s);
        g_fresh = 0;
    }
    uint64_t tab = rd64(s + 0x1e8);
    if (ok && tab) {
        g_page = g_page_next;
        uint32_t k = fill_list(g_list, 0);
        // the slots: the game's as built, then the page's rows, each type numbered on from the game's
        uint32_t next[4] = {0, 0, 0, 0};
        for (uint32_t i = 0; i < g_game_slots; i++) {
            uint32_t kind = rd32(tab + 8ull * i), index = rd32(tab + 8ull * i + 4);
            if (kind < 4 && index + 1 > next[kind]) next[kind] = index + 1;
        }
        uint8_t used[4][MAX_BUTTONS];
        memset(used, 0, sizeof used);
        for (uint32_t i = 0; i < g_game_slots; i++) {
            uint32_t kind = rd32(tab + 8ull * i), index = rd32(tab + 8ull * i + 4);
            if (kind < 4 && index < MAX_BUTTONS) used[kind][index] = 1;
        }
        uint32_t n = g_game_slots;
        for (uint32_t j = g_game_n; j < k; j++) {
            uint32_t kind = (uint32_t)rows[g_item_row[j - g_game_n]].kind;
            uint32_t index = kind == 2 ? 0 : next[kind]++;
            wr32(tab + 8ull * n, kind);
            wr32(tab + 8ull * n + 4, index);
            if (index < MAX_BUTTONS) used[kind][index] = 1;
            n++;
        }
        wr32(s + 0x1e0, n);
        // the panes: the used ones at their base (the layout pass adds their offsets), the others out of sight
        for (int kind = 0; kind < 4; kind++)
            for (int i = 0; i < MAX_BUTTONS; i++) {
                const Slot *sl = &g_slot[kind][i];
                if (!sl->pane) continue;
                if (used[kind][i]) pane_put(sl, sl->base, sl->visible);
                else pane_put(sl, sl->base - 100000.0f, 0);
            }
        rt_log("game menu: page %d shown at once: %u slots, %u of the port's", g_page, n, n - g_game_slots);
    }
    plat_mutex_unlock(&g_lock);
    if (ok && tab) {
        rt_call(c, G_SCREEN_LAYOUT, 1, s);
        if (bind) rt_call(c, G_SCREEN_REBIND, 1, s);
    } else {
        rt_log("game menu: the screen's slots do not match the list; the page shows when Options opens again");
    }
    g_in_apply = 0;
}

// A page picked in the page row (live): the screen scrolls to the focused row itself once the selection returns
// (main+0x218cd84 from its input pass).
static void show_page(Cpu *c) {
    if (g_screen) live_apply(c, g_screen, 1);
}

#define SITE_FOCUS G(0x218d120ull)   // the focus pass's call (main+0x218d0cc): the screen in x20, the focused node in x19
#define G_TOGGLE_NODE G(0x212c7acull)   // (toggle) -> its focus node, as the screen's passes compare them
#define G_SELECT_NODE G(0x212c1d0ull)   // (selection) -> the same
// Diagnostics of live paging: which slot the newly focused node belongs to, and the selection's state there.
static void focus_log(Cpu *c, uint64_t s, uint64_t node) {
    if (!s || s != g_screen) return;
    uint32_t n = rd32(s + 0x1e0);
    uint64_t tab = rd64(s + 0x1e8);
    for (uint32_t i = 0; i < n && tab; i++) {
        uint32_t kind = rd32(tab + 8ull * i), index = rd32(tab + 8ull * i + 4);
        if (kind > 1) continue;
        uint64_t o = slot_object(s, kind, index);
        if (o && rt_call(c, kind ? G_SELECT_NODE : G_TOGGLE_NODE, 1, o) == node) {
            if (kind == 1)
                rt_log("game menu: focus on slot %u, selection %u: type %u choice %u item +8 %u key %#x", i, index,
                       rd32(o + 0x48), rd32(o + 0x4c), rd32(o + 0x50), rd32(o + 0x54));
            else
                rt_log("game menu: focus on slot %u, toggle %u: type %d", i, index, (int)rd32(o + 0x2c));
            return;
        }
    }
    rt_log("game menu: focus on a node in no slot (%#llx), %u slots", (unsigned long long)node, n);
}
static void host_list(Cpu *c) {
    // rt_call leaves the caller-saved registers as the called function left them, so the list and the screen are
    // read before live_apply calls the screen's passes
    uint64_t site = c->x[30] - 4, list = c->x[0];
    if (site == SITE_BUILDER) g_screen = c->x[20], g_list = list;
    extend(list, site == SITE_BUILDER);
    if (site == SITE_BUILDER) g_fresh = live_mode();
    // the first count call of this screen after it placed its buttons (the layout pass set the scroll bar, +0x208)
    uint64_t s = site == SITE_SETUP || site == SITE_REBIND ? c->x[19] : site == SITE_FOCUS ? c->x[20] : 0;
    if (site == SITE_FOCUS && live_mode()) focus_log(c, s, c->x[19]);
    if (g_fresh && !g_in_apply && s && s == g_screen && rd64(s + 0x208))
        live_apply(c, s, site == SITE_FOCUS);
    c->x[0] = rt_call(c, G_LIST_COUNT, 1, list);
}

// ---- texts: UTF-16 copies in guest memory, one per label, renewed when the text changes (another language)
typedef struct {
    char label[16];
    uint32_t hash;
    uint64_t text;
    uint32_t len;
} Text;
static Text texts[4096];
static int n_texts;

static uint32_t fnv(const char *s) {
    uint32_t h = 2166136261u;
    for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    return h;
}

static uint64_t utf16(const char *s, uint32_t *len) {
    size_t n = strlen(s);
    uint16_t *out = mem_kernel_alloc((n + 1) * 2, 16);
    if (!out) return 0;
    size_t k = 0;
    for (const uint8_t *p = (const uint8_t *)s; *p;) {
        uint32_t cp = *p++;
        if (cp >= 0xc0) {
            int more = cp >= 0xf0 ? 3 : cp >= 0xe0 ? 2 : 1;
            cp &= 0x3f >> more;
            for (; more && (*p & 0xc0) == 0x80; more--) cp = cp << 6 | (*p++ & 0x3f);
        }
        if (cp >= 0x10000) {
            cp -= 0x10000;
            out[k++] = (uint16_t)(0xd800 + (cp >> 10));
            out[k++] = (uint16_t)(0xdc00 + (cp & 0x3ff));
        } else {
            out[k++] = (uint16_t)cp;
        }
    }
    out[k] = 0;
    *len = (uint32_t)k;
    return (uint64_t)(uintptr_t)out;
}

static const Text *text_for(const char *label, const char *s) {
    uint32_t h = fnv(s);
    plat_mutex_lock(&g_lock);
    Text *t = NULL;
    for (int i = 0; i < n_texts && !t; i++)
        if (!strcmp(texts[i].label, label)) t = &texts[i];
    if (!t && n_texts < (int)(sizeof texts / sizeof *texts)) {
        t = &texts[n_texts++];
        snprintf(t->label, sizeof t->label, "%s", label);
        t->text = 0;
    }
    if (t && (!t->text || t->hash != h)) {
        t->text = utf16(s, &t->len);
        t->hash = h;
    }
    plat_mutex_unlock(&g_lock);
    return t && t->text ? t : NULL;
}

// The text of one of the port's labels, NULL for the game's own. The game names a row's texts by its OptionType t:
// "10%02d" the label, "10%02d_%02d" a choice, "%04d" the description; the port's types run past 99, so a label is "10"
// and two or three digits, and a description four digits that start with 0.
static const char *port_text(const char *label, char *buf, size_t n) {
    int a = -1, b = -1;
    char tail;
    size_t len = strlen(label);
    if (len >= 4 && len <= 5 && !strncmp(label, "10", 2) && sscanf(label + 2, "%3d%c", &a, &tail) == 1) {
        const Row *r = row_of_type(a);
        return r ? (r->label_s ? r->label_s : menu_text(r->label)) : NULL;
    }
    if (!strncmp(label, "10", 2) && sscanf(label + 2, "%3d_%2d%c", &a, &b, &tail) == 2) {
        const Row *r = row_of_type(a);
        if (!r || b < 0 || b >= r->n) return NULL;
        if (r->bind) {
            if (b == 1) return "Press a key or button...";
            bind_text(r->arg, buf, n);
            return buf;
        }
        return r->names[b] ? menu_text(r->names[b]) : r->lit[b];
    }
    if (len == 4 && label[0] == '0' && sscanf(label, "%4d%c", &a, &tail) == 1) {
        const Row *r = row_of_type(a);
        return r ? desc_of(r, buf, n) : NULL;
    }
    return NULL;
}

static void host_msg(Cpu *c) {
    uint64_t handle = c->x[0];
    const char *archive = (const char *)(uintptr_t)rd64(c->x[1]);
    const char *label = (const char *)(uintptr_t)rd64(c->x[2]);
    if (archive && label && !strcmp(archive, "LayoutMsg/SystemOption_00")) {
        char buf[1024];
        const char *s = port_text(label, buf, sizeof buf);
        if (s) {
            const Text *t = text_for(label, s);
            if (t) {   // the handle as the game's lookup fills it: the text and its length in UTF-16 units
                wr64(handle, t->text);
                wr32(handle + 8, t->len);
                c->x[0] = 1;
                return;
            }
        }
    }
    c->x[0] = rt_call(c, G_MSG_GET, 4, c->x[0], c->x[1], c->x[2], c->x[3]);
}

// ---- values
static void host_get_bool(Cpu *c) {   // (mgr, bool *out, ctx, key)
    Row *r = row_of_key((uint32_t)c->x[3]);
    if (!r) {
        c->x[0] = rt_call(c, G_GET_BOOL, 4, c->x[0], c->x[1], c->x[2], c->x[3]);
        return;
    }
    *(uint8_t *)(uintptr_t)c->x[1] = (uint8_t)(toggle_now(r) != 0);
    c->x[0] = 1;
}

static void host_set_bool(Cpu *c) {   // (mgr, value, ctx, key)
    Row *r = row_of_key((uint32_t)c->x[3]);
    if (!r) {
        c->x[0] = rt_call(c, G_SET_BOOL, 4, c->x[0], c->x[1], c->x[2], c->x[3]);
        return;
    }
    toggle_set(r, (c->x[1] & 0xff) != 0);
    c->x[0] = 1;
}

// The hashes of the ChoiceType names the selection rows compare (the port's choice i is the value i)
static uint32_t g_hash[N_CHOICE_NAMES];
static int g_hashed;
static void hashes(Cpu *c) {
    if (g_hashed) return;
    for (int i = 0; i < N_CHOICE_NAMES; i++) g_hash[i] = (uint32_t)rt_call(c, G_NAME_HASH, 2, rd64(G_CHOICE_NAMES + 8ull * i), 0ull);
    g_hashed = 1;
}

static void host_get_enum(Cpu *c) {   // (mgr, u32 *out, ctx, key)
    Row *r = row_of_key((uint32_t)c->x[3]);
    if (!r) {
        c->x[0] = rt_call(c, G_GET_ENUM, 4, c->x[0], c->x[1], c->x[2], c->x[3]);
        return;
    }
    uint64_t out = c->x[1];   // before hashes(): its calls into the game change the registers
    hashes(c);
    wr32(out, g_hash[choice_now(r)]);
    c->x[0] = 1;
}

static void host_set_enum(Cpu *c) {   // (mgr, hash, ctx, key)
    Row *r = row_of_key((uint32_t)c->x[3]);
    if (!r) {
        c->x[0] = rt_call(c, G_SET_ENUM, 4, c->x[0], c->x[1], c->x[2], c->x[3]);
        return;
    }
    uint32_t want = (uint32_t)c->x[1];
    hashes(c);
    int found = -1;
    for (int i = 0; i < r->n; i++)
        if (g_hash[i] == want) {
            found = i;
            choice_set(r, i);
            if (r->get == page_get && live_mode()) show_page(c);
            break;
        }
    if (r->get == page_get) rt_log("game menu: the page row asks for choice %d (hash %#x), page %d", found, want, g_page);
    c->x[0] = 1;
}

__attribute__((constructor)) static void game_menu_register(void) {
    rt_register_host(HOST_LIST, host_list);
    rt_register_host(HOST_MSG, host_msg);
    rt_register_host(HOST_GET_BOOL, host_get_bool);
    rt_register_host(HOST_SET_BOOL, host_set_bool);
    rt_register_host(HOST_GET_ENUM, host_get_enum);
    rt_register_host(HOST_SET_ENUM, host_set_enum);
}
#endif
