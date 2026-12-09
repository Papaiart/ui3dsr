/*
 * UI3DSR user interface - https://github.com/Papaiart/ui3dsr
 * Copyright (c) 2026 PapaiArt. SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR LicenseRef-PapaiArt-Commercial (see LICENSE, COMMERCIAL.md)
 */
/*
 * A game's menus drawn with no renderer at all: the UI and its framebuffer backend into a plain RGB565 buffer.
 * A pad walks them - the main menu, Settings with its tabs, back, and Quit with its question - and a HUD follows.
 * The design is 320 x 180, drawn at 2x into 640 x 360.
 *
 *   ui3dsr_menu <output folder>     writes menu_main.bmp, menu_settings.bmp, menu_quit.bmp and menu_hud.bmp
 */
#include "ui3dsr_fb.h"
#include "../support/ui3dsr_bmp.h"
#include <stdio.h>
#include <string.h>

#define WIDTH 640
#define HEIGHT 360

enum { MAIN = 1, SETTINGS = 2 };

static uint16_t pixels[WIDTH * HEIGHT];

typedef struct {
    int quit, tab, resolution, fullscreen, brightness, voices, subtitles, jumping;
    float volume, music;
    const char *jump_key;
} game;

/* what the game draws under the menu: a dusk sky over hills, made of plain rows */
static void draw_backdrop(void)
{
    for (int y = 0; y < HEIGHT; y++)
        for (int x = 0; x < WIDTH; x++) {
            int hill = 250 + (int)(18.0 * ((x * 7 % 160) < 80 ? (x * 7 % 160) : 160 - (x * 7 % 160)) / 80.0) - x / 16;
            uint16_t c = y > hill ? ui3_rgb565(24, 36 + y / 12, 30) : ui3_rgb565(40 + y / 3, 30 + y / 5, 90 + y / 4);
            pixels[y * WIDTH + x] = c;
        }
}

static void hints(ui3 *ui, int screen)
{
    ui3_hint h[2] = { { NULL, "A", "Choose" }, { NULL, "B", "Back" } };
    ui3_hints(ui, h, screen == MAIN ? 1 : 2, UI3_BOTTOM_RIGHT, 0, 0); /* B goes nowhere from the first screen */
}

static void main_menu(ui3 *ui, game *g)
{
    ui3_panel_begin(ui, "Star Hunter", 110, 40, 100, 0);
    ui3_default_focus(ui);
    ui3_describe(ui, "A new adventure, from the first level.");
    ui3_button(ui, "New game");
    ui3_describe(ui, "From where you left off.");
    ui3_button(ui, "Continue");
    ui3_describe(ui, "Picture, sound and controls.");
    if (ui3_button(ui, "Settings")) ui3_screen_push(ui, SETTINGS);
    ui3_describe(ui, "Back to the desktop.");
    if (ui3_button(ui, "Quit")) ui3_modal_open(ui, "Quit##quit");
    ui3_panel_end(ui);
    if (ui3_modal_begin(ui, "Quit##quit", 130)) {
        ui3_label(ui, "Quit the game?");
        ui3_row(ui, 2, NULL);
        if (ui3_button(ui, "Yes")) g->quit = 1, ui3_modal_close(ui);
        ui3_default_focus(ui);
        if (ui3_button(ui, "No")) ui3_modal_close(ui);
        ui3_modal_end(ui);
    }
}

static void settings(ui3 *ui, game *g)
{
    static const char *const tabs[] = { "Picture", "Sound", "Controls" };
    /* UTF-8 written out byte by byte, so that every compiler reads the same text: 640 × 360, Français, ... */
    static const char *const resolutions[] = { "640 \xC3\x97 360", "1280 \xC3\x97 720", "1920 \xC3\x97 1080" };
    static const char *const languages[] = { "English", "Fran\xC3\xA7" "ais", "Espa\xC3\xB1ol", "Portugu\xC3\xAAs" };
    ui3_panel_begin(ui, "Settings", 70, 10, 180, 0);
    ui3_tabs(ui, tabs, 3, &g->tab);
    if (g->tab == 0) {
        ui3_describe(ui, "The size of the picture in pixels.");
        ui3_choice(ui, "Resolution", resolutions, 3, &g->resolution);
        ui3_describe(ui, "Fills the whole screen.");
        ui3_checkbox(ui, "Full screen", &g->fullscreen);
        ui3_describe(ui, "A darker or a lighter picture.");
        ui3_slider_int(ui, "Brightness", &g->brightness, 0, 10);
    } else if (g->tab == 1) {
        ui3_describe(ui, "Every sound together.");
        ui3_slider(ui, "Volume", &g->volume, 0.0f, 1.0f);
        ui3_describe(ui, "The music alone.");
        ui3_slider(ui, "Music", &g->music, 0.0f, 1.0f);
        ui3_describe(ui, "The language the characters speak.");
        ui3_choice(ui, "Voices", languages, 4, &g->voices);
        ui3_describe(ui, "What is said, at the bottom of the picture.");
        ui3_checkbox(ui, "Subtitles", &g->subtitles);
    } else {
        ui3_describe(ui, "Press the button to jump with.");
        if (ui3_binding(ui, "Jump", g->jump_key)) g->jumping = 1;
        ui3_describe(ui, "This one cannot be changed.");
        ui3_binding(ui, "Fire", "Ctrl");
    }
    ui3_separator(ui);
    if (ui3_button(ui, "Back")) ui3_screen_pop(ui);
    ui3_panel_end(ui);
}

/* one frame of the menus, with this frame's pad actions */
static void frame(ui3 *ui, game *g, uint32_t pressed)
{
    ui3_input in;
    memset(&in, 0, sizeof in);
    in.pointer_x = in.pointer_y = -1; /* no mouse */
    in.pressed = pressed;
    in.dt = 1.0f / 60.0f;
    draw_backdrop();
    ui3_begin(ui, &in);
    if (ui3_screen(ui) == 0) ui3_screen_push(ui, MAIN);
    int screen = ui3_screen(ui);
    if (screen == MAIN) main_menu(ui, g);
    else settings(ui, g);
    ui3_text_style line;
    memset(&line, 0, sizeof line);
    line.color = ui3_rgb565(220, 215, 190);
    line.edge = UI3_SHADOW;
    line.align = UI3_CENTER;
    int x, y;
    ui3_anchor(ui, UI3_BOTTOM_CENTER, 0, 24, 0, 0, &x, &y);
    ui3_print(ui, x, y, &line, "%s", ui3_description(ui));
    hints(ui, screen);
    ui3_end(ui);
}

/* each action, then a frame with none */
static void press(ui3 *ui, game *g, const uint32_t *actions, int count)
{
    for (int i = 0; i < count; i++) {
        frame(ui, g, actions[i]);
        frame(ui, g, 0);
    }
}

static void save(const char *out, const char *name)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s", out, name);
    if (save_bmp_565(path, pixels, WIDTH, HEIGHT)) printf("wrote %s\n", path);
    else printf("could not write %s\n", path);
}

/* a HUD over the game: health with a trail, a counter, notices and the hints */
static void hud(ui3 *ui, const char *out)
{
    static uint16_t coin_texels[8 * 8];
    static uint8_t coin_alpha[8 * 8];
    for (int v = 0; v < 8; v++)
        for (int u = 0; u < 8; u++) {
            int dx = 2 * u - 7, dy = 2 * v - 7, d = dx * dx + dy * dy;
            coin_texels[v * 8 + u] = d < 20 ? ui3_rgb565(255, 214, 80) : ui3_rgb565(196, 140, 40);
            coin_alpha[v * 8 + u] = (uint8_t)(d < 60 ? 255 : 0);
        }
    ui3_texture coin_texture = { coin_texels, 3, 3, coin_alpha };
    ui3_picture coin = { &coin_texture, 0, 0, 0, 0 };
    float health[] = { 1.0f, 0.55f, 0.55f, 0.55f };
    for (int f = 0; f < 4; f++) {
        ui3_input in;
        memset(&in, 0, sizeof in);
        in.pointer_x = in.pointer_y = -1;
        in.dt = 0.1f;
        draw_backdrop();
        ui3_begin(ui, &in);
        if (f == 1) ui3_notify(ui, "Caught 12 stars");
        if (f == 2) ui3_notify(ui, "New level: the Misty Vale");
        int x, y;
        ui3_anchor(ui, UI3_TOP_LEFT, 0, 0, 0, 0, &x, &y);
        ui3_bar(ui, "health", x, y, 70, 7, health[f], ui3_rgb565(220, 50, 50));
        ui3_bar(ui, NULL, x, y + 10, 48, 4, 0.8f, ui3_rgb565(80, 170, 240));
        ui3_anchor(ui, UI3_TOP_RIGHT, 0, 0, 0, 0, &x, &y);
        ui3_counter(ui, &coin, x, y, UI3_RIGHT, "\xC3\x97 %d", 1250 + 12 * f); /* × 1250 */
        ui3_notices(ui, UI3_TOP_CENTER, 0, 0, 140);
        ui3_hint h[2] = { { NULL, "A", "Jump" }, { NULL, "X", "Fire" } };
        ui3_hints(ui, h, 2, UI3_BOTTOM_LEFT, 0, 0);
        ui3_end(ui);
    }
    save(out, "menu_hud.bmp");
}

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : ".";
    ui3_fb fb;
    ui3 ui;
    game g = { 0, 0, 1, 1, 6, 1, 1, 0, 0.8f, 0.5f, "Space" };
    ui3_fb_init(&fb, pixels, WIDTH, HEIGHT);
    ui3_init_fb(&ui, &fb, 1);
    ui3_virtual(&ui, 320, 180);
    ui.style.title_font = &ui3_font_large;

    /* The pad, one press and a quiet frame after it, as a player's thumb would: first the panels learn their
       height, then down to Settings (the first press only shows the focus, on New game) */
    const uint32_t to_settings[] = { 0, 0, UI3_NAV_DOWN, UI3_NAV_DOWN, UI3_NAV_DOWN };
    press(&ui, &g, to_settings, 5);
    save(out, "menu_main.bmp");
    /* into Settings, the Sound tab, the volume a step down, the music two up */
    const uint32_t in_settings[] = { UI3_NAV_CONFIRM, UI3_NAV_TAB_NEXT, UI3_NAV_LEFT, UI3_NAV_DOWN, UI3_NAV_RIGHT,
                                     UI3_NAV_RIGHT };
    press(&ui, &g, in_settings, 6);
    save(out, "menu_settings.bmp");
    /* back (the focus is on Settings again), down to Quit, and the question, its focus on No */
    const uint32_t to_quit[] = { UI3_NAV_CANCEL, UI3_NAV_DOWN, UI3_NAV_CONFIRM, 0 };
    press(&ui, &g, to_quit, 4);
    save(out, "menu_quit.bmp");
    /* No: the window closes, nobody quits */
    const uint32_t no[] = { UI3_NAV_CONFIRM };
    press(&ui, &g, no, 1);
    printf("volume %.2f, music %.2f, quit %d\n", g.volume, g.music, g.quit);

    ui3_init_fb(&ui, &fb, 1);
    ui3_virtual(&ui, 320, 180);
    hud(&ui, out);
    return 0;
}
