#include "boot_animation.h"

enum {
    SCREEN_ROWS = 320
};

bool boot_animation_play(const BootScreen *screen, void *buffer)
{
    if (!screen->read(0, 0, buffer, BOOT_ANIMATION_HEADER_BYTES)) {
        return false;
    }
    BootAnimation header = *(const BootAnimation *)buffer;
    if (header.magic != BOOT_ANIMATION_MAGIC || header.strips == 0 ||
        header.strips > BOOT_ANIMATION_MAX_STRIPS ||
        header.frame_ms > BOOT_ANIMATION_MAX_FRAME_MS) {
        return false;
    }
    int first = (SCREEN_ROWS - header.strips * BOOT_ANIMATION_ROWS) / 2;
    int last = SCREEN_ROWS - first;
    uint32_t offset = BOOT_ANIMATION_HEADER_BYTES;
    bool played = false;
    do {
        for (int top = first; top < last; top += BOOT_ANIMATION_ROWS) {
            if (!screen->read(0, offset, buffer, BOOT_ANIMATION_STRIP_BYTES)) {
                return played;
            }
            screen->show(top, buffer);
            offset += BOOT_ANIMATION_STRIP_BYTES;
        }
        played = true;
    } while (screen->frame_end(header.frame_ms));
    return true;
}
