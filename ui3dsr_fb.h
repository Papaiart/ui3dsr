/*
 * UI3DSR user interface - https://github.com/Papaiart/ui3dsr
 * Copyright (c) 2026 PapaiArt. SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR LicenseRef-PapaiArt-Commercial (see LICENSE, COMMERCIAL.md)
 */
#ifndef UI3DSR_FB_H
#define UI3DSR_FB_H

/*
 * The framebuffer backend: draws the UI into a plain RGB565 buffer, with nothing else needed.
 *
 *   static uint16_t pixels[640 * 360];
 *   ui3_fb fb;
 *   ui3 ui;
 *   ui3_fb_init(&fb, pixels, 640, 360);
 *   ui3_init_fb(&ui, &fb, 1);       every widget now draws into pixels as it is called
 *
 * or, recording (ui3_record), ui3_fb_render(&fb, &ui) after ui3_end. To share the drawing between threads, give
 * each one a copy of fb with its own band (ui3_fb_set_band), every copy with the same blend_phase, and render the
 * same list into each.
 *
 * Rectangles and pictures that are not solid are blended with a 4 x 4 ordered dither that moves on with every
 * one (blend_phase), so that layers stacked on one another round differently; text is written solid. The pixels
 * are those R3DSR's r3_fill_rect and r3_draw_image give, to the bit.
 */

#include "ui3dsr.h"

typedef struct {
    uint16_t *pixels;
    int width, height;
    int stride;               /* pixels from one row to the next: width, unless the buffer is part of a wider one */
    int band_begin, band_end; /* the rows drawn, band_begin to band_end - 1: all of them, unless ui3_fb_set_band */
    uint32_t blend_phase;     /* moves on with every rectangle and picture drawn */
} ui3_fb;

void ui3_fb_init(ui3_fb *fb, uint16_t *pixels, int width, int height);
/* Only rows begin .. end - 1 are drawn from now on (cut to the buffer). */
void ui3_fb_set_band(ui3_fb *fb, int begin, int end);

/* ui3_init for fb's size, drawing into fb as the widgets are called. The size is taken now: if the buffer changes,
   ui3_fb_init it again and set ui->width and ui->height to its new size. */
void ui3_init_fb(ui3 *ui, ui3_fb *fb, int scale);
/* Draws a recorded frame (ui3_record) into fb, in order, within its band. */
void ui3_fb_render(ui3_fb *fb, const ui3 *ui);
/* Draws one command: a ui3_draw_fn, target a ui3_fb. */
void ui3_fb_draw(void *fb, const ui3_command *command, const char *text);

#endif
