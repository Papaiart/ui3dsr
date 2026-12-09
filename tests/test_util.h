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

#endif
