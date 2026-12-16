// The port's rows of the game's options screen (game_menu.c includes this once): the F1 menu's tabs (ui/menu.cpp) as
// pages, picked in the page row that follows the game's own rows: Graphics, Game, Controls, Advanced, Mods and Cheats.
// What a row of the game cannot show stays in the F1 menu: the graphics card list, key bindings, amiibo files, thread
// counts and file paths, the mods' order.
//
// The game's rows are a switch (two values) or a selection between arrows that stops at both ends; a setting with a
// range (a slider in the F1 menu) becomes a selection over at most MAX_CHOICES steps of it.
#pragma once

enum { ROW_TOGGLE = 0, ROW_CHOICE = 1, ROW_SEPARATOR = 3 };   // the game's ButtonType values
enum { PAGE_GRAPHICS, PAGE_GAME, PAGE_CONTROLS, PAGE_ADVANCED, PAGE_MODS, PAGE_CHEATS, PAGE_COUNT };
typedef struct Row Row;
struct Row {
    int kind;
    int page;               // PAGE_*; -1 shown on every page (the page row)
    const char *key;        // the cfg setting; NULL for a row with its own reader (get) and writer (set)
    const char *fallback;   // the setting that applies while key is unset (the sticks' dead zones), or NULL
    UiTextId label, desc;
    const char *label_s, *desc_s;   // literal texts in place of label and desc (a setting the catalog lacks, a mod)
    const char *def;                // the value while key is unset, for a setting without a cfg_meta row
    int (*get)(const Row *r);       // the toggle's state or the choice's index, for a row without key
    void (*set)(const Row *r, int v);
    int arg;                        // the mod's or the cheat's index, the binding's action
    int bind;                       // a binding row: its choices' texts come from the bindings (bind_text)
    int n;                            // choices
    const char *vals[MAX_CHOICES];    // "" unsets the key (the automatic choice)
    UiTextId names[MAX_CHOICES];      // catalog names, or 0 with the text in lit
    char lit[MAX_CHOICES][32];
    char val_buf[MAX_CHOICES][16];
    char desc_buf[192];
};

static Row rows[400];   // with the page row, the separators and the binding rows
static int n_rows;
static int g_page, g_page_next;   // the page the list shows, the one the page row picked (game_menu.c extend)
static int g_cur_page;            // the page rows_init is filling

static Row *add(int kind, const char *key, UiTextId label, UiTextId desc) {
    static Row skipped;   // a key this build's settings lack: cfg_value would stop the game, so the row is left out
    if (n_rows >= (int)(sizeof rows / sizeof *rows) || (key && !cfg_meta(key))) {
        memset(&skipped, 0, sizeof skipped);
        return &skipped;
    }
    Row *r = &rows[n_rows++];
    memset(r, 0, sizeof *r);
    r->kind = kind, r->key = key, r->label = label, r->desc = desc, r->page = g_cur_page;
    return r;
}
// A row whose texts and default are its own: a setting without a cfg_meta row, a mod, a cheat
static Row *add_own(int kind, const char *key, const char *label, const char *desc, const char *def) {
    if (n_rows >= (int)(sizeof rows / sizeof *rows)) return add(kind, NULL, 0, 0);
    Row *r = &rows[n_rows++];
    memset(r, 0, sizeof *r);
    r->kind = kind, r->key = key, r->label_s = label, r->desc_s = desc, r->def = def, r->page = g_cur_page;
    return r;
}
static void separator(void) {
    if (n_rows && rows[n_rows - 1].kind == ROW_SEPARATOR && rows[n_rows - 1].page == g_cur_page) return;
    add(ROW_SEPARATOR, NULL, 0, 0);
}
static void toggle(const char *key, UiTextId label, UiTextId desc) { add(ROW_TOGGLE, key, label, desc); }

// A choice over the key's cfg_meta values ("a|b|c"), names in their order; a key without a fixed default has the
// automatic choice (unset) first, as opt_choice shows it.
static void meta_choice(const char *key, UiTextId label, UiTextId desc, const UiTextId *names, int n) {
    const CfgMeta *m = cfg_meta(key);
    if (!m || !m->values) return;
    Row *r = add(ROW_CHOICE, key, label, desc);
    int k = 0;
    if (!*m->def && k < n) r->vals[k] = "", r->names[k] = names[k], k++;
    for (const char *p = m->values; *p && k < n && k < MAX_CHOICES; k++) {
        const char *e = strchr(p, '|');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len >= sizeof r->val_buf[k]) len = sizeof r->val_buf[k] - 1;
        memcpy(r->val_buf[k], p, len);
        r->val_buf[k][len] = 0;
        r->vals[k] = r->val_buf[k], r->names[k] = names[k];
        p = e ? e + 1 : p + len;
    }
    r->n = k;
}

// A choice over values the row lists, named by catalog ids (an id of 0: by texts, else the value itself)
static void list_choice(const char *key, UiTextId label, UiTextId desc, int n, const char *const *vals,
                        const UiTextId *ids, const char *const *texts) {
    Row *r = add(ROW_CHOICE, key, label, desc);
    r->n = n > MAX_CHOICES ? MAX_CHOICES : n;
    for (int i = 0; i < r->n; i++) {
        r->vals[i] = vals[i];
        if (ids && ids[i]) r->names[i] = ids[i];
        else snprintf(r->lit[i], sizeof r->lit[i], "%s", texts ? texts[i] : vals[i]);
    }
}

// Numbers: lo..hi in steps, or the n_list values of list; each named by fmt
static void numbers(const char *key, UiTextId label, UiTextId desc, double lo, double hi, double step, const char *fmt,
                    const double *list, int n_list) {
    Row *r = add(ROW_CHOICE, key, label, desc);
    int n = list ? n_list : (int)((hi - lo) / step + 1.5);
    for (int k = 0; k < n && k < MAX_CHOICES; k++, r->n++) {
        double v = list ? list[k] : lo + step * k;
        snprintf(r->val_buf[k], sizeof r->val_buf[k], "%g", v);
        r->vals[k] = r->val_buf[k];
        snprintf(r->lit[k], sizeof r->lit[k], fmt, v);
    }
}
#define NUMS(key, label, desc, fmt, ...)                                                                              \
    do {                                                                                                              \
        static const double l_[] = {__VA_ARGS__};                                                                     \
        numbers(key, label, desc, 0, 0, 0, fmt, l_, (int)(sizeof l_ / sizeof *l_));                                   \
    } while (0)

// ---- rows with their own reader and writer: the page row, the mods, the cheats
static const char *const PAGE_NAMES[PAGE_COUNT] = {"Graphics", "Game", "Controls", "Advanced", "Mods", "Cheats"};
static int page_get(const Row *r) { return g_page_next; }
static void page_set(const Row *r, int v) { g_page_next = v >= 0 && v < PAGE_COUNT ? v : 0; }

static int mod_get(const Row *r) {
    const ModInfo *m = mods_at(r->arg);
    return m && m->enabled;
}
static void mod_set(const Row *r, int on) {
    mods_set_enabled(r->arg, on);
    if (!cfg_save()) rt_log("game menu: could not write totk.ini; the mod switch holds for this session");
}
static int cheat_get(const Row *r) { return cheats_on(r->arg); }
static void cheat_set(const Row *r, int on) {
    cheats_set(r->arg, on);
    if (!cfg_save()) rt_log("game menu: could not write totk.ini; the cheat switch holds for this session");
}

// ---- key binding rows (Controls page): one selection per action. Its first choice shows the action's keys and
// gamepad button; moving to the second ("Press a key or button") starts a capture on a thread of its own, the way the
// F1 menu's capture window waits (ui/binds_page.cpp capture_window): the next key or gamepad button pressed within
// BIND_SECONDS becomes the action's first key or its gamepad button, Esc or the timeout leaves it. Moving back to the
// first choice shows the new binding. The game's menu sees the press too, so a key the menu uses (Esc, Backspace)
// also acts there.
#define BIND_SECONDS 5
static volatile int g_bind_action = -1;   // the action whose capture runs, -1 none
static volatile int g_bind_done = -1;     // the action whose capture ended since its row was last read

static void bind_key_label(int k, char *buf, size_t n) {
    if (k == KEY_NONE) { snprintf(buf, n, "-"); return; }
    if (k >= KEY_SPACE && k <= KEY_PAGEDOWN) { snprintf(buf, n, "%s", menu_text((UiTextId)(UI_KEY_SPACE + (k - KEY_SPACE)))); return; }
    const char *name = input_key_name(k);
    snprintf(buf, n, "%s", name ? name : "?");
    for (char *q = buf; *q; q++)
        if (*q >= 'a' && *q <= 'z') *q = (char)(*q - 'a' + 'A');
}

static int bind_layout(void) {
    int l = input_pad_layout();
    return l >= 0 ? l : input_pad_layout_pick(cfg_value("TOTK_PAD_LAYOUT"), 0);
}

// The action's keys and its gamepad button as the first choice shows them: "W / Up · Stick" style
static void bind_text(int a, char *buf, size_t n) {
    InputMap m;
    input_map_snapshot(&m);
    uint8_t k[INPUT_BINDING_MAX], pd[INPUT_PAD_BINDING_MAX];
    int nk = input_map_keys_of(&m, a, k, INPUT_BINDING_MAX);
    int np = a < B_SL_LEFT ? input_map_pads_of(&m, a, bind_layout(), pd, INPUT_PAD_BINDING_MAX) : 0;
    char k0[32] = "-", k1[32] = "", p0[32] = "";
    if (nk > 0) bind_key_label(k[0], k0, sizeof k0);
    if (nk > 1) bind_key_label(k[1], k1, sizeof k1);
    if (np > 0 && pd[0] >= PAD_SOUTH && pd[0] < PAD_COUNT)
        snprintf(p0, sizeof p0, "%s", menu_text((UiTextId)(UI_PAD_SOUTH + (pd[0] - PAD_SOUTH))));
    snprintf(buf, n, "%s%s%s%s%s", k0, k1[0] ? " / " : "", k1, p0[0] ? " · " : "", p0);
}

// Writes the bind_ line of every action whose line for m differs from totk.ini's, as binds_page.cpp write_lines does
static void bind_write(const InputMap *m) {
    for (int a = 0; a < ACTION_COUNT; a++) {
        char var[40], line[256];
        snprintf(var, sizeof var, "TOTK_BIND_%s", input_action_name(a));
        input_map_line(m, a, line, sizeof line);
        const char *now = cfg_get(var);
        if (!strcmp(line, now ? now : "")) continue;
        if (line[0]) cfg_set(var, line);
        else {
            const char *k = var + 5;
            cfg_reset(&k, 1);
        }
        rt_log("game menu: bind_%s = %s", input_action_name(a), line[0] ? line : "(default)");
    }
    if (!cfg_save()) rt_log("game menu: could not write totk.ini; the binding holds for this session");
}

static void bind_thread(void *arg) {
    int a = (int)(intptr_t)arg, id = 0;
    input_capture(1, &id);   // what is held now (the arrow or click that started it) is the start
    uint64_t end = plat_now_ns() + BIND_SECONDS * 1000000000ull;
    while (plat_now_ns() < end) {
        int got = input_capture(0, &id);
        if (got == INPUT_CAPTURE_CANCEL) break;
        if (got == INPUT_CAPTURE_KEY || (got == INPUT_CAPTURE_PAD && a < B_SL_LEFT)) {
            InputMap m;
            input_map_snapshot(&m);
            if (got == INPUT_CAPTURE_KEY) input_map_set_key(&m, a, 0, id);
            else input_map_set_pad(&m, a, bind_layout(), id);
            bind_write(&m);
            break;
        }
        plat_sleep_ns(10000000ull);
    }
    g_bind_done = a;
    g_bind_action = -1;
}

static int bind_get(const Row *r) { return g_bind_action == r->arg ? 1 : 0; }
static void bind_set(const Row *r, int v) {
    if (v != 1 || g_bind_action >= 0) return;
    g_bind_action = r->arg;
    if (!plat_thread_spawn(bind_thread, (void *)(intptr_t)r->arg, "menu bind", 0)) g_bind_action = -1;
}

static void bind_rows(void) {
    static const int order[] = {B_A, B_B, B_X, B_Y, B_L, B_R, B_ZL, B_ZR, B_STICK_L, B_STICK_R, B_PLUS, B_MINUS,
                                B_UP, B_DOWN, B_LEFT, B_RIGHT, B_SL_UP, B_SL_DOWN, B_SL_LEFT, B_SL_RIGHT,
                                B_SR_UP, B_SR_DOWN, B_SR_LEFT, B_SR_RIGHT, B_SHAKE};
    for (size_t i = 0; i < sizeof order / sizeof *order; i++) {
        int a = order[i];
        Row *r = add_own(ROW_CHOICE, NULL, menu_text((UiTextId)(UI_BIND_A + a)),
                         "Move right, then press the key or gamepad button for this action within 5 seconds. Move "
                         "left to see it. Esc cancels. Second keys stay in the F1 menu.",
                         NULL);
        r->get = bind_get, r->set = bind_set, r->arg = a, r->n = 2, r->bind = 1;
    }
}

static void rows_init(void) {
    // The page row, after a separator from the game's own rows
    g_cur_page = -1;
    separator();
    {
        Row *r = add_own(ROW_CHOICE, NULL, "PC settings",
                         live_mode() ? "Which page of the port's settings follows."
                                     : "Which page of the port's settings follows. Close Options and open it again to "
                                       "see the page you picked.",
                         NULL);
        r->get = page_get, r->set = page_set, r->n = PAGE_COUNT;
        for (int i = 0; i < PAGE_COUNT; i++) snprintf(r->lit[i], sizeof r->lit[i], "%s", PAGE_NAMES[i]);
    }

    // Graphics: the Screen tab (ui/menu.cpp tab_screen), the graphics card list left out
    g_cur_page = PAGE_GRAPHICS;
    separator();
    toggle("TOTK_FULLSCREEN", UI_MENU_FULLSCREEN, UI_MENU_FULLSCREEN_DESC);
    {
        static const char *const v[] = {"1280x720", "1600x900", "1920x1080", "2560x1440", "3200x1800", "3840x2160"};
        static const char *const t[] = {"1280 × 720", "1600 × 900", "1920 × 1080", "2560 × 1440", "3200 × 1800",
                                        "3840 × 2160"};
        list_choice("TOTK_WINDOW_SIZE", UI_MENU_WINDOW_SIZE, UI_MENU_WINDOW_SIZE_DESC, 6, v, NULL, t);
    }
    static const UiTextId present[] = {UI_MENU_PRESENT_MAILBOX, UI_MENU_PRESENT_VSYNC, UI_MENU_PRESENT_IMMEDIATE};
    meta_choice("TOTK_VK_PRESENT", UI_MENU_PRESENT, UI_MENU_PRESENT_DESC, present, 3);
    static const UiTextId perf[] = {UI_MENU_PERF_OFF, UI_MENU_PERF_FPS, UI_MENU_PERF_FULL};
    meta_choice("TOTK_PERF_OVERLAY", UI_MENU_PERF_OVERLAY, UI_MENU_PERF_OVERLAY_DESC, perf, 3);
    {
        static const char *const v[] = {"1280x720", "1600x900", "1920x1080", "2560x1440", "3200x1800", "3840x2160",
                                        "2560x1080", "3440x1440", "3840x1600", "5120x2160", "1280x800", "1680x1050",
                                        "1920x1200", "2560x1600"};
        enum { N = sizeof v / sizeof *v };
        static char t[N][32];
        static const char *tp[N];
        for (int i = 0; i < N; i++) {
            int w = 0, h = 0;
            sscanf(v[i], "%dx%d", &w, &h);
            snprintf(t[i], sizeof t[i], "%d × %d", w, h);   // U+00D7, the multiplication sign
            tp[i] = t[i];
        }
        list_choice("TOTK_OUTPUT_RES", UI_MENU_OUTPUT_RES, UI_MENU_OUTPUT_RES_DESC, N, v, NULL, tp);
    }
    {
        static const char *const v[] = {"game", "50", "67", "75", "100", "125", "150", "200"};
        static const UiTextId id[] = {UI_MENU_RENDER_SCALE_GAME, 0, 0, 0, 0, 0, 0, 0};
        static const char *const t[] = {"", "50 %", "67 %", "75 %", "100 %", "125 %", "150 %", "200 %"};
        list_choice("TOTK_RENDER_SCALE", UI_MENU_RENDER_SCALE, UI_MENU_RENDER_SCALE_DESC, 8, v, id, t);
    }
    toggle("TOTK_DYNAMIC_RES", UI_MENU_DYNAMIC_RES, UI_MENU_DYNAMIC_RES_DESC);
    {
        static const char *const v[] = {"off", "dlss", "fsr3", "fsr4"};
        static const UiTextId id[] = {UI_MENU_SCENE_UPSCALER_OFF, UI_MENU_SCENE_UPSCALER_DLSS,
                                      UI_MENU_SCENE_UPSCALER_FSR3, UI_MENU_SCENE_UPSCALER_FSR4};
        list_choice("TOTK_SCENE_UPSCALER", UI_MENU_SCENE_UPSCALER, UI_MENU_SCENE_UPSCALER_DESC, 4, v, id, NULL);
    }
    static const UiTextId dlss[] = {UI_MENU_DLSS_DLAA, UI_MENU_DLSS_QUALITY, UI_MENU_DLSS_BALANCED,
                                    UI_MENU_DLSS_PERFORMANCE, UI_MENU_DLSS_ULTRA};
    meta_choice("TOTK_DLSS", UI_MENU_DLSS, UI_MENU_DLSS_DESC, dlss, 5);
    numbers("TOTK_FSR_SHARPNESS", UI_MENU_FSR_SHARPNESS, UI_MENU_FSR_SHARPNESS_DESC, 0, 100, 10, "%.0f %%", NULL, 0);
    static const UiTextId up[] = {UI_MENU_UPSCALER_FSR, UI_MENU_UPSCALER_BILINEAR};
    meta_choice("TOTK_UPSCALER", UI_MENU_UPSCALER, UI_MENU_UPSCALER_DESC, up, 2);
    numbers("TOTK_SHARPNESS", UI_MENU_SHARPNESS, UI_MENU_SHARPNESS_DESC, 0, 100, 10, "%.0f %%", NULL, 0);
    static const UiTextId reflex[] = {UI_MENU_REFLEX_OFF, UI_MENU_REFLEX_AUTO, UI_MENU_REFLEX_ON, UI_MENU_REFLEX_BOOST};
    meta_choice("TOTK_REFLEX", UI_MENU_REFLEX, UI_MENU_REFLEX_DESC, reflex, 4);
    toggle("TOTK_FXAA", UI_MENU_FXAA, UI_MENU_FXAA_DESC);
    separator();   // view and detail
    numbers("TOTK_FOV", UI_MENU_FOV, UI_MENU_FOV_DESC, 70, 140, 5, "%.0f %%", NULL, 0);
    {
        Row *r = add_own(ROW_CHOICE, "TOTK_DRAW_DISTANCE", "Draw distance",
                         "How far away enemies, animals, NPCs and objects are drawn and loaded, in percent of the "
                         "game's. Higher costs CPU time.",
                         "100");
        static const char *const v[] = {"100", "125", "150", "175", "200"};
        r->n = 5;
        for (int i = 0; i < r->n; i++) r->vals[i] = v[i], snprintf(r->lit[i], sizeof r->lit[i], "%s %%", v[i]);
    }
    {
        static const char *const v[] = {"50", "100", "150", "200", "300", "400"};
        static const char *const t[] = {"31 m (0.5x)", "62 m (1x)", "94 m (1.5x)", "125 m (2x)", "188 m (3x)",
                                        "250 m (4x)"};
        list_choice("TOTK_GRASS_RANGE", UI_MENU_GRASS_RANGE, UI_MENU_GRASS_RANGE_DESC, 6, v, NULL, t);
    }
    toggle("TOTK_LOD_STEADY", UI_MENU_LOD_STEADY, UI_MENU_LOD_STEADY_DESC);
    {
        static const char *const v[] = {"game", "2", "4", "8", "16"};
        static const UiTextId id[] = {UI_MENU_ANISO_GAME, 0, 0, 0, 0};
        static const char *const t[] = {"", "2x", "4x", "8x", "16x"};
        list_choice("TOTK_ANISO", UI_MENU_ANISO, UI_MENU_ANISO_DESC, 5, v, id, t);
    }
    static const UiTextId aspect[] = {UI_MENU_ASPECT_FIT, UI_MENU_ASPECT_STRETCH};
    meta_choice("TOTK_ASPECT", UI_MENU_ASPECT, UI_MENU_ASPECT_DESC, aspect, 2);
    separator();   // shadows
    {
        static const char *const v[] = {"game", "256", "512", "768", "1024", "1536", "2048"};
        static const UiTextId id[] = {UI_MENU_SHADOW_RES_GAME, 0, 0, 0, 0, 0, 0};
        list_choice("TOTK_SHADOW_RES", UI_MENU_SHADOW_RES, UI_MENU_SHADOW_RES_DESC, 7, v, id, NULL);
    }
    {
        static const char *const v[] = {"1", "2", "3", "4"};
        static const char *const t[] = {"960 (1x)", "1920 (2x)", "2880 (3x)", "3840 (4x)"};
        list_choice("TOTK_SHADOW_SCALE", UI_MENU_SHADOW_SCALE, UI_MENU_SHADOW_SCALE_DESC, 4, v, NULL, t);
    }
    {
        static const char *const v[] = {"100", "150", "200", "300"};
        static const char *const t[] = {"160 m (1x)", "240 m (1.5x)", "320 m (2x)", "480 m (3x)"};
        list_choice("TOTK_SHADOW_RANGE", UI_MENU_SHADOW_RANGE, UI_MENU_SHADOW_RANGE_DESC, 4, v, NULL, t);
    }
    numbers("TOTK_PCSS", UI_MENU_PCSS, UI_MENU_PCSS_DESC, 0, 200, 20, "%.0f %%", NULL, 0);
    numbers("TOTK_CONTACT_SHADOWS", UI_MENU_CONTACT_SHADOWS, UI_MENU_CONTACT_SHADOWS_DESC, 0, 100, 10, "%.0f %%", NULL,
            0);
#ifdef UI_MENU_HAS_REFLECTIONS
    separator();   // reflections and motion blur (this build's own settings)
    static const UiTextId water[] = {UI_MENU_REFLECTIONS_OFF, UI_MENU_WATER_REFLECTIONS_NATURAL,
                                     UI_MENU_WATER_REFLECTIONS_CLEAR};
    meta_choice("TOTK_WATER_REFLECTIONS", UI_MENU_WATER_REFLECTIONS, UI_MENU_WATER_REFLECTIONS_DESC, water, 3);
    static const UiTextId surface[] = {UI_MENU_REFLECTIONS_OFF, UI_MENU_SURFACE_REFLECTIONS_SOFT,
                                       UI_MENU_SURFACE_REFLECTIONS_SHARP};
    meta_choice("TOTK_SURFACE_REFLECTIONS", UI_MENU_SURFACE_REFLECTIONS, UI_MENU_SURFACE_REFLECTIONS_DESC, surface, 3);
    numbers("TOTK_MOTION_BLUR", UI_MENU_MOTION_BLUR, UI_MENU_MOTION_BLUR_DESC, 0, 200, 25, "%.0f %%", NULL, 0);
#endif
    separator();   // colour
    static const UiTextId color[] = {UI_MENU_COLOR_DEFAULT, UI_MENU_COLOR_VIVID, UI_MENU_COLOR_CLARITY,
                                     UI_MENU_COLOR_CUSTOM};
    meta_choice("TOTK_COLOR_PRESET", UI_MENU_COLOR_PRESET, UI_MENU_COLOR_PRESET_DESC, color, 4);
    numbers("TOTK_COLOR_BRIGHTNESS", UI_MENU_COLOR_BRIGHTNESS, UI_MENU_COLOR_BRIGHTNESS_DESC, -30, 30, 5, "%+.0f %%",
            NULL, 0);
    numbers("TOTK_COLOR_CONTRAST", UI_MENU_COLOR_CONTRAST, UI_MENU_COLOR_CONTRAST_DESC, 70, 150, 5, "%.0f %%", NULL, 0);
    numbers("TOTK_COLOR_SATURATION", UI_MENU_COLOR_SATURATION, UI_MENU_COLOR_SATURATION_DESC, 50, 200, 10, "%.0f %%",
            NULL, 0);
    numbers("TOTK_COLOR_GAMMA", UI_MENU_COLOR_GAMMA, UI_MENU_COLOR_GAMMA_DESC, 0.8, 1.2, 0.05, "%.2f", NULL, 0);
    separator();   // HDR
    toggle("TOTK_HDR", UI_MENU_HDR, UI_MENU_HDR_DESC);
    NUMS("TOTK_HDR_PEAK_NITS", UI_MENU_HDR_PEAK, UI_MENU_HDR_PEAK_DESC, "%.0f", 400, 600, 800, 1000, 1500, 2000, 3000,
         4000, 10000);
    NUMS("TOTK_HDR_GAME_NITS", UI_MENU_HDR_GAME, UI_MENU_HDR_GAME_DESC, "%.0f", 80, 100, 150, 200, 250, 300, 400, 500);
    NUMS("TOTK_HDR_UI_NITS", UI_MENU_HDR_UI, UI_MENU_HDR_UI_DESC, "%.0f", 80, 100, 150, 200, 250, 300, 400, 500);

    // Game (tab_game)
    g_cur_page = PAGE_GAME;
    separator();
    {
        static const char *const v[] = {"30", "40", "45", "60", "90", "120", "144", "display"};
        static const UiTextId id[] = {UI_MENU_FPS_30, UI_MENU_FPS_40,  UI_MENU_FPS_45,  UI_MENU_FPS_60,
                                      UI_MENU_FPS_90, UI_MENU_FPS_120, UI_MENU_FPS_144, UI_MENU_FPS_DISPLAY};
        list_choice("TOTK_FPS_LIMIT", UI_MENU_FPS_LIMIT, UI_MENU_FPS_LIMIT_DESC, 8, v, id, NULL);
    }
    static const UiTextId frame_gen[] = {UI_MENU_FRAME_GEN_OFF, UI_MENU_FRAME_GEN_FSR3};
    meta_choice("TOTK_FRAME_GEN", UI_MENU_FRAME_GEN, UI_MENU_FRAME_GEN_DESC, frame_gen, 2);
    toggle("TOTK_FRAME_QUEUE", UI_MENU_FRAME_QUEUE, UI_MENU_FRAME_QUEUE_DESC);
    {
        UiGameLang langs[16];
        int n = ui_text_game_langs(rt_game_version, langs, 16);
        static const char *v[17];
        static UiTextId id[17];
        v[0] = "", id[0] = UI_MENU_GAME_LANG_AUTO;
        for (int i = 0; i < n; i++) v[i + 1] = langs[i].code, id[i + 1] = langs[i].name;
        list_choice("TOTK_LANG", UI_MENU_GAME_LANG, UI_MENU_GAME_LANG_DESC, n + 1, v, id, NULL);
    }
    static const UiTextId mode[] = {UI_MENU_MODE_DOCKED, UI_MENU_MODE_HANDHELD};
    meta_choice("TOTK_OPERATION_MODE", UI_MENU_OPERATION_MODE, UI_MENU_OPERATION_MODE_DESC, mode, 2);
    toggle("TOTK_ASSUME_FOCUS", UI_MENU_ASSUME_FOCUS, UI_MENU_ASSUME_FOCUS_DESC);

    // Controls (tab_controls), key binding left out
    g_cur_page = PAGE_CONTROLS;
    separator();
    static const UiTextId layout[] = {UI_MENU_PAD_LAYOUT_AUTO, UI_MENU_PAD_LAYOUT_NINTENDO, UI_MENU_PAD_LAYOUT_XBOX};
    meta_choice("TOTK_PAD_LAYOUT", UI_MENU_PAD_LAYOUT, UI_MENU_PAD_LAYOUT_DESC, layout, 3);
    static const UiTextId prompts[] = {UI_MENU_PROMPTS_NINTENDO, UI_MENU_PROMPTS_XBOX, UI_MENU_PROMPTS_PLAYSTATION,
                                       UI_MENU_PROMPTS_PC};
    meta_choice("TOTK_PROMPTS", UI_MENU_PROMPTS, UI_MENU_PROMPTS_DESC, prompts, 4);
    toggle("TOTK_MOTION", UI_MENU_MOTION, UI_MENU_MOTION_DESC);
    toggle("TOTK_GYRO_AUTO_BIAS", UI_MENU_GYRO_AUTO_BIAS, UI_MENU_GYRO_AUTO_BIAS_DESC);
    numbers("TOTK_RUMBLE_STRENGTH", UI_MENU_RUMBLE_STRENGTH, UI_MENU_RUMBLE_STRENGTH_DESC, 0, 300, 20, "%.0f %%", NULL,
            0);
    numbers("TOTK_RUMBLE_CURVE", UI_MENU_RUMBLE_CURVE, UI_MENU_RUMBLE_CURVE_DESC, 0.2, 1.5, 0.1, "%.2f", NULL, 0);
    toggle("TOTK_RUMBLE_TRIGGERS", UI_MENU_RUMBLE_TRIGGERS, UI_MENU_RUMBLE_TRIGGERS_DESC);
    separator();   // mouse and keyboard
    static const UiTextId mouse_modes[] = {UI_MENU_MOUSE_STICK, UI_MENU_MOUSE_DIRECT};
    meta_choice("TOTK_MOUSE_MODE", UI_MENU_MOUSE_MODE, UI_MENU_MOUSE_MODE_DESC, mouse_modes, 2);
    NUMS("TOTK_MOUSE_SENS", UI_MENU_MOUSE_SENS, UI_MENU_MOUSE_SENS_DESC, "%.2g", 0.25, 0.5, 0.75, 1, 1.25, 1.5, 2, 2.5,
         3, 4, 5, 7, 10);
    toggle("TOTK_MENU_CURSOR", UI_MENU_MENU_CURSOR, UI_MENU_MENU_CURSOR_DESC);
    toggle("TOTK_MAP_CLICK", UI_MENU_MAP_CLICK, UI_MENU_MAP_CLICK_DESC);
    toggle("TOTK_DIALOGUE_CLICK", UI_MENU_DIALOGUE_CLICK, UI_MENU_DIALOGUE_CLICK_DESC);
    toggle("TOTK_POINTER_IMAGE", UI_MENU_POINTER_IMAGE, UI_MENU_POINTER_IMAGE_DESC);
    toggle("TOTK_QUICKSAVE", UI_MENU_QUICKSAVE, UI_MENU_QUICKSAVE_DESC);
    {
        static const char *const v[] = {"none", "lshift", "lalt", "lctrl", "tab", "capslock"};
        static const UiTextId id[] = {UI_MENU_OFF, 0, 0, 0, 0, 0};
        static const char *const t[] = {"", "Shift", "Alt", "Ctrl", "Tab", "Caps Lock"};
        list_choice("TOTK_WALK_KEY", UI_MENU_WALK_KEY, UI_MENU_WALK_KEY_DESC, 6, v, id, t);
    }
    numbers("TOTK_WALK_SCALE", UI_MENU_WALK_SCALE, UI_MENU_WALK_SCALE_DESC, 0.2, 0.9, 0.05, "%.2f", NULL, 0);
    separator();   // analog sticks
    numbers("TOTK_LSTICK_DEADZONE", UI_MENU_LSTICK_DEADZONE, UI_MENU_STICK_DEADZONE_DESC, 0, 38, 2, "%.0f %%", NULL, 0);
    if (n_rows && rows[n_rows - 1].key && !strcmp(rows[n_rows - 1].key, "TOTK_LSTICK_DEADZONE"))
        rows[n_rows - 1].fallback = "TOTK_STICK_DEADZONE";
    numbers("TOTK_RSTICK_DEADZONE", UI_MENU_RSTICK_DEADZONE, UI_MENU_STICK_DEADZONE_DESC, 0, 38, 2, "%.0f %%", NULL, 0);
    if (n_rows && rows[n_rows - 1].key && !strcmp(rows[n_rows - 1].key, "TOTK_RSTICK_DEADZONE"))
        rows[n_rows - 1].fallback = "TOTK_STICK_DEADZONE";
    NUMS("TOTK_STICK_SENS", UI_MENU_STICK_SENS, UI_MENU_STICK_SENS_DESC, "%.2f", 0.25, 0.5, 0.75, 1, 1.25, 1.5, 1.75, 2,
         2.5, 3);
    separator();   // button and key binding
    bind_rows();

    // Advanced (tab_advanced): thread counts, file paths and the buttons left out
    g_cur_page = PAGE_ADVANCED;
    separator();   // scheduling
    static const UiTextId preempt[] = {UI_MENU_PREEMPT_OFF, UI_MENU_PREEMPT_ON, UI_MENU_PREEMPT_INHERIT};
    meta_choice("TOTK_ASYNC_PREEMPT", UI_MENU_ASYNC_PREEMPT, UI_MENU_ASYNC_PREEMPT_DESC, preempt, 3);
    toggle("TOTK_HOST_CHECKPOINT", UI_MENU_HOST_CHECKPOINT, UI_MENU_HOST_CHECKPOINT_DESC);
    toggle("TOTK_SYNC_AHEAD", UI_MENU_SYNC_AHEAD, UI_MENU_SYNC_AHEAD_DESC);
    toggle("TOTK_REPLAY_ASYNC", UI_MENU_REPLAY_ASYNC, UI_MENU_REPLAY_ASYNC_DESC);
    toggle("TOTK_TIMER_1MS", UI_MENU_TIMER_1MS, UI_MENU_TIMER_1MS_DESC);
    separator();   // shaders
    static const UiTextId wait[] = {UI_MENU_PIPE_WAIT_DEFAULT, UI_MENU_PIPE_WAIT_DRAW};
    meta_choice("TOTK_PIPE_WAIT", UI_MENU_PIPE_WAIT, UI_MENU_PIPE_WAIT_DESC, wait, 2);
    static const UiTextId skip[] = {UI_MENU_PIPE_SKIP_STRICT, UI_MENU_PIPE_SKIP_ANY, UI_MENU_PIPE_SKIP_FULLSCREEN};
    meta_choice("TOTK_PIPE_SKIP", UI_MENU_PIPE_SKIP, UI_MENU_PIPE_SKIP_DESC, skip, 3);
    toggle("TOTK_LIB_PREBUILD", UI_MENU_LIB_PREBUILD, UI_MENU_LIB_PREBUILD_DESC);
    toggle("TOTK_PIPE_PREBUILD", UI_MENU_PIPE_PREBUILD, UI_MENU_PIPE_PREBUILD_DESC);
    toggle("TOTK_GPL", UI_MENU_GPL, UI_MENU_GPL_DESC);
    separator();   // textures and memory
    static const UiTextId astc[] = {UI_MENU_ASTC_AUTO, UI_MENU_ASTC_GPU, UI_MENU_ASTC_NATIVE, UI_MENU_ASTC_CPU};
    meta_choice("TOTK_ASTC", UI_MENU_ASTC, UI_MENU_ASTC_DESC, astc, 4);
    static const UiTextId mem[] = {UI_MENU_MEMORY_AUTO, UI_MENU_MEMORY_IMPORT, UI_MENU_MEMORY_MIRROR,
                                   UI_MENU_MEMORY_VERIFY};
    meta_choice("TOTK_MEMORY", UI_MENU_MEMORY, UI_MENU_MEMORY_DESC, mem, 4);
    toggle("TOTK_TEX_ALIAS", UI_MENU_TEX_ALIAS, UI_MENU_TEX_ALIAS_DESC);
    numbers("TOTK_TEX_VRAM_PRESSURE", UI_MENU_TEX_VRAM_PRESSURE, UI_MENU_TEX_VRAM_PRESSURE_DESC, 50, 100, 5, "%.0f %%",
            NULL, 0);
    {
        static const char *const v[] = {"", "0", "1"};   // unset (automatic), off, on
        static const UiTextId id[] = {UI_MENU_AUTO, UI_MENU_OFF, UI_MENU_ON};
        list_choice("TOTK_ASTC_BC", UI_MENU_ASTC_BC, UI_MENU_ASTC_BC_DESC, 3, v, id, NULL);
    }
    separator();   // render fixes
    toggle("TOTK_LOD_GUARD", UI_MENU_LOD_GUARD, UI_MENU_LOD_GUARD_DESC);
    toggle("TOTK_FIX_C0", UI_MENU_FIX_C0, UI_MENU_FIX_C0_DESC);
    toggle("TOTK_FIX_ZERO", UI_MENU_FIX_ZERO, UI_MENU_FIX_ZERO_DESC);
    toggle("TOTK_BIND_SKIP", UI_MENU_BIND_SKIP, UI_MENU_BIND_SKIP_DESC);
    toggle("TOTK_SHADER_MEMO", UI_MENU_SHADER_MEMO, UI_MENU_SHADER_MEMO_DESC);
    toggle("TOTK_PIPE_MEMO", UI_MENU_PIPE_MEMO, UI_MENU_PIPE_MEMO_DESC);
    toggle("TOTK_TEX_MEMO", UI_MENU_TEX_MEMO, UI_MENU_TEX_MEMO_DESC);
    toggle("TOTK_DESC_TEMPLATE", UI_MENU_DESC_TEMPLATE, UI_MENU_DESC_TEMPLATE_DESC);
    toggle("TOTK_PUSH_SKIP", UI_MENU_PUSH_SKIP, UI_MENU_PUSH_SKIP_DESC);
    NUMS("TOTK_SPLIT_DRAWS", UI_MENU_SPLIT_DRAWS, UI_MENU_SPLIT_DRAWS_DESC, "%.0f", 0, 8, 16, 32, 64, 128, 256, 512, 1000);
    separator();   // Vulkan
    toggle("TOTK_VK_VALIDATION", UI_MENU_VK_VALIDATION, UI_MENU_VK_VALIDATION_DESC);
    {
        static const char *const v[] = {"", "0", "1"};
        static const UiTextId id[] = {UI_MENU_AUTO, UI_MENU_OFF, UI_MENU_ON};
        list_choice("TOTK_VK_DYN_VERTEX", UI_MENU_VK_DYN_VERTEX, UI_MENU_VK_DYN_VERTEX_DESC, 3, v, id, NULL);
        list_choice("TOTK_VK_DYN_A2C", UI_MENU_VK_DYN_A2C, UI_MENU_VK_DYN_A2C_DESC, 3, v, id, NULL);
    }
    toggle("TOTK_VK_SUBGROUP_PIN", UI_MENU_VK_SUBGROUP_PIN, UI_MENU_VK_SUBGROUP_PIN_DESC);
    separator();   // diagnostics
    toggle("TOTK_FLIGHT", UI_MENU_FLIGHT, UI_MENU_FLIGHT_DESC);
    {
        static const char *const v[] = {"", "0", "1"};
        static const UiTextId id[] = {UI_MENU_AUTO, UI_MENU_OFF, UI_MENU_ON};
        list_choice("TOTK_PASS_CRUMBS", UI_MENU_PASS_CRUMBS, UI_MENU_PASS_CRUMBS_DESC, 3, v, id, NULL);
    }

    // Mods: one switch per mod in the Mods tab's order (the order itself stays in the F1 menu)
    g_cur_page = PAGE_MODS;
    separator();
    for (int i = 0; i < mods_count(); i++) {
        const ModInfo *m = mods_at(i);
        if (!m) continue;
        Row *r = add_own(ROW_TOGGLE, NULL, m->name, "Turns this mod on or off. It takes effect at the next start.",
                         NULL);
        r->get = mod_get, r->set = mod_set, r->arg = i;
    }

    // Cheats: one switch per cheat the build carries
    g_cur_page = PAGE_CHEATS;
    separator();
    for (int i = 0; i < cheats_count(); i++) {
        const CheatInfo *ch = cheats_info(i);
        if (!ch || (ch->note && *ch->note)) continue;   // one the port cannot run
        Row *r = add_own(ROW_TOGGLE, NULL, ch->name, NULL, NULL);
        snprintf(r->desc_buf, sizeof r->desc_buf, "A cheat of the mod %s. It switches at once.", ch->mod ? ch->mod : "");
        r->desc_s = r->desc_buf;
        r->get = cheat_get, r->set = cheat_set, r->arg = i;
    }
    g_cur_page = 0;
}
static Row *row_of_key(uint32_t key) {
    if (key < KEY_BASE || key >= KEY_BASE + (uint32_t)n_rows) return NULL;
    return &rows[key - KEY_BASE];
}
static Row *row_of_type(int type) {
    return type >= TYPE_BASE && type < TYPE_BASE + n_rows ? &rows[type - TYPE_BASE] : NULL;
}

static const char *value_of(const Row *r) {
    const char *v = cfg_get(r->key);
    if (r->def) return v && *v ? v : r->def;   // no cfg_meta row: cfg_value would stop the game
    if ((!v || !*v) && r->fallback) return cfg_value(r->fallback);
    return cfg_value(r->key);
}

static int choice_now(const Row *r) {
    if (r->get) {
        int v = r->get(r);
        return v >= 0 && v < r->n ? v : 0;
    }
    const char *v = value_of(r);
    for (int i = 0; i < r->n; i++)
        if (!strcmp(v, r->vals[i])) return i;
    char *end;
    double d = strtod(v, &end);   // a number between the steps: the nearest
    if (end == v) return 0;
    int best = 0;
    double bd = 1e300;
    for (int i = 0; i < r->n; i++) {
        double e = strtod(r->vals[i], NULL) - d;
        if (e < 0) e = -e;
        if (e < bd) bd = e, best = i;
    }
    return best;
}

static int toggle_now(const Row *r) {
    if (r->get) return r->get(r);
    return r->def ? strcmp(value_of(r), "0") != 0 : cfg_bool(r->key) != 0;
}

// As the F1 menu writes a setting (ui/option_rows.cpp apply, ui/menu.cpp rows_color): "" unsets the key; a colour
// preset sets the four colour values, and a colour value makes the preset Custom.
static void apply(const Row *r, const char *value) {
    if (*value) {
        cfg_set(r->key, value);
    } else {
        const char *k = r->key;
        cfg_reset(&k, 1);
    }
    if (!strcmp(r->key, "TOTK_COLOR_PRESET")) {
        static const struct { const char *name, *b, *c, *s, *g; } presets[] = {
            {"default", "0", "100", "100", "1"}, {"vivid", "0", "115", "135", "0.95"}, {"clarity", "2", "110", "115", "1"}};
        for (size_t i = 0; i < sizeof presets / sizeof *presets; i++)
            if (!strcmp(value, presets[i].name)) {
                cfg_set("TOTK_COLOR_BRIGHTNESS", presets[i].b), cfg_set("TOTK_COLOR_CONTRAST", presets[i].c);
                cfg_set("TOTK_COLOR_SATURATION", presets[i].s), cfg_set("TOTK_COLOR_GAMMA", presets[i].g);
            }
    } else if (!strncmp(r->key, "TOTK_COLOR_", 11) && strcmp(cfg_value("TOTK_COLOR_PRESET"), "custom")) {
        cfg_set("TOTK_COLOR_PRESET", "custom");
    }
    if (!cfg_save()) rt_log("game menu: could not write totk.ini; %s=%s holds for this session", r->key, value);
}

static void choice_set(const Row *r, int i) {
    if (r->set) r->set(r, i);
    else if (r->key && i >= 0 && i < r->n) apply(r, r->vals[i]);
}

static void toggle_set(const Row *r, int on) {
    if (r->set) r->set(r, on);
    else if (r->key) apply(r, on ? "1" : "0");
}

// The game's description box does not wrap: its texts carry their line breaks. WRAP_COLS characters fill a line of
// its 640-pixel text pane in the game's caption font; WRAP_LINES lines fill the box.
#define WRAP_COLS 46
#define WRAP_LINES 5

// Appends text to out (cap bytes) wrapped at WRAP_COLS, at most max_lines lines (the last one ending in "..." when the
// text goes on); returns the lines written.
static int wrap(char *out, size_t cap, const char *text, int max_lines) {
    size_t o = strlen(out);
    int lines = 0;
    const char *p = text;
    while (*p && lines < max_lines) {
        while (*p == ' ') p++;
        // the longest run of whole words that fits (UTF-8 continuation bytes take no column)
        const char *end = p, *brk = NULL;
        int cols = 0;
        while (*end && *end != '\n' && cols <= WRAP_COLS) {
            if (*end == ' ') brk = end;
            if (((uint8_t)*end & 0xc0) != 0x80) cols++;
            end++;
        }
        if (*end && *end != '\n' && cols > WRAP_COLS && brk) end = brk;
        int more = *end && lines + 1 == max_lines;
        size_t len = (size_t)(end - p);
        if (o + len + 5 >= cap) break;
        if (lines) out[o++] = '\n';
        memcpy(out + o, p, len), o += len;
        if (more) memcpy(out + o, "...", 3), o += 3;
        out[o] = 0;
        lines++;
        p = *end == '\n' ? end + 1 : end;
    }
    return lines;
}

// The description: the catalog's, then a note for a setting an environment variable fixes or one read at start
static const char *desc_of(const Row *r, char *buf, size_t n) {
    const CfgMeta *m = r->def || !r->key ? NULL : cfg_meta(r->key);
    const char *note = r->key && cfg_from_env(r->key) ? menu_text(UI_MENU_SET_BY_ENV)
                       : r->def || (m && !m->live)  ? menu_text(UI_MENU_AFTER_RESTART)
                                                    : NULL;
    buf[0] = 0;
    char note_buf[256] = "";
    int note_lines = note ? wrap(note_buf, sizeof note_buf, note, 2) : 0;
    wrap(buf, n, r->desc_s ? r->desc_s : r->desc ? menu_text(r->desc) : "", WRAP_LINES - note_lines);
    if (note_lines && strlen(buf) + strlen(note_buf) + 2 < n) strcat(strcat(buf, "\n"), note_buf);
    return buf;
}
