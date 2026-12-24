#include <stdbool.h>
#include <stdint.h>

#include "app.h"
#include "board.h"
#include "core1.h"
#include "covers.h"
#include "extra_ram.h"
#include "playback.h"
#include "radio.h"
#include "usb.h"
#include "power.h"
#include "device.h"
#include "save_file.h"
#include "gesture.h"
#include "fat.h"
#include "font_file.h"
#include "format.h"
#include "keys.h"
#include "lcd.h"
#include "library_view.h"
#include "sdmmc.h"
#include "timing.h"
#include "updater.h"
#include "usb_panel.h"
#include "boot_page.h"
#include "boot_animation.h"

enum {
    STRIP_ROWS = 32,
    USB_STRIP_ROWS = 2,
    EVENT_CAPACITY = 8,
    POWER_OFF_HOLD_MS = 1500,
    POWER_DEBOUNCE_MS = 30,
    COVER_IDLE_MS = 120,
    LOAD_PROBLEM_MS = 2000,
    SHUTDOWN_MESSAGE_MS = 2000
};

typedef struct Event {
    AppKey key;
    int amount;
} Event;

typedef struct PowerKey {
    bool armed;
    bool down;
    uint32_t pressed_at;
} PowerKey;

static App app;
static Fat card_fat;
static uint32_t card_sectors;
static FatEntry font_entry;
static _Alignas(4) uint16_t strip[LCD_WIDTH * STRIP_ROWS];
static ButtonGesture ok_button;
static RepeatButton volume_up;
static RepeatButton volume_down;
static PowerKey power;
static Event events[EVENT_CAPACITY];
static int event_count;
static int wheel_steps;
static bool screen_off;
static uint32_t last_input_ms;
static uint32_t last_busy_ms;
static LowBattery low_battery;
static OutputWatch output_watch;

static void push_event(AppKey key, int amount)
{
    if (event_count < EVENT_CAPACITY) {
        events[event_count++] = (Event){key, amount};
    }
}

static void push_gesture(Gesture gesture)
{
    if (gesture == GESTURE_TAP) {
        push_event(APP_KEY_SELECT, 0);
    } else if (gesture == GESTURE_DOUBLE) {
        push_event(APP_KEY_BACK, 0);
    } else if (gesture == GESTURE_TRIPLE) {
        push_event(APP_KEY_HOME, 0);
    } else if (gesture == GESTURE_QUAD) {
        push_event(APP_KEY_SEARCH, 0);
    } else if (gesture == GESTURE_HOLD) {
        push_event(APP_KEY_HOLD, 0);
    }
}

enum {
    SAVE_DELAY_MS = 3000,
    SAVE_WHILE_PLAYING_MS = 60000
};

static SaveFile save_file;
static SavedImage saved_image;
static uint32_t save_due_at;
static bool save_due;
static uint32_t saved_at;

static bool read_save_sector(void *context, uint32_t sector, void *buffer)
{
    return sdmmc_read(context, sector, 1, buffer);
}

static void service_audio(void *context)
{
    (void)context;
    playback_service();
}

static const char *open_save_file(void)
{
    FatEntry entry;
    uint32_t sectors[SAVE_FILE_SECTORS];
    if (!fat_find(&card_fat, "/kanofw.sav", &entry) || entry.is_directory) {
        return "Save file not found (kanofw.sav)";
    }
    if (entry.size < SAVE_FILE_BYTES) {
        static char text[48];
        text_format(text, sizeof text, "Save file is %u bytes, needs 8192", (unsigned)entry.size);
        return text;
    }
    fat_detect_contiguous(&card_fat, &entry);
    for (uint32_t index = 0; index < SAVE_FILE_SECTORS; index++) {
        if (!fat_file_sector(&card_fat, &entry, index, &sectors[index]) ||
            sectors[index] < card_fat.data_start) {
            return "Save file is unreadable";
        }
    }
    save_file_init(&save_file, (SaveDevice){read_save_sector, sdmmc_write, service_audio, 0},
                   sectors);
    return NULL;
}

static void save_state(void)
{
    save_due = false;
    saved_at = millis();
    if (!save_file.ready) {
        return;
    }
    app_export(&app, &saved_image);
    wireless_export(&saved_image);
    save_file_store(&save_file, &saved_image);
}

static void save_when_due(uint32_t now)
{
    bool wanted = app_take_save_request(&app);
    wanted = wireless_take_save_request() || wanted;
    if (wanted) {
        save_due = true;
        save_due_at = now + SAVE_DELAY_MS;
    }
    if (app.player.playing && now - saved_at >= SAVE_WHILE_PLAYING_MS) {
        save_due = true;
        save_due_at = now;
    }
    if (save_due && (int32_t)(now - save_due_at) >= 0) {
        save_state();
    }
}

const char *service_region;

static void shut_down(const char *message)
{
    save_state();
    playback_shutdown();
    if (message != NULL) {
        lcd_fill_rect(0, 0, LCD_WIDTH, LCD_HEIGHT, 0);
        lcd_draw_text(20, 140, message, 0xFFFF, 0);
        lcd_backlight(true);
        delay_ms(SHUTDOWN_MESSAGE_MS);
    }
    board_power_off();
}

static void set_screen(bool on)
{
    screen_off = !on;
    app_lock(&app);
    lcd_backlight(on);
    app.dirty = on;
}

static void track_power(bool down, uint32_t now)
{
    if (!down) {
        if (power.armed && power.down && now - power.pressed_at >= POWER_DEBOUNCE_MS) {
            set_screen(screen_off);
        }
        power.armed = true;
        power.down = false;
        return;
    }
    if (!power.down) {
        power.down = true;
        power.pressed_at = now;
    }
    if (power.armed && now - power.pressed_at >= POWER_OFF_HOLD_MS) {
        shut_down(NULL);
    }
}

static void push_volume_key(VolumeKey key, int direction)
{
    if (key != VOLUME_KEY_NONE) {
        push_event(key == VOLUME_KEY_HOLD ? APP_KEY_VOLUME_HOLD : APP_KEY_VOLUME, direction);
    }
}

static void poll_input(void)
{
    uint32_t now = millis();
    Keys keys = keys_poll();
    wheel_steps += keys_take_wheel_steps();
    push_gesture(button_gesture_update(&ok_button, keys.ok, now, app_most_presses(&app)));
    bool holds = app_volume_holds(&app);
    push_volume_key(volume_key_update(&volume_up, keys.volume_up, now, holds), 1);
    push_volume_key(volume_key_update(&volume_down, keys.volume_down, now, holds), -1);
    track_power(keys.power, now);
    power_service();
    wireless_service();
    playback_service();
    if (wheel_steps != 0 || event_count != 0 || keys.ok || keys.power) {
        last_input_ms = now;
    }
}

static bool input_is_quiet(void *context)
{
    (void)context;
    poll_input();
    return wheel_steps == 0 && event_count == 0;
}

static void load_covers_when_idle(void)
{
    if (screen_off || !covers_wanted() || playback_settling() ||
        millis() - last_input_ms < COVER_IDLE_MS) {
        return;
    }
    if (covers_service(input_is_quiet, 0)) {
        app.dirty = true;
    }
}

static void deliver_events(void)
{
    static const uint8_t WHEEL_DIVIDER[WHEEL_SPEEDS] = {2, 3, 1};
    static int wheel_rest;
    wheel_rest = screen_off ? 0 : wheel_rest + wheel_steps;
    wheel_steps = 0;
    int divider = app.locked ? 1 : WHEEL_DIVIDER[app.wheel_speed];
    int rows = wheel_rest / divider;
    wheel_rest -= rows * divider;
    if (rows != 0) {
        app_key(&app, APP_KEY_WHEEL, rows);
    }
    for (int index = 0; index < event_count; index++) {
        app_key(&app, events[index].key, events[index].amount);
    }
    event_count = 0;
}

static void render_frame(void)
{
    for (int top = 0; top < LCD_HEIGHT; top += STRIP_ROWS) {
        Canvas canvas = gfx_canvas(strip, LCD_WIDTH, top, STRIP_ROWS);
        app_draw(&app, &canvas);
        lcd_blit(0, top, LCD_WIDTH, STRIP_ROWS, strip);
        poll_input();
    }
    app_frame_done(&app);
}

static void draw_boot_rows(int top, int bottom, int step, const char *status)
{
    for (; top < bottom; top += STRIP_ROWS) {
        Canvas canvas = gfx_canvas(strip, LCD_WIDTH, top, STRIP_ROWS);
        boot_page_draw(&canvas, step, status);
        lcd_blit(0, top, LCD_WIDTH, STRIP_ROWS, strip);
    }
}

static void show_load_status(const char *status)
{
    draw_boot_rows(BOOT_STATUS_TOP, BOOT_STATUS_BOTTOM, BOOT_STEPS, status);
}

static void show_load_problem(const char *problem)
{
    if (problem != NULL) {
        show_load_status(problem);
        delay_ms(LOAD_PROBLEM_MS);
    }
}

static void show_scan_progress(void *context, int tracks)
{
    (void)context;
    if (tracks % 16 != 0) {
        return;
    }
    char text[40];
    text_format(text, sizeof text, "Found %u songs", (unsigned)tracks);
    show_load_status(text);
}

static bool read_font(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    (void)context;
    return fat_read(&card_fat, &font_entry, offset, buffer, length) == length;
}

static const char *load_extra_font(void)
{
    bool found = fat_find(&card_fat, "/extra.fnt", &font_entry) ||
                 fat_find(&card_fat, "/kanofw/extra.fnt", &font_entry);
    if (!found || font_entry.is_directory) {
        return "Font file not found (extra.fnt)";
    }
    fat_detect_contiguous(&card_fat, &font_entry);
    return font_file_open(read_font, 0, font_entry.size) ? NULL : "Font file is invalid";
}

static FatEntry library_entry;

static bool library_sector(uint32_t index, uint32_t *sector)
{
    return fat_file_sector(&card_fat, &library_entry, index, sector) &&
           *sector >= card_fat.data_start;
}

static bool read_library_sector(void *context, uint32_t index, void *buffer)
{
    uint32_t sector;
    return library_sector(index, &sector) && sdmmc_read(context, sector, 1, buffer);
}

static bool write_library_sector(void *context, uint32_t index, const void *buffer)
{
    uint32_t sector;
    return library_sector(index, &sector) && sdmmc_write(context, sector, buffer);
}

static bool open_library_file(LibraryDevice *device)
{
    if (!fat_find(&card_fat, "/kanofw.lib", &library_entry) || library_entry.is_directory) {
        return false;
    }
    fat_detect_contiguous(&card_fat, &library_entry);
    *device = (LibraryDevice){read_library_sector, write_library_sector, 0,
                              library_entry.size / LIBRARY_SECTOR_BYTES};
    return true;
}

static uint32_t frame_due;

static void show_animation_strip(int top, const uint16_t *pixels)
{
    lcd_blit(0, top, LCD_WIDTH, STRIP_ROWS, pixels);
}

static bool end_animation_frame(uint32_t frame_ms)
{
    lcd_backlight(true);
    frame_due += frame_ms;
    while ((int32_t)(frame_due - millis()) > 0) {
    }
    return !keys_poll().ok;
}

static bool play_card_animation(void)
{
    static const BootScreen SCREEN = {read_font, show_animation_strip, end_animation_frame};
    _Static_assert(sizeof strip == BOOT_ANIMATION_STRIP_BYTES, "one strip of the file per read");
    if (!fat_find(&card_fat, "/kanofw.ani", &font_entry)) {
        return false;
    }
    fat_detect_contiguous(&card_fat, &font_entry);
    frame_due = millis();
    return boot_animation_play(&SCREEN, strip);
}

static const char LOADING_TEXT[] = "Loading music...";

static void show_boot_name(void)
{
    enum { STEP_MS = 35 };
    lcd_fill_rect(0, 0, LCD_WIDTH, LCD_HEIGHT, 0);
    lcd_backlight(true);
    for (int step = 1; step <= BOOT_STEPS; step++) {
        draw_boot_rows(BOOT_NAME_TOP, BOOT_NAME_BOTTOM, step, "");
        delay_ms(STEP_MS);
    }
}

/* Without the intro it draws only the status rows, so the caller's page stays on screen. */
static void load_library(bool intro)
{
    bool core1_room = false;
    if (extra_ram_enable()) {
        uintptr_t base = EXTRA_RAM_BASE + CORE1_AREA_BYTES;
        uint32_t cover_bytes = covers_memory_needed();
        uint32_t ring_bytes = playback_ring_bytes();
        covers_set_memory((void *)base, cover_bytes);
        playback_set_ring((void *)(base + cover_bytes), ring_bytes);
        cover_bytes += ring_bytes;
        library_view_set_scratch((void *)base, cover_bytes);
        uint32_t audio_bytes = (playback_memory_needed() + 3u) & ~3u;
        uint32_t used = CORE1_AREA_BYTES + cover_bytes + audio_bytes;
        playback_set_memory((void *)(base + cover_bytes), audio_bytes);
        core1_room = used + library_view_memory_needed() <= CORE1_DECODER_BASE - EXTRA_RAM_BASE;
        library_view_set_memory((void *)(uintptr_t)(EXTRA_RAM_BASE + used),
                                used < EXTRA_RAM_BYTES ? EXTRA_RAM_BYTES - used : 0);
    }
    SdStatus status = sdmmc_start();
    card_sectors = status.present && status.failure == SD_OK ? status.card.sectors : 0;
    bool mounted = card_sectors != 0 && fat_mount(&card_fat, (BlockDevice){sdmmc_read, 0});
    if (intro) {
        if (!mounted || !play_card_animation()) {
            show_boot_name();
        }
        show_load_status(LOADING_TEXT);
    }
    if (mounted) {
        show_load_problem(load_extra_font());
        core1_load(&card_fat, core1_room);
        LibraryDevice library_file;
        bool library_found = open_library_file(&library_file);
        LibraryLoad load = library_view_load(&card_fat, library_found ? &library_file : NULL,
                                             show_scan_progress, 0);
        if (!load.memory_ok) {
            show_load_problem("Memory test failed");
        } else if (load.truncated) {
            char text[48];
            text_format(text, sizeof text, "Library full: first %u songs", (unsigned)load.tracks);
            show_load_problem(text);
        }
        if (load.saved == LIBRARY_NO_FILE) {
            show_load_problem("Library file not found (kanofw.lib)");
        } else if (load.saved == LIBRARY_STORE_FAILED) {
            show_load_problem("Library could not be saved");
        }
        show_load_problem(open_save_file());
    }
}

enum {
    USB_EXIT_HOLD_MS = 1000,
    USB_MESSAGE_MS = 2500
};

static UsbPanel usb_panel;

/* USB audio brings a packet every millisecond and holds only one, so it is polled every few rows. */
static void draw_usb_rows(int top, int bottom)
{
    for (; top < bottom; top += USB_STRIP_ROWS) {
        Canvas canvas = gfx_canvas(strip, LCD_WIDTH, top, USB_STRIP_ROWS);
        usb_panel_draw(&usb_panel, &canvas);
        lcd_blit(0, top, LCD_WIDTH, USB_STRIP_ROWS, strip);
        usb_poll();
        playback_service();
    }
}

static void show_usb_stage(UsbStage stage)
{
    usb_panel.stage = (uint8_t)stage;
    draw_usb_rows(0, LCD_HEIGHT);
}

static void start_app(bool intro)
{
    load_library(intro);
    app_init(&app, millis());
    if (save_file_load(&save_file, &saved_image)) {
        app_import(&app, &saved_image);
        wireless_import(&saved_image);
    }
}

static void run_usb_transfer(void)
{
    if (!usb_cable_present()) {
        app_notify(&app, "Connect the USB cable first");
        return;
    }
    if (card_sectors == 0) {
        app_notify(&app, "No SD card");
        return;
    }
    save_state();
    playback_shutdown();
    usb_panel.dac = false;
    show_usb_stage(USB_STAGE_STARTING);
    MscDisk disk = {sdmmc_read, sdmmc_write_sectors, card_sectors, 0};
    if (!usb_start(disk)) {
        show_usb_stage(USB_STAGE_FAILED);
        delay_ms(USB_MESSAGE_MS);
    } else {
        show_usb_stage(USB_STAGE_WAITING);
        uint32_t ok_since = 0;
        bool ok_down = false;
        while (usb_cable_present() && !usb_ejected()) {
            usb_poll();
            if (usb_configured() && usb_panel.stage != USB_STAGE_ACTIVE) {
                show_usb_stage(USB_STAGE_ACTIVE);
            }
            Keys keys = keys_poll();
            uint32_t now = millis();
            if (keys.ok && !ok_down) {
                ok_since = now;
            }
            ok_down = keys.ok;
            if (ok_down && now - ok_since >= USB_EXIT_HOLD_MS) {
                break;
            }
        }
        usb_stop();
    }
    show_usb_stage(USB_STAGE_UPDATING);
    start_app(false);
    while (keys_poll().ok) {
    }
    ok_button = (ButtonGesture){0};
    app.dirty = true;
}

static void receive_usb_audio(UsbAudioFormat format, const uint8_t *packet, uint32_t length)
{
    int frames = usb_audio_unpack(format, packet, length, playback_stream_left(),
                                  playback_stream_right(), USB_AUDIO_MAX_FRAMES);
    playback_stream_write(frames, usb_audio_correction(playback_stream_queued(), format.rate),
                          usb_audio_target_frames(format.rate));
}

static void run_usb_dac(void)
{
    if (!usb_cable_present()) {
        app_notify(&app, "Connect the USB cable first");
        return;
    }
    save_state();
    playback_shutdown();
    usb_panel.dac = true;
    usb_panel.volume = app.player.volume;
    show_usb_stage(USB_STAGE_STARTING);
    if (!usb_start_audio(receive_usb_audio)) {
        show_usb_stage(USB_STAGE_FAILED);
        delay_ms(USB_MESSAGE_MS);
    } else {
        UsbAudioFormat active = {0, 0};
        uint32_t ok_since = 0;
        bool ok_down = false;
        show_usb_stage(USB_STAGE_WAITING);
        while (usb_cable_present()) {
            usb_poll();
            playback_service();
            wireless_service();
            UsbAudioFormat format = {0, 0};
            bool streaming = usb_audio_stream(&format);
            if (format.rate != active.rate || format.bits != active.bits) {
                active = format;
                if (streaming && !playback_stream_open(format.rate, format.bits)) {
                    active = (UsbAudioFormat){0, 0};
                }
                usb_panel.rate = format.rate;
                usb_panel.bits = format.bits;
                show_usb_stage(streaming ? USB_STAGE_ACTIVE : USB_STAGE_WAITING);
            }
            uint32_t now = millis();
            Keys keys = keys_poll();
            int change = (repeat_button_update(&volume_up, keys.volume_up, now) ? 1 : 0) -
                         (repeat_button_update(&volume_down, keys.volume_down, now) ? 1 : 0);
            if (change != 0) {
                app_key(&app, APP_KEY_VOLUME, change);
                usb_panel.volume = app.player.volume;
                draw_usb_rows(USB_PANEL_VOLUME_TOP, USB_PANEL_VOLUME_BOTTOM);
            }
            if (keys.ok && !ok_down) {
                ok_since = now;
            }
            ok_down = keys.ok;
            if (ok_down && now - ok_since >= USB_EXIT_HOLD_MS) {
                break;
            }
        }
        usb_stop();
    }
    playback_shutdown();
    while (keys_poll().ok) {
    }
    ok_button = (ButtonGesture){0};
    app.dirty = true;
}

enum {
    UPDATE_MIN_PERCENT = 30,
    UPDATE_ANSWER_MS = 60000
};

static FatEntry update_entry;

static bool read_update_file(uint32_t offset, void *buffer, uint32_t length)
{
    return fat_read(&card_fat, &update_entry, offset, buffer, length) == length;
}

static void show_update_progress(uint32_t percent)
{
    char line[24];
    text_format(line, sizeof line, "%u%%", (unsigned)percent);
    lcd_fill_rect(0, 170, LCD_WIDTH, 24, 0);
    lcd_draw_text(20, 172, line, 0xFFFF, 0);
}

static const UpdateDevice UPDATE_DEVICE = {read_update_file, internal_read, internal_write,
                                           show_update_progress};

static bool update_confirmed(void)
{
    uint32_t shown_at = millis();
    uint32_t ok_since = shown_at;
    for (;;) {
        Keys keys = keys_poll();
        uint32_t now = millis();
        if (keys.volume_down || now - shown_at >= UPDATE_ANSWER_MS) {
            return false;
        }
        if (!keys.ok) {
            ok_since = now;
        } else if (now - ok_since >= USB_EXIT_HOLD_MS) {
            return true;
        }
    }
}

static void update_screen(const char *first, const char *second)
{
    lcd_fill_rect(0, 0, LCD_WIDTH, LCD_HEIGHT, 0);
    lcd_draw_text(20, 120, first, 0xFFFF, 0);
    lcd_draw_text(20, 140, second, 0xFFFF, 0);
}

static const char *install_update(void)
{
    static const char *const REFUSED[] = {NULL, "Not DAP Neo firmware", "kanofw.img is damaged",
                                          "No firmware slots found"};
    update_screen("Checking kanofw.img...", "");
    if (!internal_start()) {
        return "Internal storage not found";
    }
    fat_detect_contiguous(&card_fat, &update_entry);
    uint32_t version = 0;
    UpdateCheck check = updater_check(&UPDATE_DEVICE, update_entry.size, &version);
    if (check != UPDATE_OK) {
        return REFUSED[check];
    }
    char line[40];
    if (version != 0) {
        text_format(line, sizeof line, "Install V%u? Now: V%u", (unsigned)version,
                    (unsigned)FIRMWARE_VERSION);
    } else {
        text_format(line, sizeof line, "Install other firmware?");
    }
    update_screen(line, "Hold OK to install");
    lcd_draw_text(20, 160, "VOL- to cancel", 0xFFFF, 0);
    if (!update_confirmed()) {
        return "Update cancelled";
    }
    update_screen("Installing...", "Do not turn off");
    if (!updater_install(&UPDATE_DEVICE, update_entry.size)) {
        update_screen("Update failed. Keep it on", "and run the update again.");
        delay_ms(2 * USB_MESSAGE_MS);
        return "Update failed: run it again";
    }
    shut_down("Updated. Press Power.");
    return NULL;
}

static void run_firmware_update(void)
{
    BatteryState battery = device_battery();
    if (!battery.usb_power && battery.percent < UPDATE_MIN_PERCENT) {
        app_notify(&app, "Charge to 30% first");
        return;
    }
    if (card_sectors == 0 || card_fat.cluster_count == 0 ||
        !fat_find(&card_fat, "/kanofw.img", &update_entry) || update_entry.is_directory) {
        app_notify(&app, "No kanofw.img on the SD card");
        return;
    }
    save_state();
    playback_shutdown();
    app_notify(&app, install_update());
    for (Keys keys = keys_poll(); keys.ok || keys.volume_down; keys = keys_poll()) {
    }
    ok_button = (ButtonGesture){0};
    app.dirty = true;
}

static void watch_power(uint32_t now)
{
    static bool usb_connected;
    BatteryState battery = device_battery();
    if (battery.usb_power != usb_connected) {
        usb_connected = battery.usb_power;
        if (usb_connected) {
            last_input_ms = now;
            if (screen_off) {
                set_screen(true);
            }
        }
        app_usb_cable(&app, usb_connected);
    }
    if (app.player.playing || battery.usb_power) {
        last_busy_ms = now;
    }
    uint32_t idle_ms = now - last_input_ms < now - last_busy_ms ? now - last_input_ms
                                                                 : now - last_busy_ms;
    uint32_t screen_ms = power_choice_ms(POWER_SCREEN_TIMEOUT, app.screen_timeout);
    uint32_t off_ms = power_choice_ms(POWER_AUTO_OFF, app.auto_off);
    if (!screen_off && screen_ms != 0 && now - last_input_ms >= screen_ms) {
        set_screen(false);
    }
    if (app_take_power_off(&app) || (off_ms != 0 && idle_ms >= off_ms)) {
        shut_down(NULL);
    }
    if (low_battery_update(&low_battery, battery, now)) {
        shut_down("Battery low. Turning off.");
    }
    OutputAction action = output_watch_update(&output_watch, power_headphones_present(),
                                              wireless_connected(), app.player.playing, now);
    if (app.pause_on_unplug && action != OUTPUT_KEEP) {
        app_set_playing(&app, action == OUTPUT_RESUME);
    }
}

static void rescan_card(void)
{
    save_state();
    playback_shutdown();
    library_view_force_rescan();
    draw_boot_rows(0, LCD_HEIGHT, BOOT_STEPS, LOADING_TEXT);
    start_app(false);
}

int main(void)
{
    board_init();
    keys_init();
    start_app(true);
    render_frame();
    lcd_backlight(true);
    last_input_ms = millis();
    last_busy_ms = last_input_ms;
    for (;;) {
        service_region = "input";
        poll_input();
        service_region = "keys";
        deliver_events();
        service_region = "tick";
        app_tick(&app, millis());
        service_region = "save";
        save_when_due(millis());
        int usb_request = app_take_usb_request(&app);
        if (usb_request == APP_USB_STORAGE) {
            run_usb_transfer();
        } else if (usb_request == APP_USB_DAC) {
            run_usb_dac();
        } else if (usb_request == APP_RESCAN) {
            rescan_card();
        } else if (usb_request == APP_UPDATE) {
            run_firmware_update();
        }
        if (usb_request != APP_USB_NONE) {
            last_input_ms = millis();
        }
        service_region = "power";
        watch_power(millis());
        if (!screen_off && app_wants_frame(&app)) {
            service_region = "draw";
            render_frame();
        } else {
            service_region = "covers";
            load_covers_when_idle();
        }
    }
}
