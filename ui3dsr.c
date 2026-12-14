/*
 * UI3DSR user interface - https://github.com/Papaiart/ui3dsr
 * Copyright (c) 2026 PapaiArt. SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR LicenseRef-PapaiArt-Commercial (see LICENSE, COMMERCIAL.md)
 */
#include "ui3dsr.h"
#include "ui3dsr_font.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

const ui3_font ui3_font_small = UI3_FONT_SMALL;
const ui3_font ui3_font_large = UI3_FONT_LARGE;

#define NO_CLIP INT64_MAX
#define FAR_OFF ((int64_t)1 << 30) /* text placed further out than this cannot reach any buffer */

void ui3_init(ui3 *ui, int width, int height, int scale)
{
    memset(ui, 0, sizeof *ui);
    ui->width = width > 0 ? width : 0;
    ui->height = height > 0 ? height : 0;
    ui->scale = scale < 1 ? 1 : scale > 255 ? 255 : scale;
    ui->focus = 0;
    ui->unit = 1;
    ui->safe_percent = 5;
    ui->panel_slot = -1;
    ui->clip_w = -1;
    ui->repeat_delay = 0.4f;
    ui->repeat_interval = 0.08f;
    ui->notice_time = 3.0f;
    ui->trail_delay = 0.5f;
    ui->trail_speed = 0.6f;
    ui->last_pointer_x = ui->last_pointer_y = INT32_MIN;
    ui3_style *s = &ui->style;
    s->text = ui3_rgb565(230, 232, 238);
    s->text_dim = ui3_rgb565(150, 155, 170);
    s->title_text = ui3_rgb565(255, 255, 255);
    s->text_shadow = ui3_rgb565(0, 0, 0);
    s->panel = ui3_rgb565(24, 28, 40);
    s->title = ui3_rgb565(52, 72, 120);
    s->border = ui3_rgb565(80, 96, 140);
    s->widget = ui3_rgb565(48, 56, 78);
    s->widget_hot = ui3_rgb565(66, 78, 108);
    s->widget_held = ui3_rgb565(36, 42, 60);
    s->accent = ui3_rgb565(90, 150, 240);
    s->focus = ui3_rgb565(255, 200, 80);
    s->panel_alpha = 220;
    s->dim = ui3_rgb565(0, 0, 0);
    s->dim_alpha = 140;
    s->padding = 2;
    s->spacing = 2;
    s->font = &ui3_font_small;
    s->title_font = &ui3_font_small;
    s->trail = ui3_rgb565(250, 230, 160);
}

/* ---- UTF-8 and glyphs ---- */

uint32_t ui3_utf8_next(const char *text, size_t length, size_t *i)
{
    const unsigned char *s = (const unsigned char *)text;
    size_t at = *i;
    if (at >= length) return 0xFFFD;
    unsigned lead = s[at];
    *i = at + 1; /* what a broken sequence moves */
    if (lead < 0x80) return lead;
    int more;
    uint32_t c, least;
    if (lead >= 0xC2 && lead <= 0xDF) { more = 1; c = lead & 0x1F; least = 0x80; }
    else if (lead >= 0xE0 && lead <= 0xEF) { more = 2; c = lead & 0x0F; least = 0x800; }
    else if (lead >= 0xF0 && lead <= 0xF4) { more = 3; c = lead & 0x07; least = 0x10000; }
    else return 0xFFFD; /* a continuation byte, C0, C1 or F5..FF */
    if (length - at - 1 < (size_t)more) return 0xFFFD;
    for (int k = 1; k <= more; k++) {
        unsigned next = s[at + k];
        if ((next & 0xC0) != 0x80) return 0xFFFD;
        c = c << 6 | (next & 0x3F);
    }
    if (c < least || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) return 0xFFFD;
    *i = at + 1 + (size_t)more;
    return c;
}

static const ui3_glyph *lookup(const ui3_font *font, uint32_t c)
{
    int count = font->glyph_count;
    if (count <= 0) return NULL;
    uint32_t first = font->glyphs[0].codepoint;
    if (c >= first && c - first < (uint32_t)count && font->glyphs[c - first].codepoint == c)
        return &font->glyphs[c - first]; /* ASCII in the built-in fonts */
    int low = 0, high = count - 1;
    while (low <= high) {
        int middle = low + (high - low) / 2;
        uint32_t m = font->glyphs[middle].codepoint;
        if (m == c) return &font->glyphs[middle];
        if (m < c) low = middle + 1;
        else high = middle - 1;
    }
    return NULL;
}

const ui3_glyph *ui3_font_glyph(const ui3_font *font, uint32_t c)
{
    const ui3_glyph *g = lookup(font, c);
    return g ? g : lookup(font, font->fallback);
}

/* ---- the core: commands, drawn at once or recorded ---- */

void ui3_draw_into(ui3 *ui, ui3_draw_fn draw, void *target)
{
    ui->draw = draw;
    ui->target = draw ? target : NULL;
}

void ui3_render(const ui3 *ui, ui3_draw_fn draw, void *target)
{
    if (!draw) return;
    for (int i = 0; i < ui->command_count; i++) draw(target, &ui->commands[i], ui->text);
}

void ui3_record(ui3 *ui, ui3_command *commands, int capacity, char *text, uint32_t text_capacity)
{
    ui->commands = commands;
    ui->command_capacity = commands && capacity > 0 ? capacity : 0;
    ui->text = commands ? text : NULL;
    ui->text_capacity = commands && text ? text_capacity : 0;
    ui->command_count = 0;
    ui->text_count = 0;
    ui->dropped_commands = 0;
}

static ui3_command *next_command(ui3 *ui)
{
    if (ui->command_count >= ui->command_capacity) { ui->dropped_commands++; return NULL; }
    ui3_command *c = &ui->commands[ui->command_count++];
    memset(c, 0, sizeof *c);
    return c;
}

/* a command drawn at once, its text (GLYPHS) from byte 0 of `text` */
static void draw_now(ui3 *ui, const ui3_command *c, const char *text)
{
    if (ui->draw) ui->draw(ui->target, c, text);
}

static void emit_rect(ui3 *ui, int x, int y, int w, int h, uint16_t color, uint8_t alpha)
{
    if (ui->clip_w >= 0) { /* inside a list: only what is in its box */
        int64_t x0 = x > ui->clip_x ? x : ui->clip_x, y0 = y > ui->clip_y ? y : ui->clip_y;
        int64_t x1 = (int64_t)x + w, y1 = (int64_t)y + h;
        if (x1 > (int64_t)ui->clip_x + ui->clip_w) x1 = (int64_t)ui->clip_x + ui->clip_w;
        if (y1 > (int64_t)ui->clip_y + ui->clip_h) y1 = (int64_t)ui->clip_y + ui->clip_h;
        if (x1 <= x0 || y1 <= y0) return;
        x = (int)x0; y = (int)y0; w = (int)(x1 - x0); h = (int)(y1 - y0);
    }
    if (!alpha || w <= 0 || h <= 0) return; /* nothing to draw */
    ui3_command now, *c = ui->commands ? next_command(ui) : &now;
    if (!c) return;
    memset(c, 0, sizeof *c);
    c->type = UI3_RECT;
    c->x = x; c->y = y; c->w = w; c->h = h;
    c->color = color;
    c->alpha = alpha;
    if (!ui->commands) draw_now(ui, c, NULL);
}

/* ---- the view: UI pixels to buffer pixels ---- */

static int clamp_int(int64_t v) { return v > INT32_MAX ? INT32_MAX : v < INT32_MIN ? INT32_MIN : (int)v; }

/* the size of a font pixel in buffer pixels, as a command holds it */
static int pixel_size(const ui3 *ui, int scale)
{
    int64_t k = (int64_t)scale * ui->unit;
    return k < 1 ? 1 : k > 255 ? 255 : (int)k;
}

static int px(const ui3 *ui) { return pixel_size(ui, ui->scale); }

/* Panels, cells and the cursor are kept within +-2^28 buffer pixels, far past any buffer: so that a position
   plus a size or two never overflows an int. */
static int coord(int64_t v) { const int64_t limit = (int64_t)1 << 28; return (int)(v > limit ? limit : v < -limit ? -limit : v); }

static int64_t at_x(const ui3 *ui, int x) { return ui->origin_x + (int64_t)x * ui->unit; }
static int64_t at_y(const ui3 *ui, int y) { return ui->origin_y + (int64_t)y * ui->unit; }

/* Half of a length of whole UI pixels, rounded as at 1x: so that a design drawn at 3x is the 1x one, every pixel
   3 x 3. */
static int64_t half(const ui3 *ui, int64_t length) { return length / ui->unit / 2 * ui->unit; }

static void update_view(ui3 *ui)
{
    int64_t width = ui->width, height = ui->height;
    if (ui->virtual_width <= 0 || ui->virtual_height <= 0) {
        ui->unit = 1;
        ui->origin_x = ui->origin_y = 0;
        return;
    }
    int64_t u = width / ui->virtual_width, v = height / ui->virtual_height;
    if (v < u) u = v;
    if (u < 1) u = 1;
    if (u > 65535) u = 65535;
    ui->unit = (int)u;
    ui->origin_x = clamp_int((width - ui->virtual_width * u) / 2); /* negative on a buffer smaller than the design: */
    ui->origin_y = clamp_int((height - ui->virtual_height * u) / 2); /* both sides lose the same */
}

void ui3_virtual(ui3 *ui, int width, int height)
{
    ui->virtual_width = width > 0 && height > 0 ? width : 0;
    ui->virtual_height = width > 0 && height > 0 ? height : 0;
    update_view(ui);
}

static int64_t floor_div(int64_t a, int64_t b) { return a / b - (a % b < 0); }

void ui3_safe_area(const ui3 *ui, int *x, int *y, int *width, int *height)
{
    int64_t w = ui->width, h = ui->height, u = ui->unit;
    int percent = ui->safe_percent < 0 ? 0 : ui->safe_percent > 49 ? 49 : ui->safe_percent;
    int64_t mx = w * percent / 100, my = h * percent / 100;
    /* whole UI pixels inside the margins */
    int64_t left = -floor_div(-(mx - ui->origin_x), u), top = -floor_div(-(my - ui->origin_y), u);
    int64_t right = floor_div(w - mx - ui->origin_x, u), bottom = floor_div(h - my - ui->origin_y, u);
    if (x) *x = clamp_int(left);
    if (y) *y = clamp_int(top);
    if (width) *width = clamp_int(right > left ? right - left : 0);
    if (height) *height = clamp_int(bottom > top ? bottom - top : 0);
}

void ui3_anchor(const ui3 *ui, ui3_anchor_point point, int width, int height, int dx, int dy, int *x, int *y)
{
    int sx, sy, sw, sh, p = point < 0 || point > 8 ? 0 : (int)point, column = p % 3, row = p / 3;
    ui3_safe_area(ui, &sx, &sy, &sw, &sh);
    int64_t left = sx + (column == 0 ? 0 : column == 1 ? ((int64_t)sw - width) / 2 : (int64_t)sw - width);
    int64_t top = sy + (row == 0 ? 0 : row == 1 ? ((int64_t)sh - height) / 2 : (int64_t)sh - height);
    if (x) *x = clamp_int(left + dx);
    if (y) *y = clamp_int(top + dy);
}

/* ---- setting text ---- */

typedef struct { const ui3_font *font; int k; } face;

static const ui3_font *font_or_default(const ui3_font *font) { return font ? font : &ui3_font_small; }

static face body_face(const ui3 *ui) { face f = { font_or_default(ui->style.font), px(ui) }; return f; }

/* the face text is drawn in (buffer pixels), and the one it is measured in for the caller (UI pixels) */
static face face_of(const ui3 *ui, const ui3_text_style *ts)
{
    face f = { font_or_default(ts->font ? ts->font : ui->style.font), pixel_size(ui, ts->scale > 0 ? ts->scale : ui->scale) };
    return f;
}

static face measured_face(const ui3 *ui, const ui3_text_style *ts)
{
    int k = ts->scale > 0 ? ts->scale : ui->scale;
    face f = { font_or_default(ts->font ? ts->font : ui->style.font), k > 255 ? 255 : k };
    return f;
}

/* Where the line that begins at `start` ends: at a newline, or with width > 0 before the first character that
   would cross it - after the last space, or inside the word if the line has no other place to break. *next is
   where the following line begins (spaces at a break are dropped), *extent the line's width to the right edge of
   its last ink. */
static size_t line_end(face f, const char *text, size_t length, size_t start, int64_t width, size_t *next, int64_t *extent)
{
    int64_t pen = 0, right = 0, right_at_space = 0;
    size_t space = start, i = start;
    while (i < length) {
        size_t after = i;
        uint32_t c = ui3_utf8_next(text, length, &after);
        if (c == '\n') { *next = after; *extent = right; return i; }
        if (c == ' ') { space = i; right_at_space = right; }
        const ui3_glyph *g = ui3_font_glyph(f.font, c);
        if (g && g->width) {
            int64_t edge = pen + (int64_t)(g->x + g->width) * f.k;
            if (width > 0 && edge > width && i > start) {
                if (space > start) {
                    size_t skip = space;
                    while (skip < length && text[skip] == ' ') skip++;
                    *next = skip;
                    *extent = right_at_space;
                    return space;
                }
                *next = i;
                *extent = right;
                return i;
            }
            if (edge > right) right = edge;
        }
        if (g) pen += (int64_t)g->advance * f.k;
        i = after;
    }
    *next = length;
    *extent = right;
    return length;
}

/* the widest line and the number of lines */
static int64_t measure(face f, const char *text, size_t length, int64_t width, int64_t *lines)
{
    int64_t widest = 0, count = 0;
    for (size_t start = 0, next; start < length; start = next, count++) {
        int64_t extent;
        line_end(f, text, length, start, width, &next, &extent);
        if (extent > widest) widest = extent;
    }
    if (lines) *lines = count;
    return widest;
}

/* One line with its edge: drawn at once, or recorded as commands that share one copy of the characters. The edge
   is the line again, moved: once for a shadow, eight times for an outline. */
static void put_line(ui3 *ui, face f, int64_t x, int64_t y, uint16_t color, ui3_edge edge, uint16_t edge_color,
                     const char *text, size_t length, int64_t max_x)
{
    static const int8_t around[8][2] = { { -1, -1 }, { 0, -1 }, { 1, -1 }, { -1, 0 }, { 1, 0 }, { -1, 1 }, { 0, 1 }, { 1, 1 } };
    static const int8_t shadow[1][2] = { { 1, 1 } };
    const int8_t (*offsets)[2] = edge == UI3_OUTLINE ? around : shadow;
    int edges = edge == UI3_OUTLINE ? 8 : edge == UI3_SHADOW ? 1 : 0;
    if (!length || x < -FAR_OFF || x > FAR_OFF || y < -FAR_OFF || y > FAR_OFF) return;
    int64_t k = f.k;
    int64_t top = ui->clip_w >= 0 ? ui->clip_y : INT32_MIN, bottom = ui->clip_w >= 0 ? (int64_t)ui->clip_y + ui->clip_h : INT32_MAX;
    if (y + 384 * k <= top || y - 128 * k >= bottom) return; /* no row of it in the list's box */
    uint32_t at = 0;
    if (ui->commands) {
        if (length > ui->text_capacity - ui->text_count) { ui->dropped_commands += edges + 1; return; }
        at = ui->text_count;
        memcpy(ui->text + at, text, length);
        ui->text_count += (uint32_t)length;
    }
    for (int e = 0; e <= edges; e++) {
        ui3_command now, *c = ui->commands ? next_command(ui) : &now;
        if (!c) continue;
        memset(c, 0, sizeof *c);
        int dx = e < edges ? offsets[e][0] : 0, dy = e < edges ? offsets[e][1] : 0;
        c->type = UI3_GLYPHS;
        c->scale = (uint8_t)f.k;
        c->font = f.font;
        c->x = clamp_int(x + dx * k);
        c->y = clamp_int(y + dy * k);
        c->w = clamp_int(max_x == NO_CLIP ? NO_CLIP : max_x + dx * k);
        c->color = e < edges ? edge_color : color;
        c->clip_top = (int32_t)top;
        c->clip_bottom = (int32_t)bottom;
        c->text = at;
        c->length = (uint32_t)length;
        if (!ui->commands) draw_now(ui, c, text);
    }
}

/* Every line of the text, set as the style says. */
static void print_text(ui3 *ui, int64_t x, int64_t y, const ui3_text_style *ts, const char *text, size_t length)
{
    face f = face_of(ui, ts);
    int64_t box = ts->width > 0 ? (int64_t)ts->width * ui->unit : 0, step = (int64_t)f.font->line_height * f.k;
    int64_t left_over = ts->limit ? (ts->characters > 0 ? ts->characters : 0) : INT64_MAX; /* characters to draw */
    for (size_t start = 0, next; start < length && left_over > 0; start = next, y += step) {
        int64_t extent;
        size_t end = line_end(f, text, length, start, box, &next, &extent), shown = end;
        if (ts->limit) {
            /* the characters of this line that are still to be typed, then those dropped at its break */
            size_t i = start;
            for (; i < end && left_over > 0; left_over--) ui3_utf8_next(text, end, &i);
            shown = i;
            for (i = end; i < next && left_over > 0; left_over--) ui3_utf8_next(text, next, &i);
        }
        int64_t left = x;
        if (ts->align == UI3_CENTER) left += half(ui, box - extent);
        else if (ts->align == UI3_RIGHT) left += box - extent;
        put_line(ui, f, left, y, ts->color, ts->edge, ts->edge_color, text + start, shown - start, NO_CLIP);
    }
}

/* A widget's text in the body font: one line, cut where a character would cross max_x. */
static void widget_text(ui3 *ui, int64_t x, int64_t y, uint16_t color, const char *text, size_t length, int64_t max_x)
{
    put_line(ui, body_face(ui), x, y, color, UI3_PLAIN, 0, text, length, max_x);
}

/* UTF-8 cut at `length` bytes: back to the start of a character cut in half at the end */
static size_t whole_characters(const char *text, size_t length)
{
    size_t lead = length;
    while (lead > 0 && length - lead < 4 && ((unsigned char)text[lead - 1] & 0xC0) == 0x80) lead--;
    if (lead > 0) {
        unsigned c = (unsigned char)text[lead - 1];
        size_t need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        if (length - (lead - 1) < need) length = lead - 1;
    }
    return length;
}

/* vsnprintf, and a character cut in half at the end dropped */
static size_t format_text(char *out, const char *format, va_list args)
{
    int n = vsnprintf(out, UI3_FORMAT_BYTES, format, args);
    if (n < 0) { out[0] = 0; return 0; }
    size_t length = strlen(out);
    if ((size_t)n > length) { /* cut */
        length = whole_characters(out, length);
        out[length] = 0;
    }
    return length;
}

void ui3_text(ui3 *ui, int x, int y, uint16_t color, const char *format, ...)
{
    char text[UI3_FORMAT_BYTES];
    va_list args;
    va_start(args, format);
    size_t length = format_text(text, format, args);
    va_end(args);
    ui3_text_style ts;
    memset(&ts, 0, sizeof ts);
    ts.color = color;
    ts.edge = ui->style.text_shadow != color ? UI3_SHADOW : UI3_PLAIN;
    ts.edge_color = ui->style.text_shadow;
    print_text(ui, at_x(ui, x), at_y(ui, y), &ts, text, length);
}

void ui3_print(ui3 *ui, int x, int y, const ui3_text_style *style, const char *format, ...)
{
    char text[UI3_FORMAT_BYTES];
    va_list args;
    va_start(args, format);
    size_t length = format_text(text, format, args);
    va_end(args);
    print_text(ui, at_x(ui, x), at_y(ui, y), style, text, length);
}

void ui3_text_size(const ui3 *ui, const ui3_text_style *style, const char *text, int *width, int *height)
{
    face f = measured_face(ui, style);
    int64_t lines;
    int64_t widest = measure(f, text, strlen(text), style->width > 0 ? style->width : 0, &lines);
    if (width) *width = clamp_int(widest);
    if (height) *height = clamp_int(lines * f.font->line_height * f.k);
}

/* the whole string, as ui3_text draws it: "##" hides a suffix only in widget labels */
int ui3_text_width(const ui3 *ui, const char *text)
{
    face f = { font_or_default(ui->style.font), ui->scale };
    return clamp_int(measure(f, text, strlen(text), 0, NULL));
}

int ui3_line_height(const ui3 *ui) { return font_or_default(ui->style.font)->line_height * ui->scale; }

/* ---- IDs and the slot table ---- */

/* The visible part of a label: up to a "##" suffix. */
static size_t visible_length(const char *text)
{
    const char *hash = strstr(text, "##");
    return hash ? (size_t)(hash - text) : strlen(text);
}

static uint32_t hash_label(uint32_t seed, const char *text)
{
    uint32_t h = seed ^ 2166136261u;
    for (; *text; text++) h = (h ^ (uint8_t)*text) * 16777619u;
    return h ? h : 1;
}

static uint32_t hash_value(uint32_t seed, uint32_t value)
{
    uint32_t h = seed ^ 2166136261u;
    for (int i = 0; i < 4; i++, value >>= 8) h = (h ^ (value & 255)) * 16777619u;
    return h ? h : 1;
}

/* what the pushed IDs add to every ID: 0 with none */
static uint32_t id_seed(const ui3 *ui)
{
    int depth = ui->id_depth < UI3_ID_DEPTH ? ui->id_depth : UI3_ID_DEPTH;
    return depth > 0 ? ui->id_stack[depth - 1] : 0;
}

void ui3_push_id(ui3 *ui, int value)
{
    if (ui->id_depth < UI3_ID_DEPTH) ui->id_stack[ui->id_depth] = hash_value(id_seed(ui) ^ 0x49445354u, (uint32_t)value);
    if (ui->id_depth < INT32_MAX) ui->id_depth++;
}

void ui3_pop_id(ui3 *ui)
{
    if (ui->id_depth > 0) ui->id_depth--;
}

void ui3_next_id(ui3 *ui, const char *key) { ui->next_key = key ? hash_label(0x4B455920u, key) : 0; }

/* The ID of the next widget: its label (or the key of ui3_next_id) in its panel and under the pushed IDs. */
static uint32_t widget_id(ui3 *ui, const char *label)
{
    uint32_t seed = ui->panel_id ^ id_seed(ui), id = 0;
    if (ui->next_key) id = hash_value(seed, ui->next_key);
    else if (label) id = hash_label(seed, label);
    ui->next_key = 0;
    return id;
}

static ui3_slot *slot_table(ui3 *ui, int *count)
{
    if (ui->slots) { *count = ui->slot_count; return ui->slots; }
    *count = UI3_BUILT_IN_SLOTS;
    return ui->built_in_slots;
}

void ui3_slots(ui3 *ui, ui3_slot *slots, int count)
{
    ui->slots = slots && count > 0 ? slots : NULL;
    ui->slot_count = ui->slots ? count : 0;
    int n;
    ui3_slot *table = slot_table(ui, &n);
    memset(table, 0, (size_t)n * sizeof *table);
    ui->panel_slot = -1;
}

/* The slot of id, found or taken (cleared), and marked used this frame; -1 when the table is full. Open
   addressing from id % count: a slot never used ends the search, and a slot not used in the last frame is given
   to a new ID - its old ID, if it comes back, starts again. */
static int find_slot(ui3 *ui, uint32_t id)
{
    int count;
    ui3_slot *table = slot_table(ui, &count);
    int at = (int)(id % (uint32_t)count), free_at = -1;
    for (int n = 0; n < count; n++, at = at + 1 < count ? at + 1 : 0) {
        ui3_slot *s = &table[at];
        if (s->id == id) { s->frame = ui->frame; return at; }
        if (free_at < 0 && (s->id == 0 || ui->frame - s->frame >= 2)) free_at = at;
        if (s->id == 0) break;
    }
    if (free_at < 0) { ui->dropped_slots++; return -1; }
    memset(&table[free_at], 0, sizeof table[free_at]);
    table[free_at].id = id;
    table[free_at].frame = ui->frame;
    return free_at;
}

/* ---- pictures, frames and the skin ---- */

/* the texels of a picture: w or h 0, the whole texture */
static int picture_rect(const ui3_picture *p, int *sx, int *sy, int *sw, int *sh)
{
    const ui3_texture *t = p ? p->texture : NULL;
    if (!t || !t->texels || t->width_bits > 15 || t->height_bits > 15 || p->w > (1 << 24) || p->h > (1 << 24)) return 0;
    *sx = p->x;
    *sy = p->y;
    *sw = p->w > 0 ? p->w : 1 << t->width_bits;
    *sh = p->h > 0 ? p->h : 1 << t->height_bits;
    return 1;
}

static void emit_image(ui3 *ui, const ui3_texture *texture, int sx, int sy, int sw, int sh, int64_t x, int64_t y,
                       int64_t w, int64_t h, uint16_t tint, uint8_t alpha)
{
    if (sw <= 0 || sh <= 0 || w <= 0 || h <= 0 || !alpha) return;
    ui3_command c;
    memset(&c, 0, sizeof c);
    c.clip_top = INT32_MIN;
    c.clip_bottom = INT32_MAX;
    if (ui->clip_w >= 0) { /* inside a list: its rows only (the widgets in it stay within its width) */
        c.clip_top = ui->clip_y;
        c.clip_bottom = clamp_int((int64_t)ui->clip_y + ui->clip_h);
        if (y + h <= c.clip_top || y >= c.clip_bottom) return;
    }
    c.type = UI3_IMAGE;
    c.alpha = alpha;
    c.color = tint;
    c.x = coord(x); c.y = coord(y); c.w = coord(w); c.h = coord(h);
    c.texture = texture;
    c.sx = sx; c.sy = sy; c.sw = sw; c.sh = sh;
    if (!ui->commands) { draw_now(ui, &c, NULL); return; }
    ui3_command *out = next_command(ui);
    if (out) *out = c;
}

static void emit_picture(ui3 *ui, const ui3_picture *p, int64_t x, int64_t y, int64_t w, int64_t h, uint16_t tint,
                         uint8_t alpha)
{
    int sx, sy, sw, sh;
    if (picture_rect(p, &sx, &sy, &sw, &sh)) emit_image(ui, p->texture, sx, sy, sw, sh, x, y, w, h, tint, alpha);
}

/* the nine parts of a frame over x, y, w x h buffer pixels, its texels k x k; or the eight around the middle */
static void emit_frame(ui3 *ui, const ui3_frame *f, int64_t x, int64_t y, int64_t w, int64_t h, int k, uint8_t alpha,
                       int middle)
{
    int sx, sy, sw, sh;
    if (w <= 0 || h <= 0 || !picture_rect(&f->picture, &sx, &sy, &sw, &sh)) return;
    int l = f->left < sw ? f->left : sw, r = f->right < sw - l ? f->right : sw - l;
    int t = f->top < sh ? f->top : sh, b = f->bottom < sh - t ? f->bottom : sh - t;
    int64_t left = (int64_t)l * k, right = (int64_t)r * k, top = (int64_t)t * k, bottom = (int64_t)b * k;
    if (left + right > w) { left = w * l / (l + r); right = w - left; } /* smaller than its corners */
    if (top + bottom > h) { top = h * t / (t + b); bottom = h - top; }
    const int64_t xs[4] = { x, x + left, x + w - right, x + w }, ys[4] = { y, y + top, y + h - bottom, y + h };
    const int us[4] = { sx, sx + l, sx + sw - r, sx + sw }, vs[4] = { sy, sy + t, sy + sh - b, sy + sh };
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 3; i++)
            if (middle || i != 1 || j != 1)
                emit_image(ui, f->picture.texture, us[i], vs[j], us[i + 1] - us[i], vs[j + 1] - vs[j], xs[i], ys[j],
                       xs[i + 1] - xs[i], ys[j + 1] - ys[j], 0xFFFF, alpha);
}

/* a part of the skin, if the skin has it */
#define SKIN(ui, part) ((ui)->style.skin && (ui)->style.skin->part.picture.texture ? &(ui)->style.skin->part : NULL)

/* a surface: the skin's frame for it, or else the style's colour */
static void surface(ui3 *ui, const ui3_frame *frame, int x, int y, int w, int h, uint16_t color, uint8_t alpha,
                    uint8_t frame_alpha)
{
    if (frame) emit_frame(ui, frame, x, y, w, h, px(ui), frame_alpha, 1);
    else emit_rect(ui, x, y, w, h, color, alpha);
}

/* ---- frame ---- */

static void outline(ui3 *ui, int x, int y, int w, int h, uint16_t color)
{
    int k = px(ui);
    emit_rect(ui, x, y, w, k, color, 255);
    emit_rect(ui, x, y + h - k, w, k, color, 255);
    emit_rect(ui, x, y + k, k, h - 2 * k, color, 255);
    emit_rect(ui, x + w - k, y + k, k, h - 2 * k, color, 255);
}

/* This frame's actions: what was pressed, and a direction held long enough repeats - at most once a frame. */
static uint32_t actions(ui3 *ui, const ui3_input *in)
{
    uint32_t nav = in->pressed;
    float dt = in->dt > 0.0f && in->dt < 1e6f ? in->dt : 0.0f; /* NaN and nonsense: no time passed */
    for (int d = 0; d < 4; d++) {
        uint32_t bit = 1u << d;
        if (in->pressed & bit) ui->repeat_time[d] = ui->repeat_delay;
        else if (in->held & bit) {
            ui->repeat_time[d] -= dt;
            if (!(ui->repeat_time[d] > 0.0f)) {
                nav |= bit;
                ui->repeat_time[d] += ui->repeat_interval;
                if (!(ui->repeat_time[d] >= 0.0f)) ui->repeat_time[d] = 0.0f;
            }
        }
    }
    return nav;
}

/* ---- events ---- */

static void add_event(ui3 *ui, ui3_event_type type, uint32_t id)
{
    if (ui->event_count < 0 || ui->event_count >= UI3_MAX_EVENTS) { ui->dropped_events++; return; }
    ui->events[ui->event_count].type = (uint32_t)type;
    ui->events[ui->event_count].id = id;
    ui->event_count++;
}

int ui3_event_count(const ui3 *ui, ui3_event_type type)
{
    int n = 0;
    for (int i = 0; i < ui->event_count && i < UI3_MAX_EVENTS; i++) n += ui->events[i].type == (uint32_t)type;
    return n;
}

static const ui3_focusable *find_focusable(const ui3_focusable *list, int count, uint32_t id, uint32_t scope)
{
    for (int i = 0; i < count && id; i++)
        if (list[i].id == id && list[i].scope == scope) return &list[i];
    return NULL;
}

/* where the focus goes when a screen or window opens: its default widget, or its first */
static uint32_t entry_focus(const ui3_focusable *list, int count, uint32_t scope)
{
    uint32_t first = 0;
    for (int i = 0; i < count; i++) {
        if (list[i].scope != scope) continue;
        if (list[i].flags & UI3_FOCUS_DEFAULT) return list[i].id;
        if (!first) first = list[i].id;
    }
    return first;
}

/* The nearest widget from `from` in direction d (0 up, 1 down, 2 left, 3 right): its middle must lie that way;
   the gap that way counts once, the gap across twice, then the distance between middles across. */
static const ui3_focusable *nearest(const ui3_focusable *list, int count, uint32_t scope, const ui3_focusable *from, int d)
{
    const ui3_focusable *best = NULL;
    int64_t best_score = 0, best_across = 0;
    int vertical = d < 2;
    int64_t f0 = vertical ? from->y : from->x, f1 = f0 + (vertical ? from->h : from->w);
    int64_t a0 = vertical ? from->x : from->y, a1 = a0 + (vertical ? from->w : from->h);
    for (int i = 0; i < count; i++) {
        const ui3_focusable *c = &list[i];
        if (c->scope != scope || c->id == from->id) continue;
        int64_t c0 = vertical ? c->y : c->x, c1 = c0 + (vertical ? c->h : c->w);
        int64_t b0 = vertical ? c->x : c->y, b1 = b0 + (vertical ? c->w : c->h);
        int ahead = d & 1 ? c0 + c1 > f0 + f1 : c0 + c1 < f0 + f1; /* middles, doubled */
        if (!ahead) continue;
        int64_t gap = d & 1 ? c0 - f1 : f0 - c1;
        if (gap < 0) gap = 0;
        int64_t across = (b0 > a0 ? b0 : a0) - (b1 < a1 ? b1 : a1);
        if (across < 0) across = 0;
        int64_t score = gap + 2 * across, middles = (b0 + b1) - (a0 + a1);
        if (middles < 0) middles = -middles;
        if (!best || score < best_score || (score == best_score && middles < best_across)) {
            best = c;
            best_score = score;
            best_across = middles;
        }
    }
    return best;
}

/* The directions move the focus among last frame's widgets in the open scope, wrapping round at the ends. */
static void move_focus(ui3 *ui)
{
    static const uint32_t bits[4] = { UI3_NAV_UP, UI3_NAV_DOWN, UI3_NAV_LEFT, UI3_NAV_RIGHT };
    int d = 0;
    while (d < 4 && !(ui->nav & bits[d])) d++;
    if (d == 4) return;
    int last = ui->this_frame ^ 1, count = ui->focusable_count[last];
    const ui3_focusable *list = ui->focusables[last];
    const ui3_focusable *current = find_focusable(list, count, ui->focus, ui->modal);
    if (!current) { /* nothing focused yet: the first press only shows where the focus is */
        uint32_t entry = entry_focus(list, count, ui->modal);
        if (entry) ui->focus = entry;
        return;
    }
    if (d >= 2 && (current->flags & UI3_FOCUS_HORIZONTAL)) return; /* left and right are the widget's */
    const ui3_focusable *to = nearest(list, count, ui->modal, current, d);
    if (!to) { /* wrap: look again from beyond the far side */
        ui3_focusable from = *current;
        int64_t edge = d & 1 ? INT64_MAX : INT64_MIN;
        for (int i = 0; i < count; i++) {
            if (list[i].scope != ui->modal) continue;
            int64_t v = d < 2 ? (d & 1 ? list[i].y : (int64_t)list[i].y + list[i].h) : (d & 1 ? list[i].x : (int64_t)list[i].x + list[i].w);
            if (d & 1 ? v < edge : v > edge) edge = v;
        }
        if (d == 1) from.y = (int32_t)(edge - from.h - 1);
        if (d == 0) from.y = (int32_t)(edge + 1);
        if (d == 3) from.x = (int32_t)(edge - from.w - 1);
        if (d == 2) from.x = (int32_t)(edge + 1);
        from.id = 0;
        to = nearest(list, count, ui->modal, &from, d);
    }
    if (to && to->id != current->id) {
        ui->focus = to->id;
        add_event(ui, UI3_EVENT_FOCUS, to->id);
    } else add_event(ui, UI3_EVENT_BLOCKED, current->id); /* nowhere to go, not even round to another */
}

void ui3_begin(ui3 *ui, const ui3_input *input)
{
    ui->input = *input;
    ui->command_count = 0; /* a recorded frame starts here */
    ui->text_count = 0;
    ui->dropped_commands = 0;
    ui->dropped_slots = 0;
    ui->dropped_focusables = 0;
    ui->event_count = 0;
    ui->dropped_events = 0;
    ui->hover_now = ui->lit_now = 0;
    ui->binding_seen = 0;
    float dt = input->dt > 0.0f && input->dt < 1e6f ? input->dt : 0.0f; /* NaN and nonsense: no time passed */
    ui->dt = dt;
    /* the clocks: what lights up and what goes dark, the flash, the slide, the notices */
    float fade = dt / 0.1f;
    ui->lit_level = ui->lit_level + fade < 1.0f ? ui->lit_level + fade : 1.0f;
    ui->faded_level = ui->faded_level - fade > 0.0f ? ui->faded_level - fade : 0.0f;
    ui->flash = ui->flash - dt / 0.2f > 0.0f ? ui->flash - dt / 0.2f : 0.0f;
    ui->slide = ui->slide - dt / 0.2f > 0.0f ? ui->slide - dt / 0.2f : 0.0f;
    if (ui->notice_count < 0) ui->notice_count = 0;
    if (ui->notice_count > UI3_MAX_NOTICES) ui->notice_count = UI3_MAX_NOTICES;
    int kept = 0;
    for (int i = 0; i < ui->notice_count; i++) {
        ui->notices[i].age += dt;
        if (!(ui->notices[i].age < ui->notice_time)) continue; /* its time is up */
        if (kept != i) ui->notices[kept] = ui->notices[i];
        kept++;
    }
    ui->notice_count = kept;
    ui->frame++;
    ui->id_depth = 0;
    ui->next_key = 0;
    ui->next_flags = 0;
    ui->next_description = NULL;
    ui->description[0] = 0;
    ui->columns = 0;
    ui->in_modal = ui->in_list = 0;
    ui->clip_w = -1;
    ui->screen_changed = 0;
    update_view(ui);
    ui->pointer_pressed = input->pointer_down && !ui->pointer_was_down;
    ui->pointer_released = !input->pointer_down && ui->pointer_was_down;
    if (input->pointer_x != ui->last_pointer_x || input->pointer_y != ui->last_pointer_y) {
        int inside = input->pointer_x >= 0 && input->pointer_y >= 0 && input->pointer_x < ui->width &&
                     input->pointer_y < ui->height;
        if (inside && ui->last_pointer_x != INT32_MIN) ui->navigating = 0; /* the mouse moved: it leads now */
        ui->last_pointer_x = input->pointer_x;
        ui->last_pointer_y = input->pointer_y;
    }
    ui->nav = actions(ui, input);
    ui->this_frame ^= 1;
    ui->focusable_count[ui->this_frame] = 0;
    ui->modal_at_begin = ui->modal;
    int shown = ui->navigating || ui->focus_clicked;
    if (ui->nav) ui->navigating = 1, ui->focus_clicked = 0;
    if (!shown && ui->focus) /* the mouse led, the focus hidden where keys left it: the first press only shows it */
        ui->nav &= ~(uint32_t)(UI3_NAV_UP | UI3_NAV_DOWN | UI3_NAV_LEFT | UI3_NAV_RIGHT | UI3_NAV_CONFIRM);
    if (ui->binding) { /* a key binding waits: the keys are the game's now; CANCEL or a click stops it */
        if ((ui->nav & UI3_NAV_CANCEL) || ui->pointer_pressed) {
            add_event(ui, UI3_EVENT_BACK, ui->binding);
            ui->binding = 0;
        }
        ui->nav = 0;
        ui->pointer_pressed = 0;
    }
    move_focus(ui);
}

void ui3_end(ui3 *ui)
{
    if (ui->in_panel) ui3_panel_end(ui);
    ui->in_modal = 0;
    if (ui->nav & UI3_NAV_CANCEL) { /* back: out of the window open at the start of the frame, or a screen */
        if (ui->modal && ui->modal == ui->modal_at_begin) {
            add_event(ui, UI3_EVENT_BACK, ui->modal);
            ui3_modal_close(ui);
        } else if (!ui->modal_at_begin && !ui->screen_changed && ui->screen_depth > 1) {
            add_event(ui, UI3_EVENT_BACK, 0);
            ui3_screen_pop(ui);
        } else if (!ui->modal_at_begin && !ui->modal && !ui->screen_changed)
            add_event(ui, UI3_EVENT_BLOCKED, 0); /* nothing to go back to */
    }
    if (ui->hover_now && ui->hover_now != ui->hover_last) add_event(ui, UI3_EVENT_HOVER, ui->hover_now);
    ui->hover_last = ui->hover_now;
    if (ui->lit_now != ui->lit_id) { /* another widget lights up: the one before fades out from where it was */
        float level = ui->lit_now && ui->lit_now == ui->faded_id ? ui->faded_level : 0.0f;
        ui->faded_id = ui->lit_id;
        ui->faded_level = ui->lit_level;
        ui->lit_id = ui->lit_now;
        ui->lit_level = level;
    }
    if (ui->binding && !ui->binding_seen) ui->binding = 0; /* its widget went */
    int count = ui->focusable_count[ui->this_frame];
    const ui3_focusable *list = ui->focusables[ui->this_frame];
    if (ui->screen_changed) ui->focusable_count[ui->this_frame] = 0; /* the next frame must not look at the old screen */
    else if (ui->focus && !find_focusable(list, count, ui->focus, ui->modal))
        ui->focus = ui->navigating ? entry_focus(list, count, ui->modal) : 0; /* its widget went, or a window opened */
    else if (!ui->focus && ui->navigating) ui->focus = entry_focus(list, count, ui->modal);
    if (ui->pointer_released) ui->held = 0;
    ui->pointer_was_down = ui->input.pointer_down;
}

/* ---- focus, screens and windows ---- */

void ui3_default_focus(ui3 *ui) { ui->next_flags |= UI3_FOCUS_DEFAULT; }
void ui3_describe(ui3 *ui, const char *text) { ui->next_description = text; }
const char *ui3_description(const ui3 *ui) { return ui->description; }

void ui3_screen_push(ui3 *ui, int screen)
{
    if (ui->screen_depth > 0) ui->screens[ui->screen_depth - 1].focus = ui->focus;
    if (ui->screen_depth < UI3_SCREEN_DEPTH) ui->screen_depth++; /* full: the top is replaced */
    ui->screens[ui->screen_depth - 1].screen = screen;
    ui->screens[ui->screen_depth - 1].focus = 0;
    ui->focus = 0;
    ui->held = 0;
    ui->modal = 0;
    ui->screen_changed = 1;
    ui->slide = 1.0f; /* the new screen comes in from the right */
    ui->slide_dir = 1;
}

void ui3_screen_pop(ui3 *ui)
{
    if (ui->screen_depth <= 0) return;
    ui->screen_depth--;
    ui->focus = ui->screen_depth > 0 ? ui->screens[ui->screen_depth - 1].focus : 0;
    ui->held = 0;
    ui->modal = 0;
    ui->screen_changed = 1;
    ui->slide = 1.0f; /* the one under it comes back from the left */
    ui->slide_dir = -1;
}

int ui3_screen(const ui3 *ui) { return ui->screen_depth > 0 ? ui->screens[ui->screen_depth - 1].screen : 0; }

static uint32_t modal_id(const char *label) { return hash_label(0x4D4F4441u, label); }

void ui3_modal_open(ui3 *ui, const char *label)
{
    uint32_t id = modal_id(label);
    if (ui->modal == id) return;
    if (!ui->modal) ui->modal_return = ui->focus;
    ui->modal = id;
    ui->held = 0;
}

void ui3_modal_close(ui3 *ui)
{
    if (!ui->modal) return;
    ui->modal = 0;
    ui->focus = ui->modal_return;
    ui->held = 0;
}

int ui3_modal_begin(ui3 *ui, const char *label, int width)
{
    if (!ui->modal || ui->modal != modal_id(label)) return 0;
    if (ui->in_panel) ui3_panel_end(ui);
    emit_rect(ui, 0, 0, ui->width, ui->height, ui->style.dim, ui->style.dim_alpha);
    /* centred on the screen, as high as it was last frame */
    int64_t screen_w = ui->virtual_width ? ui->virtual_width : ui->width / ui->unit;
    int64_t screen_h = ui->virtual_height ? ui->virtual_height : ui->height / ui->unit;
    int slot = find_slot(ui, hash_label(0x50414E45u ^ id_seed(ui), label)), count;
    ui3_slot *table = slot_table(ui, &count);
    int64_t height = slot >= 0 ? table[slot].size[1] / ui->unit : 0;
    ui->in_modal = 1;
    ui3_panel_begin(ui, label, clamp_int((screen_w - width) / 2), clamp_int((screen_h - height) / 2), width, 0);
    return 1;
}

void ui3_modal_end(ui3 *ui)
{
    if (ui->in_panel) ui3_panel_end(ui);
    ui->in_modal = 0;
}

/* ---- layout ---- */

typedef struct { int x, y, w, h, hovered, held, clicked, focused, active; uint32_t id; } widget;

static int body_line(const ui3 *ui) { return font_or_default(ui->style.font)->line_height; }

static int row_height(const ui3 *ui) { return (body_line(ui) + 2 * ui->style.padding) * px(ui); }

/* a line of cells cut short moves the cursor on as a full one would */
static void finish_line(ui3 *ui)
{
    if (ui->columns > 0 && ui->column > 0) {
        ui->cursor_y = coord((int64_t)ui->cursor_y + ui->line_height + ui->style.spacing * px(ui));
        ui->column = 0;
        ui->line_height = 0;
    }
}

/* how many parts of the rest a cell of width w takes: 0 counts as one */
static int64_t parts_of(int w) { return w > 0 ? 0 : w == 0 ? 1 : w < -65535 ? 65535 : -(int64_t)w; }

/* The cells of a line, worked out in UI pixels so that every size is a whole number of them. */
static void set_cells(ui3 *ui, int columns, const int *widths, int cell_width, int repeat)
{
    finish_line(ui);
    if (columns < 1) { ui->columns = 0; return; }
    if (columns > UI3_MAX_COLUMNS) columns = UI3_MAX_COLUMNS;
    int64_t u = ui->unit, gap = (int64_t)ui->style.spacing * ui->scale;
    int64_t inner = (int64_t)ui->inner_width / u;
    int64_t size[UI3_MAX_COLUMNS], fixed = 0, parts = 0;
    for (int i = 0; i < columns; i++) {
        int w = cell_width > 0 ? cell_width : widths ? widths[i] : -1;
        size[i] = w > 0 ? w : 0;
        fixed += w > 0 ? w : 0;
        parts += parts_of(w);
    }
    int64_t rest = inner - (columns - 1) * gap - fixed, given = 0, seen = 0;
    if (rest < 0) rest = 0;
    for (int i = 0; i < columns; i++) {
        int w = cell_width > 0 ? cell_width : widths ? widths[i] : -1;
        if (w > 0) continue;
        seen += parts_of(w);
        size[i] = rest * seen / parts - given; /* the shares add up to the rest exactly */
        given += size[i];
    }
    int64_t x = 0;
    for (int i = 0; i < columns; i++) {
        ui->cell_x[i] = coord(x * u);
        ui->cell_width[i] = coord(size[i] * u);
        x += size[i] + gap;
    }
    ui->columns = columns;
    ui->column = 0;
    ui->repeat = repeat;
    ui->line_height = 0;
}

void ui3_row(ui3 *ui, int columns, const int *widths)
{
    set_cells(ui, columns, widths, 0, 0);
    ui->cell_height = 0;
}

void ui3_grid(ui3 *ui, int columns, int cell_width, int cell_height)
{
    set_cells(ui, columns, NULL, cell_width, 1);
    ui->cell_height = cell_height > 0 ? coord((int64_t)cell_height * ui->unit) : 0;
}

void ui3_column(ui3 *ui)
{
    finish_line(ui);
    ui->columns = 0;
}

static int pointer_in(const ui3 *ui, int64_t x, int64_t y, int64_t w, int64_t h)
{
    int64_t px_ = ui->input.pointer_x, py = ui->input.pointer_y;
    if (px_ < x || px_ >= x + w || py < y || py >= y + h) return 0;
    if (ui->clip_w < 0) return 1;
    return px_ >= ui->clip_x && px_ < (int64_t)ui->clip_x + ui->clip_w && py >= ui->clip_y && py < (int64_t)ui->clip_y + ui->clip_h;
}

/* the widgets of the open window answer, or with none open those of the screen */
static int scope_open(const ui3 *ui) { return (ui->in_modal ? ui->modal : 0) == ui->modal; }

static void keep_description(ui3 *ui, const char *text)
{
    size_t length = 0;
    while (length < sizeof ui->description - 1 && text[length]) length++;
    length = whole_characters(text, length);
    memcpy(ui->description, text, length);
    ui->description[length] = 0;
}

/* Takes the next line or cell of the panel and works out what the mouse and the keys do to it. */
static widget place(ui3 *ui, const char *label, int height, int focusable, uint32_t flags)
{
    widget w;
    memset(&w, 0, sizeof w);
    uint32_t id = widget_id(ui, label);
    w.id = id;
    const char *description = ui->next_description;
    flags |= ui->next_flags;
    ui->next_description = NULL;
    ui->next_flags = 0;
    if (ui->columns > 0) {
        w.x = ui->inner_x + ui->cell_x[ui->column];
        w.y = ui->cursor_y;
        w.w = ui->cell_width[ui->column];
        w.h = ui->cell_height > 0 ? ui->cell_height : row_height(ui);
        if (w.h > ui->line_height) ui->line_height = w.h;
        if (++ui->column == ui->columns) {
            finish_line(ui);
            if (!ui->repeat) ui->columns = 0;
        }
    } else {
        w.x = ui->inner_x;
        w.y = ui->cursor_y;
        w.w = ui->inner_width;
        w.h = height;
        ui->cursor_y = coord((int64_t)ui->cursor_y + height + ui->style.spacing * px(ui));
    }
    if (!focusable) return w;
    int at = ui->focusable_count[ui->this_frame];
    if (at < UI3_MAX_FOCUSABLE) {
        ui3_focusable *f = &ui->focusables[ui->this_frame][at];
        f->id = id;
        f->scope = ui->in_modal ? ui->modal : 0;
        f->x = w.x; f->y = w.y; f->w = w.w; f->h = w.h;
        f->flags = flags;
        ui->focusable_count[ui->this_frame] = at + 1;
    } else ui->dropped_focusables++;
    w.active = scope_open(ui);
    if (!w.active) return w; /* behind a modal window: deaf */
    w.focused = id && ui->focus == id;
    w.hovered = pointer_in(ui, w.x, w.y, w.w, w.h);
    if (w.hovered && ui->pointer_pressed) {
        ui->held = id;
        ui->focus = id;
        ui->navigating = 0;
        ui->focus_clicked = 1; /* where the mouse is: CONFIRM presses it at once */
        w.focused = 1;
    }
    w.held = id && ui->held == id;
    w.clicked = (w.held && ui->pointer_released && w.hovered) || (w.focused && (ui->nav & UI3_NAV_CONFIRM));
    if (w.clicked) ui->flash_id = id, ui->flash = 1.0f;
    if (w.hovered) ui->hover_now = id;
    if (w.hovered || (w.focused && ui->navigating)) ui->lit_now = id;
    if (w.focused && ui->in_list && ui->navigating) { /* keep it in the list's view, from the next frame on */
        if (w.y < ui->list_y) ui->list_follow = w.y - ui->list_y;
        else if ((int64_t)w.y + w.h > (int64_t)ui->list_y + ui->list_h) ui->list_follow = w.y + w.h - (ui->list_y + ui->list_h);
    }
    if (description && ((w.focused && ui->navigating) || w.hovered)) keep_description(ui, description);
    return w;
}

/* lit: under the mouse, or focused while keys lead */
static int lit(const ui3 *ui, const widget *w) { return w->hovered || (w->focused && ui->navigating); }

/* where something `size` high sits in the middle of the widget, upright */
static int middle(const ui3 *ui, const widget *w, int size) { return w->y + (int)half(ui, (int64_t)w->h - size); }

static void draw_focus(ui3 *ui, const widget *w)
{
    int k = px(ui);
    if (!w->focused || !ui->navigating) return;
    const ui3_frame *frame = SKIN(ui, focus);
    if (frame) emit_frame(ui, frame, (int64_t)w->x - k, (int64_t)w->y - k, (int64_t)w->w + 2 * k, (int64_t)w->h + 2 * k, k, 255, 0);
    else outline(ui, w->x - k, w->y - k, w->w + 2 * k, w->h + 2 * k, ui->style.focus);
}

/* how lit a widget is, 0..1, while animations fade it */
static float lit_level_of(const ui3 *ui, const widget *w)
{
    if (w->id && w->id == ui->lit_id) return ui->lit_level;
    if (w->id && w->id == ui->faded_id) return ui->faded_level;
    return 0.0f;
}

static uint16_t mix565(uint16_t a, uint16_t b, int t) /* t of 255 towards b */
{
    int r = ((a >> 11) * (255 - t) + (b >> 11) * t + 127) / 255;
    int g = (((a >> 5) & 63) * (255 - t) + ((b >> 5) & 63) * t + 127) / 255;
    int bl = ((a & 31) * (255 - t) + (b & 31) * t + 127) / 255;
    return (uint16_t)(r << 11 | g << 5 | bl);
}

/* a widget's face, lit or idle; with animations, on the way from one to the other */
static void lit_surface(ui3 *ui, const widget *w, int x, int y, int width, int height)
{
    const ui3_style *s = &ui->style;
    if (!s->animations) {
        int hot = lit(ui, w);
        surface(ui, hot ? SKIN(ui, widget_hot) : SKIN(ui, widget), x, y, width, height, hot ? s->widget_hot : s->widget,
                255, 255);
        return;
    }
    float level = lit_level_of(ui, w);
    int t = level > 0.0f ? level < 1.0f ? (int)(level * 255.0f + 0.5f) : 255 : 0;
    const ui3_frame *idle = SKIN(ui, widget), *hot = SKIN(ui, widget_hot);
    if (!idle && !hot) {
        emit_rect(ui, x, y, width, height, mix565(s->widget, s->widget_hot, t), 255);
        return;
    }
    if (t < 255) surface(ui, idle, x, y, width, height, s->widget, 255, 255);
    if (t > 0) surface(ui, hot, x, y, width, height, s->widget_hot, (uint8_t)t, (uint8_t)t);
}

/* how far the panels of a screen that has just come are from where they will be, in buffer pixels */
static int64_t slide_offset(const ui3 *ui)
{
    if (!ui->style.animations || ui->in_modal || !(ui->slide > 0.0f)) return 0;
    return (int64_t)(ui->slide * ui->slide * 40.0f) * ui->unit * (ui->slide_dir < 0 ? -1 : 1);
}

void ui3_panel_begin(ui3 *ui, const char *title, int x, int y, int width, int height)
{
    if (ui->in_panel) {
        int modal = ui->in_modal;
        ui3_panel_end(ui);
        ui->in_modal = modal;
    }
    ui->in_panel = 1;
    ui->columns = 0;
    ui->panel_id = hash_label(0x50414E45u ^ id_seed(ui), title);
    ui->panel_slot = find_slot(ui, ui->panel_id);
    ui->panel_x = coord(at_x(ui, x) + slide_offset(ui));
    ui->panel_y = coord(at_y(ui, y));
    ui->panel_width = coord((int64_t)width * ui->unit);
    int count;
    ui3_slot *table = slot_table(ui, &count);
    int64_t h = height > 0 ? (int64_t)height * ui->unit : ui->panel_slot >= 0 ? table[ui->panel_slot].size[1] : 0;
    x = ui->panel_x;
    y = ui->panel_y;
    width = ui->panel_width;
    height = coord(h);
    const ui3_style *s = &ui->style;
    face title_face = { font_or_default(s->title_font), px(ui) };
    int k = px(ui), title_height = (title_face.font->line_height + 2 * s->padding) * k;
    if (height > 0) {
        const ui3_frame *frame = SKIN(ui, panel);
        surface(ui, frame, x, y, width, height, s->panel, s->panel_alpha, s->panel_alpha);
        if (!frame) outline(ui, x, y, width, height, s->border); /* a skin's panel has its own */
    }
    surface(ui, SKIN(ui, title), x, y, width, title_height, s->title, 255, 255);
    put_line(ui, title_face, x + s->padding * 2 * k, y + s->padding * k, s->title_text, UI3_PLAIN, 0, title,
             visible_length(title), (int64_t)x + width - s->padding * k);
    ui->cursor_y = y + title_height + s->spacing * 2 * k;
    /* inside the padding, and inside a skin's panel edges when they are wider */
    const ui3_frame *frame = SKIN(ui, panel);
    int left = s->padding, right = s->padding;
    if (frame && frame->left > left) left = frame->left;
    if (frame && frame->right > right) right = frame->right;
    ui->inner_x = x + left * k;
    ui->inner_width = width - (left + right) * k;
}

void ui3_panel_end(ui3 *ui)
{
    if (!ui->in_panel) return;
    if (ui->in_list) ui3_list_end(ui);
    finish_line(ui);
    ui->columns = 0;
    ui->in_panel = 0;
    ui->in_modal = 0;
    int count;
    ui3_slot *table = slot_table(ui, &count);
    if (ui->panel_slot >= 0 && ui->panel_slot < count && table[ui->panel_slot].id == ui->panel_id) {
        table[ui->panel_slot].size[0] = ui->panel_width;
        const ui3_frame *frame = SKIN(ui, panel);
        int bottom = frame && frame->bottom > ui->style.spacing ? frame->bottom : ui->style.spacing;
        table[ui->panel_slot].size[1] = ui->cursor_y - ui->panel_y + bottom * px(ui);
    }
    ui->panel_slot = -1;
}

/* ---- scrolling lists ---- */

void ui3_list_begin(ui3 *ui, const char *name, int height)
{
    if (ui->in_list) ui3_list_end(ui);
    ui3_column(ui);
    int k = px(ui), u = ui->unit, count;
    ui->list_slot = find_slot(ui, hash_label(0x4C495354u ^ ui->panel_id ^ id_seed(ui), name));
    ui3_slot *table = slot_table(ui, &count), *s = ui->list_slot >= 0 ? &table[ui->list_slot] : NULL;
    int x = ui->inner_x, y = ui->cursor_y, w = ui->inner_width, h = height > 0 ? coord((int64_t)height * u) : 0;
    int64_t content = s ? (int64_t)s->size[1] * u : 0, scroll = s ? (int64_t)s->size[0] * u : 0;
    int64_t step = row_height(ui) + (int64_t)ui->style.spacing * k;
    if (scope_open(ui) && pointer_in(ui, x, y, w, h)) scroll += (int64_t)ui->input.scroll * step;
    int64_t most = content > h ? content - h : 0;
    scroll = scroll < 0 ? 0 : scroll > most ? most : scroll;
    ui->list_bar = content > h;
    ui->list_x = x; ui->list_y = y; ui->list_w = w; ui->list_h = h;
    ui->list_scroll = (int)(scroll / u * u);
    ui->list_follow = 0;
    ui->list_top = coord((int64_t)y - ui->list_scroll);
    ui->saved_inner_x = ui->inner_x;
    ui->saved_inner_width = ui->inner_width;
    ui->saved_clip[0] = ui->clip_x; ui->saved_clip[1] = ui->clip_y;
    ui->saved_clip[2] = ui->clip_w; ui->saved_clip[3] = ui->clip_h;
    if (ui->list_bar) ui->inner_width = w - 3 * k > 0 ? w - 3 * k : 0; /* room for the bar */
    ui->clip_x = x; ui->clip_y = y; ui->clip_w = w; ui->clip_h = h;
    ui->cursor_y = ui->list_top;
    ui->in_list = 1;
}

void ui3_list_end(ui3 *ui)
{
    if (!ui->in_list) return;
    ui3_column(ui);
    ui->in_list = 0;
    int k = px(ui), u = ui->unit, count;
    int64_t content = (int64_t)ui->cursor_y - ui->list_top - (int64_t)ui->style.spacing * k;
    if (content < 0) content = 0;
    ui->clip_x = ui->saved_clip[0]; ui->clip_y = ui->saved_clip[1];
    ui->clip_w = ui->saved_clip[2]; ui->clip_h = ui->saved_clip[3];
    ui->inner_x = ui->saved_inner_x;
    ui->inner_width = ui->saved_inner_width;
    ui3_slot *table = slot_table(ui, &count);
    if (ui->list_slot >= 0 && ui->list_slot < count) {
        table[ui->list_slot].size[0] = (int32_t)(((int64_t)ui->list_scroll + ui->list_follow) / u);
        table[ui->list_slot].size[1] = (int32_t)(content / u);
    }
    if (ui->list_bar && content > ui->list_h) { /* the bar, in whole UI pixels */
        int64_t h = ui->list_h / u, all = content / u, thumb = h * h / (all > 0 ? all : 1), most = all - h;
        if (thumb < 4 * ui->scale) thumb = 4 * ui->scale;
        if (thumb > h) thumb = h;
        int64_t at = most > 0 ? (h - thumb) * (ui->list_scroll / u) / most : 0;
        int bar_x = ui->list_x + ui->list_w - 2 * k;
        surface(ui, SKIN(ui, widget), bar_x, ui->list_y, 2 * k, ui->list_h, ui->style.widget, 255, 255);
        surface(ui, SKIN(ui, fill), bar_x, clamp_int(ui->list_y + at * u), 2 * k, clamp_int(thumb * u), ui->style.accent, 255, 255);
    }
    ui->cursor_y = coord((int64_t)ui->list_y + ui->list_h + (int64_t)ui->style.spacing * k);
}

/* ---- widgets ---- */

void ui3_label(ui3 *ui, const char *format, ...)
{
    char text[UI3_FORMAT_BYTES];
    va_list args;
    va_start(args, format);
    size_t length = format_text(text, format, args);
    va_end(args);
    int k = px(ui);
    widget w = place(ui, NULL, body_line(ui) * k, 0, 0);
    int64_t x = w.x;
    if (ui->style.label_align != UI3_LEFT) {
        int64_t room = (int64_t)w.w - measure(body_face(ui), text, length, 0, NULL);
        if (room > 0) x += ui->style.label_align == UI3_CENTER ? half(ui, room) : room;
    }
    widget_text(ui, x, middle(ui, &w, body_line(ui) * k), ui->style.text, text, length, (int64_t)w.x + w.w);
}

/* text in the middle of a widget's width, or from its padding when it is wider */
static void centred_text(ui3 *ui, const widget *w, int64_t left, int64_t right, uint16_t color, const char *text, size_t length)
{
    int64_t width = measure(body_face(ui), text, length, 0, NULL), pad = (int64_t)ui->style.padding * px(ui);
    int64_t tx = left + half(ui, right - left - width);
    if (tx < left + pad) tx = left + pad;
    widget_text(ui, tx, middle(ui, w, body_line(ui) * px(ui)), color, text, length, right);
}

/* a button's face: held, lit or idle */
static void widget_surface(ui3 *ui, const widget *w, int x, int y, int width, int height)
{
    const ui3_style *s = &ui->style;
    if (w->held && w->hovered) surface(ui, SKIN(ui, widget_held), x, y, width, height, s->widget_held, 255, 255);
    else lit_surface(ui, w, x, y, width, height);
    if (s->animations && w->id && w->id == ui->flash_id && ui->flash > 0.0f) /* pressed a moment ago */
        emit_rect(ui, x, y, width, height, s->text, (uint8_t)(ui->flash * 96.0f));
}

int ui3_button(ui3 *ui, const char *label)
{
    widget w = place(ui, label, row_height(ui), 1, 0);
    const ui3_style *s = &ui->style;
    widget_surface(ui, &w, w.x, w.y, w.w, w.h);
    centred_text(ui, &w, w.x, (int64_t)w.x + w.w, s->text, label, visible_length(label));
    draw_focus(ui, &w);
    if (w.clicked) add_event(ui, UI3_EVENT_PRESS, w.id);
    return w.clicked;
}

/* a picture's size in buffer pixels: width and height in UI pixels, 0 for both its texels times the scale */
static void picture_size(const ui3 *ui, int sw, int sh, int width, int height, int64_t *w, int64_t *h)
{
    if (width <= 0 && height <= 0) {
        *w = (int64_t)sw * px(ui);
        *h = (int64_t)sh * px(ui);
        return;
    }
    *w = (width > 0 ? (int64_t)width : (int64_t)height * sw / sh) * ui->unit; /* the other keeps the proportion */
    *h = (height > 0 ? (int64_t)height : (int64_t)width * sh / sw) * ui->unit;
}

int ui3_button_icon(ui3 *ui, const ui3_picture *icon, const char *label)
{
    const ui3_style *s = &ui->style;
    int k = px(ui), sx = 0, sy = 0, sw = 0, sh = 0, has = picture_rect(icon, &sx, &sy, &sw, &sh);
    int64_t iw = has ? (int64_t)sw * k : 0, ih = has ? (int64_t)sh * k : 0, height = ih + 2 * (int64_t)s->padding * k;
    if (height < row_height(ui)) height = row_height(ui);
    if (!label) label = "";
    widget w = place(ui, label, coord(height), 1, 0);
    widget_surface(ui, &w, w.x, w.y, w.w, w.h);
    size_t length = visible_length(label);
    int64_t tw = length ? measure(body_face(ui), label, length, 0, NULL) : 0, gap = has && length ? (int64_t)s->padding * k : 0;
    int64_t left = w.x + half(ui, (int64_t)w.w - iw - gap - tw), pad = (int64_t)s->padding * k; /* icon and label centred */
    if (left < w.x + pad) left = w.x + pad;
    if (has) emit_image(ui, icon->texture, sx, sy, sw, sh, left, middle(ui, &w, coord(ih)), iw, ih, 0xFFFF, 255);
    if (length)
        widget_text(ui, left + iw + gap, middle(ui, &w, body_line(ui) * k), s->text, label, length, (int64_t)w.x + w.w);
    draw_focus(ui, &w);
    if (w.clicked) add_event(ui, UI3_EVENT_PRESS, w.id);
    return w.clicked;
}

void ui3_image(ui3 *ui, const ui3_picture *picture, int width, int height)
{
    int sx, sy, sw, sh;
    if (!picture_rect(picture, &sx, &sy, &sw, &sh)) return;
    int64_t w, h;
    picture_size(ui, sw, sh, width, height, &w, &h);
    widget line = place(ui, NULL, coord(h), 0, 0);
    if (w > line.w) w = line.w;
    int64_t x = line.x, room = (int64_t)line.w - w;
    if (ui->style.label_align == UI3_CENTER) x += half(ui, room);
    else if (ui->style.label_align == UI3_RIGHT) x += room;
    emit_image(ui, picture->texture, sx, sy, sw, sh, x, middle(ui, &line, coord(h)), w, h, 0xFFFF, 255);
}

void ui3_draw_picture(ui3 *ui, const ui3_picture *picture, int x, int y, int width, int height, uint16_t tint)
{
    int sx, sy, sw, sh;
    if (!picture_rect(picture, &sx, &sy, &sw, &sh)) return;
    int64_t w, h;
    picture_size(ui, sw, sh, width, height, &w, &h);
    emit_image(ui, picture->texture, sx, sy, sw, sh, at_x(ui, x), at_y(ui, y), w, h, tint, 255);
}

void ui3_draw_frame(ui3 *ui, const ui3_frame *frame, int x, int y, int width, int height)
{
    if (frame) emit_frame(ui, frame, at_x(ui, x), at_y(ui, y), (int64_t)width * ui->unit, (int64_t)height * ui->unit, px(ui), 255, 1);
}

/* the event of a widget that left and right change: CHANGE, or BLOCKED when they could not */
static int changed_or_blocked(ui3 *ui, const widget *w, int changed)
{
    if (changed) add_event(ui, UI3_EVENT_CHANGE, w->id);
    else if (w->focused && (ui->nav & (UI3_NAV_LEFT | UI3_NAV_RIGHT))) add_event(ui, UI3_EVENT_BLOCKED, w->id);
    return changed;
}

int ui3_checkbox(ui3 *ui, const char *label, int *value)
{
    widget w = place(ui, label, row_height(ui), 1, UI3_FOCUS_HORIZONTAL);
    const ui3_style *s = &ui->style;
    int k = px(ui), before = *value != 0;
    if (w.clicked) *value = !before;
    if (w.focused && (ui->nav & UI3_NAV_LEFT)) *value = 0;
    if (w.focused && (ui->nav & UI3_NAV_RIGHT)) *value = 1;
    int box = row_height(ui) < w.h ? row_height(ui) : w.h, by = middle(ui, &w, box);
    lit_surface(ui, &w, w.x, by, box, box);
    int sx, sy, cw, ch;
    if (*value && s->skin && picture_rect(&s->skin->check, &sx, &sy, &cw, &ch)) { /* the tick, in the middle */
        int64_t tw = (int64_t)cw * k, th = (int64_t)ch * k;
        emit_picture(ui, &s->skin->check, w.x + half(ui, box - tw), by + half(ui, box - th), tw, th, 0xFFFF, 255);
    } else if (*value)
        emit_rect(ui, w.x + 3 * k, by + 3 * k, box - 6 * k, box - 6 * k, s->accent, 255);
    widget_text(ui, (int64_t)w.x + box + 2 * s->padding * k, middle(ui, &w, body_line(ui) * k), s->text, label,
                visible_length(label), (int64_t)w.x + w.w);
    draw_focus(ui, &w);
    return changed_or_blocked(ui, &w, (*value != 0) != before);
}

/* how much of `length` a fraction fills, in whole UI pixels */
static int filled(const ui3 *ui, int length, float t)
{
    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    if (!(t == t)) t = 0.0f; /* NaN */
    return (int)((float)(length / ui->unit) * t + 0.5f) * ui->unit;
}

/* A slider of floats, or of whole numbers (whole: steps of 1, shown without decimals). */
static int slider(ui3 *ui, const char *label, float *value, float min, float max, int whole)
{
    widget w = place(ui, label, row_height(ui), 1, UI3_FOCUS_HORIZONTAL);
    const ui3_style *s = &ui->style;
    int k = px(ui);
    float before = *value, range = max - min;
    if (w.held && ui->input.pointer_down && w.w > 1) {
        float t = (float)(ui->input.pointer_x - w.x) / (float)(w.w - 1);
        *value = min + (t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t) * range;
        if (whole) *value = floorf(*value + 0.5f);
    }
    float step = whole ? 1.0f : range * 0.05f;
    if (w.focused && (ui->nav & UI3_NAV_LEFT)) *value -= step;
    if (w.focused && (ui->nav & UI3_NAV_RIGHT)) *value += step;
    if (min <= max) *value = *value < min ? min : *value > max ? max : *value;
    float t = range != 0.0f ? (*value - min) / range : 0.0f;
    lit_surface(ui, &w, w.x, w.y, w.w, w.h);
    surface(ui, SKIN(ui, fill), w.x, w.y, filled(ui, w.w, t), w.h, s->accent, 160, 255);
    char text[UI3_FORMAT_BYTES];
    int n = whole ? snprintf(text, sizeof text, "%.*s: %.0f", (int)visible_length(label), label, (double)*value)
                  : snprintf(text, sizeof text, "%.*s: %.2f", (int)visible_length(label), label, (double)*value);
    size_t length = n < 0 ? 0 : whole_characters(text, strlen(text));
    widget_text(ui, (int64_t)w.x + s->padding * 2 * k, middle(ui, &w, body_line(ui) * k), s->text, text, length,
                (int64_t)w.x + w.w);
    draw_focus(ui, &w);
    return changed_or_blocked(ui, &w, *value != before);
}

int ui3_slider(ui3 *ui, const char *label, float *value, float min, float max)
{
    return slider(ui, label, value, min, max, 0);
}

int ui3_slider_int(ui3 *ui, const char *label, int *value, int min, int max)
{
    float v = (float)*value;
    int before = *value;
    slider(ui, label, &v, (float)min, (float)max, 1);
    if (v != (float)before) *value = (int)floorf(v + 0.5f);
    return *value != before;
}

/* a small triangle, 5 font pixels high, pointing left or right, its flat side or tip at x */
static void arrow(ui3 *ui, int x, int y, int right, uint16_t color)
{
    int k = px(ui);
    for (int r = 0; r < 5; r++) {
        int d = r < 2 ? 2 - r : r - 2, width = 3 - d;
        emit_rect(ui, right ? x : x + d * k, y + r * k, width * k, k, color, 255);
    }
}

int ui3_choice(ui3 *ui, const char *label, const char *const *options, int count, int *index)
{
    widget w = place(ui, label, row_height(ui), 1, UI3_FOCUS_HORIZONTAL);
    const ui3_style *s = &ui->style;
    int k = px(ui), before = *index;
    if (count > 0) {
        int i = *index < 0 ? 0 : *index >= count ? count - 1 : *index;
        int value_x = w.x + (int)half(ui, w.w); /* the label on the left half, the option on the right */
        if (w.held && ui->pointer_released && w.hovered && ui->input.pointer_x >= value_x)
            i += ui->input.pointer_x < value_x + (int)half(ui, (int64_t)w.x + w.w - value_x) ? -1 : 1;
        else if (w.clicked) i = (i + 1) % count; /* CONFIRM, or a click on the label: the next, round */
        if (w.focused && (ui->nav & UI3_NAV_LEFT)) i--;
        if (w.focused && (ui->nav & UI3_NAV_RIGHT)) i++;
        *index = i < 0 ? 0 : i >= count ? count - 1 : i;
        lit_surface(ui, &w, w.x, w.y, w.w, w.h);
        widget_text(ui, (int64_t)w.x + s->padding * 2 * k, middle(ui, &w, body_line(ui) * k), s->text, label,
                    visible_length(label), value_x);
        int ay = middle(ui, &w, 5 * k), left = value_x + s->padding * k, right = w.x + w.w - s->padding * k - 3 * k;
        arrow(ui, left, ay, 0, *index > 0 ? s->text : s->text_dim);
        arrow(ui, right, ay, 1, *index < count - 1 ? s->text : s->text_dim);
        const char *option = options[*index] ? options[*index] : "";
        centred_text(ui, &w, left + 3 * k, right, s->text, option, strlen(option));
    } else {
        lit_surface(ui, &w, w.x, w.y, w.w, w.h);
        widget_text(ui, (int64_t)w.x + s->padding * 2 * k, middle(ui, &w, body_line(ui) * k), s->text, label,
                    visible_length(label), (int64_t)w.x + w.w);
    }
    draw_focus(ui, &w);
    return changed_or_blocked(ui, &w, *index != before);
}

int ui3_tabs(ui3 *ui, const char *const *labels, int count, int *selected)
{
    if (count <= 0) return 0;
    if (count > UI3_MAX_COLUMNS) count = UI3_MAX_COLUMNS;
    const ui3_style *s = &ui->style;
    int before = *selected, active = scope_open(ui), k = px(ui);
    int i = *selected < 0 ? 0 : *selected >= count ? count - 1 : *selected;
    if (active && (ui->nav & UI3_NAV_TAB_PREV)) i = (i + count - 1) % count;
    if (active && (ui->nav & UI3_NAV_TAB_NEXT)) i = (i + 1) % count;
    ui3_row(ui, count, NULL);
    widget cells[UI3_MAX_COLUMNS];
    for (int c = 0; c < count; c++) { /* the click first, then draw with the tab it chose */
        cells[c] = place(ui, NULL, row_height(ui), 0, 0);
        cells[c].hovered = active && pointer_in(ui, cells[c].x, cells[c].y, cells[c].w, cells[c].h);
        if (cells[c].hovered && ui->pointer_pressed) i = c;
    }
    *selected = i;
    if (*selected != before) add_event(ui, UI3_EVENT_CHANGE, 0);
    for (int c = 0; c < count; c++) {
        const widget *w = &cells[c];
        const ui3_frame *frame = c == i ? SKIN(ui, selected) : w->hovered ? SKIN(ui, widget_hot) : SKIN(ui, widget);
        surface(ui, frame, w->x, w->y, w->w, w->h, c == i ? s->title : w->hovered ? s->widget_hot : s->widget, 255, 255);
        if (c == i && !frame) emit_rect(ui, w->x, w->y + w->h - 2 * k, w->w, 2 * k, s->accent, 255);
        const char *label = labels[c] ? labels[c] : "";
        centred_text(ui, w, w->x, (int64_t)w->x + w->w, c == i ? s->title_text : s->text_dim, label, visible_length(label));
    }
    return *selected != before;
}

void ui3_progress(ui3 *ui, float fraction)
{
    int bar = (body_line(ui) / 2 + 2) * px(ui);
    widget w = place(ui, NULL, bar, 0, 0);
    int y = middle(ui, &w, bar);
    surface(ui, SKIN(ui, widget), w.x, y, w.w, bar, ui->style.widget, 255, 255);
    surface(ui, SKIN(ui, fill), w.x, y, filled(ui, w.w, fraction), bar, ui->style.accent, 255, 255);
}

void ui3_separator(ui3 *ui)
{
    int k = px(ui);
    widget w = place(ui, NULL, k, 0, 0);
    emit_rect(ui, w.x, middle(ui, &w, k), w.w, k, ui->style.border, 255);
}

/* ---- key bindings ---- */

int ui3_binding(ui3 *ui, const char *label, const char *key_name)
{
    widget w = place(ui, label, row_height(ui), 1, 0);
    const ui3_style *s = &ui->style;
    int k = px(ui), waiting = w.id && ui->binding == w.id;
    if (!waiting && w.clicked && w.id) { /* wait for a key from the next frame on */
        ui->binding = w.id;
        ui->binding_frame = ui->frame;
        waiting = 1;
        add_event(ui, UI3_EVENT_PRESS, w.id);
    }
    if (waiting) {
        ui->binding_seen = 1;
        surface(ui, SKIN(ui, widget_held), w.x, w.y, w.w, w.h, s->widget_held, 255, 255);
    } else widget_surface(ui, &w, w.x, w.y, w.w, w.h);
    int value_x = w.x + (int)half(ui, w.w); /* the label on the left half, the key on the right */
    widget_text(ui, (int64_t)w.x + s->padding * 2 * k, middle(ui, &w, body_line(ui) * k), s->text, label,
                visible_length(label), value_x);
    const char *shown = waiting ? "\xE2\x80\xA6" : key_name ? key_name : ""; /* an ellipsis while it waits */
    centred_text(ui, &w, value_x, (int64_t)w.x + w.w, waiting ? s->focus : s->text, shown, strlen(shown));
    draw_focus(ui, &w);
    return waiting && ui->frame != ui->binding_frame;
}

void ui3_binding_done(ui3 *ui)
{
    if (!ui->binding) return;
    add_event(ui, UI3_EVENT_CHANGE, ui->binding);
    ui->binding = 0;
}

/* ---- HUD ---- */

/* free text in the body font, with the style's shadow */
static void hud_text(ui3 *ui, int64_t x, int64_t y, const char *text, size_t length)
{
    const ui3_style *s = &ui->style;
    put_line(ui, body_face(ui), x, y, s->text, s->text_shadow != s->text ? UI3_SHADOW : UI3_PLAIN, s->text_shadow,
             text, length, NO_CLIP);
}

void ui3_bar(ui3 *ui, const char *key, int x, int y, int width, int height, float fraction, uint16_t color)
{
    const ui3_style *s = &ui->style;
    int64_t bx = at_x(ui, x), by = at_y(ui, y), bw = (int64_t)width * ui->unit, bh = (int64_t)height * ui->unit;
    if (bw <= 0 || bh <= 0) return;
    float f = fraction > 0.0f ? fraction < 1.0f ? fraction : 1.0f : 0.0f; /* NaN: empty */
    float trail = f;
    if (key) {
        int count, at = find_slot(ui, hash_label(0x42415220u ^ id_seed(ui), key));
        ui3_slot *table = slot_table(ui, &count);
        if (at >= 0) {
            float *v = table[at].value; /* the trail, how long it has waited, the last fraction, 1 once set */
            if (!(v[3] > 0.0f)) v[0] = v[2] = f, v[1] = 0.0f, v[3] = 1.0f;
            if (f < v[2]) v[1] = 0.0f; /* a new loss: the trail waits again */
            if (f >= v[0]) v[0] = f, v[1] = 0.0f;
            else if (v[1] < ui->trail_delay) v[1] += ui->dt;
            else if ((v[0] -= ui->trail_speed * ui->dt) < f || !(v[0] == v[0])) v[0] = f;
            v[2] = f;
            trail = v[0];
        }
    }
    const ui3_frame *frame = SKIN(ui, widget);
    surface(ui, frame, coord(bx), coord(by), coord(bw), coord(bh), s->widget, 255, 255);
    int64_t k = px(ui), l = frame ? frame->left * k : 0, r = frame ? frame->right * k : 0;
    int64_t t = frame ? frame->top * k : 0, b = frame ? frame->bottom * k : 0, iw = bw - l - r, ih = bh - t - b;
    if (iw <= 0 || ih <= 0) return;
    int fw = filled(ui, coord(iw), f), tw = filled(ui, coord(iw), trail);
    if (tw > fw) emit_rect(ui, coord(bx + l + fw), coord(by + t), tw - fw, coord(ih), s->trail, 255);
    emit_rect(ui, coord(bx + l), coord(by + t), fw, coord(ih), color, 255);
}

int ui3_counter(ui3 *ui, const ui3_picture *icon, int x, int y, ui3_align align, const char *format, ...)
{
    char text[UI3_FORMAT_BYTES];
    va_list args;
    va_start(args, format);
    size_t length = format_text(text, format, args);
    va_end(args);
    int k = px(ui), sx = 0, sy = 0, sw = 0, sh = 0, has = picture_rect(icon, &sx, &sy, &sw, &sh);
    int64_t iw = has ? (int64_t)sw * k : 0, ih = has ? (int64_t)sh * k : 0, line = (int64_t)body_line(ui) * k;
    int64_t tw = length ? measure(body_face(ui), text, length, 0, NULL) : 0;
    int64_t gap = has && length ? (int64_t)ui->style.padding * k : 0, total = iw + gap + tw;
    int64_t height = ih > line ? ih : line, left = at_x(ui, x), top = at_y(ui, y);
    if (align == UI3_CENTER) left -= half(ui, total);
    else if (align == UI3_RIGHT) left -= total;
    if (has) emit_image(ui, icon->texture, sx, sy, sw, sh, left, top + half(ui, height - ih), iw, ih, 0xFFFF, 255);
    if (length) hud_text(ui, left + iw + gap, top + half(ui, height - line), text, length);
    return clamp_int((total + ui->unit - 1) / ui->unit);
}

void ui3_notify(ui3 *ui, const char *format, ...)
{
    char text[UI3_FORMAT_BYTES];
    va_list args;
    va_start(args, format);
    size_t length = format_text(text, format, args);
    va_end(args);
    if (ui->notice_count < 0) ui->notice_count = 0;
    if (ui->notice_count >= UI3_MAX_NOTICES) { /* the oldest makes room */
        memmove(&ui->notices[0], &ui->notices[1], sizeof ui->notices[0] * (UI3_MAX_NOTICES - 1));
        ui->notice_count = UI3_MAX_NOTICES - 1;
    }
    if (length > UI3_NOTICE_BYTES - 1) length = whole_characters(text, UI3_NOTICE_BYTES - 1);
    memcpy(ui->notices[ui->notice_count].text, text, length);
    ui->notices[ui->notice_count].text[length] = 0;
    ui->notices[ui->notice_count].age = 0.0f;
    ui->notice_count++;
}

void ui3_notices(ui3 *ui, ui3_anchor_point point, int dx, int dy, int width)
{
    const ui3_style *s = &ui->style;
    if ((unsigned)point > (unsigned)UI3_BOTTOM_RIGHT || width <= 0) return;
    int k = px(ui), column = (int)point % 3, row = (int)point / 3;
    const ui3_frame *frame = SKIN(ui, panel);
    int left = s->padding, right = s->padding, top = s->padding, bottom = s->padding; /* inside a skin's edges too */
    if (frame && frame->left > left) left = frame->left;
    if (frame && frame->right > right) right = frame->right;
    if (frame && frame->top > top) top = frame->top;
    if (frame && frame->bottom > bottom) bottom = frame->bottom;
    int64_t bw = (int64_t)width * ui->unit, line = (int64_t)body_line(ui) * k, bh = line + (int64_t)(top + bottom) * k;
    int64_t step = bh + (int64_t)s->spacing * k;
    int ax, ay;
    ui3_anchor(ui, point, width, clamp_int((bh + ui->unit - 1) / ui->unit), dx, dy, &ax, &ay);
    for (int i = 0; i < ui->notice_count && i < UI3_MAX_NOTICES; i++) {
        float gone = 0.0f; /* with animations: how far out it still is, coming or going */
        if (s->animations) {
            float coming = 1.0f - ui->notices[i].age / 0.2f, going = (ui->notices[i].age - (ui->notice_time - 0.3f)) / 0.3f;
            gone = coming > going ? coming : going;
            gone = gone > 0.0f ? gone < 1.0f ? gone * gone : 1.0f : 0.0f;
        }
        int64_t x = at_x(ui, ax), y = at_y(ui, ay) + (row == 2 ? -step : step) * i;
        int64_t out = (int64_t)(gone * (float)(column == 1 ? bh : bw)) + (gone > 0.0f ? 16 * (int64_t)ui->unit : 0);
        if (column == 0) x -= out; /* out over the edge it is at */
        else if (column == 2) x += out;
        else if (row == 0) y -= out;
        else if (row == 2) y += out;
        surface(ui, frame, coord(x), coord(y), coord(bw), coord(bh), s->panel, s->panel_alpha, s->panel_alpha);
        if (!frame) outline(ui, coord(x), coord(y), coord(bw), coord(bh), s->border);
        const char *text = ui->notices[i].text, *end = memchr(text, 0, UI3_NOTICE_BYTES);
        widget_text(ui, x + (int64_t)left * k, y + (int64_t)top * k, s->text, text,
                    end ? (size_t)(end - text) : UI3_NOTICE_BYTES - 1, x + bw - (int64_t)right * k);
    }
}

void ui3_hints(ui3 *ui, const ui3_hint *hints, int count, ui3_anchor_point point, int dx, int dy)
{
    if (!hints || count <= 0 || (unsigned)point > (unsigned)UI3_BOTTOM_RIGHT) return;
    const ui3_style *s = &ui->style;
    face f = body_face(ui);
    int k = px(ui);
    int64_t pad = (int64_t)s->padding * k, line = (int64_t)body_line(ui) * k, box = line + 2 * pad, height = box;
    int64_t between = (int64_t)(s->spacing + 2 * s->padding + 6) * k, total = 0, x = 0, y = 0;
    for (int pass = 0; pass < 2; pass++) { /* measure, then draw */
        if (pass == 1) {
            int ax, ay;
            ui3_anchor(ui, point, clamp_int((total + ui->unit - 1) / ui->unit), clamp_int((height + ui->unit - 1) / ui->unit),
                         dx, dy, &ax, &ay);
            x = at_x(ui, ax);
            y = at_y(ui, ay);
        }
        int64_t at = 0;
        for (int i = 0; i < count; i++) {
            const ui3_hint *h = &hints[i];
            int sx = 0, sy = 0, sw = 0, sh = 0, has = picture_rect(h->icon, &sx, &sy, &sw, &sh);
            size_t key_length = !has && h->key ? strlen(h->key) : 0, text_length = h->text ? strlen(h->text) : 0;
            int64_t mark = has ? (int64_t)sw * k : key_length ? measure(f, h->key, key_length, 0, NULL) + 2 * pad : 0;
            int64_t ih = has ? (int64_t)sh * k : 0, gap = mark && text_length ? pad : 0;
            int64_t tw = text_length ? measure(f, h->text, text_length, 0, NULL) : 0;
            if (i > 0) at += between;
            if (pass == 0) {
                if (ih > height) height = ih;
            } else {
                if (has) emit_image(ui, h->icon->texture, sx, sy, sw, sh, x + at, y + half(ui, height - ih), mark, ih, 0xFFFF, 255);
                else if (key_length) {
                    int64_t by = y + half(ui, height - box);
                    surface(ui, SKIN(ui, widget), coord(x + at), coord(by), coord(mark), coord(box), s->widget, 255, 255);
                    widget_text(ui, x + at + pad, by + pad, s->text, h->key, key_length, NO_CLIP);
                }
                if (text_length) hud_text(ui, x + at + mark + gap, y + half(ui, height - line), h->text, text_length);
            }
            at += mark + gap + tw;
        }
        total = at;
    }
}
