/*
 * UI3DSR user interface - https://github.com/Papaiart/ui3dsr
 * Copyright (c) 2026 PapaiArt. SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR LicenseRef-PapaiArt-Commercial (see LICENSE, COMMERCIAL.md)
 */
/*
 * Tests for the immediate-mode UI: glyph pixels, clipping, blended rectangles to the bit, mouse and keyboard / pad behaviour of every widget,
 * recording, and a screenshot (ui_menu.bmp) to read. Text itself (UTF-8, fonts, wrapping) is in test_text.c.
 *
 *   test_ui <output folder>
 */
#include "ui3dsr.h"
#include "test_util.h"

#define W 320
#define H 200

static uint16_t color[W * H];
static ui3_fb ctx;
static ui3 ui;

static void reset_buffer(void)
{
    ui3_fb_init(&ctx, color, W, H);
    fb_clear(&ctx, 0x0000);
}

static ui3_input mouse(int x, int y, int down)
{
    ui3_input in;
    memset(&in, 0, sizeof in);
    in.pointer_x = x;
    in.pointer_y = y;
    in.pointer_down = down;
    return in;
}

static ui3_input key(int which) /* 0 up, 1 down, 2 left, 3 right, 4 confirm */
{
    static const uint32_t actions[5] = { UI3_NAV_UP, UI3_NAV_DOWN, UI3_NAV_LEFT, UI3_NAV_RIGHT, UI3_NAV_CONFIRM };
    ui3_input in = mouse(-100, -100, 0);
    in.pressed = actions[which];
    return in;
}

static const ui3_glyph *find_glyph(const ui3_font *font, uint32_t c)
{
    for (int i = 0; i < font->glyph_count; i++)
        if (font->glyphs[i].codepoint == c) return &font->glyphs[i];
    return NULL;
}

static int glyph_bit(const ui3_font *font, const ui3_glyph *g, int x, int y)
{
    if (x < 0 || y < 0 || x >= g->width || y >= g->height) return 0;
    return (font->bitmap[g->bitmap + (size_t)y * ((g->width + 7) / 8) + (size_t)(x >> 3)] & (0x80 >> (x & 7))) != 0;
}

/* the width of ASCII text in a font: the pen's travel to the right edge of the last ink */
static int ascii_width(const ui3_font *font, int k, const char *text)
{
    int pen = 0, right = 0;
    for (; *text; text++) {
        const ui3_glyph *g = find_glyph(font, (uint8_t)*text);
        if (g->width && pen + (g->x + g->width) * k > right) right = pen + (g->x + g->width) * k;
        pen += g->advance * k;
    }
    return right;
}

static void test_glyphs(void)
{
    const ui3_font *font = &ui3_font_small;
    const ui3_glyph *a = find_glyph(font, 'A');
    reset_buffer();
    ui3_init_fb(&ui, &ctx, 1);
    ui.style.text_shadow = 0xFFFF; /* same as the colour below: no shadow */
    ui3_text(&ui, 10, 20, 0xFFFF, "A");
    int exact = 1;
    for (int y = -1; y < font->line_height + 1; y++)
        for (int x = -1; x < a->advance + 1; x++)
            exact &= (color[(20 + y) * W + 10 + x] == 0xFFFF) == glyph_bit(font, a, x - a->x, y - a->y);
    CHECK(exact, "'A' drawn exactly as the font says, nothing around it");

    reset_buffer();
    ui3_init_fb(&ui, &ctx, 3);
    ui.style.text_shadow = 0xFFFF;
    ui3_text(&ui, 0, 0, 0xFFFF, "A");
    int scaled = 1;
    for (int y = 0; y < font->line_height * 3; y++)
        for (int x = 0; x < a->advance * 3; x++)
            scaled &= (color[y * W + x] == 0xFFFF) == glyph_bit(font, a, x / 3 - a->x, y / 3 - a->y);
    CHECK(scaled, "scale 3: every font pixel is a 3x3 block");

    CHECK(ui3_text_width(&ui, "Hello") == ascii_width(font, 3, "Hello"), "text width (%d)", ui3_text_width(&ui, "Hello"));
    CHECK(ui3_line_height(&ui) == font->line_height * 3, "line height (%d)", ui3_line_height(&ui));
    /* ui3_text draws "##" like any text, so its width counts it; only widget labels hide the suffix */
    CHECK(ui3_text_width(&ui, "Play##level2") == ascii_width(font, 3, "Play##level2"),
          "the width of free text counts \"##\" and what follows (%d)", ui3_text_width(&ui, "Play##level2"));
}

static void test_clipping(void)
{
    reset_buffer();
    ui3_init_fb(&ui, &ctx, 2);
    int coords[] = { -2147483647 - 1, -100000, -50, -1, 0, 5, W - 3, W, W + 7, 100000, 2147483647 };
    int n = (int)(sizeof coords / sizeof *coords);
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++) {
            ui3_text(&ui, coords[i], coords[j], 0xFFFF, "Clip me %d", i);
            fb_fill_rect(&ctx, coords[i], coords[j], coords[(i + j) % n], coords[(i * 3 + j) % n], 0x07E0, (uint8_t)(i * 40));
        }
    ui3_input in = mouse(0, 0, 0);
    ui3_begin(&ui, &in);
    ui3_panel_begin(&ui, "Off the edge", W - 40, H - 30, 200, 0);
    ui3_button(&ui, "A button that does not fit");
    ui3_slider(&ui, "Slider", &(float){ 0.5f }, 0.0f, 1.0f);
    ui3_end(&ui);
    CHECK(1, "drawing past every edge stays inside the buffer (run under AddressSanitizer)");
}

static void test_blending(void)
{
    /* see-through rectangles over a background of every colour, so that channels move up and down: each pixel
       against the rule in test_util.h, draw by draw, across enough draws that the threshold moves on by rows too */
    static uint16_t expected[W * H];
    ui3_fb_init(&ctx, color, W, H);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) color[y * W + x] = ui3_rgb565(x * 255 / (W - 1), y * 255 / (H - 1), (x * 7 + y * 13) & 255);
    memcpy(expected, color, sizeof expected);
    static const struct { int x, y, w, h; uint16_t color; int alpha; } rects[] = {
        { 10, 10, 120, 80, 0xF8E3, 128 }, { -20, 40, 100, 90, 0x17A7, 77 }, { 200, -10, 150, 60, 0xFFFF, 200 },
        { W + 5, 0, 10, 10, 0x0000, 100 },  /* off the buffer: not drawn, no draw number */
        { 50, 50, 60, 60, 0x001F, 0 },      /* alpha 0: nothing */
        { 0, 0, W, H, 0x0000, 1 },          /* almost nothing: the rounding alone */
        { 30, 120, 90, 70, 0xFE40, 255 },   /* solid, but a draw all the same */
        { 100, 20, 180, 170, 0x59F9, 254 },
    };
    uint32_t phase = 5;
    ctx.blend_phase = phase;
    for (int round = 0; round < 3; round++)
        for (int i = 0; i < (int)(sizeof rects / sizeof *rects); i++) {
            int x0 = rects[i].x, y0 = rects[i].y, x1 = x0 + rects[i].w, y1 = y0 + rects[i].h, alpha = rects[i].alpha;
            fb_fill_rect(&ctx, x0, y0, rects[i].w, rects[i].h, rects[i].color, (uint8_t)alpha);
            if (x0 < 0) x0 = 0;
            if (y0 < 0) y0 = 0;
            if (x1 > W) x1 = W;
            if (y1 > H) y1 = H;
            if (!alpha || x0 >= x1 || y0 >= y1) continue;
            for (int y = y0; y < y1; y++)
                for (int x = x0; x < x1; x++)
                    expected[y * W + x] = expected_blend(rects[i].color, expected[y * W + x], alpha, x, y, phase);
            phase++;
        }
    int wrong = 0;
    for (int i = 0; i < W * H; i++) wrong += color[i] != expected[i];
    CHECK(wrong == 0 && ctx.blend_phase == phase, "blended rectangles: %d pixels off the dithered rule, blend_phase %u of %u",
          wrong, ctx.blend_phase, phase);
}

/* A panel with two buttons, a checkbox and a slider, as a game would build it each frame. */
typedef struct { int start, quit, shadows; float volume; int changed_check, changed_slider; } menu_result;
static int shadows_value;
static float volume_value;

static menu_result run_menu(ui3_input in)
{
    menu_result r;
    memset(&r, 0, sizeof r);
    reset_buffer();
    ui3_begin(&ui, &in);
    ui3_panel_begin(&ui, "Menu", 20, 20, 160, 0);
    r.start = ui3_button(&ui, "Start");
    r.quit = ui3_button(&ui, "Quit");
    r.changed_check = ui3_checkbox(&ui, "Shadows", &shadows_value);
    r.changed_slider = ui3_slider(&ui, "Volume", &volume_value, 0.0f, 10.0f);
    ui3_panel_end(&ui);
    ui3_end(&ui);
    r.shadows = shadows_value;
    r.volume = volume_value;
    return r;
}

/* Rows (scale 1): a line is 11 high plus 2 padding above and below = 15; the title row, 4 of spacing, then each
   widget 15 high with 2 between, from y = 20 + 15 + 4 = 39. x runs from 22 to 177. ROWn is a row's middle. */
enum { ROW_H = 15, TOP = 20 + ROW_H + 4, ROW_STEP = ROW_H + 2, ROW0 = TOP + ROW_H / 2, ROW1 = ROW0 + ROW_STEP,
       ROW2 = ROW1 + ROW_STEP, ROW3 = ROW2 + ROW_STEP, LEFT = 22, RIGHT = 177 };

static void test_mouse(void)
{
    ui3_init_fb(&ui, &ctx, 1);
    shadows_value = 0;
    volume_value = 5.0f;
    run_menu(mouse(0, 0, 0));
    menu_result r = run_menu(mouse(100, ROW0, 1));
    CHECK(!r.start, "press alone is no click");
    r = run_menu(mouse(101, ROW0, 0));
    CHECK(r.start && !r.quit, "release on the button clicks it");
    r = run_menu(mouse(100, ROW1, 1));
    r = run_menu(mouse(100, ROW0, 0));
    CHECK(!r.start && !r.quit, "released over another button: neither");
    r = run_menu(mouse(5, 5, 1));
    r = run_menu(mouse(100, ROW1, 0));
    CHECK(!r.quit, "pressed outside, released on it: no click");

    r = run_menu(mouse(60, ROW2, 1));
    r = run_menu(mouse(60, ROW2, 0));
    CHECK(r.shadows == 1 && r.changed_check, "checkbox click turns it on");
    r = run_menu(mouse(60, ROW2, 1));
    r = run_menu(mouse(60, ROW2, 0));
    CHECK(r.shadows == 0, "and off");

    r = run_menu(mouse(LEFT, ROW3, 1));
    CHECK(close_to(r.volume, 0.0f, 1e-4f) && r.changed_slider, "slider at its left edge is the minimum (%g)", r.volume);
    r = run_menu(mouse(RIGHT, ROW3, 1));
    CHECK(close_to(r.volume, 10.0f, 1e-4f), "dragged to the right edge: maximum (%g)", r.volume);
    r = run_menu(mouse(300, ROW0, 1));
    CHECK(close_to(r.volume, 10.0f, 1e-4f), "dragging past the end clamps (%g)", r.volume);
    r = run_menu(mouse((LEFT + RIGHT) / 2, ROW3 + 50, 1));
    CHECK(close_to(r.volume, 5.0f, 0.05f), "the slider follows the mouse while held, off its row too (%g)", r.volume);
    r = run_menu(mouse((LEFT + RIGHT) / 2, ROW3, 0));
    r = run_menu(mouse(LEFT, ROW0, 0));
    CHECK(close_to(r.volume, 5.0f, 0.05f), "released: moving the mouse no longer changes it");
}

static void test_keys(void)
{
    ui3_init_fb(&ui, &ctx, 1);
    shadows_value = 0;
    volume_value = 5.0f;
    run_menu(mouse(-100, -100, 0)); /* the UI learns there are four focusable widgets */
    run_menu(key(1));               /* focus: Start */
    menu_result r = run_menu(key(1)); /* focus: Quit */
    CHECK(!r.quit, "moving the focus does not press");
    r = run_menu(key(4));
    CHECK(r.quit && !r.start, "activate presses the focused button");
    run_menu(key(1));               /* Shadows */
    r = run_menu(key(3));
    CHECK(r.shadows == 1, "right turns the focused checkbox on");
    r = run_menu(key(2));
    CHECK(r.shadows == 0, "left turns it off");
    run_menu(key(1));               /* Volume */
    r = run_menu(key(3));
    CHECK(close_to(r.volume, 5.5f, 1e-4f), "right on a slider: +5%% of its range (%g)", r.volume);
    run_menu(key(1));               /* wraps to Start */
    r = run_menu(key(4));
    CHECK(r.start, "down from the last widget wraps to the first");
    run_menu(key(0));               /* up from Start wraps to Volume */
    r = run_menu(key(2));
    CHECK(close_to(r.volume, 5.0f, 1e-4f), "up from the first wraps to the last (%g)", r.volume);
    /* the focus frame shows while navigating with keys */
    int frame = 0;
    for (int x = 18; x < 182; x++) frame |= color[(ROW3 - ROW_H / 2 - 1) * W + x] == ui.style.focus;
    CHECK(frame, "the focused widget is framed");
}

static void test_same_labels(void)
{
    ui3_init_fb(&ui, &ctx, 1);
    int got[2] = { 0, 0 };
    for (int f = 0; f < 3; f++) {
        ui3_input in = mouse(100, ROW1, f == 1);
        reset_buffer();
        ui3_begin(&ui, &in);
        ui3_panel_begin(&ui, "Levels", 20, 20, 160, 0);
        got[0] |= ui3_button(&ui, "Play##1");
        got[1] |= ui3_button(&ui, "Play##2");
        ui3_end(&ui);
    }
    CHECK(!got[0] && got[1], "two \"Play\" buttons told apart by their ## suffix");
}

static void test_panel_height(void)
{
    ui3_init_fb(&ui, &ctx, 1);
    ui.style.panel_alpha = 255;
    run_menu(mouse(0, 0, 0)); /* first frame: height unknown */
    run_menu(mouse(0, 0, 0));
    /* the slider's row ends at TOP + 3 * 17 + 15 = 105; with spacing after it and below it the panel ends at 108 */
    int bottom = TOP + 3 * ROW_STEP + ROW_H + 2 + 2 - 1;
    CHECK(bottom == 108, "the arithmetic above (%d)", bottom);
    CHECK(color[(bottom - 1) * W + 100] == ui.style.panel, "panel background under the last widget");
    CHECK(color[bottom * W + 100] == ui.style.border, "border at its measured bottom");
    CHECK(color[(bottom + 1) * W + 100] == 0x0000, "nothing below the panel");
    CHECK(ui3_line_height(&ui) + 4 == ROW_H, "rows as the font says");
}

/* ---- screenshots ---- */

/* One frame of a menu with every widget, the focus frame, HUD text off the edges and characters outside the font,
   into a context that may be a band of the buffer; record: commands for ui3_record, or NULL to draw at once. */
static void full_menu_frame(ui3 *u, const ui3_input *in, int *shadows, float *volume)
{
    ui3_begin(u, in);
    ui3_panel_begin(u, "Options##main", 20, 12, 180, 0);
    ui3_label(u, "Frame %d", 3);
    ui3_button(u, "Start");
    ui3_checkbox(u, "Shadows", shadows);
    ui3_slider(u, "Volume", volume, 0.0f, 1.0f);
    ui3_progress(u, 0.4f);
    ui3_separator(u);
    ui3_button(u, "Quit, with a label too long for its button");
    ui3_panel_end(u);
    ui3_text(u, 230, 4, ui3_rgb565(255, 255, 0), "%d fps", 60);
    ui3_text(u, W - 20, H - 6, 0xFFFF, "cut off at the edges \x80\xFF\t");
    ui3_text(u, -1000000, 50, 0xFFFF, "far off screen");
    ui3_end(u);
}

static void record_menu(ui3 *u, ui3_fb *c, ui3_command *commands, int capacity, char *text, uint32_t text_capacity)
{
    ui3_init_fb(u, c, 2);
    if (commands) ui3_record(u, commands, capacity, text, text_capacity);
    int shadows = 1;
    float volume = 0.5f;
    ui3_input none = mouse(0, 0, 0);
    ui3_input in[3] = { none, key(1), key(1) }; /* the focus frame needs keys; the panel's height needs a frame */
    for (int f = 0; f < 3; f++) {
        fb_clear(c, 0x0841);
        c->blend_phase = 0; /* every frame dithers its translucent rectangles alike */
        full_menu_frame(u, &in[f], &shadows, &volume);
    }
}

static void test_recording(void)
{
    static uint16_t direct[W * H];
    static ui3_command commands[1024];
    static char text[4096];

    /* drawn at once */
    reset_buffer();
    ui3 at_once;
    record_menu(&at_once, &ctx, NULL, 0, NULL, 0);
    memcpy(direct, color, sizeof direct);

    /* recorded, then drawn in one go */
    reset_buffer();
    ui3 recorded;
    record_menu(&recorded, &ctx, commands, 1024, text, sizeof text);
    ctx.blend_phase = 0; /* as the frame drawn at once started */
    ui3_fb_render(&ctx, &recorded);
    CHECK(recorded.command_count > 20 && recorded.dropped_commands == 0, "%d commands recorded, %d dropped",
          recorded.command_count, recorded.dropped_commands);
    CHECK(memcmp(direct, color, sizeof direct) == 0, "the recorded frame should draw the pixels drawn at once");

    /* recorded, then drawn in two bands, as two threads would */
    ui3_fb top, bottom;
    ui3_fb_init(&top, color, W, H);
    ui3_fb_init(&bottom, color, W, H);
    ui3_fb_set_band(&top, 0, 77);
    ui3_fb_set_band(&bottom, 77, H);
    fb_clear(&top, 0x0841);
    fb_clear(&bottom, 0x0841);
    ui3_fb_render(&bottom, &recorded);
    ui3_fb_render(&top, &recorded);
    CHECK(memcmp(direct, color, sizeof direct) == 0, "two bands drawing the same commands should give the same pixels");

    /* lists too small: what fits is drawn, the rest counted, nothing written past them */
    static ui3_command small[9];
    static char small_text[13];
    memset(small, 0xAB, sizeof small);
    memset(small_text, 0xCD, sizeof small_text);
    reset_buffer();
    ui3 tight;
    record_menu(&tight, &ctx, small, 8, small_text, 12);
    ui3_fb_render(&ctx, &tight);
    const unsigned char *guard = (const unsigned char *)&small[8];
    int intact = (unsigned char)small_text[12] == 0xCD;
    for (size_t i = 0; i < sizeof small[8]; i++) intact &= guard[i] == 0xAB;
    CHECK(tight.command_count == 8 && tight.text_count <= 12 && tight.dropped_commands > 0 && intact,
          "full lists: %d commands, %u bytes of text, %d dropped, guards %s", tight.command_count,
          (unsigned)tight.text_count, tight.dropped_commands, intact ? "intact" : "overwritten");

    /* back to drawing at once */
    ui3_record(&tight, NULL, 0, NULL, 0);
    reset_buffer();
    ui3_text(&tight, 0, 0, 0xFFFF, "A");
    int lit = 0;
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 10; x++) lit += color[y * W + x] == 0xFFFF;
    CHECK(tight.command_count == 0 && lit > 10, "ui3_record(NULL) should draw at once again: %d pixels lit", lit);
}

static void test_screenshots(const char *out)
{
    static uint8_t rgb[W * H * 3];
    char path[512];

    /* a menu over a 3D-looking background, focus on the slider, HUD text */
    ui3_init_fb(&ui, &ctx, 1);
    shadows_value = 1;
    volume_value = 6.5f;
    int keys[] = { -1, 1, 1, 1, 1 };
    for (int f = 0; f < 5; f++) {
        ui3_input in = keys[f] < 0 ? mouse(-1, -1, 0) : key(keys[f]);
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) color[y * W + x] = ui3_rgb565(30 + y / 3, 40 + x / 8, 70 + ((x / 16 + y / 16) & 1) * 30);
        ui3_begin(&ui, &in);
        ui3_panel_begin(&ui, "Options", 20, 20, 170, 0);
        ui3_label(&ui, "Graphics");
        ui3_button(&ui, "Resume");
        ui3_checkbox(&ui, "Shadows", &shadows_value);
        ui3_slider(&ui, "Volume", &volume_value, 0.0f, 10.0f);
        ui3_separator(&ui);
        ui3_label(&ui, "Loading level");
        ui3_progress(&ui, 0.62f);
        ui3_button(&ui, "Quit");
        ui3_panel_end(&ui);
        ui3_text(&ui, 220, 6, ui3_rgb565(255, 230, 90), "60 fps");
        ui3_text(&ui, 220, 20, ui3_rgb565(120, 255, 140), "HP 87/100");
        ui3_end(&ui);
    }
    for (int i = 0; i < W * H; i++) rgb_from_565(color[i], rgb + i * 3);
    snprintf(path, sizeof path, "%s/ui_menu.bmp", out);
    save_bmp(path, rgb, W, H);
}

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : ".";
    test_glyphs();
    test_clipping();
    test_blending();
    test_mouse();
    test_keys();
    test_same_labels();
    test_panel_height();
    test_recording();
    test_screenshots(out);
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
