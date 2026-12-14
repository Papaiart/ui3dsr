# UI3DSR: design document (games first)

Design document, begun on 2026-12-08 as R3DSR's `docs/ui_design.md`. The question: how R3DSR's UI becomes a tool
good enough for the menus and HUD of a finished video game, and later for applications.

**In short:** the UI does not draw itself; it produces a list of drawing commands that a backend draws (first
R3DSR). On that, in order: UTF-8 and replaceable fonts, layout, gamepad navigation with screens, pictures and
skins, then HUD widgets and animations. After every phase the existing demos work and the tests are green. The UI
moves to a repository of its own once it builds without R3DSR and its API is stable (phase 6).

**Status:** phases 0 to 6 are done: the command list, text, layout, menus with a gamepad, pictures and skins, HUD
and life, and independence. The UI is UI3DSR, in this repository, with the prefix `ui3_`; R3DSR is one of its two
backends. The open questions of chapter 12 are to be decided before the phase they concern.

The phases below were built in R3DSR as `r3dsr_ui.h` with the prefix `r3_ui_`; this document gives every name
as it is now (`ui3_`, `UI3_`), and the type of the UI, `r3_ui`, as `ui3`.

## 1. Goal and scope

**For games (this plan):**

- main menu, settings, pause menu, confirmation window, all of it driven by a gamepad;
- HUD: health and other bars, icons with counters, notices, outlined captions;
- Hungarian (and other Latin-script) text with its accents;
- readable at any resolution, on a TV too (a safe margin at the edges of the picture).

**Later, for applications (not part of this plan, but the architecture must not rule it out):** text input with a
cursor and a selection, the clipboard, tables, tree views, menu bars, DPI scaling.

**Not goals:** right-to-left writing, complex scripts (Arabic, Devanagari), TrueType rendering at run time, a
retained-mode widget tree, threads of its own.

## 2. Where it started

`r3dsr_ui.h/.c` (about 290 lines) and `r3dsr_font.h` (a 5x8 bitmap font, ASCII 32-126):

- immediate mode: the widgets are called every frame and answer at once;
- panel (title, automatic height), label, button, checkbox, slider, progress bar, separator, free text with a
  shadow;
- mouse and keyboard / gamepad: up and down step the focus in call order, `activate` presses, left and right
  change;
- the ID is the hash of the label, told apart by a `##` suffix;
- no allocation, no global state.

What fell short for a game:

| Limit | Why it matters in a game |
|---|---|
| ASCII only, a fixed-width 5x8 font | "Beállítások" and "Kilépés" show with `?`; the small font cannot be read at a high resolution |
| The UI calls `r3_fill_rect` directly | It cannot be drawn by another renderer, clipped, or tested without drawing |
| One column, widgets under one another | No rows, grids, alignment, or anchors at the corners of the screen |
| Focus only up and down, in call order | A menu in a grid (a level select) cannot be navigated in 2D |
| No screen stack, modal window or tabs | "Back" and "Are you sure you want to quit?" have to be built by hand |
| No pictures, icons or skins | A game wants a look of its own, not the built-in colours |
| No animation | The menu feels stiff |
| R3DSR had no function that draws a 2D image | Icons and skins need one (chapter 6) |

Four programs used the UI: R3DSR's `win32_demo` and `examples/showcase`, P3DSR's `demo`, and A3DSR's
`win32_demo/showcase`. Each was moved to the new API after every phase.

## 3. Principles

The same as in the three libraries so far:

1. **C99, no dependencies.** The core of the UI uses only libc.
2. **The caller gives the memory.** The command list, the state tables and the fonts are the caller's arrays. The
   UI does not allocate; when something is full it says so (a counter in `ui3`), and writes past nothing.
3. **Immediate mode stays.** What lasts from one frame to the next (the focus, scroll positions, animations) is
   kept in small fixed tables by ID.
4. **Deterministic.** The same input and the same `dt` give the same command list on every machine. That matters
   for replays and for tests.
5. **No global state.** Two UIs can run on two threads independently.
6. **A core outside any renderer.** The core knows nothing of R3DSR; R3DSR is only a backend.

## 4. Architecture

```
  game ──input, dt──▶ UI core ──▶ command list ──▶ backend ──▶ pixels
                      (IDs, layout,                 (framebuffer, or R3DSR:
                       focus, widgets)               r3_fill_rect, r3_draw_image, in bands)
                          │
                          └──▶ event list ──▶ game (sounds: A3DSR)
```

### 4.1 Drawing commands

The form finished in phase 0 (`ui3dsr.h`):

```c
typedef enum { UI3_RECT, UI3_GLYPHS, UI3_IMAGE } ui3_command_type;

typedef struct {
    uint8_t type, alpha, scale, reserved;
    uint16_t color, reserved2;  /* RGB565, as everywhere; IMAGE: the tint */
    int32_t x, y, w, h;         /* RECT: the rectangle. GLYPHS: the pen, and w = the x no character may cross.
                                   IMAGE: where it is stretched to */
    uint32_t text, length;      /* GLYPHS: where the characters are in the text */
    int32_t clip_top, clip_bottom; /* GLYPHS, IMAGE: the rows it may draw (phase 3: a list's box) */
    const ui3_font *font;       /* GLYPHS */
    const ui3_texture *texture; /* IMAGE (phase 4): the texels sx, sy, sw x sh of the texture */
    int32_t sx, sy, sw, sh;
} ui3_command;
```

- Coordinates are 32-bit: HUD text may begin far outside the picture, where 16 bits would wrap.
- The list and the text buffer are the caller's arrays (`ui3_record`). A typical menu is 200-400 commands.
- When the list or the text buffer is full, the further commands are left out and `dropped_commands` grows.
  Nothing is written past the arrays.
- **Clipping (phase 3):** per command rather than a `CLIP` command. A `RECT` is clipped as it is recorded, a
  `GLYPHS` carries the rows it may draw. So a command left out (a full list) cannot spoil the clipping of the
  others, and a band can draw any command on its own.
- **`IMAGE` (phase 4):** a picture or part of one, stretched over a rectangle and tinted (chapter 6). A nine-slice
  frame is broken into at most 9 `IMAGE` commands in the core, so the backend need not know of it. Later perhaps:
  `LINE` (focus frames, underlines).

### 4.2 The R3DSR backend

```c
void ui3_r3dsr_render(r3_context *ctx, const ui3 *ui); /* draws the command list */
```

- `RECT` goes to `r3_fill_rect` (a `LINE` would go to `r3_draw_line_2d`).
- `IMAGE` goes to a new R3DSR function (chapter 6).
- `GLYPHS` is drawn from the font's bitmap by writing pixels.
- Bands (`r3_set_band`) work for free: every thread draws the same command list into its own band. Without
  recording this is impossible, because calling the widgets also handles the input, so it can run only once a
  frame. The contexts of the bands start from the same `blend_phase`, as for 3D drawing.

### 4.3 From the API as it was

The names and behaviour of the functions did not change in phase 0. There were two modes:

- **Drawing at once (the default).** Without a list every widget draws at once, exactly as before. The four users
  had nothing to change.
- **Recording.** After `ui3_record(ui, commands, capacity, text, text_capacity)` the widgets write commands. A
  frame's recording starts with `ui3_begin`, and `ui3_end` draws nothing: the backend draws the frame, even several
  times, once per band. `ui3_record(ui, NULL, 0, NULL, 0)` goes back to drawing at once.

**Acceptance test** (`tests/test_ui.c`, `test_recording`): the same menu drawn at once, recorded and drawn whole,
and recorded and drawn in two bands gives the same picture to the byte. With lists too small, `dropped_commands`
grows and the guard bytes after the arrays are untouched. The old screenshots and the other tests are green as
they were. After this the changes could break things (version 0.x), but always together with moving the four
users.

## 5. Fonts and text

Finished in phase 1 (`ui3dsr.h`, `ui3dsr_font.h`, `tools/font_art.py`, `tools/make_font.py`, `tests/test_text.c`).

### 5.1 UTF-8

- All text is UTF-8. A broken byte becomes U+FFFD and the decoder moves one byte. Broken are a stray continuation
  byte, an overlong form, a surrogate, a value past U+10FFFF and a cut sequence. The decoder never reads past the
  length given. Public function: `ui3_utf8_next(text, length, &i)`.
- The `printf`-like functions format into a 1024-byte array on the stack (`UI3_FORMAT_BYTES`), instead of the old
  256. A text that does not fit is cut, never inside a character. The plan was to make the caller's text buffer
  the limit, but drawing at once has no such buffer, so the fixed size stayed.

### 5.2 Font format

```c
typedef struct {
    uint32_t codepoint;
    uint32_t bitmap;        /* where its rows begin in the font's bitmap, in bytes */
    uint8_t width, height;  /* of its ink, in font pixels; 0 for a space */
    int8_t x, y;            /* the ink's top left corner: x from the pen, y from the top of the line */
    uint8_t advance;        /* how far the pen moves on */
    uint8_t reserved;
} ui3_glyph;

typedef struct {
    const ui3_glyph *glyphs; int glyph_count; /* sorted by codepoint: binary search, direct for ASCII */
    const uint8_t *bitmap;   /* 1 bit a pixel; every row starts a new byte */
    int line_height, baseline;
    uint32_t fallback;       /* drawn for what is missing and for broken UTF-8 ('?') */
} ui3_font;
```

- **A bitmap, not a texture.** One bit is enough for pixel fonts, and needs no image drawing. A smoothed 8-bit
  font is worth adding when a game needs one.
- **Proportional,** but the digits are equally wide, so a counter does not jitter. No kerning.
- **Whole-number scaling:** the `scale` of `ui3_init` and of `ui3_text_style` makes a font pixel a square that
  large.
- **Two built-in fonts**, drawn for it, in `tools/font_art.py`:
  - `ui3_font_small`: capitals 7 pixels high, lines of 11; the default;
  - `ui3_font_large`: capitals 8 pixels high, lines of 15; for titles and high resolutions.

  Both hold ASCII, Latin-1, Latin Extended-A, and " " ‚ ' ' – — … • € ‹ ›. The generator composes the accented
  letters from the base letter and the mark, as Unicode decomposes them. Drawn by hand is what does not decompose
  (Æ, Ø, Ł, Đ, ß, Œ...) and where the mark sits elsewhere (the apostrophe of ď ľ ť, ģ).
- **The line holds the accents of the capitals.** So the small font's line grew from 9 to 11 pixels, a widget row
  from 13 to 15. This was the one visible break of the 0.x version; users that work from `ui3_line_height` follow
  by themselves.
- **A font of your own:** `tools/make_font.py --ttf font.ttf --size 16 --name my_font` rasterizes a TrueType or
  OpenType font at one size, unsmoothed (with Pillow), into a header with `static const ui3_font my_font`. What
  the font lacks is left out and drawn as the fallback. BDF is not read. The font's licence is the game's to
  settle.

### 5.3 Drawing text

- `ui3_print(ui, x, y, &style, format, ...)`, the fields of `ui3_text_style` being: font, size, colour, edge
  (`UI3_PLAIN`, `_SHADOW`, `_OUTLINE`) and its colour, alignment (`UI3_LEFT`, `_CENTER`, `_RIGHT`) and width. An
  all-zero style is valid.
- With width 0 the alignment is around x (centred: x is the middle; right: x is the right edge). With a width,
  lines break between words; inside a word only when that word alone is wider. The spaces at a break are dropped.
- With `limit` 1 only the first `characters` characters are drawn (a typewriter), but the lines break and align as
  for the whole text, so a word being typed out stays where it will end up. The spaces dropped at a break count as
  characters; 0 or fewer draws nothing.
- `\n` starts a new line. `ui3_text` keeps its old form: left aligned, with the style's shadow.
- `ui3_text_size` gives the width (to the last ink of the widest line) and the height (lines × line height),
  without the edge.
- A `GLYPHS` command is one line. An outline is 8 moved copies of the line, a shadow 1. They share one copy of
  the characters in the text buffer, so an outline does not take the text nine times.
- The backends write the glyphs' pixels directly, so text does not move `blend_phase`.
- **Acceptance test** (`tests/test_text.c`): "Beállítások", "Kilépés" and "Hangerő: 80%" in both fonts, at 1x and
  2x, have every character, and the size measured is the size drawn. The test also checks:
  - the decoder with broken bytes;
  - the coverage of both fonts;
  - where the accents sit;
  - wrapping, alignment, outline and shadow;
  - that 60 random texts drawn at once and recorded give the same picture.

## 6. Pictures and skins

**A new R3DSR function** (needed by the backend, useful on its own too):

```c
/* A rectangle of the texture (sx, sy, sw, sh in texels) stretched over a rectangle of the screen (x, y, w, h),
   nearest texel, with the texture's alpha and a tint; no depth test, like r3_fill_rect. */
void r3_draw_image(r3_context *ctx, const r3_texture *texture, int sx, int sy, int sw, int sh,
                   int x, int y, int w, int h, uint16_t tint, uint8_t alpha);
```

- **Picture widget:** `ui3_image(ui, &icon, w, h)`; an icon and a label on a button (`ui3_button_icon`).
- **Nine-slice frame:** a picture and four margins; the corners do not stretch, the edges and the middle do.
  Panels, buttons and sliders can have one behind them.
- **Skin = style + pictures:** `ui3_style` gets optional pictures per state (idle, lit, held, focused, disabled).
  Without a picture the coloured rectangle stays, so the built-in look does not change.
- **Button icons for the gamepad** ("A: Choose, B: Back"): the game gives the pictures, the UI draws them at the
  bottom of the screen (phase 5).

*Finished in phase 4 like this:*

- **`r3_draw_image`** (`r3dsr.h`): nearest texel; pixel i reads the texel under its middle
  (`sx + (2i+1)·sw / 2w`, in integers, with no division in the row). The source wraps round the texture (sw, sh at
  most 2^24), the destination can be any size (32-bit coordinates; what is off the picture is skipped without
  work). The tint multiplies per channel (0xFFFF: unchanged), the texture's alpha and the call's multiply, and
  half-transparent pixels are rounded by the same dither as `r3_fill_rect`; `blend_phase` moves on the same way.
  Split into bands it gives the same picture.
- **Picture:** `ui3_picture { texture, x, y, w, h }`, a part of a texture (an atlas). Its size in the UI at 0 is
  the texels times the scale; when only one size is 0, the proportion stays. `ui3_image` puts it in the panel's
  line (by `label_align`, when narrower), `ui3_draw_picture` anywhere.
- **Icon button:** `ui3_button_icon(ui, &icon, label)`: the icon, a `padding` gap, the label, together in the
  middle; the button is taller if the icon is. Icon or label may be left out.
- **Nine-slice frame:** `ui3_frame { picture, left, top, right, bottom }` in texels. The corners are scale × scale
  pixels a texel, the edges stretch one way, the middle both. A frame smaller than its corners shares the room
  among them in proportion. `ui3_draw_frame` draws one anywhere.
- **Skin:** `style.skin` points to a `ui3_skin`: `panel` (with its own border, in place of the outline; where its
  left, right or bottom edge is wider than the padding, the contents stay inside it), `title`, `widget`,
  `widget_hot`, `widget_held`, `selected` (the chosen tab, in place of the underline), `fill` (slider, progress
  bar, a list's thumb), `focus` (in place of the focus frame; its middle is not drawn, the widget shows through),
  and the `check` picture (the tick, in the middle of the box). What is empty (no texture) stays coloured;
  `skin = NULL` draws to the byte what it drew before. There is no disabled state, as there are no disabled
  widgets yet.
- **In a list** pictures are cut to the rows of the list's box too (the command's `clip_top`, `clip_bottom`), and
  drawing in bands gives what drawing whole does.
- **Test:** `tests/test_images.c`: every pixel of the image drawing against the texel worked out on its own
  (stretching, wrapping, a 2^31-wide destination, alpha, tint, bands), frame zones to the pixel at several scales,
  sizes of pictures and icon buttons, an empty skin = the colours, a skinned menu in two bands = whole, a list's
  pictures in its box, 3000 random frames. R3DSR's showcase `ui_skin.bmp` is the same menu in a 64 × 64 skin
  drawn in code.

## 7. Layout

The form finished in phase 2 (`ui3dsr.h`):

```c
void ui3_virtual(ui3 *ui, int width, int height);          /* design resolution; 0, 0: buffer pixels */
void ui3_safe_area(const ui3 *ui, int *x, int *y, int *width, int *height);
void ui3_anchor(const ui3 *ui, ui3_anchor_point point, int width, int height, int dx, int dy, int *x, int *y);
void ui3_row(ui3 *ui, int columns, const int *widths);
void ui3_grid(ui3 *ui, int columns, int cell_width, int cell_height);
void ui3_column(ui3 *ui);
```

- **Virtual resolution:** after `ui3_virtual(ui, 640, 360)` every position and size is a design pixel (a UI
  pixel). The design goes on the picture at the largest whole multiple that fits (`ui.unit`, at least 1), centred
  (`ui.origin_x/y`); the border left over is not touched by the UI. The fonts grow with the multiple too
  (`scale × unit`, at most 255). The measuring functions give UI pixels; the mouse stays in buffer pixels.
- **Sharpness:** every halving (centring, the text of buttons and cells, the fill of sliders and progress bars)
  rounds to a whole UI pixel, so the 3x picture is exactly the 1x one, every pixel 3×3. The exception is a
  half-transparent surface (panel background, slider fill): its dither goes by buffer pixel, so it is finer.
- **Safe area and anchors:** the area is the whole buffer (not the virtual picture) less `ui.safe_percent` (5% by
  default) on every side, in UI pixels, so the HUD goes to the corners of a wide picture too. Nine anchor points
  (`UI3_TOP_LEFT` … `UI3_BOTTOM_RIGHT`) and an offset.
- **Row and grid:** a row puts the next n widgets side by side (widths in pixels, negative = a share of the rest,
  `NULL` = equal), then goes back to one widget a line. A grid lasts until `ui3_column` or the end of the panel;
  cell size 0 = equal widths, a widget row's height. At most `UI3_MAX_COLUMNS` (16) cells a line.
- **In a cell** a widget is as high as the cell: text upright in the middle, bars and lines keep their thickness,
  `style.label_align` places a label. The gap is `style.spacing`.
- **Automatic size:** a panel's height comes from the last frame, from the state table by ID (8.3).
- **Against overflow** panels, cells and the cursor stay within ±2^28 buffer pixels.

**Acceptance test** (`tests/test_layout.c`): the same menu designed for 640x360 drawn at 640x360 and at
1920x1080: the commands are exactly 3× as large, the pixels 3×3 repeats except the slider's fill. At 2000x1100
the menu starts at 40, 10, and the border is untouched.

## 8. Navigation and input (the heart of games)

### 8.1 Input: actions, not keys

The form finished in phase 3 (`ui3dsr.h`). The old `mouse_x`, `up`, `activate`, `back` fields are gone; this was a
breaking change, carried through the users.

```c
typedef struct {
    int pointer_x, pointer_y; /* buffer pixels; outside the buffer (-1, say) = no pointer */
    int pointer_down;
    int scroll;               /* the wheel, in clicks; positive: down */
    uint32_t pressed, held;   /* bits of UI3_NAV_UP, _DOWN, _LEFT, _RIGHT, _CONFIRM, _CANCEL, _TAB_PREV, _TAB_NEXT */
    float dt;                 /* seconds, for the repeat */
} ui3_input;
```

- The planned `pointer_present` was not needed: a pointer outside the buffer says the same.
- The game binds the actions to its keys and buttons, so rebinding is its business too.
- **Repeat:** a direction held repeats after 0.4 s, then every 0.08 s. The UI counts it from `held` and `dt`, and
  both values can be set (`ui.repeat_delay`, `ui.repeat_interval`). A frame repeats at most once, so a long or
  broken `dt` (NaN, infinite) does not skip through a list. `CONFIRM` and the other non-directions do not repeat.

### 8.2 Focus

- **Spatial navigation:** the focus steps the way the nearest widget is, by the rectangles measured in the last
  frame. First the distance along the direction counts, then the offset across it. In a plain list this is the old
  up and down, in a grid it works in 2D.
- **Focus scope:** a screen or a modal window keeps the focus among its own widgets.
- **Default focus:** on a change of screen, a marked widget (`ui3_default_focus`), or the first.
- **On return** a screen puts the focus on the widget it was left from ("Settings → Back" ends on the Settings
  button).
- **Pointer and gamepad taking turns:** when the mouse moves, the focus frame disappears and the widget under the
  pointer is lit; when a direction is pressed, the frame comes back. This continues the old `navigating`.

*Finished in phase 3 like this:*

- The focus is the widget's ID (0 = none). The focusable widgets registered in a frame (at most
  `UI3_MAX_FOCUSABLE`, 128), their rectangles and scopes, are in two lists: this frame's and last frame's.
- The score of a step: the distance in the direction + 2 × the offset across; on a tie, the distance between the
  middles. If nothing is that way, it searches again from the other side (it wraps).
- Horizontal widgets (checkbox, slider, choice) take left and right for themselves.
- The first press with no focus only shows the focus at the entry point (the default or the first widget). If the
  mouse moved and the focus stayed hidden, the first press (a direction or `CONFIRM`) also only shows it, where it
  was. After a click, though, the focus is on the widget clicked, and `CONFIRM` presses it at once.
- At the end of a frame, if the focused widget is gone, the focus goes to the entry point (while navigating) or
  becomes 0.
- **Screen stack:** `ui3_screen_push/pop`, `UI3_SCREEN_DEPTH` (8) deep; on a full stack the top is replaced.
  `CANCEL` goes back at the end of the frame, if no window is open and the frame did not change screens.
- **Modal window:** known by its label (`ui3_modal_open`, `ui3_modal_begin/end`, `ui3_modal_close`). It dims the
  picture (`style.dim`, `style.dim_alpha`), sits in the middle, and the widgets behind it are deaf. `CANCEL` closes
  only a window that was open at the start of the frame too; on closing, the focus goes back to where the window
  was opened from.

### 8.3 IDs and kept state

*Finished in phase 2:* `ui3_push_id(ui, int)` / `ui3_pop_id`, `ui3_next_id(ui, key)` (for translation: the key is
the next widget's ID, not the label), and the state table (`ui3_slot`, `ui3_slots`): open addressing from
`id % count`; a slot never used ends the search, a slot not used in the last frame may go to a new ID. The built-in
table has 16 slots; the panel height uses it now. The original plan:

- **ID stack:** `ui3_push_id(ui, i)` / `ui3_pop_id(ui)` for lists, so 50 "Drop" buttons can be told apart.
- **Translation and ID apart:** a translated label changes, an ID must not. `##` stays, and next to it a form
  like `ui3_next_id(ui, "start")`, with which the label is free to change.
- **State table:** the caller gives a `ui3_slot slots[N]` array (ID → a few floats: animation, scrolling). What did
  not appear in a frame frees its slot. If the table is full, the animation is left out without an error, and
  `dropped_slots` grows.

## 9. Widgets for games

| Widget | For | Phase |
|---|---|---|
| Button with an icon | Menu items (`ui3_button_icon`) | 4 ✔ |
| Switch | On/off settings (the checkbox) | 3 ✔ |
| Slider in whole steps | Volume 0-10, difficulty (`ui3_slider_int`) | 3 ✔ |
| Choice (`◀ value ▶`) | Resolution, language, difficulty: left and right page through a list, stopping at its ends; `CONFIRM` or a click on the label: the next, wrapping. The staple of console menus (`ui3_choice`) | 3 ✔ |
| Scrolling list | Saves, levels; the wheel, scrolling to follow the focus, a bar (`ui3_list_begin/end`) | 3 ✔ |
| Tabs | Settings (Picture / Sound / Controls), `TAB_PREV` / `TAB_NEXT` (shoulder buttons), wrapping (`ui3_tabs`) | 3 ✔ |
| Modal window | "Quit the game?"; takes the focus and `CANCEL` | 3 ✔ |
| Screen stack | `ui3_screen_push/pop`; `CANCEL` goes back by default | 3 ✔ |
| Description line | A short description of the focused item at the bottom of the menu (`ui3_describe`, `ui3_description`) | 3 ✔ |
| Key binding | A button that waits for the next key; the game gives the name (`ui3_binding`) | 5 ✔ |
| Bar (HUD) | Health, stamina; optionally a delayed "damage" stretch (`ui3_bar`) | 5 ✔ |
| Icon with a counter | Ammunition, money, items (`ui3_counter`) | 5 ✔ |
| Notices | Short messages in a queue, sliding out (`ui3_notify`, `ui3_notices`) | 5 ✔ |
| Button hints | "A: Choose  B: Back" at the bottom of the screen, with the game's icons (`ui3_hints`) | 5 ✔ |

## 10. Animation and events

- **Animation:** the fade of lighting up, the "spring" of a press, the slide of a change of screen, notices
  sliding in and out. All of it by `dt`, in the state table (8.3), and it can be turned off
  (`style.animations = 0`), so tests and slow machines stay simple.
- **Event list:** at the end of a frame the UI lists what happened: the focus moved, something was pressed, a value
  changed, it went back, an error (no further to scroll). The game plays sounds from it. This is the natural link
  with A3DSR: menu sounds from the mixer, not from the UI. The UI makes no sound itself.

*Finished in phase 5 like this:*

- **Event list:** `ui.events` (`{ type, id }`, at most `UI3_MAX_EVENTS` = 16 a frame, the rest counted in
  `dropped_events`), emptied by `ui3_begin`, complete after `ui3_end`. Kinds: `FOCUS` (the keys or the pad moved
  the focus to another widget), `HOVER` (the mouse came onto another widget), `PRESS` (a button; a key binding
  starts to wait), `CHANGE` (checkbox, slider, choice, tab, binding), `BACK` (`CANCEL` closed a window, went back a
  screen or stopped the wait) and `BLOCKED` (an action that did nothing: a slider or choice at its end, a
  direction with nothing that way, `CANCEL` on the first screen). `ui3_event_count(ui, type)` counts one kind;
  thinning the sounds (a dragged slider, say) is the game's business.
- **Animations:** `style.animations`, 0 by default: so every frame is what the input made it, and the built-in
  look is the old one to the byte. At 1, lighting up (mouse or focus) fades in 0.1 s between the widget's colour
  and the lit one, and back the same way; a pressed widget gets a flash fading over 0.2 s (in place of the
  "spring", which would hardly show in a 565 pixel font); on a change of screen the panels slide in for 0.2 s by
  the direction (a modal window does not); notices slide out towards their edge. All of it by `input.dt`. The
  state is in `ui3` (one lit and one fading widget), not in the state table, because there is only one of each at
  a time.
- **Bar:** `ui3_bar(ui, key, x, y, w, h, fraction, color)` on `style.widget` (or the skin's widget frame); with a
  key the part lost stays in `style.trail` for `ui.trail_delay` (0.5 s), then drains at `trail_speed` (0.6 of the
  bar a second); what grows shows at once, and another loss restarts the wait. The trail is in the state table,
  under the key's ID.
- **Counter:** `ui3_counter(ui, icon, x, y, align, format, ...)`: an icon, a gap, shadowed text; the alignment is
  the left edge, the middle or the right edge; it returns its width.
- **Notices:** `ui3_notify` queues one (at most 4, a fifth pushes the oldest out, 96 bytes),
  `ui3_notices(ui, point, dx, dy, width)` stacks them in boxes from a point of the safe area inwards from the edge,
  for `ui.notice_time` (3 s).
- **Button hints:** `ui3_hint { icon, key, text }`: an icon, or a key name written in a small box, then the text;
  `ui3_hints(ui, hints, n, point, dx, dy)` in one line at a point of the safe area.
- **Key binding:** `ui3_binding(ui, label, key_name)`: the label on the left, the key's name on the right.
  `CONFIRM` or a click makes it wait (an ellipsis in place of the name; meanwhile the UI takes no actions and the
  mouse does not click); from the next frame it returns 1 while it waits, and the game sets the first key or button
  it sees, then calls `ui3_binding_done`. The key that started it is not bound. `CANCEL` or a click stops it
  (`BACK`), and if the widget is not called in a frame, the wait ends by itself.
- **Test:** `tests/test_hud.c` (74 checks): the events of every action, six frames without animations the same to
  the byte with any `dt`, the fade, the flash and the slide step by step, the bar and its trail frame by frame
  (draining, growing, restarting), counter, notices at every point, hints, binding, recorded and direct drawing in
  two bands (plain and skinned, with animation), 3000 random frames. The screenshot is `ui_hud.bmp`. In A3DSR's
  showcase the panels' sounds come from the event list (two sources of its own, tied to the listener, with no
  attenuation or reverb), at the top a HUD counts the bodies and the sounds, notices under it, button hints at the
  bottom.

## 11. Testing

- **Command list tests:** for a given input sequence, exactly these commands. Fast, and run without drawing.
- **Navigation tests:** walking a grid, a list, a modal window and the screen stack with directions; the focus
  can never land on an invisible or disabled widget.
- **Font tests:** UTF-8 decoding (broken bytes too), every built-in character is there, the measured width is the
  drawn width.
- **Pixel tests with a backend:** in the style of the first `test_ui.c`, and the byte-exact match of phase 0.
- **Robustness test:** random input over many thousand frames, with a small command list and table. Nothing may
  be written past an array, and nothing may hang.

## 12. Open questions (to be decided before the work)

1. **Name and prefix.** *Decided before phase 6:* the library is UI3DSR, the prefix `ui3_` (`UI3_` for constants
   and macros), the type of the UI `ui3`; in line with R3DSR's `r3_`, P3DSR's `p3_` and A3DSR's `a3_`.
2. **Colour format.** *Decided before phase 6:* RGB565 stays. The command has room (`reserved2`) for a 32-bit
   colour later, if a GPU or desktop backend needs one.
3. **Target machines.** The smallest machine (a 32-bit ARM at 320x240, say) sets the budget of the command list
   and the fonts.
4. **Touch.** *Decided in phase 3:* not now. There are the mouse, the wheel and keys/gamepad; scrolling by
   dragging and larger touch targets come when a game asks for them.
5. **Built-in fonts.** *Decided in phase 1:* two pixel fonts of its own (small and large). A smoothed font when a
   game asks; until then `make_font.py --ttf` gives any font.

## 13. Phases

At the end of every phase: the four users moved over, the tests green, and the documentation updated (until
phase 6 the UI chapter of the R3DSR manual, since then this repository's README).

| Phase | Contents | Done when |
|---|---|---|
| **0. Command list** ✔ | The core writes a command list, the R3DSR backend draws it; the old API unchanged | The pictures of the demos and the tests match the old ones to the byte |
| **1. Text** ✔ | UTF-8, the font format, proportional fonts, built-in fonts with accents, alignment, wrapping, outline | "Beállítások", "Kilépés", "Hangerő: 80%" come out right at two sizes |
| **2. Layout** ✔ | Virtual resolution, anchors, safe area, rows, grids, the ID stack, the state table | A menu designed for 640x360 is 3x and sharp on 1920x1080 |
| **3. Menus with a gamepad** ✔ | New input, repeat, spatial focus, screen stack, modal window, tabs, choice, a scrolling list, the description line | A whole menu (Main → Settings → tabs → back, quitting with a confirmation) can be walked with a gamepad alone |
| **4. Pictures and skins** ✔ | `r3_draw_image` in R3DSR, the picture widget, icon buttons, nine-slice frames, the skin in the style | The showcase's menu in a skin of its own, the built-in look unchanged |
| **5. HUD and life** ✔ | Bars, icons with counters, notices, button hints, key bindings, animations, the event list | A HUD and a menu with sounds (A3DSR) in the Win32 showcase |
| **6. Independence** ✔ | The core builds without R3DSR (with a plain framebuffer backend); a repository of its own | An example that draws a menu without R3DSR |

*Finished in phase 6 like this:*

- **A repository of its own:** UI3DSR (`ui3dsr.h/.c`, `ui3dsr_font.h`, the font tools), the prefix `ui3_`. R3DSR
  no longer has a UI: its demos, P3DSR's and A3DSR's take UI3DSR through FetchContent, after R3DSR.
- **The core knows only the size of the buffer:** `ui3_init(ui, width, height, scale)`; the `r3_context` is gone
  from `ui3`. Colours are made with `ui3_rgb565`, pictures come from a `ui3_texture` (2^n × 2^m RGB565 texels and
  an optional coverage byte each, the base level of an `r3_texture`, in the same field order).
- **Drawing at once through a function:** `ui3_draw_into(ui, draw, target)`. In place of `r3_fill_rect` and the
  pixel writes the core hands each command to `draw(target, command, text)` as it is made, with the line itself as
  the text of a `GLYPHS` command; recorded commands go to the same function from `ui3_render(ui, draw, target)`.
  The core makes the same commands in both modes, so drawing at once and recording still agree to the byte.
- **The framebuffer backend** (`ui3dsr_fb.h/.c`): `ui3_fb { pixels, width, height, stride, band_begin, band_end,
  blend_phase }`, `ui3_fb_init`, `ui3_fb_set_band`, `ui3_init_fb`, `ui3_fb_render`, `ui3_fb_draw`. Rectangles and
  pictures blend exactly as `r3_fill_rect` and `r3_draw_image` (the same 4×4 dither, `blend_phase` moving on
  before the band is cut), text is written solid.
- **The R3DSR backend** (`ui3dsr_r3dsr.h/.c`, the `ui3dsr::r3dsr` target, built only where `r3dsr::r3dsr` is):
  `ui3_init_r3dsr`, `ui3_r3dsr_render`, `ui3_r3dsr_draw`, `ui3_r3dsr_texture`. Rectangles go to `r3_fill_rect`,
  pictures to `r3_draw_image`, text to the framebuffer backend's glyph drawing over the context's buffer.
- **The tests** moved here and draw with the framebuffer backend; their eight screenshots are the same, to the
  byte, as R3DSR's were. `tests/test_r3dsr.c` holds the two backends to each other: a skinned, animated menu with
  a list of pictures, a modal window and a HUD, driven by random input for 1500 frames, drawn at once, recorded,
  and recorded in two bands, must give the same pixels and the same `blend_phase`. Changing one threshold of the
  framebuffer's dither makes it fail.
- **The example:** `examples/menu.c` draws a game's menus and HUD into a plain buffer, walked by pad actions alone:
  the main menu, Settings with its tabs, back, Quit with its question, and a HUD.

After this, for applications: text input (cursor, selection, the clipboard through the platform layer), tables,
tree views, menu bars, DPI. The command list, the fonts and the focus will be ready for them.

## 14. Risks

- **Byte-exactness of phase 0:** if the order of the old drawing and the command list do not match exactly, the
  pictures differ. Hence it came first, with the smallest change.
- **Spatial navigation in odd layouts:** with overlapping widgets or very different sizes. This needs a manual
  override (`ui3_nav_next(ui, direction, id)`).
- **API changes in the four users:** every breaking change has to be carried through the demos too, or the
  repositories drift apart.
- **Two backends drifting apart:** the framebuffer backend copies R3DSR's blending. If R3DSR's `r3_fill_rect` or
  `r3_draw_image` changes, `tests/test_r3dsr.c` shows it when UI3DSR's R3DSR commit is moved on.
- **Performance:** the command list is one more step. The UI's cost was not measured before phase 0; it should
  be measured in the showcase, averaged over 200 frames, as for the anti-aliasing.
