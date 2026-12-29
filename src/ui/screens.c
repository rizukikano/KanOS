#include "device.h"
#include "format.h"
#include "wireless.h"

#include "ui.h"

#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION 0
#endif

enum {
    PILL_Y = 6,
    PILL_H = 32,
    LIST_Y = PILL_Y + PILL_H + 8,
    TEXT_ROW = 48,
    NUMBERED_ROW = 48,
    SECTION_GAP = 32,
    SETTING_ROW = 56,
    INFO_ROW = 30,
    EQ_BAND_ROW = 52,
    HINT_ROW = 46,
    WIRELESS_ROW = 40,
    BUTTON = 32,
    BUTTON_GAP = 8
};

static void bottom_padding(Ui *ui, int y)
{
    Rect screen;
    ui_deco(ui, (Rect){0, y, SCREEN_W, MARGIN}, -1, &screen);
}

static int page_title(Ui *ui)
{
    Rect screen;
    if (ui_deco(ui, (Rect){MARGIN, 6, SCREEN_W - 2 * MARGIN, FONT_DISPLAY.line_height}, -1,
                &screen)) {
        gfx_text(ui->canvas, &FONT_DISPLAY, screen.x, screen.y, app_view_title(ui->app, ui->view),
                 COLOR_TEXT, screen.w);
    }
    return 6 + FONT_DISPLAY.line_height + 10;
}

static bool build_no_music(Ui *ui)
{
    if (library_track_count() > 0) {
        return false;
    }
    ui_empty(ui, 60, "No music found", "Copy music to the SD card");
    return true;
}

static int track_rows(Ui *ui, int y, const TrackList *list, bool numbered)
{
    int height = numbered ? NUMBERED_ROW : TEXT_ROW;
    for (int index = 0; index < list->count; index++) {
        ui_track_row(ui, y + index * height, index, list->tracks[index], numbered);
    }
    return y + list->count * height;
}

static int album_row(Ui *ui, int y, int album)
{
    const Album info = library_album(album);
    char detail[64];
    text_format(detail, sizeof detail, info.year != 0 ? "%s \xE2\x80\xA2 %u" : "%s",
                library_artist(info.artist), (unsigned)info.year);
    ui_text_row(ui, y, ITEM_ALBUM, album, info.title, detail);
    return y + TEXT_ROW;
}

static int artist_row(Ui *ui, int y, int artist)
{
    char detail[24];
    int albums = library_artist_album_count(artist);
    text_format(detail, sizeof detail, albums == 1 ? "%d album" : "%d albums", albums);
    ui_text_row(ui, y, ITEM_ARTIST, artist, library_artist(artist), detail);
    return y + TEXT_ROW;
}

static int action_row(Ui *ui, int y, Action action, const char *label)
{
    ui_text_row(ui, y, ITEM_ACTION, action, label, NULL);
    return y + TEXT_ROW;
}

static const char *category_label(int category)
{
    return category == HOME_RECENT ? "Recent" : app_category_name(category);
}

static void category_row(Ui *ui)
{
    enum { PAD = 10, GAP = 2 };
    int selected = ui->app->home_category;
    int widths[HOME_CATEGORIES];
    int total = 0;
    int before = 0;
    for (int category = 0; category < HOME_CATEGORIES; category++) {
        widths[category] = gfx_text_width(&FONT_LABEL, category_label(category)) + 2 * PAD;
        before = category == selected ? total : before;
        total += widths[category] + (category > 0 ? GAP : 0);
        before += category < selected ? GAP : 0;
    }
    int room = SCREEN_W - 2 * MARGIN;
    int shift = before + widths[selected] / 2 - room / 2;
    shift = shift > total - room ? total - room : shift;
    shift = shift < 0 ? 0 : shift;
    Rect screen;
    bool focused;
    if (!ui_item(ui, (Rect){MARGIN, PILL_Y, room, PILL_H}, -1, ITEM_ACTION, ACTION_CATEGORIES,
                 &screen, &focused)) {
        return;
    }
    focused = focused || (ui->app->nav_focused && ui->app->nav_focus == 0);
    Rect outer = ui->canvas->clip;
    int top = screen.y > outer.y ? screen.y : outer.y;
    int bottom = screen.y + screen.h < outer.y + outer.h ? screen.y + screen.h : outer.y + outer.h;
    ui->canvas->clip = (Rect){screen.x, top, screen.w, bottom > top ? bottom - top : 0};
    int x = screen.x - shift;
    for (int category = 0; category < HOME_CATEGORIES; category++) {
        Rect chip = {x, screen.y, widths[category], PILL_H};
        bool current = category == selected;
        if (current) {
            gfx_round_rect(ui->canvas, chip, PILL_H / 2, focused ? COLOR_ACCENT : COLOR_TEXT);
        }
        gfx_text(ui->canvas, &FONT_LABEL, chip.x + PAD,
                 chip.y + (PILL_H - FONT_LABEL.line_height) / 2, category_label(category),
                 current ? COLOR_BLACK : COLOR_TEXT_2, 0);
        x += widths[category] + GAP;
    }
    ui->canvas->clip = outer;
}

static void build_home(Ui *ui)
{
    if (build_no_music(ui)) {
        return;
    }
    category_row(ui);
    int y = LIST_Y;
    TrackList list;
    switch (ui->app->home_category) {
    case HOME_ALBUMS:
        y = action_row(ui, y, ACTION_SEARCH_LETTER, "Find by letter");
        for (int album = 0; album < library_album_count(); album++) {
            y = album_row(ui, y, album);
        }
        break;
    case HOME_ARTISTS:
        y = action_row(ui, y, ACTION_SEARCH_LETTER, "Find by letter");
        for (int artist = 0; artist < library_artist_count(); artist++) {
            y = artist_row(ui, y, artist);
        }
        break;
    case HOME_GENRES:
        for (int genre = 0; genre < library_genre_count(); genre++) {
            ui_text_row(ui, y, ITEM_GENRE, genre, library_genre(genre), NULL);
            y += TEXT_ROW;
        }
        break;
    case HOME_FAVORITES:
        for (int album = 0; album < library_album_count(); album++) {
            if (app_album_liked(ui->app, album)) {
                y = album_row(ui, y, album);
            }
        }
        app_view_tracks(ui->app, ui->view, &list);
        y = track_rows(ui, y, &list, false);
        if (y == LIST_Y) {
            ui_empty(ui, y + 10, "Nothing liked yet", "Like songs and albums in Now Playing");
        }
        break;
    default:
        app_view_tracks(ui->app, ui->view, &list);
        y = track_rows(ui, y, &list, false);
        if (list.count == 0) {
            ui_empty(ui, y + 10, "Nothing played yet", "Songs you play show up here");
        }
        break;
    }
    bottom_padding(ui, y);
}

static void build_songs(Ui *ui)
{
    if (build_no_music(ui)) {
        return;
    }
    int y = action_row(ui, 0, ACTION_SHUFFLE_ALL, "Shuffle all");
    y = action_row(ui, y, ACTION_SEARCH_LETTER, "Find by letter");
    TrackList list;
    app_view_tracks(ui->app, ui->view, &list);
    bottom_padding(ui, track_rows(ui, y, &list, false));
}

static void build_playlists(Ui *ui)
{
    int y = 0;
    for (int playlist = 0; playlist < library_playlist_count(); playlist++) {
        char detail[24];
        int songs = library_playlist_size(playlist);
        text_format(detail, sizeof detail, songs == 1 ? "%d song" : "%d songs", songs);
        ui_text_row(ui, y, ITEM_PLAYLIST, playlist, library_playlist_name(playlist), detail);
        y += TEXT_ROW;
    }
    if (y == 0) {
        ui_empty(ui, 10, "No playlists", "Put .m3u or .m3u8 files on the card");
    }
    bottom_padding(ui, y);
}

static uint32_t total_minutes(const TrackList *list)
{
    uint32_t seconds = 0;
    for (int index = 0; index < list->count; index++) {
        seconds += library_track(list->tracks[index]).seconds;
    }
    return (seconds + 30) / 60;
}

static void round_button(Ui *ui, int x, int y, Action action, const Icon *icon, bool on)
{
    Rect screen;
    bool focused;
    if (!ui_item(ui, (Rect){x, y, BUTTON, BUTTON}, -1, ITEM_ACTION, action, &screen, &focused)) {
        return;
    }
    gfx_round_rect(ui->canvas, screen, BUTTON / 2, focused ? COLOR_TEXT : COLOR_CHIP);
    gfx_icon_centered(ui->canvas, icon, screen.x + BUTTON / 2, screen.y + BUTTON / 2,
                      focused ? COLOR_BLACK : on ? COLOR_ACCENT : COLOR_TEXT);
}

/* The title, then up to two small lines with the page's buttons to their right: Shuffle, and
   Favorite on an album page. While a button is highlighted its name replaces the small lines. */
static int heading(Ui *ui, const char *title, const char *detail, const char *more, int buttons)
{
    Rect screen;
    int y = 4;
    if (ui_deco(ui, (Rect){MARGIN, y, SCREEN_W - 2 * MARGIN, FONT_HEADING.line_height}, -1,
                &screen)) {
        gfx_text(ui->canvas, &FONT_HEADING, screen.x, screen.y, title, COLOR_TEXT, screen.w);
    }
    y += FONT_HEADING.line_height + (buttons > 0 ? 4 : 0);
    bool liked = buttons == 2 && app_album_liked(ui->app, ui->view->arg);
    uint16_t color = COLOR_TEXT_2;
    if (ui->view->focus < buttons) {
        detail = ui->view->focus == 0 ? "Shuffle" : liked ? "Remove from favorites" : "Add to favorites";
        more = NULL;
        color = COLOR_TEXT;
    }
    int lines = (more != NULL ? 2 : 1) * FONT_SMALL.line_height;
    int height = buttons > 0 ? BUTTON : lines;
    if (ui_deco(ui, (Rect){MARGIN, y, SCREEN_W - 2 * MARGIN - buttons * (BUTTON + BUTTON_GAP), height},
                -1, &screen)) {
        int text_y = screen.y + (height - lines) / 2;
        gfx_text(ui->canvas, &FONT_SMALL, screen.x, text_y, detail, color, screen.w);
        if (more != NULL) {
            gfx_text(ui->canvas, &FONT_SMALL, screen.x, text_y + FONT_SMALL.line_height, more, color,
                     screen.w);
        }
    }
    int x = SCREEN_W - MARGIN + BUTTON_GAP - buttons * (BUTTON + BUTTON_GAP);
    if (buttons > 0) {
        round_button(ui, x, y, ACTION_SHUFFLE_VIEW, &ICON_SHUFFLE_24, false);
    }
    if (buttons > 1) {
        round_button(ui, x + BUTTON + BUTTON_GAP, y, ACTION_LIKE_ALBUM,
                     liked ? &ICON_FAVORITE_24 : &ICON_FAVORITE_BORDER_24, liked);
    }
    return y + height + 8;
}

static void build_album(Ui *ui)
{
    int album = ui->view->arg;
    const Album info = library_album(album);
    TrackList list;
    app_view_tracks(ui->app, ui->view, &list);
    char line[48];
    text_format(line, sizeof line, "%u \xE2\x80\xA2 %d songs, %u min", (unsigned)info.year,
                list.count, (unsigned)total_minutes(&list));
    int y = heading(ui, info.title, library_artist(info.artist), line, 2);
    bottom_padding(ui, track_rows(ui, y, &list, true));
}

static void build_artist(Ui *ui)
{
    int artist = ui->view->arg;
    TrackList list;
    app_view_tracks(ui->app, ui->view, &list);
    char line[48];
    text_format(line, sizeof line, "%d albums \xE2\x80\xA2 %d songs", library_artist_album_count(artist), list.count);
    int y = heading(ui, library_artist(artist), line, NULL, 1);
    for (int album = 0; album < library_album_count(); album++) {
        if (library_album(album).artist == artist) {
            y = album_row(ui, y, album);
        }
    }
    bottom_padding(ui, y);
}

static void build_tracks(Ui *ui)
{
    TrackList list;
    app_view_tracks(ui->app, ui->view, &list);
    char line[48];
    bool queue = (ui->view->arg & 0xF) == SOURCE_QUEUE;
    text_format(line, sizeof line,
                queue ? "%d songs \xE2\x80\xA2 hold for options" : list.count == 1 ? "%d song" : "%d songs",
                list.count);
    int y = heading(ui, app_view_title(ui->app, ui->view), line, NULL, !queue && list.count > 0);
    bottom_padding(ui, track_rows(ui, y, &list, false));
}

static void build_player_menu(Ui *ui)
{
    const App *app = ui->app;
    const Queue *queue = &app->player.queue;
    static const char *const REPEATS[] = {"Repeat: off", "Repeat: all", "Repeat: one"};
    int y = action_row(ui, 0, ACTION_TOGGLE_LIKE,
                       app_is_liked(app, app_current_track(app)) ? "Remove from favorites"
                                                                 : "Add to favorites");
    y = action_row(ui, y, ACTION_TOGGLE_SHUFFLE, queue->shuffle ? "Shuffle: on" : "Shuffle: off");
    y = action_row(ui, y, ACTION_CYCLE_REPEAT, REPEATS[queue->repeat]);
    y = action_row(ui, y, ACTION_OPEN_QUEUE, "Up next");
    y += 8;
    ui_section(ui, y, library_album(ui->view->arg).title);
    y += SECTION_GAP;
    TrackList list;
    app_view_tracks(ui->app, ui->view, &list);
    bottom_padding(ui, track_rows(ui, y, &list, true));
}

/* Hold on a song or a saved device: what can be done with that one row. */
static void build_row_menu(Ui *ui)
{
    const App *app = ui->app;
    int target = ROW_ARG_TARGET(ui->view->arg);
    int track = app_row_track(app, ui->view);
    ui_section(ui, 0, app_view_title(app, ui->view));
    int y = SECTION_GAP;
    if (target == ROW_DEVICE) {
        y = action_row(ui, y, ACTION_FORGET_DEVICE, "Forget device");
    } else {
        if (target == ROW_TRACK && app_has_player(app)) {
            y = action_row(ui, y, ACTION_QUEUE_NEXT, "Play next");
            y = action_row(ui, y, ACTION_QUEUE_LAST, "Add to end of queue");
        }
        if (target == ROW_QUEUE_TRACK && ROW_ARG_VALUE(ui->view->arg) > app->player.queue.position) {
            y = action_row(ui, y, ACTION_QUEUE_REMOVE, "Remove from queue");
        }
        y = action_row(ui, y, ACTION_ROW_LIKE,
                       app_is_liked(app, track) ? "Remove from favorites" : "Add to favorites");
    }
    bottom_padding(ui, y);
}

static void brightness_row(Ui *ui, int y)
{
    Rect screen;
    bool focused;
    Rect rect = {MARGIN, y, SCREEN_W - 2 * MARGIN, SETTING_ROW};
    if (!ui_item(ui, rect, -1, ITEM_SETTING, SETTING_BRIGHTNESS, &screen, &focused)) {
        return;
    }
    bool adjusting = focused && ui->app->adjusting;
    if (focused) {
        gfx_round_rect(ui->canvas, screen, 10, COLOR_ROW_FOCUS);
    }
    gfx_text(ui->canvas, &FONT_TITLE, screen.x + 10, screen.y + 8, "Brightness", COLOR_TEXT, 0);
    char value[8];
    text_format(value, sizeof value, "%u", (unsigned)ui->app->brightness);
    gfx_text_right(ui->canvas, &FONT_TITLE, screen.x + screen.w - 10, screen.y + 8, value,
                   adjusting ? COLOR_ACCENT : COLOR_TEXT_2);
    int bar_x = screen.x + 10;
    int bar_w = screen.w - 20;
    int bar_y = screen.y + SETTING_ROW - 16;
    gfx_round_rect(ui->canvas, (Rect){bar_x, bar_y, bar_w, 4}, 2, COLOR_TRACK);
    int filled = bar_w * ui->app->brightness / BRIGHTNESS_MAX;
    gfx_round_rect(ui->canvas, (Rect){bar_x, bar_y, filled, 4}, 2,
                   adjusting ? COLOR_ACCENT : COLOR_TEXT);
    if (adjusting) {
        gfx_circle(ui->canvas, bar_x + filled, bar_y + 2, 6, COLOR_TEXT);
    }
}

static void hint_row(Ui *ui, int y, int setting, const char *title, const char *hint)
{
    Rect screen;
    bool focused;
    Rect rect = {MARGIN, y, SCREEN_W - 2 * MARGIN, HINT_ROW};
    if (!ui_item(ui, rect, -1, ITEM_SETTING, setting, &screen, &focused)) {
        return;
    }
    if (focused) {
        gfx_round_rect(ui->canvas, screen, 10, COLOR_ROW_FOCUS);
    }
    gfx_text(ui->canvas, &FONT_TITLE, screen.x + 10, screen.y + 5, title, COLOR_TEXT, 0);
    gfx_text(ui->canvas, &FONT_SMALL, screen.x + 10, screen.y + 26, hint, COLOR_TEXT_2,
             screen.w - 20);
}

static void info_row(Ui *ui, int y, const char *label, const char *value);

static const char *wireless_text(WirelessState state, char *name, int capacity)
{
    switch (state) {
    case WIRELESS_OFF:
        return "Off";
    case WIRELESS_STARTING:
        return "Starting";
    case WIRELESS_READY:
        return "On";
    case WIRELESS_SCANNING:
        return "Searching";
    case WIRELESS_CONNECTING:
        return "Connecting";
    case WIRELESS_CONNECTED:
        return wireless_connected_name(name, capacity) ? name : "Connected";
    default:
        return "Not responding";
    }
}

static void wireless_row(Ui *ui, int y, int value, const char *label, const char *right,
                         uint16_t right_color)
{
    Rect screen;
    bool focused;
    Rect rect = {MARGIN, y, SCREEN_W - 2 * MARGIN, WIRELESS_ROW};
    if (!ui_item(ui, rect, -1, ITEM_SETTING, value, &screen, &focused)) {
        return;
    }
    if (focused) {
        gfx_round_rect(ui->canvas, screen, 10, COLOR_ROW_FOCUS);
    }
    int right_width = gfx_text_width(&FONT_BODY, right);
    int label_width = screen.w - 24 - (right_width < 110 ? right_width : 110);
    gfx_text(ui->canvas, &FONT_TITLE, screen.x + 10, screen.y + 10, label, COLOR_TEXT, label_width);
    gfx_text_right(ui->canvas, &FONT_BODY, screen.x + screen.w - 10, screen.y + 12, right,
                   right_color);
}

static void bluetooth_settings_row(Ui *ui, int y)
{
    char name[WIRELESS_NAME_BYTES];
    WirelessState state = wireless_state();
    wireless_row(ui, y, SETTING_BT_OPEN, "Bluetooth", wireless_text(state, name, sizeof name),
                 state == WIRELESS_CONNECTED ? COLOR_ACCENT : COLOR_TEXT_2);
}

static void eq_value(Ui *ui, int right, int y, const char *text, bool editing)
{
    if (editing) {
        int width = gfx_text_width(&FONT_BODY, text) + 10;
        gfx_round_rect(ui->canvas, (Rect){right - width + 5, y - 2, width, FONT_BODY.line_height + 4},
                       6, COLOR_ACCENT);
    }
    gfx_text_right(ui->canvas, &FONT_BODY, right, y, text, editing ? COLOR_TEXT : COLOR_TEXT_2);
}

static void eq_band_row(Ui *ui, int y, int band)
{
    Rect screen;
    bool focused;
    Rect rect = {MARGIN, y, SCREEN_W - 2 * MARGIN, EQ_BAND_ROW};
    if (!ui_item(ui, rect, -1, ITEM_SETTING, SETTING_EQ_BAND + band, &screen, &focused)) {
        return;
    }
    const App *app = ui->app;
    int field = focused && app->eq_band == band ? app->eq_field : 0;
    if (focused) {
        gfx_round_rect(ui->canvas, screen, 10, COLOR_ROW_FOCUS);
    }
    EqBand entry = app->eq.bands[band];
    char text[16];
    text_format(text, sizeof text, "%u  %s", (unsigned)(band + 1),
                band == 0 ? "Low shelf" : band == EQ_BANDS - 1 ? "High shelf" : "Peak");
    gfx_text(ui->canvas, &FONT_LABEL, screen.x + 10, screen.y + 6, text, COLOR_TEXT_2, 0);
    int line = screen.y + 26;
    unsigned hertz = EQ_FREQUENCY_HZ[entry.frequency];
    if (hertz >= 1000) {
        text_format(text, sizeof text, hertz % 1000 != 0 ? "%u.%u kHz" : "%u kHz", hertz / 1000,
                    hertz % 1000 / 100);
    } else {
        text_format(text, sizeof text, "%u Hz", hertz);
    }
    eq_value(ui, screen.x + 84, line, text, field == 1);
    text_format(text, sizeof text, "%s%u dB", entry.gain > 0 ? "+" : entry.gain < 0 ? "-" : "",
                (unsigned)(entry.gain < 0 ? -entry.gain : entry.gain));
    eq_value(ui, screen.x + 146, line, text, field == 2);
    text_format(text, sizeof text, "Q %u.%u", (unsigned)(EQ_Q_TENTHS[entry.q] / 10),
                (unsigned)(EQ_Q_TENTHS[entry.q] % 10));
    eq_value(ui, screen.x + screen.w - 10, line, text, field == 3);
}

static void build_eq(Ui *ui)
{
    int y = page_title(ui);
    bool on = ui->app->eq.on;
    wireless_row(ui, y, SETTING_EQ_POWER, "Parametric EQ", on ? "On" : "Off",
                 on ? COLOR_ACCENT : COLOR_TEXT_2);
    y += WIRELESS_ROW + 4;
    int preset = app_eq_preset(ui->app);
    wireless_row(ui, y, SETTING_EQ_PRESET, "Preset", app_eq_preset_name(ui->app, preset),
                 COLOR_TEXT);
    y += WIRELESS_ROW + 4;
    char preamp[12];
    bool editing = ui->app->eq_band == EQ_BANDS && ui->app->eq_field != 0;
    text_format(preamp, sizeof preamp, ui->app->eq.preamp < 0 ? "-%u dB" : "0 dB",
                (unsigned)-ui->app->eq.preamp);
    wireless_row(ui, y, SETTING_EQ_PREAMP, "Preamp", preamp, editing ? COLOR_ACCENT : COLOR_TEXT);
    y += WIRELESS_ROW + 4;
    for (int band = 0; band < EQ_BANDS; band++) {
        eq_band_row(ui, y, band);
        y += EQ_BAND_ROW + 2;
    }
    y += 4;
    for (int slot = 0; slot < SAVE_PRESETS; slot++) {
        char label[24];
        text_format(label, sizeof label, "Save as my preset %d", slot + 1);
        wireless_row(ui, y, SETTING_EQ_SAVE + slot, label,
                     ui->app->eq_slots[slot][0][0] != 0 ? "Saved" : "Empty", COLOR_TEXT_2);
        y += WIRELESS_ROW + 2;
    }
    wireless_row(ui, y, SETTING_EQ_RESET, "Reset all bands", "", COLOR_TEXT_2);
    bottom_padding(ui, y + WIRELESS_ROW + 8);
}

static void build_usb(Ui *ui)
{
    static const char *const LABELS[] = {"File transfer", "USB DAC", "Charge only"};
    int y = 6;
    ui_section(ui, y, "USB connected");
    y += SECTION_GAP;
    for (int row = 0; row < 3; row++) {
        wireless_row(ui, y, SETTING_USB + row, LABELS[row], "", COLOR_TEXT_2);
        y += WIRELESS_ROW + 4;
    }
    bottom_padding(ui, y);
}

static void build_bluetooth(Ui *ui)
{
    int y = page_title(ui);
    char name[WIRELESS_NAME_BYTES];
    WirelessState state = wireless_state();
    bool on = state != WIRELESS_OFF && state != WIRELESS_NO_REPLY;
    wireless_row(ui, y, SETTING_BT_POWER, "Bluetooth",
                 state == WIRELESS_NO_REPLY ? "Not responding" : on ? "On" : "Off",
                 on ? COLOR_ACCENT : COLOR_TEXT_2);
    y += WIRELESS_ROW + 4;
    if (on) {
        wireless_row(ui, y, SETTING_BT_SCAN, "Search for devices",
                     state == WIRELESS_SCANNING ? "Searching" : "", COLOR_TEXT_2);
        y += WIRELESS_ROW + 4;
        const char *status = wireless_failed() ? "Could not connect"
                             : state == WIRELESS_CONNECTING ? "Connecting..."
                             : state == WIRELESS_CONNECTED
                                 ? wireless_text(state, name, sizeof name)
                                 : NULL;
        if (status != NULL) {
            info_row(ui, y, wireless_failed() || state == WIRELESS_CONNECTING ? "Status" : "Connected to",
                     status);
            y += INFO_ROW;
        }
        int count = wireless_list_count();
        if (count > 0) {
            y += 4;
            ui_section(ui, y, "Devices");
            y += SECTION_GAP;
        }
        for (int index = 0; index < count; index++) {
            WirelessEntry entry = wireless_list_entry(index);
            wireless_row(ui, y, SETTING_BT_DEVICE + index, entry.name,
                         entry.connected ? "Connected" : entry.saved ? "Saved" : "",
                         entry.connected ? COLOR_ACCENT : COLOR_TEXT_2);
            y += WIRELESS_ROW;
        }
    }
    bottom_padding(ui, y + 8);
}

static void info_row(Ui *ui, int y, const char *label, const char *value)
{
    Rect screen;
    if (!ui_deco(ui, (Rect){MARGIN, y, SCREEN_W - 2 * MARGIN, INFO_ROW}, -1, &screen)) {
        return;
    }
    gfx_text(ui->canvas, &FONT_BODY, screen.x + 10, screen.y + 6, label, COLOR_TEXT_2, 0);
    gfx_text_right(ui->canvas, &FONT_BODY, screen.x + screen.w - 10, screen.y + 6, value,
                   COLOR_TEXT);
}

static void power_row(Ui *ui, int y, int setting, const char *label, uint32_t duration_ms,
                      const char *none)
{
    char text[12];
    power_duration_text(text, sizeof text, duration_ms, none);
    wireless_row(ui, y, setting, label, text, duration_ms != 0 ? COLOR_TEXT : COLOR_TEXT_2);
}

static void build_power(Ui *ui, int y)
{
    const App *app = ui->app;
    power_row(ui, y, SETTING_SCREEN_TIMEOUT, "Screen off after",
              power_choice_ms(POWER_SCREEN_TIMEOUT, app->screen_timeout), "Never");
    y += WIRELESS_ROW;
    power_row(ui, y, SETTING_SLEEP_TIMER, "Sleep timer", (uint32_t)app->sleep_minutes * 60000u,
              "Off");
    y += WIRELESS_ROW;
    power_row(ui, y, SETTING_AUTO_OFF, "Turn off when idle",
              power_choice_ms(POWER_AUTO_OFF, app->auto_off), "Never");
    y += WIRELESS_ROW;
    wireless_row(ui, y, SETTING_UNPLUG_PAUSE, "Pause on unplug", app->pause_on_unplug ? "On" : "Off",
                 app->pause_on_unplug ? COLOR_TEXT : COLOR_TEXT_2);
    y += WIRELESS_ROW + 8;
    ui_section(ui, y, "Battery");
    y += SECTION_GAP;
    BatteryState battery = device_battery();
    char text[32];
    if (battery.known) {
        text_format(text, sizeof text, "%u%%", (unsigned)battery.percent);
    } else {
        text_format(text, sizeof text, "Measuring");
    }
    info_row(ui, y, "Level", text);
    y += INFO_ROW;
    text_format(text, sizeof text, "%u.%02u V", (unsigned)(battery.millivolts / 1000),
                (unsigned)(battery.millivolts % 1000 / 10));
    info_row(ui, y, "Voltage", text);
    y += INFO_ROW;
    info_row(ui, y, "Power",
             battery.charging ? "Charging" : battery.usb_power ? "USB, not charging" : "Battery");
    bottom_padding(ui, y + INFO_ROW);
}

static void time_text(char *text, size_t capacity, uint32_t milliseconds, bool tenths)
{
    uint32_t seconds = milliseconds / 1000;
    if (tenths) {
        text_format(text, capacity, "%u:%02u.%u", (unsigned)(seconds / 60), (unsigned)(seconds % 60),
                    (unsigned)(milliseconds % 1000 / 100));
    } else if (seconds >= 3600) {
        text_format(text, capacity, "%u:%02u:%02u", (unsigned)(seconds / 3600),
                    (unsigned)(seconds / 60 % 60), (unsigned)(seconds % 60));
    } else {
        text_format(text, capacity, "%u:%02u", (unsigned)(seconds / 60), (unsigned)(seconds % 60));
    }
}

static void build_diagnostics(Ui *ui)
{
    const App *app = ui->app;
    int y = page_title(ui);
    ui_section(ui, y, "Stopwatch");
    y += SECTION_GAP;
    char text[40];
    time_text(text, sizeof text, app_stopwatch_ms(app), true);
    wireless_row(ui, y, SETTING_STOPWATCH_TOGGLE, app->stopwatch_running ? "Stop" : "Start", text,
                 app->stopwatch_running ? COLOR_ACCENT : COLOR_TEXT);
    y += WIRELESS_ROW;
    wireless_row(ui, y, SETTING_STOPWATCH_RESET, "Reset", "", COLOR_TEXT_2);
    y += WIRELESS_ROW + 8;
    ui_section(ui, y, "System");
    y += SECTION_GAP;
    time_text(text, sizeof text, app->now, false);
    info_row(ui, y, "Uptime", text);
    y += INFO_ROW;
    BatteryState battery = device_battery();
    text_format(text, sizeof text, "%u mV", (unsigned)battery.millivolts);
    info_row(ui, y, "Battery", text);
    y += INFO_ROW;
    text_format(text, sizeof text, "%u KB free", (unsigned)(library_name_memory_free() / 1024));
    info_row(ui, y, "Name memory", text);
    y += INFO_ROW;
    text_format(text, sizeof text, "KanOS V%u", (unsigned)FIRMWARE_VERSION);
    info_row(ui, y, "Firmware", text);
    y += INFO_ROW + 8;
    info_row(ui, y, "Core 1", device_core1_status());
    y += INFO_ROW + 8;
    ui_section(ui, y, "Audio");
    y += SECTION_GAP;
    const AudioStats *audio = &app->diagnostics;
    if (audio->rate != 0) {
        text_format(text, sizeof text, "%u Hz, %u-bit", (unsigned)audio->rate, (unsigned)audio->bits);
    } else {
        text_format(text, sizeof text, "Idle");
    }
    info_row(ui, y, "Output", text);
    y += INFO_ROW;
    text_format(text, sizeof text, audio->core1 ? "%u%% core 1" : "%u%% (card %u%%)",
                (unsigned)audio->decode_percent, (unsigned)audio->card_percent);
    info_row(ui, y, "Decode load", text);
    y += INFO_ROW;
    text_format(text, sizeof text, "%u MHz", (unsigned)audio->cpu_mhz);
    info_row(ui, y, "CPU", text);
    y += INFO_ROW;
    text_format(text, sizeof text, "%u ms (%s)", (unsigned)app->gap_worst_ms,
                app->gap_worst_region != NULL ? app->gap_worst_region : "-");
    info_row(ui, y, "Longest gap", text);
    y += INFO_ROW;
    text_format(text, sizeof text, "%u / %u", (unsigned)audio->buffer_dropouts,
                (unsigned)audio->fifo_dropouts);
    info_row(ui, y, "Dropouts", text);
    bottom_padding(ui, y + INFO_ROW + 8);
}

static void build_sound(Ui *ui, int y)
{
    static const char *const REPLAY_NAMES[REPLAY_MODES] = {"Off", "Track", "Album"};
    const App *app = ui->app;
    wireless_row(ui, y, SETTING_EQ_OPEN, "Equalizer", app->eq.on ? "On" : "Off",
                 app->eq.on ? COLOR_ACCENT : COLOR_TEXT_2);
    y += WIRELESS_ROW + 4;
    wireless_row(ui, y, SETTING_REPLAY_GAIN, "Volume levelling", REPLAY_NAMES[app->replay_mode],
                 app->replay_mode != 0 ? COLOR_TEXT : COLOR_TEXT_2);
    y += WIRELESS_ROW + 4;
    wireless_row(ui, y, SETTING_GAIN, "Headphone gain", app->high_gain ? "High" : "Low",
                 app->high_gain ? COLOR_TEXT : COLOR_TEXT_2);
}

static void build_connections(Ui *ui, int y)
{
    bluetooth_settings_row(ui, y);
    y += WIRELESS_ROW + 4;
    hint_row(ui, y, SETTING_USB, "USB file transfer", "Plug into a computer, then tap");
    y += HINT_ROW + 4;
    hint_row(ui, y, SETTING_USB_DAC, "USB DAC", "Play the computer's sound here");
}

static void build_display(Ui *ui, int y)
{
    static const char *const START_NAMES[START_SCREENS] = {"Home", "All songs", "Playlist",
                                                           "Now Playing"};
    static const char *const WHEEL_NAMES[WHEEL_SPEEDS] = {"Normal", "Slow", "Fast"};
    const App *app = ui->app;
    brightness_row(ui, y);
    y += SETTING_ROW + 4;
    wireless_row(ui, y, SETTING_ACCENT, "Accent colour", ui_accent_name(app->accent), COLOR_ACCENT);
    y += WIRELESS_ROW + 4;
    wireless_row(ui, y, SETTING_BATTERY_STYLE, "Battery display",
                 chrome_battery_style_name(app->battery_style), COLOR_TEXT);
    y += WIRELESS_ROW + 4;
    wireless_row(ui, y, SETTING_START_SCREEN, "Open on", START_NAMES[app->start_screen],
                 COLOR_TEXT);
    y += WIRELESS_ROW + 4;
    wireless_row(ui, y, SETTING_WHEEL_SPEED, "Wheel speed", WHEEL_NAMES[app->wheel_speed],
                 COLOR_TEXT);
    bottom_padding(ui, y + WIRELESS_ROW);
}

static void build_system(Ui *ui, int y)
{
    char text[32];
    wireless_row(ui, y, SETTING_RESCAN, "Rescan SD card", "", COLOR_TEXT_2);
    y += WIRELESS_ROW + 4;
    wireless_row(ui, y, SETTING_UPDATE, "Update from SD card", "", COLOR_TEXT_2);
    y += WIRELESS_ROW + 4;
    wireless_row(ui, y, SETTING_DIAGNOSTICS_OPEN, "Diagnostics and stopwatch", "", COLOR_TEXT_2);
    y += WIRELESS_ROW + 8;
    ui_section(ui, y, "Library");
    y += SECTION_GAP;
    text_format(text, sizeof text, "%u", (unsigned)library_track_count());
    info_row(ui, y, "Songs", text);
    y += INFO_ROW;
    text_format(text, sizeof text, "%u", (unsigned)library_album_count());
    info_row(ui, y, "Albums", text);
    y += INFO_ROW;
    text_format(text, sizeof text, "%u", (unsigned)library_artist_count());
    info_row(ui, y, "Artists", text);
    y += INFO_ROW;
    text_format(text, sizeof text, "%u KB free", (unsigned)(library_name_memory_free() / 1024));
    info_row(ui, y, "Name memory", text);
    y += INFO_ROW + 8;
    ui_section(ui, y, "About");
    y += SECTION_GAP;
    text_format(text, sizeof text, "KanOS V%u", (unsigned)FIRMWARE_VERSION);
    info_row(ui, y, "Firmware", text);
    bottom_padding(ui, y + INFO_ROW);
}

static void build_settings(Ui *ui)
{
    static const char *const HINTS[SETTINGS_PAGES] = {
        "", "Equalizer, volume levelling, gain", "Bluetooth, USB",
        "Brightness, colour, wheel speed", "Screen off, sleep timer, battery",
        "Rescan, update, diagnostics"};
    if (ui->view->arg == SETTINGS_ROOT) {
        for (int page = SETTINGS_SOUND; page < SETTINGS_PAGES; page++) {
            hint_row(ui, (page - 1) * HINT_ROW, SETTING_PAGE + page, app_settings_name(page),
                     HINTS[page]);
        }
        return;
    }
    int y = page_title(ui);
    switch (ui->view->arg) {
    case SETTINGS_SOUND:
        build_sound(ui, y);
        break;
    case SETTINGS_CONNECTIONS:
        build_connections(ui, y);
        break;
    case SETTINGS_DISPLAY:
        build_display(ui, y);
        break;
    case SETTINGS_POWER:
        build_power(ui, y);
        break;
    default:
        build_system(ui, y);
        break;
    }
}

void screen_build(Ui *ui)
{
    switch (ui->view->kind) {
    case VIEW_HOME:
        build_home(ui);
        break;
    case VIEW_SONGS:
        build_songs(ui);
        break;
    case VIEW_PLAYLISTS:
        build_playlists(ui);
        break;
    case VIEW_ALBUM:
        build_album(ui);
        break;
    case VIEW_ARTIST:
        build_artist(ui);
        break;
    case VIEW_TRACKS:
        build_tracks(ui);
        break;
    case VIEW_SETTINGS:
        build_settings(ui);
        break;
    case VIEW_BLUETOOTH:
        build_bluetooth(ui);
        break;
    case VIEW_EQ:
        build_eq(ui);
        break;
    case VIEW_DIAGNOSTICS:
        build_diagnostics(ui);
        break;
    case VIEW_USB:
        build_usb(ui);
        break;
    case VIEW_PLAYER_MENU:
        build_player_menu(ui);
        break;
    case VIEW_ROW_MENU:
        build_row_menu(ui);
        break;
    default:
        break;
    }
}
