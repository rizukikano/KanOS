#pragma once

#include <stdbool.h>
#include <stdint.h>

/* The start-up animation file, kanofw.ani, made by tools/make_boot_animation.py. A header sector is
   followed by the frames: each is `strips` strips of 32 full-width rows of RGB565, top to bottom. */
enum {
    BOOT_ANIMATION_MAGIC = 0x494E414B, /* "KANI" */
    BOOT_ANIMATION_HEADER_BYTES = 512,
    BOOT_ANIMATION_WIDTH = 240,
    BOOT_ANIMATION_ROWS = 32,
    BOOT_ANIMATION_MAX_STRIPS = 10,
    BOOT_ANIMATION_MAX_FRAME_MS = 1000,
    BOOT_ANIMATION_STRIP_BYTES = BOOT_ANIMATION_WIDTH * BOOT_ANIMATION_ROWS * 2
};

typedef struct BootAnimation {
    uint32_t magic;
    uint16_t strips;
    uint16_t frame_ms;
} BootAnimation;

typedef struct BootScreen {
    bool (*read)(void *context, uint32_t offset, void *buffer, uint32_t length);
    void (*show)(int top, const uint16_t *pixels);
    /* Waits out the frame; false stops the animation. */
    bool (*frame_end)(uint32_t frame_ms);
} BootScreen;

/* buffer holds one strip, word aligned. False when not even one whole frame could be shown. */
bool boot_animation_play(const BootScreen *screen, void *buffer);
