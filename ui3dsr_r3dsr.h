/*
 * UI3DSR user interface - https://github.com/Papaiart/ui3dsr
 * Copyright (c) 2026 PapaiArt. SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR LicenseRef-PapaiArt-Commercial (see LICENSE, COMMERCIAL.md)
 */
#ifndef UI3DSR_R3DSR_H
#define UI3DSR_R3DSR_H

/*
 * The R3DSR backend (https://github.com/Papaiart/r3dsr): draws the UI into an R3DSR context's colour buffer, over
 * the 3D scene, rectangles with r3_fill_rect and pictures with r3_draw_image.
 *
 *   r3_init(&ctx, width, height, color, depth, ...);
 *   ui3_init_r3dsr(&ui, &ctx, 2);   every widget now draws into ctx as it is called
 *
 * or, recording (ui3_record), ui3_r3dsr_render(&ctx, &ui) after ui3_end: once, or once per band (r3_set_band) on
 * several threads, every band's context starting from the same blend_phase. Built only where R3DSR is.
 */

#include "ui3dsr.h"
#include "r3dsr.h"

/* ui3_init for the context's size, drawing into it as the widgets are called. The size is taken now: after
   resizing the context, set ui->width and ui->height to its new size. */
void ui3_init_r3dsr(ui3 *ui, r3_context *ctx, int scale);
/* Draws a recorded frame (ui3_record) into ctx, in order, clipped to its band. */
void ui3_r3dsr_render(r3_context *ctx, const ui3 *ui);
/* Draws one command: a ui3_draw_fn, target an r3_context. */
void ui3_r3dsr_draw(void *ctx, const ui3_command *command, const char *text);

/* The UI's view of an R3DSR texture: its base level, taken now. It points at the texture's texels and coverage, so
   the r3_texture must outlive it; if the texture is loaded again or changes size, take a new view. Pictures point
   at the ui3_texture itself, so keep it (not a temporary) for as long as they are drawn. */
ui3_texture ui3_r3dsr_texture(const r3_texture *texture);

#endif
