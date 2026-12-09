/*
 * UI3DSR user interface - https://github.com/Papaiart/ui3dsr
 * Copyright (c) 2026 PapaiArt. SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR LicenseRef-PapaiArt-Commercial (see LICENSE, COMMERCIAL.md)
 */
#ifndef UI3DSR_TEST_UTIL_H
#define UI3DSR_TEST_UTIL_H

/* Shared by the test programs: checks, and drawing into a framebuffer by hand (backgrounds, and the pictures and
   rectangles the tests compare the UI's with). Header-only: each test is one program. */

#include "ui3dsr_fb.h"
#include "../support/ui3dsr_bmp.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;

static void check(int ok, const char *file, int line, const char *format, ...)
{
    checks++;
    if (ok) return;
    failures++;
    va_list args;
    va_start(args, format);
    printf("FAIL %s:%d: ", file, line);
    vprintf(format, args);
    printf("\n");
    va_end(args);
}
#define CHECK(cond, ...) check((cond) != 0, __FILE__, __LINE__, __VA_ARGS__)

static int close_to(float a, float b, float eps) { return fabsf(a - b) <= eps; }

/* every pixel of the buffer (within its band) one colour */
static void fb_clear(ui3_fb *fb, uint16_t color)
{
    for (int y = fb->band_begin; y < fb->band_end; y++)
        for (int x = 0; x < fb->width; x++) fb->pixels[(size_t)y * fb->stride + x] = color;
}

/* a rectangle, blended as the UI's are */
static void fb_fill_rect(ui3_fb *fb, int x, int y, int w, int h, uint16_t color, uint8_t alpha)
{
    ui3_command c;
    memset(&c, 0, sizeof c);
    c.type = UI3_RECT;
    c.x = x; c.y = y; c.w = w; c.h = h;
    c.color = color;
    c.alpha = alpha;
    ui3_fb_draw(fb, &c, NULL);
}

/* texels sx, sy, sw x sh of a texture stretched over x, y, w x h, as the UI's pictures are */
static void fb_draw_image(ui3_fb *fb, const ui3_texture *texture, int sx, int sy, int sw, int sh, int x, int y, int w,
                          int h, uint16_t tint, uint8_t alpha)
{
    ui3_command c;
    memset(&c, 0, sizeof c);
    c.type = UI3_IMAGE;
    c.texture = texture;
    c.sx = sx; c.sy = sy; c.sw = sw; c.sh = sh;
    c.x = x; c.y = y; c.w = w; c.h = h;
    c.color = tint;
    c.alpha = alpha;
    c.clip_top = INT32_MIN;
    c.clip_bottom = INT32_MAX;
    ui3_fb_draw(fb, &c, NULL);
}

/* a solid line across or down, one pixel wide */
static void fb_line(ui3_fb *fb, int x0, int y0, int x1, int y1, uint16_t color, uint8_t alpha)
{
    int left = x0 < x1 ? x0 : x1, top = y0 < y1 ? y0 : y1;
    fb_fill_rect(fb, left, top, abs(x1 - x0) + 1, abs(y1 - y0) + 1, color, alpha);
}

/* ---- blending, written out from the rule rather than taken from the backend ----
   A see-through rectangle or picture moves every channel of the pixel towards its colour by alpha / 256 (alpha
   0..255 counted as 0..256), rounded down after adding a threshold from the 4 x 4 Bayer matrix, 16 i + 8. The
   threshold moves on with blend_phase, the draw's number: one column per draw, one row per four draws. These are
   the pixels R3DSR's r3_fill_rect and r3_draw_image give, so the framebuffer is held to them even with no R3DSR. */

static int bayer_threshold(int64_t x, int64_t y, uint32_t phase)
{
    static const int bayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
    return 16 * bayer[(y + phase / 4) % 4][(x + phase) % 4] + 8;
}

/* v / 256 rounded towards minus infinity, for negative v too */
static int floor_div_256(int v) { return v >= 0 ? v / 256 : -((255 - v) / 256); }

/* what pixel (x, y) holding `pixel` becomes when `color` is drawn over it with alpha, as draw number `phase` */
static uint16_t expected_blend(uint16_t color, uint16_t pixel, int alpha, int64_t x, int64_t y, uint32_t phase)
{
    if (alpha <= 0) return pixel;
    if (alpha >= 255) return color;
    static const int shift[3] = { 11, 5, 0 }, mask[3] = { 31, 63, 31 };
    int weight = alpha + alpha / 128, threshold = bayer_threshold(x, y, phase), out = 0;
    for (int i = 0; i < 3; i++) {
        int s = color >> shift[i] & mask[i], d = pixel >> shift[i] & mask[i];
        out |= (d + floor_div_256((s - d) * weight + threshold)) << shift[i];
    }
    return (uint16_t)out;
}

#endif
