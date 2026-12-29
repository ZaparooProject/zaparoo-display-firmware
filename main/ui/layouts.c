// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 The Zaparoo Project Contributors.

#include "ui/layouts.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "ui/image.h"
#include "ui/theme.h"

#define TEXT_MAX 96
// Titles are broken into lines recursively, on a small stack, so they are held at the
// size of the field they come from.
#define TITLE_MAX 64

// Content stays this far from every edge at every retention offset. A case covers
// the outermost few pixels of the panel, so only backgrounds may run to the edge.
#define INSET ZD_PAD_SCREEN_X
#define INSET_RIGHT (ZD_SCREEN_W - INSET)

// -- Words ------------------------------------------------------------------

static const char *or_else(const char *value, const char *fallback)
{
    return value[0] != '\0' ? value : fallback;
}

// to_upper copies text in capitals for the pixel face. Accented Latin-1 letters lose
// their accents: a capital that has to share its seven rows with one no longer looks
// like a capital.
static void to_upper(char *out, size_t size, const char *text)
{
    // U+00C0 to U+00DE. The lower case ones sit 0x20 above, in the same order.
    static const char FOLDED[] = "AAAAAAACEEEEIIIIDNOOOOO*OUUUUY ";
    size_t length = 0;

    while (*text != '\0' && length + 1 < size) {
        const uint8_t byte = (uint8_t)*text++;

        if (byte == 0xC3 && ((uint8_t)*text & 0xC0) == 0x80) {
            const int letter = (uint8_t)*text & 0x1F;
            if (letter < (int)sizeof(FOLDED) - 1 && FOLDED[letter] != '*' && FOLDED[letter] != ' ') {
                out[length++] = FOLDED[letter];
                text++;
                continue;
            }
        }
        out[length++] = byte >= 'a' && byte <= 'z' ? (char)(byte - 0x20) : (char)byte;
    }
    out[length] = '\0';
}

// join appends text to out, set apart from what is already there.
static void join(char *out, size_t size, const char *gap, const char *text)
{
    if (text[0] == '\0') {
        return;
    }
    if (out[0] != '\0') {
        strlcat(out, gap, size);
    }
    strlcat(out, text, size);
}

// format_hours writes a length of time the way a scoreboard would.
static void format_hours(char *out, size_t size, uint32_t seconds)
{
    snprintf(out, size, "%lu:%02lu", (unsigned long)(seconds / 3600), (unsigned long)(seconds / 60 % 60));
}

#define LINES_MAX 3

typedef struct {
    char line[LINES_MAX][TITLE_MAX];
    int count;
} lines_t;

typedef int (*measure_t)(const char *text);

static int measure_pixel(const char *text)
{
    return zd_canvas_pixel_text_width(text, 1);
}

static int measure_display(const char *text)
{
    return zd_canvas_text_width(&zd_font_display, text);
}

static int measure_hero(const char *text)
{
    return zd_canvas_text_width(&zd_font_hero, text);
}

static int measure_title(const char *text)
{
    return zd_canvas_text_width(&zd_font_title, text);
}

static int widest(const lines_t *lines, measure_t measure)
{
    int width = 0;

    for (int i = 0; i < lines->count; ++i) {
        const int line = measure(lines->line[i]);
        width = line > width ? line : width;
    }
    return width;
}

// balance breaks text over at most count lines at the spaces that keep the widest
// line narrowest. Text with too few spaces comes back on fewer lines.
static lines_t balance(const char *text, int count, measure_t measure)
{
    lines_t best = {.count = 1};

    strlcpy(best.line[0], text, sizeof(best.line[0]));
    if (count <= 1) {
        return best;
    }
    int best_width = measure(text);

    for (const char *space = strchr(text, ' '); space != NULL; space = strchr(space + 1, ' ')) {
        lines_t rest = balance(space + 1, count - 1, measure);
        lines_t split = {.count = rest.count + 1};

        strlcpy(split.line[0], text, sizeof(split.line[0]));
        split.line[0][space - text] = '\0';
        memcpy(split.line[1], rest.line[0], (size_t)rest.count * TITLE_MAX);
        const int width = widest(&split, measure);
        if (width < best_width) {
            best_width = width;
            best = split;
        }
    }
    return best;
}

// -- Pixel text placement ---------------------------------------------------

// pixel_scale returns the largest scale up to limit at which text fits width.
static int pixel_scale(const char *text, int width, int limit)
{
    const int natural = measure_pixel(text);
    int scale = limit;

    while (scale > 1 && natural * scale > width) {
        scale--;
    }
    return scale;
}

// clip_pixel shortens text that would not fit width even at this scale.
static void clip_pixel(char *text, int width, int scale)
{
    size_t length = strlen(text);

    while (length > 0 && zd_canvas_pixel_text_width(text, scale) > width) {
        length--;
        while (length > 0 && ((uint8_t)text[length] & 0xC0) == 0x80) {
            length--;
        }
        text[length] = '\0';
    }
}

// draw_pixel_fit draws capitals in the space given, as large as they fit up to
// limit and never smaller than floor. Returns the scale used.
static int draw_pixel_fit(zd_canvas_t *canvas, int x, int y, int width, int floor, int limit, const char *text,
                          uint16_t color)
{
    char capitals[TEXT_MAX];
    int scale;

    to_upper(capitals, sizeof(capitals), text);
    scale = pixel_scale(capitals, width, limit);
    if (scale < floor) {
        scale = floor;
    }
    clip_pixel(capitals, width, scale);
    // Centred on the height it would have had at the limit, so a line that had to
    // shrink still sits where the eye expects it.
    zd_canvas_draw_pixel_text(canvas, x, y + (limit - scale) * ZD_PIXEL_CAP / 2, scale, capitals, color);
    return scale;
}

static void draw_pixel_right(zd_canvas_t *canvas, int right, int y, int scale, const char *text, uint16_t color)
{
    zd_canvas_draw_pixel_text(canvas, right - zd_canvas_pixel_text_width(text, scale), y, scale, text, color);
}

static void draw_pixel_centered(zd_canvas_t *canvas, int center, int y, int scale, const char *text, uint16_t color)
{
    zd_canvas_draw_pixel_text(canvas, center - zd_canvas_pixel_text_width(text, scale) / 2, y, scale, text, color);
}

typedef struct {
    lines_t lines;
    int scale;
    int pitch;
    int height;
} pixel_title_t;

// fit_pixel_title finds how many lines let a title be drawn largest in the space
// given. leading is the space between lines, in the face's own pixels.
static pixel_title_t fit_pixel_title(const char *title, int width, int height, int limit, int leading)
{
    pixel_title_t best = {.scale = 0};
    char capitals[TITLE_MAX];

    to_upper(capitals, sizeof(capitals), title);
    for (int count = 1; count <= LINES_MAX; ++count) {
        pixel_title_t fit = {.lines = balance(capitals, count, measure_pixel)};
        const int rows = (fit.lines.count - 1) * (ZD_PIXEL_CELL + leading) + ZD_PIXEL_CAP;
        const int natural = widest(&fit.lines, measure_pixel);

        fit.scale = limit;
        while (fit.scale > 2 && (natural * fit.scale > width || rows * fit.scale > height)) {
            fit.scale--;
        }
        if (fit.scale > best.scale) {
            best = fit;
            best.pitch = (ZD_PIXEL_CELL + leading) * fit.scale;
            best.height = rows * fit.scale;
        }
    }
    for (int i = 0; i < best.lines.count; ++i) {
        clip_pixel(best.lines.line[i], width, best.scale);
    }
    return best;
}

// join_pixel appends text to a line of pixel text only if the line still fits width
// at a size worth reading. Facts are dropped whole rather than cut or shrunk.
static void join_pixel(char *out, size_t size, const char *text, int width)
{
    char longer[TEXT_MAX];

    strlcpy(longer, out, sizeof(longer));
    join(longer, sizeof(longer), "  ", text);
    if (out[0] == '\0' || zd_canvas_pixel_text_width(longer, 2) <= width) {
        strlcpy(out, longer, size);
    }
}

// -- Artwork ----------------------------------------------------------------

static zd_image_t cover_of(const zapdisplay_state_t *state)
{
    zd_image_t cover = {state->cover_rgb565, state->cover_width, state->cover_height};

    if (cover.width > ZD_COVER_MAX_WIDTH || cover.height > ZD_COVER_MAX_HEIGHT) {
        cover.pixels = NULL;
    }
    return cover;
}

// fit_within scales a cover's size to the largest that fits, keeping its shape.
static void fit_within(const zd_image_t *image, int max_width, int max_height, int *width, int *height)
{
    *height = max_height;
    *width = image->width * max_height / image->height;
    if (*width > max_width) {
        *width = max_width;
        *height = image->height * max_width / image->width;
    }
    // A sliver of a cover would otherwise round away to nothing.
    *width = *width > 0 ? *width : 1;
    *height = *height > 0 ? *height : 1;
}

static uint16_t accent_of(const zapdisplay_state_t *state, const zd_image_t *cover)
{
    if (state->has_accent) {
        return zd_theme_accent(state->accent_color, true);
    }
    return zd_image_accent(cover, ZD_C_ACCENT);
}

// draw_headline sets a title in the largest of three sizes that holds it, over up to
// three lines at the smallest, centred on center_y. Returns the y below it.
static int draw_headline(zd_canvas_t *canvas, int x, int center_y, int width, const char *text, uint16_t color)
{
    static const struct {
        const zd_font_t *font;
        measure_t measure;
        int lines;
    } SIZES[] = {
        {&zd_font_display, measure_display, 1},
        {&zd_font_display, measure_display, 2},
        {&zd_font_hero, measure_hero, 2},
        {&zd_font_title, measure_title, 3},
    };
    const zd_font_t *font = NULL;
    lines_t lines = {.count = 0};

    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); ++i) {
        font = SIZES[i].font;
        lines = balance(text, SIZES[i].lines, SIZES[i].measure);
        if (widest(&lines, SIZES[i].measure) <= width) {
            break;
        }
    }

    const int pitch = font->line_height * 9 / 10;
    int y = center_y - (font->cap_height + (lines.count - 1) * pitch) / 2;

    for (int i = 0; i < lines.count; ++i) {
        zd_canvas_draw_text_elided(canvas, x, zd_baseline_for_cap_top(font, y), width, font, lines.line[i], color);
        y += pitch;
    }
    return y - pitch + font->cap_height + font->descent;
}

// -- Label ------------------------------------------------------------------

#define LABEL_BAND_H 58
#define LABEL_STRIP_H 6
#define LABEL_ART_Y 82
#define LABEL_ART_H 220
#define LABEL_ART_W 360

static void draw_label(zd_canvas_t *canvas, const zapdisplay_state_t *state, int dx, int dy)
{
    const zd_image_t cover = cover_of(state);
    const uint16_t accent = accent_of(state, &cover);
    int x = INSET + dx;

    if (zd_image_valid(&cover)) {
        int width;
        int height;

        zd_canvas_draw_backdrop(canvas, 0, 0, ZD_SCREEN_W, ZD_SCREEN_H, &cover, 6);
        fit_within(&cover, LABEL_ART_W, LABEL_ART_H, &width, &height);
        zd_canvas_blit_scaled(canvas, x, LABEL_ART_Y + (LABEL_ART_H - height) / 2 + dy, width, height, &cover, 15);
        x += width + ZD_PAD_GUTTER + 8;
    } else {
        zd_canvas_fill_rect(canvas, 0, 0, ZD_SCREEN_W, ZD_SCREEN_H, zd_color_dim(accent, 3));
    }

    zd_canvas_fill_rect(canvas, 0, 0, ZD_SCREEN_W, LABEL_BAND_H + dy, ZD_C_LABEL_PAPER);
    zd_canvas_fill_rect(canvas, 0, LABEL_BAND_H + dy, ZD_SCREEN_W, LABEL_STRIP_H, accent);

    const int band_y = 20 + dy;
    int system_w = INSET_RIGHT - INSET;
    if (state->year[0] != '\0') {
        draw_pixel_right(canvas, INSET_RIGHT + dx, band_y, 3, state->year, ZD_C_LABEL_INK);
        system_w -= zd_canvas_pixel_text_width(state->year, 3) + ZD_PAD_GUTTER;
    }
    draw_pixel_fit(canvas, INSET + dx, band_y, system_w, 2, 3, or_else(state->system, "Unknown system"),
                   ZD_C_LABEL_INK);

    char facts[TEXT_MAX] = "";
    join(facts, sizeof(facts), "   ", state->developer);
    join(facts, sizeof(facts), "   ", state->genre);
    if (facts[0] == '\0') {
        strlcpy(facts, state->message, sizeof(facts));
    }

    const int width = INSET_RIGHT + dx - x;
    const int center = LABEL_ART_Y + LABEL_ART_H / 2 - (facts[0] != '\0' ? 22 : 0) + dy;
    const int below = draw_headline(canvas, x, center, width, or_else(state->title, "Untitled"), ZD_C_WHITE);
    zd_canvas_draw_text_elided(canvas, x, zd_baseline_for_cap_top(&zd_font_section, below + 14), width,
                               &zd_font_section, facts, ZD_C_TEXT_PRIMARY);
}

// -- Scoreboard -------------------------------------------------------------

#define SCORE_COLUMNS 4
#define SCORE_RULE_Y 92
#define SCORE_ART_Y 112
#define SCORE_ART_H 188

typedef struct {
    const char *label;
    char value[24];
    uint16_t color;
} score_t;

static int collect_scores(const zapdisplay_state_t *state, score_t scores[SCORE_COLUMNS])
{
    int count = 0;

    if (state->player[0] != '\0') {
        scores[count] = (score_t){.label = "PLAYER 1", .color = ZD_C_SCORE_PLAYER};
        to_upper(scores[count++].value, sizeof(scores[0].value), state->player);
    }
    if (state->has_elapsed) {
        scores[count] = (score_t){.label = "PLAY TIME", .color = ZD_C_SCORE_LABEL};
        format_hours(scores[count++].value, sizeof(scores[0].value), state->elapsed_seconds);
    }
    if (state->has_today) {
        scores[count] = (score_t){.label = "TODAY", .color = ZD_C_SCORE_LABEL};
        format_hours(scores[count++].value, sizeof(scores[0].value), state->today_seconds);
    }
    if (state->has_play_count) {
        scores[count] = (score_t){.label = "PLAYED", .color = ZD_C_SCORE_LABEL};
        snprintf(scores[count++].value, sizeof(scores[0].value), "x%lu", (unsigned long)state->play_count);
    }
    // Known without a host that keeps count, so the row is never left bare.
    if (count < SCORE_COLUMNS && state->players[0] != '\0') {
        scores[count] = (score_t){.label = "PLAYERS", .color = ZD_C_SCORE_LABEL};
        strlcpy(scores[count++].value, state->players, sizeof(scores[0].value));
    }
    if (count < SCORE_COLUMNS && state->clock_minutes >= 0) {
        const int minutes = state->clock_minutes % 1440;
        scores[count] = (score_t){.label = "TIME", .color = ZD_C_SCORE_LABEL};
        snprintf(scores[count++].value, sizeof(scores[0].value), "%02d:%02d", minutes / 60, minutes % 60);
    }
    return count;
}

static void draw_scoreboard(zd_canvas_t *canvas, const zapdisplay_state_t *state, int dx, int dy)
{
    const zd_image_t cover = cover_of(state);
    score_t scores[SCORE_COLUMNS];
    const int count = collect_scores(state, scores);
    int x = INSET + dx;

    for (int i = 0; i < count; ++i) {
        const int column = (INSET_RIGHT - INSET) / count;
        const int left = INSET + dx + i * column;

        zd_canvas_draw_pixel_text(canvas, left, 24 + dy, 2, scores[i].label, scores[i].color);
        draw_pixel_fit(canvas, left, 52 + dy, column - 16, 2, 3, scores[i].value, ZD_C_WHITE);
    }
    zd_canvas_fill_rect(canvas, INSET + dx, SCORE_RULE_Y + dy, INSET_RIGHT - INSET, 4, ZD_C_BORDER_MID);

    if (zd_image_valid(&cover)) {
        int width;
        int height;

        fit_within(&cover, 320, SCORE_ART_H, &width, &height);
        zd_canvas_blit_scaled(canvas, x, SCORE_ART_Y + (SCORE_ART_H - height) / 2 + dy, width, height, &cover, 15);
        x += width + 32;
    }

    const int width = INSET_RIGHT + dx - x;
    const pixel_title_t title = fit_pixel_title(or_else(state->title, "Untitled"), width, 124, 5, 3);
    int y = SCORE_ART_Y + 4 + (124 - title.height) / 2 + dy;

    for (int i = 0; i < title.lines.count; ++i, y += title.pitch) {
        zd_canvas_draw_pixel_text(canvas, x + title.scale, y + title.scale, title.scale, title.lines.line[i],
                                  ZD_C_SCORE_SHADOW);
        zd_canvas_draw_pixel_text(canvas, x, y, title.scale, title.lines.line[i], ZD_C_SCORE_TITLE);
    }

    char facts[TEXT_MAX] = "";
    join_pixel(facts, sizeof(facts), or_else(state->system, "Unknown system"), width);
    join_pixel(facts, sizeof(facts), state->year, width);
    join_pixel(facts, sizeof(facts), state->genre, width);
    draw_pixel_fit(canvas, x, 262 + dy, width, 2, 3, facts, ZD_C_SCORE_FACTS);
}

// -- System -----------------------------------------------------------------

typedef enum {
    MOTIF_GRID, // a floor running to the horizon
    MOTIF_BARS, // bands of colour
    MOTIF_DOTS, // a field of discs
} motif_t;

typedef struct {
    const char *match; // part of the system's name, in capitals
    uint16_t color;
    motif_t motif;
} system_look_t;

// Looks for the systems people actually have, first match wins, so a longer name
// comes before one it contains. Everything else gets the grid in its artwork's own
// colour, which is why this list does not have to be complete.
static const system_look_t LOOKS[] = {
    {"SUPER NINTENDO", ZD_RGB(150, 130, 230), MOTIF_DOTS},
    {"SUPER NES", ZD_RGB(150, 130, 230), MOTIF_DOTS},
    {"SUPER FAMICOM", ZD_RGB(150, 130, 230), MOTIF_DOTS},
    {"SNES", ZD_RGB(150, 130, 230), MOTIF_DOTS},
    {"NINTENDO ENTERTAINMENT", ZD_RGB(230, 50, 50), MOTIF_BARS},
    {"FAMICOM", ZD_RGB(200, 40, 50), MOTIF_BARS},
    {"NES", ZD_RGB(230, 50, 50), MOTIF_BARS},
    {"NINTENDO 64", ZD_RGB(60, 180, 80), MOTIF_DOTS},
    {"GAME BOY ADVANCE", ZD_RGB(120, 100, 240), MOTIF_DOTS},
    {"GAME BOY", ZD_RGB(140, 180, 40), MOTIF_DOTS},
    {"VIRTUAL BOY", ZD_RGB(230, 20, 30), MOTIF_GRID},
    {"GENESIS", ZD_RGB(60, 130, 255), MOTIF_GRID},
    {"MEGA DRIVE", ZD_RGB(60, 130, 255), MOTIF_GRID},
    {"SEGA CD", ZD_RGB(70, 160, 255), MOTIF_GRID},
    {"MEGA CD", ZD_RGB(70, 160, 255), MOTIF_GRID},
    {"32X", ZD_RGB(255, 120, 40), MOTIF_GRID},
    {"MASTER SYSTEM", ZD_RGB(230, 60, 60), MOTIF_GRID},
    {"GAME GEAR", ZD_RGB(60, 190, 220), MOTIF_GRID},
    {"SATURN", ZD_RGB(90, 120, 230), MOTIF_BARS},
    {"DREAMCAST", ZD_RGB(255, 130, 40), MOTIF_DOTS},
    {"PLAYSTATION", ZD_RGB(130, 150, 190), MOTIF_BARS},
    {"NEO GEO", ZD_RGB(240, 190, 50), MOTIF_BARS},
    {"NEO-GEO", ZD_RGB(240, 190, 50), MOTIF_BARS},
    {"TURBOGRAFX", ZD_RGB(255, 130, 40), MOTIF_BARS},
    {"PC ENGINE", ZD_RGB(255, 130, 40), MOTIF_BARS},
    {"ATARI", ZD_RGB(230, 110, 40), MOTIF_BARS},
    {"ARCADE", ZD_RGB(230, 60, 200), MOTIF_GRID},
    {"COMMODORE", ZD_RGB(120, 130, 230), MOTIF_BARS},
    {"AMIGA", ZD_RGB(230, 70, 60), MOTIF_GRID},
    {"MSX", ZD_RGB(70, 130, 230), MOTIF_BARS},
    {"SPECTRUM", ZD_RGB(220, 50, 50), MOTIF_BARS},
};

static bool is_word_char(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

// has_words reports whether name contains words as whole words. A plain substring
// match would find NES in GENESIS.
static bool has_words(const char *name, const char *words)
{
    const size_t length = strlen(words);

    for (const char *at = strstr(name, words); at != NULL; at = strstr(at + 1, words)) {
        if ((at == name || !is_word_char(at[-1])) && !is_word_char(at[length])) {
            return true;
        }
    }
    return false;
}

static system_look_t look_of(const zapdisplay_state_t *state, const zd_image_t *cover)
{
    char name[sizeof(state->system)];

    to_upper(name, sizeof(name), state->system);
    for (size_t i = 0; i < sizeof(LOOKS) / sizeof(LOOKS[0]); ++i) {
        if (has_words(name, LOOKS[i].match)) {
            return LOOKS[i];
        }
    }
    return (system_look_t){"", accent_of(state, cover), MOTIF_GRID};
}

static void draw_grid(zd_canvas_t *canvas, uint16_t color, int dy)
{
    const int horizon = 150 + dy;
    const uint16_t line = zd_color_dim(color, 6);

    for (int i = 0; i < 40; ++i) {
        const uint16_t glow = zd_color_mix(ZD_C_BG_DEEP, color, (40 - i) * (40 - i), 40 * 40 * 3);
        zd_canvas_fill_rect(canvas, 0, horizon - i, ZD_SCREEN_W, 1, glow);
        zd_canvas_fill_rect(canvas, 0, horizon + i, ZD_SCREEN_W, 1, glow);
    }
    for (int y = horizon; y < ZD_SCREEN_H; ++y) {
        // Lines fan out from a point above the horizon, which is what gives the
        // floor its depth.
        const int depth = y - horizon + 34;
        for (int i = -24; i <= 24; ++i) {
            zd_canvas_fill_rect(canvas, ZD_SCREEN_W / 2 + i * depth * 4 / 5, y, 2, 1, line);
        }
    }
    for (int gap = 6, y = horizon; y < ZD_SCREEN_H; y += gap, gap = gap * 3 / 2) {
        zd_canvas_fill_rect(canvas, 0, y, ZD_SCREEN_W, 2, line);
    }
}

static void draw_bars(zd_canvas_t *canvas, uint16_t color, int dy)
{
    zd_canvas_fill_rect(canvas, 0, 0, ZD_SCREEN_W, ZD_SCREEN_H, zd_color_dim(color, 2));
    for (int i = 0; i < 5; ++i) {
        zd_canvas_fill_rect(canvas, 0, 206 + i * 24 + dy, ZD_SCREEN_W, 14, zd_color_dim(color, 4 + i));
    }
}

static void draw_dots(zd_canvas_t *canvas, uint16_t color, int dy)
{
    enum { PITCH = 40 };

    zd_canvas_fill_rect(canvas, 0, 0, ZD_SCREEN_W, ZD_SCREEN_H, zd_color_dim(color, 2));
    for (int row = 0; row * PITCH < ZD_SCREEN_H + PITCH; ++row) {
        // Discs swell towards the bottom, like a printed halftone.
        const int size = 6 + row * 4;
        for (int x = (row & 1) * PITCH / 2; x < ZD_SCREEN_W + PITCH; x += PITCH) {
            zd_canvas_fill_round_rect(canvas, x - size / 2, row * PITCH - size / 2 + dy, size, size, size / 2,
                                      zd_color_dim(color, 4));
        }
    }
}

#define FACT_Y 200
#define FACT_W 168
#define FACT_H 92
#define FACT_GAP 16

static void draw_fact(zd_canvas_t *canvas, int x, int y, const char *label, const char *value, uint16_t color)
{
    const int center = x + FACT_W / 2;
    char capitals[TEXT_MAX];

    zd_canvas_fill_round_rect(canvas, x, y, FACT_W, FACT_H, ZD_RADIUS_MD, color);
    zd_canvas_fill_round_rect(canvas, x + 3, y + 3, FACT_W - 6, FACT_H - 6, ZD_RADIUS_SM, zd_color_dim(color, 2));
    to_upper(capitals, sizeof(capitals), value);
    draw_pixel_centered(canvas, center, y + 20, pixel_scale(capitals, FACT_W - 16, 3), capitals, ZD_C_WHITE);
    draw_pixel_centered(canvas, center, y + 58, 2, label, zd_color_mix(color, ZD_C_WHITE, 1, 3));
}

static void draw_system(zd_canvas_t *canvas, const zapdisplay_state_t *state, int dx, int dy)
{
    const zd_image_t cover = cover_of(state);
    const system_look_t look = look_of(state, &cover);
    int x = INSET + dx;

    switch (look.motif) {
    case MOTIF_BARS:
        draw_bars(canvas, look.color, dy);
        break;
    case MOTIF_DOTS:
        draw_dots(canvas, look.color, dy);
        break;
    case MOTIF_GRID:
    default:
        draw_grid(canvas, look.color, dy);
        break;
    }

    if (zd_image_valid(&cover)) {
        int width;
        int height;

        fit_within(&cover, 380, 272, &width, &height);
        const int y = (ZD_SCREEN_H - height) / 2 + dy;
        zd_canvas_fill_rect(canvas, x + 8, y + 8, width, height, 0x0000);
        zd_canvas_blit_scaled(canvas, x, y, width, height, &cover, 15);
        x += width + 40;
    }

    const int width = INSET_RIGHT + dx - x;
    draw_pixel_fit(canvas, x, 34 + dy, width, 2, 3, or_else(state->system, "Unknown system"),
                   zd_color_mix(look.color, ZD_C_WHITE, 1, 3));
    draw_headline(canvas, x, 122 + dy, width, or_else(state->title, "Untitled"), ZD_C_WHITE);

    char elapsed[16] = "";
    if (state->has_elapsed) {
        format_hours(elapsed, sizeof(elapsed), state->elapsed_seconds);
    }
    const struct {
        const char *label;
        const char *value;
    } facts[] = {{"YEAR", state->year}, {"PLAYERS", state->players}, {"PLAYED", elapsed}};
    for (size_t i = 0, left = 0; i < sizeof(facts) / sizeof(facts[0]); ++i) {
        // Dropped rather than squeezed when wide artwork leaves no room for it.
        if (facts[i].value[0] == '\0' || (int)left + FACT_W > width) {
            continue;
        }
        draw_fact(canvas, x + (int)left, FACT_Y + dy, facts[i].label, facts[i].value, look.color);
        left += FACT_W + FACT_GAP;
    }
}

// -- Marquee ----------------------------------------------------------------

#define MARQUEE_TITLE_W 580
#define MARQUEE_TITLE_H 176

static void draw_marquee_rays(zd_canvas_t *canvas, uint16_t accent)
{
    const uint16_t colors[] = {accent, ZD_RGB(255, 200, 40), ZD_RGB(255, 80, 60)};

    for (int y = 0; y < ZD_SCREEN_H; ++y) {
        const int lean = (ZD_SCREEN_H / 2 - y) * 34 / (ZD_SCREEN_H / 2);
        for (int i = 0; i < 8; ++i) {
            const uint16_t color = zd_color_dim(colors[i % 3], 15 - i);
            const int reach = 326 + i * 26 + lean;

            zd_canvas_fill_rect(canvas, ZD_SCREEN_W / 2 + reach, y, 14, 1, color);
            zd_canvas_fill_rect(canvas, ZD_SCREEN_W / 2 - reach - 14, y, 14, 1, color);
        }
    }
}

static void draw_marquee(zd_canvas_t *canvas, const zapdisplay_state_t *state, int dx, int dy)
{
    const zd_image_t cover = cover_of(state);
    const int center = ZD_SCREEN_W / 2 + dx;

    zd_canvas_fill_rect(canvas, 0, 0, ZD_SCREEN_W, ZD_SCREEN_H, ZD_C_MARQUEE_BG);
    draw_marquee_rays(canvas, accent_of(state, &cover));

    const pixel_title_t title =
        fit_pixel_title(or_else(state->title, "Untitled"), MARQUEE_TITLE_W, MARQUEE_TITLE_H, 9, 3);
    const int outline = title.scale > 4 ? title.scale / 2 : 2;
    int y = 72 + (MARQUEE_TITLE_H - title.height) / 2 + dy;

    for (int i = 0; i < title.lines.count; ++i, y += title.pitch) {
        const char *line = title.lines.line[i];
        const int x = center - zd_canvas_pixel_text_width(line, title.scale) / 2;

        zd_canvas_draw_pixel_text(canvas, x, y + outline * 2, title.scale, line, ZD_C_MARQUEE_SHADOW);
        for (int step = 0; step < 9; ++step) {
            zd_canvas_draw_pixel_text(canvas, x + (step % 3 - 1) * outline, y + (step / 3 - 1) * outline, title.scale,
                                      line, ZD_C_WHITE);
        }
        zd_canvas_draw_pixel_text_shaded(canvas, x, y, title.scale, line, ZD_C_MARQUEE_TOP, ZD_C_MARQUEE_BOTTOM);
    }

    char facts[TEXT_MAX] = "";
    char capitals[TEXT_MAX];
    join_pixel(facts, sizeof(facts), or_else(state->system, "Unknown system"), MARQUEE_TITLE_W);
    join_pixel(facts, sizeof(facts), state->year, MARQUEE_TITLE_W);
    to_upper(capitals, sizeof(capitals), facts);
    clip_pixel(capitals, MARQUEE_TITLE_W, 2);
    draw_pixel_centered(canvas, center, 30 + dy, 2, capitals, ZD_C_WHITE);

    to_upper(capitals, sizeof(capitals), or_else(state->status, "Playing"));
    if (state->has_elapsed) {
        char elapsed[16];
        format_hours(elapsed, sizeof(elapsed), state->elapsed_seconds);
        join(capitals, sizeof(capitals), " ", elapsed);
    }
    clip_pixel(capitals, MARQUEE_TITLE_W, 2);
    draw_pixel_centered(canvas, center, 276 + dy, 2, capitals, ZD_C_MARQUEE_TOP);
}

// -- Handheld ---------------------------------------------------------------

static void draw_handheld(zd_canvas_t *canvas, const zapdisplay_state_t *state, int dx, int dy)
{
    static const uint16_t SHADES[4] = {ZD_C_LCD_0, ZD_C_LCD_1, ZD_C_LCD_2, ZD_C_LCD_3};
    enum { CELL = 3, FRAME = 9 };
    const zd_image_t cover = cover_of(state);
    int x = INSET + dx;

    zd_canvas_fill_rect(canvas, 0, 0, ZD_SCREEN_W, ZD_SCREEN_H, ZD_C_LCD_3);

    if (zd_image_valid(&cover)) {
        int width;
        int height;

        fit_within(&cover, 360 / CELL, 252 / CELL, &width, &height);
        const int outer_w = width * CELL + 2 * FRAME;
        const int outer_h = height * CELL + 2 * FRAME;
        const int y = (ZD_SCREEN_H - outer_h) / 2 + dy;
        zd_canvas_fill_rect(canvas, x, y, outer_w, outer_h, ZD_C_LCD_0);
        zd_canvas_blit_shades(canvas, x + FRAME, y + FRAME, width, height, CELL, &cover, SHADES);
        x += outer_w + 36;
    }

    const int width = INSET_RIGHT + dx - x;
    const pixel_title_t title = fit_pixel_title(or_else(state->title, "Untitled"), width, 104, 4, 4);
    int y = 30 + (104 - title.height) / 2 + dy;

    for (int i = 0; i < title.lines.count; ++i, y += title.pitch) {
        zd_canvas_draw_pixel_text(canvas, x, y, title.scale, title.lines.line[i], ZD_C_LCD_0);
    }

    zd_canvas_fill_rect(canvas, x, 148 + dy, width, 6, ZD_C_LCD_1);

    char facts[TEXT_MAX] = "";
    join_pixel(facts, sizeof(facts), or_else(state->system, "Unknown system"), width);
    join_pixel(facts, sizeof(facts), state->year, width);
    draw_pixel_fit(canvas, x, 176 + dy, width, 2, 3, facts, ZD_C_LCD_1);

    if (state->has_elapsed) {
        char elapsed[16];
        format_hours(elapsed, sizeof(elapsed), state->elapsed_seconds);
        zd_canvas_draw_pixel_text(canvas, x, 236 + dy, 3, "TIME", ZD_C_LCD_1);
        zd_canvas_draw_pixel_text(canvas, x + 5 * ZD_PIXEL_CELL * 3, 226 + dy, 6, elapsed, ZD_C_LCD_0);
    }
}

void zd_layout_draw_playing(zd_canvas_t *canvas, const zapdisplay_state_t *state, int dx, int dy)
{
    switch (state->view) {
    case ZAPDISPLAY_VIEW_SCOREBOARD:
        draw_scoreboard(canvas, state, dx, dy);
        break;
    case ZAPDISPLAY_VIEW_SYSTEM:
        draw_system(canvas, state, dx, dy);
        break;
    case ZAPDISPLAY_VIEW_MARQUEE:
        draw_marquee(canvas, state, dx, dy);
        break;
    case ZAPDISPLAY_VIEW_HANDHELD:
        draw_handheld(canvas, state, dx, dy);
        break;
    case ZAPDISPLAY_VIEW_LABEL:
    default:
        draw_label(canvas, state, dx, dy);
        break;
    }
}

// -- Attract ----------------------------------------------------------------

#define ATTRACT_STRIP_Y 20
#define ATTRACT_STRIP_GAP 10
#define ATTRACT_HEADLINE "INSERT CARD"
#define ATTRACT_HEADLINE_SCALE 6

#define ATTRACT_STRIP_FILLED 5

// draw_strip lays the recent covers edge to edge behind the headline.
static void draw_strip(zd_canvas_t *canvas, const zapdisplay_state_t *state, int dx, int dy)
{
    enum { PITCH = ZD_RECENT_W + ATTRACT_STRIP_GAP, SLOTS = ZD_SCREEN_W / PITCH + 2 };
    const int left = (ZD_SCREEN_W - SLOTS * PITCH + ATTRACT_STRIP_GAP) / 2 + dx;

    for (int i = 0; i < SLOTS; ++i) {
        const zd_image_t cover = {state->recent[i % state->recent_count], ZD_RECENT_W, ZD_RECENT_H};

        if (zd_image_valid(&cover)) {
            zd_canvas_blit_scaled(canvas, left + i * PITCH, ATTRACT_STRIP_Y + dy, ZD_RECENT_W, ZD_RECENT_H, &cover, 8);
        }
    }
}

// draw_flanks stands the two newest covers either side of the headline, for a device
// that has not seen enough games to fill the strip without repeating itself.
static void draw_flanks(zd_canvas_t *canvas, const zapdisplay_state_t *state, int dx, int dy)
{
    const int x[2] = {INSET + dx, INSET_RIGHT - ZD_RECENT_W + dx};

    for (int i = 0; i < 2 && i < state->recent_count; ++i) {
        const zd_image_t cover = {state->recent[i], ZD_RECENT_W, ZD_RECENT_H};

        if (zd_image_valid(&cover)) {
            zd_canvas_blit_scaled(canvas, x[i], ATTRACT_STRIP_Y + dy, ZD_RECENT_W, ZD_RECENT_H, &cover, 15);
        }
    }
}

void zd_layout_draw_attract(zd_canvas_t *canvas, const zapdisplay_state_t *state, int dx, int dy, bool headline,
                            bool clock, bool last_played)
{
    const bool strip = last_played && state->recent_count >= ATTRACT_STRIP_FILLED;

    if (strip) {
        draw_strip(canvas, state, dx, dy);
    } else {
        draw_grid(canvas, ZD_C_ACCENT, dy);
        if (last_played) {
            draw_flanks(canvas, state, dx, dy);
        }
    }

    if (headline) {
        const int width = zd_canvas_pixel_text_width(ATTRACT_HEADLINE, ATTRACT_HEADLINE_SCALE);
        const int x = (ZD_SCREEN_W - width) / 2 + dx;
        const int y = ATTRACT_STRIP_Y + (ZD_RECENT_H - ATTRACT_HEADLINE_SCALE * ZD_PIXEL_CAP) / 2 + dy;

        if (strip) {
            zd_canvas_fill_rect(canvas, x - 26, y - 24, width + 46, ATTRACT_HEADLINE_SCALE * ZD_PIXEL_CAP + 48, 0x0000);
        }
        zd_canvas_draw_pixel_text(canvas, x + 4, y + 4, ATTRACT_HEADLINE_SCALE, ATTRACT_HEADLINE, ZD_C_HEADLINE_SHADOW);
        zd_canvas_draw_pixel_text(canvas, x, y, ATTRACT_HEADLINE_SCALE, ATTRACT_HEADLINE, ZD_C_HEADLINE);
    }

    int right = INSET_RIGHT + dx;
    if (clock) {
        char time[8];
        const int minutes = (state->clock_minutes % 1440 + 1440) % 1440;

        snprintf(time, sizeof(time), "%02d:%02d", minutes / 60, minutes % 60);
        draw_pixel_right(canvas, right, 262 + dy, 3, time, ZD_C_TEXT_LABEL);
        right -= zd_canvas_pixel_text_width(time, 3) + ZD_PAD_GUTTER;
    }

    const int left = INSET + dx;
    if (last_played) {
        zd_canvas_draw_pixel_text(canvas, left, 228 + dy, 2, "LAST PLAYED",
                                  zd_color_mix(ZD_C_ACCENT, ZD_C_WHITE, 1, 3));
        draw_pixel_fit(canvas, left, 262 + dy, right - left, 2, 3, state->last_title, ZD_C_WHITE);
    } else {
        draw_pixel_fit(canvas, left, 262 + dy, right - left, 2, 3, or_else(state->status, "Ready"), ZD_C_TEXT_VARIANT);
    }
}
