# Changelog

[← README](../README.en.md) · [Русский](changelog.md)

What each version added and fixed, briefly. The firmware files are in the
[releases](https://github.com/jmper-ha/jradio/releases); the step-by-step
detail is in the commit history.

## v1.19.0 — 26 December 2026

New:
- Song recognition by sound through Shazam: the radio listens for a few
  seconds and shows the performer, the title and the cover. In the
  settings ("Song recognition", the "Internet radio" group) - "Off",
  "Remote only" or "All the time". "All the time" names the songs of
  stations that send no titles - right after each song ends - of FM,
  when the tuner's sound passes through the board, and of files with no
  tags or no cover. The remote's "What's playing?" key asks
  in either mode, even when a title is already up; while the recognition
  runs, a note pulses in the middle of the screen -
  [more](usage.en.md#song-recognition). Not affiliated with Apple or
  Shazam: the access is unofficial and may stop working.
- Song covers on internet radio: in place of the station's picture, the
  cover of the song playing now, by the title in the stream. Looked up in
  Deezer, in Yandex Music (when an account is linked) and in iTunes,
  Russian songs in the Russian store. Turned on in the settings ("Track
  covers"), off by default.
- Auto brightness from a BH1750 light sensor on the I2C bus: the
  backlight follows the room, from 5% in the dark to 100% in bright
  light. The screensaver is then lit like the screen -
  [more](hardware.en.md#light-sensor-bh1750).
- The "Static clock" screensaver - a clock that stands still in the
  middle of the screen.
- Seeking from the remote: two new functions, "Seek back" and "Seek
  forward", learned on the remote page. They work on files from the stick and the
  card and on the media server.
- A second encoder: the first stays the sound - the volume, the pause at
  once with no delay, the way to the home screen - and the second does the
  choosing: its turn steps tracks, presets and stations (a radio station
  starts once the knob stops), its press opens the list, a double press
  scrubs or tunes FM by hand, its hold closes the list and, tuning by hand,
  saves the frequency to the presets. On Yandex the hold is "Like" and the
  double press "Dislike". Wired in "Hardware" -
  [more](usage.en.md#two-encoders).
- Press and turn the encoder to open the quick panel - for boards without
  the Quick_menu button, so the sleep timer, the alarm and the brightness
  are in reach of a single encoder.
- The quick panel has "Like" and "Dislike" while Yandex Music plays, so
  tracks can be marked without buttons.
- FM on the classic look: the stereo mark is two rings, as on Minimal, and
  stereo, the signal level and RDS no longer flicker at the edge of
  reception.

## v1.18.1 — 21 December 2026

Fixed:
- A radio without the Bluetooth module did not sleep: the sleep button or
  the remote rebooted it instead, and it seemed to wake straight away.
  Came with v1.18.0.
- The Minimal style on the 320x170 display: the alarm's bell and the sleep
  timer ran over the station number in the status row. The source is
  labelled short there now - "RADIO", "YANDEX".

New:
- The LCDwiki ES3N28P board - the ES3C28P without touch, its own entry in
  the flasher; driven by an encoder on the expansion socket.
- On the ES3C28P and ES3N28P a DAC of one's own can take the board's codec's
  place - a PCM5102 or ES9038Q2M on the expansion socket, an SSM3582 on the
  I2C socket as well -
  [more](hardware.en.md#the-lcdwiki-es3c28p-and-es3n28p-boards).

## v1.18.0 — 20 December 2026

New:
- The Minimal style - a second look for every screen: a black ground, grey
  text and one amber accent, the Roboto Condensed typeface, no covers, a
  segmented spectrum, a seven-segment clock. One frame for every source: at
  the bottom, the buffer's line for the radio and Yandex Music, the position
  in the track for files and the media server, the band with a needle for
  FM. Switched on in the settings (Style, in the Display group), taking
  effect after a restart - on the web, changing the style offers to restart
  the radio there and then; on every display in the list, lying down and
  standing up - [more](usage.en.md#the-minimal-style).
- Minimal has themes of its own: Standard and Custom - seven colours set on
  the web, the spectrum analyser's among them.
- Minimal on a touch screen: a tap on the source's name opens a row of the
  other sources, a tap on the temperature the weather, a tap on the heart
  Like / Dislike beside it.
- Ethernet: a W5500 module on SPI3 beside the microSD card - a network
  cable in place of the Wi-Fi, with an address of its own by DHCP. While the
  cable is in, the Wi-Fi is off and a network mark stands in place of its
  bars; pull the cable and the Wi-Fi comes back by itself, with no break in
  what was playing. Set in the configurator's "Ethernet (W5500)"
  section - [more](hardware.en.md#ethernet-the-w5500-module).
- The LCDwiki ES3C28P board - a 2.8" IPS 320x240 on the ILI9341V with a
  capacitive touch panel and an ES8311 codec driving the on-board speaker.
  No build of its own: in the flasher it is a choice under "Board", like the
  JC3248W535, and the firmware is the ILI9341 one. The expert mode adds a USB
  drive on the USB-C, a W5500 and the card slot's
  lines - [more](hardware.en.md#the-lcdwiki-es3c28p-and-es3n28p-boards).
- The ES8311 codec as a DAC: set up over I2C at boot, given its master clock
  (MCLK) by the S3.
- Minimal: the status row shows a bell while an alarm is set, or the time
  left on the sleep timer - the timer wins.
- The flasher saves the whole firmware as one image file - for a flashing
  tool of your own or to flash later without the internet: a button in the
  "One image file" card, written from address 0.

Fixed:
- The FM tuner goes back to its station by itself when knocked off it:
  before, the station could turn into hiss until the source was switched
  away and back. The chip is checked once a second, and the frequency it is
  put back on is the one asked for, not one read back.
- Switching sources no longer flashes the previous source's text in the
  track line - such as FM's "Stereo, signal 5/5" on the Yandex Music screen.
- The web's Yandex tab switches to Yandex Music even if no wave has been
  started yet.
- ST7789 320x170: the Clock screensaver no longer drifts off the edge of the
  screen.
- The amplifier's MUTE line closes when a phone is paused in the Bluetooth
  speaker mode: before, the amplifier was left open although the radio knew
  of the pause.
- The loudness on the quick panel changes at once, without waiting for the
  settings to be written.

## v1.17.0 — 12 December 2026

New:
- The Guition JC3248W535 board - a 3.5" 320x480 IPS on an AXS15231B over
  QSPI with capacitive touch. Lying down (480x320) and standing up
  (320x480), both builds in the flasher. The hardware editor shows the
  P1-P4 connectors beside the module, with the Bluetooth module on P3/P4.
  A USB drive on it is for the expert mode: it takes the only USB-C, the
  log and Improv move to P1's UART, and the drive needs its 5 V from an
  OTG cable with power of its own.
- A board with a touch panel can do without an encoder.
- A one-channel amplifier (the JC3248W535's NS4168) gets the (L+R)/2 mix,
  so what plays only on the left is not lost. S/PDIF stays stereo.
- Touch: the update window has Install and Cancel buttons; the weather in
  the status strip opens the weather face with the forecast for three
  seconds; the heart opens a strip of its own with Like and Dislike.
- Touch: the station, file and Yandex wave lists have a scrollbar on the
  right to drag with a finger. On numbered lists the row's number shows
  beside the finger.
- Touch: a tap on the volume level at the player's bottom right draws a
  line by the right edge - a hint where the volume is set. The volume
  strip now runs to the top of the screen and no longer opens the quick
  panel.
- An "S/PDIF" key on the remote switches the output to S/PDIF and back.
- The next and previous keys on a drive or card cross into the next and
  previous folder with "End of folder: Next folder".

Fixed:
- The alarm stayed silent when the sleep timer had paused the very
  station it was to ring.
- A media server that is not found or stops answering gives back, after
  three seconds, what played before it (radio, a Yandex wave, a file)
  instead of silence. "Медиасервер не отвечает" says which it was.
- ILI9341: VCOM 0x60 - the IPS module's halo is gone entirely, from
  power-on.
- A long touch on the station list with nothing playing goes to the home
  screen, not to a stopped player.
- An FM scan no longer stops halfway up the band on one spoiled I2C read.

## v1.16.0 — 5 December 2026

New:
- "End of folder: Next folder" - when a folder on the drive or the card
  ends, the next one plays: first the folders inside the one that ended,
  then the one beside it, in the list's own order. Empty folders and
  folders with no music are passed; after the volume's last folder the
  sound stops. A playlist keeps its own order and stops at its end.
- "At power-on: Sleep" - after any power-on the radio stays asleep until
  the sleep button, the encoder or the remote's Power key wakes it. For
  power that comes back at night after the radio played in the evening. A
  brownout reset sleeps too. Offered only where something can wake the
  radio. The old SmartStart is now the second of three choices.
- An S/PDIF mark beside the volume while the sound goes out the optical
  output - orange-red, as a Bluetooth speaker's mark is blue.
- The FT6336U touch panel is offered in the flasher and the hardware
  editor with the ILI9488 too (3.5" with capacitive touch), not only with
  the ST7796S.
- A license: the firmware, the web interface and the tools under PolyForm
  Noncommercial 1.0.0 (your own version is welcome, not commercially and
  with the author named), the flasher under PolyForm Strict 1.0.0.

Fixed:
- ESP32-S3 boards with an XMC flash (ID 20 70 18) boot-looped in the
  bootloader. They boot now.
- ILI9341: the panel starts with Adafruit's whole set and a tuned VCOM. On
  an IPS module the whitish halo that took some 15 minutes to fade is
  nearly gone; TN looks no worse than before.
- A USB or SD track would not start after Yandex had played for a while
  ("could not be played").
- The Yandex wave list did not load while a wave played, and the page said
  "Loading stations..." for ever. It loads now, and says so on a failure,
  with a button to try again.
- ".." in the file and media-server lists puts the cursor on the folder
  just left, not on the first one.
- A track with no album tag is no longer headed "/usb0" or "/sd0" - only
  the path inside the volume.
- The web list search found only files: on the radio and FM one letter hid
  every station.
- A lone frame at another sample rate (32 kHz on a 44.1 kHz station after a
  reconnect) no longer restarts the output - the extra click and gap are
  gone.
- The Bluetooth item did nothing with the module silent. A press now says
  "Bluetooth module not answering".
- 320x240: the buffer reading starts level with the meter's L and R.
- "Even volume" is called "Auto volume".

## v1.15.0 — 28 November 2026

New:
- The sleep timer and the switch-off by time can stop only the sound rather
  than put the radio to sleep: web settings, the "Switch-off by time"
  section, the "Then" row - "Deep sleep" (as before, the default) or "Only
  stop the sound". With the second the music pauses and the screen, the
  clock, the weather and the web page keep working: with the "Clock" or
  "Weather" screensaver and "Comes on: when nothing plays" the screen shows
  the clock or the weather round the clock. The Sleep button still switches
  the radio off. SmartStart in this mode brings the radio back from a power
  cut without music.
- The alarm brings the volume up gently, from silence over 15 seconds,
  counted from the first sound. Turn the encoder and the rise stops at your
  level.
- The ES9038Q2M DAC: a decoder board in the PCM5102's place ("ES9038Q2M" in
  the flasher and the hardware editor), with 32-bit slots - on narrow ones it
  rasps. Thanks to barracud2010-cmd. With the chip's own SDA and SCL wired to
  the I2C0 bus the firmware finds it by itself and silences it with its own
  mute while the sound goes to a Bluetooth speaker or to S/PDIF.
- Jumping within a track from a media server (DLNA).
- On a touch screen the seek slider follows the finger, and the jump comes
  when it lets go.
- A custom theme has an eighth colour, "Active source": the icon of the
  playing source in the player's row. In the ready-made themes and in custom
  ones saved before, it is the accent's colour, as it was.

Fixed:
- ILI9488 with an IPS glass: the pale halo and the ghost of the previous
  screen are gone. The display is started with the IPS set, and a TN glass
  looks as before with it. On IPS switch on "Invert colours" in the settings
  - without it the picture is a negative. If your TN glass looks worse,
  please say so.
- A station name in Windows-1251 (online.olimpfm.ru, for one) showed as a
  row of boxes. It is converted now, and long names are no longer cut in the
  middle of a letter and fit whole.
- Switching to FM flashed white boxes where the frequency was about to come.
- Leaving Bluetooth (sound through the S3) for another source or for sleep
  buzzed in the speakers.
- The 480×320 and 320×240 player screens squared up: rows, the level meter's
  frame, the L and R marks, the volume and its figure, the buffer, the timer
  and alarm marks by the clock.
- S/PDIF is no longer offered GPIO 0: a divider on it holds the board in
  download mode.

## v1.14.0 — 22 November 2026

New:
- The player shows which source is playing. On the larger screens a row of
  source icons from the main menu sits between the stream readings and the
  level meter, the playing one framed and in colour; on a touch screen a tap
  on an icon switches to that source. On 320×240 and 240×320 only the
  playing one has a frame; on 320×170 and 428×142 one icon of the playing
  source stands in the station's line. With only one source there is no row.
- The sources come in one order everywhere: internet radio, Yandex Music,
  DLNA, USB, SD card, Bluetooth, FM - the network ones, then the drives,
  then the rest.

Fixed:
- Choosing the SD card with no card in no longer stops the radio: as with
  USB, a notice comes up and the sound plays on.
- When an FM tuner is in the wiring but did not answer at power-up, FM is
  left out of the menu and the remote's FM key does nothing. It used to open
  an empty FM screen over the player.
- The Wi-Fi reading at the top sits as far from the right edge as the
  weather from the left.

## v1.13.2 — 21 November 2026

Fixed:
- HTTPS stations (radiorecord.hostingradio.ru, say) dropped their
  connection every minute or two, and after the reconnect the last second
  or two played again. The connection now holds, and when one does
  reconnect, what was already played is cut out.
- A station's bitrate showed the size of one frame (88 instead of 96, for
  example). It is now the average over 10 seconds of sound.
- A pause on a file from a USB drive or a card sometimes showed "could not
  play" instead of the pause mark.
- The remote's USB key with no drive in took away the buffer strip on the
  radio and Yandex, and it stayed gone while the sound played on.
- Building from source: `idf.py flash` in a fresh build directory failed
  on `board.bin`; `tools/idf.sh` and `tools/idf.ps1` put the project back
  on the ESP32-S3 when the target was switched.

If you build it yourself: delete `sdkconfig` (or turn
`CONFIG_MBEDTLS_DYNAMIC_BUFFER` off in menuconfig), or the build stops with
an error saying so. That option is what dropped the HTTPS stations.

## v1.13.1 — 20 November 2026

New:
- An Info key on the remote: the first press shows the clock, large, for
  5 seconds, the second the weather, the third goes back. It does not wake
  the screensaver: over a dark screen the clock and the weather are lit at
  the screensaver's brightness, and the screen goes dark again after.
  Learn the key on the Remote page.

Fixed:
- Moving the tone or balance sliders on the web made the sound stutter.
  The setting is now saved a second and a half after the slider stops.
- On a 1366x768 screen the web tone panel did not fit and the page had to
  be zoomed out. The panel now moves up, and scrolls inside if it still
  does not fit.
- A phone that disconnected and reconnected on the same track got its
  cover back only on the next track.
- With a Bluetooth speaker chosen, a radio restart (an update, say)
  dropped the phone playing through the radio.

For the Bluetooth covers, update the module to jradio-bt 1.2.7 as well:
https://jmper-ha.github.io/jradio-bt/

## v1.13.0 — 19 November 2026

New:
- A balance between the left and right channels: on the device in the
  settings, right after the treble; on the web in the tone panel beside
  the bass and treble. Resetting the tone centres the balance too.
- A press on the web page now wakes the screensaver, as a key or the
  encoder on the radio does. Unlike theirs, what was pressed on the web is
  carried out at once.

Fixed:
- From 1.12.0 the built-in speakers played on beside a Bluetooth speaker
  on boards with XSMT wired to a pin. The DAC is muted again when the
  speaker connects.
- The wiring examples put both XSMT and the data wire from the Bluetooth
  module on GPIO 15, leaving the DAC without its mute. GPIO 0 is now
  offered for XSMT.
- The radio could hang on a station switch when an Ogg station (Fallout.FM,
  for one) dropped: the sound stopped, the web stayed up, and the board
  needed a restart.
- On some stations (Kultura, for one) a stretch of the broadcast was heard
  two or three times after a start or a pause, until the buffer filled.
  Their server sends the sound in bursts with 3-4 s gaps, and the radio
  took a gap for a drop and reconnected. Now it waits the gap out while
  more than a second of sound is buffered.

## v1.12.3 — 16 November 2026

Fixed:
- After a Wi-Fi drop a media server (DLNA) stayed stopped. Now a DLNA or
  Yandex Music track waits for the network and, once it is back, goes on
  from where it stopped rather than from the next track. If the source did
  fail while there was no network, the radio waits for it on the player
  screen and starts it by itself.
- The encoder did nothing on the "Waiting for network..." screen. Now it
  sets the volume, and a long press ends the wait and opens the home
  screen, where another source can be chosen.
- Pioneer remotes: many keys share their first frame (`nec:ad:99`, for
  example), and learning recorded all of them as one code. Now such a key
  is told by its second frame. Keys already learned as the shared code
  need learning again.
- Leaving a Yandex Music wave for the home screen put the feed cursor on
  another icon instead of Yandex.
- The phone's cover over Bluetooth could be missing from the first track
  after a connect: the module was short of memory and did not ask for it
  again. Fixed in the jradio-bt 1.2.3 module firmware.

## v1.12.2 — 15 November 2026

Fixed:
- When the Wi-Fi went in the middle of a Yandex Music track, the music did
  not resume once the network was back. The radio tried to finish the track
  and kept asking Yandex for a new link with no network, and the stop that
  should have waited for it gave up. Now the request is not repeated without
  a network, and the wave carries on by itself when the network returns.
- With the Wi-Fi up but no internet yet (the router back, the provider's
  optical terminal not), a station started by autoplay failed with "Could not
  connect to the station" and stayed that way. Now the radio tries again -
  every 5 seconds at first, then less often - until the station or the Yandex
  wave plays, and the screen says "Reconnecting" meanwhile. Any press, or
  choosing another source, ends the tries.

## v1.12.1 — 15 November 2026

New:
- On the web, the volume, tone and settings sliders move with the mouse
  wheel: one step of the slider per notch. A wheel already scrolling the page
  goes on scrolling it and leaves the sliders alone.

Fixed:
- After a power cut that took the router down too, the radio stayed on
  "Could not connect" until it was restarted. Not finding a network, the
  radio raises its own setup access point, and it never left it again. Now
  it looks for the saved networks once a minute and goes back to one when it
  hears it. While a phone is on the access point, it does not look.
- With no network yet at power-on, autoplay no longer starts the station
  blind: the station's screen waits with "Waiting for network..." and starts
  it when the network arrives. Likewise, a network lost while playing no
  longer sends the radio to the home screen; the station goes on once the
  network is back.

## v1.12.0 — 13 November 2026

New:
- A digital S/PDIF output on a free pin of the board: coaxial (two
  resistors and a capacitor) or an optical transmitter. The pin is set in
  Hardware, and it is switched on in the settings, in the Sound group:
  "Sound over S/PDIF". One output plays at a time: while the sound is on
  S/PDIF the DAC is muted. Tone, loudness and automatic level control work.
  Recordings above 48 kHz go out at half or a quarter of their rate: the
  ESP32-S3 has no audio PLL, and at 96 kHz a receiver does not stay locked.
  FM over I2S and Bluetooth through the S3 go to S/PDIF too. Wiring is in
  [Hardware](hardware.en.md#spdif-out).
- A board without a DAC, S/PDIF only: in Hardware, the DAC has a "none,
  S/PDIF only" choice. The sound then always goes to S/PDIF, and the switch
  is gone from the settings.
- Soft start: on a change of station or source the sound rises from silence
  to the set volume over two seconds, so a loud station does not blast. A
  change of track in files or in a wave is as before. On by default; it is
  switched off in the settings (Sound on the device, "Changing station" on
  the web).
- SmartStart: after a power cut the radio goes back to how it was - playing
  or asleep. With an alarm and a switch-off set, the schedule decides. It is
  switched on in the web settings, in the Device section; details are in
  [Usage](usage.en.md#smartstart-after-a-power-cut).
- The web interface opens by name: `http://<name>.local`. The name is shown
  in the Wi-Fi settings, on the "Network name" row.

Fixed:
- 24-bit / 96 kHz FLAC files from USB dropped out every few seconds.
- A 96 kHz file played on a Bluetooth speaker as solid noise.
- Bluetooth through the S3 hissed on a PCM5102, worse with the treble up.
- Back on Bluetooth from another source, the previous source's picture
  stayed instead of the phone's cover (together with jradio-bt module
  firmware 1.2.2).
- On the web, a phone over Bluetooth had no "previous" and "next" arrows,
  though the remote skipped its tracks.
- With a browser opening pages both by address and by the `.local` name,
  the server could stop answering new pages until the browser restarted.

## v1.11.1 — 7 November 2026

New:
- A "Feed turns the other way" switch in the web settings, under Home
  screen: the encoder turns the home carousel the other way, the icons and
  the dots under them together. Volume, lists and menus stay as they were,
  and on a touch screen the carousel still follows the finger.

## v1.11.0 — 7 November 2026

New:
- The SSM3582 class-D amplifier in place of a DAC: stereo, with the volume
  kept digital, so the tone, loudness and volume levelling work as usual. It
  is chosen in Hardware, along with its I2C address and gain. Stations below
  32 kHz (22.05 kHz, say) are played at twice the rate. Wiring and the traps
  (power on Vin, the ADDR pins, 5 V and clipping at full volume) are in
  [Hardware](hardware.en.md#the-ssm3582-amplifier).
- Bluetooth through the S3: with one more wire from the module (GPIO 23) to a
  free pin of the board, the phone's sound goes through the radio rather than
  around it. Bluetooth gets the tone, loudness and volume levelling, and a
  phone plays through the SSM3582. The wire is set in Hardware as "DIN from
  the module (sound through the S3)"; without it everything works as before,
  with nothing to solder. The new way needs jradio-bt 1.2.0 on the module -
  with an older one the screen asks for the update. Details are in
  [Sound through the S3](hardware.en.md#sound-through-the-s3).

Fixed:
- With the speaker output on, leaving Bluetooth for another source logged a
  false "module did not release the bus".
- The web page kept the station list after Bluetooth was chosen.
- An NV3007 flipped in the settings showed a line of coloured noise along an
  edge: the flip moved the picture's window by two rows.
- The Wi-Fi figure in the top strip sat a pixel below the clock and the
  temperature, and the volume figure below the bar beside it.
- On the 480x320 and 320x480 panels the bottom of the main menu's item name
  and of the top strip's labels ("jRadio", "Stations") was cut off.
- The Yandex stations' loading screen no longer shows the "hold - back" hint,
  which no other screen has.

## v1.10.0 — 3 November 2026

New:
- The FT6336U touch panel on the ST7796S module, in landscape and in portrait.
  In the menus, lists and settings: tap and scroll, and a setting's value moves
  with a sideways drag. On the player screen: a tap in the middle pauses, a
  sideways swipe changes the track, a drag along the right edge is the volume
  with a large figure over the screen, a swipe from the top brings the quick
  settings, a swipe from the bottom the action strip (the list, seeking, FM
  tuning, the hearts on Yandex), and a long touch is the encoder's long press.
  The panel is switched on in Hardware and for now is offered with the ST7796S
  only. Wiring is in [Hardware](hardware.en.md).
- On a media server (DLNA) the player shows the place in the track, its length
  and the bar, as on files. There is still no seeking there.
- When a media server refuses a folder, the screen says "The folder would not
  open".
- The player page reloads itself when the web files on the device have changed.

Changed:
- The quick settings no longer go round: the list stops at its first and last
  row, with the encoder too. In portrait the window shows every row at once.
- Settings and the main menu redraw only what changed, and the graphics are
  built with optimisation: lists move faster.

Fixed:
- An Ogg station (Vorbis, FLAC) stopped when a song ended in the stream, and
  played again only after pause and play.

## v1.9.3 — 31 October 2026

New:
- An FM station can be added without a scan. On the device: while tuning by
  hand (triple press) a long press keeps the frequency and adds it to the end
  of the list, and for a couple of seconds the line under the digits says
  "Added to the list", "Already in the list" or "The list is full". In the
  web FM tab a "Frequency, MHz" field under the list with an Add button, and
  a row's frequency can be corrected. Such a station takes its name over RDS.

Fixed:
- The Device name reached the router only after a Wi-Fi reconnect: at boot
  the radio introduced itself as `jradio-XXXX`.

## v1.9.2 — 31 October 2026

New:
- The source buttons at the top of the web player page work like the
  remote's source keys: the source carries on where it was left, and the
  list opens only when there is nothing to carry on with.
- The remote's Back key returns to the source that played before this one,
  also where it was left; press again to come back. It used to repeat Menu.
- The router lists the radio under the Device name from the settings rather
  than as "espressif". Russian letters are spelled in Latin ones: "Радио на
  кухне" becomes `Radio-na-kukhne`.

Changed:
- The sleep timer and the switch-off put to sleep a board with neither a
  sleep button nor an IR receiver too. The alarm, the reset button or the
  power wakes it then. In v1.9.1 the timer was hidden on such a board, and
  the switch-off only stopped the sound.

Fixed:
- The USB drive and the card from the remote: they shared one place to
  carry on from, and after a file on the card the USB key opened the list
  and played nothing (and the other way round). Each now keeps its own file.
- A source key pressed while the radio was still switching was lost, and the
  unfinished switch then landed after the next key: SD pressed, the drive
  came up. Now the last key pressed wins.
- The card started from the remote sometimes opened its folder and played
  nothing: the file was looked for while the player was still reading the
  card's root.
- The remote's learning page said "No key came" or "Key … is not learned"
  after a successful learning, while the key was saved and worked.
- The 320x170 screen: the home menu's last item ran off the edge - seven
  items fit now, and with more the menu scrolls (on 428x142 too); the R by
  the level meter sat too low; in the settings the "join jradio-…" line was
  cut off along with the network's name (on 320x240 as well).
- On a board whose only source is internet radio, power-on and waking from
  sleep opened the station list and the radio stayed silent, with Resume on.

## v1.9.1 — 29 October 2026

New:
- The alarm can play the last source: "What to play" has a new choice,
  "Last source". The radio wakes with whatever was on before it was switched
  off - as after the power button with Resume on (a station, Yandex, a track,
  a media server folder). It needs no station, and the Resume setting does
  not affect the alarm. The "What to play" row is now on every board, with
  FM in it only where there is a tuner.
- The remote's source keys carry on where the source was left: listen to a
  station, switch to Yandex, come back to the radio - the same station plays
  at once, without the list. The same for Yandex, the media server, the USB
  drive and the card (each with its own file). The list opens as before when
  there is nothing to carry on with, no network, or the key names the source
  already playing.

Changed:
- The sleep timer shows seconds in its last minute: "45 s" on the
  screensaver, ":45" beside the clock. It used to show "1" for the whole of
  that minute, which looked like a timer running late or not firing at all.

Fixed:
- On a board with neither a sleep button nor an IR receiver that wakes the
  chip, the sleep timer only faded the sound out and brought it back - such a
  board has nothing to wake it. It now has no timer: not in the quick panel,
  the web or on the remote.
- On the 428x142 panel the level meter's L and R ran into each other. They
  are now set in a small face, each by its own row.
- Asleep, the backlight of some panels glowed faintly: the backlight pin was
  let go in deep sleep, and the module's own pull-up put about 0.5 V on it.
  It is now held at 0 for the whole sleep, on any module, with no resistor.
- A peripheral power switch on GPIO 47 or 48 did not switch off in sleep:
  those pins are powered from the module's memory supply, which deep sleep
  switches off. The Hardware editor and the firmware's wiring check now
  refuse them, and the hardware guide no longer suggests 48. The editor also
  gained a choice of module: the plain N16R8 or the N16R8V / N32R8V with
  1.8 V memory, where signals on GPIO 47/48 get a warning.

## v1.9.0 — 27 October 2026

New:
- The custom theme has a seventh colour, the screensaver's background. The
  screensaver used to be always black; now its background can be, say, dark
  blue. The Standard and Contrast themes keep it black. In the web settings,
  the Display section, next to the theme's other colours.
- FM level: FM radio's loudness against internet radio and files, -6 to
  +12 dB. Useful when the tuner plays noticeably quieter than the rest. On
  the device it is the "FM level" row in the Sound group, on the web a slider
  in the FM radio section. Shown only where a tuner is fitted.
- The weather screensaver shows the three-day forecast with wttr.in too -
  before, that service had no forecast row.
- HLS stations whose segments are MPEG-TS (`.ts`) play, Retro FM's
  `hls-01-retro.emgsound.ru/…/playlist.m3u8` link for one. Such links used to
  stay silent - only `.aac` segments were understood. The segments' format
  and codec (AAC or MP3) are told from their content, not their file name.
- A new display: the NV3007 142x428 bar, lying down (428x142), with its own
  layout - the cover on the left, the names, the level meter and a line with
  the codec and the volume beside it. In the web flasher and the Hardware
  editor.
- The switch-off is an alarm of its own. It used to be part of the alarm:
  on the alarm's days, and only when the alarm had turned the radio on. Now
  it has its own switch, time and days, and at its time it fades the sound
  and puts the radio to sleep however it was turned on. On the web it has a
  group of its own, "Switch-off by time"; on the device, a "Switch-off"
  switch in the quick panel. The old setting moves over by itself, with the
  alarm's days.

Fixed:
- On the weather screensaver on 320x240 displays, a forecast day's
  temperatures ("+15…+15") ran into the next day's picture. Now, when both
  are above zero, only the first keeps its plus ("+15…18"), and the figures
  sit closer to the picture.
- HLS stations with `.aac` segments (Relax FM, say) spoilt one frame of
  sound every six seconds, where one segment met the next. Barely audible,
  and now the join is clean.
- With the weather switched off, the weather screensaver still came on,
  showing the clock and "no weather". Without the weather the mode can no
  longer be chosen, on the device or on the web, and switching the weather
  off while it is chosen moves the screensaver to the clock.
- On the home screen a turn of the encoder slid the icons one way and the
  lit dot under them the other. Now the next item comes in from the left, and
  the ring moves the way the dot does.

## v1.8.9 — 24 October 2026

Fixed:
- Changing the screensaver on the web while it was up (weather to clock,
  say) left the old one's picture behind the new one. The screen is now
  cleared first.

## v1.8.8 — 24 October 2026

New:
- With nothing playing, the station list opens with the cursor on the
  station played last rather than the first - after coming back from the
  sound settings through the menu, for one.
- The screensaver has a new "Comes on" setting: "Always" - as before, the
  set time after the last touch - or "When nothing plays": while something
  plays the screen stays up, and the screensaver comes on the same time
  after a pause or a stop. Music starting - the alarm, say - wakes the
  screen by itself. In the web settings, under Screen.
- A weather screensaver: the whole weather, like a weather station, with
  colour pictures - the clock, the temperature and what it feels like,
  humidity, pressure, the wind with an arrow and gusts, sunrise and sunset,
  cloud cover and precipitation, a three-day forecast (from Open-Meteo and
  OpenWeatherMap). On every screen, each with its own layout; once a minute
  the picture moves by a pixel against burn-in. Chosen under Screensaver on
  the device or on the web.
- The remote's keys work like a television's. On the player Up/Down open the
  station (track) list and move the cursor, OK opens the list, Prev/Next
  change station or track. In menus and lists Up/Down and Prev/Next move the
  cursor, OK and Play/Pause choose what is highlighted. The volume is its own
  keys only. An FM radio key is added.

Fixed:
- Crackle and dropouts in the first second on some high-bitrate HTTPS
  stations (256-320 kbps). A station now starts playing once about a second
  of sound is in hand, and the big backlog is built up gradually, out of the
  decoder's way. Such stations start 0.2-0.4 s later, and clean.
- Rare artifacts on the ST7796S screen: the display lines' signal is made a
  little stronger.

## v1.8.6 — 21 October 2026

Fixed:
- A crackle on 22050 Hz AAC stations with the loudness on or the tone off
  zero. On those stations a block of sound went to the DAC in two halves,
  and the second went through the tone's filters twice - the seam clicked.

## v1.8.5 — 20 October 2026

New:
- Even volume: stations and tracks play equally loud. The radio measures a
  station's loudness the way broadcasters do (EBU R128), brings it to
  -14 LUFS and remembers it per station. Yandex Music tracks and files with
  ReplayGain/R128 tags already have theirs known, and start at their level.
  Switched on under Sound on the device or in the web's tone panel; off by
  default. The correction shows over the volume figure, in the station
  name's colour while the level is being found and in its own once settled.
- A volume nudge of your own for an internet station, +-6 dB: a Station row
  in the quick panel and a slider in the web's tone panel. Kept per station,
  and works without even volume as well.
- The boot log names the button pins, and warns of a button held at power-on.
- The encoder's and the buttons' internal pull-ups are always on, and the
  editor's switches for them are gone. A button can go straight between its
  pin and ground: a Sleep button with no pull-up of its own no longer
  presses itself and puts the board to sleep.

Fixed:
- Bad internet: a station no longer gives up with "could not connect". While
  the backlog plays, the radio reconnects in the background, so a short drop
  goes unheard; once it is spent, "Reconnecting..." shows and the tries go
  on until the station is back (every second at first, then less often, down
  to once a minute). A press of the encoder during "Reconnecting..." stops
  the station.
- After a dropped connection the station played again while the screen kept
  "Reconnecting..." and the buffer gauge froze.
- A station that did not answer could stay unreachable until a reboot: its
  address is now looked up afresh after a failed try. The wait for a server
  is 5 seconds rather than 10.
- Switching station from the web flashed the station list on the screen for
  a second.
- The warning about an all-zero audio block repeated in the log hundreds of
  times in a row.

## v1.8.1 — 18 October 2026

New:
- The tone and loudness are at hand: in the web player behind a button beside
  the volume (a sheet from the bottom on a phone), on the device in the quick
  panel. The web settings drop their Sound group.
- In the quick panel the switches (alarm, BT speaker) flip with one press of
  the encoder.
- Three buttons instead of the encoder: +, - and OK on the same pins, chosen in
  the wiring. Held, + and - repeat, faster and faster.
- A remote's volume keys step as the encoder does, by the "Volume step"
  setting.

Fixed:
- Yandex Music: after a dropped connection a track is picked up in about half a
  second instead of 4-10: the radio first tries the same stream address,
  without the API.
- VBR MP3: the bitrate on screen no longer jumps (the average is shown), the
  track length is exact and a jump lands where it should.
- Firmware built from a ZIP download (no git) showed version "1".

## v1.8.0 — 14 October 2026

New:
- Tone controls (bass and treble, ±12 dB) and loudness in three strengths -
  on the device in a new Sound group, and in the web interface.
- Yandex Music: genres, moods, activities and artist waves are back - the same
  ones the site shows under "My Wave". Yandex's station list shrank to "My
  Wave" alone in the last days; the stations now come from where the site
  takes them. Artist waves are marked "artist-style wave".
- Yandex Music plays through radio "sessions", as the official apps do.
- Ordinary MP3 and AAC stations keep everything the server sends ahead, up to
  128 KB - usually 3-8 seconds instead of 1-2.

Fixed:
- Dropouts with a full buffer on HTTPS stations: with packet loss a read
  waited for the missing part of a TLS record and held the decoder. Now the
  buffer plays out, and the meter shows it draining.
- A dropped station connection no longer means silence: the reconnect runs in
  the background while the backlog plays, and a server gone quiet is noticed
  after 1.5 s.
- Yandex Music: a track cut off is fetched on from the same byte in the
  background - no skipped track, no repeated stretch, no gap; no more extra
  seconds of silence at the end of a track.
- Yandex Music: the list no longer reshuffles on a refresh, and the wave
  picked in the web page is the one pressed.
- A Bluetooth module that answered late could stay on the bus with the board:
  USB crackled and DLNA was silent until a restart.

## v1.7.0 — 11 October 2026

New:
- A station search on the Stations page: the open Radio Browser catalogue
  (about 50 000 stations) by name, genre and country; a station can be
  listened to in the browser and added to the list with its picture.
- "Find pictures" - pictures for stations that have none, by stream address
  or by name.
- The catalogue is searched through a jRadio copy on GitHub, which opens
  where the catalogue itself does not; the catalogue directly is a choice too.
- A DS3231 or DS1307 real-time clock: the time is there right after power-up,
  even with no network, and the alarm wakes without Wi-Fi.
- The alarm can play FM radio when there is a tuner.
- The alarm can switch the radio off at a set time - only when the alarm woke
  it.

Fixed:
- A sleeping radio no longer wakes on noise from the IR receiver, only on the
  remote's Power key.
- Switching Yandex Music stations, the web page showed the previous station
  for a couple of seconds.
- The saved Yandex Music station sometimes did not start at power-up after a
  network hiccup in the first seconds - the request is now repeated.

## v1.6.2 — 10 October 2026

Fixed:
- Noise on the ILI9488 screen since 1.6.0: its lines have their former
  drive strength back.

## v1.6.1 — 10 October 2026

New:
- A new memory layout: 4 MB for the firmware instead of 3 - room for new
  features.
- Update rollback: when a new firmware does not start, the radio goes back to
  the one before by itself.

When moving to it:
- Flashing by cable or from the flasher onto a board with a version before
  1.6.1 changes the layout and erases the settings, the Wi-Fi networks and
  the stations. Download a backup and an export of the stations first and
  restore them after. The flasher warns and writes everything needed by
  itself.
- A radio on 1.6.0 updates over the network as usual, keeping its data; it
  gets the new layout at its next flash by cable.

## v1.6.0 — 10 October 2026

New:
- Firmware updates over the network: once a day the radio learns about a new
  version, the web interface shows what is new and installs it with one
  button. Versions that were skipped are listed together.
- An update from a file in the web interface, confirmed with the encoder on
  the radio.
- The settings sections of the web interface in a new order.

Fixed:
- Crackle on some boards: HTTPS is decrypted in hardware again.
- Clicks on the ILI9341 and ST7789 displays: the data goes to the screen in
  shorter, gentler bursts.
- Clicks while the volume changes: it now changes smoothly, and the volume
  and the brightness are saved without a pause in the sound.
- The screen no longer freezes after a turn of the encoder or while a browser
  downloads the backup.
- Yandex Music starts even when the network came up a moment late.
- N16R8 boards with two Type-C connectors start (the flash runs in QIO).
- The flasher finishes writing the data to a slow flash in time, and refuses
  Firefox, where the write came out broken.
- More free memory: steadier HTTPS and updates.

## v1.5.5 — 6 October 2026

New:
- Colour themes: Standard, Contrast for displays whose text looks washed out,
  and Custom — six colours picked in the web interface.
- Neater lists: thin lines between rows, a bright mark on the selected row,
  clearer group headings in the settings.
- The flasher puts the radio on Wi-Fi over the cable, no access point needed.
- The lowest volume is quieter, and every step at the bottom can be heard.
- A setting for how far one click of the encoder moves the volume.
- The web station lists show station pictures and keep the playing station in
  view; a long station name scrolls on the player.

Fixed:
- The encoder no longer loses clicks on a quick turn.
- Grey text on the ILI9341 is easier to read.
- The screen no longer freezes while the settings page is open in a browser.

## v1.5.0 — 2 October 2026

New:
- FM radio on an RDA5807: the frequency in large digits, a station scan,
  manual tuning, the station name and RDS text.
- Three ways to bring the FM sound in, including through a PCM1808 ADC.
- One Stations page on the web for internet radio and FM, with one import and
  export.

Fixed:
- A track picked from a .cue on a CD rip is the one that plays.
- A board with a remote and no buttons can sleep from the remote.
- The screen goes dark before the board sleeps.

## v1.4.0 — 26 September 2026

New:
- Flashing from the browser: describe the board in the wiring editor and
  write the firmware from Chrome, nothing to install.
- The wiring is read at boot instead of being built in: one firmware per
  display fits any board.
- Albums ripped to one file with a .cue sheet: tracks by title, no gaps.
- An "end of folder" setting: stop or start over.
- 96 kHz / 24-bit FLAC from a USB drive plays without stutter.
- The level meter moves while a phone plays over Bluetooth.
- Display colour inversion as a setting.

Fixed:
- HTTPS streams on a fully fitted board.
- Large covers, folder covers on 480×320, an apostrophe in a song title, the
  station list in Chrome on Android.

## v1.3.0 — 20 September 2026

New:
- An infrared remote: its keys are learned in the web interface, the digits
  dial a station.
- The remote wakes the device from deep sleep.
- Waking from sleep is a second faster.

Fixed:
- Yandex Music plays on the 480×320 display again.
- The sleep timer shows 120 minutes in full.

## v1.2.0 — 18 September 2026

New:
- Deep sleep on a button, with the power to the peripherals cut.
- A sleep timer: the music fades out after 15–120 minutes.
- An alarm clock: a station at a set time on the days chosen; the device wakes
  by itself.
- A quick panel over any screen: the timer, the alarm, the brightness, the
  speaker.
- Autoplay comes back to Bluetooth too.
- Brightness up to 100%, the amplifier muted while nothing plays.

Fixed:
- A station moving from https to http.
- A server's service text shown as the track title.
- Keys stuck while a station's server does not answer.
- The built-in station no longer added to someone's own playlist.

## v1.1.0 — 14 September 2026

New:
- Bluetooth both ways through the jradio-bt module: a phone plays through the
  radio, the radio plays to a speaker or headphones.
- A name of the device's own, for Bluetooth and the access point.
- The ST7789 320×170 display.

Fixed:
- The clock screensaver on the ILI9488.
- Finding speakers and choosing the one that connected.

## v1.0.1 — 12 September 2026

New:
- A media server (DLNA) as a source.
- The weather beside the clock, from a choice of three services.
- A screensaver: dimming, a black screen or a floating clock.
- The time zone and the time server as settings.
- The whole interface in English.
- A backup of the settings in one archive.
- The ST7796S display.

Fixed:
- A station whose stream starts mid-frame plays at once.
- A media server no longer freezes the screen and the web interface.

## v1.0.0 — 6 September 2026

The first numbered version: internet radio, music from a USB drive and an SD
card, Yandex Music, a web interface, ILI9341, ST7789 and ILI9488 displays.
