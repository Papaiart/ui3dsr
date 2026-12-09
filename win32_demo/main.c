/*
 * UI3DSR user interface - https://github.com/Papaiart/ui3dsr
 * Copyright (c) 2026 PapaiArt. SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR LicenseRef-PapaiArt-Commercial (see LICENSE, COMMERCIAL.md)
 */
/*
 * UI3DSR Windows demo - the menus and the HUD of a small game in a plain Win32 window, drawn by UI3DSR's
 * framebuffer backend with no renderer at all. Not part of the library: it only uses the public headers and links
 * ui3dsr::ui3dsr.
 *
 *   - a main menu, settings in four tabs, an about screen, a pause menu and questions in modal windows
 *   - the mouse and its wheel, the keyboard and an XInput gamepad, all at once; the hints follow the last one used
 *   - key bindings that the game really uses, each waiting for the next key pressed
 *   - menu sounds played from the UI's events (made here as WAV in memory, played with PlaySound)
 *   - a 320 x 180 or 640 x 360 design drawn at the largest whole multiple that fits the window, every pixel sharp
 *   - a skin from a 64 x 64 texture made here, or the built-in colours; animations on or off
 *   - the main and pause menus in English, French, German or Spanish, their buttons keeping the focus
 *   - a HUD: health with the damage just taken, a dash bar, a star counter, notices and button hints
 *   - every frame recorded, then drawn in one go or in four bands, with what that cost (F1)
 *
 * The RGB565 buffer is the window's size and goes to it as it is: GDI takes 565 directly with BI_BITFIELDS.
 *
 * Controls: arrows, Enter, Esc, Page Up and Page Down (or a pad's stick, A, B and shoulders) for the menus; in the
 * game A and D (or the stick) to move, Space (or A) to dash, P or Esc (or Start) to pause. F1 inside the UI,
 * F11 full screen, F12 screenshot.
 */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>
#include <mmsystem.h>
#include <xinput.h>

#include "ui3dsr_fb.h"
#include "ui3dsr_bmp.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int clamp255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static int floor_div(int a, int b) { return a / b - (a % b != 0 && (a < 0) != (b < 0)); }

/* ------------------------------------------------------------------------------------------------------------ */
/* a 64 x 64 texture made texel by texel: the skin's frames, the icons and the game's sprites                    */
/* ------------------------------------------------------------------------------------------------------------ */

static uint16_t atlas_texels[64 * 64];
static uint8_t atlas_alpha[64 * 64];
static const ui3_texture atlas = { atlas_texels, 6, 6, atlas_alpha };

static uint32_t art_seed = 7;
static int grain(void) { art_seed = art_seed * 1103515245u + 12345u; return (int)(art_seed >> 16 & 15) - 8; }

static void put(int u, int v, uint16_t c, uint8_t a)
{
    atlas_texels[v * 64 + u] = c;
    atlas_alpha[v * 64 + u] = a;
}

/* A 16 x 16 frame: a dark rim with its corners cut, a bevel `bevel` texels wide inside it (light above and left,
   dark below and right), and a body with some grain. */
static void frame_art(int u0, int v0, int r, int g, int b, int bevel, uint16_t light, uint16_t dark, int rough)
{
    for (int v = 0; v < 16; v++)
        for (int u = 0; u < 16; u++) {
            int corner = (u == 0 || u == 15) && (v == 0 || v == 15);
            int rim = u == 0 || v == 0 || u == 15 || v == 15;
            int from_top = v - 1, from_left = u - 1, from_bottom = 14 - v, from_right = 14 - u;
            uint16_t c;
            if (rim) c = ui3_rgb565(14, 11, 8);
            else if (from_top < bevel || from_left < bevel)
                c = from_bottom < bevel - from_top || from_right < bevel - from_left ? dark : light;
            else if (from_bottom < bevel || from_right < bevel) c = dark;
            else {
                int n = grain() * rough;
                c = ui3_rgb565(clamp255(r + n), clamp255(g + n), clamp255(b + n));
            }
            put(u0 + u, v0 + v, c, (uint8_t)(corner ? 0 : 255));
        }
}

/* Pixel art from rows of characters: '.' is see-through, the others are looked up in keys / colours. */
static void art(int u0, int v0, const char *const *rows, int w, int h, const char *keys, const uint16_t *colours)
{
    for (int v = 0; v < h; v++)
        for (int u = 0; u < w; u++) {
            const char *k = strchr(keys, rows[v][u]);
            if (rows[v][u] == '.' || !k) put(u0 + u, v0 + v, 0, 0);
            else put(u0 + u, v0 + v, colours[k - keys], 255);
        }
}

static void pad_button_art(int u0, const char *const *rows, uint16_t disc)
{
    uint16_t colours[2];
    colours[0] = disc;
    colours[1] = ui3_rgb565(245, 245, 240);
    art(u0, 32, rows, 8, 8, "#o", colours);
}

static void make_atlas(void)
{
    uint16_t brass = ui3_rgb565(214, 172, 92), brass_dark = ui3_rgb565(104, 74, 36);
    frame_art(0, 0, 52, 52, 60, 2, brass, brass_dark, 1);                                         /* panel */
    frame_art(16, 0, 188, 148, 72, 1, ui3_rgb565(238, 204, 128), brass_dark, 0);                 /* title */
    frame_art(32, 0, 78, 74, 72, 1, ui3_rgb565(124, 118, 108), ui3_rgb565(42, 40, 38), 1);      /* widget */
    frame_art(48, 0, 112, 92, 62, 1, brass, brass_dark, 1);                                       /* lit */
    frame_art(0, 16, 54, 44, 32, 1, brass_dark, brass, 1);                                        /* held */
    frame_art(16, 16, 150, 112, 52, 1, ui3_rgb565(238, 204, 128), brass_dark, 0);               /* chosen tab */
    frame_art(32, 16, 222, 124, 44, 1, ui3_rgb565(255, 196, 112), ui3_rgb565(122, 52, 20), 0);  /* fill */
    for (int v = 0; v < 16; v++)                                                                  /* focus ring */
        for (int u = 0; u < 16; u++) {
            int ring = u < 3 || v < 3 || u > 12 || v > 12, corner = (u == 0 || u == 15) && (v == 0 || v == 15);
            int outer = u == 0 || v == 0 || u == 15 || v == 15;
            put(48 + u, 16 + v, outer ? ui3_rgb565(30, 20, 6) : ui3_rgb565(255, 214, 80),
                (uint8_t)(ring && !corner ? 255 : 0));
        }

    static const char *const tick[6] = { ".....#", "....##", "#..##.", "####..", ".##...", "......" };
    static const char *const star[8] = { "...#....", "...##...", "#######.", ".#####..",
                                         "..###...", ".##.##..", ".#...#..", "........" };
    static const char *const rock[8] = { "..####..", ".#oo++#.", "#oo+++##", "#o+++#+#",
                                         "#++++###", "#+#+++#.", ".##++#..", "..###..." };
    static const char *const pad_a[8] = { "..####..", ".##oo##.", "##o##o##", "##oooo##",
                                          "##o##o##", "##o##o##", ".######.", "..####.." };
    static const char *const pad_b[8] = { "..####..", ".#ooo##.", "##o##o##", "##ooo###",
                                          "##o##o##", "##ooo###", ".######.", "..####.." };
    static const char *const pad_x[8] = { "..####..", ".#o##o#.", "##o##o##", "###oo###",
                                          "###oo###", "##o##o##", ".#o##o#.", "..####.." };
    static const char *const pad_y[8] = { "..####..", ".#o##o#.", "##o##o##", "###oo###",
                                          "###oo###", "###oo###", ".######.", "..####.." };
    static const char *const catcher[8] = { "#..............#", "#o............o#", "#oo..........oo#",
                                            ".#oo........oo#.", ".#ooo++++++ooo#.", "..#oooooooooo#..",
                                            "...##########...", "................" };
    uint16_t gold[1], pale[1], stone[3], bowl[3];
    gold[0] = ui3_rgb565(255, 206, 90);
    pale[0] = ui3_rgb565(255, 236, 120);
    stone[0] = ui3_rgb565(70, 24, 14), stone[1] = ui3_rgb565(250, 140, 50), stone[2] = ui3_rgb565(150, 70, 34);
    bowl[0] = ui3_rgb565(60, 36, 12), bowl[1] = brass, bowl[2] = ui3_rgb565(255, 230, 150);
    art(0, 32, tick, 6, 6, "#", gold);
    art(8, 32, star, 8, 8, "#", pale);
    art(16, 32, rock, 8, 8, "#o+", stone);
    pad_button_art(24, pad_a, ui3_rgb565(60, 170, 70));
    pad_button_art(32, pad_b, ui3_rgb565(200, 50, 50));
    pad_button_art(40, pad_x, ui3_rgb565(50, 110, 210));
    pad_button_art(48, pad_y, ui3_rgb565(220, 180, 40));
    art(0, 40, catcher, 16, 8, "#o+", bowl);
}

static const ui3_skin stone_and_brass = {
    .panel = { { &atlas, 0, 0, 16, 16 }, 4, 4, 4, 4 },
    .title = { { &atlas, 16, 0, 16, 16 }, 3, 3, 3, 3 },
    .widget = { { &atlas, 32, 0, 16, 16 }, 3, 3, 3, 3 },
    .widget_hot = { { &atlas, 48, 0, 16, 16 }, 3, 3, 3, 3 },
    .widget_held = { { &atlas, 0, 16, 16, 16 }, 3, 3, 3, 3 },
    .selected = { { &atlas, 16, 16, 16, 16 }, 3, 3, 3, 3 },
    .fill = { { &atlas, 32, 16, 16, 16 }, 3, 3, 3, 3 },
    .focus = { { &atlas, 48, 16, 16, 16 }, 3, 3, 3, 3 },
    .check = { &atlas, 0, 32, 6, 6 },
};
static const ui3_picture star_picture = { &atlas, 8, 32, 8, 8 }, rock_picture = { &atlas, 16, 32, 8, 8 };
static const ui3_picture a_picture = { &atlas, 24, 32, 8, 8 }, b_picture = { &atlas, 32, 32, 8, 8 };
static const ui3_picture catcher_picture = { &atlas, 0, 40, 16, 8 };

/* ------------------------------------------------------------------------------------------------------------ */
/* sounds: short WAV files made in memory, played by the UI's events                                           */
/* ------------------------------------------------------------------------------------------------------------ */

enum { SOUND_TICK, SOUND_CLICK, SOUND_BACK, SOUND_KNOCK, SOUND_STAR, SOUND_HIT, SOUND_LEVEL, SOUND_COUNT };
static const char *const sound_names[SOUND_COUNT] = { "tick", "click", "back", "knock", "star", "hit", "level" };
#define SOUND_RATE 22050
#define SOUND_MAX (SOUND_RATE / 4)
static uint8_t sound_bytes[SOUND_COUNT][44 + 2 * SOUND_MAX];
static float sound_volume = -1.0f; /* the volume the sounds were made with */
static int capturing;             /* --capture: no window, no sound */
static const char *last_sound = "none yet";

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, (uint16_t)v); put16(p + 2, (uint16_t)(v >> 16)); }

/* a tone gliding from f0 to f1 Hz with `noisy` of noise in it, fading out over `seconds` */
static void make_sound(int which, float seconds, float f0, float f1, float noisy, float volume)
{
    uint8_t *w = sound_bytes[which];
    int n = (int)(seconds * SOUND_RATE);
    if (n > SOUND_MAX) n = SOUND_MAX;
    memcpy(w, "RIFF", 4);
    put32(w + 4, (uint32_t)(36 + 2 * n));
    memcpy(w + 8, "WAVEfmt ", 8);
    put32(w + 16, 16);
    put16(w + 20, 1);                 /* PCM */
    put16(w + 22, 1);                 /* mono */
    put32(w + 24, SOUND_RATE);
    put32(w + 28, SOUND_RATE * 2);
    put16(w + 32, 2);
    put16(w + 34, 16);
    memcpy(w + 36, "data", 4);
    put32(w + 40, (uint32_t)(2 * n));
    uint32_t seed = 977u * (uint32_t)(which + 1);
    double phase = 0.0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / (float)n, f = f0 + (f1 - f0) * t;
        phase += 2.0 * 3.14159265358979 * f / SOUND_RATE;
        seed = seed * 1103515245u + 12345u;
        float noise = (float)(seed >> 16 & 0xFFFF) / 32768.0f - 1.0f;
        float tone = 0.75f * (float)sin(phase) + 0.25f * (float)sin(3.0 * phase);
        float envelope = (i < 60 ? (float)i / 60.0f : 1.0f) * expf(-5.0f * t);
        float s = (tone * (1.0f - noisy) + noise * noisy) * envelope * volume;
        put16(w + 44 + 2 * i, (uint16_t)(int16_t)(s * 26000.0f));
    }
}

static void make_sounds(float volume)
{
    make_sound(SOUND_TICK, 0.035f, 1900.0f, 1700.0f, 0.0f, volume * 0.5f);
    make_sound(SOUND_CLICK, 0.07f, 950.0f, 700.0f, 0.1f, volume);
    make_sound(SOUND_BACK, 0.13f, 720.0f, 340.0f, 0.05f, volume);
    make_sound(SOUND_KNOCK, 0.09f, 150.0f, 90.0f, 0.45f, volume);
    make_sound(SOUND_STAR, 0.16f, 1300.0f, 2300.0f, 0.0f, volume * 0.8f);
    make_sound(SOUND_HIT, 0.24f, 220.0f, 60.0f, 0.6f, volume);
    make_sound(SOUND_LEVEL, 0.25f, 600.0f, 1250.0f, 0.0f, volume);
    sound_volume = volume;
}

/* ------------------------------------------------------------------------------------------------------------ */
/* options, key bindings and words                                                                               */
/* ------------------------------------------------------------------------------------------------------------ */

static const int designs[2][2] = { { 320, 180 }, { 640, 360 } };
static const char *const design_names[2] = { "320 × 180", "640 × 360" };
static const char *const skin_names[2] = { "Colours", "Stone and brass" };
enum { LANGUAGES = 4 };
static const char *const language_names[LANGUAGES] = { "English", "Français", "Deutsch", "Español" };

static struct {
    int design, fullscreen, brightness, skin, animations, sounds, language, inside, bands;
    float volume;
} options = { 0, 0, 8, 1, 1, 1, 0, 0, 0, 0.6f };

static void play(int sound)
{
    last_sound = sound_names[sound];
    if (capturing || !options.sounds) return;
    if (sound_volume != options.volume) make_sounds(options.volume);
    PlaySoundA((LPCSTR)sound_bytes[sound], NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

enum { BIND_LEFT, BIND_RIGHT, BIND_DASH, BIND_PAUSE, BINDINGS };
static const char *const binding_labels[BINDINGS] = { "Move left", "Move right", "Dash", "Pause" };
static const int binding_defaults[BINDINGS] = { 'A', 'D', VK_SPACE, 'P' };
static int binding_key[BINDINGS] = { 'A', 'D', VK_SPACE, 'P' };

/* A key's name, in UTF-8: Windows' own (in the keyboard's language), or ours for the keys it names oddly. */
static const char *key_name(int vk)
{
    static char names[256][32];
    if (vk <= 0 || vk > 255) return "?";
    char *name = names[vk];
    if (name[0]) return name;
    const char *own = NULL;
    switch (vk) {
    case VK_SPACE: own = "Space"; break;
    case VK_LEFT: own = "Left"; break;
    case VK_RIGHT: own = "Right"; break;
    case VK_UP: own = "Up"; break;
    case VK_DOWN: own = "Down"; break;
    case VK_SHIFT: own = "Shift"; break;
    case VK_CONTROL: own = "Ctrl"; break;
    case VK_MENU: own = "Alt"; break;
    case VK_RETURN: own = "Enter"; break;
    case VK_TAB: own = "Tab"; break;
    case VK_BACK: own = "Backspace"; break;
    case VK_PRIOR: own = "Page Up"; break;
    case VK_NEXT: own = "Page Down"; break;
    }
    if (own) snprintf(name, sizeof names[0], "%s", own);
    else {
        wchar_t wide[32];
        UINT scan = MapVirtualKeyW((UINT)vk, MAPVK_VK_TO_VSC);
        if (!scan || GetKeyNameTextW((LONG)(scan << 16), wide, 32) <= 0 ||
            !WideCharToMultiByte(CP_UTF8, 0, wide, -1, name, (int)sizeof names[0], NULL, NULL))
            snprintf(name, sizeof names[0], "Key %d", vk);
    }
    return name;
}

/* The words of the main and pause menus. The buttons keep their IDs (ui3_next_id), so the focus stays where it
   was when the language changes. */
enum { W_NEW, W_SETTINGS, W_ABOUT, W_QUIT, W_NEW_INFO, W_SETTINGS_INFO, W_ABOUT_INFO, W_QUIT_INFO, W_RESUME,
       W_RESUME_INFO, W_MAIN_MENU, W_MAIN_MENU_INFO, W_QUIT_QUESTION, W_LEAVE_QUESTION, W_YES, W_NO, W_AGAIN,
       W_GAME_OVER, W_STARS, WORDS };
static const char *const words[LANGUAGES][WORDS] = {
    { "New game", "Settings", "About", "Quit", "Catch the stars, dodge the rocks.", "Picture, sound, controls.",
      "What this demo shows.", "Back to the desktop.", "Resume", "Back to the game.", "Main menu",
      "Leave this game.", "Quit the game?", "Leave this game?", "Yes", "No", "Try again", "Game over",
      "Stars caught: %d" },
    { "Nouvelle partie", "Paramètres", "À propos", "Quitter", "Attrapez les étoiles.", "Image, son, commandes.",
      "Ce que montre cette démo.", "Retour au bureau.", "Reprendre", "Retour au jeu.", "Menu principal",
      "Quitter cette partie.", "Quitter le jeu ?", "Quitter la partie ?", "Oui", "Non", "Rejouer",
      "Partie terminée", "Étoiles : %d" },
    { "Neues Spiel", "Einstellungen", "Über", "Beenden", "Fang die Sterne!", "Bild, Ton, Steuerung.",
      "Was diese Demo zeigt.", "Zurück zum Desktop.", "Weiter", "Zurück ins Spiel.", "Hauptmenü",
      "Dieses Spiel verlassen.", "Spiel beenden?", "Spiel verlassen?", "Ja", "Nein", "Noch einmal",
      "Spiel vorbei", "Sterne: %d" },
    { "Nueva partida", "Ajustes", "Acerca de", "Salir", "Atrapa las estrellas.", "Imagen, sonido, controles.",
      "Lo que muestra esta demo.", "Volver al escritorio.", "Continuar", "Volver al juego.", "Menú principal",
      "Dejar esta partida.", "¿Salir del juego?", "¿Dejar la partida?", "Sí", "No", "Otra vez",
      "Fin de la partida", "Estrellas: %d" },
};

static const char *word(int w) { return words[options.language][w]; }

static int design_w(void) { return designs[options.design][0]; }
static int design_h(void) { return designs[options.design][1]; }

/* ------------------------------------------------------------------------------------------------------------ */
/* the UI, its buffer and the game                                                                               */
/* ------------------------------------------------------------------------------------------------------------ */

static uint16_t *pixels;
static int width, height;
static ui3_fb fb;
static ui3 ui;
static ui3_command commands[2048];
static char command_text[16384];
static ui3_slot slots[64];
static ui3 inside_ui;                    /* F1: a second UI, for the inside panel */
static ui3_command inside_commands[256];
static char inside_text[4096];
static int applied_design = -1;
static int quit_requested, pad_last;
static float clock_seconds;

/* What the platform hands a frame: the UI's input, and the game's own controls. */
typedef struct {
    ui3_input ui;          /* the pointer, the wheel, the actions pressed and held */
    int left, right, dash; /* the game's controls, held */
    int pause;             /* the pause key or Start, pressed this frame */
    int key;               /* the first key that went down this frame (a virtual-key code), for the bindings */
} frame_input;

enum { MAIN = 1, SETTINGS, ABOUT, PAUSE };

enum { DROPS = 24, CATCHER_ABOVE = 44 }; /* the catcher's top: this far above the design's bottom */
static struct {
    int playing, paused, over;
    float x, health, dash, spawn;
    int stars, level, level_stars;
    struct { float x, y, speed; int rock; } drop[DROPS];
    int drops;
    uint32_t seed;
} game;

static float game_random(void)
{
    game.seed = game.seed * 1664525u + 1013904223u;
    return (float)(game.seed >> 8) / 16777216.0f;
}

static void leave_screens(void)
{
    while (ui3_screen(&ui)) ui3_screen_pop(&ui);
    ui3_modal_close(&ui);
}

static void start_game(void)
{
    memset(&game, 0, sizeof game);
    game.playing = 1;
    game.x = (float)design_w() / 2.0f;
    game.health = game.dash = 1.0f;
    game.level = 1;
    game.seed = 2026;
    game.spawn = 0.5f;
    leave_screens();
    ui3_notify(&ui, "Level 1: catch the stars");
}

static void leave_game(void)
{
    game.playing = game.paused = game.over = 0;
    leave_screens();
    ui3_screen_push(&ui, MAIN);
}

static void pause_game(void)
{
    game.paused = 1;
    ui3_screen_push(&ui, PAUSE);
}

static void resume_game(void)
{
    game.paused = 0;
    leave_screens();
}

static void game_over(void)
{
    char name[64];
    game.over = 1;
    snprintf(name, sizeof name, "%s##over", word(W_GAME_OVER));
    ui3_modal_open(&ui, name);
}

static void hurt(float amount)
{
    game.health -= amount;
    play(SOUND_HIT);
    if (game.health <= 0.001f) {
        game.health = 0.0f;
        game_over();
    }
}

static void update_game(const frame_input *in, float dt)
{
    float w = (float)design_w(), h = (float)design_h(), catcher_y = h - CATCHER_ABOVE;
    int moving = in->left != in->right, dashing = in->dash && moving && game.dash > 0.02f;
    float speed = 110.0f * (dashing ? 2.2f : 1.0f);
    game.dash = clampf(game.dash + (dashing ? -0.9f : 0.3f) * dt, 0.0f, 1.0f);
    game.x = clampf(game.x + (float)(in->right - in->left) * speed * dt, 10.0f, w - 10.0f);

    game.spawn -= dt;
    if (game.spawn <= 0.0f && game.drops < DROPS) {
        float rock_chance = 0.22f + 0.04f * (float)game.level;
        game.drop[game.drops].x = 8.0f + game_random() * (w - 16.0f);
        game.drop[game.drops].y = -8.0f;
        game.drop[game.drops].speed = 38.0f + 7.0f * (float)game.level + game_random() * 24.0f;
        game.drop[game.drops].rock = game_random() < rock_chance;
        game.drops++;
        game.spawn = clampf(0.62f - 0.05f * (float)game.level, 0.22f, 1.0f);
    }
    for (int i = 0; i < game.drops;) {
        game.drop[i].y += game.drop[i].speed * dt;
        int caught = game.drop[i].y + 8.0f >= catcher_y && game.drop[i].y <= catcher_y + 4.0f &&
                     fabsf(game.drop[i].x - game.x) < 11.0f;
        if (caught || game.drop[i].y > h) {
            if (caught && game.drop[i].rock) hurt(0.25f);
            else if (caught) {
                game.stars++;
                play(SOUND_STAR);
                if (++game.level_stars == 12) {
                    game.level++;
                    game.level_stars = 0;
                    ui3_notify(&ui, "Level %d: faster", game.level);
                    play(SOUND_LEVEL);
                } else if (game.stars % 5 == 0) ui3_notify(&ui, "%d stars!", game.stars);
            }
            game.drop[i] = game.drop[--game.drops];
            if (game.over) return;
        } else i++;
    }
}

/* ------------------------------------------------------------------------------------------------------------ */
/* the backdrop: a dusk sky over two hills, drawn in design pixels                                               */
/* ------------------------------------------------------------------------------------------------------------ */

static uint32_t hash2(int x, int y)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static int far_hill[4096], near_hill[4096];

static void draw_backdrop(float t)
{
    int u = ui.unit > 0 ? ui.unit : 1, dw = design_w(), dh = design_h();
    int first_x = floor_div(-ui.origin_x, u), first_y = floor_div(-ui.origin_y, u);
    int columns = (width + u - 1) / u + 2, rows = (height + u - 1) / u + 2;
    if (columns > 4096) columns = 4096;
    float pan = t * 5.0f, k = (float)(dh / 180);
    for (int c = 0; c < columns; c++) {
        float x = (float)(first_x + c) / k;
        far_hill[c] = (int)(((float)180 * 0.60f + 9.0f * sinf((x + pan * 0.4f) * 0.045f) +
                             4.0f * sinf((x + pan * 0.4f) * 0.13f)) * k);
        near_hill[c] = (int)(((float)180 * 0.80f + 6.0f * sinf((x + pan) * 0.06f + 1.0f) +
                              3.0f * sinf((x + pan) * 0.17f)) * k);
    }
    int light = 40 + 7 * options.brightness; /* percent */
    float moon_x = (float)dw * 0.8f, moon_y = (float)dh * 0.2f, moon_r = 8.0f * k;
    for (int r = 0; r < rows; r++) {
        int dy = first_y + r, y0 = ui.origin_y + dy * u, y1 = y0 + u;
        if (y0 < 0) y0 = 0;
        if (y1 > height) y1 = height;
        if (y0 >= y1) continue;
        float s = clampf((float)dy / ((float)dh * 0.8f), 0.0f, 1.0f);
        s = s * s;
        int sky_r = 22 + (int)(196.0f * s), sky_g = 18 + (int)(96.0f * s), sky_b = 56 + (int)(44.0f * s);
        for (int c = 0; c < columns; c++) {
            int dx = first_x + c, x0 = ui.origin_x + dx * u, x1 = x0 + u;
            if (x0 < 0) x0 = 0;
            if (x1 > width) x1 = width;
            if (x0 >= x1) continue;
            int red, green, blue;
            if (dy >= near_hill[c]) red = 18, green = 28 + (dy - near_hill[c]) / 6, blue = 34;
            else if (dy >= far_hill[c]) red = 52, green = 46, blue = 86;
            else {
                float mx = (float)dx - moon_x, my = (float)dy - moon_y, d = sqrtf(mx * mx + my * my);
                red = sky_r, green = sky_g, blue = sky_b;
                uint32_t h = hash2(dx, dy);
                if (d < moon_r) red = 240, green = 236, blue = 212;
                else if (d < moon_r * 1.6f) red += 30, green += 26, blue += 20;
                else if (s < 0.35f && h % 53 == 0) {
                    int twinkle = 150 + (int)(90.0f * sinf(t * 2.5f + (float)(h >> 8 & 63)));
                    red = green = blue = twinkle;
                }
            }
            uint16_t colour = ui3_rgb565(clamp255(red * light / 100), clamp255(green * light / 100),
                                         clamp255(blue * light / 100));
            for (int y = y0; y < y1; y++) {
                uint16_t *row = pixels + (size_t)y * (size_t)width;
                for (int x = x0; x < x1; x++) row[x] = colour;
            }
        }
    }
}

/* ------------------------------------------------------------------------------------------------------------ */
/* the menus and the HUD                                                                                         */
/* ------------------------------------------------------------------------------------------------------------ */

static int settings_tab;
static struct {
    int commands, dropped;
    uint32_t text;
    double ui_ms, draw_ms;
    char events[96];
    float events_age;
} inside;

static void centred_panel(const char *title, int panel_width, int y)
{
    ui3_panel_begin(&ui, title, (design_w() - panel_width) / 2, y, panel_width, 0);
}

static void modal_name(char *out, size_t size, int title, const char *key)
{
    snprintf(out, size, "%s##%s", word(title), key);
}

static void open_modal(int title, const char *key)
{
    char name[64];
    modal_name(name, sizeof name, title, key);
    ui3_modal_open(&ui, name);
}

/* a button whose label follows the language and whose ID does not */
static int menu_button(const char *key, int label, int info)
{
    ui3_describe(&ui, word(info));
    ui3_next_id(&ui, key);
    return ui3_button(&ui, word(label));
}

static void main_menu(void)
{
    centred_panel("Star Catcher", 130, design_h() / 2 - 56);
    ui3_default_focus(&ui);
    if (menu_button("new", W_NEW, W_NEW_INFO)) start_game();
    if (menu_button("settings", W_SETTINGS, W_SETTINGS_INFO)) ui3_screen_push(&ui, SETTINGS);
    if (menu_button("about", W_ABOUT, W_ABOUT_INFO)) ui3_screen_push(&ui, ABOUT);
    if (menu_button("quit", W_QUIT, W_QUIT_INFO)) open_modal(W_QUIT, "quit");
    ui3_panel_end(&ui);
}

static void pause_menu(void)
{
    centred_panel("Star Catcher##pause", 130, design_h() / 2 - 56);
    if (menu_button("resume", W_RESUME, W_RESUME_INFO)) resume_game();
    if (menu_button("settings", W_SETTINGS, W_SETTINGS_INFO)) ui3_screen_push(&ui, SETTINGS);
    if (menu_button("main", W_MAIN_MENU, W_MAIN_MENU_INFO)) open_modal(W_MAIN_MENU, "leave");
    if (menu_button("quit", W_QUIT, W_QUIT_INFO)) open_modal(W_QUIT, "quit");
    ui3_panel_end(&ui);
}

static void settings_screen(const frame_input *in)
{
    static const char *const tabs[4] = { "Picture", "Sound", "Controls", "Language" };
    centred_panel("Settings", 230, 10);
    ui3_tabs(&ui, tabs, 4, &settings_tab);
    if (settings_tab == 0) {
        ui3_describe(&ui, "The design, as large as the window lets it be.");
        ui3_choice(&ui, "UI size", design_names, 2, &options.design);
        ui3_describe(&ui, "How bright the sky is.");
        ui3_slider_int(&ui, "Brightness", &options.brightness, 0, 10);
        ui3_describe(&ui, "The colours, or pictures from a texture.");
        ui3_choice(&ui, "Skin", skin_names, 2, &options.skin);
        ui3_row(&ui, 2, NULL);
        ui3_describe(&ui, "The whole screen, or a window (F11).");
        ui3_checkbox(&ui, "Full screen", &options.fullscreen);
        ui3_describe(&ui, "Fades, flashes and screens sliding in.");
        ui3_checkbox(&ui, "Animations", &options.animations);
    } else if (settings_tab == 1) {
        ui3_describe(&ui, "Played from what the UI reports each frame.");
        ui3_checkbox(&ui, "Menu sounds", &options.sounds);
        ui3_describe(&ui, "How loud they are.");
        ui3_slider(&ui, "Volume", &options.volume, 0.0f, 1.0f);
        ui3_label(&ui, "The last one: %s", last_sound);
    } else if (settings_tab == 2) {
        ui3_list_begin(&ui, "bindings", 64);
        for (int i = 0; i < BINDINGS; i++) {
            ui3_push_id(&ui, i);
            ui3_describe(&ui, "Choose it, then press a key; Esc keeps it.");
            if (ui3_binding(&ui, binding_labels[i], key_name(binding_key[i])) && in->key) {
                binding_key[i] = in->key; /* the first key pressed since it began to wait */
                ui3_binding_done(&ui);
            }
            ui3_pop_id(&ui);
        }
        ui3_label(&ui, "On a pad: the stick, A to dash, Start.");
        ui3_describe(&ui, "A, D, Space and P again.");
        if (ui3_button(&ui, "Default keys")) memcpy(binding_key, binding_defaults, sizeof binding_key);
        ui3_list_end(&ui);
    } else {
        ui3_describe(&ui, "Of the main and pause menus.");
        ui3_choice(&ui, "Language", language_names, LANGUAGES, &options.language);
        ui3_label(&ui, "%s, %s,", word(W_NEW), word(W_SETTINGS));
        ui3_label(&ui, "%s, %s", word(W_ABOUT), word(W_QUIT));
    }
    ui3_separator(&ui);
    ui3_describe(&ui, "Back to where you came from.");
    if (ui3_button(&ui, "Back")) ui3_screen_pop(&ui);
    ui3_panel_end(&ui);
}

static void about_screen(void)
{
    centred_panel("About", 236, 12);
    ui3_label(&ui, "Every panel, word and picture here is");
    ui3_label(&ui, "UI3DSR's, drawn into a plain RGB565");
    ui3_label(&ui, "buffer with no renderer at all.");
    ui3_separator(&ui);
    ui3_label(&ui, "The mouse, the keys and a pad work at once.");
    ui3_label(&ui, "The sounds come from the UI's events.");
    ui3_label(&ui, "F1: what each frame cost. F11: full screen.");
    ui3_separator(&ui);
    ui3_describe(&ui, "Back to the main menu.");
    if (ui3_button(&ui, "Back")) ui3_screen_pop(&ui);
    ui3_panel_end(&ui);
}

static void modals(void)
{
    char name[64];
    modal_name(name, sizeof name, W_QUIT, "quit");
    if (ui3_modal_begin(&ui, name, 140)) {
        ui3_label(&ui, "%s", word(W_QUIT_QUESTION));
        ui3_row(&ui, 2, NULL);
        ui3_next_id(&ui, "yes");
        if (ui3_button(&ui, word(W_YES))) quit_requested = 1;
        ui3_default_focus(&ui); /* it opens on No */
        ui3_next_id(&ui, "no");
        if (ui3_button(&ui, word(W_NO))) ui3_modal_close(&ui);
        ui3_modal_end(&ui);
    }
    modal_name(name, sizeof name, W_MAIN_MENU, "leave");
    if (ui3_modal_begin(&ui, name, 140)) {
        ui3_label(&ui, "%s", word(W_LEAVE_QUESTION));
        ui3_row(&ui, 2, NULL);
        ui3_next_id(&ui, "yes");
        if (ui3_button(&ui, word(W_YES))) leave_game();
        ui3_default_focus(&ui);
        ui3_next_id(&ui, "no");
        if (ui3_button(&ui, word(W_NO))) ui3_modal_close(&ui);
        ui3_modal_end(&ui);
    }
    modal_name(name, sizeof name, W_GAME_OVER, "over");
    if (ui3_modal_begin(&ui, name, 140)) {
        ui3_label(&ui, word(W_STARS), game.stars);
        ui3_row(&ui, 2, NULL);
        ui3_next_id(&ui, "again");
        if (ui3_button(&ui, word(W_AGAIN))) start_game();
        ui3_next_id(&ui, "main");
        if (ui3_button(&ui, word(W_MAIN_MENU))) leave_game();
        ui3_modal_end(&ui);
    }
}

static ui3_hint hint(const ui3_picture *icon, const char *key, const char *text)
{
    ui3_hint h;
    h.icon = icon;
    h.key = key;
    h.text = text;
    return h;
}

static void draw_hints(int in_play)
{
    static char move_keys[72];
    ui3_hint h[3];
    int n = 0;
    if (in_play) {
        snprintf(move_keys, sizeof move_keys, "%s %s", key_name(binding_key[BIND_LEFT]),
                 key_name(binding_key[BIND_RIGHT]));
        h[n++] = hint(NULL, pad_last ? "Stick" : move_keys, "Move");
        h[n++] = pad_last ? hint(&a_picture, NULL, "Dash") : hint(NULL, key_name(binding_key[BIND_DASH]), "Dash");
        h[n++] = hint(NULL, pad_last ? "Start" : key_name(binding_key[BIND_PAUSE]), "Pause");
        ui3_hints(&ui, h, n, UI3_BOTTOM_CENTER, 0, 0);
        return;
    }
    if (ui3_screen(&ui) == 0) return;
    h[n++] = pad_last ? hint(&a_picture, NULL, "Choose") : hint(NULL, "Enter", "Choose");
    if (ui3_screen(&ui) != MAIN) h[n++] = pad_last ? hint(&b_picture, NULL, "Back") : hint(NULL, "Esc", "Back");
    if (ui3_screen(&ui) == SETTINGS) h[n++] = hint(NULL, pad_last ? "LB RB" : "PgUp PgDn", "Tabs");
    ui3_hints(&ui, h, n, UI3_BOTTOM_RIGHT, 0, 0);
}

static void draw_game(void)
{
    for (int i = 0; i < game.drops; i++)
        ui3_draw_picture(&ui, game.drop[i].rock ? &rock_picture : &star_picture, (int)game.drop[i].x - 4,
                         (int)game.drop[i].y, 0, 0, 0xFFFF);
    ui3_draw_picture(&ui, &catcher_picture, (int)game.x - 8, design_h() - CATCHER_ABOVE, 0, 0, 0xFFFF);
    int x, y;
    ui3_anchor(&ui, UI3_TOP_LEFT, 0, 0, 0, 0, &x, &y);
    ui3_bar(&ui, "health", x, y, 80, 7, game.health, ui3_rgb565(220, 50, 50)); /* the damage just taken: a trail */
    ui3_bar(&ui, NULL, x, y + 10, 50, 4, game.dash, ui3_rgb565(80, 170, 240));
    ui3_anchor(&ui, UI3_TOP_RIGHT, 0, 0, 0, 0, &x, &y);
    ui3_counter(&ui, &star_picture, x, y, UI3_RIGHT, "× %d", game.stars);
    ui3_counter(&ui, NULL, x, y + 12, UI3_RIGHT, "Level %d", game.level);
    ui3_notices(&ui, UI3_TOP_CENTER, 0, 0, 150);
}

/* The inside panel is a second UI of its own, in the buffer's pixels rather than the design's, so that it stays
   small and out of the menus' way. It hears the mouse, not the keys or the pad. */
static void inside_frame(const ui3_input *input)
{
    ui3_input mouse = *input;
    mouse.pressed = mouse.held = 0;
    int k = height / 540 > 1 ? height / 540 : 1, x, y;
    inside_ui.scale = k; /* a font pixel: 1 up to 1079 rows, 2 from 1080, 4 from 2160 */
    ui3_begin(&inside_ui, &mouse);
    if (options.inside) {
        ui3_anchor(&inside_ui, UI3_BOTTOM_LEFT, 0, 96 * k, 0, 0, &x, &y);
        ui3_panel_begin(&inside_ui, "Inside", x, y, 172 * k, 0);
        ui3_label(&inside_ui, "%d × %d, a design pixel %d × %d", width, height, ui.unit, ui.unit);
        ui3_label(&inside_ui, "%d commands, %u bytes of text", inside.commands, inside.text);
        if (inside.dropped) ui3_label(&inside_ui, "%d commands did not fit", inside.dropped);
        ui3_label(&inside_ui, "UI %.3f ms, drawing %.2f ms", inside.ui_ms, inside.draw_ms);
        ui3_label(&inside_ui, "Events: %s", inside.events_age > 0.0f ? inside.events : "");
        ui3_checkbox(&inside_ui, "Draw in 4 bands", &options.bands);
        ui3_panel_end(&inside_ui);
    }
    ui3_end(&inside_ui);
}

/* ------------------------------------------------------------------------------------------------------------ */
/* a frame                                                                                                       */
/* ------------------------------------------------------------------------------------------------------------ */

static double now_seconds(void)
{
    static LARGE_INTEGER frequency;
    LARGE_INTEGER counter;
    if (!frequency.QuadPart) QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&counter);
    return (double)counter.QuadPart / (double)frequency.QuadPart;
}

/* A new buffer size: the framebuffer and the UI follow it. */
static int resize(int w, int h)
{
    if (w < 1 || h < 1) return 0;
    if (w == width && h == height && pixels) return 1;
    uint16_t *p = (uint16_t *)realloc(pixels, (size_t)w * (size_t)h * sizeof *p);
    if (!p) return 0;
    pixels = p;
    width = w;
    height = h;
    ui3_fb_init(&fb, pixels, w, h);
    ui.width = inside_ui.width = w; /* the UIs keep the size they were given: tell them the new one */
    ui.height = inside_ui.height = h;
    applied_design = -1;
    return 1;
}

static void setup_ui(int w, int h)
{
    resize(w, h);
    ui3_init_fb(&ui, &fb, 1);
    ui3_slots(&ui, slots, 64);                                  /* room for every panel and list */
    ui3_record(&ui, commands, 2048, command_text, sizeof command_text); /* drawn after the backdrop */
    ui.style.title_font = &ui3_font_large;
    ui3_screen_push(&ui, MAIN);
    ui3_init_fb(&inside_ui, &fb, 1);
    ui3_record(&inside_ui, inside_commands, 256, inside_text, sizeof inside_text);
}

static void apply_options(void)
{
    if (applied_design != options.design) {
        ui3_virtual(&ui, design_w(), design_h());
        applied_design = options.design;
    }
    ui.style.skin = options.skin ? &stone_and_brass : NULL;
    ui.style.title_text = options.skin ? ui3_rgb565(44, 28, 10) : ui3_rgb565(255, 255, 255);
    ui.style.animations = options.animations;
}

static void render_ui(void)
{
    if (!options.bands) {
        ui3_fb_render(&fb, &ui);
        ui3_fb_render(&fb, &inside_ui);
        return;
    }
    /* four bands of rows, each from the same blend phase: on four threads in a game, here one after the other */
    uint32_t phase = fb.blend_phase;
    for (int i = 0; i < 4; i++) {
        ui3_fb band = fb;
        band.blend_phase = phase;
        ui3_fb_set_band(&band, height * i / 4, height * (i + 1) / 4);
        ui3_fb_render(&band, &ui);
        ui3_fb_render(&band, &inside_ui);
        if (i == 3) fb.blend_phase = band.blend_phase;
    }
}

static void note_events(float dt)
{
    static const char *const names[6] = { "focus", "hover", "press", "change", "back", "blocked" };
    inside.events_age -= dt;
    if (!ui.event_count) return;
    inside.events[0] = '\0';
    for (int i = 0; i < ui.event_count && i < 6; i++) {
        size_t used = strlen(inside.events);
        snprintf(inside.events + used, sizeof inside.events - used, "%s%s", i ? ", " : "", names[ui.events[i].type]);
    }
    inside.events_age = 1.5f;
    /* the menu's sound: the weightiest of what happened in the frame */
    if (ui3_event_count(&ui, UI3_EVENT_BACK)) play(SOUND_BACK);
    else if (ui3_event_count(&ui, UI3_EVENT_BLOCKED)) play(SOUND_KNOCK);
    else if (ui3_event_count(&ui, UI3_EVENT_PRESS) || ui3_event_count(&ui, UI3_EVENT_CHANGE)) play(SOUND_CLICK);
    else if (ui3_event_count(&ui, UI3_EVENT_FOCUS) || ui3_event_count(&ui, UI3_EVENT_HOVER)) play(SOUND_TICK);
}

static void frame(const frame_input *in, float dt)
{
    apply_options();
    clock_seconds += dt;
    ui3_input input = in->ui;
    input.dt = dt;
    int in_play = game.playing && !game.paused && !game.over;
    if (in_play) {
        if (in->pause || (in->ui.pressed & UI3_NAV_CANCEL)) pause_game();
        else update_game(in, dt);
        /* in play the UI is only the HUD: the keys and the mouse are the game's */
        input.pressed = input.held = 0;
        input.pointer_x = input.pointer_y = -1;
        input.pointer_down = input.scroll = 0;
    } else if (game.playing && game.paused && ui3_screen(&ui) == PAUSE && !ui.modal &&
               (in->pause || (in->ui.pressed & UI3_NAV_CANCEL))) {
        resume_game();
        input.pressed = 0;
    }
    in_play = game.playing && !game.paused && !game.over;

    double begin = now_seconds();
    ui3_begin(&ui, &input);
    if (game.playing) draw_game();
    switch (ui3_screen(&ui)) {
    case MAIN: main_menu(); break;
    case SETTINGS: settings_screen(in); break;
    case ABOUT: about_screen(); break;
    case PAUSE: pause_menu(); break;
    }
    modals();
    if (ui3_screen(&ui)) {
        ui3_text_style line;
        memset(&line, 0, sizeof line);
        line.color = ui3_rgb565(232, 226, 200);
        line.edge = UI3_SHADOW;
        line.align = UI3_CENTER;
        int x, y;
        ui3_anchor(&ui, UI3_BOTTOM_CENTER, 0, 24, 0, 0, &x, &y);
        ui3_print(&ui, x, y, &line, "%s", ui3_description(&ui));
    }
    draw_hints(in_play);
    ui3_end(&ui);
    double built = now_seconds();
    inside_frame(&input);

    draw_backdrop(clock_seconds);
    render_ui();
    double drawn = now_seconds();

    inside.commands = ui.command_count;
    inside.text = ui.text_count;
    inside.dropped = ui.dropped_commands;
    inside.ui_ms = inside.ui_ms * 0.9 + (built - begin) * 100.0;
    inside.draw_ms = inside.draw_ms * 0.9 + (drawn - built) * 100.0;
    note_events(dt);
    if (game.over && !ui.modal) leave_game(); /* CANCEL closed the game-over window: back to the menu */
    if (!game.playing && !ui3_screen(&ui)) ui3_screen_push(&ui, MAIN);
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Win32: the window, the keyboard, the mouse and the pad                                                        */
/* ------------------------------------------------------------------------------------------------------------ */

static HWND window;
static int running = 1, is_fullscreen;
static WINDOWPLACEMENT windowed_placement;
static int key_held[256], first_key, pause_pressed, screenshot_requested;
static uint32_t keys_pressed;
static int mouse_x = -1, mouse_y = -1, mouse_down, wheel;
static int pending_width, pending_height;
static char exe_folder[MAX_PATH];

typedef DWORD(WINAPI *xinput_get_state_fn)(DWORD, XINPUT_STATE *);
static xinput_get_state_fn xinput_get_state;
static int pad_index = -1, pad_search;
static uint32_t pad_before;
static WORD pad_buttons_before;

static void load_xinput(void)
{
    static const char *const names[3] = { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" };
    for (int i = 0; i < 3 && !xinput_get_state; i++) {
        HMODULE module = LoadLibraryA(names[i]);
        if (module) xinput_get_state = (xinput_get_state_fn)GetProcAddress(module, "XInputGetState");
    }
}

/* The keys bound to the UI's actions: arrows, Enter or Space, Esc or Backspace, Page Up / Down and Tab. */
static uint32_t key_action(int vk)
{
    switch (vk) {
    case VK_UP: return UI3_NAV_UP;
    case VK_DOWN: return UI3_NAV_DOWN;
    case VK_LEFT: return UI3_NAV_LEFT;
    case VK_RIGHT: return UI3_NAV_RIGHT;
    case VK_RETURN: case VK_SPACE: return UI3_NAV_CONFIRM;
    case VK_ESCAPE: case VK_BACK: return UI3_NAV_CANCEL;
    case VK_PRIOR: return UI3_NAV_TAB_PREV;
    case VK_NEXT: return UI3_NAV_TAB_NEXT;
    case VK_TAB: return key_held[VK_SHIFT] ? UI3_NAV_TAB_PREV : UI3_NAV_TAB_NEXT;
    default: return 0;
    }
}

/* The pad's actions: the stick or the d-pad, A, B and the shoulders. */
static uint32_t pad_actions(const XINPUT_GAMEPAD *p)
{
    uint32_t a = 0;
    if ((p->wButtons & XINPUT_GAMEPAD_DPAD_UP) || p->sThumbLY > 16000) a |= UI3_NAV_UP;
    if ((p->wButtons & XINPUT_GAMEPAD_DPAD_DOWN) || p->sThumbLY < -16000) a |= UI3_NAV_DOWN;
    if ((p->wButtons & XINPUT_GAMEPAD_DPAD_LEFT) || p->sThumbLX < -16000) a |= UI3_NAV_LEFT;
    if ((p->wButtons & XINPUT_GAMEPAD_DPAD_RIGHT) || p->sThumbLX > 16000) a |= UI3_NAV_RIGHT;
    if (p->wButtons & XINPUT_GAMEPAD_A) a |= UI3_NAV_CONFIRM;
    if (p->wButtons & XINPUT_GAMEPAD_B) a |= UI3_NAV_CANCEL;
    if (p->wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) a |= UI3_NAV_TAB_PREV;
    if (p->wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) a |= UI3_NAV_TAB_NEXT;
    return a;
}

static frame_input gather_input(void)
{
    frame_input in;
    memset(&in, 0, sizeof in);
    in.ui.pointer_x = mouse_x;
    in.ui.pointer_y = mouse_y;
    in.ui.pointer_down = mouse_down;
    in.ui.scroll = wheel;
    wheel = 0;
    static const int nav_keys[9] = { VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN, VK_SPACE, VK_ESCAPE, VK_BACK, 0 };
    for (int i = 0; nav_keys[i]; i++)
        if (key_held[nav_keys[i]]) in.ui.held |= key_action(nav_keys[i]);
    in.ui.pressed = keys_pressed;
    keys_pressed = 0;
    in.left = key_held[binding_key[BIND_LEFT]] || key_held[VK_LEFT];
    in.right = key_held[binding_key[BIND_RIGHT]] || key_held[VK_RIGHT];
    in.dash = key_held[binding_key[BIND_DASH]];
    in.pause = pause_pressed;
    pause_pressed = 0;
    in.key = first_key;
    first_key = 0;

    /* the pad: the first one connected; empty slots are slow to ask, so they are looked at twice a second */
    if (xinput_get_state && (pad_index >= 0 || --pad_search <= 0)) {
        XINPUT_STATE state;
        int found = -1;
        for (int i = pad_index >= 0 ? pad_index : 0; i < 4 && found < 0; i++) {
            memset(&state, 0, sizeof state);
            if (xinput_get_state((DWORD)i, &state) == ERROR_SUCCESS) found = i;
            if (pad_index >= 0) break;
        }
        pad_index = found;
        pad_search = 30;
        if (found >= 0) {
            uint32_t actions = pad_actions(&state.Gamepad);
            WORD buttons = state.Gamepad.wButtons;
            in.ui.held |= actions;
            in.ui.pressed |= actions & ~pad_before;
            in.left |= (actions & UI3_NAV_LEFT) != 0;
            in.right |= (actions & UI3_NAV_RIGHT) != 0;
            in.dash |= (buttons & (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_X)) != 0;
            in.pause |= (buttons & ~pad_buttons_before & XINPUT_GAMEPAD_START) != 0;
            if ((actions & ~pad_before) || (buttons & ~pad_buttons_before)) pad_last = 1;
            pad_before = actions;
            pad_buttons_before = buttons;
        } else pad_before = 0, pad_buttons_before = 0;
    }
    return in;
}

static void present(HDC dc)
{
    struct { BITMAPINFOHEADER header; DWORD masks[3]; } info;
    memset(&info, 0, sizeof info);
    info.header.biSize = sizeof info.header;
    info.header.biWidth = width;
    info.header.biHeight = -height; /* top-down rows, like the buffer */
    info.header.biPlanes = 1;
    info.header.biBitCount = 16;
    info.header.biCompression = BI_BITFIELDS;
    info.masks[0] = 0xF800;
    info.masks[1] = 0x07E0;
    info.masks[2] = 0x001F; /* RGB565 as it is */
    StretchDIBits(dc, 0, 0, width, height, 0, 0, width, height, pixels, (BITMAPINFO *)&info, DIB_RGB_COLORS, SRCCOPY);
}

/* Borderless full screen on the window's monitor, and back to the window as it was. */
static void set_fullscreen(int on)
{
    if (!window || on == is_fullscreen) return;
    LONG style = GetWindowLongA(window, GWL_STYLE);
    if (on) {
        MONITORINFO monitor;
        memset(&monitor, 0, sizeof monitor);
        monitor.cbSize = sizeof monitor;
        windowed_placement.length = sizeof windowed_placement;
        if (!GetWindowPlacement(window, &windowed_placement) ||
            !GetMonitorInfoA(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &monitor))
            return;
        SetWindowLongA(window, GWL_STYLE, style & ~(LONG)WS_OVERLAPPEDWINDOW);
        SetWindowPos(window, HWND_TOP, monitor.rcMonitor.left, monitor.rcMonitor.top,
                     monitor.rcMonitor.right - monitor.rcMonitor.left, monitor.rcMonitor.bottom - monitor.rcMonitor.top,
                     SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        SetWindowLongA(window, GWL_STYLE, style | (LONG)WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(window, &windowed_placement);
        SetWindowPos(window, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER |
                     SWP_FRAMECHANGED);
    }
    is_fullscreen = on;
}

static void take_screenshot(void)
{
    char path[MAX_PATH + 64];
    SYSTEMTIME now;
    GetLocalTime(&now);
    snprintf(path, sizeof path, "%s\\ui3dsr_%04d%02d%02d_%02d%02d%02d.bmp", exe_folder, now.wYear, now.wMonth, now.wDay,
             now.wHour, now.wMinute, now.wSecond);
    save_bmp_565(path, pixels, width, height);
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp)
{
    switch (message) {
    case WM_CLOSE: running = 0; return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        if (pixels) present(dc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_SIZE:
        pending_width = LOWORD(lp);
        pending_height = HIWORD(lp);
        return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN: {
        int vk = (int)wp, repeat = (int)((lp >> 30) & 1);
        if (vk < 256) key_held[vk] = 1;
        if (repeat) break; /* the UI repeats held directions itself */
        pad_last = 0;
        if (message == WM_KEYDOWN) keys_pressed |= key_action(vk); /* not Alt+Enter */
        if (!first_key && vk < 256) first_key = vk;
        if (vk == binding_key[BIND_PAUSE]) pause_pressed = 1;
        if (vk == VK_F1) options.inside = !options.inside;
        if (vk == VK_F11 || (vk == VK_RETURN && message == WM_SYSKEYDOWN)) options.fullscreen = !options.fullscreen;
        if (vk == VK_F12) screenshot_requested = 1;
        if (message == WM_SYSKEYDOWN && vk != VK_F4) return 0;
        break;
    }
    case WM_KEYUP: case WM_SYSKEYUP:
        if (wp < 256) key_held[wp] = 0;
        break;
    case WM_KILLFOCUS:
        memset(key_held, 0, sizeof key_held);
        mouse_down = 0;
        break;
    case WM_MOUSEMOVE: {
        int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
        if (x != mouse_x || y != mouse_y) pad_last = 0;
        mouse_x = x;
        mouse_y = y;
        return 0;
    }
    case WM_LBUTTONDOWN: SetCapture(hwnd); mouse_down = 1; pad_last = 0; return 0;
    case WM_LBUTTONUP: ReleaseCapture(); mouse_down = 0; return 0;
    case WM_MOUSEWHEEL: wheel -= GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA; return 0; /* down: on through a list */
    }
    return DefWindowProcA(hwnd, message, wp, lp);
}

/* ------------------------------------------------------------------------------------------------------------ */
/* vsync: one frame per display refresh                                                                         */
/* ------------------------------------------------------------------------------------------------------------ */

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

static HANDLE frame_timer;
static double next_frame;

/* Waits for the next composition of the desktop, which runs in step with the display; where DWM does not run, a
   timer keeps the frames to the display's refresh rate instead. */
static void wait_for_display(void)
{
    if (SUCCEEDED(DwmFlush())) return;
    if (!frame_timer) {
        frame_timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        if (!frame_timer) frame_timer = CreateWaitableTimerW(NULL, TRUE, NULL);
        if (!frame_timer) return;
    }
    HDC dc = GetDC(window);
    int hz = GetDeviceCaps(dc, VREFRESH);
    ReleaseDC(window, dc);
    double period = 1.0 / (hz > 1 ? hz : 60), now = now_seconds();
    next_frame = next_frame + period > now ? next_frame + period : now + period;
    LARGE_INTEGER due;
    due.QuadPart = -(LONGLONG)((next_frame - now) * 1e7);
    if (SetWaitableTimer(frame_timer, &due, 0, NULL, NULL, FALSE)) WaitForSingleObject(frame_timer, INFINITE);
}

/* ------------------------------------------------------------------------------------------------------------ */
/* --capture: no window; a scripted walk through the menus and the game, saved as BMP, and what frames cost      */
/* ------------------------------------------------------------------------------------------------------------ */

/* a player for the pictures: under the lowest star */
static int autopilot(void)
{
    float lowest = -1e9f, target = game.x;
    for (int i = 0; i < game.drops; i++)
        if (!game.drop[i].rock && game.drop[i].y > lowest) lowest = game.drop[i].y, target = game.drop[i].x;
    return target < game.x - 3.0f ? -1 : target > game.x + 3.0f ? 1 : 0;
}

/* `frames` frames, the first with `action` pressed; the game's player stays (0) or plays (1) */
static void capture_frames(uint32_t action, int frames, int playing)
{
    for (int i = 0; i < frames; i++) {
        frame_input in;
        memset(&in, 0, sizeof in);
        in.ui.pointer_x = in.ui.pointer_y = -1;
        if (i == 0) in.ui.pressed = in.ui.held = action;
        int move = playing ? autopilot() : 0;
        in.left = move < 0;
        in.right = move > 0;
        frame(&in, 1.0f / 60.0f);
    }
}

static void capture_key(int vk)
{
    frame_input in;
    memset(&in, 0, sizeof in);
    in.ui.pointer_x = in.ui.pointer_y = -1;
    in.key = vk;
    frame(&in, 1.0f / 60.0f);
}

static void capture_save(const char *name)
{
    char path[MAX_PATH + 64];
    snprintf(path, sizeof path, "%s\\capture_%s.bmp", exe_folder, name);
    save_bmp_565(path, pixels, width, height);
}

static int capture(void)
{
    enum { U = UI3_NAV_UP, D = UI3_NAV_DOWN, R = UI3_NAV_RIGHT, OK = UI3_NAV_CONFIRM, BACK = UI3_NAV_CANCEL,
           TAB = UI3_NAV_TAB_NEXT };
    capturing = 1;
    setup_ui(1280, 720);
    capture_frames(0, 3, 0);                       /* the panels learn their heights */
    capture_frames(D, 2, 0);                       /* the first press shows the focus, on New game */
    capture_frames(D, 30, 0);
    capture_save("menu");
    capture_frames(OK, 20, 0);                     /* Settings, slid in */
    capture_frames(D, 2, 0);                       /* from UI size to Brightness */
    capture_frames(R, 30, 0);                      /* the brightness up a step */
    capture_save("settings");
    capture_frames(TAB, 2, 0);
    capture_frames(TAB, 20, 0);                    /* Controls */
    capture_frames(OK, 2, 0);                      /* Move left waits for a key */
    capture_save("binding");
    capture_key('J');
    capture_frames(0, 20, 0);
    capture_save("controls");
    capture_frames(BACK, 30, 0);                   /* back to the main menu */
    options.language = 1;
    capture_frames(0, 20, 0);
    capture_save("french");
    options.language = 0;
    capture_frames(U, 2, 0);
    capture_frames(OK, 2, 0);                      /* New game */
    capture_frames(0, 600, 1);                     /* ten seconds of play */
    hurt(0.25f);                                   /* a rock, so that the trail shows */
    capture_frames(0, 15, 1);
    capture_save("game");
    capture_frames(BACK, 30, 0);                   /* Esc: the pause menu */
    capture_save("pause");

    /* the cost of a frame of the pause menu with the HUD under it, at three sizes */
    char path[MAX_PATH + 64];
    snprintf(path, sizeof path, "%s\\capture.txt", exe_folder);
    FILE *log = fopen(path, "w");
    static const int sizes[3][2] = { { 1280, 720 }, { 1920, 1080 }, { 3840, 2160 } };
    for (int s = 0; s < 3; s++) {
        if (!resize(sizes[s][0], sizes[s][1])) continue;
        options.inside = 1;
        capture_frames(0, 10, 0);
        double ui_ms = 0.0, draw_ms = 0.0, backdrop_ms = 0.0;
        for (int i = 0; i < 200; i++) {
            frame_input in;
            memset(&in, 0, sizeof in);
            in.ui.pointer_x = in.ui.pointer_y = -1;
            in.ui.dt = 1.0f / 60.0f;
            double t0 = now_seconds();
            ui3_begin(&ui, &in.ui);
            draw_game();
            pause_menu();
            modals();
            draw_hints(0);
            ui3_end(&ui);
            double t1 = now_seconds();
            inside_frame(&in.ui);
            draw_backdrop(clock_seconds);
            double t2 = now_seconds();
            ui3_fb_render(&fb, &ui);
            ui3_fb_render(&fb, &inside_ui);
            double t3 = now_seconds();
            ui_ms += (t1 - t0) * 5.0, backdrop_ms += (t2 - t1) * 5.0, draw_ms += (t3 - t2) * 5.0;
        }
        if (s == 1) capture_save("inside");
        if (log)
            fprintf(log, "%dx%d, %d commands: the UI %.3f ms, drawing it %.3f ms (the backdrop %.3f ms)\n", width,
                    height, ui.command_count, ui_ms, draw_ms, backdrop_ms);
    }
    if (log) fclose(log);
    return 0;
}

/* ------------------------------------------------------------------------------------------------------------ */

int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR command_line, int show)
{
    (void)previous;
    SetProcessDPIAware();
    GetModuleFileNameA(NULL, exe_folder, MAX_PATH);
    char *slash = strrchr(exe_folder, '\\');
    if (slash) *slash = '\0';
    make_atlas();

    /* ui3dsr_win32_demo --capture: no window; walks through the menus and a game, writes capture_*.bmp and
       capture.txt (what a frame costs) next to the exe, and exits */
    if (strstr(command_line, "--capture")) return capture();

    load_xinput();
    make_sounds(options.volume);

    WNDCLASSA wc;
    memset(&wc, 0, sizeof wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = window_proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wc.lpszClassName = "UI3DSRDemo";
    RegisterClassA(&wc);

    RECT r = { 0, 0, 1280, 720 };
    DWORD style = WS_OVERLAPPEDWINDOW;
    AdjustWindowRect(&r, style, FALSE);
    window = CreateWindowA("UI3DSRDemo", "UI3DSR - Windows demo", style, CW_USEDEFAULT, CW_USEDEFAULT,
                           r.right - r.left, r.bottom - r.top, NULL, NULL, instance, NULL);
    RECT client;
    GetClientRect(window, &client);
    setup_ui(client.right > 0 ? client.right : 1280, client.bottom > 0 ? client.bottom : 720);
    ShowWindow(window, show);

    double last = now_seconds(), fps_clock = last;
    int fps_frames = 0;
    char title[128];
    while (running) {
        MSG msg;
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) running = 0;
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (!running) break;
        if (IsIconic(window)) { Sleep(50); last = now_seconds(); continue; }
        if (pending_width > 0 && pending_height > 0) {
            resize(pending_width, pending_height);
            pending_width = pending_height = 0;
        }

        double now = now_seconds();
        float dt = (float)(now - last);
        if (dt > 0.1f) dt = 0.1f;
        last = now;

        frame_input in = gather_input();
        frame(&in, dt);
        if (screenshot_requested) { take_screenshot(); screenshot_requested = 0; }

        HDC dc = GetDC(window);
        present(dc);
        ReleaseDC(window, dc);
        wait_for_display();
        if (quit_requested) running = 0;
        if (options.fullscreen != is_fullscreen) set_fullscreen(options.fullscreen);

        fps_frames++;
        if (now - fps_clock >= 0.5) {
            snprintf(title, sizeof title, "UI3DSR - Windows demo  |  %dx%d  |  %.0f fps  |  UI %.2f ms, drawing %.2f ms",
                     width, height, fps_frames / (now - fps_clock), inside.ui_ms, inside.draw_ms);
            SetWindowTextA(window, title);
            fps_frames = 0;
            fps_clock = now;
        }
    }
    PlaySoundA(NULL, NULL, 0);
    DestroyWindow(window);
    free(pixels);
    return 0;
}
