# KanOS

Custom firmware for the **Fosi Audio DAP Neo**, written from scratch. Formerly kanofw.

| Home | Now Playing | Lock screen |
|---|---|---|
| <img src="assets/screenshots/home.png" width="240" alt="Home screen with the album list"> | <img src="assets/screenshots/now-playing.png" width="240" alt="Now Playing screen with cover and seek bar"> | <img src="assets/screenshots/lock.png" width="240" alt="Lock screen with full-width cover"> |

## Features

- **Plays** FLAC (up to 24-bit / 192 kHz), WAV, Apple Lossless, AAC and MP3, gapless
- **Library** of up to 5,000 songs, with cover art, playlists and favorites
- **Sound:** 10-band EQ, ReplayGain, high/low headphone gain
- **Outputs:** headphone jack, Bluetooth, USB DAC
- **Fast USB file transfer** and your own start-up animation

## Install

> **Beta.** It has had little time on a player. Keep a way [back to stock](#back-to-stock).

Download `kanofw-1.1-beta.zip` from the [latest release](https://github.com/rizukikano/KanOS/releases/tag/1.1-beta) and unzip it. Then use **one** of these.

### From Fosi's firmware, without a driver

1. Connect the player by USB, with the SD card in it. Two drives appear: **DAP Sys** and the SD card.
2. Copy `kanofw.img` to **DAP Sys** and rename it to `RKNANOFW.IMG`.
3. Copy everything inside the `sdcard` folder to the **SD card**. Already used KanOS on this card? Skip `kanofw.sav` and `kanofw.lib`.
4. Eject both drives, unplug, and **take the SD card out**.
5. Press the **reset** pinhole, then **Power**. "KanOS" appears.
6. Hold **Power** to turn it off, put the card back, press **Power**.

### Over USB recovery mode

Use this if the steps above did not work. Needs [Python 3.8+](https://www.python.org/downloads/).

1. Install Rockchip **DriverAssistant** (once per PC), from the [drivers folder](https://github.com/danielNZ27/Fosi-Dap-Neo-firmware-restore-tool/tree/main/drivers).
2. Double-click `Install kanofw.cmd`.
3. Put the SD card in the PC, pick its drive, press **Copy**.
4. Press **Flash**. Turn the player off, unplug it, hold **VOL+ VOL- OK**, plug in USB, release after 3-5 seconds.
5. When it restarts, unplug, put the card back, press **reset**, then **Power**.

### Update from the SD card

Copy `kanofw.img` to the SD card, then **Settings → System → Update from SD card** and hold **OK**. ([Details](docs/GUIDE.md#updating); not yet tried on a player.)

### Back to stock

Follow the community [Fosi DAP Neo Restore Tool](https://github.com/danielNZ27/Fosi-Dap-Neo-firmware-restore-tool): enter recovery mode as in step 4 above, then run `python restore-stock.py`.

## Basic controls

| Key | Action |
|---|---|
| Wheel | Move; seek on Now Playing |
| OK tap / double press / hold | Select (play, pause) / back (menu) / open or close Now Playing |
| VOL+ / VOL- tap | Volume |
| VOL- / VOL+ hold | Next / previous song |
| Power tap / hold | Screen off / power off |

## Known issues

- USB file transfer has disconnected briefly, and one copied song was damaged. Check important copies.
- Crackling has been heard on the first song after power-on.
- Long song lists show at most 1,024 songs.
- No Ogg/Opus or HE-AAC.

## More

- [Full guide](docs/GUIDE.md): all controls, every feature, building and testing
- Build: `python build.py --standalone --version 247`

## License

GPL-3.0-or-later, see `LICENSE`. Fosi and NeoPod projects were used only for hardware facts. Fonts keep their own licences.
