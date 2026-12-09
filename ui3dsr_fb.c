/*
 * UI3DSR user interface - https://github.com/Papaiart/ui3dsr
 * Copyright (c) 2026 PapaiArt. SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR LicenseRef-PapaiArt-Commercial (see LICENSE, COMMERCIAL.md)
 */
#include "ui3dsr_fb.h"

/* The framebuffer backend. Rectangles and pictures blend exactly as R3DSR's r3_fill_rect and r3_draw_image do, so
   that a UI drawn here and one drawn by R3DSR agree to the bit (tests/test_r3dsr.c checks it). */

void ui3_fb_init(ui3_fb *fb, uint16_t *pixels, int width, int height)
{
    fb->pixels = pixels;
    fb->width = width > 0 ? width : 0;
    fb->height = height > 0 ? height : 0;
    fb->stride = fb->width;
    fb->band_begin = 0;
    fb->band_end = fb->height;
    fb->blend_phase = 0;
}

void ui3_fb_set_band(ui3_fb *fb, int begin, int end)
{
    fb->band_begin = begin < 0 ? 0 : begin > fb->height ? fb->height : begin;
    fb->band_end = end < fb->band_begin ? fb->band_begin : end > fb->height ? fb->height : end;
}

void ui3_init_fb(ui3 *ui, ui3_fb *fb, int scale)
{
    ui3_init(ui, fb->width, fb->height, scale);
    ui3_draw_into(ui, ui3_fb_draw, fb);
}

void ui3_fb_render(ui3_fb *fb, const ui3 *ui)
{
    ui3_render(ui, ui3_fb_draw, fb);
}

/* ---- blending ---- */

/* 0..255 to 0..256, so that 255 is all of it */
static int unit_256(int value) { return value + (value >> 7); }

/* 4x4 ordered dither thresholds (0..255). Blending in 565 truncates every channel; rounding against a threshold
   that changes per pixel - and, through blend_phase, per layer - is unbiased, so faint layers keep their colour. */
static const uint8_t dither[4][4] = {
    { 8, 136, 40, 168 }, { 200, 72, 232, 104 }, { 56, 184, 24, 152 }, { 248, 120, 216, 88 }
};

static uint16_t blend(uint16_t source, uint16_t target, int a, int bias)
{
    int sr = source >> 11, sg = (source >> 5) & 63, sb = source & 31;
    int dr = target >> 11, dg = (target >> 5) & 63, db = target & 31;
    dr += ((sr - dr) * a + bias) >> 8;
    dg += ((sg - dg) * a + bias) >> 8;
    db += ((sb - db) * a + bias) >> 8;
    return (uint16_t)((dr << 11) | (dg << 5) | db);
}

/* ---- rectangles ---- */

static void fill_rect(ui3_fb *fb, int x, int y, int width, int height, uint16_t color, uint8_t alpha)
{
    if (!fb->pixels || !alpha || width <= 0 || height <= 0) return;
    int64_t x0 = x, y0 = y, x1 = (int64_t)x + width, y1 = (int64_t)y + height; /* 64 bits: far off screen too */
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > fb->width) x1 = fb->width;
    if (y1 > fb->height) y1 = fb->height;
    if (x0 >= x1 || y0 >= y1) return;
    const uint32_t phase = fb->blend_phase++; /* before the band: every band moves it alike */
    if (y0 < fb->band_begin) y0 = fb->band_begin;
    if (y1 > fb->band_end) y1 = fb->band_end;
    const int a = unit_256(alpha);
    for (int64_t row = y0; row < y1; row++) {
        uint16_t *pixel = fb->pixels + row * fb->stride + x0;
        if (alpha == 255) {
            for (int64_t column = x0; column < x1; column++) *pixel++ = color;
            continue;
        }
        const uint8_t *dither_row = dither[(row + (phase >> 2)) & 3];
        for (int64_t column = x0; column < x1; column++, pixel++)
            *pixel = blend(color, *pixel, a, dither_row[(column + phase) & 3]);
    }
}

/* ---- pictures ---- */

/* a texel times the tint: white leaves it as it is */
static uint16_t tinted(uint16_t texel, uint16_t tint)
{
    if (tint == 0xFFFF) return texel;
    int r = ((texel >> 11) * (tint >> 11) + 15) / 31;
    int g = (((texel >> 5) & 63) * ((tint >> 5) & 63) + 31) / 63;
    int b = ((texel & 31) * (tint & 31) + 15) / 31;
    return (uint16_t)(r << 11 | g << 5 | b);
}

/* where the destination's first pixel falls in the source, and how the next ones step: the middle of pixel i reads
   texel start + floor((2i + 1) * source / (2 * size)), worked out without a division per pixel */
typedef struct { int64_t at, rest, step, step_rest, size2; } image_step;

static image_step image_steps(int64_t first, int source, int64_t size)
{
    image_step s;
    s.size2 = 2 * size;
    int64_t n = (2 * first + 1) * (int64_t)source;
    s.at = n / s.size2;
    s.rest = n % s.size2;
    s.step = 2 * (int64_t)source / s.size2;
    s.step_rest = 2 * (int64_t)source % s.size2;
    return s;
}

static void image_next(image_step *s)
{
    s->at += s->step;
    s->rest += s->step_rest;
    if (s->rest >= s->size2) { s->at++; s->rest -= s->size2; }
}

/* texels sx, sy, sw x sh of the texture (wrapping round it) stretched over x, y, width x height, nearest texel;
   rows band_begin .. band_end - 1 only */
static void draw_image(ui3_fb *fb, int band_begin, int band_end, const ui3_texture *texture, int sx, int sy, int sw,
                       int sh, int x, int y, int width, int height, uint16_t tint, uint8_t alpha)
{
    if (!fb->pixels || !texture || !texture->texels || !alpha || sw <= 0 || sh <= 0 || width <= 0 || height <= 0) return;
    if (texture->width_bits > 15 || texture->height_bits > 15 || sw > (1 << 24) || sh > (1 << 24)) return;
    int64_t x0 = x, y0 = y, x1 = (int64_t)x + width, y1 = (int64_t)y + height;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > fb->width) x1 = fb->width;
    if (y1 > fb->height) y1 = fb->height;
    if (x0 >= x1 || y0 >= y1) return;
    const uint32_t phase = fb->blend_phase++; /* as fill_rect: before the band */
    if (y0 < band_begin) y0 = band_begin;
    if (y1 > band_end) y1 = band_end;
    if (y0 >= y1) return;
    const int64_t u_mask = ((int64_t)1 << texture->width_bits) - 1, v_mask = ((int64_t)1 << texture->height_bits) - 1;
    image_step v = image_steps(y0 - y, sh, height);
    for (int64_t row = y0; row < y1; row++, image_next(&v)) {
        const int64_t texel_row = ((sy + v.at) & v_mask) << texture->width_bits;
        const uint16_t *texels = texture->texels + texel_row;
        const uint8_t *coverage = texture->alpha ? texture->alpha + texel_row : NULL;
        const uint8_t *dither_row = dither[(row + (phase >> 2)) & 3];
        uint16_t *pixel = fb->pixels + row * fb->stride + x0;
        image_step u = image_steps(x0 - x, sw, width);
        for (int64_t column = x0; column < x1; column++, pixel++, image_next(&u)) {
            const int64_t t = (sx + u.at) & u_mask;
            int a = coverage ? coverage[t] : 255;
            if (alpha != 255) a = (a * alpha + 127) / 255;
            if (!a) continue;
            const uint16_t color = tinted(texels[t], tint);
            *pixel = a == 255 ? color : blend(color, *pixel, unit_256(a), dither_row[(column + phase) & 3]);
        }
    }
}

/* ---- text ---- */

/* The rows text may draw: the band, the buffer and the command's clip_top .. clip_bottom - 1. */
typedef struct { int64_t top, bottom; } rows;

static rows rows_of(const ui3_fb *fb, int64_t clip_top, int64_t clip_bottom)
{
    rows r = { fb->band_begin > 0 ? fb->band_begin : 0, fb->band_end < fb->height ? fb->band_end : fb->height };
    if (clip_top > r.top) r.top = clip_top;
    if (clip_bottom < r.bottom) r.bottom = clip_bottom;
    return r;
}

/* An opaque rectangle, clipped to the buffer and the rows; text does not move blend_phase. */
static void ink(ui3_fb *fb, rows rs, int64_t x, int64_t y, int64_t w, int64_t h, uint16_t color)
{
    int64_t x0 = x < 0 ? 0 : x, x1 = x + w > fb->width ? fb->width : x + w;
    int64_t y0 = y < rs.top ? rs.top : y, y1 = y + h > rs.bottom ? rs.bottom : y + h;
    for (int64_t row = y0; row < y1; row++) {
        uint16_t *pixel = fb->pixels + row * fb->stride + x0;
        for (int64_t column = x0; column < x1; column++) *pixel++ = color;
    }
}

static void draw_glyph(ui3_fb *fb, rows rs, const ui3_font *font, const ui3_glyph *g, int k, int64_t left, int64_t top,
                       uint16_t color)
{
    int stride = (g->width + 7) / 8;
    const uint8_t *row = font->bitmap + g->bitmap;
    for (int r = 0; r < g->height; r++, row += stride) {
        int64_t y = top + (int64_t)r * k;
        if (y + k <= rs.top || y >= rs.bottom) continue;
        for (int c = 0; c < g->width;) {
            if (!(row[c >> 3] & (0x80 >> (c & 7)))) { c++; continue; }
            int run = 1; /* runs of ink as one rectangle */
            while (c + run < g->width && (row[(c + run) >> 3] & (0x80 >> ((c + run) & 7)))) run++;
            ink(fb, rs, left + (int64_t)c * k, y, (int64_t)run * k, k, color);
            c += run;
        }
    }
}

/* One line of text, the pen starting at x and the line's top at y, stopping before a character would cross
   max_x, drawing only rows clip_top .. clip_bottom - 1. Positions are 64-bit so that text placed anywhere, however
   far off screen, cannot overflow. */
static void glyphs(ui3_fb *fb, const ui3_font *font, int k, int64_t x, int64_t y, uint16_t color, const char *text,
                   size_t length, int64_t max_x, int64_t clip_top, int64_t clip_bottom)
{
    if (!fb->pixels || !font || !text || k <= 0) return;
    rows rs = rows_of(fb, clip_top, clip_bottom);
    if (rs.top >= rs.bottom || y + 384 * (int64_t)k <= rs.top || y - 128 * (int64_t)k >= rs.bottom) return; /* any glyph's rows */
    size_t i = 0;
    while (i < length) {
        const ui3_glyph *g = ui3_font_glyph(font, ui3_utf8_next(text, length, &i));
        if (!g) continue;
        if (g->width && g->height) {
            int64_t left = x + (int64_t)g->x * k, right = left + (int64_t)g->width * k;
            if (right > max_x || left >= fb->width) return;
            if (right > 0) draw_glyph(fb, rs, font, g, k, left, y + (int64_t)g->y * k, color);
        }
        x += (int64_t)g->advance * k;
    }
}

/* ---- commands ---- */

void ui3_fb_draw(void *target, const ui3_command *c, const char *text)
{
    ui3_fb *fb = (ui3_fb *)target;
    if (c->type == UI3_RECT) {
        fill_rect(fb, c->x, c->y, c->w, c->h, c->color, c->alpha);
    } else if (c->type == UI3_GLYPHS) {
        glyphs(fb, c->font, c->scale, c->x, c->y, c->color, text ? text + c->text : NULL, c->length, c->w, c->clip_top,
               c->clip_bottom);
    } else if (c->type == UI3_IMAGE) { /* its rows cut to its clip */
        int begin = fb->band_begin > c->clip_top ? fb->band_begin : c->clip_top;
        int end = fb->band_end < c->clip_bottom ? fb->band_end : c->clip_bottom;
        draw_image(fb, begin, end, c->texture, c->sx, c->sy, c->sw, c->sh, c->x, c->y, c->w, c->h, c->color, c->alpha);
    }
}
