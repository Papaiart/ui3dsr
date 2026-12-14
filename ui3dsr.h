/*
 * UI3DSR user interface - https://github.com/Papaiart/ui3dsr
 * Copyright (c) 2026 PapaiArt. SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR LicenseRef-PapaiArt-Commercial (see LICENSE, COMMERCIAL.md)
 */
#ifndef UI3DSR_H
#define UI3DSR_H

/*
 * An immediate-mode UI for games: text, panels, buttons, checkboxes, sliders, choices, tabs, scrolling lists, modal
 * windows, a stack of screens and key bindings, and for a HUD bars, counters, notices and button hints. Nothing is
 * allocated and nothing is drawn here: the widgets, called every frame, answer at once and give drawing commands
 * (rectangles, lines of text, pictures) to a backend - a plain RGB565 framebuffer (ui3dsr_fb.h) or the R3DSR
 * renderer (ui3dsr_r3dsr.h) - or to your own.
 *
 *   ui3_fb_init(&fb, pixels, 640, 360);
 *   ui3_init_fb(&ui, &fb, 1);              (once: the UI draws into fb as it goes)
 *
 *   ui3_begin(&ui, &input);
 *   ui3_panel_begin(&ui, "Options", 20, 20, 160, 0);
 *   if (ui3_button(&ui, "Start")) start_game();
 *   ui3_checkbox(&ui, "Shadows", &shadows);
 *   ui3_slider(&ui, "Volume", &volume, 0.0f, 1.0f);
 *   ui3_panel_end(&ui);
 *   ui3_text(&ui, 4, 4, ui3_rgb565(255, 255, 0), "%d fps", fps);
 *   ui3_end(&ui);
 *
 * Mouse and keyboard / gamepad both work. The game turns its keys and buttons into actions (UI3_NAV_UP ...
 * UI3_NAV_TAB_NEXT); the directions move the focus to the nearest widget that way, CONFIRM presses it, left and
 * right change sliders, checkboxes and choices, CANCEL closes a modal window or goes back a screen. Moving the
 * mouse hides the focus; the next press only shows it again, where it was (after a click it is on the widget
 * clicked, and acts on it at once). A widget is
 * known by its label; two widgets with the same text in one panel tell themselves apart with a suffix that is not
 * shown, "Play##level2", or with ui3_push_id.
 *
 * Text is UTF-8. The two built-in fonts (ui3_font_small, ui3_font_large) are pixel fonts with ASCII,
 * Latin-1, Latin Extended-A, the typographic quotes and dashes, the bullet, the ellipsis and the euro, so
 * "Français" and "Größe" come out as written; tools/make_font.py turns a TrueType font into another.
 *
 * Layout: by default positions are buffer pixels. ui3_virtual(&ui, 640, 360) makes the UI think in a design
 * resolution instead, put on the buffer at the largest whole multiple that fits (1920 x 1080: 3x), centred: every
 * position and size given to the UI is then a design pixel. ui3_anchor places a box at one of nine points of the
 * safe area (the screen less a margin, 5% by default, for TVs); ui3_row and ui3_grid set widgets side by side.
 *
 * Drawing at once or recording: by default every widget hands its commands to the backend as it is called
 * (ui3_draw_into, or ui3_init_fb / ui3_init_r3dsr). Given a command list (ui3_record), the widgets write them into
 * it instead, and the backend draws the list (ui3_fb_render, ui3_r3dsr_render) - the same pixels, but whenever and
 * as often as you like: after the 3D scene, or once per band on several threads.
 *
 * Sound: the UI plays none. After ui3_end, ui.events lists what happened in the frame (the focus moved, a button
 * was pressed, a value changed, CANCEL went back, an action could do nothing), for the game to play its sounds by.
 * Animations (style.animations = 1) are off by default, so that every frame is what the input made it.
 */

#include <stddef.h>
#include <stdint.h>

/* ---- colours and textures ---- */

/* Colours are RGB565: 5 bits of red, 6 of green, 5 of blue. */
static inline uint16_t ui3_rgb565(int r, int g, int b)
{
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

/* An image for pictures, icons and skins: 2^width_bits x 2^height_bits RGB565 texels, rows top-down, with an optional
   coverage byte per texel (255 = solid). A rectangle of it may run past its edge: it wraps round. The same texels as
   an R3DSR texture's base level: ui3_r3dsr_texture makes one of an r3_texture. */
typedef struct {
    const uint16_t *texels;
    uint8_t width_bits, height_bits; /* at most 15 */
    const uint8_t *alpha;            /* same layout as texels; NULL = solid */
} ui3_texture;

/* ---- fonts ---- */

typedef struct {
    uint32_t codepoint;
    uint32_t bitmap;        /* where its rows begin in the font's bitmap, in bytes */
    uint8_t width, height;  /* of its ink, in font pixels; 0 for a space */
    int8_t x, y;            /* the ink's top left corner: x from the pen, y from the top of the line */
    uint8_t advance;        /* how far the pen moves on */
    uint8_t reserved;
} ui3_glyph;

typedef struct {
    const ui3_glyph *glyphs; /* sorted by codepoint */
    int glyph_count;
    const uint8_t *bitmap;     /* 1 bit a pixel, the leftmost the most significant; every row starts a new byte */
    int line_height;           /* from the top of one line to the top of the next */
    int baseline;              /* from the top of the line to the baseline */
    uint32_t fallback;         /* drawn for characters the font lacks and for broken UTF-8 */
} ui3_font;

/* Pixel fonts drawn for UI3DSR. Small: capitals 7 pixels high, lines of 11 (the default). Large, for titles and
   for high resolutions: capitals 8 pixels high, lines of 15. Both are proportional, with equally wide digits. */
extern const ui3_font ui3_font_small;
extern const ui3_font ui3_font_large;

/* The character that begins at text[*i], of `length` bytes in all, and *i moved past it. Broken UTF-8 (a stray
   or missing continuation byte, an overlong form, a surrogate, past U+10FFFF) gives U+FFFD and moves one byte;
   nothing past `length` is read. */
uint32_t ui3_utf8_next(const char *text, size_t length, size_t *i);
/* The glyph of character c in font, or of its fallback; NULL only if the font has neither. */
const ui3_glyph *ui3_font_glyph(const ui3_font *font, uint32_t c);

/* ---- input, style and commands ---- */

/* The actions of ui3_input.pressed and .held: the game binds its keys and pad buttons to them. */
enum {
    UI3_NAV_UP = 1, UI3_NAV_DOWN = 2, UI3_NAV_LEFT = 4, UI3_NAV_RIGHT = 8,
    UI3_NAV_CONFIRM = 16, UI3_NAV_CANCEL = 32, UI3_NAV_TAB_PREV = 64, UI3_NAV_TAB_NEXT = 128
};

typedef struct {
    int pointer_x, pointer_y; /* the mouse, in buffer pixels; outside the buffer (-1, -1) when there is none */
    int pointer_down;         /* its primary button is held */
    int scroll;               /* wheel clicks this frame; positive moves a list on, towards its end */
    uint32_t pressed;         /* actions that went down this frame - once, not the platform's key repeats */
    uint32_t held;            /* actions held down now: a direction held repeats (ui3.repeat_delay, _interval) */
    float dt;                 /* seconds since the last frame, for the repeat */
} ui3_input;

typedef enum { UI3_LEFT, UI3_CENTER, UI3_RIGHT } ui3_align;
typedef enum { UI3_PLAIN, UI3_SHADOW, UI3_OUTLINE } ui3_edge;

/* A picture: a rectangle of a texture, in texels - an icon in an atlas, say. w or h 0: the whole texture. Drawn at
   its size times the UI's scale unless told otherwise, so pixel art stays sharp. */
typedef struct {
    const ui3_texture *texture;
    int x, y, w, h;
} ui3_picture;

/* A nine-slice frame: a picture and how many texels of each edge do not stretch. The corners keep their size (times
   the scale), the edges stretch along, the middle both ways; a frame smaller than its corners shrinks them. */
typedef struct {
    ui3_picture picture;
    uint8_t left, top, right, bottom;
} ui3_frame;

/* A skin: pictures in place of the style's colours. Each part is optional - one without a texture is drawn in the
   style's colour as before - and drawn untinted (a panel with style.panel_alpha). */
typedef struct {
    ui3_frame panel, title;                    /* a panel's background with its border (its left, right and
                                                    bottom edges keep the contents in, where they are wider than
                                                    the padding); its title bar */
    ui3_frame widget, widget_hot, widget_held; /* buttons, boxes, slider tracks, choices, tabs: idle, lit, held */
    ui3_frame selected;                        /* the chosen tab */
    ui3_frame fill;                            /* what a slider or a progress bar has filled; a list's thumb */
    ui3_frame focus;                           /* around the focused widget, in place of the outline; its middle
                                                    is left out, so the widget shows through */
    ui3_picture check;                         /* in a checked box, in its middle */
} ui3_skin;

typedef struct {
    uint16_t text, text_dim, title_text, text_shadow;
    uint16_t panel, title, border;
    uint16_t widget, widget_hot, widget_held, accent, focus;
    uint8_t panel_alpha; /* 255 = solid panels */
    uint16_t dim;         /* laid over the screen behind a modal window, */
    uint8_t dim_alpha;    /* this opaque */
    int padding, spacing; /* in font pixels: multiplied by the scale */
    const ui3_font *font, *title_font; /* widgets and free text; panel titles. NULL: ui3_font_small */
    ui3_align label_align; /* of ui3_label in its line or cell */
    const ui3_skin *skin;  /* NULL: colours only */
    uint16_t trail;          /* ui3_bar: what was just lost, until it drains away */
    /* 1: a widget lighting up fades in and out (0.1 s), a pressed one flashes, the panels of a new screen slide in
       (0.2 s), notices slide in and out. 0 (the default): none; every frame is what the input made it. */
    int animations;
} ui3_style;

/* How ui3_print sets text. All zeros is a valid start: the style's font at the UI's scale, black, left
   aligned, no wrapping, no edge. */
typedef struct {
    const ui3_font *font; /* NULL: style.font */
    int scale;              /* font pixel size in UI pixels; 0: the UI's */
    uint16_t color;
    uint16_t edge_color;
    ui3_edge edge;        /* SHADOW: one font pixel down and right. OUTLINE: one font pixel all round */
    ui3_align align;      /* of every line: within `width`, or around x when width is 0 (CENTER: x is the
                               middle, RIGHT: x is the right edge) */
    int width;              /* in UI pixels; > 0: lines break between words to fit (inside a word only if it
                               alone is wider) */
    int limit;              /* 1: only the first `characters` characters are drawn, the lines broken and aligned
                               as for the whole text, so a word being typed out does not jump to the next line */
    int characters;
} ui3_text_style;

/* One drawing command of a recorded frame. */
typedef enum { UI3_RECT, UI3_GLYPHS, UI3_IMAGE } ui3_command_type;

typedef struct {
    uint8_t type;           /* ui3_command_type */
    uint8_t alpha;          /* RECT, IMAGE: 255 = solid */
    uint8_t scale;          /* GLYPHS: font pixel size */
    uint8_t reserved;
    uint16_t color, reserved2; /* IMAGE: the tint */
    int32_t x, y, w, h;     /* RECT: the rectangle, clipped already. GLYPHS: the pen at the top of the line, and in
                               w the x that no character may cross (h is not used). IMAGE: where it is stretched to */
    uint32_t text, length;  /* GLYPHS: one line of UTF-8: the text given with the command, from byte `text` on */
    int32_t clip_top, clip_bottom; /* GLYPHS, IMAGE: the rows it may draw, clip_top to clip_bottom - 1 (a list's box) */
    const ui3_font *font; /* GLYPHS */
    const ui3_texture *texture; /* IMAGE: the texels sx, sy, sw x sh of it, stretched over x, y, w x h */
    int32_t sx, sy, sw, sh;
} ui3_command;

/* What a backend draws a command with: target is the backend's (a ui3_fb, an r3_context), text the characters of
   GLYPHS commands (the recorded list's text buffer, or the line itself when drawing at once). The pixels a command
   gives - RECT and IMAGE blended with an ordered dither, GLYPHS written solid - are spelled out in ui3dsr_fb.c. */
typedef void (*ui3_draw_fn)(void *target, const ui3_command *command, const char *text);

/* What the UI remembers of a widget or panel from one frame to the next, kept by ID in a small table (ui3_slots).
   A slot not used in the last frame may be given to another ID. */
typedef struct {
    uint32_t id;        /* 0: never used */
    uint32_t frame;     /* the frame it was last used in */
    int32_t size[2];    /* what was measured: a panel's width and height, in buffer pixels */
    float value[4];     /* for animations and scrolling (later phases) */
} ui3_slot;

/* What happened in a frame, for the game's sounds: ui.events after ui3_end. */
typedef enum {
    UI3_EVENT_FOCUS,   /* the keys or the pad moved the focus to another widget */
    UI3_EVENT_HOVER,   /* the mouse came onto another widget */
    UI3_EVENT_PRESS,   /* a button was pressed; a key binding began to wait */
    UI3_EVENT_CHANGE,  /* a checkbox, slider, choice, tab or key binding changed */
    UI3_EVENT_BACK,    /* CANCEL closed a window, went back a screen or stopped a key binding waiting */
    UI3_EVENT_BLOCKED  /* an action that did nothing: a slider or choice at its end, a direction with nowhere to
                            go, CANCEL on the first screen */
} ui3_event_type;

typedef struct {
    uint32_t type;      /* ui3_event_type */
    uint32_t id;        /* the widget's ID; 0 for tabs, and for CANCEL the window or nothing */
} ui3_event;

/* A button hint of ui3_hints: the game's picture of the button (icon), or else a key's name in a box, then what
   it does. */
typedef struct {
    const ui3_picture *icon;
    const char *key;
    const char *text;
} ui3_hint;

/* The nine points of ui3_anchor: the row is anchor / 3, the column anchor % 3. */
typedef enum {
    UI3_TOP_LEFT, UI3_TOP_CENTER, UI3_TOP_RIGHT,
    UI3_MIDDLE_LEFT, UI3_MIDDLE_CENTER, UI3_MIDDLE_RIGHT,
    UI3_BOTTOM_LEFT, UI3_BOTTOM_CENTER, UI3_BOTTOM_RIGHT
} ui3_anchor_point;

#define UI3_FORMAT_BYTES 1024 /* the longest formatted text, the terminating zero included */
#define UI3_BUILT_IN_SLOTS 16 /* the slot table used until ui3_slots gives another */
#define UI3_MAX_COLUMNS 16    /* cells of a row or grid line; more are cut to this */
#define UI3_ID_DEPTH 16       /* ui3_push_id levels that count; deeper ones are kept apart no more */
#define UI3_MAX_FOCUSABLE 128 /* widgets a frame the focus can reach; past that, counted in dropped_focusables */
#define UI3_SCREEN_DEPTH 8    /* ui3_screen_push levels; deeper pushes replace the top */
#define UI3_DESCRIPTION_BYTES 256 /* the longest ui3_describe text kept, the terminating zero included */
#define UI3_MAX_EVENTS 16     /* a frame's events; past that, counted in dropped_events */
#define UI3_MAX_NOTICES 4     /* notices shown at once; a fifth pushes the oldest out */
#define UI3_NOTICE_BYTES 96   /* the longest notice kept, the terminating zero included */

/* A widget the focus can move to, as the frame placed it: in buffer pixels. */
typedef struct {
    uint32_t id, scope;     /* scope: the modal window it is in, 0 for the screen */
    int32_t x, y, w, h;
    uint32_t flags;         /* UI3_FOCUS_ */
} ui3_focusable;

enum { UI3_FOCUS_HORIZONTAL = 1, /* left and right change it rather than move the focus */
       UI3_FOCUS_DEFAULT = 2 };  /* takes the focus when its screen or window opens */

typedef struct {
    int width, height;     /* the buffer's, in pixels: set by ui3_init; change them if it changes */
    ui3_draw_fn draw;      /* drawing at once (ui3_draw_into): through draw(target, ...) */
    void *target;
    ui3_style style;
    int scale; /* font pixel size: 1 = the font as drawn, 2 = every pixel 2 x 2, ... (scale x unit at most 255) */
    ui3_input input;
    uint32_t nav;          /* this frame's actions: input.pressed and the repeats of held directions */
    float repeat_delay, repeat_interval; /* a held direction repeats after 0.4 s, then every 0.08 s */
    float repeat_time[4];  /* of up, down, left, right: until the next repeat */
    int pointer_was_down, pointer_pressed, pointer_released, last_pointer_x, last_pointer_y;
    uint32_t held;         /* the widget the mouse went down on, until it comes up */
    uint32_t focus;        /* the keyboard / pad focus: a widget's ID, 0 = none */
    int navigating;        /* keys or the pad were used last: the focus is shown; the mouse moving hides it */
    int focus_clicked;     /* the focus was put by a click, not left hidden by keys */
    /* the widgets the focus can reach: this frame's and last frame's (where the directions look) */
    ui3_focusable focusables[2][UI3_MAX_FOCUSABLE];
    int focusable_count[2], this_frame; /* focusables[this_frame] is being filled */
    int dropped_focusables;
    uint32_t next_flags;   /* ui3_default_focus for the next widget */
    const char *next_description;
    char description[UI3_DESCRIPTION_BYTES]; /* of the widget focused or under the mouse this frame */
    /* screens and the modal window */
    struct { int screen; uint32_t focus; } screens[UI3_SCREEN_DEPTH];
    int screen_depth, screen_changed;
    uint32_t modal, modal_at_begin, modal_return; /* the open window; open when the frame began; focus to return to */
    int in_modal;
    /* what widgets may draw into (a list's box), in buffer pixels; clip_w < 0: all of the buffer */
    int clip_x, clip_y, clip_w, clip_h;
    /* the list being filled */
    int in_list, list_slot, list_x, list_y, list_w, list_h, list_scroll, list_follow, list_top, list_bar;
    int inner_x, inner_width, saved_inner_x, saved_inner_width, saved_clip[4];
    /* the view, worked out from the buffer's size by ui3_virtual and ui3_begin */
    int virtual_width, virtual_height; /* 0: positions are buffer pixels */
    int unit;              /* buffer pixels to a UI pixel: 1, or the whole multiple of the virtual resolution */
    int origin_x, origin_y; /* where the UI's (0, 0) is in the buffer */
    int safe_percent;      /* the margin left free on every side of the screen for ui3_anchor; 5 by default */
    /* the panel being filled, and how its widgets are laid out */
    int in_panel;
    uint32_t panel_id;
    int panel_x, panel_y, panel_width, cursor_y, panel_slot; /* inner_x, inner_width: where widgets go */
    int columns, column, repeat, cell_height, line_height; /* columns 0: one widget a line */
    int cell_x[UI3_MAX_COLUMNS], cell_width[UI3_MAX_COLUMNS];
    /* IDs: the ui3_push_id stack and a ui3_next_id waiting for its widget */
    uint32_t id_stack[UI3_ID_DEPTH];
    int id_depth;
    uint32_t next_key;
    /* the slot table: the caller's (ui3_slots), or the one built in */
    ui3_slot *slots;
    int slot_count;
    ui3_slot built_in_slots[UI3_BUILT_IN_SLOTS];
    uint32_t frame;
    int dropped_slots;     /* this frame's IDs that found the table full: a panel of height 0 draws no background */
    /* recording (ui3_record): the frame's commands, from ui3_begin on; NULL commands = draw at once */
    ui3_command *commands;
    int command_count, command_capacity;
    char *text;
    uint32_t text_count, text_capacity;
    int dropped_commands;  /* this frame's commands that did not fit, in either list */
    /* what happened this frame, filled from ui3_begin to ui3_end */
    ui3_event events[UI3_MAX_EVENTS];
    int event_count, dropped_events;
    float dt;              /* input.dt, made safe: 0 for NaN, negative or absurd values */
    uint32_t hover_now, hover_last; /* the widget under the mouse this frame and last */
    /* animations: the widget lit (fading in) and the one before it (fading out), a flash, the screen's slide */
    uint32_t lit_now, lit_id, faded_id, flash_id;
    float lit_level, faded_level, flash, slide;
    int slide_dir;
    /* notices (ui3_notify): the oldest first, each shown for notice_time seconds (3) */
    struct { char text[UI3_NOTICE_BYTES]; float age; } notices[UI3_MAX_NOTICES];
    int notice_count;
    float notice_time;
    /* ui3_bar: what was lost stays trail_delay seconds (0.5), then drains at trail_speed (0.6 of the bar) a second */
    float trail_delay, trail_speed;
    /* the key binding waiting for a key, and the frame it began in */
    uint32_t binding, binding_frame;
    int binding_seen;
} ui3;

/* A UI for a buffer of width x height pixels; scale is the font pixel size (1: as drawn). It draws nothing until it
   is given a backend: ui3_draw_into (or ui3_init_fb, ui3_init_r3dsr), or a list to record into. The UI keeps the
   size: when the buffer is resized, set ui->width and ui->height before the next ui3_begin (ui3_init again would
   also forget the focus, the panels' heights and the screens). */
void ui3_init(ui3 *ui, int width, int height, int scale);
/* Every widget from now on hands its commands to draw(target, command, text) as it is called. NULL: none. */
void ui3_draw_into(ui3 *ui, ui3_draw_fn draw, void *target);
void ui3_begin(ui3 *ui, const ui3_input *input);
void ui3_end(ui3 *ui);

/* How many of this frame's events (ui.events, after ui3_end) are of `type`. */
int ui3_event_count(const ui3 *ui, ui3_event_type type);

/* ---- layout ---- */

/* From now on positions and sizes are pixels of a width x height design, drawn at the largest whole multiple that
   fits the buffer (at least 1) and centred; what is left over is a border the UI does not touch. The fonts grow
   with it. 0, 0: buffer pixels again. Mouse positions stay buffer pixels. */
void ui3_virtual(ui3 *ui, int width, int height);
/* The safe area, in UI pixels: the whole buffer less safe_percent on every side (not only the virtual screen, so
   that a HUD sits in the corners of a wide screen too). */
void ui3_safe_area(const ui3 *ui, int *x, int *y, int *width, int *height);
/* The top left corner for a width x height box at a point of the safe area, moved by dx, dy. */
void ui3_anchor(const ui3 *ui, ui3_anchor_point point, int width, int height, int dx, int dy, int *x, int *y);

/* The next `columns` widgets of the panel side by side, in cells of the panel's width less the spacing between
   them. widths[i] > 0: UI pixels; < 0: a share of what the fixed cells leave (-1, -2: one part, two parts);
   widths NULL: all equal. Then one widget a line again. */
void ui3_row(ui3 *ui, int columns, const int *widths);
/* Widgets in a grid until ui3_column or the panel's end: `columns` to a line, cells cell_width x cell_height
   (0: equal shares of the panel's width; the height of a widget row). */
void ui3_grid(ui3 *ui, int columns, int cell_width, int cell_height);
void ui3_column(ui3 *ui); /* back to one widget a line */

/* ---- focus, screens and windows ---- */

/* The next widget takes the focus when its screen or modal window opens (else the first one does). */
void ui3_default_focus(ui3 *ui);
/* A line describing the next widget; ui3_description gives the one of the widget focused (or under the mouse)
   this frame, "" if none: call it after the widgets and draw it where you like. */
void ui3_describe(ui3 *ui, const char *text);
const char *ui3_description(const ui3 *ui);

/* A stack of screens, by numbers of the game's: draw the widgets of ui3_screen's. A push or pop takes effect at
   once; the focus a screen had is given back when it is on top again. CANCEL pops, down to the first screen. */
void ui3_screen_push(ui3 *ui, int screen);
void ui3_screen_pop(ui3 *ui);
int ui3_screen(const ui3 *ui); /* 0 before the first push */

/* A modal window, known by its label ("Quit##quit"): ui3_modal_open opens it; every frame after the screen's
   widgets, if (ui3_modal_begin(ui, label, width)) { widgets; ui3_modal_end(ui); }. While it is open the screen
   behind is dimmed and deaf, the focus stays in the window, and CANCEL or ui3_modal_close closes it; the focus
   goes back to where it was. width in UI pixels; the window is centred on the screen. */
void ui3_modal_open(ui3 *ui, const char *label);
void ui3_modal_close(ui3 *ui);
int ui3_modal_begin(ui3 *ui, const char *label, int width);
void ui3_modal_end(ui3 *ui);

/* ---- IDs and remembered state ---- */

/* Widgets are known by their label within their panel. Inside push_id / pop_id they are also known by the values
   pushed, so a list of fifty "Drop" buttons needs no "##" suffixes. ui3_begin empties the stack. */
void ui3_push_id(ui3 *ui, int value);
void ui3_pop_id(ui3 *ui);
/* The next widget is known by `key`, not by its label: a translated label may then change freely. */
void ui3_next_id(ui3 *ui, const char *key);
/* The slot table, count slots (cleared here): one per panel, with room to spare. NULL: the 16 built in. */
void ui3_slots(ui3 *ui, ui3_slot *slots, int count);

/* Records from now on into commands (capacity of them) and text (text_capacity bytes, the characters of the
   GLYPHS commands); every ui3_begin starts the list again. Commands that do not fit are left out and counted in
   dropped_commands. commands NULL: draw at once again. A menu takes a few hundred commands and a few KB of text.
   A backend draws the list (ui3_fb_render, ui3_r3dsr_render), once or once per band on several threads; the pixels
   are those the widgets would have drawn at once. */
void ui3_record(ui3 *ui, ui3_command *commands, int capacity, char *text, uint32_t text_capacity);
/* Hands the recorded commands to draw(target, ...), in order: what the backends' render functions do. */
void ui3_render(const ui3 *ui, ui3_draw_fn draw, void *target);

/* In UI pixels. height 0 fits the panel to what was in it last frame (so the very first frame draws no background;
   the height is kept in the slot table). */
void ui3_panel_begin(ui3 *ui, const char *title, int x, int y, int width, int height);
void ui3_panel_end(ui3 *ui);

/* Widgets go into the open panel, one under the other, or as ui3_row and ui3_grid set them. In a cell a
   widget is as high as the cell, bars and lines keep their thickness in its middle, and text is centred upright. */
void ui3_label(ui3 *ui, const char *format, ...);
int ui3_button(ui3 *ui, const char *label);                    /* 1 when pressed */
int ui3_button_icon(ui3 *ui, const ui3_picture *icon, const char *label); /* the icon before the label */
int ui3_checkbox(ui3 *ui, const char *label, int *value);      /* 1 when changed */
int ui3_slider(ui3 *ui, const char *label, float *value, float min, float max); /* 1 when changed */
int ui3_slider_int(ui3 *ui, const char *label, int *value, int min, int max); /* steps of 1; 1 when changed */
/* label  < option >: left and right (or a click on either half) step through the options, CONFIRM moves to the
   next and wraps. 1 when changed. */
int ui3_choice(ui3 *ui, const char *label, const char *const *options, int count, int *index);
/* A row of tabs: TAB_PREV and TAB_NEXT (shoulder buttons) or a click choose one. 1 when changed. */
int ui3_tabs(ui3 *ui, const char *const *labels, int count, int *selected);
/* The widgets between list_begin and list_end scroll in a box `height` UI pixels high: the wheel scrolls it, the
   focus moving in it keeps the focused widget in view, a bar on the right shows where it is. Not nested. */
void ui3_list_begin(ui3 *ui, const char *name, int height);
void ui3_list_end(ui3 *ui);
void ui3_progress(ui3 *ui, float fraction);
/* A picture in the panel, `width` x `height` UI pixels; 0 for both: its size times the scale; 0 for one: as the other
   keeps it in proportion. Narrowed to the line if wider; placed in it as style.label_align says. */
void ui3_image(ui3 *ui, const ui3_picture *picture, int width, int height);
void ui3_separator(ui3 *ui);
/* A key binding: label on the left, key_name on the right. CONFIRM or a click makes it wait for a key (it shows
   "..." and the UI takes no actions); from the next frame on it returns 1 while it waits, and the game gives it
   the next key or button it sees: set the binding, then ui3_binding_done. CANCEL or a click stops the wait. */
int ui3_binding(ui3 *ui, const char *label, const char *key_name);
void ui3_binding_done(ui3 *ui);

/* Free text anywhere (HUD), x and y its top left corner in UI pixels, with a one-pixel shadow when style.text_shadow differs
   from the colour. "\n" starts a new line; the formatted text is cut at UI3_FORMAT_BYTES - 1 bytes. */
void ui3_text(ui3 *ui, int x, int y, uint16_t color, const char *format, ...);
/* Free text set as `style` says: font, size, alignment, wrapping, shadow or outline. */
void ui3_print(ui3 *ui, int x, int y, const ui3_text_style *style, const char *format, ...);

/* A picture or a nine-slice frame anywhere (a HUD), at x, y in UI pixels, width x height (a picture: 0 as in
   ui3_image). tint multiplies the picture's colours: 0xFFFF leaves them. */
void ui3_draw_picture(ui3 *ui, const ui3_picture *picture, int x, int y, int width, int height, uint16_t tint);
void ui3_draw_frame(ui3 *ui, const ui3_frame *frame, int x, int y, int width, int height);

/* ---- HUD ---- */

/* A bar at x, y, width x height UI pixels, filled `fraction` (0..1) in `color` on style.widget (the skin's widget
   frame, the fill inside its edges). Given a key, what the fraction loses stays in style.trail for a moment and
   then drains (ui.trail_delay, trail_speed); what it gains shows at once. NULL: no trail. */
void ui3_bar(ui3 *ui, const char *key, int x, int y, int width, int height, float fraction, uint16_t color);
/* An icon and a text after it ("x 24"), at x, y in UI pixels: x is its left edge, its middle or its right edge as
   align says. Returns its width in UI pixels. The icon may be NULL. */
int ui3_counter(ui3 *ui, const ui3_picture *icon, int x, int y, ui3_align align, const char *format, ...);
/* A notice, shown for ui.notice_time seconds by ui3_notices; a fifth pushes the oldest out. */
void ui3_notify(ui3 *ui, const char *format, ...);
/* The notices, each in a box `width` UI pixels wide, stacked from a point of the safe area (moved by dx, dy, as
   ui3_anchor does) away from its edge. */
void ui3_notices(ui3 *ui, ui3_anchor_point point, int dx, int dy, int width);
/* A line of button hints ("A Choose   B Back") at a point of the safe area, moved by dx, dy. */
void ui3_hints(ui3 *ui, const ui3_hint *hints, int count, ui3_anchor_point point, int dx, int dy);

/* The size ui3_print gives text, in UI pixels (the edge not counted): the widest line, to the right edge of its last ink,
   and the lines times the line height. */
void ui3_text_size(const ui3 *ui, const ui3_text_style *style, const char *text, int *width, int *height);
int ui3_text_width(const ui3 *ui, const char *text); /* in style.font, of the whole string, "##" included */
int ui3_line_height(const ui3 *ui);                  /* of style.font */

#endif
