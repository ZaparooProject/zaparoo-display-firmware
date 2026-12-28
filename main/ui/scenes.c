// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 The Zaparoo Project Contributors.

#include "ui/scenes.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "ui/layouts.h"
#include "ui/logo.h"
#include "ui/theme.h"

// Scene composition.
//
// Nothing drawn here is pressable: input arrives from a key on the board or from
// the host, never from a target on screen. Containers are therefore a fill and a
// radius, with no border and no raised edge. Tokens live in ui/theme.h.
//
// The logo appears on the idle screen only. Once a session is running the panel
// is 320 pixels tall and every one of them spent on chrome is artwork lost.
//
// How a running game looks, and the attract screen idle turns into, are in
// ui/layouts.c.

// Idle's resting form: a centred mark over a rule over one status line.
#define IDLE_LOGO_Y 94
#define IDLE_RULE_Y 174
#define IDLE_STATUS_CAP_TOP 200

// Toast: a transient pill along the bottom, over whatever scene is current. It
// is sized to its text rather than spanning the content width -- a full-width
// bar cuts straight across the artwork and reads as a rendering fault, where a
// pill floating over it reads as an overlay.
#define TOAST_H 46
#define TOAST_Y (ZD_SCREEN_H - ZD_SAFE_Y - TOAST_H)
#define TOAST_PAD_X 24
#define TOAST_MAX_W (ZD_CONTENT_W - 2 * ZD_PAD_GUTTER)

// Launching and error share one panel so a launch that fails does not
// rearrange the screen underneath the reader.
#define PANEL_HEADING_CAP_TOP (ZD_PANEL_Y + ZD_PAD_PANEL)
#define PANEL_TITLE_CAP_TOP (PANEL_HEADING_CAP_TOP + 51)
#define PANEL_STATUS_CAP_TOP (PANEL_HEADING_CAP_TOP + 117)
#define PANEL_TRACK_Y (PANEL_HEADING_CAP_TOP + 163)
#define ERROR_MESSAGE_CAP_TOP (PANEL_HEADING_CAP_TOP + 51)
#define ERROR_DETAIL_CAP_TOP (PANEL_HEADING_CAP_TOP + 108)
#define ERROR_ADVICE_CAP_TOP (PANEL_HEADING_CAP_TOP + 154)

void zapdisplay_state_set_defaults(zapdisplay_state_t *state)
{
    memset(state, 0, sizeof(*state));
    state->scene = ZAPDISPLAY_SCENE_IDLE;
    strlcpy(state->status, "Waiting for a host", sizeof(state->status));
    state->accent_color = ZD_C_ACCENT;
    state->view = ZAPDISPLAY_VIEW_LABEL;
    // There is no RTC. Until a host sets the clock the time is genuinely
    // unknown, which is different from midnight.
    state->clock_minutes = -1;
}

const char *zapdisplay_view_name(zapdisplay_view_t view)
{
    switch (view) {
    case ZAPDISPLAY_VIEW_LABEL:
        return "label";
    case ZAPDISPLAY_VIEW_SCOREBOARD:
        return "scoreboard";
    case ZAPDISPLAY_VIEW_SYSTEM:
        return "system";
    case ZAPDISPLAY_VIEW_MARQUEE:
        return "marquee";
    case ZAPDISPLAY_VIEW_HANDHELD:
        return "handheld";
    default:
        return "unknown";
    }
}

const char *zapdisplay_scene_name(zapdisplay_scene_t scene)
{
    switch (scene) {
    case ZAPDISPLAY_SCENE_IDLE:
        return "idle";
    case ZAPDISPLAY_SCENE_LAUNCHING:
        return "launching";
    case ZAPDISPLAY_SCENE_PLAYING:
        return "playing";
    case ZAPDISPLAY_SCENE_ERROR:
        return "error";
    default:
        return "unknown";
    }
}

static const char *field(const char *value, const char *fallback)
{
    return value[0] != '\0' ? value : fallback;
}

typedef struct {
    int x;
    int y;
} retention_offset_t;

// Every scene can sit unchanged for hours, so all of them nudge around a small
// cycle of offsets rather than resting on the same pixels. Idle needs this most
// of all: it is the state the panel sits in longest and it carries the largest
// static graphic on the device.
//
// The phase is a counter the tick advances, not a function of uptime, so the
// content keeps moving with no host attached. See ui/tick.c.
static unsigned s_retention_phase;

static retention_offset_t retention_offset(void)
{
    static const retention_offset_t offsets[] = {
        {0, 0},
        {ZD_RETENTION_STEP, 0},
        {ZD_RETENTION_STEP, ZD_RETENTION_STEP},
        {0, ZD_RETENTION_STEP},
        {-ZD_RETENTION_STEP, ZD_RETENTION_STEP},
        {-ZD_RETENTION_STEP, 0},
        {-ZD_RETENTION_STEP, -ZD_RETENTION_STEP},
        {0, -ZD_RETENTION_STEP},
        {ZD_RETENTION_STEP, -ZD_RETENTION_STEP},
    };
    return offsets[s_retention_phase % (sizeof(offsets) / sizeof(offsets[0]))];
}

void zd_scenes_retention_advance(void)
{
    s_retention_phase++;
}

unsigned zd_scenes_retention_phase(void)
{
    return s_retention_phase;
}

// -- Idle -------------------------------------------------------------------

// Idle rests on the mark until the device knows something worth showing, then becomes
// the attract screen; see ui/layouts.c.
//
// Which parts may appear is the idle_screens setting, resolved into
// state->idle_elements by the protocol so this stays a pure function of state.

// Nothing to say yet: the mark on the page with one line under it. 
static void draw_idle_resting(zd_canvas_t *canvas, const zapdisplay_state_t *state, retention_offset_t offset,
                              bool want_mark)
{
    const char *status = field(state->status, "Waiting for a host");

    if (!want_mark) {
        zd_canvas_draw_text_centered(
            canvas, ZD_SCREEN_W / 2 + offset.x,
            zd_baseline_centered(&zd_font_section, ZD_SAFE_Y + offset.y, ZD_SCREEN_H - 2 * ZD_SAFE_Y), ZD_CONTENT_W,
            &zd_font_section, status, ZD_C_TEXT_VARIANT);
        return;
    }

    const int logo_x = (ZD_SCREEN_W - zd_logo_256.width) / 2 + offset.x;

    zd_canvas_draw_logo(canvas, logo_x, IDLE_LOGO_Y + offset.y, &zd_logo_256, ZD_C_TEXT_PRIMARY);
    zd_canvas_fill_rect(canvas, logo_x, IDLE_RULE_Y + offset.y, zd_logo_256.width, ZD_STROKE_RULE, ZD_C_BORDER_MID);
    zd_canvas_draw_text_centered(canvas, ZD_SCREEN_W / 2 + offset.x,
                                 zd_baseline_for_cap_top(&zd_font_section, IDLE_STATUS_CAP_TOP + offset.y),
                                 ZD_CONTENT_W, &zd_font_section, status, ZD_C_TEXT_VARIANT);
}

static void draw_idle(zd_canvas_t *canvas, const zapdisplay_state_t *state)
{
    const retention_offset_t offset = retention_offset();
    // A mask with nothing set means the mark alone. That is what it has always
    // meant and it is the only sensible reading of "show none of these".
    const uint8_t elements = state->idle_elements != 0 ? state->idle_elements : (uint8_t)(1u << ZAPDISPLAY_IDLE_BRAND);
    const bool want_mark = (elements & (1u << ZAPDISPLAY_IDLE_BRAND)) != 0;
    const bool want_clock = (elements & (1u << ZAPDISPLAY_IDLE_CLOCK)) != 0 && state->clock_minutes >= 0;
    const bool want_last = (elements & (1u << ZAPDISPLAY_IDLE_LAST_PLAYED)) != 0 && state->last_title[0] != '\0';

    zd_canvas_fill_active(canvas, ZD_C_BG_DEEP);

    if (!want_clock && !want_last) {
        draw_idle_resting(canvas, state, offset, want_mark);
        return;
    }

    zd_layout_draw_attract(canvas, state, offset.x, offset.y, want_mark, want_clock, want_last);
}

// -- Playing ----------------------------------------------------------------

static void draw_playing(zd_canvas_t *canvas, const zapdisplay_state_t *state)
{
    const retention_offset_t offset = retention_offset();

    zd_canvas_fill_active(canvas, ZD_C_BG_DEEP);
    zd_layout_draw_playing(canvas, state, offset.x, offset.y);
}

// -- Panels -----------------------------------------------------------------

// The panel is modal chrome: a fill and a radius, no border. An
// error is signalled by the colour of its heading, not by outlining the box.
static void draw_panel(zd_canvas_t *canvas, const char *heading, uint16_t heading_color, retention_offset_t offset)
{
    zd_canvas_fill_active(canvas, ZD_C_BG_DEEP);
    zd_canvas_fill_round_rect(canvas, ZD_PANEL_X + offset.x, ZD_PANEL_Y + offset.y, ZD_PANEL_W, ZD_PANEL_H,
                              ZD_RADIUS_MD, ZD_C_BG_PANEL);
    zd_canvas_draw_section_header(canvas, ZD_PANEL_INNER_X + offset.x,
                                  zd_baseline_for_cap_top(&zd_font_caption, PANEL_HEADING_CAP_TOP + offset.y),
                                  ZD_PANEL_INNER_W, &zd_font_caption, heading, heading_color, ZD_PAD_LABEL_RULE,
                                  ZD_STROKE_RULE, ZD_C_BORDER_MID);
}

// The track's own geometry, offset with everything else on the scene.
static zd_rect_t progress_rect(retention_offset_t offset)
{
    return (zd_rect_t){
        .x = ZD_PANEL_INNER_X + offset.x,
        .y = PANEL_TRACK_Y + offset.y,
        .width = ZD_TRACK_CELLS * ZD_TRACK_CELL_W + (ZD_TRACK_CELLS - 1) * ZD_TRACK_GAP,
        .height = ZD_TRACK_CELL_H,
    };
}

// draw_progress paints the track over the panel fill it sits on, clearing to
// that fill first so the band is self-contained: every pixel in it is written
// from the state alone, never from what the last frame left there.
//
// At the current radius the cells are hard-edged -- corner coverage lands on 0
// or full, never between -- so nothing would carry over today. That is a
// property of ZD_RADIUS_SM against this cell size, not of the design, and a
// softer corner would make each partial redraw blend over the last one's and
// drift a little further every step. The clear is one 308x14 fill; the
// alternative is a class of bug that only appears when someone adjusts a
// radius. tests/render checks the two paths agree.
static void draw_progress(zd_canvas_t *canvas, const zapdisplay_state_t *state, retention_offset_t offset)
{
    const zd_rect_t track = progress_rect(offset);

    zd_canvas_fill_rect(canvas, track.x, track.y, track.width, track.height, ZD_C_BG_PANEL);
    // One cell marching rather than a fill: the device is told a launch
    // started, never how far along it is. See ui/theme.h.
    zd_canvas_draw_progress_track(canvas, track.x, track.y, ZD_TRACK_CELLS, state->progress_phase % ZD_TRACK_CELLS, 1,
                                  ZD_TRACK_CELL_W, ZD_TRACK_CELL_H, ZD_TRACK_GAP, ZD_RADIUS_SM,
                                  zd_theme_accent(state->accent_color, state->has_accent), ZD_C_BORDER_SUBTLE);
}

bool zd_scenes_progress_rect(const zapdisplay_state_t *state, zd_rect_t *out)
{
    if (state->scene != ZAPDISPLAY_SCENE_LAUNCHING) {
        return false;
    }
    *out = progress_rect(retention_offset());
    return true;
}

void zd_scenes_draw_progress(zd_canvas_t *canvas, const zapdisplay_state_t *state)
{
    draw_progress(canvas, state, retention_offset());
}

static void draw_launching(zd_canvas_t *canvas, const zapdisplay_state_t *state)
{
    const retention_offset_t offset = retention_offset();

    draw_panel(canvas, field(state->system, "Unknown system"), ZD_C_TEXT_LABEL, offset);

    zd_canvas_draw_text_elided(canvas, ZD_PANEL_INNER_X + offset.x,
                               zd_baseline_for_cap_top(&zd_font_hero, PANEL_TITLE_CAP_TOP + offset.y), ZD_PANEL_INNER_W,
                               &zd_font_hero, field(state->title, "Untitled"), ZD_C_TEXT_PRIMARY);
    // Falls back through message so a host that sets only one still reads.
    zd_canvas_draw_text_elided(
        canvas, ZD_PANEL_INNER_X + offset.x, zd_baseline_for_cap_top(&zd_font_section, PANEL_STATUS_CAP_TOP + offset.y),
        ZD_PANEL_INNER_W, &zd_font_section, field(state->status, field(state->message, "Starting")), ZD_C_TEXT_VARIANT);
    draw_progress(canvas, state, offset);
}

static void draw_error(zd_canvas_t *canvas, const zapdisplay_state_t *state)
{
    const retention_offset_t offset = retention_offset();

    draw_panel(canvas, "Something went wrong", ZD_C_ERROR, offset);

    zd_canvas_draw_text_elided(
        canvas, ZD_PANEL_INNER_X + offset.x, zd_baseline_for_cap_top(&zd_font_title, ERROR_MESSAGE_CAP_TOP + offset.y),
        ZD_PANEL_INNER_W, &zd_font_title, field(state->message, "The host reported a failure"), ZD_C_TEXT_PRIMARY);
    zd_canvas_draw_text_elided(canvas, ZD_PANEL_INNER_X + offset.x,
                               zd_baseline_for_cap_top(&zd_font_section, ERROR_DETAIL_CAP_TOP + offset.y),
                               ZD_PANEL_INNER_W, &zd_font_section, state->status, ZD_C_TEXT_VARIANT);
    zd_canvas_draw_text_elided(canvas, ZD_PANEL_INNER_X + offset.x,
                               zd_baseline_for_cap_top(&zd_font_body, ERROR_ADVICE_CAP_TOP + offset.y),
                               ZD_PANEL_INNER_W, &zd_font_body, "Check Zaparoo Core", ZD_C_TEXT_LABEL);
}

// A toast is a transient band over whatever is already on screen. It composes
// with every scene, which is why token scan feedback is an overlay rather than
// a scene of its own: a scan should not throw away what you were looking at,
// and it must not need a state machine to put it back.
static void draw_toast(zd_canvas_t *canvas, const zapdisplay_state_t *state)
{
    const retention_offset_t offset = retention_offset();
    const int text_w = zd_canvas_text_width(&zd_font_body, state->toast);
    int width = text_w + 2 * TOAST_PAD_X;

    if (width > TOAST_MAX_W) {
        width = TOAST_MAX_W;
    }

    const int x = (ZD_SCREEN_W - width) / 2 + offset.x;
    const int y = TOAST_Y + offset.y;

    zd_canvas_fill_round_rect(canvas, x, y, width, TOAST_H, ZD_RADIUS_MD, ZD_C_SURFACE_CARD);
    zd_canvas_draw_text_centered(canvas, x + width / 2, zd_baseline_centered(&zd_font_body, y, TOAST_H),
                                 width - 2 * TOAST_PAD_X, &zd_font_body, state->toast, ZD_C_TEXT_PRIMARY);
}

void zd_scenes_draw(zd_canvas_t *canvas, const zapdisplay_state_t *state)
{
    switch (state->scene) {
    case ZAPDISPLAY_SCENE_LAUNCHING:
        draw_launching(canvas, state);
        break;
    case ZAPDISPLAY_SCENE_PLAYING:
        draw_playing(canvas, state);
        break;
    case ZAPDISPLAY_SCENE_ERROR:
        draw_error(canvas, state);
        break;
    case ZAPDISPLAY_SCENE_IDLE:
    default:
        draw_idle(canvas, state);
        break;
    }

    if (state->has_toast && state->toast[0] != '\0') {
        draw_toast(canvas, state);
    }
}
