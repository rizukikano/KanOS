"""Render the UI on the PC through scripted key presses and save PNG screenshots.

    ..\\toolchains\\.venv\\Scripts\\python.exe tools\\ui_preview.py

Steps: w:N (wheel), spin:N (wheel, 30 ms apart), ok, back (double press), home (triple press), search (four presses), picking:N (letter box open), presses:N (most quick presses that count here), hold, vol:N, volhold:N
(volume key held), lock, usb:1 / usb:0 (cable in / out), panel:DAC,STAGE,RATE,BITS,VOLUME (the page of
a running USB mode, STAGE from UsbStage), boot:STEP,STATUS (the start-up page), ani:FRAMES,FILE (a start-up animation file up to that frame), t:MS (wait), shot:NAME. volume:N, row:N,
position:S, depth:N, request:N, category:N, tab:N and bar:N fail unless the volume, the highlighted row, the
playing position in whole seconds, the number of open pages, the AppUsb request, the Home category, the tab or
the highlight in the bottom bar (0 or 1) is that value.
Writes build/preview/<name>.png and build/preview/sheet.png. Fails if strip rendering and
whole-frame rendering ever differ.
"""
import struct
import subprocess
import sys
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
OUT = BUILD / "preview"
TOOL = BUILD / "ui_host.exe"
FONT = ROOT / "out" / "sdcard" / "extra.fnt"
ANIMATION = ROOT / "out" / "sdcard" / "kanofw.ani"
UI_SOURCES = sorted((ROOT / "src" / "ui").glob("*.c"))

SCENARIOS = [
    ["shot:01_home"],
    ["back", "shot:02_home_artists", "back", "shot:03_home_genres", "back", "shot:04_home_recent", "back", "shot:05_home_favorites", "back", "shot:06_home_loop"],
    ["w:-3", "row:0", "w:1", "row:1", "back", "row:0", "category:1", "w:-1", "row:0", "category:1"],
    ["ok", "shot:07_album", "w:1", "ok", "shot:08_album_playing", "back", "shot:09_home_playing"],
    ["ok", "w:-1", "row:1", "shot:107_favorite_button", "ok", "w:1", "shot:10_album_liked", "back", "back", "back", "back", "back", "category:4", "shot:11_favorites"],
    ["back", "ok", "shot:12_artist", "ok", "shot:13_artist_album"],
    ["back", "back", "ok", "shot:14_genre"],
    ["home", "w:1", "ok", "shot:15_all_songs"],
    ["home", "w:2", "ok", "shot:16_playlists", "ok", "shot:17_playlist"],
    ["w:3", "home", "bar:1", "row:3", "shot:18_bar_from_list", "home", "bar:0", "row:3"],
    ["home", "shot:19_nav_focus"],
    ["ok", "ok", "hold", "t:20000", "shot:20_player", "back", "shot:21_player_menu", "w:2", "ok", "shot:22_menu_repeat", "hold", "shot:58_back_to_player"],
    ["w:1", "ok", "ok", "hold", "shot:63_player_mp3", "ok", "shot:64_player_paused"],
    ["ok", "ok", "hold", "back", "ok", "shot:23_liked_toast", "hold", "shot:65_player_liked"],
    ["ok", "ok", "hold", "vol:3", "volume:15", "shot:24_player_volume", "volhold:-1", "shot:66_player_next",
     "t:3000", "w:3", "position:4", "shot:80_player_seek_marker", "t:400", "position:13", "shot:81_player_seeked",
     "w:2", "w:-1", "t:1000", "position:16", "w:1", "t:1000", "position:17"],
    ["ok", "ok", "vol:3", "shot:67_list_volume"],
    ["ok", "ok", "hold", "back", "w:3", "ok", "shot:59_up_next", "w:2", "hold", "shot:60_up_next_removed", "t:2500", "ok", "shot:61_up_next_jumped", "hold", "shot:62_back_to_menu"],
    ["w:1", "spin:4", "spin:4", "spin:3", "t:400", "shot:43_fast_spin", "hold", "w:-9", "w:-1", "shot:44_back_at_top"],
    ["w:2", "ok", "shot:25_cjk_album", "w:1", "ok", "hold", "shot:26_cjk_player"],
    ["back", "shot:27_cjk_artists"],
    ["home", "w:3", "ok", "shot:28_settings", "w:2", "ok", "ok", "w:-4", "shot:29_settings_adjust"],
    ["home", "w:3", "ok", "ok", "ok", "ok", "w:2", "ok", "ok", "w:5", "shot:30_equalizer", "ok", "w:-3",
     "shot:31_equalizer_q"],
    ["lock", "shot:32_lock_idle", "w:-3", "unlock:0", "w:9", "unlock:9", "shot:33_lock_progress", "w:-4", "unlock:5",
     "w:-9", "unlock:0", "w:6", "t:3000", "unlock:0", "shot:36_lock_reset", "w:17", "locked:1", "shot:37_lock_almost",
     "w:1", "locked:0", "shot:34_unlocked"],
    ["lock", "spin:-18", "spin:-18", "locked:1", "unlock:0"],
    ["ok", "ok", "lock", "t:21000", "w:9", "shot:110_lock_scrolling", "w:-9", "unlock:0", "shot:111_lock_scrolled_back"],
    ["ok", "ok", "lock", "t:21000", "shot:46_lock_playing", "ok", "vol:2", "shot:49_lock_paused",
     "volhold:-1", "shot:76_lock_next", "volhold:1", "shot:77_lock_previous"],
    ["lock", "spin:17", "spin:1", "spin:3", "spin:-2", "spin:3", "row:0", "shot:78_unlock_wheel_ignored",
     "t:500", "w:2", "row:2", "shot:79_unlock_wheel_active"],
    ["w:2", "ok", "ok", "lock", "shot:35_lock_cjk"],
    ["w:1", "ok", "ok", "lock", "t:21000", "shot:75_lock_cover"],
    ["home", "w:3", "ok", "w:4", "ok", "w:2", "ok", "depth:3", "shot:55_diagnostics", "ok", "t:2500", "shot:56_stopwatch_running", "ok", "w:1", "ok", "shot:57_stopwatch_reset"],
    ["home", "w:3", "ok", "w:2", "ok", "w:4", "ok", "shot:69_wheel_speed", "back", "row:2", "w:2", "ok", "shot:66_rescan_row"],
    ["home", "w:3", "ok", "w:2", "ok", "w:2", "shot:70_battery_row", "ok", "shot:71_battery_icon", "ok", "shot:72_battery_percent", "ok", "shot:73_battery_hidden", "ok", "shot:74_battery_default"],
    ["home", "w:3", "ok", "ok", "w:1", "ok", "w:1", "ok", "shot:67_button_rows"],
    ["home", "w:3", "ok", "ok", "ok", "w:2", "ok", "w:-6", "shot:68_eq_preamp"],
    ["home", "w:3", "ok", "ok", "ok", "w:1", "ok", "shot:52_eq_preset", "w:6", "ok", "shot:53_eq_slot_saved", "w:3", "shot:54_eq_bottom"],
    ["home", "w:3", "ok", "w:1", "ok", "shot:99_connections", "ok", "shot:50_bluetooth", "w:3", "shot:51_bluetooth_devices"],
    ["home", "w:3", "ok", "w:2", "ok", "w:1", "ok", "ok", "ok", "ok", "shot:47_accent_blue", "back", "back", "shot:48_home_blue"],
    ["home", "w:3", "ok", "w:3", "ok", "w:1", "ok", "ok", "t:1000", "shot:38_settings_power", "w:2", "ok", "shot:39_settings_unplug", "w:9", "t:600", "shot:40_settings_battery", "back", "row:3", "w:1", "ok", "w:12", "t:600", "shot:41_settings_about", "w:-1", "t:600", "shot:42_settings_back"],
]


SCENARIOS += [
    ["usb:1", "depth:2", "shot:82_usb_choice", "ok", "request:1", "w:1", "ok", "request:2", "usb:0", "depth:1",
     "shot:83_usb_unplugged"],
    ["usb:1", "w:2", "ok", "request:0", "depth:1", "usb:0", "depth:1"],
    ["usb:1", "back", "depth:1"],
    ["ok", "ok", "lock", "usb:1", "depth:3", "shot:84_usb_from_lock", "hold", "depth:4", "usb:0",
     "depth:3", "shot:85_usb_unplugged_under_player", "hold", "depth:2"],
    ["home", "usb:1", "shot:86_usb_over_bar", "w:1", "row:1", "usb:0", "depth:1", "w:1", "row:1"],
    ["ok", "back", "w:1", "ok", "ok", "hold", "back", "w:3", "ok", "usb:1", "usb:0", "usb:1",
     "shot:87_usb_deep"],
    ["panel:0,0,0,0,0", "shot:88_transfer_starting", "panel:0,1,0,0,0", "shot:89_transfer_waiting",
     "panel:0,2,0,0,0", "shot:90_transfer_connected", "panel:0,3,0,0,0", "shot:91_transfer_failed",
     "panel:0,4,0,0,0", "shot:98_transfer_updating"],
    ["panel:1,0,0,0,12", "shot:92_dac_starting", "panel:1,1,0,0,0", "shot:93_dac_waiting_muted",
     "panel:1,2,44100,16,12", "shot:94_dac_playing", "panel:1,2,48000,24,30", "shot:95_dac_playing_loud",
     "panel:1,3,0,0,12", "shot:96_dac_failed"],
    ["home", "w:3", "ok", "w:2", "ok", "w:1", "ok", "ok", "ok", "ok", "panel:1,2,48000,24,12", "shot:97_dac_blue"],
    ["home", "w:3", "ok", "depth:1", "w:1", "ok", "depth:2", "w:1", "ok", "request:1", "w:1", "ok", "request:2",
     "usb:1", "depth:3", "usb:0", "depth:2", "row:2", "back", "depth:1", "row:1", "w:3", "ok", "ok", "request:3",
     "w:1", "ok", "request:4"],
    ["ok", "ok", "back", "home", "w:3", "ok", "ok", "ok", "hold", "back", "w:3", "ok", "depth:6",
     "usb:1", "depth:6", "usb:0", "depth:5"],
    ["w:3", "back", "category:1", "row:0", "shot:108_double_next", "back", "back", "back", "category:4", "back",
     "category:0", "depth:1", "bar:0"],
    ["ok", "ok", "hold", "depth:3", "home", "depth:1", "row:0", "bar:0", "home", "bar:1", "home", "bar:0",
     "w:2", "home", "row:2", "bar:1", "w:1", "ok", "tab:1", "back", "bar:1", "back", "bar:0", "home",
     "tab:0", "bar:0"],
    ["ok", "ok", "back", "row:0", "hold", "depth:2", "home", "back", "back", "back", "category:3", "home", "hold", "bar:0", "depth:2"],
    ["ok", "row:2", "w:-2", "row:0", "shot:109_shuffle_button", "ok", "hold", "depth:3"],
    ["search", "picking:1", "shot:45_picker", "w:3", "shot:112_picker_moved", "ok", "picking:0", "depth:1"],
    ["back", "search", "picking:1", "w:2", "back", "picking:0", "row:0", "category:1"],
    ["search", "home", "picking:0", "home", "back", "back", "category:2", "search", "picking:0"],
    ["presses:4", "back", "presses:4", "back", "presses:3", "w:1", "ok", "presses:3", "lock", "presses:2"],
    ["home", "w:1", "ok", "tab:1", "presses:4", "search", "picking:1", "shot:113_songs_picker", "w:7", "ok",
     "picking:0", "depth:2", "presses:3", "shot:114_songs_letter", "ok", "t:1000", "shot:115_letter_playing",
     "hold", "depth:3", "hold", "depth:2", "back", "depth:1", "tab:1", "row:0"],
    ["home", "w:1", "ok", "w:2", "search", "ok", "depth:2", "shot:116_songs_letter_s", "back", "row:2",
     "search", "w:99", "shot:117_songs_last_letter", "ok", "depth:2", "shot:118_songs_cjk", "home", "tab:0", "depth:1"],
    ["home", "w:1", "ok", "search", "w:-9", "back", "picking:0", "depth:1", "search", "hold", "picking:0", "depth:1",
     "back", "tab:1", "bar:1", "search", "picking:1", "bar:0", "home", "tab:0", "picking:0"],
    ["boot:0,", "shot:100_boot_blank", "boot:4,", "shot:101_boot_early", "boot:9,", "shot:102_boot_middle",
     "boot:16,Loading music...", "shot:103_boot_loading", "boot:16,Found 1024 songs", "shot:104_boot_found",
     "boot:16,Library file not found (kanofw.lib)", "shot:105_boot_problem"],
    [step for frame in (4, 9, 15, 21, 27, 30, 33, 37, 48)
     for step in (f"ani:{frame},{ANIMATION}", f"shot:106_animation_{frame:02}")],
]


def compile_tool():
    BUILD.mkdir(exist_ok=True)
    subprocess.run([sys.executable, "-m", "ziglang", "cc", "-std=c11", "-O1", "-Wall", "-Wextra",
                    "-Werror", "-fsanitize=undefined", "-fno-sanitize-trap=all",
                    f"-I{ROOT / 'src' / 'ui'}", f"-I{ROOT / 'src' / 'fs'}", f"-I{ROOT / 'src' / 'media'}", "-o", str(TOOL), str(ROOT / "tests" / "ui_host.c"), str(ROOT / "tests" / "library_sample.c"), str(ROOT / "tests" / "audio_sim.c"), str(ROOT / "src" / "media" / "eq_tables.c"), str(ROOT / "src" / "media" / "eq.c"),
                    *map(str, UI_SOURCES)], check=True)


def to_png(raw_path, png_path):
    data = raw_path.read_bytes()
    pixels = struct.unpack(f"<{len(data) // 2}H", data)
    image = Image.new("RGB", (240, 320))
    image.putdata([((p >> 11) * 255 // 31, (p >> 5 & 63) * 255 // 63, (p & 31) * 255 // 31)
                   for p in pixels])
    image.save(png_path)
    raw_path.unlink()
    return image


def contact_sheet(images):
    columns = 5
    rows = (len(images) + columns - 1) // columns
    sheet = Image.new("RGB", (columns * 252, rows * 344), (40, 40, 40))
    draw = ImageDraw.Draw(sheet)
    for index, (name, image) in enumerate(images):
        x, y = index % columns * 252 + 6, index // columns * 344 + 20
        sheet.paste(image, (x, y))
        draw.text((x, y - 16), name, fill=(230, 230, 230))
    sheet.save(OUT / "sheet.png")


README_SHOTS = {"01_home": "home", "07_album": "album", "63_player_mp3": "now-playing",
                "75_lock_cover": "lock", "28_settings": "settings", "30_equalizer": "equalizer"}


def readme_shots(images):
    folder = ROOT / "assets" / "screenshots"
    folder.mkdir(parents=True, exist_ok=True)
    for name, image in images:
        if name in README_SHOTS:
            image.resize((480, 640), Image.NEAREST).save(folder / f"{README_SHOTS[name]}.png",
                                                         optimize=True)


def main():
    compile_tool()
    OUT.mkdir(parents=True, exist_ok=True)
    images = []
    for steps in SCENARIOS:
        subprocess.run([str(TOOL), str(OUT), f"font:{FONT}", *steps], check=True)
        for step in steps:
            if step.startswith("shot:"):
                name = step[5:]
                images.append((name, to_png(OUT / f"{name}.raw", OUT / f"{name}.png")))
    contact_sheet(images)
    readme_shots(images)
    print(f"{len(images)} screenshots in {OUT}")


if __name__ == "__main__":
    main()
