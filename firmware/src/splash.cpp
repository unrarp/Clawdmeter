#include "splash.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <string.h>

#include "hal/board_caps.h"
#include "hal/display_hal.h"
#include "splash_animations.h"
#include "splash_geometry.h"
#include "theme.h"
#include "usage_rate.h"

// Two render paths, picked by whether the board has PSRAM.
//
// PSRAM boards (S3) draw the art into an LVGL canvas at native size and let
// LVGL flush it — the canvas is square, sized to the smaller display dimension.
//
// PSRAM-less boards (C6) can't hold a 480×480 RGB565 canvas (460 KB) in
// internal SRAM. Capping the canvas instead (the old approach) shrank the art
// to a 128 px square adrift in a 480 px panel, because a capped canvas also
// caps the per-cell size. So on those boards we upscale the grid ourselves with
// nearest-neighbour replication into a one-grid-row strip buffer and push it
// straight to the panel via the display HAL, bypassing LVGL entirely. Between
// frames only each row's changed span is pushed and unchanged rows cost
// nothing, so the per-frame cost is that QSPI write and nothing else. Scratch
// memory is a few KB instead of hundreds.
//
// Either way each animation declares its own width×height grid (clawd-tank SVG
// set: 128×128) and gets the largest integer cell size that fits, centered,
// leaving a black border rather than cropping.
#ifdef BOARD_HAS_PSRAM
#define SPLASH_DIRECT_DRAW 0
#else
#define SPLASH_DIRECT_DRAW 1
#endif

// Background fallback when palette is missing
#define COL_EMPTY 0x0000  // true black (matches THEME_BG)

#include "fonts.h"

static lv_obj_t* splash_container = NULL;
static lv_obj_t* label_status = NULL;  // shown only when no animations loaded

// Side of the square box the grid is fitted into: the canvas size on the LVGL
// path, the smaller panel dimension on the direct path. Set in splash_init().
static int art_box = 480;

#if !SPLASH_DIRECT_DRAW
static lv_obj_t* canvas = NULL;
static uint16_t* canvas_buf = NULL;  // art_box² RGB565 (PSRAM)
#endif

static uint16_t cur_anim = 0;
static uint16_t cur_frame = 0;
static uint32_t frame_started_ms = 0;
static uint32_t last_pick_ms = 0;
static bool active = false;

// While splash is showing, auto-cycle to the next animation in the current
// rate-driven group every this many ms.
#define SPLASH_ROTATE_INTERVAL_MS 20000

// Usage-rate animation groups: 4 groups × up to 4 animations each.
// Filled at init by mapping each animation's `group` tier name to an index.
#define GROUP_COUNT 4
#define GROUP_MAX   4
static int8_t group_lists[GROUP_COUNT][GROUP_MAX];
static uint8_t group_size[GROUP_COUNT] = {0};
static uint8_t group_rotation[GROUP_COUNT] = {0};

// Condition-driven animation: the low-battery clip is NOT part of the random
// rate-tier rotation — it's shown only while the battery is at/below
// LOW_BATT_PCT and not charging. It's identified by name in the generated
// catalog (excluded from the tier lists in resolve_group_lists); if it's ever
// renamed or dropped from the set, low_batt_anim stays -1 and the override
// simply never fires. Battery state is pushed in from main via
// splash_set_battery() (which already polls the PMU each loop) so the picker
// never does its own I2C read.
#define LOW_BATT_PCT 15
static const char* const LOW_BATT_ANIM_NAME = "idle low battery";
static int8_t low_batt_anim = -1;  // index into splash_anims, or -1 if absent
static int batt_pct = -1;          // last known battery %, -1 = unknown/no battery
static bool batt_charging = false;

static void select_anim(int idx);  // defined below; used by splash_next()

// Rate-bucket tier names indexed by usage-rate group. This is the single
// firmware authority for tier name <-> index, so the order MUST match
// usage_rate_group() (usage_rate.cpp: 0=idle, 1=normal, 2=active, 3=heavy).
static const char* const RATE_TIERS[GROUP_COUNT] = {"idle", "normal", "active", "heavy"};

static int tier_index(const char* group) {
    if (!group) return -1;
    for (int g = 0; g < GROUP_COUNT; g++)
        if (strcmp(group, RATE_TIERS[g]) == 0) return g;
    return -1;
}

static void resolve_group_lists(void) {
    low_batt_anim = -1;
    for (int g = 0; g < GROUP_COUNT; g++) {
        group_size[g] = 0;
        for (int s = 0; s < GROUP_MAX; s++) {
            group_lists[g][s] = -1;
        }
    }
    for (int i = 0; i < SPLASH_ANIM_COUNT; i++) {
        // The low-battery clip is condition-driven, not part of the rate
        // rotation — record its index and keep it out of the tier lists.
        if (strcmp(splash_anims[i].name, LOW_BATT_ANIM_NAME) == 0) {
            low_batt_anim = (int8_t)i;
            continue;
        }
        int g = tier_index(splash_anims[i].group);
        if (g < 0) {
            Serial.printf("splash: '%s' has unknown group '%s' — skipped\n", splash_anims[i].name,
                          splash_anims[i].group);
            continue;
        }
        if (group_size[g] >= GROUP_MAX) {
            Serial.printf("splash: group '%s' full (max %d) — '%s' skipped\n", RATE_TIERS[g],
                          GROUP_MAX, splash_anims[i].name);
            continue;
        }
        group_lists[g][group_size[g]++] = (int8_t)i;
    }
    if (low_batt_anim < 0)
        Serial.printf("splash: low-battery clip '%s' not in set — battery override disabled\n",
                      LOW_BATT_ANIM_NAME);
}

// How one animation's grid lands in the square art box (cell size, cropping,
// drawn extent). The math itself lives in splash_geometry.h so it can be
// unit-tested on the host.
static inline SplashFit fit_anim(const splash_anim_def_t* a, int box) {
    return splash_fit_grid(a->width, a->height, box);
}

#if SPLASH_DIRECT_DRAW

// ---- Direct-to-panel path (no PSRAM) ----
static uint16_t* strip_buf = NULL;  // one grid-row band, widest case sized at init
static int panel_w = 0, panel_h = 0;
static const splash_anim_def_t* prev_anim = NULL;  // what the panel currently shows
static const uint8_t* prev_cells = NULL;           // its frame, for the dirty-cell diff
static bool force_full = false;                    // repaint everything on the next render

// Upscale grid row `gy`, cells [gx0..gx1], and push that band to the panel.
// One HAL call per row keeps the scratch buffer at (cols*cell)×cell.
static void blit_row(const splash_anim_def_t* a, const uint8_t* cells, const SplashFit& f, int gy,
                     int gx0, int gx1) {
    const int cell = f.cell;
    const int bw = (gx1 - gx0 + 1) * cell;  // band width, px
    const int ox = (panel_w - f.draw_w) / 2, oy = (panel_h - f.draw_h) / 2;
    for (int gx = gx0; gx <= gx1; gx++) {  // expand the source row across
        uint8_t code = cells[gy * a->width + gx];
        uint16_t color = (a->palette && code < SPLASH_PALETTE_SIZE) ? a->palette[code] : COL_EMPTY;
        uint16_t* p = &strip_buf[(gx - gx0) * cell];
        for (int i = 0; i < cell; i++) p[i] = color;
    }
    for (int dy = 1; dy < cell; dy++)  // replicate that row down
        memcpy(&strip_buf[(size_t)dy * bw], strip_buf, (size_t)bw * 2);
    display_hal_draw_bitmap(ox + gx0 * cell, oy + gy * cell, bw, cell, strip_buf);
}

static void render_frame(const splash_anim_def_t* a, uint16_t frame_idx) {
    if (!strip_buf || !a || a->width <= 0 || a->height <= 0) return;
    // Never paint while hidden — the panel belongs to whatever screen is up.
    if (!active) return;
    const uint8_t* cells = a->frames[frame_idx];
    if (!cells) return;

    const SplashFit f = fit_anim(a, art_box);
    const bool full = force_full || !prev_cells || prev_anim != a;
    force_full = false;

    if (full) {
        // A full repaint follows an unhide or an animation switch; either can
        // leave stale pixels outside the new art rect, so clear first.
        display_hal_fill_screen(COL_EMPTY);
        for (int gy = 0; gy < f.rows; gy++) blit_row(a, cells, f, gy, 0, f.cols - 1);
    } else {
        if (cells == prev_cells) return;  // same frame, nothing to do
        // Push each row's changed span; rows that didn't change cost nothing.
        for (int gy = 0; gy < f.rows; gy++) {
            int gx0, gx1;
            if (splash_dirty_span(&cells[gy * a->width], &prev_cells[gy * a->width], f.cols, &gx0,
                                  &gx1))
                blit_row(a, cells, f, gy, gx0, gx1);
        }
    }

    prev_anim = a;
    prev_cells = cells;
}

static void show_placeholder() {
    // No canvas on this path — the black LVGL container is the background and
    // the label draws over it.
    if (label_status) lv_obj_clear_flag(label_status, LV_OBJ_FLAG_HIDDEN);
}

#else  // ---- LVGL canvas path (PSRAM) ----

static uint16_t* row_buf = NULL;  // scratch row, sized to art_box

static void render_frame(const splash_anim_def_t* a, uint16_t frame_idx) {
    if (!row_buf || !canvas_buf || !a) return;
    const int gw = a->width, gh = a->height;
    if (gw <= 0 || gh <= 0) return;
    const uint8_t* cells = a->frames[frame_idx];
    const uint16_t* palette = a->palette;

    const SplashFit f = fit_anim(a, art_box);
    const int ox = (art_box - f.draw_w) / 2, oy = (art_box - f.draw_h) / 2;

    // Black border around the (possibly non-filling) art.
    memset(canvas_buf, 0, (size_t)art_box * art_box * 2);

    for (int gy = 0; gy < f.rows; gy++) {
        for (int gx = 0; gx < f.cols; gx++) {
            uint8_t code = cells[gy * gw + gx];
            uint16_t color = (palette && code < SPLASH_PALETTE_SIZE) ? palette[code] : COL_EMPTY;
            uint16_t* p = &row_buf[gx * f.cell];
            for (int i = 0; i < f.cell; i++) p[i] = color;
        }
        for (int dy = 0; dy < f.cell; dy++) {
            uint16_t* dst = &canvas_buf[(size_t)(oy + gy * f.cell + dy) * art_box + ox];
            memcpy(dst, row_buf, (size_t)f.draw_w * 2);
        }
    }
    if (canvas) lv_obj_invalidate(canvas);
}

static void show_placeholder() {
    // Solid dark background + centered status label.
    if (canvas_buf) {
        for (int i = 0; i < art_box * art_box; i++) canvas_buf[i] = COL_EMPTY;
    }
    if (canvas) lv_obj_invalidate(canvas);
    if (label_status) lv_obj_clear_flag(label_status, LV_OBJ_FLAG_HIDDEN);
}

#endif  // SPLASH_DIRECT_DRAW

void splash_init(lv_obj_t* parent) {
    const BoardCaps& c = board_caps();
    art_box = (c.width < c.height) ? c.width : c.height;  // square art box

#if SPLASH_DIRECT_DRAW
    panel_w = c.width;
    panel_h = c.height;
    // Scratch band for one upscaled grid row, sized for the hungriest animation
    // in the catalog (a coarser grid gets a bigger cell, hence a taller band).
    // The 128×128 set on a 480 px panel needs 384×3×2 = 2.3 KB.
    size_t band_bytes = 0;
    for (int i = 0; i < SPLASH_ANIM_COUNT; i++) {
        const SplashFit f = fit_anim(&splash_anims[i], art_box);
        size_t need = (size_t)f.draw_w * f.cell * 2;
        if (need > band_bytes) band_bytes = need;
    }
    if (band_bytes) {
        strip_buf = (uint16_t*)heap_caps_malloc(band_bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (!strip_buf) {
            Serial.println("splash: failed to alloc strip buffer");
            return;
        }
    }
#else
    canvas_buf = (uint16_t*)heap_caps_malloc((size_t)art_box * art_box * 2, MALLOC_CAP_SPIRAM);
    row_buf = (uint16_t*)heap_caps_malloc((size_t)art_box * 2, MALLOC_CAP_SPIRAM);
    if (!canvas_buf || !row_buf) {
        Serial.println("splash: failed to alloc canvas buffer");
        return;
    }
#endif

    splash_container = lv_obj_create(parent);
    lv_obj_set_size(splash_container, c.width, c.height);
    lv_obj_set_pos(splash_container, 0, 0);
    lv_obj_set_style_bg_color(splash_container, THEME_BG, 0);
    lv_obj_set_style_bg_opa(splash_container, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(splash_container, 0, 0);
    lv_obj_set_style_pad_all(splash_container, 0, 0);
    lv_obj_clear_flag(splash_container, LV_OBJ_FLAG_SCROLLABLE);

#if !SPLASH_DIRECT_DRAW
    canvas = lv_canvas_create(splash_container);
    lv_canvas_set_buffer(canvas, canvas_buf, art_box, art_box, LV_COLOR_FORMAT_RGB565);
    lv_obj_center(canvas);
#endif

    // Placeholder label (visible only when no animations are loaded)
    label_status = lv_label_create(splash_container);
    lv_label_set_text(label_status,
                      "no animations loaded\n\n"
                      "regenerate with\n"
                      "tools/svg_pipeline/build.sh");
    lv_obj_set_style_text_font(label_status, &font_styrene_28, 0);
    lv_obj_set_style_text_color(label_status, lv_color_hex(0xb0aea5), 0);
    lv_obj_set_style_text_align(label_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(label_status);

    resolve_group_lists();

    if (SPLASH_ANIM_COUNT == 0) {
        show_placeholder();
    } else {
        lv_obj_add_flag(label_status, LV_OBJ_FLAG_HIDDEN);
        // Pre-renders frame 0 on the canvas path. The direct path draws nothing
        // here — render_frame() bails while inactive, so the splash never paints
        // the panel before it is actually shown.
        render_frame(&splash_anims[0], 0);
        frame_started_ms = millis();
    }

    lv_obj_add_flag(splash_container, LV_OBJ_FLAG_HIDDEN);
}

void splash_tick(void) {
    if (!active || SPLASH_ANIM_COUNT == 0) return;

#if SPLASH_DIRECT_DRAW
    // Deferred repaint after a (re)show — runs now that lv_timer_handler() has
    // painted the black container for this loop iteration (see splash_show()).
    if (force_full) {
        const splash_anim_def_t* fa = &splash_anims[cur_anim];
        if (fa->frame_count) render_frame(fa, cur_frame);
    }
#endif

    // Auto-rotate to the next animation in the current group.
    if (millis() - last_pick_ms >= SPLASH_ROTATE_INTERVAL_MS) {
        splash_pick_for_current_rate();
    }

    const splash_anim_def_t* a = &splash_anims[cur_anim];
    if (a->frame_count == 0) return;

    uint16_t hold = a->holds[cur_frame];
    if (millis() - frame_started_ms >= hold) {
        cur_frame = (cur_frame + 1) % a->frame_count;
        frame_started_ms = millis();
        render_frame(a, cur_frame);
    }
}

void splash_next(void) {
    if (SPLASH_ANIM_COUNT == 0) return;
    // Step to the next catalog entry, skipping the condition-driven low-battery
    // clip so a manual cycle never lands on it out of context.
    int next = cur_anim;
    for (int n = 0; n < SPLASH_ANIM_COUNT; n++) {
        next = (next + 1) % SPLASH_ANIM_COUNT;
        if (next != low_batt_anim) break;
    }
    select_anim(next);
    Serial.printf("splash: -> %s\n", splash_anims[cur_anim].name);
}

static void select_anim(int idx) {
    uint32_t now = millis();
    last_pick_ms = now;                     // refresh rotation timer either way
    if ((uint16_t)idx == cur_anim) return;  // already showing — don't restart the clip
    cur_anim = (uint16_t)idx;
    cur_frame = 0;
    frame_started_ms = now;
    render_frame(&splash_anims[cur_anim], 0);
}

// True when the dedicated low-battery animation should override the rate pick:
// the clip exists, the board has a real battery, it's discharging, and the
// charge is at/below the threshold. Uses the cached PMU reading from
// splash_set_battery() — no I2C here.
static bool battery_is_low(void) {
    if (low_batt_anim < 0 || !board_caps().has_battery) return false;
    if (batt_charging) return false;
    return batt_pct >= 0 && batt_pct <= LOW_BATT_PCT;
}

void splash_pick_for_current_rate(void) {
    if (SPLASH_ANIM_COUNT == 0) return;

    // Condition override: a low battery preempts the usage-rate tier.
    if (battery_is_low()) {
        select_anim(low_batt_anim);
        return;
    }

    int g = usage_rate_group();
    if (g < 0 || g >= GROUP_COUNT) g = 0;
    if (group_size[g] == 0) return;

    uint8_t slot = group_rotation[g] % group_size[g];
    group_rotation[g]++;
    int8_t idx = group_lists[g][slot];
    if (idx < 0) return;

    select_anim(idx);
}

void splash_set_battery(int pct, bool charging) {
    bool was_low = battery_is_low();
    batt_pct = pct;
    batt_charging = charging;
    bool now_low = battery_is_low();
    // Re-pick immediately when the low-battery condition flips while showing,
    // so the override engages/clears without waiting for the rotation timer.
    if (active && now_low != was_low) splash_pick_for_current_rate();
}

bool splash_is_active(void) {
    return active;
}

void splash_show(void) {
    splash_pick_for_current_rate();  // selects the animation; direct path defers the draw
    if (splash_container) lv_obj_clear_flag(splash_container, LV_OBJ_FLAG_HIDDEN);
    active = true;
#if SPLASH_DIRECT_DRAW
    // LVGL fills the container black once on unhide, which would erase art
    // drawn now. Defer the repaint to the next splash_tick(), which runs after
    // lv_timer_handler() in the main loop.
    force_full = true;
#endif
}

void splash_hide(void) {
    if (splash_container) lv_obj_add_flag(splash_container, LV_OBJ_FLAG_HIDDEN);
    active = false;
#if SPLASH_DIRECT_DRAW
    // The next screen repaints the panel through LVGL, so nothing the direct
    // path drew survives — the dirty-cell diff must start from a full repaint.
    prev_anim = NULL;
    prev_cells = NULL;
#endif
}

lv_obj_t* splash_get_root(void) {
    return splash_container;
}
