# How to use it

[← README](../README.en.md) · [Русский](usage.md)

## First boot

The device needs Wi-Fi. The simplest is to give it the network while
flashing, over the same cable: on the
[flasher site](https://jmper-ha.github.io/jradio/) that is step "3. Wi-Fi",
described in [Building and flashing](build.en.md#from-the-browser). A running
radio can change networks the same way, plugged into a computer.

Without a cable: while the device knows no network, it opens its own access
point named `jradio-XXXX` (XXXX comes from the board's serial number):

1. Join it from a phone or a computer.
2. Open `http://192.168.4.1`.
3. Pick your network from the list (networks no weaker than −80 dBm are
   shown; a hidden one is added through "Other network…") and enter the
   password.

The device connects and keeps doing so on its own. Up to five networks are
remembered and tried in list order. On a connected device a new network is
added by hand, with "Add network" - no scan runs then, so the stream is not
interrupted.

Every saved network on the settings page has its buttons: **Forget**,
**Disconnect** (the network stays saved, but the device will not return to it
until a reboot - that is how you move to another one without losing the
password) and **Make first**.

**The web interface's address** is shown at the bottom of the device's
settings screen. Scroll down to that bar and press the encoder for a QR code:
in normal mode a link to the web interface, in setup mode an invitation to
join the access point. Press again or wait 30 seconds to dismiss it.

The web page opens dark; the sun in the header switches it to light, and the
choice is remembered in the browser.

## Controls

### The encoder and the buttons

| Action | What it does |
|---|---|
| Turn the encoder | Volume on the player screen, selection in lists |
| Press | Pause / resume |
| Double press | Open the station or file list (the music keeps playing) |
| Triple press | Scrub: turn to pick a position, press to apply |
| Long press | Home screen (or back); playback stops |
| Hold Sleep | Deep sleep |
| Press and turn | The quick panel: turn the encoder a detent while holding it down - for a board without the Quick_menu button |
| Quick_menu | The quick panel - a window over the screen |
| Prev / Next | Previous / next track or station |

A single press acts with a small delay - otherwise it could not be told from
the start of a double one. A short press of Sleep does nothing yet.

**Three buttons instead of the encoder.** With "Three buttons instead of the
encoder" on in the wiring, + and - do what a turn of the encoder right and
left does, and OK what its push does (single, double, triple and long). Held,
+ and - repeat, faster after a second and a half: the volume or a long list
take one hold.

### Two encoders

With a second encoder wired ([Hardware](hardware.en.md#second-encoder)), the
first is the sound and the second the choosing:

| | First encoder | Second encoder |
|---|---|---|
| Turn | The volume - on the player, in a list, while scrubbing and in the quick panel | On the player, as Prev / Next: the track, the FM preset; a radio station starts once the knob stops (while it turns, its number and name are in the middle of the screen); on Yandex forward only. In a list, while scrubbing or tuning and in the quick panel it moves |
| Press | On the player, pause / play - at once, no delay | Open the list of stations, files or presets; in a list, choose |
| Double press | - | Files and the media server: scrub; FM: tune by hand; Yandex: "Dislike" |
| Long press | To the home screen, playback stops | Yandex on the player: "Like"; close the list back to the player; leave scrubbing unchanged; tuning FM by hand, add the frequency to the presets |

The list also closes by itself after ten seconds without a press. On the home
screen and in the settings both encoders work as one. Press and turn on the
first still opens the quick panel.

### The remote control

With an IR receiver on the board, the device takes any infrared remote - from
a TV, a set-top box or a parts kit. Keys are learned on the Remote page of the
web interface (the "Set up the remote" button in the settings): press Learn
next to a function, then the key on the remote. The row lights up, the code is
stored. One key - one function.

While the page is open it shows what was pressed: the row of a learned
function lights while the key is held, and a key nobody taught is named by
its code.

| Function | What it does |
|---|---|
| Volume up / down | Volume; ramps while held |
| Mute | Silence and back to the previous volume |
| Play / pause, OK | As a press of the encoder |
| Previous / Next | As Prev / Next |
| Seek back / forward | Seeks the file from USB, the card or the media server: opens the same bar as the encoder's triple press and moves the mark a step, continuously while held; the jump comes a second and a half after the last press, at once on OK |
| Up / Down | As turning the encoder in a list |
| Back (previous source) | Return to the source that played before this one, where it was left; again to come back |
| Menu | As a long press of the encoder |
| Quick panel | As Quick_menu |
| Station list | Open the station or file list |
| Sleep timer | The next step of the timer, round-robin (if the board can sleep - below) |
| Info | The clock, large, for 5 seconds; a second press - the weather, a third - back. It does not wake the screensaver: over a dark screen the clock and the weather are lit at the screensaver's brightness and it goes dark again after; over the Clock screensaver the first press shows the weather straight away |
| S/PDIF | Sound to the S/PDIF output and back to the DAC - the same as the switch in the settings (on a board with an S/PDIF output) |
| What's playing? | Names the song by its sound - on internet radio, FM and on files from the stick or the card, see [Song recognition](#song-recognition) |
| Like / Dislike | Rate the Yandex Music track |
| 0-9 | An internet-radio station number |
| Radio, USB, SD, Bluetooth, Yandex, Media server | Switch the source and carry on where it was left |
| Sleep / wake | As holding Sleep - sleep; and wake |

**Digits** dial a station by its list number: two digits in a row select at
once; one digit selects after a second and a half, or at once when no
two-digit number starts with it. Works only while internet radio is playing.

**Source keys** carry on where the source was left: the radio from its last
station, Yandex Music from its own last station, the media server from the
same folder, the USB drive and the card each from its own last file. Listen
to a station, switch to Yandex, come back to the radio - the same station
plays at once. The source's list opens as before when there is nothing to
carry on with (the source has not played yet, this volume has no file of its
own), when there is no network, or when the key names the source already
playing. The Resume setting does not affect the keys - it is about powering on.
The source buttons at the top of the web player page work the same way.

**Back** returns to the source that played before this one, also where it
was left; press it again to come back. After power-on, until the source has
changed once, the key does nothing.

**Waking.** The key learned as "Sleep / wake" wakes the device from deep
sleep on the first press. Other remotes in the room wake the chip too - that
cannot be avoided - but such a boot leaves the screen dark, checks the code
and goes back to sleep. For this the receiver must be on a GPIO 0-21 pin and
be fed from permanent 3.3 V (see [Hardware](hardware.en.md#the-ir-receiver-the-remote)).

The remote's table is stored on the device and survives a firmware update. A
rewrite of the data partition erases it - but it is in the backup, so taking
one before the flash and restoring it afterwards brings the keys back.

## Screens

### The home screen

A list of sources or a carousel of large icons - your choice in the settings:
radio, FM radio, the stick, the card, Yandex Music, the media server,
Bluetooth, settings. Only what is on the board and enabled is shown.

No stick or card inserted - instead of an empty list, a screen with a hint:
insert the drive, it cannot be read, or there is no music on it. Without a
network the radio and Yandex Music stay in the list, but a press answers "No
network - see Settings". Bluetooth likewise: with the module not answering, a
press answers "Bluetooth module not answering". If the network is lost for good while playing, the
device returns to the home screen by itself.

### Lists

Stations are numbered in playlist order - the number the remote's digits dial
and the alarm refers to. Files are not numbered; the first row in a folder
goes up, folders and playlists carry icons. The cursor stays in the middle
and the list moves under it; the bar below shows where you are.

### The player screen

The clock and the Wi-Fi level on top, then the cover, the station or album
name, the track and the performer in large type, and at the bottom the volume
scale, the position in the track and a level meter. Beside them the codec, the
bitrate and the sample rate.

The cover comes from the file's tag, from `cover.jpg` / `cover.png` next to
the music, or from the service. Titles are read from tags, including Russian
ones in legacy encodings; what the tags lack is replaced by the folder and the
file name.

**Seeking** is a triple press of the encoder: turn to pick a position, press
to apply, any other button leaves without a change. In the web interface it is
an ordinary slider under the track title.

### The Minimal style

A second look for every screen, switched on in the settings (Style, in the
Display group): a black ground, grey text and one amber accent, the Roboto
Condensed typeface, no covers. It works on every display in the list, lying
down and standing up.

The player screen is laid out the same way for every source:

- **at the top** - the source on the left; the temperature and the Wi-Fi
  level on the right;
- **below it** - the station number (for Yandex Music, the "like" heart) and a
  seven-segment clock at the right of the same row; on the low 320x170 and
  428x142 screens the number and the clock sit in the top row;
- **in large type** - the station name or the track, then the performer and
  the station;
- **a segmented spectrum** across the width;
- **the stream's parameters** and the volume;
- **a full-width line**: for the radio and Yandex Music, how full the buffer
  is, captioned "buffer … %"; for files and the media server, the position in
  the track with the times; for FM, the band with a needle at the frequency.

On FM the name gives way to the frequency in large digits, with the station's
RDS name and radiotext under it; over the band are the stereo mark, "RDS" and
an antenna whose waves light up as the signal grows.

On a touch screen:

- a tap on the source's name opens a row of the other sources' icons under
  it - a tap on one switches, like the source key on the remote;
- a tap on the temperature shows the weather with the forecast;
- a tap on the heart opens Like / Dislike beside it.

## Sources

### Internet radio

The station list is edited in the web interface (the Stations page, the
"Internet radio" tab): name,
address, picture, order by dragging. Up to 99 stations, HTTP and HTTPS, the
track title comes from the stream. After a drop the device reconnects itself.

### FM radio

With an RDA5807 tuner ([Hardware](hardware.en.md#fm-radio-the-rda5807-tuner))
the menu has an "FM radio" source. It comes on at the frequency you left it
on. While there are no presets, choosing the source opens manual tuning at
once: an empty list and hiss at the edge of the band is no place to begin.

**The screen.** On the left a tile: the picture of the preset the tuner is
standing on, or a note when it has none and the frequency matches no preset.
On the right the frequency in large digits, under it the station's name (the
preset's, or failing that the one RDS sends), the RDS radiotext as a scrolling
line and, at the bottom, the stereo mark (two rings), five blocks of signal
level and an "RDS" frame when the station sends it. The marks change only once
a new reading has held for a second, so they do not flicker at the edge of
reception. On the 320×170 screen those three marks stand
in a line under the picture, and the radiotext runs right under the station's
name.

| Action | What it does |
|---|---|
| Turning the encoder | Volume, as everywhere |
| A press | Pause (the tuner is muted) or play |
| A double press | The list of presets, rows like "88.3" or "91.2 Name"; choosing a row starts that station |
| A triple press | Manual tuning, see below |
| Prev / Next | The previous / next preset, not wrapping from the last to the first; off a preset, the last / the first. With no presets, a search for the nearest station down or up the band |
| A long press | Back, to the menu |

**Manual tuning.** The digits turn orange, with "Tuning by hand" under them.
Turning moves the frequency by 0.1 MHz and the sound follows the digits; a
press keeps the frequency reached and gives the knob back to the volume. A
long press keeps it too and adds it to the end of the preset list; for a
couple of seconds the line under the digits says "Added to the list",
"Already in the list" or "The list is full". Such a station takes its name
over RDS, if it sends one. Prev
and Next inside the mode search the air. Any other button leaves and puts back
the frequency you began on, and ten seconds without action close the mode by
themselves, keeping what is tuned.

**Presets** are made in the web interface: Stations → the FM tab → Scan. The
pass up the band takes up to a minute; the screen says "Scanning…" in place
of the name and the radiotext meanwhile. What it finds, with the names the
stations send over RDS, replaces the list - after a warning - and the names
you gave to frequencies before are kept. When the search is over the radio
stands on the first station found. The list is then edited on the same page:
names, pictures, order, removal, up to 40 presets. A station the scan missed
can be added by its frequency in the field under the list, and a row's
frequency can be corrected.

The name and the radiotext come over RDS, and on a weak signal they may not
come together though the sound plays fine: the RDS mark does not light then.

### The stick and the card

Folders, playlists and tracks. `.m3u`, `.m3u8` and `.pls` files on the drive
open as folders: inside are the tracks in file order, auto-advance and the
buttons follow the playlist, "up" returns to the folder the file is in. Paths
in a playlist are taken relative to its own folder, backslashes are understood;
lines that cannot be opened (links, drive letters, formats without a decoder)
are skipped.

An album ripped as one file per side or per disc, with a `.cue` beside it,
shows in its folder like an album ripped to tracks: in place of the `.cue`
and the big files, the tracks, named from the `.cue`. When the `.cue` names a
`.wav` and a `.flac` of the same name lies there instead, that is found. A side plays
straight through with no gap at a track boundary, while the screen shows the
track on the air, its performer and the time from its own start. "Next" and
"previous" step through the tracks, and after the last track of a side the
next side begins. On FLAC and WAV a track starts exactly where the `.cue`
says; on MP3, to within about a second. A `.cue` in UTF-8, Windows-1251 or
Windows-1252 reads the same.

Drives are FAT16/FAT32, up to 256 entries per folder. The card is found on
entering the source.

### Song recognition

The radio can tell a song by its sound through Shazam: it listens for a few
seconds and shows the performer, the title and the cover. It needs the
internet. Turned on in the settings, "Song recognition" in the "Internet
radio" group:

- **Off** - no recognition.
- **Remote only** - on the "What's playing?" key.
- **All the time** - by itself, wherever the song cannot be told otherwise:
  - on a station that sends no song title - at once when it starts, then
    right after each song ends;
  - on a station that does send one - when no cover was found by the title;
  - on a file with no tags - its song takes the file name's place;
  - on a file with no cover (neither in its tags nor beside it) - looked up
    by its tags first, then by its sound;
  - on FM - after 5 seconds on a frequency, then as on a station with no
    titles. When the RDS radiotext names a song ("Performer - Song"), it is
    looked up by that first.

On FM the song takes the radiotext's place and its cover the preset's
picture; a new frequency brings them back. This works only when the tuner's
sound passes through the board (over I2S or through the PCM1808 ADC): a tuner
wired straight to the DAC is not heard by the board.

The "What's playing?" key works in both modes and always asks, even when a
title and a cover are already up: if Shazam got it wrong, press again. While
the recognition runs, a note pulses in the middle of the screen, and further
presses are ignored. If the song cannot be told in four tries, the note goes.

A song named by the key stays on the screen until it ends. In the "All the
time" mode the radio also listens again every 30 seconds: stations often cut
songs short, and the next one then shows within half a minute. Speech, news
and adverts are not recognised - the title goes and the station's picture
comes back.

The radio is not affiliated with Apple or Shazam: it uses unofficial access
to the service, which may stop working without notice.

### Bluetooth

With the [jradio-bt](hardware.en.md#bluetooth-the-jradio-bt-module) module the
menu has a Bluetooth source. Choosing it opens the player screen, and the
device is visible in the phone's Bluetooth under its name (`jradio-XXXX` or
the one set in the settings) for about two minutes; a known phone connects by
itself. Then it is like the radio: the phone's name in place of the station,
the track and the cover from the phone, Prev/Next walk its queue, the encoder is
the volume both ways.

**Sound to a Bluetooth speaker.** Everything the device plays can go to a
speaker or headphones: web settings, "Sound over Bluetooth" → "Find speakers"
→ tap the one found. The device calls it three times (at once, after 10 and
after 20 seconds), then waits for the speaker to connect by itself - a paired
speaker does that when switched on. Every speaker that ever received sound
stays in the list (up to five) and is switched to with one tap; Forget removes
it. The speaker's buttons work: pause, next and previous track, volume.

### Yandex Music and the media server

They have pages of their own: [Yandex Music](yandex.en.md) and
[Media server (DLNA)](dlna.en.md).

## The quick panel

Quick_menu (or the encoder: press and turn) drops a window over the player with what is needed right now: the
**sleep timer**, the **alarm**, the **switch-off**, the **brightness**, **bass**, **treble**,
**loudness**, the **station**, **like** / **dislike** and the **BT speaker**. The window shows four rows and scrolls
through the rest. Without leaving the screen:

| Action | What it does |
|---|---|
| Turn the encoder | The next row |
| Press on a switch (alarm, switch-off, BT speaker) | Flip it at once |
| Press on a value | Take the value - it turns amber |
| Turn in this mode | Change the value: tone and station by 1 dB, loudness round its four |
| Press again | Release the value |
| Quick_menu, press and turn, a long press of the encoder | Close the window |

The window closes by itself after ten seconds without a press. The BT speaker
row is there only while the module answers, the Like and Dislike rows only
while Yandex Music plays (the switch shows the track's mark, a press sets or
clears it - so a board with no buttons can mark tracks too), the Station row only while an
internet station plays (what it is - below, under Auto volume), the Sleep
timer row only when the board has something to wake it (below); the timer
cycles - off, 15, 30, 45, 60, 90, 120 minutes. A change made in the browser shows in the window
at once.

## Sleep, the timer, the alarm

### Deep sleep

Hold Sleep for a second and the device goes to sleep: the screen goes dark,
playback stops, pending settings are written, Bluetooth and Wi-Fi leave
cleanly. With a peripheral power switch fitted, the whole periphery is
powered down too.

The same Sleep, or a learned key on the remote, wakes it. Waking is an ordinary
boot; what plays is decided by the Resume setting. For Bluetooth, resume
brings back the waiting-for-the-phone screen - the sound comes from the phone,
there is nothing to resume.

### The sleep timer

"Play for so long, then sleep": 15, 30, 45, 60, 90 or 120 minutes. Set in the
web settings (the Time section), in the quick panel or with a remote key. The
countdown shows on the player page and as a crescent next to the clock; in
the last minute in seconds ("45 s" on the screensaver, ":45" by the clock).

A board with neither a Sleep button nor an IR receiver that wakes the chip
(see The remote control) still goes to sleep on the timer and on the
switch-off, but then only the alarm, the reset button or the power wakes it.

When the time is up, the volume fades to zero over ten seconds, and only then
the device goes to sleep - or only stops the sound, if that is chosen (see
"Deep sleep or only the sound" below). Any press in those ten seconds cancels
the sleep and brings the volume back. The timer does not survive a reboot.

### The alarm clock

Play a station at a set time: the switch, the time, the weekdays, the station
(by its list number) and the volume - in the web settings, the Alarm section.
The alarm's volume applies to the ring only and does not overwrite yours. At
least one day is always selected.

"What to play": internet radio, FM radio (on a board with a tuner) or the
**last source**. Radio and FM each have their own station. FM starts on the
very minute - it needs no network. If the tuner is gone or the preset
deleted, the alarm plays the internet radio station.

"Last source" plays whatever was on before the radio was switched off - the
way Resume does after the power button: a station, Yandex, a track, a media
server folder. It needs no station, and the Resume setting does not affect
it. With nothing to carry on with, it rings the internet radio station, if
one was chosen.

At the appointed minute the device raises the backlight, leaves the
screensaver and starts the station. The volume comes up gently, from silence
to the alarm's volume over 15 seconds, counted from the first sound rather
than from the minute: a station takes a few seconds to connect. Turning the
encoder or touching the volume on the page stops the rise where you put it.

**A sleeping device wakes itself.** First ten minutes before the ring,
quietly, with the screen dark: only to check the clock against the time server
(over a night the internal clock drifts by minutes). Then a minute before the
ring, for real, with the screen still dark, so that the sound starts exactly
on its minute. The backlight comes on with the ring. With a real-time clock
([a DS3231 or DS1307](hardware.en.md#real-time-clock-ds3231-or-ds1307)) the
quiet wake takes the time from it and does not switch Wi-Fi on.

On the screen an armed alarm shows as a bell next to the clock; on the player
page as a line with the time and the days.

### Switch-off by time

A second alarm of its own: its switch, time and days in the web settings,
the "Switch-off by time" section, and the switch in the quick panel too. At
its time it turns the radio off however it was turned on - paused or in a
menu as well: the sound fades over ten seconds and the radio sleeps until the
next alarm or only stops the sound (see below); any key pressed in those
seconds keeps it on. A radio switched on during that very minute is left on.

### Deep sleep or only the sound

What the sleep timer and the switch-off by time end in is chosen in the web
settings, the "Switch-off by time" section, the "Then" row:

- **Deep sleep** (the default) - everything goes dark, as when Sleep is held,
  and the radio waits for the next alarm, waking for it by itself.
- **Only stop the sound** - after the fade the player pauses, as from the play
  key, your volume comes back, and the screen, the clock, the weather and the
  web page keep working. With the "Clock" or "Weather" screensaver and "Comes
  on: when nothing plays", the screen shows the clock or the weather round the
  clock. The alarm in this mode simply starts the station on the running radio
  and brings the volume up just as gently.

The Sleep button switches the radio off in both modes - the only way to switch
it off once the timer no longer puts it to sleep. In the "only the sound" mode
the screen stays lit at night too; the screensaver's brightness dims it.

### SmartStart: after a power cut

Normally power coming on is switching on: the radio boots even if it was
asleep before the cut. In the web settings, the "Device" section, the "At
power-on" row changes that:

- **"Switch on"** - as usual.
- **SmartStart** - carry on as it was, see below. For a radio that switches
  an amplifier through the peripheral power switch by its alarm and
  switch-off, and must not switch it on at night after an outage.
- **"Sleep"** - after every power-on the radio sleeps, whatever it did before
  the cut, and wakes by the Sleep button, a press of the encoder, the
  remote's Power key or the alarm. The encoder wakes it only in this mode and
  only with its button on GPIO 0-21: a way back that cannot be lost. So that power coming back at night does not start it aloud. In the
  "Only stop the sound" mode silence takes the place of sleep, as with
  SmartStart. A brownout reset sleeps too: power lost in the evening while it
  played and back at night in flickers can start the radio that way. If the
  supply sags on loud passages the radio will fall asleep from it - a
  stronger supply is the cure then.

  "Sleep" can be chosen only where something can wake the radio: the Sleep
  button, the encoder on GPIO 0-21, or a remote with its Power key set. No
  other key of the remote wakes it, and without any of these it would never
  come back:
  reset and power both put it to sleep again, and the setting outlives a
  reflash. So the radio checks this at every power-on and, if the Power key
  has since been forgotten on the remote page, switches on as usual.

What follows is how SmartStart works.

- **The alarm and the switch-off both enabled** - the schedule decides:
  whichever of the two came last. The alarm - the radio plays; the switch-off
  - it sleeps until the next alarm. So a radio that played by day stays
  asleep if the power comes back at night.
- **No schedule** - asleep before the cut, asleep after it; playing - it
  carries on with what was playing, whatever "Autoplay" says.
- **In the "Only stop the sound" mode** silence takes the place of sleep: the
  radio comes on but plays nothing, with the clock or the weather on the
  screen. So when the schedule says "off" now, and when the timer had stopped
  the sound before the cut.

The schedule needs the time, and the cut took that too. A
[DS3231](hardware.en.md#real-time-clock-ds3231-or-ds1307) gives it if it is
fed directly rather than through the peripheral switch; without one, a time
server over Wi-Fi, about ten seconds of dark screen. If the network is not
there yet either (a router takes a while after the same cut), the radio
sleeps and tries again every five minutes. All that time the screen is dark
and the peripheral switch is closed.

The setting is offered only on a board that something can wake: the Sleep
button or the remote. With SmartStart and "Sleep" **the reset button no longer wakes** a sleeping
radio - to the firmware it looks like power coming on. That goes for flashing
over the UART cable too: the radio may go straight to sleep afterwards. The
Sleep button or the remote wakes it.

Until the firmware starts - the first fraction of a second after power
comes on - nothing drives the pins. So that the amplifier and the backlight
do not blink, pull the peripheral switch and the backlight to "off" with a
resistor, see
["Powering the periphery down in sleep"](hardware.en.md#powering-the-periphery-down-in-sleep).

## Settings

On the device: language, home screen style, scrolling of long lines, the
buffer readout, resume, end of folder, Yandex Music, DLNA, weather, brightness, picture
mirroring, colour inversion, theme, screensaver, sound over Bluetooth, volume step,
bass and treble, loudness, auto volume, volume. They apply at once and
are saved. The same settings are in the web interface, in the same words;
changes either way show at once.

Only in the web interface: the device name, time and time zone, the weather in
detail, the alarm, the sleep timer, the backup.

- **Device name** - how it is called in Bluetooth, as the setup access
  point and in the router's list of devices (there in Latin letters:
  "Радио на кухне" becomes `Radio-na-kukhne`). An empty field is the built-in
  `jradio-XXXX`. The same Latin name with `.local` opens the web interface:
  `http://Radio-na-kukhne.local`.
- **Yandex Music**, **DLNA** - the switches remove the source everywhere; a
  playback already running is not stopped.
- **Buffer** - the left corner of the player's footer: a number ("Buffer 88%")
  or a strip chart of the last twenty seconds. The Minimal style has no such
  row - its buffer is always the line.
- **End of folder** - what the file player does after the last track of a
  folder or playlist: "Stop" stops there (as it always did), "Start over"
  begins again from the first track of the same folder, "Next folder" goes
  on into the next folder. Folders come in the list's own order: first those
  inside the one that ended, then the next one beside it with everything in
  it; empty folders and folders with no music are passed over, and the list
  on screen moves to the folder that is playing. After the drive's last
  folder the player stops. A playlist plays to its end and stops - its order
  is its own.
- **Scrolling** - how long lines move: "left-right", or "left" with a jump
  back to the start.
- **Brightness** - 10 to 100, changed with the encoder right on the row. With a
  light sensor the web page also has **auto brightness**: the brightness
  follows the room, from 5% in the dark to 100% in bright light. While it is
  on, the row shows the current level marked "auto", and neither the encoder
  nor the web slider changes it; the screensaver is lit at the same level. Switched off, the manual level comes back.
  Wiring the sensor is in the [hardware guide](hardware.en.md#light-sensor-bh1750).
- **Volume step** - how many percent one click of the encoder or one press of
  a remote volume key moves the volume: 1 to 20, 5 by default. On the device it
  is changed with the encoder right on the row, on the web with a slider in the
  Encoder group.
- **Sound** - a group of its own on the device; the same in the quick panel,
  and on the web behind the button beside the volume on the player page:
  - **Bass** and **Treble** - tone controls, -12 to +12 dB (bass below
    250 Hz, treble above 4 kHz). On the device they are turned with the
    encoder right on the row, and the sound changes as you turn. A lift adds
    to the sound and leaves the rest alone. Only at the very top of the
    volume, where the lift has no room left, does the radio stop getting
    louder by that much - so that it does not distort;
  - **Balance** - L10 to R10. The channel the balance moves away from gets
    2 dB quieter a step and is silent at the end; the other stays as it was.
    On the device it is turned with the encoder on the row; on the web it is
    in the tone panel on the player page;
  - **Loudness** - off, weak, medium, strong. The ear hears less bass in
    quiet sound, and loudness lifts it the more the quieter the volume: not
    at all at full volume, up to +6, +10 or +15 dB towards quiet. A click
    steps round;
  - **Treble lift** - loudness lifts the treble too, less than the bass (up
    to +3, +6 or +10 dB);
  - **Auto volume** (on the web, "Level the volume") - stations and tracks
    play equally loud, without reaching for the volume at every switch. Off
    by default. How it works:
    - the radio listens to how loud a station plays - the way broadcasters
      measure it (EBU R128, in LUFS), on the stream itself, before the volume
      and the tone; pauses and quiet intros do not count, and one loud advert
      hardly moves it;
    - and brings it to -14 LUFS, by no more than +-9 dB. A new station is
      measured for about three seconds and caught up with in about ten; after
      that the correction moves very slowly, so the volume does not breathe;
    - turning down always works, but a quiet station is lifted only within
      the room the volume has left: at full volume there is none, and the
      figure over the volume says "max". Nothing distorts;
    - a station that has played for 20 seconds is remembered and starts at its
      own level the next time; flicking through stations remembers nothing;
    - Yandex Music tracks and files with ReplayGain or R128 tags are not
      measured: their loudness is known, and a track starts at its correction.

    Over the volume figure is the correction now: "-7 dB", "+2 dB", "..."
    while a station is measured. On the web, under the switch, the same in
    words.
  - **Station** (on the web, "This station's volume", in the tone panel) - a
    nudge of your own for the internet station playing, -6 to +6 dB, if it
    still sounds louder or quieter than the others. Kept per station, and it
    works without auto volume too - a volume of its own for the station. A
    double click on the web slider puts it back to zero. Yandex and files do
    not have it: every track there is its own.
  - **FM level** - only with a tuner fitted: FM's loudness against internet
    radio and files, -6 to +12 dB, 0 by default. A tuner's output is usually
    quieter than the streams - raise it then; at a high setting the loudest
    moments are clipped. On the device it is turned with the encoder right on
    the row, on the web with a slider in the FM radio group.
  - **Sound over S/PDIF** - only with an S/PDIF out on the board: the sound
    goes to the digital output instead of the DAC, switched live. Wiring and
    what goes there - in [Hardware](hardware.en.md#spdif-out).

  They act on everything that plays through the radio itself: internet
  radio, Yandex Music, files, DLNA, FM through the ADC (auto volume - on all
  of it but FM). Sound from a phone
  over Bluetooth goes around them and stays as it is for now. With
  everything at zero and loudness off, the sound passes through unchanged.
- **Invert colours** - if the picture looks like a negative (a dark
  background gone light, colours turned inside out), your display has the
  other kind of glass from the author's: IPS and TN on the same controller
  want the opposite setting. Switch it on and the picture is right, at once
  and for good, with no rebuild. Next to the flips, in the Display group.
- **Style** - the look of every screen: Classic or Minimal (see
  [The Minimal style](#the-minimal-style)). It changes after a restart: both
  sets of screens at once do not fit in memory. In the Display group.
- **Theme** - the screen's colours, the last row of the Display group. Each
  style has its own themes; Minimal has two, Standard and Custom: seven colours
  set on the web (background, main text, artist, station, dim text, accent
  and spectrum - the spectrum analyser's lit cells), the other greys worked out from them. In the Classic style a
  click steps round:
  - **Standard** - the colours it always had;
  - **Contrast** - a black ground, the grey lines brought up close to white,
    a lighter accent. For displays on which the secondary text is hard to
    read;
  - **Custom** - eight colours set on the web, in the same group: background,
    main text, the artist on the player, secondary text (list rows, volume,
    RDS), dim text (stream state, buffer, hints, screensaver), the accent
    (station name, selected row), the screensaver's background (black in
    the Standard and Contrast themes) and the active source - the icon of
    what plays in the player's row of sources (the accent's colour in the
    ready-made themes). Strips, rules and the cursor are worked out from them.
    The device's screen is the preview - a colour is on it as soon as the
    picker closes. "Reset to standard colours" puts all eight back at once.

  If a custom theme comes out unreadable, the Theme row on the device still
  switches to Standard - the presets do not depend on the custom colours.
  Colours that mean something (the red error, Bluetooth's blue, the VU
  meter's green and red) stay as they are whatever the theme.
- **Screensaver** - what the screen does when untouched: none, dimming (to
  the "idle brightness"), a black screen, the **clock** - the time drifting
  over a black screen with the date, the weather and the track title - the
  **static clock** - the same clock standing still in the middle of the
  screen - or the **weather** (see below; with the weather off it cannot be
  chosen, and a chosen one turns into the clock). The delay (15 s - 10 min),
  the idle brightness (not there with auto brightness: the screensaver is lit
  like the screen) and "Comes on" are set on the web: "Always" - the set time after the last
  touch, or "When nothing plays" - only once the music is stopped or paused;
  music starting wakes the screen by itself. Any action wakes the screen; in
  the dark modes the first press only wakes. A press on the web wakes the
  screen too, and is carried out at once.
- **Weather** - a switch on the device; the service, the coordinates and the
  key are on the web.
- **Language** - Russian or English, one switch for the screen and the
  browser, no reboot.

### Time

The time zone from a list and the time server's address (`pool.ntp.org` by
default). There is no battery-backed clock: after power-on the time arrives
from the network a couple of seconds after Wi-Fi connects.

### Weather

The temperature and a sky icon next to the clock on every screen and on the
screensaver. The source is your choice: **Open-Meteo** (no key), **wttr.in**
(no key) or **OpenWeatherMap** (a key is needed). The coordinates are typed
in - latitude and longitude in degrees, as a map writes them; Moscow by
default. The icon tells day from night. Polled every fifteen minutes; under
the source choice the page shows what the panel shows, or the reason nothing
is there.

**The weather screensaver** shows the whole weather, like a weather station,
with colour pictures: the clock and the date; a big picture, the temperature
and what it feels like; humidity, pressure in mmHg, the wind - speed, gusts
and an arrow for where it blows; sunrise and sunset, cloud cover and
precipitation; at the bottom today and the next two days - a picture, the low
and the high, the chance of rain or snow. All three services give the
forecast. On the small
screens some names are left out - the pictures say the same; 320x170 has no
forecast. The picture is redrawn once a minute and moves by a pixel once a
minute so the screen does not burn in. With no weather (no internet, the
service silent for over two hours) the clock, the date and "no weather"
remain.

### About

The last item in the settings: the firmware version, its build date, the web
interface's version and ESP-IDF's. There are two versions because the firmware
and the web interface live in different partitions and are updated by
different commands; when they differ the screen says so - time to update the
data partition (see [Building](build.en.md)).

### Backup

Web interface only. "Download archive" gives a zip with the Wi-Fi networks,
the settings, the Yandex token, the weather key, the table of keys the
remote was taught and the FM stations with their pictures - everything the
device knows about itself. The station
list is exported separately, on the Stations page. Restore takes the whole
archive or one file from it and reboots the device.

It is for rewriting the data partition: download → flash → restore. **The
Wi-Fi password is in the archive in clear text** - keep the file as you would
a password.

### Firmware update

Web interface only. Once a day the radio asks GitHub whether a new version is
out - and tells it nothing about itself. When one is, a notice appears at the
top of the main page and of the settings: the version, a "What's new" link,
and Update and Skip. "What's new" opens, in the settings, the changes of
every version newer than the installed one - the skipped ones included.

Update stops the sound, downloads the firmware for your display and the web
interface, checks them and restarts the radio; the screen shows the progress
meanwhile. Stations, Wi-Fi, settings and the learned remote stay as they
are. Skip hides the notice until the next version; "Check now" in the
settings brings a skipped one back.

In the settings, under "Firmware update": the version running and the latest
one, "Check now" and a switch for the daily check. The update **from a file**
is there too: take two files from the releases page -
`jradio-<version>-<display>.bin` and `jradio-<version>-www.tar` - and choose
them together. The radio checks them (a firmware for another display, or not
jradio at all, does not pass) and asks on its screen: press the encoder to
install. Any other button, or a minute with no answer, cancels. The press is
needed because the web interface is open to the whole home network with no
password.

The firmware goes into the other half of the memory, and only once it has
been checked. Updating over the network works from the version that brought
it; that one is installed the usual way, by cable or from the
[flasher](build.en.md).

## Formats: the details

- FLAC plays in 24 bits too (truncated to 16 on the output).
- Seeking exists for files only: radio and Yandex stations have neither a
  length nor a position. A track's length is computed from size and bitrate -
  it drifts a little on variable bitrate.
- `.m4a` (AAC in an MP4 container) is not read - raw ADTS only.
- HLS: MP3 or AAC segments, MPEG-TS ones too; fMP4 is not read.
- WAV - from drives only, 16-bit; it does not play from a media server.
