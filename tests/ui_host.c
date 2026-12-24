#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "boot_animation.h"
#include "boot_page.h"
#include "font_file.h"
#include "usb_panel.h"

enum {
    WIDTH = 240,
    HEIGHT = 320,
    STRIP = 32,
    SETTLE_MS = 600,
    TICK_MS = 33
};

static App app;
static uint16_t strips[WIDTH * HEIGHT];
static uint16_t whole[WIDTH * HEIGHT];
static uint32_t now = 1000;
static UsbPanel panel;
static bool panel_shown;
static int boot_step = -1;
static const char *boot_status;
static FILE *animation;
static uint16_t animation_pixels[WIDTH * HEIGHT];
static int animation_frames;

static void advance(uint32_t milliseconds)
{
    for (uint32_t done = 0; done < milliseconds; done += TICK_MS) {
        now += TICK_MS;
        app_tick(&app, now);
    }
}

static bool read_animation(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    return fseek(animation, (long)offset, SEEK_SET) == 0 &&
           fread(buffer, 1, length, animation) == length;
}

static void show_animation(int top, const uint16_t *pixels)
{
    memcpy(animation_pixels + top * WIDTH, pixels, BOOT_ANIMATION_STRIP_BYTES);
}

static bool end_animation_frame(uint32_t frame_ms)
{
    (void)frame_ms;
    return --animation_frames > 0;
}

/* FRAMES,PATH: plays that many frames of an animation file and keeps the last one on screen. */
static int play_animation(const char *text)
{
    static const BootScreen SCREEN = {read_animation, show_animation, end_animation_frame};
    static uint32_t buffer[BOOT_ANIMATION_STRIP_BYTES / 4];
    const char *comma = strchr(text, ',');
    animation_frames = atoi(text);
    animation = comma != NULL ? fopen(comma + 1, "rb") : NULL;
    if (animation == NULL) {
        return 64;
    }
    bool played = boot_animation_play(&SCREEN, buffer) && animation_frames == 0;
    fclose(animation);
    return played ? 0 : 8;
}

static void render(uint16_t *pixels, int strip_height)
{
    if (animation != NULL) {
        memcpy(pixels, animation_pixels, sizeof animation_pixels);
        return;
    }
    for (int top = 0; top < HEIGHT; top += strip_height) {
        Canvas canvas = gfx_canvas(pixels + top * WIDTH, WIDTH, top, strip_height);
        if (boot_step >= 0) {
            boot_page_draw(&canvas, boot_step, boot_status);
        } else if (panel_shown) {
            usb_panel_draw(&panel, &canvas);
        } else {
            app_draw(&app, &canvas);
        }
    }
}

static int shot(const char *directory, const char *name)
{
    render(strips, panel_shown ? 2 : STRIP);
    render(whole, HEIGHT);
    app_frame_done(&app);
    if (memcmp(strips, whole, sizeof strips) != 0) {
        int first = -1, last = -1, count = 0;
        for (int index = 0; index < WIDTH * HEIGHT; index++) {
            if (strips[index] != whole[index]) {
                first = first < 0 ? index : first;
                last = index;
                count++;
            }
        }
        fprintf(stderr, "%s: strip rendering differs from whole-frame rendering: %d pixels, "
                "first (%d,%d) last (%d,%d)\n", name, count, first % WIDTH, first / WIDTH,
                last % WIDTH, last / WIDTH);
        FILE *dump = fopen("build/diff_strips.raw", "wb");
        fwrite(strips, sizeof strips, 1, dump);
        fclose(dump);
        dump = fopen("build/diff_whole.raw", "wb");
        fwrite(whole, sizeof whole, 1, dump);
        fclose(dump);
        return 5;
    }
    char path[512];
    snprintf(path, sizeof path, "%s/%s.raw", directory, name);
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return 6;
    }
    fwrite(strips, sizeof strips, 1, file);
    fclose(file);
    return 0;
}

static int expect(const char *what, int actual, const char *wanted)
{
    if (actual != atoi(wanted)) {
        fprintf(stderr, "%s is %d, expected %s\n", what, actual, wanted);
        return 7;
    }
    return 0;
}

static int run(const char *directory, const char *token)
{
    if (strncmp(token, "shot:", 5) == 0) {
        return shot(directory, token + 5);
    }
    if (strncmp(token, "t:", 2) == 0) {
        advance((uint32_t)atoi(token + 2));
        return 0;
    }
    if (strncmp(token, "spin:", 5) == 0) {
        app_key(&app, APP_KEY_WHEEL, atoi(token + 5));
        advance(30);
        return 0;
    }
    if (strncmp(token, "volume:", 7) == 0) {
        return expect("volume", app.player.volume, token + 7);
    }
    if (strncmp(token, "row:", 4) == 0) {
        return expect("row", app.views[app.depth - 1].focus, token + 4);
    }
    if (strncmp(token, "ani:", 4) == 0) {
        return play_animation(token + 4);
    }
    if (strncmp(token, "boot:", 5) == 0) {
        const char *comma = strchr(token, ',');
        if (comma == NULL) {
            return 64;
        }
        boot_step = atoi(token + 5);
        boot_status = comma + 1;
        return 0;
    }
    if (strncmp(token, "panel:", 6) == 0) {
        int dac, stage;
        unsigned rate, bits, volume;
        if (sscanf(token + 6, "%d,%d,%u,%u,%u", &dac, &stage, &rate, &bits, &volume) != 5) {
            return 64;
        }
        panel = (UsbPanel){dac != 0, (uint8_t)stage, (uint8_t)bits, (uint8_t)volume, rate};
        panel_shown = true;
        return 0;
    }
    if (strncmp(token, "locked:", 7) == 0) {
        return expect("locked", app.locked, token + 7);
    }
    if (strncmp(token, "unlock:", 7) == 0) {
        return expect("unlock steps", app.unlock_steps, token + 7);
    }
    if (strncmp(token, "category:", 9) == 0) {
        return expect("category", app.home_category, token + 9);
    }
    if (strncmp(token, "tab:", 4) == 0) {
        return expect("tab", app.tab, token + 4);
    }
    if (strncmp(token, "bar:", 4) == 0) {
        return expect("bottom bar", app.nav_focused, token + 4);
    }
    if (strncmp(token, "depth:", 6) == 0) {
        return expect("depth", app.depth, token + 6);
    }
    if (strncmp(token, "request:", 8) == 0) {
        return expect("USB request", app_take_usb_request(&app), token + 8);
    }
    if (strncmp(token, "position:", 9) == 0) {
        return expect("position (s)", (int)(app.player.position_ms / 1000), token + 9);
    }
    if (strncmp(token, "w:", 2) == 0) {
        app_key(&app, APP_KEY_WHEEL, atoi(token + 2));
    } else if (strncmp(token, "vol:", 4) == 0) {
        app_key(&app, APP_KEY_VOLUME, atoi(token + 4));
    } else if (strncmp(token, "volhold:", 8) == 0) {
        app_key(&app, APP_KEY_VOLUME_HOLD, atoi(token + 8));
    } else if (strncmp(token, "usb:", 4) == 0) {
        app_usb_cable(&app, atoi(token + 4) != 0);
    } else if (strcmp(token, "lock") == 0) {
        app_lock(&app);
    } else if (strcmp(token, "ok") == 0) {
        app_key(&app, APP_KEY_SELECT, 0);
    } else if (strcmp(token, "back") == 0) {
        app_key(&app, APP_KEY_BACK, 0);
    } else if (strcmp(token, "home") == 0) {
        app_key(&app, APP_KEY_HOME, 0);
    } else if (strncmp(token, "presses:", 8) == 0) {
        return expect("most presses", app_most_presses(&app), token + 8);
    } else if (strcmp(token, "search") == 0) {
        app_key(&app, APP_KEY_SEARCH, 0);
    } else if (strncmp(token, "picking:", 8) == 0) {
        return expect("letter box", app.picking, token + 8);
    } else if (strcmp(token, "hold") == 0) {
        app_key(&app, APP_KEY_HOLD, 0);
    } else {
        fprintf(stderr, "unknown step %s\n", token);
        return 64;
    }
    advance(SETTLE_MS);
    return 0;
}

static bool read_font(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    FILE *file = context;
    return fseek(file, (long)offset, SEEK_SET) == 0 && fread(buffer, 1, length, file) == length;
}

static void open_font(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return;
    }
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    if (!font_file_open(read_font, file, (uint32_t)size)) {
        fprintf(stderr, "font file rejected\n");
        exit(7);
    }
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        return 64;
    }
    app_init(&app, now);
    for (int index = 2; index < argc; index++) {
        if (strncmp(argv[index], "font:", 5) == 0) {
            open_font(argv[index] + 5);
            continue;
        }
        int result = run(argv[1], argv[index]);
        if (result != 0) {
            return result;
        }
    }
    return 0;
}
