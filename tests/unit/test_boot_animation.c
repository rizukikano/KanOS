#include <string.h>

#include "boot_animation.h"
#include "check.h"

enum {
    FRAME_LIMIT = 4,
    FILE_BYTES = BOOT_ANIMATION_HEADER_BYTES + 6 * BOOT_ANIMATION_STRIP_BYTES
};

static uint8_t file[FILE_BYTES];
static uint32_t file_size;
static uint32_t buffer[BOOT_ANIMATION_STRIP_BYTES / 4];
static int tops[16];
static uint16_t marks[16];
static int shown;
static int frames;
static int stop_after;
static uint32_t waited;

static bool read_file(void *context, uint32_t offset, void *out, uint32_t length)
{
    (void)context;
    if (offset + length > file_size) {
        return false;
    }
    memcpy(out, file + offset, length);
    return true;
}

static void show(int top, const uint16_t *pixels)
{
    tops[shown] = top;
    marks[shown++] = pixels[0];
}

static bool frame_end(uint32_t frame_ms)
{
    waited += frame_ms;
    return ++frames != stop_after;
}

static bool play(uint32_t magic, int strips, int frame_ms, uint32_t size)
{
    static const BootScreen SCREEN = {read_file, show, frame_end};
    BootAnimation header = {magic, (uint16_t)strips, (uint16_t)frame_ms};
    memcpy(file, &header, sizeof header);
    for (int strip = 0; strip < 6; strip++) {
        file[BOOT_ANIMATION_HEADER_BYTES + strip * BOOT_ANIMATION_STRIP_BYTES] = (uint8_t)(strip + 1);
    }
    file_size = size;
    shown = 0;
    frames = 0;
    waited = 0;
    return boot_animation_play(&SCREEN, buffer);
}

int main(void)
{
    /* Three frames of two strips, centred, in file order. */
    CHECK(play(BOOT_ANIMATION_MAGIC, 2, 50, FILE_BYTES));
    CHECK(frames == 3 && shown == 6 && waited == 150);
    for (int index = 0; index < 6; index++) {
        CHECK(tops[index] == (index % 2 == 0 ? 128 : 160));
        CHECK(marks[index] == index + 1);
    }

    /* A key press stops it, and that still counts as played. */
    stop_after = 1;
    CHECK(play(BOOT_ANIMATION_MAGIC, 2, 50, FILE_BYTES));
    CHECK(frames == 1 && shown == 2);
    stop_after = 0;

    /* A file cut short plays its whole frames. */
    CHECK(play(BOOT_ANIMATION_MAGIC, 2, 50, FILE_BYTES - 1));
    CHECK(frames == 2);

    /* Everything unusable falls back to the built-in animation. */
    CHECK(!play(BOOT_ANIMATION_MAGIC, 2, 50, 0));
    CHECK(!play(BOOT_ANIMATION_MAGIC, 2, 50, 100));
    CHECK(!play(BOOT_ANIMATION_MAGIC, 2, 50, BOOT_ANIMATION_HEADER_BYTES));
    CHECK(!play(BOOT_ANIMATION_MAGIC, 2, 50,
                BOOT_ANIMATION_HEADER_BYTES + BOOT_ANIMATION_STRIP_BYTES));
    CHECK(!play(BOOT_ANIMATION_MAGIC + 1, 2, 50, FILE_BYTES));
    CHECK(!play(BOOT_ANIMATION_MAGIC, 0, 50, FILE_BYTES));
    CHECK(!play(BOOT_ANIMATION_MAGIC, 11, 50, FILE_BYTES));
    CHECK(!play(BOOT_ANIMATION_MAGIC, 2, 1001, FILE_BYTES));
    CHECK(frames == 0);
    return check_report();
}
