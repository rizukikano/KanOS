#include "usb_panel.h"

#include "format.h"
#include "ui.h"

enum {
    ICON_Y = 112,
    STATUS_Y = 158,
    DETAIL_Y = 184,
    BAR_X = 16,
    BAR_W = SCREEN_W - 2 * BAR_X,
    LABEL_Y = 216,
    BAR_Y = 238,
    PILL_W = 132,
    PILL_H = 24,
    PILL_Y = 276
};

static void draw_volume(const UsbPanel *panel, Canvas *canvas)
{
    char text[4];
    text_format(text, sizeof text, "%u", (unsigned)panel->volume);
    gfx_text(canvas, &FONT_BODY, BAR_X, LABEL_Y, "Volume", COLOR_TEXT_2, 0);
    gfx_text_right(canvas, &FONT_BODY, BAR_X + BAR_W, LABEL_Y, text, COLOR_TEXT);
    Rect bar = {BAR_X, BAR_Y, BAR_W, 3};
    gfx_round_rect(canvas, bar, 1, COLOR_TRACK);
    bar.w = BAR_W * panel->volume / APP_VOLUME_MAX;
    gfx_round_rect(canvas, bar, 1, COLOR_ACCENT);
}

void usb_panel_draw(const UsbPanel *panel, Canvas *canvas)
{
    static const char *const STATUS[2][USB_STAGES] = {
        {"Starting...", "Waiting for computer", "Connected to computer", "USB did not start",
         "Updating library..."},
        {"Starting...", "Waiting for sound", "", "USB did not start", ""}};
    bool active = panel->stage == USB_STAGE_ACTIVE;
    const char *status = STATUS[panel->dac][panel->stage];
    char format[32];
    if (panel->dac && active) {
        text_format(format, sizeof format, "%u.%u kHz \xE2\x80\xA2 %u-bit",
                    (unsigned)(panel->rate / 1000), (unsigned)(panel->rate % 1000 / 100),
                    (unsigned)panel->bits);
        status = format;
    }
    gfx_fill(canvas, (Rect){0, 0, SCREEN_W, SCREEN_H}, COLOR_BG);
    gfx_text(canvas, &FONT_DISPLAY, MARGIN, 9, panel->dac ? "USB DAC" : "USB file transfer",
             COLOR_TEXT, 0);
    gfx_circle(canvas, SCREEN_W / 2, ICON_Y, 30, COLOR_SURFACE);
    gfx_icon_centered(canvas, panel->dac ? &ICON_VOLUME_UP_20 : &ICON_LIBRARY_MUSIC_24,
                      SCREEN_W / 2, ICON_Y, active ? COLOR_ACCENT : COLOR_TEXT_2);
    gfx_text_centered(canvas, &FONT_HEADING, SCREEN_W / 2, STATUS_Y, status, COLOR_TEXT, 0);
    if (active) {
        gfx_text_centered(canvas, &FONT_BODY, SCREEN_W / 2, DETAIL_Y,
                          panel->dac ? "Playing from USB" : "Eject it there when you are done",
                          COLOR_TEXT_2, 0);
    }
    if (panel->dac) {
        draw_volume(panel, canvas);
    }
    if (active || panel->stage == USB_STAGE_WAITING) {
        gfx_round_rect(canvas, (Rect){(SCREEN_W - PILL_W) / 2, PILL_Y, PILL_W, PILL_H}, PILL_H / 2,
                       COLOR_SURFACE);
        gfx_text_centered(canvas, &FONT_SMALL, SCREEN_W / 2,
                          PILL_Y + (PILL_H - FONT_SMALL.line_height) / 2, "Hold OK to finish",
                          COLOR_TEXT, 0);
    }
}
