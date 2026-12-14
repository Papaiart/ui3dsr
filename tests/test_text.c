/*
 * UI3DSR user interface - https://github.com/Papaiart/ui3dsr
 * Copyright (c) 2026 PapaiArt. SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 OR LicenseRef-PapaiArt-Commercial (see LICENSE, COMMERCIAL.md)
 */
/*
 * Tests for the UI's text: UTF-8 decoding, the built-in fonts, measuring, wrapping, alignment, shadow and outline,
 * random text drawn at once and recorded, and screenshots (ui_font.bmp, ui_text.bmp) to read.
 *
 *   test_text <output folder>
 */
#include "ui3dsr.h"
#include "test_util.h"

#define W 640
#define H 400

static uint16_t color[W * H];
static ui3_fb ctx;
static ui3 ui;

static void reset_buffer(void)
{
    ui3_fb_init(&ctx, color, W, H);
    fb_clear(&ctx, 0x0000);
    ui3_init_fb(&ui, &ctx, 1);
}

static const uint32_t punctuation[] = { 0x2013, 0x2014, 0x2018, 0x2019, 0x201A, 0x201C, 0x201D, 0x201E, 0x2022, 0x2026,
                                        0x20AC, 0x2039, 0x203A };

static const ui3_glyph *exact_glyph(const ui3_font *font, uint32_t c)
{
    for (int i = 0; i < font->glyph_count; i++)
        if (font->glyphs[i].codepoint == c) return &font->glyphs[i];
    return NULL;
}

static size_t encode(uint32_t c, char *out)
{
    if (c < 0x80) { out[0] = (char)c; return 1; }
    if (c < 0x800) { out[0] = (char)(0xC0 | c >> 6); out[1] = (char)(0x80 | (c & 63)); return 2; }
    out[0] = (char)(0xE0 | c >> 12); out[1] = (char)(0x80 | ((c >> 6) & 63)); out[2] = (char)(0x80 | (c & 63));
    return 3;
}

typedef struct { int x0, y0, x1, y1, count; } box; /* x1, y1 one past the last */

static box ink_box(uint16_t ink)
{
    box b = { W, H, 0, 0, 0 };
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            if (color[y * W + x] == ink) {
                if (x < b.x0) b.x0 = x;
                if (y < b.y0) b.y0 = y;
                if (x + 1 > b.x1) b.x1 = x + 1;
                if (y + 1 > b.y1) b.y1 = y + 1;
                b.count++;
            }
    return b;
}

static ui3_text_style plain(const ui3_font *font, int scale, uint16_t c)
{
    ui3_text_style ts;
    memset(&ts, 0, sizeof ts);
    ts.font = font;
    ts.scale = scale;
    ts.color = c;
    return ts;
}

/* ---- UTF-8 ---- */

static void test_utf8(void)
{
    static const struct { const char *bytes; size_t length; uint32_t first; size_t moved; const char *what; } cases[] = {
        { "A", 1, 'A', 1, "ASCII" },
        { "\xC3\xA1", 2, 0xE1, 2, "two bytes (a acute)" },
        { "\xC5\x91", 2, 0x151, 2, "two bytes (o double acute)" },
        { "\xE2\x82\xAC", 3, 0x20AC, 3, "three bytes (euro)" },
        { "\xF0\x9F\x98\x80", 4, 0x1F600, 4, "four bytes" },
        { "\xF4\x8F\xBF\xBF", 4, 0x10FFFF, 4, "the last code point" },
        { "\x80", 1, 0xFFFD, 1, "a stray continuation byte" },
        { "\xC0\x80", 2, 0xFFFD, 1, "overlong two-byte NUL" },
        { "\xC1\xBF", 2, 0xFFFD, 1, "overlong C1" },
        { "\xE0\x80\x80", 3, 0xFFFD, 1, "overlong three bytes" },
        { "\xF0\x80\x80\x80", 4, 0xFFFD, 1, "overlong four bytes" },
        { "\xED\xA0\x80", 3, 0xFFFD, 1, "a surrogate" },
        { "\xF4\x90\x80\x80", 4, 0xFFFD, 1, "past U+10FFFF" },
        { "\xF5\x80\x80\x80", 4, 0xFFFD, 1, "F5" },
        { "\xFF", 1, 0xFFFD, 1, "FF" },
        { "\xC3", 1, 0xFFFD, 1, "cut after the lead byte" },
        { "\xE2\x82", 2, 0xFFFD, 1, "cut in the middle" },
        { "\xC3" "A", 2, 0xFFFD, 1, "a lead byte followed by ASCII" },
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        /* a copy with nothing readable after it: reading past `length` would be caught by AddressSanitizer */
        char *copy = (char *)malloc(cases[i].length);
        memcpy(copy, cases[i].bytes, cases[i].length);
        size_t at = 0;
        uint32_t c = ui3_utf8_next(copy, cases[i].length, &at);
        CHECK(c == cases[i].first && at == cases[i].moved, "%s: U+%04X after %u bytes", cases[i].what, (unsigned)c, (unsigned)at);
        free(copy);
    }
    /* after a broken byte the next character is read whole */
    const char *mixed = "\xC3" "A\xC5\x91";
    size_t at = 0;
    uint32_t a = ui3_utf8_next(mixed, 4, &at), b = ui3_utf8_next(mixed, 4, &at), c = ui3_utf8_next(mixed, 4, &at);
    CHECK(a == 0xFFFD && b == 'A' && c == 0x151 && at == 4, "resynchronised after a broken lead byte");
}

/* ---- the built-in fonts ---- */

static void check_font(const ui3_font *font, const char *name)
{
    int sorted = 1, boxed = 1, ink = 1, have = 1;
    for (int i = 0; i < font->glyph_count; i++) {
        const ui3_glyph *g = &font->glyphs[i];
        if (i > 0 && g->codepoint <= font->glyphs[i - 1].codepoint) sorted = 0;
        if (g->y < 0 || g->y + g->height > font->line_height || g->x < 0 || g->x + g->width > g->advance + 2) {
            boxed = 0;
            printf("  %s U+%04X: box %d,%d %dx%d, advance %d\n", name, (unsigned)g->codepoint, g->x, g->y, g->width, g->height, g->advance);
        }
        int lit = 0;
        for (int b = 0; b < g->height * ((g->width + 7) / 8); b++) lit |= font->bitmap[g->bitmap + b];
        int blank = g->codepoint == ' ' || g->codepoint == 0xA0 || g->codepoint == 0xAD;
        if (!blank && !lit) { ink = 0; printf("  %s U+%04X has no ink\n", name, (unsigned)g->codepoint); }
    }
    for (uint32_t c = 0x20; c < 0x180; c++) {
        if (c >= 0x7F && c < 0xA0) continue;
        if (!exact_glyph(font, c)) { have = 0; printf("  %s lacks U+%04X\n", name, (unsigned)c); }
    }
    for (size_t i = 0; i < sizeof punctuation / sizeof *punctuation; i++)
        if (!exact_glyph(font, punctuation[i])) { have = 0; printf("  %s lacks U+%04X\n", name, (unsigned)punctuation[i]); }
    CHECK(sorted, "%s: glyphs sorted by codepoint, no duplicates", name);
    CHECK(boxed, "%s: every glyph inside its line", name);
    CHECK(ink, "%s: every visible character has ink", name);
    CHECK(have, "%s: ASCII, Latin-1, Latin Extended-A and the punctuation are all there", name);
    CHECK(exact_glyph(font, font->fallback) != NULL, "%s: the fallback exists", name);
    int digits = 1;
    for (int d = '1'; d <= '9'; d++) digits &= exact_glyph(font, (uint32_t)d)->advance == exact_glyph(font, '0')->advance;
    CHECK(digits, "%s: digits are equally wide, so numbers do not jitter", name);
}

/* An accented letter is its base letter with ink above (or below), and different from its neighbours. */
static void test_accents(void)
{
    const ui3_font *fonts[2] = { &ui3_font_small, &ui3_font_large };
    for (int f = 0; f < 2; f++) {
        const ui3_font *font = fonts[f];
        static const struct { const char *base, *accented; } pairs[] = {
            { "A", "\xC3\x81" }, { "o", "\xC5\x91" }, { "u", "\xC5\xB1" }, { "O", "\xC5\x90" }, { "e", "\xC3\xA9" },
            { "c", "\xC3\xA7" }, { "a", "\xC4\x85" }, { "z", "\xC5\xBE" },
            { "\xC4\xB1", "\xC3\xAD" }, /* i acute is the dotless i with an acute */
        };
        int ok = 1;
        for (size_t i = 0; i < sizeof pairs / sizeof *pairs; i++) {
            ui3_text_style ts = plain(font, 1, 0xFFFF);
            reset_buffer();
            ui3_print(&ui, 10, 10, &ts, "%s", pairs[i].base);
            box base = ink_box(0xFFFF);
            reset_buffer();
            ui3_print(&ui, 10, 10, &ts, "%s", pairs[i].accented);
            box accented = ink_box(0xFFFF);
            int above = accented.y0 < base.y0, below = accented.y1 > base.y1;
            if (!(above || below) || accented.count <= base.count) {
                ok = 0;
                printf("  font %d: %s is not %s with a mark\n", f, pairs[i].accented, pairs[i].base);
            }
        }
        CHECK(ok, "font %d: accented letters carry their marks", f);
        /* o, o diaeresis, o double acute: three different pictures */
        ui3_text_style ts = plain(font, 1, 0xFFFF);
        reset_buffer();
        ui3_print(&ui, 0, 0, &ts, "o");
        ui3_print(&ui, 0, 40, &ts, "\xC3\xB6");
        ui3_print(&ui, 0, 80, &ts, "\xC5\x91");
        int differ_od = 0, differ_dd = 0;
        for (int y = 0; y < 30; y++)
            for (int x = 0; x < 20; x++) {
                differ_od |= color[y * W + x] != color[(y + 40) * W + x];
                differ_dd |= color[(y + 40) * W + x] != color[(y + 80) * W + x];
            }
        CHECK(differ_od && differ_dd, "font %d: o, \xC3\xB6 and \xC5\x91 are three different glyphs", f);
    }
}

/* The phase's test: these come out whole, in both fonts, at two sizes, measured as drawn. */
static void test_measure(void)
{
    static const char *texts[] = { "Be\xC3\xA1ll\xC3\xADt\xC3\xA1sok", "Kil\xC3\xA9p\xC3\xA9s", "Hanger\xC5\x91: 80%" };
    const ui3_font *fonts[2] = { &ui3_font_small, &ui3_font_large };
    for (int f = 0; f < 2; f++)
        for (int k = 1; k <= 2; k++)
            for (int t = 0; t < 3; t++) {
                const char *text = texts[t];
                int whole = 1;
                for (size_t i = 0, n = strlen(text); i < n;) {
                    uint32_t c = ui3_utf8_next(text, n, &i);
                    if (!exact_glyph(fonts[f], c)) whole = 0;
                }
                ui3_text_style ts = plain(fonts[f], k, 0xFFFF);
                reset_buffer();
                ui3_print(&ui, 20, 30, &ts, "%s", text);
                box b = ink_box(0xFFFF);
                int width, height;
                ui3_text_size(&ui, &ts, text, &width, &height);
                CHECK(whole && b.x0 == 20 && b.x1 == 20 + width && b.y0 >= 30 && b.y1 <= 30 + height &&
                      height == fonts[f]->line_height * k,
                      "font %d scale %d \"%s\": every character in the font, ink %d..%d x %d..%d, measured %d x %d",
                      f, k, text, b.x0, b.x1, b.y0, b.y1, width, height);
            }
}

static void test_wrapping(void)
{
    reset_buffer();
    ui3_text_style ts = plain(&ui3_font_small, 1, 0xFFFF);
    int w, h, word, line = ui3_font_small.line_height;

    ui3_text_size(&ui, &ts, "", &w, &h);
    CHECK(w == 0 && h == 0, "empty text: 0 x 0 (%d x %d)", w, h);
    ui3_text_size(&ui, &ts, "a\nb", &w, &h);
    CHECK(h == 2 * line, "a newline makes two lines (%d)", h);
    ui3_text_size(&ui, &ts, "a\n", &w, &h);
    CHECK(h == line, "a newline at the end adds no empty line (%d)", h);
    ui3_text_size(&ui, &ts, "a\n\nb", &w, &h);
    CHECK(h == 3 * line, "two newlines leave an empty line between (%d)", h);

    ui3_text_size(&ui, &ts, "be\xC3\xA1ll\xC3\xADt\xC3\xA1sa", &word, &h);
    ts.width = word + 2;
    ui3_text_size(&ui, &ts, "Hanger\xC5\x91 be\xC3\xA1ll\xC3\xADt\xC3\xA1sa", &w, &h);
    CHECK(h == 2 * line && w <= ts.width, "two words that do not fit side by side: two lines (%d x %d)", w, h);
    ts.width = 1000;
    ui3_text_size(&ui, &ts, "Hanger\xC5\x91 be\xC3\xA1ll\xC3\xADt\xC3\xA1sa", &w, &h);
    CHECK(h == line, "with room: one line (%d)", h);

    /* a word wider than the box breaks inside, every line within the box, drawn inside it */
    ts.width = 30;
    const char *long_word = "Be\xC3\xA1ll\xC3\xADt\xC3\xA1sokbe\xC3\xA1ll\xC3\xADt\xC3\xA1sok";
    ui3_text_size(&ui, &ts, long_word, &w, &h);
    CHECK(h >= 3 * line && w <= 30, "a long word in 30 pixels: %d lines, widest %d", h / line, w);
    ui3_print(&ui, 100, 100, &ts, "%s", long_word);
    box b = ink_box(0xFFFF);
    CHECK(b.x0 >= 100 && b.x1 <= 130 && b.y1 <= 100 + h, "drawn inside the box (%d..%d)", b.x0, b.x1);

    /* spaces at a break are dropped: the second line starts at the box's left edge */
    reset_buffer();
    ts.width = word + 2;
    ui3_print(&ui, 50, 50, &ts, "Hanger\xC5\x91     be\xC3\xA1ll\xC3\xADt\xC3\xA1sa");
    int left = W;
    for (int y = 50 + line; y < 50 + 2 * line; y++)
        for (int x = 0; x < W; x++)
            if (color[y * W + x] == 0xFFFF && x < left) left = x;
    CHECK(left == 50, "the wrapped line starts at the left edge, not after the spaces (%d)", left);
}

/* A typewriter: the first n characters, broken into lines and aligned as the whole text is. */
static void test_typed(void)
{
    ui3_text_style ts = plain(&ui3_font_small, 1, 0xFFFF);
    int word, h, line = ui3_font_small.line_height;
    const char *text = "Hanger\xC5\x91 be\xC3\xA1ll\xC3\xADt\xC3\xA1sa"; /* 7 + 1 + 10 characters */
    ui3_text_size(&ui, &ts, "be\xC3\xA1ll\xC3\xADt\xC3\xA1sa", &word, &h);
    ts.width = word + 2;
    ts.align = UI3_CENTER;

    reset_buffer();
    ui3_print(&ui, 50, 50, &ts, "%s", text);
    box whole = ink_box(0xFFFF);
    CHECK(whole.y1 > 50 + line, "the whole text takes two lines (%d..%d)", whole.y0, whole.y1);

    /* all of it: the same pixels as without the limit */
    static uint16_t first[W * H];
    memcpy(first, color, sizeof first);
    reset_buffer();
    ts.limit = 1;
    ts.characters = 18;
    ui3_print(&ui, 50, 50, &ts, "%s", text);
    CHECK(!memcmp(first, color, sizeof first), "18 of 18 characters draw what the whole text does");
    reset_buffer();
    ts.characters = 1000;
    ui3_print(&ui, 50, 50, &ts, "%s", text);
    CHECK(!memcmp(first, color, sizeof first), "1000 of 18 characters draw what the whole text does");

    /* the first word: on the first line, where the whole text has it, nothing below */
    reset_buffer();
    ts.characters = 7;
    ui3_print(&ui, 50, 50, &ts, "%s", text);
    box b = ink_box(0xFFFF);
    int same = 1;
    for (int y = 0; y < 50 + line; y++)
        for (int x = 0; x < W; x++)
            if (color[y * W + x] != first[y * W + x]) same = 0;
    CHECK(same && b.y1 <= 50 + line, "7 characters: the first line as the whole text has it, nothing below (%d)", b.y1);
    /* the space dropped at the break counts as a character: 8 draw what 7 do */
    static uint16_t seven[W * H];
    memcpy(seven, color, sizeof seven);
    reset_buffer();
    ts.characters = 8;
    ui3_print(&ui, 50, 50, &ts, "%s", text);
    CHECK(!memcmp(seven, color, sizeof seven), "8 characters: the space at the break adds nothing");

    /* two letters of the second word: on the second line, centred as the whole word is, not by themselves */
    reset_buffer();
    ts.characters = 10;
    ui3_print(&ui, 50, 50, &ts, "%s", text);
    b = ink_box(0xFFFF);
    int left = W;
    for (int y = 50 + line; y < 50 + 2 * line; y++)
        for (int x = 0; x < W; x++)
            if (first[y * W + x] == 0xFFFF && x < left) left = x;
    CHECK(b.y1 > 50 + line && b.x0 == left && b.x1 < whole.x1, "10 characters: 'be' starts the second line where the whole word does (%d, %d)",
          b.x0, left);

    /* none */
    reset_buffer();
    ts.characters = 0;
    ui3_print(&ui, 50, 50, &ts, "%s", text);
    CHECK(ink_box(0xFFFF).count == 0, "0 characters: nothing");
    ts.characters = -5;
    ui3_print(&ui, 50, 50, &ts, "%s", text);
    CHECK(ink_box(0xFFFF).count == 0, "fewer than 0: nothing");
}

static void test_alignment(void)
{
    ui3_text_style ts = plain(&ui3_font_large, 2, 0xFFFF);
    int w, h;
    ui3_text_size(&ui, &ts, "Kil\xC3\xA9p\xC3\xA9s", &w, &h);

    reset_buffer();
    ts.align = UI3_RIGHT;
    ui3_print(&ui, 600, 10, &ts, "Kil\xC3\xA9p\xC3\xA9s");
    box b = ink_box(0xFFFF);
    CHECK(b.x1 == 600 && b.x0 == 600 - w, "right aligned on x: ink ends at x (%d..%d)", b.x0, b.x1);

    reset_buffer();
    ts.align = UI3_CENTER;
    ui3_print(&ui, 320, 10, &ts, "Kil\xC3\xA9p\xC3\xA9s");
    b = ink_box(0xFFFF);
    CHECK(abs((b.x0 + b.x1) - 640) <= 2, "centred on x (%d..%d)", b.x0, b.x1);

    reset_buffer();
    ts.width = 300;
    ui3_print(&ui, 100, 10, &ts, "Kil\xC3\xA9p\xC3\xA9s\n\xC3\x89s");
    b = ink_box(0xFFFF);
    CHECK(abs((b.x0 + b.x1) - 2 * 250) <= 2 && b.y1 > 10 + h, "centred lines in a box (%d..%d)", b.x0, b.x1);

    reset_buffer();
    ts.align = UI3_RIGHT;
    ui3_print(&ui, 100, 10, &ts, "a\nKil\xC3\xA9p\xC3\xA9s");
    b = ink_box(0xFFFF);
    CHECK(b.x1 == 400, "right aligned lines in a box end at its right edge (%d)", b.x1);
}

static void test_edges(void)
{
    const uint16_t text = 0xFFFF, edge = 0xF800;
    for (int k = 1; k <= 2; k++) {
        reset_buffer();
        ui3_text_style ts = plain(&ui3_font_small, k, text);
        ts.edge = UI3_OUTLINE;
        ts.edge_color = edge;
        ui3_print(&ui, 40, 40, &ts, "\xC5\x90r \xC3\xA1ll");
        int closed = 1, edges = 0;
        for (int y = 1; y < H - 1; y++)
            for (int x = 1; x < W - 1; x++) {
                uint16_t c = color[y * W + x];
                if (c == edge) edges++;
                if (c != text) continue;
                for (int dy = -k; dy <= k; dy++)
                    for (int dx = -k; dx <= k; dx++) {
                        uint16_t n = color[(y + dy) * W + x + dx];
                        if (n != text && n != edge) closed = 0;
                    }
            }
        CHECK(closed && edges > 0, "scale %d: the outline closes the text all round (%d edge pixels)", k, edges);

        reset_buffer();
        ts.edge = UI3_SHADOW;
        ui3_print(&ui, 40, 40, &ts, "\xC5\x90r \xC3\xA1ll");
        int below = 1, shadows = 0;
        for (int y = 0; y < H - k; y++)
            for (int x = 0; x < W - k; x++) {
                if (color[y * W + x] == edge) shadows++;
                if (color[y * W + x] == text && color[(y + k) * W + x + k] != text && color[(y + k) * W + x + k] != edge) below = 0;
            }
        CHECK(below && shadows > 0, "scale %d: the shadow lies one font pixel down and right", k);
    }
}

/* Random bytes, newlines and spaces, set every way, drawn at once and recorded: the same pixels, nothing past the
   buffers. */
static void test_random(void)
{
    static uint16_t direct[W * H];
    static ui3_command commands[4096];
    static char text_buffer[1 << 16];
    uint32_t seed = 12345;
    int same = 1;
    for (int round = 0; round < 60; round++) {
        char text[300];
        int n = 0;
        int length = (int)((seed = seed * 1664525u + 1013904223u) >> 24) % 280;
        for (int i = 0; i < length; i++) {
            seed = seed * 1664525u + 1013904223u;
            unsigned r = seed >> 24;
            text[n++] = (char)(r < 40 ? ' ' : r < 50 ? '\n' : r < 120 ? 'a' + r % 26 : r);
        }
        text[n] = 0;
        ui3_text_style ts = plain(round % 2 ? &ui3_font_large : &ui3_font_small, 1 + round % 3, 0xFFFF);
        ts.align = (ui3_align)(round % 3);
        ts.width = round % 4 ? (int)(seed >> 26) * 10 + 1 : 0;
        ts.edge = (ui3_edge)(round % 3);
        ts.edge_color = 0x001F;
        int x = (int)(seed >> 20) % W - 100, y = (int)(seed >> 12) % H - 50;
        reset_buffer();
        ui3_print(&ui, x, y, &ts, "%s", text);
        memcpy(direct, color, sizeof direct);
        reset_buffer();
        ui3_record(&ui, commands, 4096, text_buffer, sizeof text_buffer);
        ui3_input none;
        memset(&none, 0, sizeof none);
        ui3_begin(&ui, &none);
        ui3_print(&ui, x, y, &ts, "%s", text);
        ui3_end(&ui);
        ui3_fb_render(&ctx, &ui);
        if (memcmp(direct, color, sizeof direct) || ui.dropped_commands) same = 0;
    }
    CHECK(same, "random text: recorded and drawn at once give the same pixels");

    /* formatted text cut at UI3_FORMAT_BYTES does not end in half a character */
    static char many[3000];
    for (int i = 0; i < 1400; i++) { many[2 * i] = (char)0xC5; many[2 * i + 1] = (char)0x91; }
    reset_buffer();
    ui3_record(&ui, commands, 4096, text_buffer, sizeof text_buffer);
    ui3_input none;
    memset(&none, 0, sizeof none);
    ui3_begin(&ui, &none);
    ui3_text_style ts = plain(NULL, 1, 0xFFFF);
    ui3_print(&ui, 0, 0, &ts, "%s", many);
    ui3_end(&ui);
    CHECK(ui.command_count == 1 && commands[0].length == UI3_FORMAT_BYTES - 2,
          "a long text is cut before a character it would split (%u bytes)", ui.command_count ? (unsigned)commands[0].length : 0);
    ui3_record(&ui, NULL, 0, NULL, 0);
}

/* ---- screenshots ---- */

static void save(const char *out, const char *name)
{
    static uint8_t rgb[W * H * 3];
    char path[512];
    for (int i = 0; i < W * H; i++) rgb_from_565(color[i], rgb + i * 3);
    snprintf(path, sizeof path, "%s/%s", out, name);
    save_bmp(path, rgb, W, H);
}

static void test_screenshots(const char *out)
{
    /* every glyph of both fonts at scale 2 */
    reset_buffer();
    fb_clear(&ctx, ui3_rgb565(24, 28, 40));
    const ui3_font *fonts[2] = { &ui3_font_small, &ui3_font_large };
    int y = 4;
    for (int f = 0; f < 2; f++) {
        ui3_text_style ts = plain(fonts[f], f == 0 ? 2 : 1, ui3_rgb565(230, 232, 238));
        ts.width = W - 8;
        static char all[4096];
        size_t n = 0;
        for (int i = 0; i < fonts[f]->glyph_count; i++) {
            uint32_t c = fonts[f]->glyphs[i].codepoint;
            if (c == ' ' || c == 0xA0 || c == 0xAD) continue;
            n += encode(c, all + n);
            all[n++] = ' ';
        }
        all[n] = 0;
        int w, h;
        ui3_text_size(&ui, &ts, all, &w, &h);
        ui3_print(&ui, 4, y, &ts, "%s", all);
        y += h + 8;
    }
    save(out, "ui_font.bmp");

    /* the phase's test strings at two sizes in both fonts, wrapped and aligned text, shadow and outline */
    for (int py = 0; py < H; py++)
        for (int px = 0; px < W; px++) color[py * W + px] = ui3_rgb565(30 + py / 6, 50 + px / 12, 90 + ((px / 32 + py / 32) & 1) * 30);
    static const char *menu = "\xE2\x80\x9E" "Be\xC3\xA1ll\xC3\xADt\xC3\xA1sok\xE2\x80\x9D  \xE2\x80\x9EKil\xC3\xA9p\xC3\xA9s\xE2\x80\x9D  \xE2\x80\x9EHanger\xC5\x91: 80%\xE2\x80\x9D";
    y = 6;
    for (int f = 0; f < 2; f++)
        for (int k = 1; k <= 2; k++) {
            ui3_text_style ts = plain(fonts[f], k, 0xFFFF);
            ts.edge = UI3_SHADOW;
            ui3_print(&ui, 8, y, &ts, "%s", menu);
            y += fonts[f]->line_height * k + 4;
        }
    ui3_text_style box = plain(&ui3_font_small, 1, ui3_rgb565(255, 240, 200));
    box.width = 200;
    box.align = UI3_CENTER;
    box.edge = UI3_OUTLINE;
    box.edge_color = 0;
    fb_fill_rect(&ctx, 8, y, 200, 70, 0, 120);
    ui3_print(&ui, 8, y + 4, &box, "\xC3\x81rv\xC3\xADzt\xC5\xB1r\xC5\x91 t\xC3\xBCk\xC3\xB6rf\xC3\xBAr\xC3\xB3g\xC3\xA9p, "
                "\xC5\xBElu\xC5\xA5ou\xC4\x8Dk\xC3\xBD k\xC5\xAF\xC5\x88, Za\xC5\xBC\xC3\xB3\xC5\x82\xC4\x87 g\xC4\x99\xC5\x9Bl\xC4\x85 ja\xC5\xBA\xC5\x84 "
                "\xE2\x80\x93 centred, wrapped at 200 pixels, outlined.");
    ui3_text_style hud = plain(&ui3_font_large, 2, ui3_rgb565(255, 220, 90));
    hud.align = UI3_RIGHT;
    hud.edge = UI3_OUTLINE;
    hud.edge_color = 0;
    ui3_print(&ui, W - 8, y, &hud, "\xE2\x82\xAC 1250");
    hud.color = ui3_rgb565(120, 255, 140);
    ui3_print(&ui, W - 8, y + 34, &hud, "\xC3\x89let: 87%%");
    save(out, "ui_text.bmp");
}

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : ".";
    reset_buffer();
    test_utf8();
    check_font(&ui3_font_small, "small");
    check_font(&ui3_font_large, "large");
    test_accents();
    test_measure();
    test_wrapping();
    test_typed();
    test_alignment();
    test_edges();
    test_random();
    test_screenshots(out);
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
