/* The wiring editor's model: what a board is made of, which pin carries which
   signal, what the rules are, and how that becomes board.csv - with no DOM in
   it, so the same file runs under Node for the tests and, later, on the web
   flasher's page and beside the device's own "hardware" page.

   The shape of the model is the shape of the file. A board is a flat map of
   key -> value, keyed exactly as board.csv is written, so the editor, the
   file and (later) the firmware's parser all speak one vocabulary and there is
   nothing to translate between them. Buses come first and own their pins;
   devices name the bus they sit on and add only what is theirs - a chip
   select, a mute line, an interrupt. That is what lets a second I2C device be
   a line in the table rather than two more pins.

   Every rule in validate() is one the firmware will apply to the same file;
   the two are kept the same by testing them on the same cases. */
(function (root, factory) {
  'use strict';
  if (typeof module === 'object' && module.exports) module.exports = factory();
  else root.jradioHardware = factory();
})(typeof self !== 'undefined' ? self : this, function () {
  'use strict';

  const NONE = 'none';
  /* A part switched on whose pin has not been chosen yet: on the board, so
     its row is open, but no pin - which the rules report, so it cannot be
     flashed or downloaded as a guess. */
  const UNSET = 'unset';
  const FORMAT = '1';

  /* The module as it sits on the board: the ESP32-S3-DevKitC-1's two headers,
     top to bottom, left then right. A pin is either a GPIO or one of the
     supply, ground and reset pins, which are drawn but never assigned. The
     flash's GPIO 26-32 and the PSRAM's 33-34 are not on the header at all. */
  const HEADER = {
    left: [
      {label: '3V3', kind: 'power'}, {label: '3V3', kind: 'power'}, {label: 'RST', kind: 'reset'},
      {gpio: 4}, {gpio: 5}, {gpio: 6}, {gpio: 7}, {gpio: 15}, {gpio: 16}, {gpio: 17}, {gpio: 18},
      {gpio: 8}, {gpio: 3}, {gpio: 46}, {gpio: 9}, {gpio: 10}, {gpio: 11}, {gpio: 12}, {gpio: 13},
      {gpio: 14}, {label: '5V', kind: 'power'}, {label: 'GND', kind: 'ground'},
    ],
    right: [
      {label: 'GND', kind: 'ground'}, {gpio: 43, label: 'TX'}, {gpio: 44, label: 'RX'},
      {gpio: 1}, {gpio: 2}, {gpio: 42}, {gpio: 41}, {gpio: 40}, {gpio: 39}, {gpio: 38},
      {gpio: 37}, {gpio: 36}, {gpio: 35}, {gpio: 0}, {gpio: 45}, {gpio: 48}, {gpio: 47},
      {gpio: 21}, {gpio: 20}, {gpio: 19}, {label: 'GND', kind: 'ground'}, {label: 'GND', kind: 'ground'},
    ],
  };

  /* The one module the firmware is built for: the partition table wants its
     16 MB of flash and sdkconfig its octal PSRAM, which drives 35-37 itself.
     The quad-PSRAM N8R2 would need a build of its own before it can be
     offered here. */
  const MODULES = {
    esp32s3_n16r8: {psramOctal: true},
    /* The same module with its memory on 1.8 V (N16R8V, N32R8V): the firmware
       is the same, but GPIO 47 and 48 sit on that supply and swing 1.8 V,
       short of a 3.3 V part's high. */
    esp32s3_n16r8v: {psramOctal: true, pins1v8: [47, 48]},
  };

  /* A pin value meaning "the module's RST pad", next to a GPIO number and NONE. */
  const RESET = 'rst';
  const RTC_GPIO_MAX = 21;
  const USB_PINS = {usb_dp: 20, usb_dm: 19};
  const CONSOLE_PINS = [43, 44];
  const STRAPPING_PINS = [0, 3, 45, 46];
  const JTAG_PINS = [39, 40, 41, 42];
  const OCTAL_PSRAM_PINS = [35, 36, 37];
  /* SPI2's IOMUX pins, the ones a 40 MHz panel bus is measured on; anything
     else goes through the GPIO matrix and may not hold that clock. SPI3 on the
     S3 has no IOMUX pins at all, so it is never warned about. */
  const SPI2_IOMUX = {sclk: 12, mosi: 11, cs: 10};

  const DISPLAYS = [
    'st7796s_480_320', 'st7796s_320_480', 'ili9488_480_320', 'ili9488_320_480',
    'ili9341_320_240', 'ili9341_240_320', 'st7789_320_240', 'st7789_240_320',
    'st7789_320_170', 'nv3007_428_142', 'axs15231b_480_320', 'axs15231b_320_480',
  ];
  /* The JC3248W535's glass: on the board's own QSPI tracks rather than SPI2's
     IOMUX pair, and with no D/C line. Not a choice, so not fields - only
     pins the check counts as taken. As board_parts.h has them. */
  const QSPI_DISPLAYS = ['axs15231b_480_320', 'axs15231b_320_480'];
  const isQspi = (display) => QSPI_DISPLAYS.includes(String(display));
  /* With the glass's tearing line, which the firmware does not read but
     which is soldered to 38 all the same: nothing else can have it. */
  const QSPI_PINS = {tft_qspi_sclk: 47, tft_qspi_d0: 21, tft_qspi_d1: 48, tft_qspi_d2: 40, tft_qspi_d3: 39,
                     tft_qspi_te: 38};

  /* The boards the page knows whole. The JC3248W535 is told apart by its
     display, which no other board has, so the choice is no key of the file:
     a file written for it reopens as it, and the firmware has nothing new to
     read (.scratch/flasher-board-presets, 2026-12-07). */
  const BOARDS = ['devkitc', 'jc3248w535', 'es3c28p', 'es3n28p'];
  /* The two LCDwiki 2.8-inch boards by their glass's wiring: CS on 10, D/C on
     46 and the backlight on 45 are soldered, and no other board the page
     knows has them; the touch chip tells the one from the other. It was the
     codec until people wanted a DAC of their own on the free pins, and a file
     with one reopened as a DevKitC (2026-12-21). */
  const isEs3 = (values) => !isQspi(values.display) && String(values.tft_cs) === '10' &&
    String(values.tft_dc) === '46' && String(values.tft_backlight) === '45';
  const boardOf = (values) => (isQspi(values.display) ? 'jc3248w535'
    : isEs3(values) ? (values.touch === 'ft6336u' ? 'es3c28p' : 'es3n28p') : 'devkitc');
  /* The JC3248W535 as it comes. What is soldered behind the glass and never
     moves - the glass, its touch half, the module - is BOARD_LOCKED; the
     card, the speaker's amplifier and the battery divider on GPIO 5 are the
     board's too, held as they are in the plain mode and free to rewire in
     the expert one (Ден, 2026-12-07). Nothing is wired to the free pins: the
     encoder, the buttons and the rest start off. The touch chip's interrupt
     is on 3; the firmware asks the chip over the bus rather than read it. */
  const BOARD_535 = {
    module: 'esp32s3_n16r8', display: 'axs15231b_480_320',
    tft_cs: 45, tft_dc: NONE, tft_reset: RESET, tft_backlight: 1,
    touch: 'axs15231b', touch_i2c: '0', touch_int: 3, i2c0_sda: 4, i2c0_scl: 8,
    dac: 'ns4168', dac_mute: NONE, dac_mono: 1, i2s0_bclk: 42, i2s0_lrck: 2, i2s0_dout: 41,
    sd_cs: 10, spi3_sclk: 12, spi3_mosi: 11, spi3_miso: 13,
    encoder_right: NONE, encoder_left: NONE, encoder_button: NONE,
    encoder2_right: NONE, encoder2_left: NONE, encoder2_button: NONE,
    button_sleep: NONE, button_quick_menu: NONE, button_prev: NONE, button_next: NONE,
    usb_dp: NONE,
  };
  const BOARD_LOCKED = ['module', 'tft_cs', 'tft_reset', 'tft_backlight', 'touch', 'touch_int', 'i2c0_sda', 'i2c0_scl',
                        ...Object.keys(QSPI_PINS)];
  // Held in the plain mode, the expert's to change; "changed" is against these.
  const BOARD_OWN = ['i2s0_bclk', 'i2s0_lrck', 'i2s0_dout', 'dac_mono', 'sd_cs', 'spi3_sclk', 'spi3_mosi', 'spi3_miso'];
  /* The amplifier's: held while the NS4168 is the DAC. Another DAC chosen in
     the plain mode goes on free pins, the NS4168 left as it is soldered. */
  const BOARD_AMP = ['i2s0_bclk', 'i2s0_lrck', 'i2s0_dout', 'dac_mono'];
  /* The pins on the board's connectors that nothing on it uses - all a plain
     board can wire - and what the expert mode adds: the card's, the
     amplifier's and the battery divider's (5), each freed by taking the part
     off the board. */
  const BOARD_535_FREE = [6, 7, 9, 14, 15, 16, 17, 18, 46];
  /* The Bluetooth module's UART on P3/P4 (GND, 3V3, IO17, IO18) in the plain
     mode, those pins going back to the free ones without it. */
  const BOARD_535_BT = {uart1_tx: 17, uart1_rx: 18};
  /* The plain board has no I2C out: its bus is the touch panel's, inside.
     What would hang off it waits for the expert mode - P4 rewired onto 4/8. */
  const BOARD_535_I2C_PARTS = ['fm', 'rtc', 'light', 'adc'];
  const BOARD_535_EXPERT = [5, 10, 11, 12, 13, 2, 41, 42];
  const BATTERY_535_GPIO = 5;
  /* The JC3248W535's connectors as the board comes (schematic, "Extended
     IO"), pin 1 first. Only a reference beside the module's picture: a board
     with a connector added or rewired is still wired by the module's pins. */
  const CONNECTORS_535 = [
    {name: 'P1', pins: [{label: '5V'}, {gpio: 43, label: 'TX'}, {gpio: 44, label: 'RX'}, {label: 'GND'}]},
    {name: 'P2', pins: [5, 6, 7, 15, 16, 46, 9, 14].map((gpio) => ({gpio}))},
    {name: 'P3', pins: [{label: 'GND'}, {label: '3V3'}, {gpio: 17}, {gpio: 18}]},
    {name: 'P4', pins: [{label: 'GND'}, {label: '3V3'}, {gpio: 17}, {gpio: 18}]},
  ];

  /* The LCDwiki ES3C28P (2.8" ESP32-S3 Display) as it comes: an ILI9341V
     IPS glass, an FT6336G touch chip and an ES8311 codec on the I2C pair it
     brings out, the FM8002E speaker amplifier enabled low on 1, the card's
     SDMMC slot read in SPI mode (CLK, CMD, DAT0, DAT3 - the board's IO
     table). In the plain mode only the 1.25 mm expansion socket's four pins
     are free, and the I2C socket takes a clock beside the touch chip and the
     codec. The expert mode gives a drive the USB-C - the S3's own USB, the
     log's and Improv's - and the card's six lines to wires soldered to the
     slot: a W5500 on its SPI, or the card off and the lines the person's.
     The I2S lines a tuner or the Bluetooth module would need go to the codec
     alone, in either mode. (Ден, 2026-12-20) */
  const BOARD_ES3C28P = {
    module: 'esp32s3_n16r8', display: 'ili9341_320_240',
    tft_cs: 10, tft_dc: 46, tft_reset: RESET, tft_backlight: 45,
    touch: 'ft6336u', touch_i2c: '0', touch_int: 17, i2c0_sda: 16, i2c0_scl: 15,
    dac: 'es8311', dac_mute: NONE, dac_mono: 0, dac_i2c: '0', dac_address: '0x18',
    i2s0_bclk: 5, i2s0_lrck: 7, i2s0_dout: 8, i2s0_mclk: 4,
    amp_enable: 1, amp_on_level: 0,
    sd_cs: 47, spi3_sclk: 38, spi3_mosi: 40, spi3_miso: 39,
    encoder_right: NONE, encoder_left: NONE, encoder_button: NONE,
    encoder2_right: NONE, encoder2_left: NONE, encoder2_button: NONE,
    button_sleep: NONE, button_quick_menu: NONE, button_prev: NONE, button_next: NONE,
    usb_dp: NONE,
  };
  /* The ES3N28P is the same board without the touch panel (the maker's one
     manual and schematic for both). */
  const BOARD_ES3N28P = {...BOARD_ES3C28P, touch: NONE, touch_int: NONE};
  const es3Preset = (values) => (boardOf(values) === 'es3n28p' ? BOARD_ES3N28P : BOARD_ES3C28P);
  // The parts that are chosen on it: which way up, the DAC, and what goes on the free pins.
  const ES3C28P_FREE_KEYS = ['display', 'dac', 'encoder_right', 'encoder_left', 'encoder_button',
                             'encoder2_right', 'encoder2_left', 'encoder2_button',
                             'button_sleep', 'button_quick_menu', 'button_prev', 'button_next', 'usb_dp'];
  const ES3C28P_LOCKED = Object.keys(BOARD_ES3C28P).filter((key) => !ES3C28P_FREE_KEYS.includes(key));
  const BOARD_ES3C28P_FREE = [2, 3, 14, 21];
  /* The card's slot: CLK, CMD, DAT0 and DAT3, which the card in SPI mode
     uses, and DAT1/DAT2, which it leaves alone. */
  const BOARD_ES3C28P_EXPERT = [38, 39, 40, 41, 47, 48];
  const ES3C28P_SD_KEYS = ['sd_cs', 'spi3_sclk', 'spi3_mosi', 'spi3_miso'];
  /* The codec's rows, and those of the speaker amplifier it feeds: the
     board's while the ES8311 is the DAC. A DAC of one's own goes on the free
     pins, and the board's amplifier, which only the codec drives, is left
     off - its switch then a free one, for the new DAC's own (2026-12-21). */
  const ES3_CODEC_KEYS = ['dac_mute', 'dac_mono', 'dac_i2c', 'dac_address', 'i2s0_bclk', 'i2s0_lrck',
                          'i2s0_dout', 'i2s0_mclk', 'amp_enable', 'amp_on_level'];
  const ES3_CODEC_I2S = ['i2s0_bclk', 'i2s0_lrck', 'i2s0_dout', 'i2s0_mclk'];
  // On the I2C socket's bus, where an amplifier set up over I2C must not answer too.
  const ES3_CODEC_ADDRESS = '0x18';
  // The board's I2S is the codec's: nothing else can hang off it.
  const ES3C28P_ABSENT = ['bluetooth', 'uart1', 'fm', 'adc'];
  // What the expert mode alone offers.
  const ES3C28P_EXPERT_PARTS = ['usb', 'eth'];
  /* The sockets as the silkscreen labels them, left to right with the board
     face down and the sockets on the top edge (the maker's interface photo,
     2026-12-20): the page gives no pin 1. The expansion socket has no
     supply pins. */
  const CONNECTORS_ES3C28P = [
    {name: 'GPIO', pins: [21, 14, 3, 2].map((gpio) => ({gpio}))},
    {name: 'I2C', pins: [{gpio: 16, label: 'SDA'}, {gpio: 15, label: 'SCL'}, {label: 'GND'}, {label: '3V3'}]},
    {name: 'UART', pins: [{label: '5V'}, {label: 'GND'}, {gpio: 43, label: 'TX'}, {gpio: 44, label: 'RX'}]},
  ];

  /* Every key of the file, in the order it is written, with what it holds:
       pin      a GPIO number, required
       opt_pin  a GPIO number or "none"
       fixed    a pin the chip decides (the USB pair): the number, or "none"
       choice   one of `options`
       bool     0 or 1
       int      a number
       text     free text
     `device` groups the keys for the page and for the enable/disable rule;
     `bus` on a device key names which bus field the device sits on;
     `define` is the same setting's name in board_options.h, shown on the
     label so a reader of the header finds the row and back. */
  const FIELDS = [
    {key: 'board_format', kind: 'text', device: 'board', fixed: FORMAT},
    {key: 'board_name', kind: 'text', device: 'board', dflt: '', hint: true},
    /* Which board: one of one's own on a DevKitC, or one the page knows
       whole. Read from the display - see BOARDS - and in no file. */
    {key: 'board_kind', kind: 'choice', device: 'board', options: BOARDS, virtual: true,
     read: (values) => boardOf(values),
     write: (values, choice) => chooseBoard(values, choice)},
    /* The expert mode of a known board: its card, its amplifier and its
       battery divider's pin become the person's to rewire. Kept by the page,
       not the file; a file that already differs opens in it. */
    {key: 'board_expert', kind: 'bool', device: 'board', virtual: true,
     when: (values) => boardOf(values) !== 'devkitc',
     read: (values) => (boardExpert(values) ? 1 : 0),
     write: (values, on) => setBoardExpert(values, Number(on) === 1)},
    {key: 'module', kind: 'choice', device: 'board', options: Object.keys(MODULES), dflt: 'esp32s3_n16r8'},
    {key: 'display', kind: 'choice', device: 'board', options: DISPLAYS, dflt: 'st7796s_480_320', define: 'DISPLAY'},

    /* SPI2's pins are the chip's own (IOMUX) and are not chosen: the display
       bus runs at 40 MHz on them and nowhere else. They are shown, not
       edited; a file saying otherwise is read as these. No MISO: the display
       only listens, and the firmware brings the bus up without one - which
       is why the card cannot share it. */
    {key: 'spi2_sclk', kind: 'fixed', device: 'spi2', dflt: SPI2_IOMUX.sclk, locked: true, define: 'TFT_SCLK_GPIO'},
    {key: 'spi2_mosi', kind: 'fixed', device: 'spi2', dflt: SPI2_IOMUX.mosi, locked: true, define: 'TFT_MOSI_GPIO'},
    {key: 'spi3_sclk', kind: 'opt_pin', device: 'spi3', dflt: 41, define: 'SDC_SCK_GPIO'},
    {key: 'spi3_mosi', kind: 'opt_pin', device: 'spi3', dflt: 42, define: 'SDC_MOSI_GPIO'},
    {key: 'spi3_miso', kind: 'opt_pin', device: 'spi3', dflt: 40, define: 'SDC_MISO_GPIO'},
    {key: 'i2s0_bclk', kind: 'opt_pin', device: 'i2s0', dflt: 18, define: 'I2S_BCLK_GPIO'},
    {key: 'i2s0_lrck', kind: 'opt_pin', device: 'i2s0', dflt: 17, define: 'I2S_LRCK_GPIO'},
    {key: 'i2s0_dout', kind: 'opt_pin', device: 'i2s0', dflt: 16, define: 'I2S_DOUT_GPIO'},
    /* The one line into the S3: the FM tuner's sound, on the DAC's clocks.
       Only there while the tuner sends its sound over I2S - with the module's
       analogue output there is no line, and a row for it is a row to get wrong. */
    /* Shown in the tuner's card rather than the bus's (showIn): they are the
       tuner's wires, chosen where the chip and its sound are. */
    {key: 'i2s0_din', kind: 'opt_pin', device: 'i2s0', showIn: 'fm', dflt: NONE, define: 'I2S_DIN_GPIO',
     when: (values) => (deviceEnabled(values, 'fm') && !isNone(values.fm_i2s)) ||
                       deviceEnabled(values, 'adc')},
    /* The ADC's master clock, 256 x the sample rate, out of the S3's I2S0. A
       slave converter wants it and a DAC does not; so it is a row only while an
       ADC is on the board. */
    /* And the ES8311's, which has no clock of its own; on the ES3C28P that
       row is the board's, locked, so it stays in the tuner's card all the same. */
    {key: 'i2s0_mclk', kind: 'opt_pin', device: 'i2s0', showIn: 'fm', dflt: NONE, define: 'I2S_MCLK_GPIO',
     when: (values) => deviceEnabled(values, 'adc') || values.dac === 'es8311'},
    {key: 'uart1_tx', kind: 'opt_pin', device: 'uart1', dflt: NONE, define: 'BT_UART_TX_GPIO'},
    {key: 'uart1_rx', kind: 'opt_pin', device: 'uart1', dflt: NONE, define: 'BT_UART_RX_GPIO'},
    /* The tuner's control bus, and later the PCM5122's: one pair however
       many chips hang off it, each at its own address. */
    {key: 'i2c0_sda', kind: 'opt_pin', device: 'i2c0', dflt: NONE, define: 'FM_I2C_SDA_GPIO'},
    {key: 'i2c0_scl', kind: 'opt_pin', device: 'i2c0', dflt: NONE, define: 'FM_I2C_SCL_GPIO'},

    /* The display is always on SPI2: only that bus has IOMUX pins on the S3,
       and the 40 MHz the wide panels run at holds on those alone. The key
       stays in the file so the card can say "the display's bus" by number. */
    {key: 'tft_spi', kind: 'text', device: 'tft', fixed: '2', bus: 'spi', define: 'DISPLAY_SPI_PERIPHERAL'},
    /* The display has no switch: the firmware does not boot without one. */
    {key: 'tft_cs', kind: 'pin', device: 'tft', dflt: 10, define: 'TFT_CS_GPIO'},
    /* The JC3248W535's other glass lines: shown with the rest of the display,
       in no file - board_parts.h has them. */
    ...Object.entries(QSPI_PINS).map(([key, gpio]) => ({
      key, kind: 'fixed', device: 'tft', virtual: true, read: () => gpio,
      when: (values) => isQspi(values.display)})),
    {key: 'tft_dc', kind: 'pin', device: 'tft', dflt: 47, define: 'TFT_DC_GPIO',
     when: (values) => !isQspi(values.display)},
    /* The display's RST is most often tied to the module's own RST pad - the
       README board does that - so the field takes RESET besides a GPIO or
       "none" (a module with no reset pin at all). */
    {key: 'tft_reset', kind: 'opt_pin', device: 'tft', dflt: RESET, resetOk: true, define: 'TFT_RESET_GPIO'},
    {key: 'tft_backlight', kind: 'pin', device: 'tft', dflt: 2, define: 'TFT_BACKLIGHT_GPIO'},

    /* The encoder can be left off only where a touch panel drives the menus
       (the JC3248W535); off is its three lines none - see deviceEnabled. */
    {key: 'encoder_right', kind: 'pin', device: 'encoder', dflt: 5, enables: true, define: 'ENCODER_RIGHT_GPIO'},
    {key: 'encoder_left', kind: 'pin', device: 'encoder', dflt: 7, define: 'ENCODER_LEFT_GPIO'},
    {key: 'encoder_button', kind: 'pin', device: 'encoder', dflt: 6, define: 'ENCODER_BUTTON_GPIO'},
    /* The internal pull-ups are always on (2026-10-20): a button wired with
       none of its own and the box left unticked was a Sleep button that
       pressed itself. Kept as keys, always 1, so files from before load. */
    {key: 'encoder_pullups', kind: 'bool', device: 'encoder', fixed: 1},
    /* Three buttons on the encoder's three lines: + on Right, - on Left, OK on
       Push. One or the other - the lines are the same. */
    {key: 'encoder_buttons', kind: 'bool', device: 'encoder', dflt: 0, define: 'ENCODER_AS_BUTTONS'},
    /* A second encoder, optional: the lists, scrubbing and tuning go to it,
       the volume and the pause stay on the first. Off is its three lines
       none, as for the first. */
    {key: 'encoder2_right', kind: 'pin', device: 'encoder2', dflt: NONE, enables: true, define: 'ENCODER2_RIGHT_GPIO'},
    {key: 'encoder2_left', kind: 'pin', device: 'encoder2', dflt: NONE, define: 'ENCODER2_LEFT_GPIO'},
    {key: 'encoder2_button', kind: 'pin', device: 'encoder2', dflt: NONE, define: 'ENCODER2_BUTTON_GPIO'},

    {key: 'button_sleep', kind: 'opt_pin', device: 'buttons', dflt: 21, define: 'BUTTON_SLEEP_GPIO'},
    {key: 'button_quick_menu', kind: 'opt_pin', device: 'buttons', dflt: 45, define: 'BUTTON_QUICK_MENU_GPIO'},
    {key: 'button_prev', kind: 'opt_pin', device: 'buttons', dflt: 46, define: 'BUTTON_PREV_GPIO'},
    {key: 'button_next', kind: 'opt_pin', device: 'buttons', dflt: 9, define: 'BUTTON_NEXT_GPIO'},
    {key: 'buttons_pullups', kind: 'bool', device: 'buttons', fixed: 1},

    /* The infrared receiver: one pin, off by default like the README board. */
    {key: 'ir_receiver', kind: 'opt_pin', device: 'ir', dflt: NONE, enables: true, define: 'IR_RECEIVER_GPIO'},

    /* The output is always there: a player without one is no player. The
       SSM3582 is a class-D amplifier with an I2S input in the DAC's place, set
       up over I2C0 - its bus, the address its ADDR0/ADDR1 strap and the
       analogue gain (13 dB already swings 6.3 V peak) are its rows alone. The
       ES9038Q2M is a decoder board on four wires, with its own clock and no
       setup bus. "none" is S/PDIF alone, for a board that goes to a receiver.
       The ES8311 is the ES3C28P's codec, on that board alone - see boardOf. */
    {key: 'dac', kind: 'choice', device: 'dac',
     options: ['pcm5102', 'ns4168', 'ssm3582', 'es9038q2m', 'es8311', 'none'], dflt: 'pcm5102', define: 'AUDIO_DAC'},
    {key: 'dac_i2s', kind: 'choice', device: 'dac', options: ['0'], dflt: '0', bus: 'i2s',
     when: (values) => values.dac !== 'none'},
    /* The SSM3582 is powered down over I2C and has no such pin. */
    {key: 'dac_mute', kind: 'opt_pin', device: 'dac', dflt: NONE, define: 'AUDIO_DAC_MUTE_GPIO',
     when: (values) => values.dac === 'pcm5102'},
    /* S/PDIF on its own pin, encoded on I2S0; the settings choose it or the DAC. */
    {key: 'spdif_out', kind: 'opt_pin', device: 'dac', dflt: NONE, define: 'AUDIO_SPDIF_GPIO'},
    /* An amplifier that plays one channel of the two, like the JC3248W535's
       NS4168: both then carry (L+R)/2. */
    {key: 'dac_mono', kind: 'bool', device: 'dac', dflt: 0, define: 'AUDIO_DAC_MONO',
     when: (values) => values.dac !== 'none'},
    {key: 'dac_i2c', kind: 'choice', device: 'dac', options: ['0'], dflt: '0', bus: 'i2c',
     when: (values) => values.dac === 'ssm3582' || values.dac === 'es8311'},
    {key: 'dac_address', kind: 'choice', device: 'dac', dflt: '0x10', define: 'SSM3582_I2C_ADDRESS',
     options: Array.from({length: 16}, (_, index) => `0x${(0x10 + index).toString(16)}`),
     when: (values) => values.dac === 'ssm3582'},
    {key: 'dac_gain', kind: 'choice', device: 'dac', options: ['13', '16', '19', '21'], dflt: '13',
     define: 'SSM3582_GAIN_DB', when: (values) => values.dac === 'ssm3582'},
    {key: 'amp_enable', kind: 'opt_pin', device: 'amp', dflt: NONE, enables: true, define: 'AUDIO_AMP_GPIO'},
    {key: 'amp_on_level', kind: 'bool', device: 'amp', dflt: 1, define: 'AUDIO_AMP_ON_LEVEL'},

    {key: 'peripheral_power', kind: 'opt_pin', device: 'power', dflt: NONE, enables: true, define: 'PERIPHERAL_POWER_GPIO'},
    {key: 'peripheral_power_on_level', kind: 'bool', device: 'power', dflt: 1, define: 'PERIPHERAL_POWER_ON_LEVEL'},

    {key: 'usb_dp', kind: 'fixed', device: 'usb', dflt: USB_PINS.usb_dp, enables: true, define: 'USB_DP_GPIO'},
    {key: 'usb_dm', kind: 'fixed', device: 'usb', dflt: USB_PINS.usb_dm, define: 'USB_DM_GPIO'},

    /* The card's bus is SPI3 and no choice: the display's SPI2 has no MISO
       in the firmware, so a card there would build and never mount. */
    {key: 'sd_spi', kind: 'choice', device: 'sd', options: ['3'], dflt: '3', bus: 'spi'},
    {key: 'sd_cs', kind: 'opt_pin', device: 'sd', dflt: 1, enables: true, define: 'SDC_CS_GPIO'},

    /* A W5500 on the card's bus with a CS of its own. Without the interrupt
       the firmware polls the chip; without the reset it resets it over SPI. */
    {key: 'eth_spi', kind: 'choice', device: 'eth', options: ['3'], dflt: '3', bus: 'spi'},
    {key: 'eth_cs', kind: 'opt_pin', device: 'eth', dflt: NONE, enables: true, define: 'ETH_W5500_CS_GPIO'},
    {key: 'eth_int', kind: 'opt_pin', device: 'eth', dflt: NONE, define: 'ETH_W5500_INT_GPIO'},
    /* Or tied to the module's RST, like the display's: no GPIO, and the chip
       restarts with the S3 on power-up and on the button. */
    {key: 'eth_rst', kind: 'opt_pin', device: 'eth', dflt: NONE, resetOk: true, define: 'ETH_W5500_RST_GPIO'},

    {key: 'bluetooth', kind: 'choice', device: 'bluetooth', options: [NONE, 'jradio_bt'], dflt: NONE, enables: true, define: 'BLUETOOTH'},
    {key: 'bt_uart', kind: 'choice', device: 'bluetooth', options: ['1'], dflt: '1', bus: 'uart'},
    /* The module's audio goes over the DAC's I2S bus - both directions - so
       the card names that bus as its "sound". */
    {key: 'bt_i2s', kind: 'choice', device: 'bluetooth', options: ['0'], dflt: '0', bus: 'i2s'},
    {key: 'bt_din', kind: 'opt_pin', device: 'bluetooth', dflt: NONE, define: 'BT_I2S_DIN_GPIO'},

    /* The FM tuner, controlled over I2C. Its sound is its own analogue
       output, or - the RDA5807FP - I2S into the S3, which then plays it
       through the DAC with the knob and the meter like every other source. */
    /* The file's keys for the tuner are the firmware's view of it: one chip
       family, an I2S output wired or not, an ADC wired or not. The page shows
       what a person chooses instead - the two chips, and for the M its sound -
       through the two virtual rows below, which read and write those keys and
       are in no file. The keys themselves have no row of their own. */
    {key: 'fm_tuner', kind: 'choice', device: 'fm', options: [NONE, 'rda5807'], dflt: NONE, enables: true, hidden: true, define: 'FM_TUNER'},
    {key: 'fm_chip', kind: 'choice', device: 'fm', options: ['rda5807m', 'rda5807fp'], virtual: true,
     /* The FP is the one with an I2S output, and it is wired for it: that is
        the whole difference the firmware sees. */
     read: (values) => (isNone(values.fm_i2s) ? 'rda5807m' : 'rda5807fp'),
     write: (values, choice) => {
       if (choice === 'rda5807fp') {
         /* Its sound is on the data line; an ADC would be a second source for it. */
         return {...values, adc: NONE, i2s0_mclk: NONE, fm_i2s: '0'};
       }
       const next = {...values, fm_i2s: NONE};
       if (!deviceEnabled(next, 'adc')) next.i2s0_din = NONE;
       return next;
     }},
    {key: 'fm_i2c', kind: 'choice', device: 'fm', options: ['0'], dflt: '0', bus: 'i2c'},
    /* The M has only an analogue output - to an amplifier, or through an ADC
       into the S3 - so the choice is there for it alone. */
    {key: 'fm_sound', kind: 'choice', device: 'fm', options: ['analog', 'adc'], virtual: true,
     when: (values) => isNone(values.fm_i2s),
     read: (values) => (deviceEnabled(values, 'adc') ? 'adc' : 'analog'),
     write: (values, choice) => setDeviceEnabled(values, 'adc', choice === 'adc')},
    {key: 'fm_i2s', kind: 'choice', device: 'fm', options: [NONE, '0'], dflt: NONE, bus: 'i2s', hidden: true},

    /* An ADC on the I2S input: the RDA5807M has no I2S of its own, and this
       takes its analogue output into the S3 - the same data line the
       RDA5807FP's I2S output would use, so never both. */
    {key: 'adc', kind: 'choice', device: 'adc', options: [NONE, 'pcm1808'], dflt: NONE, enables: true, define: 'AUDIO_ADC'},
    {key: 'adc_i2s', kind: 'choice', device: 'adc', options: ['0'], dflt: '0', bus: 'i2s'},

    /* A real-time clock on I2C0, beside the tuner if there is one: the time
       at power-up with no network, and an alarm that wakes without Wi-Fi. */
    {key: 'rtc', kind: 'choice', device: 'rtc', options: [NONE, 'ds3231', 'ds1307'], dflt: NONE, enables: true, define: 'RTC_CHIP'},
    {key: 'rtc_i2c', kind: 'choice', device: 'rtc', options: ['0'], dflt: '0', bus: 'i2c'},

    /* An ambient light sensor on the same I2C0, for the automatic backlight
       the web settings switch on. Its ADDR pin picks the address. */
    {key: 'light_sensor', kind: 'choice', device: 'light', options: [NONE, 'bh1750'], dflt: NONE, enables: true, define: 'LIGHT_SENSOR'},
    {key: 'light_i2c', kind: 'choice', device: 'light', options: ['0'], dflt: '0', bus: 'i2c'},
    {key: 'light_address', kind: 'choice', device: 'light', options: ['0x23', '0x5c'], dflt: '0x23'},

    /* A touch panel on the same I2C0. Its interrupt line is optional: without
       it the chip is asked over the bus. The card's switch says none, so the
       chip's list (`picks`) has no dash in it. */
    {key: 'touch', kind: 'choice', device: 'touch', options: [NONE, 'ft6336u', 'axs15231b'], picks: ['ft6336u', 'axs15231b'], dflt: NONE, enables: true, define: 'TOUCH_CHIP'},
    {key: 'touch_i2c', kind: 'choice', device: 'touch', options: ['0'], dflt: '0', bus: 'i2c'},
    {key: 'touch_int', kind: 'opt_pin', device: 'touch', dflt: NONE, define: 'TOUCH_INT_GPIO'},

    /* Software sources, built in or left out: no pins, but a line in the
       header each. Both are on in the README board. They have no card: the
       firmware on this site is built with both, and the device does not read
       these keys at all - only a build from source does, through the header -
       while its own settings hide either source. */
    {key: 'yandex_music', kind: 'bool', device: 'features', dflt: 1, define: 'YANDEX_MUSIC'},
    {key: 'dlna', kind: 'bool', device: 'features', dflt: 1, define: 'DLNA'},
  ];

  const FIELD_BY_KEY = Object.fromEntries(FIELDS.map((field) => [field.key, field]));

  /* The page's order: the board, then each part with its bus right under
     it - the display's SPI2, the DAC's I2S, the card's SPI3, the module's
     UART - so the wires sit next to what they serve. */
  const DEVICES = [
    'board', 'tft', 'spi2', 'touch', 'encoder', 'encoder2', 'buttons', 'ir', 'dac', 'i2s0', 'amp', 'power',
    'usb', 'sd', 'eth', 'spi3', 'bluetooth', 'uart1', 'fm', 'rtc', 'light', 'i2c0',
  ];
  const BUSES = ['spi2', 'spi3', 'i2s0', 'uart1', 'i2c0'];

  /* What each device needs of its bus, by the bus's pin names. */
  const BUS_NEEDS = {
    tft: {spi: ['sclk', 'mosi']},
    sd: {spi: ['sclk', 'mosi', 'miso']},
    eth: {spi: ['sclk', 'mosi', 'miso']},
    dac: {i2s: ['bclk', 'lrck', 'dout'], i2c: ['sda', 'scl']},
    bluetooth: {uart: ['tx', 'rx'], i2s: ['bclk', 'lrck', 'dout']},
    fm: {i2c: ['sda', 'scl'], i2s: ['bclk', 'lrck', 'din']},
    adc: {i2s: ['bclk', 'lrck', 'din', 'mclk']},
    rtc: {i2c: ['sda', 'scl']},
    light: {i2c: ['sda', 'scl']},
    touch: {i2c: ['sda', 'scl']},
  };

  /* What a device switched on from "none" comes up with. No pin is guessed:
     a guess that looks plausible is the one nobody checks, and the bench
     board was flashed with its amplifier's MUTE on the 48 this used to put
     there instead of its own 39 - a board that played into a muted amplifier.
     So the pin starts unset and the rules hold the file back until it is
     chosen. Only the USB pair is filled in, being the chip's and no choice;
     the module's UART pins are left as they are, and unwired they are what
     the rules ask for. The tuner's pins
     follow the same rule: its rows come up as a dash, and the check asks for
     them. A proposal that was free on the default board was taken on the
     bench - GPIO 14, its Bluetooth module's UART. */
  const ENABLE_VALUES = {
    ir: {ir_receiver: UNSET},
    amp: {amp_enable: UNSET},
    power: {peripheral_power: UNSET},
    usb: {usb_dp: USB_PINS.usb_dp, usb_dm: USB_PINS.usb_dm},
    sd: {sd_cs: UNSET},
    eth: {eth_cs: UNSET},
    bluetooth: {bluetooth: 'jradio_bt'},
    fm: {fm_tuner: 'rda5807'},
    adc: {adc: 'pcm1808'},
    rtc: {rtc: 'ds3231'},
    light: {light_sensor: 'bh1750'},
    touch: {touch: 'ft6336u'},
    encoder: {encoder_right: UNSET, encoder_left: UNSET, encoder_button: UNSET},
    encoder2: {encoder2_right: UNSET, encoder2_left: UNSET, encoder2_button: UNSET},
  };
  const ENCODER_KEYS = ['encoder_right', 'encoder_left', 'encoder_button'];
  const ENCODER2_KEYS = ['encoder2_right', 'encoder2_left', 'encoder2_button'];

  function isNone(value) {
    return value === NONE || value === '' || value === undefined || value === null;
  }

  function pinValue(value) {
    if (isNone(value)) return null;
    const number = Number(value);
    return Number.isInteger(number) ? number : null;
  }

  /* A field's value as the page shows it: the file's key, or for a virtual row
     what the keys add up to. */
  function valueOf(values, field) {
    return field.virtual ? field.read(values) : values[field.key];
  }

  function defaults() {
    const values = {};
    for (const field of FIELDS) {
      if (field.virtual) continue;
      values[field.key] = field.fixed !== undefined ? field.fixed : field.dflt;
    }
    return values;
  }

  function headerPins() {
    const pins = [];
    for (const side of ['left', 'right']) {
      HEADER[side].forEach((pin, index) => {
        pins.push({...pin, side, index});
      });
    }
    return pins;
  }

  function headerGpios() {
    return headerPins().filter((pin) => pin.gpio !== undefined).map((pin) => pin.gpio);
  }

  /* Why a pin cannot, or should not, take an ordinary signal. `hard` is an
     error; the rest is a note the page shows on the pin and nothing more - the
     README's own wiring puts buttons on strapping pins and the card on the
     JTAG pins, and a report that flagged the default board would teach the
     reader to ignore it. */
  function pinNote(gpio, moduleName) {
    const module = MODULES[moduleName] || MODULES.esp32s3_n16r8;
    if (module.psramOctal && OCTAL_PSRAM_PINS.includes(gpio)) return {code: 'pin_psram', hard: true};
    if (CONSOLE_PINS.includes(gpio)) return {code: 'pin_console', hard: true};
    if (gpio === USB_PINS.usb_dp || gpio === USB_PINS.usb_dm) return {code: 'pin_usb', hard: true, usbOnly: true};
    if (STRAPPING_PINS.includes(gpio)) return {code: 'pin_strapping', hard: false};
    if (JTAG_PINS.includes(gpio)) return {code: 'pin_jtag', hard: false};
    if (module.pins1v8 && module.pins1v8.includes(gpio)) return {code: 'pin_1v8', hard: false, warn: true};
    return null;
  }

  /* A pin one field cannot take although others may. The divider to an RCA
     socket holds the S/PDIF pin near ground through some hundred ohms, and
     GPIO 0 low at reset is the ROM's download mode: the radio stopped
     starting for a user who chose it. The other strapping pins read low as
     their default and boot as usual. */
  function fieldPinRefusal(key, gpio) {
    if (key === 'spdif_out' && gpio === 0) return 'spdif_on_boot_pin';
    return null;
  }

  /* A device is on the board when its enabling key is not "none" - a type for
     the chips, the defining pin for the rest. The buses, the display, the
     DAC and the buttons are always there. */
  function deviceEnabled(values, device) {
    // Off is all three lines none; one left is an encoder half wired.
    if (device === 'encoder') return ENCODER_KEYS.some((key) => !isNone(values[key]));
    if (device === 'encoder2') return ENCODER2_KEYS.some((key) => !isNone(values[key]));
    const field = FIELDS.find((item) => item.device === device && item.enables);
    if (!field) return true;
    return !isNone(values[field.key]);
  }

  /* Whether the page offers a device on this board. The touch panel comes
     glued to the 3.5-inch 480x320 glass: on the ST7796S module, where it was
     tried, and on some ILI9488 ones too (a user's, 2026-12-05). The firmware
     maps it by the display's own size and mirrors, so either works. */
  function deviceOffered(values, device) {
    const display = String(values.display);
    if (device === 'spi2') return !isQspi(display);
    if (isEs3(values)) {
      if (ES3C28P_ABSENT.includes(device)) return false;
      if (device === 'touch') return boardOf(values) === 'es3c28p';
      return !ES3C28P_EXPERT_PARTS.includes(device) || boardExpert(values);
    }
    if (boardOf(values) === 'jc3248w535' && !boardExpert(values)) {
      if (BOARD_535_I2C_PARTS.includes(device)) return false;
      // SPI3 is the card's tracks inside: a W5500 needs them freed first.
      if (device === 'eth') return false;
      // The board's one USB-C, which the expert alone gives to a drive.
      if (device === 'usb') return false;
      // The module's bus only with the module: nothing to choose without it.
      if (device === 'uart1') return deviceEnabled(values, 'bluetooth');
    }
    return device !== 'touch' || display.startsWith('st7796s_') || display.startsWith('ili9488_') ||
           isQspi(display);
  }

  /* The choices a row offers on this board: the JC3248W535's display either
     way up and its own touch chip, the DevKitC everything but those. */
  function choicesFor(values, key) {
    const field = FIELD_BY_KEY[key];
    const all = field.picks || field.options;
    const own = boardOf(values) === 'jc3248w535';
    if (isEs3(values)) {
      if (key === 'display') return all.filter((value) => value.startsWith('ili9341_'));
      if (key === 'touch') return [es3Preset(values).touch];
      if (key === 'dac_address') return all.filter((value) => value !== ES3_CODEC_ADDRESS);
      // Not the NS4168 on these boards (Ден, 2026-12-21).
      if (key === 'dac') return all.filter((value) => value !== 'ns4168');
      return all;
    }
    // The codec stays the board's: chosen elsewhere it would make the file the ES3C28P's.
    if (key === 'dac') return choicesFor535Dac(values, all.filter((value) => value !== 'es8311'), own);
    if (key === 'display') return all.filter((value) => isQspi(value) === own);
    if (key === 'touch') return all.filter((value) => (value === 'axs15231b') === own);
    return all;
  }

  // Set up over I2C, which the plain JC3248W535 does not bring out.
  function choicesFor535Dac(values, all, own) {
    if (own && !boardExpert(values)) return all.filter((value) => value !== 'ssm3582');
    return all;
  }

  /* On by its switch, or by a file that already rewired the board's own
     parts: its card taken off, a pin of theirs moved, GPIO 5 given away. */
  function boardExpert(values, wired = partSignals(values)) {
    if (isEs3(values)) {
      return Number(values.board_expert) === 1 || !deviceEnabled(values, 'sd') ||
             ES3C28P_EXPERT_PARTS.some((device) => deviceEnabled(values, device));
    }
    if (boardOf(values) !== 'jc3248w535') return false;
    return Number(values.board_expert) === 1 || boardDiffers(values).length > 0 ||
           !deviceEnabled(values, 'sd') || wired.some((signal) => signal.gpio === BATTERY_535_GPIO) ||
           BOARD_535_I2C_PARTS.some((device) => deviceEnabled(values, device)) || values.dac === 'ssm3582' ||
           deviceEnabled(values, 'usb');
  }

  /* Leaving the expert mode puts the board's own parts back as they are
     soldered; whatever was wired to their pins is the check's to report. */
  function setBoardExpert(values, on) {
    if (boardOf(values) === 'devkitc') return values;
    const next = {...values, board_expert: on ? 1 : 0};
    if (on) return next;
    if (isEs3(values)) {
      for (const key of ES3C28P_SD_KEYS) next[key] = BOARD_ES3C28P[key];
      let plain = next;
      for (const device of ES3C28P_EXPERT_PARTS) plain = setDeviceEnabled(plain, device, false);
      return plain;
    }
    for (const key of BOARD_OWN) next[key] = BOARD_535[key];
    next.dac = BOARD_535.dac;
    let plain = next;
    for (const device of [...BOARD_535_I2C_PARTS, 'usb']) plain = setDeviceEnabled(plain, device, false);
    if (deviceEnabled(plain, 'bluetooth')) Object.assign(plain, BOARD_535_BT);
    return plain;
  }

  // A row the board decides: shown, never changed.
  function lockedByBoard(values, key) {
    if (isEs3(values)) {
      // The card's lines are the slot's while the card is on; off, the expert's.
      if (ES3C28P_SD_KEYS.includes(key)) return deviceEnabled(values, 'sd');
      if (ES3_CODEC_KEYS.includes(key)) return values.dac === 'es8311';
      return ES3C28P_LOCKED.includes(key);
    }
    if (boardOf(values) !== 'jc3248w535') return false;
    if (BOARD_LOCKED.includes(key)) return true;
    /* In either mode a part of the board that is on sits on its own pins:
       the card on 10-13, the NS4168 on 42/2/41. Off, or another DAC, and
       they are free - which only the expert mode lets go of for the card. */
    if (BOARD_AMP.includes(key)) return values.dac === 'ns4168';
    if (BOARD_OWN.includes(key)) return deviceEnabled(values, 'sd');
    return key in BOARD_535_BT && !boardExpert(values);
  }

  /* What a known board wants said about a choice that the rules allow: not
     a fault in the file, so not in validate() - the firmware takes the same
     file on any board - but the page's to tell. */
  function boardNotes(values) {
    const notes = [];
    /* A drive on the JC3248W535 takes its one USB-C from the log and from
       Improv, and gets no 5 V there: VBUS feeds the board through D1 and is
       not fed from it (schematic, 2026-12-09). */
    if (boardOf(values) === 'jc3248w535' && deviceEnabled(values, 'usb')) notes.push({code: 'usb_535'});
    if (isEs3(values) && deviceEnabled(values, 'usb')) notes.push({code: 'usb_es3c28p'});
    // The card's lines are on no socket: a part on them is wires soldered to the slot.
    if (isEs3(values) &&
        signals(values).some((signal) => signal.device !== 'sd' && signal.device !== 'spi3' &&
                                         BOARD_ES3C28P_EXPERT.includes(signal.gpio))) {
      notes.push({code: 'slot_es3c28p'});
    }
    return notes;
  }

  // A known board's standard connectors, or null for a DevKitC.
  function connectorsOf(values) {
    const board = boardOf(values);
    return board === 'jc3248w535' ? CONNECTORS_535 : isEs3(values) ? CONNECTORS_ES3C28P : null;
  }

  /* The pins a known board can wire: its free connector pins, and in the
     expert mode those of its own parts as well. null on a DevKitC - all of
     its header. */
  function pinsFor(values) {
    if (boardOf(values) === 'devkitc') return null;
    if (isEs3(values)) {
      return boardExpert(values) ? [...BOARD_ES3C28P_FREE, ...BOARD_ES3C28P_EXPERT] : [...BOARD_ES3C28P_FREE];
    }
    return boardExpert(values) ? [...BOARD_535_FREE, ...BOARD_535_EXPERT] : [...BOARD_535_FREE];
  }

  /* The rows where a file for a known board says otherwise than the board:
     for a part that is still on it, a pin moved; the board's own fixed rows
     can only differ in a file written by hand. */
  function boardDiffers(values) {
    if (isEs3(values)) {
      const preset = es3Preset(values);
      return ES3C28P_LOCKED.filter((key) => {
        if (ES3C28P_SD_KEYS.includes(key) && !deviceEnabled(values, 'sd')) return false;
        if (ES3_CODEC_KEYS.includes(key) && values.dac !== 'es8311') return false;
        return String(values[key]) !== String(preset[key]);
      });
    }
    if (boardOf(values) !== 'jc3248w535') return [];
    return [...BOARD_LOCKED, ...BOARD_OWN, ...Object.keys(BOARD_535_BT)].filter((key) => {
      const field = FIELD_BY_KEY[key];
      if (field.virtual) return false;
      if (key in BOARD_535_BT) return deviceEnabled(values, 'bluetooth') && String(values[key]) !== String(BOARD_535_BT[key]);
      if (BOARD_AMP.includes(key) && values.dac !== 'ns4168') return false;
      if (key.startsWith('sd_') || key.startsWith('spi3_')) {
        if (!deviceEnabled(values, 'sd')) return false;
      }
      if (field.when && !field.when(values)) return false;
      return String(values[key]) !== String(BOARD_535[key]);
    });
  }

  /* A board chosen whole: the DevKitC goes back to the README board, the
     JC3248W535 comes as it is made, keeping which way up and the name. */
  function chooseBoard(values, board) {
    const next = defaults();
    next.board_name = values.board_name;
    if (board === 'es3c28p' || board === 'es3n28p') {
      Object.assign(next, board === 'es3n28p' ? BOARD_ES3N28P : BOARD_ES3C28P);
      if (String(values.display).startsWith('ili9341_')) next.display = values.display;
      return next;
    }
    if (board !== 'jc3248w535') return next;
    Object.assign(next, BOARD_535);
    if (isQspi(values.display)) next.display = values.display;
    return next;
  }

  /* Whether the page shows a device's switch. The encoder's only next to a
     touch panel - without one the board would have nothing to drive it -
     and while it is off, so a board left with neither can get it back. */
  function deviceSwitchable(values, device) {
    // The JC3248W535's touch half is the glass's; there is no board without it.
    if (device === 'touch') return boardOf(values) === 'devkitc';
    // The ES3C28P's card is soldered; only the expert takes it off.
    if (device === 'sd' && isEs3(values)) return boardExpert(values);
    /* So is its amplifier, on a pin no one can choose: off, it could not
       come back. A file that has it off still gets the switch, to put it back.
       With a DAC of one's own the switch is that DAC's amplifier's. */
    if (device === 'amp' && isEs3(values) && values.dac === 'es8311') return !deviceEnabled(values, 'amp');
    // The JC3248W535's card is soldered; only the expert takes it off.
    if (device === 'sd' && boardOf(values) === 'jc3248w535') return boardExpert(values);
    return device !== 'encoder' || deviceEnabled(values, 'touch') || !deviceEnabled(values, 'encoder');
  }

  function setDeviceEnabled(values, device, enabled) {
    const next = {...values};
    const field = FIELDS.find((item) => item.device === device && item.enables);
    if (!field) return next;
    if (!enabled) {
      next[field.key] = NONE;
      if (device === 'encoder') for (const key of ENCODER_KEYS) next[key] = NONE;
      if (device === 'encoder2') for (const key of ENCODER2_KEYS) next[key] = NONE;
      /* The tuner's sound goes with it: a data line into the S3 for a tuner
         that is not there is a wire the file would still claim. */
      /* The ADC is the tuner's now - the page offers it only with an M - so
         it goes with it, and so does what it had of the I2S lines. */
      if (device === 'fm') {
        next.fm_i2s = NONE;
        next.adc = NONE;
        next.i2s0_din = NONE;
        next.i2s0_mclk = NONE;
      }
      /* The clock goes with the ADC, and the data line too unless the tuner's
         own I2S output still uses it. */
      if (device === 'adc') {
        next.i2s0_mclk = NONE;
        if (isNone(next.fm_i2s) || !deviceEnabled(next, 'fm')) next.i2s0_din = NONE;
      }
      return next;
    }
    for (const [key, value] of Object.entries(ENABLE_VALUES[device] || {})) next[key] = value;
    /* The module's own place on P3/P4: held in the plain mode, offered first
       in the expert one, where a line already chosen stays where it is. */
    if (device === 'bluetooth' && boardOf(values) === 'jc3248w535') {
      const expert = boardExpert(values);
      for (const [key, gpio] of Object.entries(BOARD_535_BT)) if (!expert || isNone(next[key])) next[key] = gpio;
    }
    // The ES3C28P's card comes back to its slot.
    if (device === 'sd' && isEs3(values)) {
      for (const key of ES3C28P_SD_KEYS) next[key] = BOARD_ES3C28P[key];
    }
    // The ES3C28P's amplifier comes back to its own pin and level.
    if (device === 'amp' && isEs3(values) && values.dac === 'es8311') {
      next.amp_enable = BOARD_ES3C28P.amp_enable;
      next.amp_on_level = BOARD_ES3C28P.amp_on_level;
    }
    // The card of a known board comes back to its own pins.
    if (device === 'sd' && boardOf(values) === 'jc3248w535') {
      for (const key of ['sd_cs', 'spi3_sclk', 'spi3_mosi', 'spi3_miso']) next[key] = BOARD_535[key];
    }
    return next;
  }

  /* One value changed by hand, and what follows from it: the tuner's sound
     going back to the analogue output takes its data line away. */
  function changeValue(values, key, value) {
    const field = FIELD_BY_KEY[key];
    if (field && field.virtual) return field.write(values, value);
    if (lockedByBoard(values, key)) return values;
    if (key === 'display' && !choicesFor(values, 'display').includes(String(value))) return values;
    const next = {...values, [key]: value};
    // Going with its card: nothing on the page could switch it off afterwards.
    /* The JC3248W535 comes with its one-channel amplifier, and goes with it. */
    if (key === 'display' && !deviceOffered(next, 'touch')) return setDeviceEnabled(next, 'touch', false);
    /* The mute line is the PCM5102's; another DAC has no such pin to drive, so
       a wire left from it goes with the chip. */
    if (key === 'dac' && value !== 'pcm5102') next.dac_mute = NONE;
    // One channel of the two is all this amplifier plays.
    if (key === 'dac' && value === 'ns4168') next.dac_mono = 1;
    /* On the JC3248W535 the NS4168 is its own, on its own pins; another DAC
       leaves those to it and is wired to free ones. */
    /* On the ES3C28P the codec, its clock and the speaker's amplifier are the
       board's; another DAC is wired to the free pins, and the codec's coming
       back puts them all back where they are soldered. */
    if (key === 'dac' && isEs3(values)) {
      if (value === 'es8311') {
        for (const codec of ES3_CODEC_KEYS) next[codec] = es3Preset(values)[codec];
      } else if (values.dac === 'es8311') {
        for (const line of ES3_CODEC_I2S) next[line] = NONE;
        next.amp_enable = NONE;
        next.amp_on_level = FIELD_BY_KEY.amp_on_level.dflt;
        next.dac_address = FIELD_BY_KEY.dac_address.dflt;
        next.dac_mono = 0;
      }
    }
    if (key === 'dac' && boardOf(values) === 'jc3248w535') {
      if (value === 'ns4168') {
        for (const amp of BOARD_AMP) next[amp] = BOARD_535[amp];
      } else if (values.dac === 'ns4168') {
        next.i2s0_bclk = NONE; next.i2s0_lrck = NONE; next.i2s0_dout = NONE; next.dac_mono = 0;
      }
    }
    if (key !== 'fm_i2s') return next;
    if (isNone(value)) {
      if (!deviceEnabled(next, 'adc')) next.i2s0_din = NONE;
    }
    return next;
  }

  /* The bus a device sits on, as the bus's field prefix: tft_spi=2 -> spi2. */
  function busOf(values, device, busKind) {
    const field = FIELDS.find((item) => item.device === device && item.bus === busKind);
    if (!field) return null;
    // A bus row the device does not have in this form - the PCM5102's I2C.
    if (field.when && !field.when(values)) return null;
    const value = values[field.key];
    if (isNone(value)) return null;
    return busKind + value;
  }

  /* A bus is in use while a device that is on the board names it. A bus
     nobody is on - the module's UART with the module switched off, the
     card's SPI3 without the card - holds no pins: its numbers stay in the
     file for the day the device comes back, but on the picture and in the
     conflict check they are free. */
  function busUsed(values, bus) {
    // The JC3248W535's glass is on QSPI tracks of its own; SPI2 is nobody's there.
    if (bus === 'spi2' && isQspi(values.display)) return false;
    return FIELDS.some((field) => field.bus && deviceEnabled(values, field.device) &&
                                  busOf(values, field.device, field.bus) === bus);
  }

  /* Every signal that owns a pin right now: the devices on the board and
     the buses they are on. */
  function signals(values) {
    const list = partSignals(values);
    /* The JC3248W535's battery divider holds GPIO 5 until the expert
       takes it off the board. */
    if (boardOf(values) === 'jc3248w535' && !boardExpert(values, list)) {
      list.push({key: 'board_battery', device: 'board', gpio: BATTERY_535_GPIO, required: false, reset: false});
    }
    return list;
  }

  // The signals of the parts in the file, without what a known board adds.
  function partSignals(values) {
    const list = [];
    const qspi = isQspi(values.display);
    if (qspi) {
      for (const [key, gpio] of Object.entries(QSPI_PINS)) {
        list.push({key, device: 'tft', gpio, required: false, reset: false});
      }
    }
    for (const field of FIELDS) {
      if (field.virtual) continue;
      if (!['pin', 'opt_pin', 'fixed'].includes(field.kind)) continue;
      if (qspi && field.device === 'spi2') continue;
      if (!deviceEnabled(values, field.device)) continue;
      if (BUSES.includes(field.device) && !busUsed(values, field.device)) continue;
      if (field.when && !field.when(values)) continue;
      const gpio = pinValue(values[field.key]);
      list.push({key: field.key, device: field.device, gpio, required: field.kind === 'pin',
                 reset: Boolean(field.resetOk) && values[field.key] === RESET});
    }
    return list;
  }

  function pinMap(values) {
    const map = {};
    for (const signal of signals(values)) {
      if (signal.gpio === null) continue;
      (map[signal.gpio] ||= []).push(signal.key);
    }
    return map;
  }

  function validate(values) {
    const errors = [];
    const warnings = [];
    const moduleName = values.module;
    const onHeader = new Set(headerGpios());

    /* Bus pins are one signal even when three devices share them, so a shared
       bus is never a conflict - and a bus pin reused as a chip select is. */
    const map = pinMap(values);
    for (const [gpio, keys] of Object.entries(map)) {
      if (keys.length > 1) errors.push({code: 'pin_conflict', gpio: Number(gpio), keys});
    }

    /* A part switched on with its pin still to choose. */
    for (const field of FIELDS) {
      if (field.enables && values[field.key] === UNSET) errors.push({code: 'pin_missing', key: field.key});
    }
    // Something has to drive the menus; the web alone cannot set up the Wi-Fi.
    if (!deviceEnabled(values, 'encoder') && !deviceEnabled(values, 'touch')) {
      errors.push({code: 'pin_missing', key: 'encoder_right'});
    }

    for (const signal of signals(values)) {
      const {key, gpio} = signal;
      if (gpio === null) {
        if (signal.required) errors.push({code: 'pin_missing', key});
        continue;
      }
      if (!onHeader.has(gpio)) {
        errors.push({code: 'pin_not_on_header', key, gpio});
        continue;
      }
      const note = pinNote(gpio, moduleName);
      if (note && note.usbOnly && FIELD_BY_KEY[key].device === 'usb') continue;
      if (note && note.hard) errors.push({code: note.code, key, gpio});
      else if (note && note.warn) warnings.push({code: note.code, key, gpio});
    }

    /* The USB pair is the chip's, not a choice. */
    for (const [key, fixed] of Object.entries(USB_PINS)) {
      const gpio = pinValue(values[key]);
      if (gpio !== null && gpio !== fixed) errors.push({code: 'usb_pin_fixed', key, gpio});
    }

    /* Every device on the board needs the pins of the bus it names. */
    for (const [device, needs] of Object.entries(BUS_NEEDS)) {
      if (!deviceEnabled(values, device)) continue;
      for (const [busKind, pins] of Object.entries(needs)) {
        const bus = busOf(values, device, busKind);
        if (bus === null) continue;  /* a bus the device may go without, such as the tuner's I2S */
        /* A bus that is not one of the choices is reported as a bad value
           below, and has no pins to ask after. */
        const busField = FIELDS.find((item) => item.device === device && item.bus === busKind);
        if (busField.options && !busField.options.includes(String(values[busField.key]))) continue;
        for (const pin of pins) {
          if (pinValue(values[`${bus}_${pin}`]) === null) {
            errors.push({code: 'bus_unwired', device, bus, pin});
          }
        }
      }
    }

    // The ES8311 has no clock of its own.
    if (values.dac === 'es8311' && busOf(values, 'dac', 'i2s') === 'i2s0' && pinValue(values.i2s0_mclk) === null) {
      errors.push({code: 'bus_unwired', device: 'dac', bus: 'i2s0', pin: 'mclk'});
    }

    /* The RDA5807 answers at 0x10 and 0x11 whatever is strapped, and would
       take the amplifier's setup for its own. */
    if (values.dac === 'ssm3582' && busOf(values, 'dac', 'i2c') === 'i2c0' &&
        deviceEnabled(values, 'fm') && busOf(values, 'fm', 'i2c') === 'i2c0' &&
        ['0x10', '0x11'].includes(values.dac_address)) {
      errors.push({code: 'dac_address_taken', key: 'dac_address', gpio: null});
    }

    /* Left to clock the bus itself the module runs it at 32 x Fs, and this
       amplifier wants 50 at least: silence. */
    if (values.dac === 'ssm3582' && deviceEnabled(values, 'bluetooth') && isNone(values.bt_din)) {
      errors.push({code: 'bt_needs_din', key: 'bt_din', gpio: null});
    }
    /* Left to itself the module plays a phone into the DAC; without one the
       phone has to come through the S3 to reach S/PDIF. */
    if (values.dac === 'none' && deviceEnabled(values, 'bluetooth') && isNone(values.bt_din)) {
      errors.push({code: 'bt_needs_din_no_dac', key: 'bt_din', gpio: null});
    }
    /* Without a DAC the sound has only S/PDIF to go out on. */
    if (values.dac === 'none' && isNone(values.spdif_out)) {
      errors.push({code: 'pin_missing', key: 'spdif_out'});
    }
    const spdifRefusal = fieldPinRefusal('spdif_out', pinValue(values.spdif_out));
    if (spdifRefusal) errors.push({code: spdifRefusal, key: 'spdif_out', gpio: 0});

    /* One input line, one source of what comes down it. */
    if (deviceEnabled(values, 'adc') && deviceEnabled(values, 'fm') && !isNone(values.fm_i2s)) {
      errors.push({code: 'adc_with_fm_i2s', key: 'adc', gpio: null});
    }

    const sleep = pinValue(values.button_sleep);
    if (sleep !== null && sleep > RTC_GPIO_MAX) warnings.push({code: 'sleep_not_rtc', key: 'button_sleep', gpio: sleep});
    const ir = pinValue(values.ir_receiver);
    if (ir !== null && ir > RTC_GPIO_MAX) warnings.push({code: 'ir_not_rtc', key: 'ir_receiver', gpio: ir});

    /* GPIO 47 and 48 sit on VDD_SPI, which deep sleep switches off: the
       peripheral switch would float all night, and no hold keeps it shut. */
    const power = pinValue(values.peripheral_power);
    if (power === 47 || power === 48) errors.push({code: 'power_on_vdd_spi', key: 'peripheral_power', gpio: power});

    /* The display's bus at 40 MHz wants SPI2's own pins; the clock and data
       cannot stray any more, the chip select still can. */
    {
      const gpio = pinValue(values.tft_cs);
      if (!isQspi(values.display) && gpio !== null && gpio !== SPI2_IOMUX.cs) warnings.push({code: 'spi_not_iomux', key: 'tft_cs', gpio});
    }

    for (const field of FIELDS) {
      if (field.virtual) continue;
      const value = values[field.key];
      if (field.kind === 'choice' && !field.options.includes(String(value))) {
        errors.push({code: 'bad_value', key: field.key, value});
      } else if (field.kind === 'bool' && !['0', '1'].includes(String(value))) {
        errors.push({code: 'bad_value', key: field.key, value});
      } else if (field.kind === 'int' && !Number.isInteger(Number(value))) {
        errors.push({code: 'bad_value', key: field.key, value});
      } else if (['pin', 'opt_pin'].includes(field.kind) && pinValue(value) === null &&
                 !isNone(value) && !(field.resetOk && value === RESET) &&
                 !(field.enables && value === UNSET)) {
        errors.push({code: 'bad_value', key: field.key, value});
      }
    }

    return {errors, warnings};
  }

  function toCsv(values) {
    const lines = ['# key,value'];
    for (const field of FIELDS) {
      if (field.virtual) continue;
      const value = values[field.key];
      lines.push(`${field.key},${isNone(value) && field.kind !== 'text' ? NONE : value}`);
    }
    return lines.join('\n') + '\n';
  }

  /* ---- board_options.h -------------------------------------------------- */

  /* The same board as the header a build from source is made from, while the
     CSV above is what the flasher writes to the board partition. Every option
     the firmware reads is here, in the repository header's order and with its
     spelling, so the file drops into the project root as it is. Options the
     firmware does not read are left out - MCLK, the card's bus (always SPI3),
     card detect, a switched VBUS - since a line that changes nothing reads
     as a setting to get right. A part that is not on the board leaves a
     comment where its block would be, not a #define. */
  const HEADER_DISPLAY = (values) => `DISPLAY_${String(values.display).toUpperCase()}`;

  function toHeader(values) {
    const pin = (key) => pinValue(values[key]);
    const gpio = (name, key) => (pin(key) === null ? [] : [`#define ${name} ${pin(key)}`]);
    const on = (key) => (isNone(values[key]) ? 0 : Number(values[key]) === 1 ? 1 : 0);
    const name = String(values.board_name || '').trim();
    const lines = [
      '#pragma once',
      '/* board_options.h - the wiring of one board, for the jRadio firmware.',
      ` * Written by the wiring editor${name ? ` for "${name}"` : ''}; module ESP32-S3-WROOM-1 ${values.module === 'esp32s3_n16r8v' ? 'N16R8V (1.8 V memory)' : 'N16R8'}.`,
      ' * Put it at the root of the project in place of the one there and build. */',
      '#include "board_parts.h"',
      '#include "board_options_guard.h"',
      '',
      '/* The display: which panel, how it stands, and its SPI2 pins. */',
      `#define DISPLAY ${HEADER_DISPLAY(values)}`,
      `#define DISPLAY_SPI_PERIPHERAL ${values.tft_spi}`,
      ...gpio('TFT_CS_GPIO', 'tft_cs'),
      ...(isQspi(values.display) ? ['#define TFT_DC_GPIO -1  /* QSPI: no D/C line */'] : gpio('TFT_DC_GPIO', 'tft_dc')),
      ...(pin('tft_reset') === null
        ? ["/* TFT_RESET_GPIO: the panel's RST is tied to the module's RST pad. */"]
        : gpio('TFT_RESET_GPIO', 'tft_reset')),
      ...gpio('TFT_MOSI_GPIO', 'spi2_mosi'),
      ...gpio('TFT_SCLK_GPIO', 'spi2_sclk'),
      ...gpio('TFT_BACKLIGHT_GPIO', 'tft_backlight'),
      '',
      '/* The encoder and the buttons. A button that is not wired has no line. */',
      ...(deviceEnabled(values, 'encoder')
        ? [...gpio('ENCODER_RIGHT_GPIO', 'encoder_right'), ...gpio('ENCODER_LEFT_GPIO', 'encoder_left'),
           ...gpio('ENCODER_BUTTON_GPIO', 'encoder_button')]
        : ['/* No encoder: the touch panel drives the menus. */',
           '#define ENCODER_RIGHT_GPIO -1', '#define ENCODER_LEFT_GPIO -1',
           '#define ENCODER_BUTTON_GPIO -1']),
      ...(deviceEnabled(values, 'encoder2')
        ? [...gpio('ENCODER2_RIGHT_GPIO', 'encoder2_right'),
           ...gpio('ENCODER2_LEFT_GPIO', 'encoder2_left'),
           ...gpio('ENCODER2_BUTTON_GPIO', 'encoder2_button')]
        : []),
      ...gpio('BUTTON_SLEEP_GPIO', 'button_sleep'),
      ...gpio('BUTTON_QUICK_MENU_GPIO', 'button_quick_menu'),
      ...gpio('BUTTON_PREV_GPIO', 'button_prev'),
      ...gpio('BUTTON_NEXT_GPIO', 'button_next'),
      `#define ENCODER_AS_BUTTONS ${on('encoder_buttons')}`,
      '',
      ...(deviceEnabled(values, 'ir')
        ? ['/* The infrared receiver, for the remote. */', ...gpio('IR_RECEIVER_GPIO', 'ir_receiver')]
        : ['/* No infrared receiver: IR_RECEIVER_GPIO would go here. */']),
      '',
      '/* The DAC on I2S0. */',
      `#define AUDIO_DAC DAC_${String(values.dac).toUpperCase()}`,
      ...gpio('I2S_DOUT_GPIO', 'i2s0_dout'),
      ...gpio('I2S_BCLK_GPIO', 'i2s0_bclk'),
      ...gpio('I2S_LRCK_GPIO', 'i2s0_lrck'),
      ...(pin('dac_mute') === null ? [] : gpio('AUDIO_DAC_MUTE_GPIO', 'dac_mute')),
      ...(pin('spdif_out') === null ? [] : gpio('AUDIO_SPDIF_GPIO', 'spdif_out')),
      ...(on('dac_mono') === 1 ? ['#define AUDIO_DAC_MONO 1'] : []),
      ...(values.dac === 'es8311'
        ? ['/* Set up over I2C0, and run off the master clock. */',
           ...gpio('I2S_MCLK_GPIO', 'i2s0_mclk'),
           `#define ES8311_I2C_ADDRESS ${values.dac_address}`,
           ...(deviceEnabled(values, 'fm') || deviceEnabled(values, 'rtc') || deviceEnabled(values, 'light')
             ? []
             : [...gpio('FM_I2C_SDA_GPIO', 'i2c0_sda'), ...gpio('FM_I2C_SCL_GPIO', 'i2c0_scl')])]
        : []),
      ...(values.dac === 'ssm3582'
        ? ['/* Set up over I2C0 - the tuner\'s two pin defines, named here when nothing else on the bus names them. */',
           `#define SSM3582_I2C_ADDRESS ${values.dac_address}`,
           `#define SSM3582_GAIN_DB ${values.dac_gain}`,
           ...(deviceEnabled(values, 'fm') || deviceEnabled(values, 'rtc') || deviceEnabled(values, 'light')
             ? []
             : [...gpio('FM_I2C_SDA_GPIO', 'i2c0_sda'), ...gpio('FM_I2C_SCL_GPIO', 'i2c0_scl')])]
        : []),
      ...(deviceEnabled(values, 'amp')
        ? ['', "/* The amplifier's MUTE / SD input, and the level that lets it play. */",
           ...gpio('AUDIO_AMP_GPIO', 'amp_enable'), `#define AUDIO_AMP_ON_LEVEL ${on('amp_on_level')}`]
        : []),
      ...(deviceEnabled(values, 'power')
        ? ['', '/* The switch feeding everything outside the module, cut in deep sleep. */',
           ...gpio('PERIPHERAL_POWER_GPIO', 'peripheral_power'),
           `#define PERIPHERAL_POWER_ON_LEVEL ${on('peripheral_power_on_level')}`]
        : []),
      '',
      ...(deviceEnabled(values, 'usb')
        ? ['/* USB Host for a flash drive: the pins are the chip\'s own. */',
           `#define USB_DM_GPIO ${USB_PINS.usb_dm}`, `#define USB_DP_GPIO ${USB_PINS.usb_dp}`]
        : ['/* No USB port: USB_DM_GPIO and USB_DP_GPIO would go here. */']),
      '',
      ...(deviceEnabled(values, 'sd')
        ? ['/* microSD over SPI3. */', ...gpio('SDC_CS_GPIO', 'sd_cs')]
        : ['/* No microSD slot: SDC_CS_GPIO would go here. */']),
      ...(deviceEnabled(values, 'eth')
        ? ['/* A W5500 for Ethernet, on the same SPI3. */',
           ...gpio('ETH_W5500_CS_GPIO', 'eth_cs'),
           ...(pin('eth_int') === null ? [] : gpio('ETH_W5500_INT_GPIO', 'eth_int')),
           ...(values.eth_rst === RESET ? ['#define ETH_W5500_RST_TO_EN 1']
             : pin('eth_rst') === null ? [] : gpio('ETH_W5500_RST_GPIO', 'eth_rst'))]
        : []),
      ...(deviceEnabled(values, 'sd') || deviceEnabled(values, 'eth')
        ? ['/* SPI3, the card\'s bus and the W5500\'s. */',
           ...gpio('SDC_SCK_GPIO', 'spi3_sclk'),
           ...gpio('SDC_MISO_GPIO', 'spi3_miso'),
           ...gpio('SDC_MOSI_GPIO', 'spi3_mosi')]
        : []),
      '',
      ...(deviceEnabled(values, 'bluetooth')
        ? ['/* The jradio-bt module: commands over UART1, sound over the same I2S. */',
           `#define BLUETOOTH BLUETOOTH_${String(values.bluetooth).toUpperCase()}`,
           ...gpio('BT_UART_TX_GPIO', 'uart1_tx'),
           ...gpio('BT_UART_RX_GPIO', 'uart1_rx'),
           ...(pin('bt_din') === null ? [] : gpio('BT_I2S_DIN_GPIO', 'bt_din'))]
        : ['/* No Bluetooth module: BLUETOOTH and the BT_UART_* lines would go here. */']),
      '',
      ...(deviceEnabled(values, 'fm')
        ? ['/* The FM tuner, controlled over I2C0. */',
           `#define FM_TUNER FM_TUNER_${String(values.fm_tuner).toUpperCase()}`,
           `#define FM_I2C_PERIPHERAL ${values.fm_i2c}`,
           ...gpio('FM_I2C_SDA_GPIO', 'i2c0_sda'),
           ...gpio('FM_I2C_SCL_GPIO', 'i2c0_scl'),
           ...(isNone(values.fm_i2s)
             ? []
             : ['/* Its sound over I2S0: the DAC\'s clocks, and a data line into the S3. */',
                `#define FM_I2S_PERIPHERAL ${values.fm_i2s}`,
                ...gpio('I2S_DIN_GPIO', 'i2s0_din')])]
        : ['/* No FM tuner: FM_TUNER and the FM_I2C_* lines would go here. */']),
      '',
      ...(deviceEnabled(values, 'adc')
        ? ['/* An ADC on I2S0\'s input - the RDA5807M\'s sound into the S3: the DAC\'s clocks, a data line and its master clock. */',
           `#define AUDIO_ADC AUDIO_ADC_${String(values.adc).toUpperCase()}`,
           ...(deviceEnabled(values, 'fm') && !isNone(values.fm_i2s) ? [] : gpio('I2S_DIN_GPIO', 'i2s0_din')),
           ...gpio('I2S_MCLK_GPIO', 'i2s0_mclk')]
        : ['/* No ADC: AUDIO_ADC and I2S_MCLK_GPIO would go here. */']),
      '',
      ...(deviceEnabled(values, 'rtc')
        ? ['/* A real-time clock on I2C0. The bus\'s pins are the tuner\'s two defines, named here when there is no tuner. */',
           `#define RTC_CHIP RTC_CHIP_${String(values.rtc).toUpperCase()}`,
           `#define RTC_I2C_PERIPHERAL ${values.rtc_i2c}`,
           ...(deviceEnabled(values, 'fm')
             ? []
             : [...gpio('FM_I2C_SDA_GPIO', 'i2c0_sda'), ...gpio('FM_I2C_SCL_GPIO', 'i2c0_scl')])]
        : ['/* No real-time clock: RTC_CHIP would go here. */']),
      '',
      ...(deviceEnabled(values, 'light')
        ? ['/* A light sensor on I2C0, for the automatic backlight. The bus\'s pins are the tuner\'s two defines, named here when nothing above named them. */',
           `#define LIGHT_SENSOR LIGHT_SENSOR_${String(values.light_sensor).toUpperCase()}`,
           `#define LIGHT_SENSOR_I2C_ADDRESS ${values.light_address}`,
           ...(deviceEnabled(values, 'fm') || deviceEnabled(values, 'rtc')
             ? []
             : [...gpio('FM_I2C_SDA_GPIO', 'i2c0_sda'), ...gpio('FM_I2C_SCL_GPIO', 'i2c0_scl')])]
        : ['/* No light sensor: LIGHT_SENSOR would go here. */']),
      '',
      ...(deviceEnabled(values, 'touch')
        ? ['/* A touch panel on I2C0. The bus\'s pins are the tuner\'s two defines, named here when nothing above named them. */',
           `#define TOUCH_CHIP TOUCH_CHIP_${String(values.touch).toUpperCase()}`,
           `#define TOUCH_I2C_PERIPHERAL ${values.touch_i2c}`,
           ...gpio('TOUCH_INT_GPIO', 'touch_int'),
           ...(deviceEnabled(values, 'fm') || deviceEnabled(values, 'rtc') || deviceEnabled(values, 'light')
             ? []
             : [...gpio('FM_I2C_SDA_GPIO', 'i2c0_sda'), ...gpio('FM_I2C_SCL_GPIO', 'i2c0_scl')])]
        : ['/* No touch panel: TOUCH_CHIP would go here. */']),
      '',
      '/* Sources that need no wiring; a built-in one also has a switch in the settings. */',
      `#define YANDEX_MUSIC ${on('yandex_music') ? 'FEATURE_ON' : 'FEATURE_OFF'}`,
      `#define DLNA ${on('dlna') ? 'FEATURE_ON' : 'FEATURE_OFF'}`,
    ];
    return lines.join('\n') + '\n';
  }

  /* The header back into a board, so a file downloaded earlier can be
     pasted in and carried on with. Only lines that begin with #define count:
     a commented-out one is a part that is not there. Names this editor does
     not know are reported, never dropped silently. */
  function parseHeader(text) {
    const defined = {};
    const unknown = [];
    for (const raw of String(text).split(/\r?\n/)) {
      const match = /^\s*#define\s+([A-Z0-9_]+)(?:\s+(\S+))?/.exec(raw);
      if (match) defined[match[1]] = match[2] === undefined ? '' : match[2];
    }
    const values = defaults();
    const named = /wiring editor for "([^"]*)"/.exec(String(text));
    if (named) values.board_name = named[1];
    const take = (name) => {
      const value = defined[name];
      delete defined[name];
      return value;
    };
    const asPin = (key, name) => {
      const value = take(name);
      if (value === undefined) values[key] = FIELD_BY_KEY[key].resetOk ? RESET : NONE;
      // -1 is how a header says "not wired" where a line must be defined.
      else if (Number.isInteger(Number(value))) values[key] = Number(value) < 0 ? NONE : Number(value);
      else unknown.push({key: name, value});
    };
    const asBool = (key, name) => {
      const value = take(name);
      if (value !== undefined) values[key] = value === '1' ? 1 : 0;
    };
    const display = take('DISPLAY');
    if (display !== undefined) {
      const id = display.replace(/^DISPLAY_/, '').toLowerCase();
      if (DISPLAYS.includes(id)) values.display = id; else unknown.push({key: 'DISPLAY', value: display});
    }
    take('DISPLAY_SPI_PERIPHERAL');  /* always 2 here */
    take('TFT_MOSI_GPIO'); take('TFT_SCLK_GPIO');  /* SPI2's own pins */
    asPin('tft_cs', 'TFT_CS_GPIO'); asPin('tft_dc', 'TFT_DC_GPIO');
    asPin('tft_reset', 'TFT_RESET_GPIO'); asPin('tft_backlight', 'TFT_BACKLIGHT_GPIO');
    asPin('encoder_right', 'ENCODER_RIGHT_GPIO'); asPin('encoder_left', 'ENCODER_LEFT_GPIO');
    asPin('encoder_button', 'ENCODER_BUTTON_GPIO');
    asPin('encoder2_right', 'ENCODER2_RIGHT_GPIO'); asPin('encoder2_left', 'ENCODER2_LEFT_GPIO');
    asPin('encoder2_button', 'ENCODER2_BUTTON_GPIO');
    asPin('button_sleep', 'BUTTON_SLEEP_GPIO'); asPin('button_quick_menu', 'BUTTON_QUICK_MENU_GPIO');
    asPin('button_prev', 'BUTTON_PREV_GPIO'); asPin('button_next', 'BUTTON_NEXT_GPIO');
    // Read past: the pull-ups are always on now, whatever an old header said.
    take('ENCODER_USE_INTERNAL_PULLUPS');
    asBool('encoder_buttons', 'ENCODER_AS_BUTTONS');
    take('BUTTONS_USE_INTERNAL_PULLUPS');
    asPin('ir_receiver', 'IR_RECEIVER_GPIO');
    const dac = take('AUDIO_DAC');
    if (dac !== undefined) {
      const id = dac.replace(/^DAC_/, '').toLowerCase();
      if (FIELD_BY_KEY.dac.options.includes(id)) values.dac = id; else unknown.push({key: 'AUDIO_DAC', value: dac});
    }
    asPin('i2s0_dout', 'I2S_DOUT_GPIO'); asPin('i2s0_bclk', 'I2S_BCLK_GPIO'); asPin('i2s0_lrck', 'I2S_LRCK_GPIO');
    const address = take('SSM3582_I2C_ADDRESS');
    if (address !== undefined) {
      const text = `0x${Number(address).toString(16)}`;
      if (FIELD_BY_KEY.dac_address.options.includes(text)) values.dac_address = text;
      else unknown.push({key: 'SSM3582_I2C_ADDRESS', value: address});
    }
    const codec = take('ES8311_I2C_ADDRESS');
    if (codec !== undefined) {
      const text = `0x${Number(codec).toString(16)}`;
      if (FIELD_BY_KEY.dac_address.options.includes(text)) values.dac_address = text;
      else unknown.push({key: 'ES8311_I2C_ADDRESS', value: codec});
    }
    const gain = take('SSM3582_GAIN_DB');
    if (gain !== undefined) {
      if (FIELD_BY_KEY.dac_gain.options.includes(gain)) values.dac_gain = gain;
      else unknown.push({key: 'SSM3582_GAIN_DB', value: gain});
    }
    /* Lines the editor no longer writes, because the firmware does not read
       them; a header from before, or the repository's own, still pastes
       without them showing as unknown. */
    take('AUDIO_DAC_HAS_MCLK');
    asPin('dac_mute', 'AUDIO_DAC_MUTE_GPIO');
    asPin('spdif_out', 'AUDIO_SPDIF_GPIO');
    asBool('dac_mono', 'AUDIO_DAC_MONO');
    asPin('amp_enable', 'AUDIO_AMP_GPIO'); asBool('amp_on_level', 'AUDIO_AMP_ON_LEVEL');
    asPin('peripheral_power', 'PERIPHERAL_POWER_GPIO'); asBool('peripheral_power_on_level', 'PERIPHERAL_POWER_ON_LEVEL');
    /* USB is on or off by its pins being named; the numbers are fixed. */
    const usb = take('USB_DP_GPIO') !== undefined;
    take('USB_DM_GPIO'); take('USB_VBUS_SWITCHED');
    if (!usb) values.usb_dp = NONE;
    const sdBus = take('SDC_SPI_PERIPHERAL');
    if (sdBus !== undefined && sdBus !== '3') unknown.push({key: 'SDC_SPI_PERIPHERAL', value: sdBus});
    asPin('sd_cs', 'SDC_CS_GPIO');
    asPin('eth_cs', 'ETH_W5500_CS_GPIO'); asPin('eth_int', 'ETH_W5500_INT_GPIO');
    /* Unlike the display's, a reset line left out is none: tied to the
       module's reset is a line of its own. */
    const ethTied = take('ETH_W5500_RST_TO_EN');
    asPin('eth_rst', 'ETH_W5500_RST_GPIO');
    if (values.eth_rst === RESET) values.eth_rst = ethTied === '1' ? RESET : NONE;
    asPin('spi3_sclk', 'SDC_SCK_GPIO'); asPin('spi3_miso', 'SDC_MISO_GPIO'); asPin('spi3_mosi', 'SDC_MOSI_GPIO');
    take('SDC_HAS_CARD_DETECT');
    const bluetooth = take('BLUETOOTH');
    if (bluetooth === undefined) values.bluetooth = NONE;
    else {
      const id = bluetooth.replace(/^BLUETOOTH_/, '').toLowerCase();
      if (FIELD_BY_KEY.bluetooth.options.includes(id)) values.bluetooth = id;
      else unknown.push({key: 'BLUETOOTH', value: bluetooth});
    }
    asPin('uart1_tx', 'BT_UART_TX_GPIO'); asPin('uart1_rx', 'BT_UART_RX_GPIO');
    asPin('bt_din', 'BT_I2S_DIN_GPIO');
    const tuner = take('FM_TUNER');
    if (tuner === undefined) values.fm_tuner = NONE;
    else {
      const id = tuner.replace(/^FM_TUNER_/, '').toLowerCase();
      if (FIELD_BY_KEY.fm_tuner.options.includes(id)) values.fm_tuner = id;
      else unknown.push({key: 'FM_TUNER', value: tuner});
    }
    const fmBus = take('FM_I2C_PERIPHERAL');
    if (fmBus !== undefined && fmBus !== '0') unknown.push({key: 'FM_I2C_PERIPHERAL', value: fmBus});
    asPin('i2c0_sda', 'FM_I2C_SDA_GPIO'); asPin('i2c0_scl', 'FM_I2C_SCL_GPIO');
    const fmI2s = take('FM_I2S_PERIPHERAL');
    if (fmI2s === undefined) values.fm_i2s = NONE;
    else if (fmI2s === '0') values.fm_i2s = '0';
    else unknown.push({key: 'FM_I2S_PERIPHERAL', value: fmI2s});
    asPin('i2s0_din', 'I2S_DIN_GPIO');
    const adc = take('AUDIO_ADC');
    if (adc === undefined) values.adc = NONE;
    else {
      const id = adc.replace(/^AUDIO_ADC_/, '').toLowerCase();
      if (FIELD_BY_KEY.adc.options.includes(id)) values.adc = id; else unknown.push({key: 'AUDIO_ADC', value: adc});
    }
    asPin('i2s0_mclk', 'I2S_MCLK_GPIO');
    const rtc = take('RTC_CHIP');
    if (rtc === undefined) values.rtc = NONE;
    else {
      const id = rtc.replace(/^RTC_CHIP_/, '').toLowerCase();
      if (FIELD_BY_KEY.rtc.options.includes(id)) values.rtc = id; else unknown.push({key: 'RTC_CHIP', value: rtc});
    }
    const rtcBus = take('RTC_I2C_PERIPHERAL');
    if (rtcBus !== undefined && rtcBus !== '0') unknown.push({key: 'RTC_I2C_PERIPHERAL', value: rtcBus});
    const light = take('LIGHT_SENSOR');
    if (light === undefined) values.light_sensor = NONE;
    else {
      const id = light.replace(/^LIGHT_SENSOR_/, '').toLowerCase();
      if (FIELD_BY_KEY.light_sensor.options.includes(id)) values.light_sensor = id;
      else unknown.push({key: 'LIGHT_SENSOR', value: light});
    }
    const lightAddress = take('LIGHT_SENSOR_I2C_ADDRESS');
    if (lightAddress !== undefined) {
      const text = lightAddress.toLowerCase();
      if (FIELD_BY_KEY.light_address.options.includes(text)) values.light_address = text;
      else unknown.push({key: 'LIGHT_SENSOR_I2C_ADDRESS', value: lightAddress});
    }
    const touch = take('TOUCH_CHIP');
    if (touch === undefined) values.touch = NONE;
    else {
      const id = touch.replace(/^TOUCH_CHIP_/, '').toLowerCase();
      if (FIELD_BY_KEY.touch.options.includes(id)) values.touch = id; else unknown.push({key: 'TOUCH_CHIP', value: touch});
    }
    const touchBus = take('TOUCH_I2C_PERIPHERAL');
    if (touchBus !== undefined && touchBus !== '0') unknown.push({key: 'TOUCH_I2C_PERIPHERAL', value: touchBus});
    asPin('touch_int', 'TOUCH_INT_GPIO');
    const asFeature = (key, name) => {
      const value = take(name);
      if (value !== undefined) values[key] = value === 'FEATURE_ON' ? 1 : 0;
    };
    asFeature('yandex_music', 'YANDEX_MUSIC'); asFeature('dlna', 'DLNA');
    for (const [key, value] of Object.entries(defined)) unknown.push({key, value});
    return {values, unknown};
  }

  /* The file back into a board. Keys the editor does not know are kept aside
     rather than dropped, so a file from a newer firmware survives a round trip
     through an older page; lines that are not "key,value" are reported. */
  function parseCsv(text) {
    const values = defaults();
    const unknown = [];
    const bad = [];
    String(text).split(/\r?\n/).forEach((raw, index) => {
      const line = raw.trim();
      if (line === '' || line.startsWith('#')) return;
      const comma = line.indexOf(',');
      if (comma < 0) { bad.push({line: index + 1, text: line}); return; }
      const key = line.slice(0, comma).trim();
      const value = line.slice(comma + 1).trim();
      const field = FIELD_BY_KEY[key];
      if (!field) { unknown.push({key, value}); return; }
      if (field.fixed !== undefined || field.locked) return;
      if (['pin', 'opt_pin', 'fixed'].includes(field.kind)) {
        if (isNone(value)) values[key] = NONE;
        else if (field.resetOk && value === RESET) values[key] = RESET;
        else if (field.enables && value === UNSET) values[key] = UNSET;
        else if (Number.isInteger(Number(value))) values[key] = Number(value);
        else bad.push({line: index + 1, text: line});
      } else if (field.kind === 'int' || field.kind === 'bool') {
        if (Number.isInteger(Number(value))) values[key] = Number(value);
        else bad.push({line: index + 1, text: line});
      } else {
        values[key] = value;
      }
    });
    return {values, unknown, bad};
  }

  return {
    NONE, RESET, UNSET, FORMAT, FIELDS, FIELD_BY_KEY, DEVICES, BUSES, HEADER, MODULES, DISPLAYS,
    RTC_GPIO_MAX, USB_PINS, BOARDS, BOARD_535, BOARD_ES3C28P, BOARD_ES3N28P,
    boardOf, choicesFor, lockedByBoard, boardDiffers, chooseBoard, boardExpert, setBoardExpert, pinsFor, boardNotes, connectorsOf,
    defaults, headerPins, headerGpios, pinNote, fieldPinRefusal, deviceEnabled, deviceOffered, deviceSwitchable, setDeviceEnabled, changeValue, valueOf,
    busOf, busUsed, signals, pinMap, validate, toCsv, parseCsv, toHeader, parseHeader, isNone, pinValue,
  };
});
