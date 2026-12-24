#pragma once

#include "gfx.h"

enum {
    BOOT_STEPS = 16,
    /* The rows that change during the intro, and the ones that hold the status line. */
    BOOT_NAME_TOP = 128,
    BOOT_NAME_BOTTOM = 192,
    BOOT_STATUS_TOP = 272,
    BOOT_STATUS_BOTTOM = 304
};

/* step runs from 0 (blank) to BOOT_STEPS (the finished name). */
void boot_page_draw(Canvas *canvas, int step, const char *status);
