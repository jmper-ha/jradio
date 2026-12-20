# Web interface

[← README](../README.en.md) · [Русский](web.md)

Opens in a browser at the device's address (shown at the bottom of the
settings screen) from a phone or a computer on the same network. Instead of
the digits you can type the name: `http://jradio-xxxx.local` - the one on the
"Network name" row of the Wi-Fi settings. Windows 10 and later, macOS, iOS
and Linux with Avahi understand it; on Android it depends on the version and
the browser. Nothing to
install. Russian and English, a dark and a light theme.

**There is no authentication and `Origin` is not checked. The interface is
meant for a trusted home network - do not expose it.**

## Pages

| Page | What is on it |
|---|---|
| **Player** (`/`) | What is playing, the cover, volume, position, buttons; the tone, loudness, auto volume and the station's volume behind a button beside the volume (a sheet from the bottom on a phone); source choice and the lists of stations, files and server folders; the sleep timer and the alarm |
| **Stations** (`/playlist`) | Two tabs. "Internet radio": the station list editor - name, address, picture, order by dragging, trying an address by ear right on the device. "FM" (there when the build has a tuner): the presets, the scan of the band, pictures. Above the tabs a shared Import and Export for both lists |
| **Settings** (`/settings`) | Everything the device has, plus Wi-Fi networks, the name, time and zone, weather, the alarm, the sleep timer, Yandex Music, Bluetooth speakers, the backup, About |
| **Remote** (`/remote`) | Learning the IR remote's keys; opened by a button in the settings when the build has a receiver |

On a phone the settings sections fold: one open, the rest as headers. Live
data (the player state, the lists, the settings) comes over a WebSocket, so an
open tab always shows what the device's screen shows - including the volume
turned on the encoder.

## The station list

A line is `name<TAB>url<TAB>letter`, with an optional fourth column - the
picture's file name. The letter says which name to show: `S` - the one the
stream announces, `L` - the one written in the list. Foreign playlists that
keep a volume correction in the third column are read too: the name and the
address are taken.

A station's picture is chosen in the browser, shrunk to 96 pixels and stored
on the device. The Import and Export buttons stand above the tabs and serve
both lists. Export gives `playlist.csv`, or `playlist.zip` with the pictures
when there are any; on a board with a tuner it is always the archive
`stations.zip`, holding `playlist.csv`, `fm_presets.csv` and the pictures of
both lists in `radio_img/`. Import takes the archive, any of those files on its
own, and a playlist.csv from elsewhere; it works out which list a file holds
(by its lines: a preset's second column is a frequency in kHz, a station's an
address) and puts it in the page's list in place of the one there, to be sent
to the device on Save. The order is changed by
dragging the handle left of the name (or with the arrow keys). Everything
goes to the device on Save. Up to 99 stations.

**Find stations.** A search of the open
[Radio Browser](https://www.radio-browser.info/) catalogue - about 50 000
stations: by name and genre at once, optionally by country, the most popular
first. A station can be listened to in the browser (▶) and added to the list;
its picture comes along by itself. The browser searches, not the radio. The
catalogue is a choice: the **jRadio copy** (the default) - a copy on GitHub Pages
([jradio-stations](https://github.com/jmper-ha/jradio-stations)), refreshed
once a day, which opens where the catalogue itself does not (from Russia its
server does not always answer) - or **radio-browser.info** directly, fresher.
If the chosen one does not answer, the page asks the other. Stations whose
address is longer than the radio can store are left out of the results.

**Find pictures.** For stations without a picture the page looks in the
catalogue: by the stream address first (reliable), then by name (worth a look;
similar stations are left unticked). "Use the ticked ones", and Save sends them
to the radio. The copy keeps the pictures of the stations most looked for (all
Russian, Ukrainian, Belarusian and Kazakh ones and the 5000 most popular
elsewhere) already scaled. The rest the radio fetches itself: stations' sites
mostly do not let a browser read their pictures. The radio refuses pictures
over 512 KB: fetching one would break up the sound.

Mind that the browser may reach the internet another way than the radio (a VPN,
say), and a station that plays in the browser may not open on the radio. The
"On the radio" button in a station's card checks that before saving.

## FM stations

The "FM" tab of the Stations page is there when the build has a tuner; the
address `/playlist#fm` opens the page on it, and the stations button on the
player page leads there while FM is playing. A row of the list is
"picture, frequency, name" and the buttons up, down, remove. "Scan" starts a
pass up the band on the device, shows which frequency it is at, and when it
ends replaces the list with what it found: after a warning, keeping the names
you gave and taking the RDS names for the rest. The list goes to the device at
once. A row's frequency can be corrected, and the "Frequency, MHz" field under
the list with its Add button puts a station on the end of the list without a
scan (101.2 or 101,2; 87.0 to 108.0 in steps of 0.1, no repeats). Such a
station takes its name over RDS once the device has played it. What you edit
by hand goes by "Save".

A picture belongs to the preset, not to the frequency: 101.2 is another
station in every city. The tile at the start of the row chooses a file, the
browser scales it to 160 pixels and 32 KB (PNG first, then JPEG) and sends it
with the list, when that is saved. "×" takes the picture off. The device shows
it in the player's tile while the tuner stands on that preset. The presets file
is `name<TAB>kHz[<TAB>picture]` a line, up to 40 stations.

## The remote

A table of functions with Learn and Forget buttons. While the page is open, a
pressed remote key lights its row, and an unlearned key is named by its code -
that is how a new remote's codes are found out. Learning waits 30 seconds for
a key; if none came, the page says so. More in
[The remote control](usage.en.md#the-remote-control).

## Backup

`GET /api/backup` gives a zip with seven files: `wifi.json` (the networks),
`settings.csv` (the settings), `yandex.json` (the token), `weather.json` (the
OpenWeatherMap key), `remote.csv` (the keys the remote was taught),
`fm_presets.csv` (the FM stations) and `levels.csv` (the stations' loudness
in LUFS the levelling has measured, and their hand nudges), and with them those stations' pictures,
`radio_img/<name>`. `POST /api/restore` takes the whole archive or one file;
the device checks all files before writing, writes them and reboots. The
station list is not in the archive - it has its own export on the Stations
page.

**The archive holds the Wi-Fi password, the token and the key in clear
text.** The device gives it to anyone on the local network. Keep the file as
you would a password.

## Firmware update

Once a day the radio reads `ota.json` of the latest GitHub release - put
there by the release build, see [Building](build.en.md). When the version is
newer the page shows a notice; Update downloads `ota-www.tar` and the
firmware for its own display, checks the size and SHA-256 against the
manifest and installs them with no question on the screen. The update from a
file (the `.bin` and `.tar` from the releases page) sends the archive first
and waits for a press of the encoder: the page uploads the files, the radio
checks them before writing. The web archive is a flat `www/<name>` list with
the version stamp first; other paths, links and an archive without the main
pages are refused. A firmware and an archive of different versions are not
installed together.

## API

| Endpoint | Purpose |
|---|---|
| `GET /api/status` | Wi-Fi and player state in one snapshot |
| `GET /api/playlist` | The station list as CSV |
| `POST /api/playlist` | Replace the whole list |
| `GET /api/stations` | The names of the active source's stations (on FM, rows "frequency name") and their pictures' names (`icon`); `?source=internet_radio` - always the radio, `?source=fm` - always the FM presets |
| `GET /api/fm/presets`, `POST /api/fm/presets` | The FM stations as `name<TAB>kHz[<TAB>picture]` text; the answer to a write is `{"count":…,"skipped":…}` |
| `POST /api/fm/scan`, `GET /api/fm/scan` | Start a pass up the band (409 if one is already running) and ask whether it is running, at which frequency, and what it has found |
| `GET /api/files` | The current folder of the drive |
| `GET /api/dlna` | The open folder of the media server; `searching` - the server is still being looked for |
| `GET /api/progress` | Position in the track, the buffer, the cover's signature, the sleep timer's remainder |
| `GET /api/cover` | The current cover, 96×96, BMP |
| `GET /api/settings` | The device's settings, the time zone list, the time server |
| `POST /api/settings` | One setting: `{"field":…,"value":…}` - including `timezone`, `ntp_server`, `weather*`, `screensaver*`, `alarm_*`, `fm_gain` (dB, -6 to +12), `theme` (`standard`/`contrast`/`custom`), the custom theme's colours `theme_ground`, `theme_text`, `theme_artist`, `theme_secondary`, `theme_dim`, `theme_accent`, `theme_saver` (`"#rrggbb"`) and `theme_reset` (`true` puts back the standard ones); `style` (`standard`/`minimal`, taking effect after a restart), the Minimal theme `min_theme` (`standard`/`custom`), its colours `min_theme_ground`, `min_theme_text`, `min_theme_artist`, `min_theme_station`, `min_theme_dim`, `min_theme_accent`, `min_theme_spectrum`, and `min_theme_reset`. The colours come only in the `GET`, not in the diffs |
| `POST /api/sleep-timer` | `{"minutes":45}`, zero switches it off |
| `GET /api/about` | The firmware, web interface and ESP-IDF versions |
| `GET /api/backup`, `POST /api/restore` | The backup, see above |
| `GET /api/ota` | The update's progress (`state`: `idle`, `receiving`, `confirm`, `restarting`, `failed`), the version and slot running; under `check`, the release's latest version, whether there is something to offer, and `history` - the changes of every version newer than the running one, newest first (`version`, `ru`, `en`) |
| `POST /api/ota/app` | A firmware from a file, as the request body; answers `{"version":…}` or `{"error":"wrong_display"}` and the like |
| `POST /api/ota/www?app=1` | The web archive; `app=1` says a firmware follows and the question is asked once |
| `POST /api/ota/action?do=…` | `check` - check now, `install` - download and install the release, `skip` - skip it, `auto&on=0/1` - the daily check |
| `POST /api/station-test` | Play an address on the device without touching the playlist |
| `POST /api/station-icon`, `GET /api/station-icon` | Upload / fetch a station's picture |
| `GET /api/icon-fetch?url=…` | The radio fetches a picture off another site: the first ask answers 202 "working", the next with the same address the picture itself or an error (413 over 512 KB, 415 not a picture, 502 the site would not give it, 409 busy with another address) |
| `GET /api/yandex`, `POST /api/yandex` | Link state and the account's stations; link, unlink, refresh |
| `GET /api/remote`, `GET /api/remote/last` | The remote's table; the last key received |
| `POST /api/remote/learn`, `POST /api/remote/forget` | `{"function":"volume_up"}` - learn / forget |
| `POST /api/wifi` | Save a network |
| `POST /api/wifi-scan`, `GET /api/wifi-scan` | Scan for networks (only while unconnected) and its result |
| `/ws` | Commands and live updates |

**WebSocket commands:** `player.play`, `player.pause`, `player.toggle`,
`player.next`, `player.previous_item`, `player.next_item`, `player.seek` (a
second), `player.like`, `player.dislike`, `source.select`, `source.open` (as the remote's source key - where it was left), `list.select`,
`browse.up`, `wifi.save`, `wifi.forget`, `wifi.prioritize`, `wifi.disconnect`.
Back come diffs of the `player`, `list`, `wifi` and `settings` sections. Big
things - the playlist, folders, the position, the cover - go over REST so as
not to load the socket.

Remote codes are written as `nec:<address>:<command>` (`nec:4:08`) or
`raw:<hash>` for a protocol the decoder does not know.

The alarm in the settings is nine fields: `alarm_enabled`, `alarm_time`
(`"07:30"`), `alarm_days` (a mask, bit 0 is Sunday, zero is refused),
`alarm_station` (a number counting from one), `alarm_volume`, `alarm_source`
(`"radio"` or `"fm"`), `alarm_fm_station` (a preset number counting from one),
`alarm_stop_enabled` and `alarm_stop_time` (`"11:00"`).

## How it works

The static files live in the data partition and are served gzipped, with an
`ETag`: after a data update an ordinary page reload is enough. Settings
changed in the browser apply on the device at once; ones changed on the
device reach the page within a quarter of a second. The language is stored by
the device, so the switch on the page and the row on the screen are one
switch.
