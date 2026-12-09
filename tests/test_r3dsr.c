/*
 * UI3DSR user interface - https://github.com/Papaiart/ui3dsr
 * Copyright (c) 2026 PapaiArt. SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR LicenseRef-PapaiArt-Commercial (see LICENSE, COMMERCIAL.md)
 */
/*
 * The two backends against each other: a skinned menu with a list of pictures, a modal window and a HUD, driven by
 * random input for many frames with animations on, drawn by the framebuffer backend and by the R3DSR one - at once,
 * recorded, and recorded in two bands - must give the same pixels and the same blend_phase, to the bit.
 *
 *   test_r3dsr <output folder>
 */
#include "ui3dsr_r3dsr.h"
#include "test_util.h"

#define W 320
#define H 240

static uint16_t fb_pixels[W * H], r3_pixels[W * H], r3_depth[W * H];
static uint16_t skin_texels[16 * 16];
static uint8_t skin_alpha[16 * 16];
static ui3_texture skin_texture;
static ui3_skin skin;
static uint32_t seed = 12345;

static uint32_t next_random(void) { seed = seed * 1664525u + 1013904223u; return seed >> 8; }

/* a 16 x 16 atlas: a framed tile on the left half, see-through edges, a round icon on the right */
static void make_skin(void)
{
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
            int edge = x == 0 || y == 0 || x == 7 || y == 15;
            skin_texels[y * 16 + x] = x < 8 ? (edge ? ui3_rgb565(200, 180, 90) : ui3_rgb565(40 + x * 8, 50, 90 + y * 6))
                                            : ui3_rgb565(220, 60 + y * 10, 80);
            int dx = 2 * x - 23, dy = 2 * y - 15;
            skin_alpha[y * 16 + x] = x < 8 ? (uint8_t)(edge ? 255 : 200) : (uint8_t)(dx * dx + dy * dy < 49 ? 255 : 0);
        }
    skin_texture.texels = skin_texels;
    skin_texture.alpha = skin_alpha;
    skin_texture.width_bits = skin_texture.height_bits = 4;
    ui3_frame tile = { { &skin_texture, 0, 0, 8, 16 }, 2, 2, 2, 2 };
    memset(&skin, 0, sizeof skin);
    skin.panel = skin.widget = skin.fill = skin.focus = tile;
    skin.widget_hot = tile;
    skin.widget_hot.picture.y = 1;
    skin.check.texture = &skin_texture;
    skin.check.x = 8;
    skin.check.w = skin.check.h = 8;
}

typedef struct { int check; float volume; int level, difficulty, tab; float health; } state;

static ui3_input random_input(int frame)
{
    static const uint32_t actions[] = { UI3_NAV_UP, UI3_NAV_DOWN, UI3_NAV_LEFT, UI3_NAV_RIGHT, UI3_NAV_CONFIRM,
                                        UI3_NAV_CANCEL, UI3_NAV_TAB_PREV, UI3_NAV_TAB_NEXT };
    ui3_input in;
    memset(&in, 0, sizeof in);
    uint32_t r = next_random();
    in.pointer_x = r % 4 == 0 ? (int)(next_random() % (W + 40)) - 20 : -1;
    in.pointer_y = r % 4 == 0 ? (int)(next_random() % (H + 40)) - 20 : -1;
    in.pointer_down = r % 7 == 0;
    in.scroll = r % 11 == 0 ? (int)(next_random() % 5) - 2 : 0;
    if (r % 3 == 0) in.pressed = actions[next_random() % 8];
    in.held = r % 5 == 0 ? in.pressed : 0;
    in.dt = (float)(next_random() % 50) / 1000.0f;
    if (frame % 40 == 0) in.pressed = UI3_NAV_CONFIRM;
    return in;
}

static void frame_of(ui3 *ui, state *s, const ui3_input *in, int frame)
{
    static const char *const levels[] = { "Easy", "Normal", "Hard", "Nightmare" };
    static const char *const tabs[] = { "Picture", "Sound", "Keys" };
    ui3_picture icon = { &skin_texture, 8, 0, 8, 8 };
    ui3_begin(ui, in);
    if (frame == 1) ui3_screen_push(ui, 1);
    ui3_panel_begin(ui, "Beállítások", 10, 10, 180, 0);
    ui3_tabs(ui, tabs, 3, &s->tab);
    ui3_checkbox(ui, "Árnyékok", &s->check);
    ui3_slider(ui, "Hangerő", &s->volume, 0.0f, 1.0f);
    ui3_choice(ui, "Nehézség", levels, 4, &s->difficulty);
    ui3_list_begin(ui, "levels", 50);
    for (int i = 0; i < 6; i++) {
        ui3_push_id(ui, i);
        if (ui3_button_icon(ui, &icon, "Pálya")) s->level = i, ui3_notify(ui, "Pálya %d", i);
        ui3_pop_id(ui);
    }
    ui3_list_end(ui);
    ui3_progress(ui, s->volume);
    if (ui3_button(ui, "Kilépés")) ui3_modal_open(ui, "Biztosan kilépsz?##quit");
    ui3_panel_end(ui);
    if (ui3_modal_begin(ui, "Biztosan kilépsz?##quit", 140)) {
        ui3_row(ui, 2, NULL);
        if (ui3_button(ui, "Igen")) ui3_modal_close(ui);
        if (ui3_button(ui, "Nem")) ui3_modal_close(ui);
        ui3_modal_end(ui);
    }
    s->health = (float)(frame % 60) / 59.0f;
    ui3_bar(ui, "health", 200, 12, 100, 8, 1.0f - s->health, ui3_rgb565(220, 40, 40));
    ui3_counter(ui, &icon, 300, 26, UI3_RIGHT, "x %d", frame);
    ui3_text_style outlined;
    memset(&outlined, 0, sizeof outlined);
    outlined.color = 0xFFFF;
    outlined.edge = UI3_OUTLINE;
    outlined.align = UI3_CENTER;
    outlined.font = &ui3_font_large;
    ui3_print(ui, 250, 50, &outlined, "Kör %d", frame / 10);
    ui3_notices(ui, UI3_TOP_RIGHT, 0, 40, 110);
    ui3_hint hints[2] = { { &icon, NULL, "Kiválaszt" }, { NULL, "Esc", "Vissza" } };
    ui3_hints(ui, hints, 2, UI3_BOTTOM_CENTER, 0, 0);
    ui3_end(ui);
}

static void background(uint16_t *pixels)
{
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) pixels[y * W + x] = ui3_rgb565(x * 255 / W, y * 255 / H, 120);
}

/* mode 0: at once; 1: recorded; 2: recorded and drawn in two bands */
static int run(int mode, int frames, int skinned, const char *out)
{
    static ui3_command commands[2][2048];
    static char text[2][16384];
    ui3_fb fb;
    r3_context ctx;
    ui3 a, b;
    state sa = { 0, 0.5f, 0, 1, 0, 1.0f }, sb = sa;
    ui3_fb_init(&fb, fb_pixels, W, H);
    r3_init(&ctx, W, H, r3_pixels, r3_depth, NULL, NULL, 0);
    ui3_init_fb(&a, &fb, 1);
    ui3_init_r3dsr(&b, &ctx, 1);
    a.style.animations = b.style.animations = 1;
    if (skinned) a.style.skin = b.style.skin = &skin;
    if (mode) {
        ui3_record(&a, commands[0], 2048, text[0], sizeof text[0]);
        ui3_record(&b, commands[1], 2048, text[1], sizeof text[1]);
    }
    int differing = 0, first = -1;
    for (int frame = 0; frame < frames; frame++) {
        background(fb_pixels);
        background(r3_pixels);
        ui3_input in = random_input(frame);
        frame_of(&a, &sa, &in, frame);
        frame_of(&b, &sb, &in, frame);
        if (mode == 1) {
            ui3_fb_render(&fb, &a);
            ui3_r3dsr_render(&ctx, &b);
        } else if (mode == 2) {
            int split = 17 + frame % (H - 30);
            ui3_fb top = fb, bottom = fb;
            r3_context ctop = ctx, cbottom = ctx;
            ui3_fb_set_band(&top, 0, split);
            ui3_fb_set_band(&bottom, split, H);
            r3_set_band(&ctop, 0, split);
            r3_set_band(&cbottom, split, H);
            ui3_fb_render(&bottom, &a);
            ui3_fb_render(&top, &a);
            ui3_r3dsr_render(&cbottom, &b);
            ui3_r3dsr_render(&ctop, &b);
            fb.blend_phase = top.blend_phase;
            ctx.blend_phase = ctop.blend_phase;
        }
        if (memcmp(fb_pixels, r3_pixels, sizeof fb_pixels) || fb.blend_phase != ctx.blend_phase) {
            if (first < 0) first = frame;
            differing++;
        }
        if (out && frame == frames - 1) {
            char path[512];
            snprintf(path, sizeof path, "%s/r3dsr_backend_%d%s.bmp", out, mode, skinned ? "_skin" : "");
            save_bmp_565(path, r3_pixels, W, H);
        }
    }
    CHECK(a.command_count == b.command_count && a.dropped_commands == 0, "both recorded alike, nothing dropped");
    CHECK(fb.blend_phase > 0, "something was blended (%u)", fb.blend_phase);
    return first;
}

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : NULL;
    make_skin();
    static const char *const modes[] = { "at once", "recorded", "recorded in two bands" };
    for (int skinned = 0; skinned < 2; skinned++)
        for (int mode = 0; mode < 3; mode++) {
            seed = 777u + (uint32_t)mode;
            int first = run(mode, 1500, skinned, out);
            CHECK(first < 0, "%s%s: the framebuffer and R3DSR differ, first in frame %d", modes[mode],
                  skinned ? ", skinned" : "", first);
        }
    printf("test_r3dsr: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
