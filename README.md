# UI3DSR

**An immediate-mode user interface for games, in C99** by [PapaiArt](https://github.com/Papaiart).

| The main menu, with a gamepad | Settings, its tabs and a description line |
|---|---|
| ![A main menu of four buttons over a dusk landscape, the focus on Settings](docs/images/menu_main.png) | ![Settings on the Sound tab: two sliders, a choice of voices in Français, a checkbox, the focus on the music](docs/images/menu_settings.png) |
| **A question before quitting** | **A HUD** |
| ![The main menu dimmed under a window asking Quit the game?, the focus on No](docs/images/menu_quit.png) | ![A health bar with the damage just taken still pale, two notices, a coin counter and button hints](docs/images/menu_hud.png) |

*Drawn by [examples/menu.c](examples/menu.c) with no renderer at all: a 320 x 180 design at 2x into a plain RGB565
buffer, walked with nothing but gamepad actions.*

UI3DSR gives a game its menus and its HUD: panels, buttons, checkboxes, sliders, choices, tabs, scrolling lists,
confirmation windows, a stack of screens, key bindings, bars, counters, notices and button hints, in UTF-8 with two
pixel fonts that have the accents. It allocates nothing, does no I/O and needs only the C standard library. The
widgets do not draw: they give drawing commands to a backend, so the same UI draws into a plain framebuffer, over
an [R3DSR](https://github.com/Papaiart/r3dsr) scene, or through a renderer of your own.

## Features

- Immediate mode: the widgets are called every frame and answer at once; what has to last from one frame to the
  next (the focus, a panel's height, a list's scrolling) is kept by ID in small fixed tables
- Whole menus with a gamepad alone: a focus that moves to the nearest widget in the direction pressed, held
  directions that repeat, a stack of screens that CANCEL goes back through, modal windows that keep the focus;
  or with the mouse and its wheel
- UTF-8 text in two built-in pixel fonts with ASCII, Latin-1, Latin Extended-A, the quotes and dashes, the bullet,
  the ellipsis and the euro; alignment, word wrapping, shadow and outline; `tools/make_font.py --ttf` turns a
  TrueType font into another
- A design resolution drawn sharp at the largest whole multiple of it that fits, rows and grids, and HUD anchors
  inside a TV safe area
- Skins from a texture: nine-slice frames for panels, widgets, the focus and fills, pictures and icon buttons
- A HUD: bars that show what was just lost, icon counters, notices, button hints
- A list of what happened each frame (focus, hover, press, change, back, blocked) for the game's menu sounds
- Animations, off unless asked for: fades, a flash when pressed, screens sliding in, notices sliding out
- Deterministic: the same input and the same `dt` give the same commands on every machine
- Drawing at once, or recording a frame's commands and drawing them later, once or in bands on several threads

## Getting started

The sources can be dropped into any project: add `ui3dsr.c` and `ui3dsr_fb.c` (and `ui3dsr_r3dsr.c` to draw with
R3DSR) and include the headers. CMake is there for convenience:

```bash
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
build/Release/ui3dsr_menu build    # draws the pictures above into build/
```

On its own the build downloads R3DSR, for the R3DSR backend and the test that holds both backends to the same
pixels; `-DUI3DSR_FETCH_R3DSR=OFF` leaves it out, `-DFETCHCONTENT_SOURCE_DIR_R3DSR=path/to/r3dsr` uses a copy you
have. In your project, as a subdirectory or with FetchContent:

```cmake
add_subdirectory(ui3dsr)                                # after R3DSR, if you use it
target_link_libraries(my_game PRIVATE ui3dsr::ui3dsr)   # the UI and the framebuffer backend
target_link_libraries(my_game PRIVATE ui3dsr::r3dsr)    # and the R3DSR backend, if r3dsr::r3dsr is there
```

| Files | What they are |
|---|---|
| `ui3dsr.h`, `ui3dsr.c`, `ui3dsr_font.h` | The UI and its two fonts (`tools/font_art.py` holds the glyph art, `tools/make_font.py` writes `ui3dsr_font.h` and turns TrueType fonts into headers) |
| `ui3dsr_fb.h`, `ui3dsr_fb.c` | The framebuffer backend: any RGB565 buffer |
| `ui3dsr_r3dsr.h`, `ui3dsr_r3dsr.c` | The R3DSR backend: an R3DSR context, over the 3D scene |
| `examples/menu.c` | The menus and the HUD in the pictures, drawn without a renderer |
| `win32_demo/` | A Windows demo: a small game's menus and HUD in a window, with the mouse, the keys and a gamepad, menu sounds and key bindings |
| `support/ui3dsr_bmp.h` | Saving RGB565 as BMP, for the example and the tests |
| `tests/` | Seven test programs, run by `ctest` |
| `docs/manual/ui3dsr_manual.pdf` | The programmer's manual |
| `docs/design.md` | The design document: what was built, phase by phase, and why |

## Drawing

The UI knows the size of the buffer and nothing else about it. A backend draws its commands: rectangles (solid or
blended), lines of text, and pictures (a rectangle of a texture stretched over one of the screen, tinted).

```c
static uint16_t pixels[640 * 360];
ui3_fb fb;
ui3 ui;
ui3_fb_init(&fb, pixels, 640, 360);
ui3_init_fb(&ui, &fb, 2);                       /* scale 2: every font pixel 2 x 2 */
/* each frame, after drawing the game: */
ui3_begin(&ui, &input);                         /* the pointer, the wheel, the actions pressed and held, dt */
ui3_panel_begin(&ui, "Options", 20, 20, 200, 0);
if (ui3_button(&ui, "Resume")) paused = 0;
ui3_checkbox(&ui, "Shadows", &shadows);
ui3_slider(&ui, "Volume", &volume, 0.0f, 1.0f);
ui3_panel_end(&ui);
ui3_text(&ui, 4, 4, ui3_rgb565(255, 230, 90), "%d fps", fps);
ui3_end(&ui);
```

With R3DSR, `ui3_init_r3dsr(&ui, &ctx, 2)` draws into the context instead, rectangles with `r3_fill_rect` and
pictures with `r3_draw_image`; `ui3_r3dsr_texture` gives the UI's view of an `r3_texture`. The framebuffer backend
blends exactly as R3DSR does, with the same ordered dither, so the two give the same pixels to the bit. Another
renderer needs one function, a `ui3_draw_fn`, given to `ui3_draw_into`; `ui3dsr_fb.c` spells out what each
command draws.

`ui3_record` makes the widgets write their commands into a list of yours instead; after `ui3_end`,
`ui3_fb_render` or `ui3_r3dsr_render` draws it, whenever and as often as you like: once per band of rows on
several threads (`ui3_fb_set_band`, `r3_set_band`), every band's copy starting from the same `blend_phase`. A menu
takes a few hundred commands and a few KB of text; what does not fit is counted in `dropped_commands`.

## Input and focus

The mouse clicks on release (press and release on the same widget). The game turns its keys and gamepad buttons
into actions, `UI3_NAV_UP` ... `UI3_NAV_TAB_NEXT`, in `input.pressed` (this frame) and `input.held` (down); held
directions repeat, after 0.4 s every 0.08 s. The directions move a focus to the nearest widget that way, in lines,
grids and across panels, and wrap round; CONFIRM presses it; left and right change sliders, checkboxes and
choices; the shoulders change tabs; CANCEL goes back. Moving the mouse hides the focus, and the next press only
shows it again. Widgets are known by their label: `"Play##2"` shows "Play" but is a different button from
`"Play##1"`; `ui3_next_id` gives the next one a key, so a translated label may change freely. Colours, padding and
panel transparency are in `ui.style`.

## Text

Text is UTF-8, in two built-in pixel fonts (a small one, the default, and a large one for titles), so
"Français", "Größe" and "Łódź" come out as written. `ui3_print` sets text with a font, size, alignment, word wrapping
and a shadow or outline, and types it out a character at a time if asked; `ui3_text_size` measures it. `tools/make_font.py --ttf font.ttf --size 16 --name my_font`
turns a TrueType or OpenType font into a header (with Pillow); the font's licence is the game's to settle.

## Layout

A menu designed for one resolution is drawn at others with `ui3_virtual`: positions and sizes are then pixels of
the design, put on the screen at the largest whole multiple that fits and centred, so a 640 x 360 menu is 3x on
1920 x 1080, every pixel sharp. `ui3_anchor` places HUD elements at the corners and edges of the screen less a safe
margin (5%, for TVs); `ui3_row` and `ui3_grid` set widgets side by side; `ui3_push_id` tells a list of
same-labelled buttons apart.

```c
ui3_virtual(&ui, 640, 360);                     /* once: the design resolution */
ui3_panel_begin(&ui, "Levels", 220, 60, 200, 0);
ui3_grid(&ui, 4, 0, 30);                        /* four to a line, 30 pixels high */
for (int i = 0; i < 12; i++) {
    ui3_push_id(&ui, i);
    if (ui3_button(&ui, unlocked[i] ? names[i] : "Locked")) start_level(i);
    ui3_pop_id(&ui);
}
ui3_panel_end(&ui);
```

## Screens and windows

Menus of several screens keep them on a stack: `ui3_screen_push` opens one, CANCEL (or `ui3_screen_pop`) goes back
to the one under it with the focus where it was left. A modal window, opened with `ui3_modal_open`, dims the screen
behind it and keeps the focus and the mouse to itself until CANCEL or `ui3_modal_close`. `ui3_list_begin` scrolls
what follows in a box, by the wheel or by following the focus; `ui3_describe` gives the next widget a line that
`ui3_description` returns while it has the focus.

```c
switch (ui3_screen(&ui)) {                      /* ui3_screen_push(&ui, MAIN) once, at the start */
case MAIN:
    ui3_panel_begin(&ui, "Main menu", 220, 90, 200, 0);
    if (ui3_button(&ui, "Settings")) ui3_screen_push(&ui, SETTINGS);
    if (ui3_button(&ui, "Quit")) ui3_modal_open(&ui, "Quit##quit");
    ui3_panel_end(&ui);
    break;
case SETTINGS:
    ui3_panel_begin(&ui, "Settings", 170, 30, 300, 0);
    ui3_tabs(&ui, tabs, 3, &tab);
    ui3_describe(&ui, "The size of the picture");
    ui3_choice(&ui, "Resolution", resolutions, 3, &resolution);
    ui3_slider_int(&ui, "Volume", &volume, 0, 10);
    if (ui3_button(&ui, "Back")) ui3_screen_pop(&ui);
    ui3_panel_end(&ui);
    break;
}
if (ui3_modal_begin(&ui, "Quit##quit", 200)) {
    ui3_label(&ui, "Quit the game?");
    ui3_row(&ui, 2, NULL);
    if (ui3_button(&ui, "Yes")) quit = 1;
    ui3_default_focus(&ui);                     /* the window opens on "No" */
    if (ui3_button(&ui, "No")) ui3_modal_close(&ui);
    ui3_modal_end(&ui);
}
```

## Skins and pictures

The look can come from a texture instead of the colours. A `ui3_texture` is 2^n x 2^m RGB565 texels with an
optional coverage byte each (an R3DSR texture's base level is one). `ui.style.skin` names the pictures, each a part
of a texture (an atlas), and most are nine-slice frames whose corners keep their size, edges stretch one way and
middle both ways. The panel, its title, widgets at rest, under the mouse and held, the chosen tab, the fill of
sliders and bars, the focus (its middle left out) and the tick each take one; a part with no texture keeps its
colour. `ui3_image` puts a picture in the panel, `ui3_button_icon` a picture before a button's label, and
`ui3_draw_picture` and `ui3_draw_frame` draw anywhere.

```c
static const ui3_texture atlas = { atlas_texels, 6, 6, atlas_alpha };   /* 64 x 64 */
static const ui3_skin skin = {
    .panel  = { { &atlas, 0, 0, 16, 16 }, 4, 4, 4, 4 },    /* texels 0..15; corners 4 texels on every side */
    .widget = { { &atlas, 32, 0, 16, 16 }, 3, 3, 3, 3 },
    .focus  = { { &atlas, 48, 16, 16, 16 }, 4, 4, 4, 4 },
    .check  = { &atlas, 0, 32, 7, 7 },                     /* a plain picture */
};
ui.style.skin = &skin;                          /* NULL: the colours */
ui3_button_icon(&ui, &play_icon, "Resume");     /* ui3_picture play_icon = { &atlas, 8, 32, 8, 8 } */
```

![A pause menu in a skin of its own over an R3DSR scene: stone and brass frames, ember-coloured slider fills, a
gold focus ring, ticks and icons from a 64 x 64 texture](docs/images/ui_skin.png)

*Over a 3D scene, with the R3DSR backend: drawn by R3DSR's showcase.*

## HUD, sounds and animations

`ui3_bar` fills a bar and, given a key, leaves what it just lost in `style.trail` for half a second before it
drains (the damage a health bar shows); `ui3_counter` puts an icon before a number; `ui3_notify` queues a notice
that `ui3_notices` shows for three seconds at a point of the safe area; `ui3_hints` draws a line of button hints.
`ui3_binding` is a key binding that, chosen, waits for the next key the game sees. The UI plays no sound itself:
each frame it lists what happened (`ui.events`: the focus moved, the mouse came onto a widget, a press, a change,
back, an action that did nothing), and `ui3_event_count` asks for one kind. With `style.animations = 1` widgets
fade in and out under the focus, flash when pressed, screens slide in and notices slide out; off, the default,
every frame is what the input made it.

```c
if (ui3_binding(&ui, "Jump", key_name(keys.jump)))   /* inside a panel; 1 while it waits */
    if (key_pressed) { keys.jump = key_pressed; ui3_binding_done(&ui); }
/* the HUD, after the panels */
ui3_bar(&ui, "health", 8, 8, 100, 6, hp / 100.0f, ui3_rgb565(220, 50, 40));
ui3_counter(&ui, &coin, 632, 8, UI3_RIGHT, "x %d", coins);
if (picked_up) ui3_notify(&ui, "Picked up %d coins", picked_up);
ui3_notices(&ui, UI3_TOP_CENTER, 0, 0, 110);
ui3_hints(&ui, hints, 2, UI3_BOTTOM_CENTER, 0, 0);    /* { icon, key, text }: { &a_button, NULL, "Change" } */
ui3_end(&ui);
if (ui3_event_count(&ui, UI3_EVENT_PRESS)) play(click);
if (ui3_event_count(&ui, UI3_EVENT_BLOCKED)) play(knock);
```

## Tests

`ctest` runs seven programs: every widget by mouse and by keys, blended rectangles and pictures against the
dithered rule pixel by pixel (so the framebuffer is held to R3DSR's blending even when R3DSR is not there),
recording against drawing at once and in bands,
the fonts and text setting (UTF-8 with broken bytes, coverage, accents, wrapping, edges), a 640 x 360 menu drawn at
1920 x 1080 against the same menu at 1x, a whole menu (settings with tabs, a scrolling list, back, quitting through
a confirmation window) walked with nothing but gamepad actions, pictures against the texel each pixel should read,
skinned menus drawn in bands, the HUD (the events of each action, bars and their trail frame by frame, notices,
hints, key bindings, animations against the same frames without them), thousands of random frames, and the two
backends: a skinned, animated menu with a HUD driven by random input for 1500 frames, drawn by the framebuffer and
by R3DSR at once, recorded and in bands, must agree to the bit. Their expected values are worked out by hand, not
recorded from the UI, and each test was checked by breaking the code it guards.

## License

UI3DSR is free for noncommercial use under the [PolyForm Noncommercial License 1.0.0](LICENSE): personal projects,
study, research, hobby and amateur work, and use by charities, schools, public research and government
institutions. Any commercial use, such as a game or app that is sold or earns money, the firmware of a device that
is sold, or paid work for a client, needs a commercial license: see [COMMERCIAL.md](COMMERCIAL.md).

With every copy you pass on, keep the copyright notice in the sources, and include the license (or its URL) and
this line:

```
Required Notice: Copyright (c) 2026 PapaiArt (https://github.com/Papaiart)
```
