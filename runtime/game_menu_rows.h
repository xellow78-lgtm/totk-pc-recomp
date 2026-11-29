// The port's rows of the game's options screen (game_menu.c includes this once): the settings of the F1 menu's tabs
// (ui/menu.cpp) in their order, a separator between tabs and groups. What a row of the game cannot show stays in the
// F1 menu: the graphics card list, key bindings, amiibo files, the Advanced tab.
//
// The game's rows are a switch (two values) or a selection between arrows that stops at both ends; a setting with a
// range (a slider in the F1 menu) becomes a selection over at most MAX_CHOICES steps of it.
#pragma once

enum { ROW_TOGGLE = 0, ROW_CHOICE = 1, ROW_SEPARATOR = 3 };   // the game's ButtonType values
typedef struct {
    int kind;
    const char *key;        // the cfg setting
    const char *fallback;   // the setting that applies while key is unset (the sticks' dead zones), or NULL
    UiTextId label, desc;
    const char *label_s, *desc_s;   // literal texts in place of label and desc (a setting the catalog lacks)
    const char *def;                // the value while key is unset, for a setting without a cfg_meta row
    int n;                            // choices
    const char *vals[MAX_CHOICES];    // "" unsets the key (the automatic choice)
    UiTextId names[MAX_CHOICES];      // catalog names, or 0 with the text in lit
    char lit[MAX_CHOICES][32];
    char val_buf[MAX_CHOICES][16];
} Row;

static Row rows[128];
static int n_rows;

static Row *add(int kind, const char *key, UiTextId label, UiTextId desc) {
    if (n_rows >= (int)(sizeof rows / sizeof *rows)) return &rows[n_rows - 1];   // (never: the table below is fixed)
    Row *r = &rows[n_rows++];
    memset(r, 0, sizeof *r);
    r->kind = kind, r->key = key, r->label = label, r->desc = desc;
    return r;
}
static void separator(void) {
    if (n_rows && rows[n_rows - 1].kind != ROW_SEPARATOR) add(ROW_SEPARATOR, NULL, 0, 0);
    if (!n_rows) add(ROW_SEPARATOR, NULL, 0, 0);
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

static void rows_init(void) {
    // Graphics: the Screen tab of the F1 menu (ui/menu.cpp tab_screen), the window rows and the GPU list left out
    separator();
    static const UiTextId perf[] = {UI_MENU_PERF_OFF, UI_MENU_PERF_FPS, UI_MENU_PERF_FULL};
    meta_choice("TOTK_PERF_OVERLAY", UI_MENU_PERF_OVERLAY, UI_MENU_PERF_OVERLAY_DESC, perf, 3);
    {
        static const char *const v[] = {"30", "40", "45", "60", "90", "120", "144", "display"};
        static const UiTextId id[] = {UI_MENU_FPS_30, UI_MENU_FPS_40,  UI_MENU_FPS_45,  UI_MENU_FPS_60,
                                      UI_MENU_FPS_90, UI_MENU_FPS_120, UI_MENU_FPS_144, UI_MENU_FPS_DISPLAY};
        list_choice("TOTK_FPS_LIMIT", UI_MENU_FPS_LIMIT, UI_MENU_FPS_LIMIT_DESC, 8, v, id, NULL);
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
        Row *r = add(ROW_CHOICE, "TOTK_DRAW_DISTANCE", 0, 0);
        r->label_s = "Draw distance";
        r->desc_s = "How far away enemies, animals, NPCs and objects are drawn and loaded, in percent of the game's. "
                    "Higher costs CPU time.";
        r->def = "100";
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
    if (cfg_meta("TOTK_MOTION_BLUR"))   // cfg_value needs its row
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
    const CfgMeta *m = r->def ? NULL : cfg_meta(r->key);
    const char *note = cfg_from_env(r->key) ? menu_text(UI_MENU_SET_BY_ENV)
                       : r->def || (m && !m->live) ? menu_text(UI_MENU_AFTER_RESTART)
                                                   : NULL;
    buf[0] = 0;
    char note_buf[256] = "";
    int note_lines = note ? wrap(note_buf, sizeof note_buf, note, 2) : 0;
    wrap(buf, n, r->desc_s ? r->desc_s : menu_text(r->desc), WRAP_LINES - note_lines);
    if (note_lines && strlen(buf) + strlen(note_buf) + 2 < n) strcat(strcat(buf, "\n"), note_buf);
    return buf;
}
