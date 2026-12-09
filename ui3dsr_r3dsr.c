/*
 * UI3DSR user interface - https://github.com/Papaiart/ui3dsr
 * Copyright (c) 2026 PapaiArt. SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR LicenseRef-PapaiArt-Commercial (see LICENSE, COMMERCIAL.md)
 */
#include "ui3dsr_r3dsr.h"
#include "ui3dsr_fb.h"
#include <string.h>

void ui3_init_r3dsr(ui3 *ui, r3_context *ctx, int scale)
{
    ui3_init(ui, ctx->width, ctx->height, scale);
    ui3_draw_into(ui, ui3_r3dsr_draw, ctx);
}

void ui3_r3dsr_render(r3_context *ctx, const ui3 *ui)
{
    ui3_render(ui, ui3_r3dsr_draw, ctx);
}

ui3_texture ui3_r3dsr_texture(const r3_texture *texture)
{
    ui3_texture t = { 0 };
    if (texture) {
        t.texels = texture->texels;
        t.alpha = texture->alpha;
        t.width_bits = texture->width_bits;
        t.height_bits = texture->height_bits;
    }
    return t;
}

void ui3_r3dsr_draw(void *target, const ui3_command *c, const char *text)
{
    r3_context *ctx = (r3_context *)target;
    if (c->type == UI3_RECT) {
        r3_fill_rect(ctx, c->x, c->y, c->w, c->h, c->color, c->alpha);
    } else if (c->type == UI3_GLYPHS) { /* written solid, no blending: the framebuffer backend's, over the context */
        ui3_fb fb;
        ui3_fb_init(&fb, ctx->color, ctx->width, ctx->height);
        fb.band_begin = ctx->band_begin;
        fb.band_end = ctx->band_end;
        ui3_fb_draw(&fb, c, text);
    } else if (c->type == UI3_IMAGE && c->texture) { /* its rows cut to its clip: the context with the band narrowed */
        r3_texture texture;
        memset(&texture, 0, sizeof texture);
        texture.texels = c->texture->texels;
        texture.alpha = c->texture->alpha;
        texture.width_bits = c->texture->width_bits;
        texture.height_bits = c->texture->height_bits;
        r3_context band = *ctx;
        if (band.band_begin < c->clip_top) band.band_begin = c->clip_top;
        if (band.band_end > c->clip_bottom) band.band_end = c->clip_bottom;
        r3_draw_image(&band, &texture, c->sx, c->sy, c->sw, c->sh, c->x, c->y, c->w, c->h, c->color, c->alpha);
        ctx->blend_phase = band.blend_phase;
    }
}
