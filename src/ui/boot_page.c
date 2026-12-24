#include "boot_page.h"

#include "ui.h"

enum {
    LETTER_GAP = 7,
    LETTER_DELAY = 2,
    LETTER_ALPHA = 32,
    NAME_Y = 140,
    LINE_Y = 176,
    LINE_W = 96,
    STATUS_Y = 280
};

void boot_page_draw(Canvas *canvas, int step, const char *status)
{
    static const char NAME[] = "KanOS";
    enum { LETTERS = sizeof NAME - 1 };
    gfx_fill(canvas, (Rect){0, 0, SCREEN_W, SCREEN_H}, COLOR_BG);
    int x = (SCREEN_W - gfx_text_width(&FONT_DISPLAY, NAME) - (LETTERS - 1) * LETTER_GAP) / 2;
    for (int index = 0; index < LETTERS; index++) {
        char letter[2] = {NAME[index], '\0'};
        int alpha = (step - index * LETTER_DELAY) * LETTER_ALPHA;
        if (alpha > 0) {
            gfx_text(canvas, &FONT_DISPLAY, x, NAME_Y, letter,
                     gfx_blend(COLOR_TEXT, COLOR_BG, alpha > 255 ? 255 : (uint32_t)alpha), 0);
        }
        x += gfx_text_width(&FONT_DISPLAY, letter) + LETTER_GAP;
    }
    int width = LINE_W * step / BOOT_STEPS;
    gfx_fill(canvas, (Rect){(SCREEN_W - width) / 2, LINE_Y, width, 2}, COLOR_TRACK);
    gfx_text_centered(canvas, &FONT_BODY, SCREEN_W / 2, STATUS_Y, status, COLOR_TEXT_2, 0);
}
