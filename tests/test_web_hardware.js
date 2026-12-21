'use strict';

/* The wiring editor. The rules live in hardware_core.js with no DOM in them,
   so most of this file tests the model straight through require(); the page
   itself runs once under a fake DOM to prove the clicks reach the model and
   the model reaches the screen. */

const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');

/* The editor lives on the flasher site, not on the device; only the
   dictionary is the device's. */
const FLASHER = path.join(__dirname, '..', 'flasher');
const WWW = path.join(__dirname, '..', 'data', 'www');
const hw = require(path.join(FLASHER, 'hardware_core.js'));

/* ---- the model --------------------------------------------------------- */

/* The same cases tests/test_board_config.c runs against the firmware's
   reader: one board, one answer, whichever of the two reads it. */
function normalisedIssue(issue) {
  if (issue.code === 'pin_conflict') return `pin_conflict ${issue.gpio}`;
  if (issue.code === 'bus_unwired') return `bus_unwired ${issue.device} ${issue.bus}_${issue.pin}`;
  if (issue.code === 'bad_value' || issue.code === 'pin_missing' || issue.code === 'adc_with_fm_i2s' ||
      issue.code === 'dac_address_taken' || issue.code === 'bt_needs_din' ||
      issue.code === 'bt_needs_din_no_dac') return `${issue.code} ${issue.key}`;
  return `${issue.code} ${issue.key} ${issue.gpio}`;
}

function test_the_cases_shared_with_the_firmware() {
  const fixture = JSON.parse(fs.readFileSync(path.join(__dirname, 'fixtures', 'board_cases.json'), 'utf8'));
  // The base is the README board, written the way this model writes it.
  assert.strictEqual(fixture.base, hw.toCsv(hw.defaults()));
  for (const item of fixture.cases) {
    const parsed = hw.parseCsv(fixture.base + item.csv);
    const report = hw.validate(parsed.values);
    assert.deepStrictEqual(report.errors.map(normalisedIssue).sort(), item.errors, item.name);
    assert.deepStrictEqual(report.warnings.map(normalisedIssue).sort(), item.warnings, item.name);
    assert.strictEqual(parsed.unknown.length, item.unknown_keys, item.name);
    assert.strictEqual(parsed.bad.length, item.bad_lines, item.name);
  }
}

function test_the_readme_board_is_clean() {
  const values = hw.defaults();
  const report = hw.validate(values);
  assert.deepStrictEqual(report.errors, []);
  assert.deepStrictEqual(report.warnings, []);
  /* The README's own numbers, spot-checked: the panel on SPI2's IOMUX pins,
     the sleep button on an RTC pin, the card on SPI3. */
  assert.strictEqual(values.tft_cs, 10);
  assert.strictEqual(values.spi2_sclk, 12);
  assert.strictEqual(values.button_sleep, 21);
  assert.strictEqual(values.sd_spi, '3');
  assert.strictEqual(values.bluetooth, hw.NONE);
  /* SPI2 is on the chip's own pins and nowhere else. */
  assert.strictEqual(values.spi2_sclk, 12);
  assert.strictEqual(values.spi2_mosi, 11);
  assert.strictEqual(values.spi2_miso, undefined);
}

function test_the_file_round_trips() {
  const values = hw.defaults();
  const text = hw.toCsv(values);
  assert.ok(text.startsWith('# key,value\nboard_format,1\n'));
  const parsed = hw.parseCsv(text);
  assert.deepStrictEqual(parsed.values, values);
  assert.deepStrictEqual(parsed.unknown, []);
  assert.deepStrictEqual(parsed.bad, []);
  /* Every key is written, in the schema's order, once. */
  const keys = text.trim().split('\n').slice(1).map((line) => line.split(',')[0]);
  assert.deepStrictEqual(keys, hw.FIELDS.filter((field) => !field.virtual).map((field) => field.key));
}

function test_the_header_round_trips_and_names_every_option() {
  const values = {...hw.defaults(), board_name: 'bench', dlna: 0, tft_reset: 8};
  const header = hw.toHeader(values);
  /* Every #define the firmware reads is here. */
  for (const name of ['DISPLAY', 'DISPLAY_SPI_PERIPHERAL', 'TFT_CS_GPIO', 'TFT_DC_GPIO', 'TFT_MOSI_GPIO',
                      'TFT_SCLK_GPIO', 'TFT_BACKLIGHT_GPIO', 'ENCODER_RIGHT_GPIO', 'ENCODER_LEFT_GPIO',
                      'ENCODER_BUTTON_GPIO', 'BUTTON_SLEEP_GPIO', 'BUTTON_QUICK_MENU_GPIO', 'BUTTON_PREV_GPIO',
                      'BUTTON_NEXT_GPIO', 'ENCODER_AS_BUTTONS',
                      'AUDIO_DAC', 'I2S_DOUT_GPIO', 'I2S_BCLK_GPIO', 'I2S_LRCK_GPIO',
                      'USB_DM_GPIO', 'USB_DP_GPIO', 'SDC_CS_GPIO',
                      'SDC_SCK_GPIO', 'SDC_MISO_GPIO', 'SDC_MOSI_GPIO', 'YANDEX_MUSIC',
                      'DLNA', 'TFT_RESET_GPIO']) {
    assert.ok(new RegExp(`^#define ${name} `, 'm').test(header), name);
  }
  /* And none the firmware does not: they read as settings to get right. */
  for (const name of ['AUDIO_DAC_HAS_MCLK', 'USB_VBUS_SWITCHED', 'SDC_SPI_PERIPHERAL', 'SDC_HAS_CARD_DETECT',
                      'ENCODER_USE_INTERNAL_PULLUPS', 'BUTTONS_USE_INTERNAL_PULLUPS']) {
    assert.ok(!new RegExp(`#define ${name}\\b`).test(header), name);
  }
  /* A header written before, with them in, still pastes clean. */
  const old = `${header}#define AUDIO_DAC_HAS_MCLK 0\n#define USB_VBUS_SWITCHED 0\n` +
              '#define SDC_SPI_PERIPHERAL 3\n#define SDC_HAS_CARD_DETECT 0\n';
  assert.deepStrictEqual(hw.parseHeader(old).unknown, []);
  assert.ok(header.includes('#define DLNA FEATURE_OFF'));
  const back = hw.parseHeader(header);
  assert.deepStrictEqual(back.values, values);
  assert.deepStrictEqual(back.unknown, []);
  /* The module's RST pad is no #define; it reads back as itself. */
  const tied = hw.toHeader(hw.defaults());
  assert.ok(!/^#define TFT_RESET_GPIO/m.test(tied));
  assert.strictEqual(hw.parseHeader(tied).values.tft_reset, hw.RESET);
  /* A part switched on writes its block; off, a comment in its place. */
  const bt = {...hw.setDeviceEnabled(hw.defaults(), 'bluetooth', true), uart1_tx: 13, uart1_rx: 14};
  assert.ok(hw.toHeader(bt).includes('#define BT_UART_TX_GPIO 13'));
  assert.strictEqual(hw.parseHeader(hw.toHeader(bt)).values.bluetooth, 'jradio_bt');
  /* The W5500 on the card's bus: its own lines, and the bus's pins written
     for it even with the card taken off. */
  const eth = {...hw.setDeviceEnabled(hw.defaults(), 'eth', true), eth_cs: 38, eth_int: 4};
  assert.deepStrictEqual(hw.validate(eth).errors, []);
  const ethHeader = hw.toHeader(eth);
  for (const line of ['#define ETH_W5500_CS_GPIO 38', '#define ETH_W5500_INT_GPIO 4', '#define SDC_SCK_GPIO 41']) {
    assert.ok(ethHeader.includes(line), line);
  }
  assert.ok(!ethHeader.includes('ETH_W5500_RST_GPIO'));
  assert.deepStrictEqual(hw.parseHeader(ethHeader).values, eth);
  const ethAlone = hw.setDeviceEnabled(eth, 'sd', false);
  const ethAloneHeader = hw.toHeader(ethAlone);
  assert.ok(ethAloneHeader.includes('#define SDC_MISO_GPIO 40') && !ethAloneHeader.includes('SDC_CS_GPIO 1'));
  assert.deepStrictEqual(hw.parseHeader(ethAloneHeader).values, ethAlone);
  assert.ok(!/ETH_W5500/.test(hw.toHeader(hw.defaults())));
  // Its reset on the module's: a line of its own, and none when it is left out.
  const ethTied = {...eth, eth_rst: hw.RESET};
  assert.deepStrictEqual(hw.validate(ethTied).errors, []);
  assert.ok(hw.toHeader(ethTied).includes('#define ETH_W5500_RST_TO_EN 1'));
  assert.strictEqual(hw.parseHeader(hw.toHeader(ethTied)).values.eth_rst, hw.RESET);
  assert.strictEqual(hw.parseHeader(hw.toHeader(eth)).values.eth_rst, hw.NONE);
  assert.strictEqual(hw.parseCsv(hw.toCsv(ethTied)).values.eth_rst, hw.RESET);
  /* The tuner: the block board_options.h has always carried, commented out. */
  const fm = {...hw.setDeviceEnabled(hw.defaults(), 'fm', true), i2c0_sda: 8, i2c0_scl: 3};
  const fmHeader = hw.toHeader(fm);
  for (const line of ['#define FM_TUNER FM_TUNER_RDA5807', '#define FM_I2C_PERIPHERAL 0',
                      '#define FM_I2C_SDA_GPIO 8', '#define FM_I2C_SCL_GPIO 3']) {
    assert.ok(fmHeader.includes(line), line);
  }
  assert.deepStrictEqual(hw.parseHeader(fmHeader).values, fm);
  assert.deepStrictEqual(hw.parseHeader(fmHeader).unknown, []);
  assert.ok(!/#define FM_/.test(hw.toHeader(hw.defaults())));
  assert.ok(!/FM_I2S_PERIPHERAL|I2S_DIN_GPIO/.test(fmHeader));
  /* And its sound over I2S, the data line on 39. */
  const fmI2s = {...fm, fm_i2s: '0', i2s0_din: 39};
  const fmI2sHeader = hw.toHeader(fmI2s);
  assert.ok(fmI2sHeader.includes('#define FM_I2S_PERIPHERAL 0'));
  assert.ok(fmI2sHeader.includes('#define I2S_DIN_GPIO 39'));
  assert.deepStrictEqual(hw.parseHeader(fmI2sHeader).values, fmI2s);
  assert.deepStrictEqual(hw.validate(fmI2s).errors, []);
  /* The clock alone names I2C0's pins itself - the tuner's two defines. */
  const rtc = {...hw.setDeviceEnabled(hw.defaults(), 'rtc', true), i2c0_sda: 8, i2c0_scl: 3};
  assert.strictEqual(rtc.rtc, 'ds3231');
  const rtcHeader = hw.toHeader(rtc);
  for (const line of ['#define RTC_CHIP RTC_CHIP_DS3231', '#define RTC_I2C_PERIPHERAL 0',
                      '#define FM_I2C_SDA_GPIO 8', '#define FM_I2C_SCL_GPIO 3']) {
    assert.ok(rtcHeader.includes(line), line);
  }
  assert.ok(!/#define FM_TUNER/.test(rtcHeader));
  assert.deepStrictEqual(hw.parseHeader(rtcHeader).values, rtc);
  assert.deepStrictEqual(hw.parseHeader(rtcHeader).unknown, []);
  assert.deepStrictEqual(hw.validate(rtc).errors, []);
  assert.ok(!/#define RTC_CHIP/.test(hw.toHeader(hw.defaults())));
  /* Beside the tuner the pins are written once, in the tuner's block. */
  const both = {...fm, rtc: 'ds1307'};
  const bothHeader = hw.toHeader(both);
  assert.strictEqual(bothHeader.split('#define FM_I2C_SDA_GPIO').length - 1, 1);
  assert.ok(bothHeader.includes('#define RTC_CHIP RTC_CHIP_DS1307'));
  assert.deepStrictEqual(hw.parseHeader(bothHeader).values, both);
  assert.deepStrictEqual(hw.validate(both).errors, []);
  /* Switched off, the clock leaves the bus to whoever else is on it. */
  assert.strictEqual(hw.busUsed(hw.setDeviceEnabled(rtc, 'rtc', false), 'i2c0'), false);

  // A touch panel alone names the bus's pins, and its interrupt line round-trips.
  const touch = {...hw.setDeviceEnabled(hw.defaults(), 'touch', true), i2c0_sda: 8, i2c0_scl: 3, touch_int: 38};
  assert.strictEqual(touch.touch, 'ft6336u');
  assert.deepStrictEqual(hw.parseHeader(hw.toHeader(touch)).values, touch);
  assert.deepStrictEqual(hw.parseHeader(hw.toHeader(touch)).unknown, []);
  assert.deepStrictEqual(hw.validate(touch).errors, []);
  assert.strictEqual(hw.busUsed(hw.setDeviceEnabled(touch, 'touch', false), 'i2c0'), false);
  /* With the panel the encoder can go: its switch shows, off is all three
     lines none, and the header carries that as -1 and back. */
  assert.ok(!hw.deviceSwitchable(hw.defaults(), 'encoder'));
  assert.ok(hw.deviceSwitchable(touch, 'encoder'));
  const knobless = hw.setDeviceEnabled(touch, 'encoder', false);
  assert.deepStrictEqual([knobless.encoder_right, knobless.encoder_left, knobless.encoder_button],
                         [hw.NONE, hw.NONE, hw.NONE]);
  assert.ok(!hw.deviceEnabled(knobless, 'encoder'));
  assert.deepStrictEqual(hw.validate(knobless).errors, []);
  assert.match(hw.toHeader(knobless), /#define ENCODER_RIGHT_GPIO -1/);
  assert.deepStrictEqual(hw.parseHeader(hw.toHeader(knobless)).values, knobless);
  // Without the panel nothing drives the menus; the switch stays to bring it back.
  const lost = hw.setDeviceEnabled(knobless, 'touch', false);
  assert.ok(hw.deviceSwitchable(lost, 'encoder'));
  assert.deepStrictEqual(hw.validate(lost).errors.map((e) => `${e.code} ${e.key}`),
                         ['pin_missing encoder_right']);
  const knobAgain = hw.setDeviceEnabled(knobless, 'encoder', true);
  assert.ok(hw.deviceEnabled(knobAgain, 'encoder'));
  assert.ok(hw.validate(knobAgain).errors.some((e) => e.code === 'pin_missing' && e.key === 'encoder_left'));
  // Offered on the ST7796S only, and leaving that display takes it off the board.
  assert.ok(hw.deviceOffered(hw.defaults(), 'touch'));
  assert.ok(hw.deviceOffered({...hw.defaults(), display: 'st7796s_320_480'}, 'touch'));
  assert.ok(hw.deviceOffered({...hw.defaults(), display: 'ili9488_480_320'}, 'touch'));
  assert.ok(hw.deviceOffered({...hw.defaults(), display: 'ili9488_320_480'}, 'touch'));
  assert.ok(!hw.deviceOffered({...hw.defaults(), display: 'ili9341_320_240'}, 'touch'));
  assert.ok(hw.deviceOffered({...hw.defaults(), display: 'ili9488_480_320'}, 'rtc'));
  assert.strictEqual(hw.changeValue(touch, 'display', 'st7796s_320_480').touch, 'ft6336u');
  assert.strictEqual(hw.changeValue(touch, 'display', 'ili9341_320_240').touch, hw.NONE);
  // The card sits under the display's, not with the rest of I2C0's.
  assert.ok(hw.DEVICES.indexOf('touch') === hw.DEVICES.indexOf('spi2') + 1);
  assert.strictEqual(hw.busUsed(hw.setDeviceEnabled(both, 'rtc', false), 'i2c0'), true);
}

function test_a_partial_file_means_the_defaults_for_the_rest() {
  const parsed = hw.parseCsv('bluetooth,jradio_bt\nuart1_tx,13\nuart1_rx,14\n');
  assert.strictEqual(parsed.values.bluetooth, 'jradio_bt');
  assert.strictEqual(parsed.values.uart1_tx, 13);
  assert.strictEqual(parsed.values.tft_cs, 10);
  assert.deepStrictEqual(hw.validate(parsed.values).errors, []);
}

function test_unknown_keys_and_bad_lines_are_reported_not_dropped_silently() {
  const parsed = hw.parseCsv('# comment\n\nfuture_key,7\nencoder_left,seven\nno comma here\n');
  assert.deepStrictEqual(parsed.unknown, [{key: 'future_key', value: '7'}]);
  assert.strictEqual(parsed.bad.length, 2);
  assert.strictEqual(parsed.bad[0].line, 4);
  assert.strictEqual(parsed.bad[1].line, 5);
  /* The bad line left the default alone. */
  assert.strictEqual(parsed.values.encoder_left, 7);
  /* The format line is the editor's, never the file's. */
  assert.strictEqual(hw.parseCsv('board_format,9\n').values.board_format, hw.FORMAT);
}

function test_two_signals_on_one_pin_is_a_conflict_but_a_shared_bus_is_not() {
  const values = {...hw.defaults(), tft_dc: 5};
  const report = hw.validate(values);
  assert.deepStrictEqual(report.errors, [{code: 'pin_conflict', gpio: 5, keys: ['tft_dc', 'encoder_right']}]);

  /* The DAC and the Bluetooth module on the same I2S pins: one bus, no
     conflict. */
  const shared = {...hw.setDeviceEnabled(hw.defaults(), 'bluetooth', true), uart1_tx: 13, uart1_rx: 14};
  assert.deepStrictEqual(hw.validate(shared).errors, []);
  assert.deepStrictEqual(hw.pinMap(shared)[18], ['i2s0_bclk']);
  /* The card cannot share the display's SPI2 - the firmware brings that
     bus up without MISO - so 13 stays free and a file asking for it is a
     bad value. */
  assert.strictEqual(hw.pinMap(hw.defaults())[13], undefined);
  assert.ok(hw.validate({...hw.defaults(), sd_spi: '2'}).errors.some((problem) => problem.code === 'bad_value'));
  assert.deepStrictEqual(hw.parseHeader('#define SDC_SPI_PERIPHERAL 2\n').unknown,
                         [{key: 'SDC_SPI_PERIPHERAL', value: '2'}]);
  /* And SPI2's pins are not the file's to move. */
  assert.strictEqual(hw.parseCsv('spi2_sclk,4\n').values.spi2_sclk, 12);
}

function test_the_pins_the_chip_keeps_for_itself() {
  const base = hw.defaults();
  assert.deepStrictEqual(hw.validate({...base, encoder_left: 43}).errors,
                         [{code: 'pin_console', key: 'encoder_left', gpio: 43}]);
  assert.deepStrictEqual(hw.validate({...base, encoder_left: 36}).errors,
                         [{code: 'pin_psram', key: 'encoder_left', gpio: 36}]);
  /* The display's RST may sit on the module's own RST pad: that value is
     the default, round-trips through the file, and no other pin takes it. */
  assert.strictEqual(base.tft_reset, hw.RESET);
  assert.ok(hw.toCsv(base).includes('tft_reset,rst\n'));
  assert.strictEqual(hw.parseCsv('tft_reset,rst\n').values.tft_reset, hw.RESET);
  assert.strictEqual(hw.parseCsv('spi3_miso,rst\n').bad.length, 1);
  assert.ok(hw.validate({...base, tft_dc: 'rst'}).errors.some((problem) => problem.code === 'bad_value'));
  assert.strictEqual(hw.signals(base).find((signal) => signal.key === 'tft_reset').reset, true);
  /* The module is a choice of two N16R8s: a file naming the 1.8 V one keeps
     it, and one naming a module the firmware is not built for is a bad value
     (the shared fixtures check the report). */
  assert.strictEqual(hw.parseCsv('module,esp32s3_n16r8v\n').values.module, 'esp32s3_n16r8v');
  assert.strictEqual(hw.pinNote(47, 'esp32s3_n16r8'), null);
  assert.strictEqual(hw.pinNote(48, 'esp32s3_n16r8v').code, 'pin_1v8');
  assert.strictEqual(hw.pinNote(48, 'esp32s3_n16r8v').hard, false);
  /* 19 and 20 are USB's, and USB's alone - but USB itself is fine there. */
  const usbErrors = hw.validate({...base, tft_dc: 20}).errors.map((problem) => problem.code);
  assert.ok(usbErrors.includes('pin_usb'));
  assert.deepStrictEqual(hw.validate(base).errors, []);
  /* And it cannot be moved: the controller is hard-wired. */
  assert.deepStrictEqual(hw.validate({...base, usb_dp: 4}).errors,
                         [{code: 'usb_pin_fixed', key: 'usb_dp', gpio: 4}]);
  /* A GPIO that is not on the header at all. */
  assert.deepStrictEqual(hw.validate({...base, tft_dc: 30}).errors,
                         [{code: 'pin_not_on_header', key: 'tft_dc', gpio: 30}]);
}

function test_a_device_needs_the_pins_of_its_bus() {
  const base = hw.defaults();
  assert.deepStrictEqual(hw.validate({...base, spi3_miso: hw.NONE}).errors,
                         [{code: 'bus_unwired', device: 'sd', bus: 'spi3', pin: 'miso'}]);
  /* Off the board, the card no longer cares what SPI3 has. */
  assert.deepStrictEqual(hw.validate({...base, spi3_miso: hw.NONE, sd_cs: hw.NONE}).errors, []);
  /* The module switched on needs its UART, and nothing picks it for the
     user: until both pins are chosen the rules hold the file back. Its sound
     rides the I2S bus the DAC already has. */
  const codes = hw.validate(hw.setDeviceEnabled(base, 'bluetooth', true)).errors
    .map((problem) => `${problem.bus}.${problem.pin}`);
  assert.deepStrictEqual(codes, ['uart1.tx', 'uart1.rx']);
  const wired = {...hw.setDeviceEnabled(base, 'bluetooth', true), uart1_tx: 13, uart1_rx: 14};
  assert.deepStrictEqual(hw.validate(wired).errors, []);
  const noClock = {...wired, i2s0_bclk: hw.NONE};
  assert.ok(hw.validate(noClock).errors.some((problem) => problem.device === 'bluetooth' && problem.pin === 'bclk'));
}

function test_switching_a_device_off_and_on() {
  let values = hw.defaults();
  assert.ok(hw.deviceEnabled(values, 'sd'));
  values = hw.setDeviceEnabled(values, 'sd', false);
  assert.ok(!hw.deviceEnabled(values, 'sd'));
  assert.strictEqual(values.sd_cs, hw.NONE);
  /* Its pins leave the map, so the picture shows them free - and so do the
     pins of SPI3, which nothing else is on; the numbers stay in the file. */
  assert.strictEqual(hw.pinMap(values)[1], undefined);
  assert.strictEqual(hw.pinMap(values)[41], undefined);
  assert.strictEqual(values.spi3_sclk, 41);
  assert.ok(!hw.busUsed(values, 'spi3'));
  /* The same for the module's UART: off by default, its pins are nobody's. */
  assert.ok(!hw.busUsed(values, 'uart1'));
  assert.deepStrictEqual(hw.validate({...values, tft_dc: 41}).errors, []);
  /* On again, it is on - and its select is to be chosen, not guessed: the
     bench board once played into a muted amplifier whose MUTE had been
     guessed onto 48. Until a pin is picked the file does not pass. */
  values = hw.setDeviceEnabled(values, 'sd', true);
  assert.ok(hw.deviceEnabled(values, 'sd'));
  assert.strictEqual(values.sd_cs, hw.UNSET);
  assert.deepStrictEqual(hw.validate(values).errors, [{code: 'pin_missing', key: 'sd_cs'}]);
  for (const device of ['ir', 'amp', 'power']) {
    const on = hw.setDeviceEnabled(hw.defaults(), device, true);
    const key = hw.FIELDS.find((field) => field.device === device && field.enables).key;
    assert.strictEqual(on[key], hw.UNSET, device);
    assert.deepStrictEqual(hw.validate(on).errors, [{code: 'pin_missing', key}], device);
  }
  // A draft keeps the state: on, pin to choose.
  assert.strictEqual(hw.parseCsv(hw.toCsv(values)).values.sd_cs, hw.UNSET);
  values = {...values, sd_cs: 1};
  /* Switching a device on never moves a bus pin that is already wired. */
  values = {...values, uart1_tx: 15, uart1_rx: 8};
  values = hw.setDeviceEnabled(values, 'bluetooth', true);
  assert.strictEqual(values.uart1_tx, 15);
  assert.strictEqual(values.bluetooth, 'jradio_bt');
  /* The parts that are always there have no switch: the display, which
     the firmware does not run without, and the DAC. The encoder has one,
     offered only beside a touch panel - see deviceSwitchable. */
  for (const device of ['tft', 'dac']) {
    assert.ok(hw.deviceEnabled(values, device));
    assert.deepStrictEqual(hw.setDeviceEnabled(values, device, false), values);
  }
}

function test_the_es3c28p_is_chosen_whole() {
  const board = hw.changeValue({...hw.defaults(), board_name: 'Desk'}, 'board_kind', 'es3c28p');
  // As it comes, told apart by its glass's pins and its touch chip: nothing to fix before flashing.
  assert.strictEqual(hw.boardOf(board), 'es3c28p');
  assert.strictEqual(board.board_name, 'Desk');
  assert.deepStrictEqual(hw.validate(board).errors, []);
  assert.deepStrictEqual(hw.boardDiffers(board), []);
  assert.deepStrictEqual(hw.parseCsv(hw.toCsv(board)).values, board);
  assert.deepStrictEqual(hw.parseHeader(hw.toHeader(board)).values, board);
  const header = hw.toHeader(board);
  for (const line of ['#define AUDIO_DAC DAC_ES8311', '#define I2S_MCLK_GPIO 4', '#define ES8311_I2C_ADDRESS 0x18',
                      '#define AUDIO_AMP_GPIO 1', '#define AUDIO_AMP_ON_LEVEL 0', '#define SDC_CS_GPIO 47']) {
    assert.ok(header.includes(line), line);
  }
  // The codec's master clock is a signal of its own, and the board's.
  assert.ok(hw.signals(board).some((signal) => signal.key === 'i2s0_mclk' && signal.gpio === 4));
  // Either way up, its own touch chip, which has no switch, nor has the card.
  assert.deepStrictEqual(hw.choicesFor(board, 'display'), ['ili9341_320_240', 'ili9341_240_320']);
  assert.deepStrictEqual(hw.choicesFor(board, 'touch'), ['ft6336u']);
  assert.ok(hw.deviceOffered(board, 'touch') && !hw.deviceSwitchable(board, 'touch'));
  assert.ok(!hw.deviceSwitchable(board, 'sd'));
  // The amplifier is soldered too: no switch, and a file without it gets it back on pin 1.
  assert.ok(!hw.deviceSwitchable(board, 'amp'));
  const quiet = {...board, amp_enable: hw.NONE};
  assert.ok(hw.deviceSwitchable(quiet, 'amp'));
  const back = hw.setDeviceEnabled(quiet, 'amp', true);
  assert.deepStrictEqual([back.amp_enable, back.amp_on_level], [1, 0]);
  assert.deepStrictEqual(hw.validate(back).errors, []);
  const standing = hw.changeValue(board, 'display', 'ili9341_240_320');
  assert.strictEqual(standing.display, 'ili9341_240_320');
  assert.strictEqual(hw.changeValue(standing, 'board_kind', 'es3c28p').display, 'ili9341_240_320');
  // Everything soldered is held; the codec's rows while the codec is the DAC.
  for (const key of ['i2s0_dout', 'i2s0_mclk', 'amp_enable', 'sd_cs', 'i2c0_sda', 'tft_dc', 'module']) {
    assert.ok(hw.lockedByBoard(board, key), key);
    assert.strictEqual(hw.changeValue(board, key, 2), board, key);
  }
  assert.ok(!hw.boardExpert(board));
  // The expansion socket's four pins are all there is to wire, and the I2C socket.
  assert.deepStrictEqual(hw.pinsFor(board), [2, 3, 14, 21]);
  for (const device of ['usb', 'eth', 'bluetooth', 'fm', 'adc']) assert.ok(!hw.deviceOffered(board, device), device);
  assert.ok(hw.deviceOffered(board, 'rtc') && hw.deviceOffered(board, 'ir'));
  const clock = hw.setDeviceEnabled(board, 'rtc', true);
  assert.deepStrictEqual(hw.validate(clock).errors, []);
  const keys = hw.changeValue(board, 'button_next', 14);
  assert.strictEqual(keys.button_next, 14);
  assert.deepStrictEqual(hw.validate(keys).errors, []);
  assert.ok(hw.connectorsOf(board).some((connector) => connector.pins.some((pin) => pin.gpio === 21)));
  /* Expert: the USB-C for a drive, a W5500 on the card's SPI, the card off
     and its slot's six lines free; the codec's I2S still holds the rest. */
  const expert = hw.changeValue(board, 'board_expert', 1);
  assert.ok(hw.boardExpert(expert));
  assert.ok(hw.deviceOffered(expert, 'usb') && hw.deviceOffered(expert, 'eth'));
  for (const device of ['bluetooth', 'fm', 'adc']) assert.ok(!hw.deviceOffered(expert, device), device);
  assert.ok(hw.lockedByBoard(expert, 'i2s0_dout') && hw.lockedByBoard(expert, 'amp_enable'));
  assert.deepStrictEqual(hw.pinsFor(expert), [2, 3, 14, 21, 38, 39, 40, 41, 47, 48]);
  const drive = hw.setDeviceEnabled(expert, 'usb', true);
  assert.deepStrictEqual(hw.validate(drive).errors, []);
  assert.deepStrictEqual(hw.boardNotes(drive), [{code: 'usb_es3c28p'}]);
  assert.ok(hw.boardExpert({...drive, board_expert: 0}));
  // A W5500 shares the card's SPI with a CS of its own.
  const wired = hw.changeValue(hw.setDeviceEnabled(expert, 'eth', true), 'eth_cs', 41);
  assert.deepStrictEqual(hw.validate(wired).errors, []);
  assert.deepStrictEqual(hw.boardNotes(wired), [{code: 'slot_es3c28p'}]);
  // The card off: its lines are the expert's, and back on it is on its slot again.
  assert.ok(hw.deviceSwitchable(expert, 'sd') && !hw.deviceSwitchable(board, 'sd'));
  const bare = hw.setDeviceEnabled(expert, 'sd', false);
  assert.ok(!hw.lockedByBoard(bare, 'spi3_sclk'));
  assert.ok(hw.boardExpert({...bare, board_expert: 0}));
  assert.deepStrictEqual(hw.validate(hw.changeValue(bare, 'button_next', 47)).errors, []);
  assert.deepStrictEqual(hw.boardDiffers(bare), []);
  assert.strictEqual(hw.setDeviceEnabled({...bare, sd_cs: hw.NONE}, 'sd', true).sd_cs, 47);
  // Leaving the expert mode puts the board back as it comes.
  const plain = hw.changeValue(hw.setDeviceEnabled(bare, 'usb', true), 'board_expert', 0);
  assert.ok(!hw.boardExpert(plain) && hw.deviceEnabled(plain, 'sd') && !hw.deviceEnabled(plain, 'usb'));
  assert.deepStrictEqual(hw.validate(plain).errors, []);
  // The codec is no choice on another board.
  assert.ok(!hw.choicesFor(hw.defaults(), 'dac').includes('es8311'));
  assert.ok(hw.choicesFor(board, 'dac').includes('es8311'));
  // Back to a DevKitC is the README board.
  assert.strictEqual(hw.boardOf(hw.changeValue(board, 'board_kind', 'devkitc')), 'devkitc');
}

function test_the_jc3248w535_is_chosen_whole() {
  const name = {...hw.defaults(), board_name: 'Kitchen'};
  const jc = hw.changeValue(name, 'board_kind', 'jc3248w535');
  // As it comes: nothing to fix before flashing, the name kept.
  assert.strictEqual(hw.boardOf(jc), 'jc3248w535');
  assert.strictEqual(jc.board_name, 'Kitchen');
  assert.strictEqual(jc.display, 'axs15231b_480_320');
  assert.strictEqual(jc.touch, 'axs15231b');
  assert.ok(!hw.deviceEnabled(jc, 'encoder'));
  assert.ok(!hw.deviceEnabled(jc, 'usb'));
  assert.deepStrictEqual(hw.validate(jc).errors, []);
  assert.deepStrictEqual(hw.boardDiffers(jc), []);
  // Read back from its display: the choice is in no file.
  assert.ok(!hw.toCsv(jc).includes('board_kind'));
  assert.deepStrictEqual(hw.parseCsv(hw.toCsv(jc)).values, jc);
  assert.deepStrictEqual(hw.parseHeader(hw.toHeader(jc)).values, jc);
  assert.ok(hw.toHeader(jc).includes('#define TFT_DC_GPIO -1'));
  assert.ok(hw.toHeader(jc).includes('#define TOUCH_CHIP TOUCH_CHIP_AXS15231B'));
  // Either way up, and only its own two displays and its own touch chip.
  assert.deepStrictEqual(hw.choicesFor(jc, 'display'), ['axs15231b_480_320', 'axs15231b_320_480']);
  assert.deepStrictEqual(hw.choicesFor(jc, 'touch'), ['axs15231b']);
  assert.ok(!hw.choicesFor(hw.defaults(), 'display').includes('axs15231b_480_320'));
  assert.deepStrictEqual(hw.choicesFor(hw.defaults(), 'touch'), ['ft6336u']);
  const standing = hw.changeValue(jc, 'display', 'axs15231b_320_480');
  assert.strictEqual(standing.display, 'axs15231b_320_480');
  assert.strictEqual(hw.changeValue(jc, 'display', 'st7796s_480_320'), jc);
  // Choosing the board again keeps which way up it stands.
  assert.strictEqual(hw.changeValue(standing, 'board_kind', 'jc3248w535').display, 'axs15231b_320_480');
  // What is soldered does not move, and the touch half has no switch.
  for (const key of ['tft_cs', 'tft_backlight', 'i2c0_sda', 'module', 'touch']) {
    assert.ok(hw.lockedByBoard(jc, key), key);
    assert.strictEqual(hw.changeValue(jc, key, 9), jc, key);
  }
  assert.ok(!hw.lockedByBoard(hw.defaults(), 'tft_cs'));
  assert.ok(!hw.deviceSwitchable(jc, 'touch'));
  assert.ok(hw.deviceSwitchable(jc, 'encoder'));
  /* Plain: the amplifier, the card and the battery divider's GPIO 5 are held,
     and only the connector pins nothing on the board uses are offered. */
  assert.strictEqual(jc.dac, 'ns4168');
  assert.strictEqual(jc.touch_int, 3);
  assert.ok(!hw.boardExpert(jc));
  assert.ok(hw.lockedByBoard(jc, 'i2s0_dout') && hw.lockedByBoard(jc, 'sd_cs'));
  /* Another DAC in the plain mode goes on free pins, the NS4168 left on its
     own; choosing the NS4168 again puts it back on them. */
  assert.ok(!hw.lockedByBoard(jc, 'dac'));
  const pcm = hw.changeValue(jc, 'dac', 'pcm5102');
  assert.ok(!hw.boardExpert(pcm));
  assert.ok(!hw.lockedByBoard(pcm, 'i2s0_dout'));
  assert.deepStrictEqual(hw.validate(pcm).errors.map((e) => e.code), ['bus_unwired', 'bus_unwired', 'bus_unwired']);
  const wired = {...pcm, i2s0_bclk: 6, i2s0_lrck: 7, i2s0_dout: 9};
  assert.deepStrictEqual(hw.validate(wired).errors, []);
  assert.ok(!hw.boardExpert(wired));
  const amp = hw.changeValue(wired, 'dac', 'ns4168');
  assert.deepStrictEqual([amp.i2s0_bclk, amp.i2s0_lrck, amp.i2s0_dout, amp.dac_mono], [42, 2, 41, 1]);
  assert.ok(!hw.deviceSwitchable(jc, 'sd'));
  assert.deepStrictEqual(hw.pinsFor(jc), [6, 7, 9, 14, 15, 16, 17, 18, 46]);
  assert.strictEqual(hw.pinsFor(hw.defaults()), null);
  assert.ok(hw.signals(jc).some((signal) => signal.key === 'board_battery' && signal.gpio === 5));
  /* The Bluetooth module's UART is P3/P4's 17/18 in the plain mode, and
     there is no choosing it - nor any UART at all without the module. */
  assert.ok(!hw.deviceOffered(jc, 'uart1'));
  const bt = hw.setDeviceEnabled(jc, 'bluetooth', true);
  assert.deepStrictEqual([bt.uart1_tx, bt.uart1_rx], [17, 18]);
  assert.ok(hw.lockedByBoard(bt, 'uart1_tx') && hw.deviceOffered(bt, 'uart1'));
  assert.ok(!hw.boardExpert(bt));
  assert.deepStrictEqual(hw.validate(bt).errors, []);
  assert.deepStrictEqual(hw.validate({...bt, button_sleep: 17}).errors.map((e) => e.code), ['pin_conflict']);
  // No I2C out on the plain board: nothing to hang off it.
  for (const device of ['fm', 'rtc', 'adc']) assert.ok(!hw.deviceOffered(jc, device), device);
  assert.ok(!hw.choicesFor(jc, 'dac').includes('ssm3582'));
  // Expert: those are the person's to rewire.
  const expert = hw.changeValue(jc, 'board_expert', 1);
  assert.ok(hw.deviceOffered(expert, 'fm') && hw.choicesFor(expert, 'dac').includes('ssm3582'));
  assert.ok(!hw.lockedByBoard(hw.setDeviceEnabled(expert, 'bluetooth', true), 'uart1_tx'));
  // The Bluetooth module comes to P3/P4 in the expert mode too, but can move.
  const expertBt = hw.setDeviceEnabled(expert, 'bluetooth', true);
  assert.strictEqual(String(expertBt.uart1_tx), '17');
  assert.strictEqual(String(expertBt.uart1_rx), '18');
  assert.ok(!hw.lockedByBoard(expertBt, 'uart1_tx'));
  const moved = hw.changeValue(expertBt, 'uart1_tx', 6);
  assert.strictEqual(String(moved.uart1_tx), '6');
  /* The board's one USB-C goes to a drive in the expert mode only, and the
     page says what that costs; the rules have nothing against it. */
  assert.ok(!hw.deviceOffered(jc, 'usb') && hw.deviceOffered(expert, 'usb'));
  const drive = hw.setDeviceEnabled(expert, 'usb', true);
  assert.deepStrictEqual(hw.validate(drive).errors, []);
  assert.deepStrictEqual(hw.boardNotes(drive), [{code: 'usb_535'}]);
  assert.deepStrictEqual(hw.boardNotes(jc), []);
  assert.deepStrictEqual(hw.boardNotes(hw.setDeviceEnabled(hw.defaults(), 'usb', true)), []);
  assert.ok(hw.boardExpert({...drive, board_expert: 0}));
  assert.ok(!hw.deviceEnabled(hw.changeValue(drive, 'board_expert', 0), 'usb'));
  // A file with a part on the I2C opens in the expert mode, and leaving it takes the part off.
  const tuned = {...hw.setDeviceEnabled(expert, 'fm', true), board_expert: 0};
  assert.ok(hw.boardExpert(tuned));
  assert.ok(!hw.deviceEnabled(hw.changeValue(tuned, 'board_expert', 0), 'fm'));
  assert.ok(hw.boardExpert(expert));
  /* Still held while they are on: the card on 10-13, the NS4168 on its
     three. Off, or another DAC, and their pins are free. */
  assert.ok(hw.lockedByBoard(expert, 'i2s0_dout') && hw.lockedByBoard(expert, 'sd_cs'));
  assert.ok(hw.lockedByBoard(expert, 'tft_cs'));
  assert.ok(hw.deviceSwitchable(expert, 'sd'));
  assert.ok(!hw.lockedByBoard(hw.setDeviceEnabled(expert, 'sd', false), 'spi3_sclk'));
  const otherDac = hw.changeValue(expert, 'dac', 'es9038q2m');
  assert.ok(!hw.lockedByBoard(otherDac, 'i2s0_dout'));
  assert.strictEqual(otherDac.i2s0_dout, hw.NONE);
  assert.strictEqual(hw.changeValue({...otherDac, i2s0_dout: 5}, 'dac', 'ns4168').i2s0_dout, 41);
  assert.ok(hw.pinsFor(expert).includes(5) && hw.pinsFor(expert).includes(10));
  assert.deepStrictEqual(hw.validate({...expert, button_sleep: 5}).errors, []);
  // A file that already rewired them opens in the expert mode.
  assert.ok(hw.boardExpert({...jc, i2s0_dout: 14}));
  assert.ok(hw.boardExpert({...jc, button_sleep: 5}));
  // Back to plain: the board's own parts as soldered.
  const plain = hw.changeValue({...expert, i2s0_dout: 14}, 'board_expert', 0);
  assert.strictEqual(plain.i2s0_dout, 41);
  assert.ok(!hw.boardExpert(plain));
  // The amplifier chosen by hand brings its mono mix.
  assert.strictEqual(hw.changeValue({...hw.defaults(), dac_mono: 0}, 'dac', 'ns4168').dac_mono, 1);
  // The card given up frees its four pins, and comes back to them.
  const cardless = hw.setDeviceEnabled(expert, 'sd', false);
  const freed = {...cardless, button_sleep: 10};
  assert.deepStrictEqual(hw.validate(freed).errors, []);
  assert.deepStrictEqual(hw.boardDiffers(freed), []);
  const back = hw.setDeviceEnabled(cardless, 'sd', true);
  assert.strictEqual(back.sd_cs, 10);
  assert.deepStrictEqual(hw.validate(back).errors, []);
  // A pin moved off the board's own is marked.
  assert.deepStrictEqual(hw.boardDiffers({...jc, i2s0_dout: 14}), ['i2s0_dout']);
  // The glass's TE and the touch INT are taken though nothing reads them.
  assert.deepStrictEqual(hw.validate({...jc, button_sleep: 38}).errors.map((e) => e.code), ['pin_conflict']);
  assert.deepStrictEqual(hw.validate({...jc, button_sleep: 3}).errors.map((e) => e.code), ['pin_conflict']);
  assert.ok(hw.toHeader(jc).includes('#define AUDIO_DAC DAC_NS4168'));
  // Back to one's own: the README board, name kept.
  const own = hw.changeValue(jc, 'board_kind', 'devkitc');
  assert.deepStrictEqual(own, {...hw.defaults(), board_name: 'Kitchen'});
}

function test_the_es3c28p_takes_a_dac_of_its_own() {
  const board = hw.changeValue(hw.defaults(), 'board_kind', 'es3c28p');
  assert.ok(!hw.lockedByBoard(board, 'dac'));
  assert.ok(!hw.choicesFor(board, 'dac').includes('ns4168'));
  // A PCM5102 on the expansion socket: the codec's lines and the board's amplifier let go.
  const own = hw.changeValue(board, 'dac', 'pcm5102');
  assert.strictEqual(hw.boardOf(own), 'es3c28p');
  for (const key of ['i2s0_bclk', 'i2s0_lrck', 'i2s0_dout', 'i2s0_mclk', 'amp_enable']) {
    assert.strictEqual(own[key], hw.NONE, key);
    assert.ok(!hw.lockedByBoard(own, key), key);
  }
  assert.ok(hw.validate(own).errors.length > 0);
  let wired = hw.changeValue(own, 'i2s0_bclk', 21);
  wired = hw.changeValue(wired, 'i2s0_lrck', 14);
  wired = hw.changeValue(wired, 'i2s0_dout', 3);
  assert.deepStrictEqual(hw.validate(wired).errors, []);
  assert.deepStrictEqual(hw.boardDiffers(wired), []);
  // The file reopens as this board, by the glass's pins.
  assert.strictEqual(hw.boardOf(hw.parseCsv(hw.toCsv(wired)).values), 'es3c28p');
  assert.strictEqual(hw.boardOf(hw.parseHeader(hw.toHeader(wired)).values), 'es3c28p');
  // Its amplifier's enable on the last free pin, as on any board.
  assert.ok(hw.deviceSwitchable(wired, 'amp'));
  const amp = hw.changeValue(hw.setDeviceEnabled(wired, 'amp', true), 'amp_enable', 2);
  assert.strictEqual(amp.amp_enable, 2);
  assert.deepStrictEqual(hw.validate(amp).errors, []);
  // An SSM3582 on the I2C socket, at any address but the codec's.
  const ssm = hw.changeValue(wired, 'dac', 'ssm3582');
  assert.ok(!hw.choicesFor(ssm, 'dac_address').includes('0x18'));
  assert.ok(hw.choicesFor(ssm, 'dac_address').includes('0x10'));
  assert.deepStrictEqual(hw.validate(ssm).errors, []);
  // The codec back: everything where it is soldered.
  const back = hw.changeValue(amp, 'dac', 'es8311');
  for (const key of ['i2s0_bclk', 'i2s0_lrck', 'i2s0_dout', 'i2s0_mclk', 'amp_enable', 'amp_on_level', 'dac_address']) {
    assert.strictEqual(String(back[key]), String(hw.BOARD_ES3C28P[key]), key);
  }
  assert.deepStrictEqual(hw.validate(back).errors, []);
  assert.deepStrictEqual(hw.boardDiffers(back), []);
}

function test_the_es3n28p_is_the_es3c28p_without_touch() {
  const board = hw.changeValue(hw.defaults(), 'board_kind', 'es3n28p');
  assert.strictEqual(hw.boardOf(board), 'es3n28p');
  assert.strictEqual(board.touch, hw.NONE);
  assert.ok(!hw.deviceOffered(board, 'touch'));
  // With no touch panel the encoder is the way to drive it, and the page asks for it.
  assert.deepStrictEqual(hw.validate(board).errors, [{code: 'pin_missing', key: 'encoder_right'}]);
  assert.deepStrictEqual(hw.boardDiffers(board), []);
  assert.strictEqual(hw.boardOf(hw.parseCsv(hw.toCsv(board)).values), 'es3n28p');
  assert.strictEqual(hw.boardOf(hw.parseHeader(hw.toHeader(board)).values), 'es3n28p');
  // The rest is the ES3C28P's: the codec, its sockets, its expert mode.
  assert.strictEqual(board.dac, 'es8311');
  assert.deepStrictEqual(hw.pinsFor(board), [2, 3, 14, 21]);
  assert.ok(hw.connectorsOf(board).some((connector) => connector.name === 'I2C'));
  assert.ok(hw.deviceOffered(hw.changeValue(board, 'board_expert', 1), 'usb'));
  // On the expansion socket, with a pin left over.
  let knob = hw.changeValue(board, 'encoder_right', 21);
  knob = hw.changeValue(knob, 'encoder_left', 14);
  knob = hw.changeValue(knob, 'encoder_button', 3);
  assert.deepStrictEqual(hw.validate(knob).errors, []);
  assert.strictEqual(hw.boardOf(knob), 'es3n28p');
}

function test_the_es9038q2m_is_another_dac_choice() {
  const field = hw.FIELDS.find((item) => item.key === 'dac');
  assert.ok(field.options.includes('es9038q2m'));
  const values = {...hw.defaults(), dac: 'es9038q2m'};
  /* Four wires on the DAC's own pins, nothing else to ask after. */
  assert.deepStrictEqual(hw.validate(values).errors, []);
  const csv = hw.toCsv(values);
  assert.ok(csv.includes('\ndac,es9038q2m\n'));
  assert.deepStrictEqual(hw.parseCsv(csv).values, values);
  const header = hw.toHeader(values);
  assert.ok(header.includes('#define AUDIO_DAC DAC_ES9038Q2M'));
  assert.strictEqual(hw.parseHeader(header).values.dac, 'es9038q2m');
  /* No mute line and no setup bus of its own: those rows are the SSM3582's
     and the PCM5102's, not this board's. */
  assert.strictEqual(hw.FIELDS.find((item) => item.key === 'dac_mute').when(values), false);
  assert.strictEqual(hw.FIELDS.find((item) => item.key === 'dac_i2c').when(values), false);
  /* The JC3248W535's one-channel amplifier comes with the board and goes
     with it; the header carries the switch both ways. */
  const jc = hw.changeValue(hw.defaults(), 'board_kind', 'jc3248w535');
  assert.strictEqual(jc.dac_mono, 1);
  assert.strictEqual(hw.changeValue(jc, 'board_kind', 'devkitc').dac_mono, 0);
  assert.ok(hw.toHeader(jc).includes('#define AUDIO_DAC_MONO 1'));
  assert.ok(!hw.toHeader(hw.defaults()).includes('AUDIO_DAC_MONO'));
  assert.strictEqual(Number(hw.parseHeader(hw.toHeader(jc)).values.dac_mono), 1);
  /* A mute wire left from the PCM5102 goes with the chip. */
  const withMute = {...hw.defaults(), dac_mute: 15};
  assert.strictEqual(hw.changeValue(withMute, 'dac', 'es9038q2m').dac_mute, hw.NONE);
  /* A binary built for the PCM5102 takes this board.csv, and the other way. */
  const headerPcm = hw.toHeader(hw.defaults());
  assert.ok(headerPcm.includes('#define AUDIO_DAC DAC_PCM5102'));
}

function test_the_warnings_that_do_not_stop_a_file() {
  const base = hw.defaults();
  assert.deepStrictEqual(hw.validate({...base, button_sleep: 38}).warnings,
                         [{code: 'sleep_not_rtc', key: 'button_sleep', gpio: 38}]);
  assert.deepStrictEqual(hw.validate({...base, tft_cs: 4}).warnings,
                         [{code: 'spi_not_iomux', key: 'tft_cs', gpio: 4}]);
  /* The display's bus is SPI2 and not a choice: a file putting it on SPI3
     is read back onto SPI2, and the IOMUX advice stays. */
  assert.strictEqual(hw.parseCsv('tft_spi,3\n').values.tft_spi, '2');
  assert.deepStrictEqual(hw.validate({...base, tft_cs: 4}).warnings,
                         [{code: 'spi_not_iomux', key: 'tft_cs', gpio: 4}]);
  /* The receiver, switched on, lands on a wake-capable pin; moved off one,
     the page says the remote will not wake the board. */
  const ir = {...hw.setDeviceEnabled(base, 'ir', true), ir_receiver: 4};
  assert.deepStrictEqual(hw.validate(ir).warnings, []);
  assert.deepStrictEqual(hw.validate({...ir, ir_receiver: 38}).warnings,
                         [{code: 'ir_not_rtc', key: 'ir_receiver', gpio: 38}]);
  /* The README's buttons sit on strapping pins and its card on the JTAG
     pins: notes on the picture, never a report. */
  assert.deepStrictEqual(hw.validate(base).warnings, []);
  assert.strictEqual(hw.pinNote(45, 'esp32s3_n16r8').code, 'pin_strapping');
  assert.strictEqual(hw.pinNote(40, 'esp32s3_n16r8').code, 'pin_jtag');
  assert.strictEqual(hw.pinNote(4, 'esp32s3_n16r8'), null);
}

function test_the_header_is_the_devkit() {
  const gpios = hw.headerGpios();
  assert.strictEqual(hw.headerPins().length, 44);
  assert.strictEqual(gpios.length, 36);
  /* Neither the flash's pins nor the PSRAM's 33/34 are on it. */
  for (const gpio of [26, 27, 28, 29, 30, 31, 32, 33, 34]) assert.ok(!gpios.includes(gpio), `GPIO ${gpio}`);
  /* Every default pin of the README board is a header pin. */
  for (const signal of hw.signals(hw.defaults())) {
    if (signal.gpio !== null) assert.ok(gpios.includes(signal.gpio), `${signal.key} on ${signal.gpio}`);
  }
}

/* ---- the page ---------------------------------------------------------- */

class ClassList {
  constructor(owner) { this.owner = owner; }
  get values() { return new Set((this.owner.attributes.class || '').split(/\s+/).filter(Boolean)); }
  set values(set) { this.owner.attributes.class = [...set].join(' '); }
  add(...names) { const set = this.values; names.forEach((name) => set.add(name)); this.values = set; }
  remove(...names) { const set = this.values; names.forEach((name) => set.delete(name)); this.values = set; }
  contains(name) { return this.values.has(name); }
  toggle(name, force) {
    const set = this.values;
    const on = force === undefined ? !set.has(name) : force;
    if (on) set.add(name); else set.delete(name);
    this.values = set;
    return on;
  }
}

class Element {
  constructor(tag) {
    this.tagName = tag.toUpperCase();
    this.children = [];
    this.parent = null;
    this.attributes = {};
    this.dataset = {};
    this.listeners = {};
    this.classList = new ClassList(this);
    this.textContent = '';
    this.value = '';
    this.checked = false;
    this.hidden = false;
    this.disabled = false;
  }
  get id() { return this.attributes.id || ''; }
  set id(value) { this.attributes.id = value; }
  get className() { return this.attributes.class || ''; }
  set className(value) { this.attributes.class = value; }
  setAttribute(name, value) { this.attributes[name] = String(value); }
  getAttribute(name) { return Object.hasOwn(this.attributes, name) ? this.attributes[name] : null; }
  append(...items) { for (const item of items) { item.parent = this; this.children.push(item); } }
  replaceChildren(...items) { this.children = []; this.append(...items); }
  remove() { if (this.parent) this.parent.children = this.parent.children.filter((child) => child !== this); }
  addEventListener(type, callback) { (this.listeners[type] ||= []).push(callback); }
  emit(type, event = {}) { for (const callback of this.listeners[type] || []) callback(event); }
  click() { this.emit('click'); }
  *walk() { for (const child of this.children) { yield child; yield* child.walk(); } }
  matches(selector) {
    if (selector.startsWith('.')) return this.classList.contains(selector.slice(1));
    if (selector.startsWith('#')) return this.id === selector.slice(1);
    if (selector.startsWith('[')) return Object.hasOwn(this.attributes, selector.slice(1, -1));
    return this.tagName === selector.toUpperCase();
  }
  querySelectorAll(selector) { return [...this.walk()].filter((node) => node.matches(selector)); }
  querySelector(selector) { return this.querySelectorAll(selector)[0] || null; }
}

function makeDocument() {
  const body = new Element('body');
  body.setAttribute('data-i18n-page', 'title.hardware');
  const ids = ['hw-parts', 'hw-svg', 'hw-hint', 'hw-hint-stack', 'hw-hint-picking', 'hw-legend', 'hw-report', 'hw-csv', 'hw-status',
               'hw-download', 'hw-copy', 'hw-import', 'hw-import-apply', 'hw-reset', 'hw-import-status',
               'hw-language', 'hw-connectors-card', 'hw-connectors'];
  for (const id of ids) {
    const element = new Element(id === 'hw-svg' ? 'svg' : 'div');
    element.id = id;
    body.append(element);
  }
  // The markup's own keys, for the two elements the language test reads.
  body.querySelector('#hw-language').setAttribute('data-i18n', 'lang.other');
  body.querySelector('#hw-language').setAttribute('data-i18n-aria', 'lang.toggle');
  body.querySelector('#hw-download').setAttribute('data-i18n', 'hw.download');
  const document = {
    body,
    documentElement: new Element('html'),
    readyState: 'complete',
    title: '',
    createElement: (tag) => new Element(tag),
    createElementNS: (namespace, tag) => new Element(tag),
    getElementById: (id) => body.querySelector(`#${id}`),
    querySelectorAll: (selector) => body.querySelectorAll(selector),
    addEventListener: () => {},
  };
  return document;
}

function loadPage(browserLanguage) {
  const document = makeDocument();
  const storage = {};
  const window = {
    localStorage: {
      getItem: (key) => (Object.hasOwn(storage, key) ? storage[key] : null),
      setItem: (key, value) => { storage[key] = String(value); },
    },
    document,
    navigator: browserLanguage === undefined ? {} : {language: browserLanguage},
    URL: {createObjectURL: () => 'blob:x', revokeObjectURL: () => {}},
    Blob: function Blob() {},
  };
  window.window = window;
  window.self = window;
  const context = vm.createContext({window, document, self: window, navigator: window.navigator,
                                    URL: window.URL, Blob: window.Blob, console});
  for (const [dir, file] of [[WWW, 'i18n.js'], [FLASHER, 'hardware_core.js'], [FLASHER, 'hardware.js']]) {
    vm.runInContext(fs.readFileSync(path.join(dir, file), 'utf8'), context, {filename: file});
  }
  return {document, window, storage};
}

function test_the_page_takes_the_jc3248w535_whole() {
  const {document} = loadPage();
  const board = document.getElementById('hw-board_kind');
  // The connectors' card is the known board's only; the module stays drawn.
  assert.ok(document.getElementById('hw-connectors-card').hidden);
  board.value = 'jc3248w535';
  // The picture draws the glass's own lines, which have no row: it used to throw.
  board.emit('change');
  const display = document.getElementById('hw-display');
  assert.strictEqual(display.value, 'axs15231b_480_320');
  assert.deepStrictEqual(display.children.filter((option) => !option.hidden).map((option) => option.value),
                         ['axs15231b_480_320', 'axs15231b_320_480']);
  assert.ok(!document.getElementById('hw-connectors-card').hidden);
  const connectors = document.getElementById('hw-connectors').children;
  assert.deepStrictEqual(connectors.map((table) => table.children[0].textContent), ['P1', 'P2', 'P3', 'P4']);
  // P2's first pin is the battery divider's in the plain mode.
  const p2 = connectors[1].children.slice(1).map((row) => row.children.map((cell) => cell.textContent));
  assert.deepStrictEqual(p2[0].slice(0, 2), ['1', 'GPIO 5']);
  assert.ok(p2[0][2] !== '', JSON.stringify(p2[0]));
  assert.deepStrictEqual(p2.map((row) => row[1]),
                         ['GPIO 5', 'GPIO 6', 'GPIO 7', 'GPIO 15', 'GPIO 16', 'GPIO 46', 'GPIO 9', 'GPIO 14']);
  assert.ok(document.getElementById('hw-tft_cs').disabled);
  assert.ok(document.getElementById('hw-touch').disabled);
  assert.ok(document.getElementById('hw-enable-touch').hidden);
  assert.ok(!document.getElementById('hw-enable-encoder').hidden);
  // Every glass line in the display's card, held.
  assert.ok(!document.getElementById('hw-parts').querySelectorAll('.hw-row')
    .find((row) => row.dataset.key === 'tft_qspi_te').hidden);
  // Plain: the card and the amplifier held, only the connector pins offered.
  assert.ok(document.getElementById('hw-sd_cs').disabled);
  assert.ok(document.getElementById('hw-enable-sd').hidden);
  const sleep = document.getElementById('hw-button_sleep');
  const offered = () => sleep.children.filter((option) => !option.hidden).map((option) => option.value);
  assert.deepStrictEqual(offered(), ['none', '6', '7', '9', '14', '15', '16', '17', '18', '46']);
  // Expert: the card can come off, freeing its pins, and GPIO 5 is offered.
  const expert = document.getElementById('hw-board_expert');
  expert.checked = true;
  expert.emit('change');
  assert.ok(document.getElementById('hw-sd_cs').disabled);
  const card = document.getElementById('hw-enable-sd');
  assert.ok(!card.hidden);
  card.checked = false;
  card.emit('change');
  assert.ok(!document.getElementById('hw-spi3_sclk').disabled);
  // A drive on the one USB-C is allowed, and the report says what it costs.
  const usb = document.getElementById('hw-enable-usb');
  usb.checked = true;
  usb.emit('change');
  const report = document.getElementById('hw-report').children.map((item) => item.textContent);
  assert.ok(report.some((text) => text.includes('USB-C')), report.join(' | '));
  assert.ok(offered().includes('5') && offered().includes('10'));
  assert.ok(document.getElementById('hw-csv').textContent.includes('DISPLAY_AXS15231B_480_320'));
  board.value = 'devkitc';
  board.emit('change');
  assert.ok(!document.getElementById('hw-tft_cs').disabled);
  assert.strictEqual(document.getElementById('hw-display').value, 'st7796s_480_320');
}

function test_the_touch_card_goes_with_the_display() {
  const {document} = loadPage();
  const card = document.getElementById('hw-parts').querySelectorAll('.device-group')
    .find((section) => section.dataset.device === 'touch');
  assert.ok(!card.hidden);
  // Off, nothing but the switch; on, a list of the one chip with no dash in it.
  assert.ok(card.querySelectorAll('.hw-row').every((row) => row.hidden));
  const toggle = document.getElementById('hw-enable-touch');
  toggle.checked = true;
  toggle.emit('change');
  const chip = document.getElementById('hw-touch');
  // The JC3248W535's own chip is in the list, hidden on a board of one's own.
  assert.deepStrictEqual(chip.children.filter((option) => !option.hidden).map((option) => option.value),
                         ['ft6336u']);
  assert.strictEqual(chip.value, 'ft6336u');
  const display = document.getElementById('hw-display');
  display.value = 'ili9488_480_320';
  display.emit('change');
  assert.ok(!card.hidden);
  display.value = 'ili9341_320_240';
  display.emit('change');
  assert.ok(card.hidden);
  assert.ok(!document.getElementById('hw-csv').textContent.includes('TOUCH_CHIP TOUCH_CHIP_'));
  display.value = 'st7796s_320_480';
  display.emit('change');
  assert.ok(!card.hidden);
}

function test_the_page_builds_every_part_and_follows_the_clicks() {
  const {document, storage} = loadPage();
  const parts = document.getElementById('hw-parts');
  const sections = parts.children;
  const devices = sections.map((section) => section.dataset.device);
  /* One group per device, in the model's order - board first, buses last. */
  assert.deepStrictEqual(devices, hw.DEVICES);
  /* The parts that can be absent have a switch; the ones always there do not. */
  const sd = sections.find((section) => section.dataset.device === 'sd');
  const encoder = sections.find((section) => section.dataset.device === 'encoder');
  const tft = sections.find((section) => section.dataset.device === 'tft');
  const dac = sections.find((section) => section.dataset.device === 'dac');
  assert.ok(sd.querySelector('.hw-group-toggle'));
  // The encoder's is there but hidden until a touch panel can stand in for it.
  assert.ok(encoder.querySelector('.hw-group-toggle').hidden);
  assert.strictEqual(tft.querySelector('.hw-group-toggle'), null);
  assert.strictEqual(dac.querySelector('.hw-group-toggle'), null);
  /* A device with one possible bus names it and points at the bus's card
     instead of offering a drop-down of one item. */
  const dacBus = parts.querySelectorAll('.hw-row').find((row) => row.dataset.key === 'dac_i2s');
  const busLink = dacBus.querySelector('a');
  assert.strictEqual(busLink.href, '#hw-dev-i2s0');
  assert.ok(sections.some((section) => section.id === 'hw-dev-i2s0'));
  assert.strictEqual(dacBus.querySelector('select'), null);
  /* The module is there from the start, switched off: its type row stays
     live, its bus rows are hidden. */
  const bt = sections.find((section) => section.dataset.device === 'bluetooth');
  assert.ok(bt.classList.contains('is-off'));
  assert.ok(bt.querySelectorAll('.hw-row').some((row) => row.dataset.key === 'bluetooth' && !row.hidden));
  assert.ok(bt.querySelectorAll('.hw-row').some((row) => row.dataset.key === 'bt_i2s' && row.hidden));
  /* A bus nobody is on reads as off: UART1 with the module absent. */
  const uart = sections.find((section) => section.dataset.device === 'uart1');
  assert.ok(uart.classList.contains('is-off'));
  assert.ok(uart.querySelectorAll('.hw-row').every((row) => row.hidden));
  // The tuner's data line has no row until the sound is the I2S one.
  const dinRow = parts.querySelectorAll('.hw-row').find((row) => row.dataset.key === 'i2s0_din');
  assert.strictEqual(dinRow.hidden, true);
  /* SPI2 sits right under the display, shown and not edited, and has no
     MISO row: the card cannot share it. */
  const spi2 = sections.find((section) => section.dataset.device === 'spi2');
  assert.strictEqual(devices.indexOf('spi2'), devices.indexOf('tft') + 1);
  assert.strictEqual(spi2.querySelector('select'), null);
  assert.ok(!spi2.querySelectorAll('.hw-row').some((row) => row.dataset.key === 'spi2_miso'));

  /* The file under the editor is the README board, as the header the
     firmware is built from - the CSV is the draft's, not the reader's. */
  const csv = document.getElementById('hw-csv');
  assert.ok(csv.textContent.includes('\n#define TFT_CS_GPIO 10\n'));
  assert.ok(csv.textContent.includes('No Bluetooth module'));
  assert.ok(!csv.textContent.includes('BLUETOOTH BLUETOOTH_'));
  assert.ok(csv.textContent.includes('#define DLNA FEATURE_ON'));

  /* The list runs by number, and the row's label carries the header's name
     for the same setting. */
  const select = document.getElementById('hw-tft_dc');
  const numbers = select.children.map((option) => Number(option.value)).filter((value) => !Number.isNaN(value));
  assert.deepStrictEqual(numbers, [...numbers].sort((a, b) => a - b));
  const dcRow = parts.querySelectorAll('.hw-row').find((row) => row.dataset.key === 'tft_dc');
  assert.strictEqual(dcRow.querySelector('label').title, 'TFT_DC_GPIO');

  /* A pin picked from the list reaches the file and the picture. */
  select.value = '4';
  select.emit('change');
  assert.ok(csv.textContent.includes('\n#define TFT_DC_GPIO 4\n'));
  const svg = document.getElementById('hw-svg');
  const pin4 = svg.querySelectorAll('.hw-gpio').find((node) => node.dataset.gpio === '4');
  assert.ok(pin4.classList.contains('is-used'));
  assert.ok(pin4.classList.contains('hw-dev-tft'));
  /* And the draft went to storage. */
  assert.ok(storage['jradio.board.csv'].includes('tft_dc,4'));

  /* Arm a signal, click a pin. */
  const arm = parts.querySelectorAll('.hw-arm').find((button) => button.dataset.key === 'encoder_left');
  arm.click();
  assert.ok(document.getElementById('hw-hint').textContent.length > 0);
  const pin8 = svg.querySelectorAll('.hw-gpio').find((node) => node.dataset.gpio === '8');
  assert.ok(pin8.classList.contains('is-target'));
  pin8.click();
  assert.ok(csv.textContent.includes('\n#define ENCODER_LEFT_GPIO 8\n'));
  /* The armed state is spent by the click. */
  assert.ok(!pin8.classList.contains('is-target'));

  /* The display's RST moves between a GPIO and the module's RST pad from
     the list as well as from the picture; the CSV follows. */
  const reset = document.getElementById('hw-tft_reset');
  assert.ok(reset.children.some((option) => option.value === 'rst'));
  reset.value = '8';
  reset.emit('change');
  assert.ok(document.getElementById('hw-csv').textContent.includes('#define TFT_RESET_GPIO 8\n'));
  reset.value = 'rst';
  reset.emit('change');
  assert.ok(document.getElementById('hw-csv').textContent.includes("tied to the module's RST"));

  /* A conflict shows on both pins and in the report, and blocks the download. */
  const cs = document.getElementById('hw-tft_cs');
  cs.value = '8';
  cs.emit('change');
  assert.ok(pin8.classList.contains('is-conflict'));
  const report = document.getElementById('hw-report');
  assert.ok(report.children.some((item) => item.classList.contains('is-error') && item.textContent.includes('GPIO 8')));
  assert.ok(document.getElementById('hw-download').disabled);

  /* A reserved pin refuses an armed signal. */
  arm.click();
  const pin43 = svg.querySelectorAll('.hw-gpio').find((node) => node.dataset.gpio === '43');
  assert.ok(pin43.classList.contains('is-blocked'));
  pin43.click();
  assert.ok(!csv.textContent.includes('ENCODER_LEFT_GPIO 43'));
  assert.ok(document.getElementById('hw-status').classList.contains('is-error'));

  /* Switching the module on leaves its UART to choose; chosen, the pins
     take the bus's colour. */
  const btToggle = sections.find((section) => section.dataset.device === 'bluetooth').querySelector('.hw-group-toggle');
  btToggle.checked = true;
  btToggle.emit('change');
  assert.ok(csv.textContent.includes('\n#define BLUETOOTH BLUETOOTH_JRADIO_BT\n'));
  const pin13 = svg.querySelectorAll('.hw-gpio').find((node) => node.dataset.gpio === '13');
  assert.ok(!pin13.classList.contains('hw-dev-uart1'));
  for (const [key, gpio] of [['uart1_tx', '13'], ['uart1_rx', '14']]) {
    const select = document.getElementById(`hw-${key}`);
    select.value = gpio;
    select.emit('change');
  }
  assert.ok(pin13.classList.contains('hw-dev-uart1'));

  /* Pasting a header replaces the board: a line the editor does not know
     is reported, a commented-out part is off, the software switches follow. */
  document.getElementById('hw-import').value =
    '#define TFT_CS_GPIO 10\n#define TFT_DC_GPIO 47\n#define ENCODER_LEFT_GPIO 7\n' +
    '/* #define SDC_CS_GPIO 1 */\n#define DLNA FEATURE_OFF\n#define FUTURE_GPIO 1\n';
  document.getElementById('hw-import-apply').click();
  assert.ok(csv.textContent.includes('\n#define TFT_DC_GPIO 47\n'));
  assert.ok(csv.textContent.includes('No microSD slot'));
  assert.ok(csv.textContent.includes('#define DLNA FEATURE_OFF'));
  assert.ok(document.getElementById('hw-import-status').textContent.includes('FUTURE_GPIO'));
  /* The CSV still pastes, for the flasher's own files. */
  document.getElementById('hw-import').value = 'tft_dc,4\n';
  document.getElementById('hw-import-apply').click();
  assert.ok(csv.textContent.includes('\n#define TFT_DC_GPIO 4\n'));

  /* And the reset button is the README board again. */
  document.getElementById('hw-reset').click();
  assert.strictEqual(csv.textContent, hw.toHeader(hw.defaults()));
}

/* The tuner's pins are chosen, not guessed, like every other part's: its rows
   come up as a dash and the check asks for them. A guess that was free on the
   default board - GPIO 14 for the master clock - was the bench's Bluetooth
   UART. */
function test_the_fm_tuner_asks_for_its_pins() {
  const on = hw.setDeviceEnabled(hw.defaults(), 'fm', true);
  assert.strictEqual(on.i2c0_sda, hw.NONE);
  assert.strictEqual(on.i2c0_scl, hw.NONE);
  assert.strictEqual(on.i2s0_din, hw.NONE);
  const unwired = hw.validate(on).errors.filter((issue) => issue.code === 'bus_unwired').map((issue) => issue.pin).sort();
  assert.deepStrictEqual(unwired, ['scl', 'sda']);
  const wired = {...on, i2c0_sda: 8, i2c0_scl: 3};
  assert.deepStrictEqual(hw.validate(wired).errors, []);

  // The FP's data line, and the ADC's line and clock, are asked for the same way.
  const fp = hw.changeValue(wired, 'fm_chip', 'rda5807fp');
  assert.strictEqual(fp.i2s0_din, hw.NONE);
  assert.ok(hw.validate(fp).errors.some((issue) => issue.code === 'bus_unwired' && issue.pin === 'din'));
  const adc = hw.changeValue(wired, 'fm_sound', 'adc');
  assert.strictEqual(adc.i2s0_din, hw.NONE);
  assert.strictEqual(adc.i2s0_mclk, hw.NONE);
  const missing = hw.validate(adc).errors.filter((issue) => issue.code === 'bus_unwired').map((issue) => issue.pin).sort();
  assert.deepStrictEqual(missing, ['din', 'mclk']);
  // Chosen, they are the tuner's signals; a pin something else is on is a conflict.
  const chosen = {...adc, i2s0_din: 39, i2s0_mclk: 38};
  assert.deepStrictEqual(hw.validate(chosen).errors, []);
  assert.deepStrictEqual(hw.pinMap(chosen)[38], ['i2s0_mclk']);
  assert.ok(hw.validate({...chosen, amp_enable: 38}).errors.some((issue) => issue.code === 'pin_conflict'));
}

/* What a person chooses for the tuner is the chip, and for the M its sound;
   the file keeps its own keys, and the two virtual rows read and write them. */
function test_the_tuner_is_chosen_by_chip_and_sound() {
  const field = (key) => hw.FIELD_BY_KEY[key];
  const on = {...hw.setDeviceEnabled(hw.defaults(), 'fm', true), i2c0_sda: 8, i2c0_scl: 3};
  // The M with its analogue output is the start.
  assert.strictEqual(hw.valueOf(on, field('fm_chip')), 'rda5807m');
  assert.strictEqual(hw.valueOf(on, field('fm_sound')), 'analog');
  assert.strictEqual(field('fm_sound').when(on), true);

  // The FP: its sound is I2S, so there is no sound to choose, and a data line to wire.
  const fp = {...hw.changeValue(on, 'fm_chip', 'rda5807fp'), i2s0_din: 39};
  assert.strictEqual(fp.fm_i2s, '0');
  assert.strictEqual(fp.adc, hw.NONE);
  assert.strictEqual(hw.valueOf(fp, field('fm_chip')), 'rda5807fp');
  assert.strictEqual(field('fm_sound').when(fp), false);
  assert.strictEqual(field('i2s0_din').when(fp), true);
  assert.strictEqual(field('i2s0_mclk').when(fp), false);
  assert.deepStrictEqual(hw.validate(fp).errors, []);

  // The M through an ADC: a data line and a master clock.
  const adc = {...hw.changeValue(on, 'fm_sound', 'adc'), i2s0_din: 39, i2s0_mclk: 38};
  assert.strictEqual(adc.adc, 'pcm1808');
  assert.strictEqual(adc.fm_i2s, hw.NONE);
  assert.strictEqual(hw.valueOf(adc, field('fm_sound')), 'adc');
  assert.strictEqual(field('i2s0_mclk').when(adc), true);
  assert.deepStrictEqual(hw.validate(adc).errors, []);

  // The FP takes the ADC and its clock off and keeps the data line; the M's way
  // back to the analogue output takes both lines off.
  const fpAgain = hw.changeValue(adc, 'fm_chip', 'rda5807fp');
  assert.strictEqual(fpAgain.adc, hw.NONE);
  assert.strictEqual(fpAgain.i2s0_mclk, hw.NONE);
  assert.strictEqual(fpAgain.i2s0_din, 39);
  assert.deepStrictEqual(hw.validate(fpAgain).errors, []);
  const analog = hw.changeValue(adc, 'fm_sound', 'analog');
  assert.strictEqual(analog.adc, hw.NONE);
  assert.strictEqual(analog.i2s0_mclk, hw.NONE);
  assert.strictEqual(analog.i2s0_din, hw.NONE);
  assert.strictEqual(hw.changeValue(fp, 'fm_chip', 'rda5807m').i2s0_din, hw.NONE);

  // Switching the tuner off takes all of it away.
  const off = hw.setDeviceEnabled(adc, 'fm', false);
  assert.strictEqual(off.adc, hw.NONE);
  assert.strictEqual(off.i2s0_mclk, hw.NONE);
  assert.strictEqual(off.i2s0_din, hw.NONE);

  // The file keeps its own keys and says nothing of the rows; a header read back gives the same rows.
  assert.ok(!/fm_chip|fm_sound/.test(hw.toCsv(adc)));
  const header = hw.toHeader(adc);
  for (const line of ['#define AUDIO_ADC AUDIO_ADC_PCM1808', '#define I2S_DIN_GPIO 39', '#define I2S_MCLK_GPIO 38']) {
    assert.ok(header.includes(line), line);
  }
  assert.deepStrictEqual(hw.parseHeader(header).values, adc);
  assert.strictEqual(hw.valueOf(hw.parseHeader(header).values, field('fm_sound')), 'adc');
  assert.strictEqual(hw.valueOf(hw.parseHeader(hw.toHeader(fp)).values, field('fm_chip')), 'rda5807fp');
  // A hand-made file with both the FP's output and an ADC is named for what it is.
  assert.ok(hw.validate({...adc, fm_i2s: '0'}).errors.some((issue) => issue.code === 'adc_with_fm_i2s'));

  // On the page: the chip, the sound for the M, and the two lines in the tuner's
  // own card after them - no row for the keys, no card for the ADC.
  const {document} = loadPage();
  const parts = document.getElementById('hw-parts');
  const fmCard = parts.children.find((section) => section.dataset.device === 'fm');
  const fmRows = fmCard.querySelectorAll('.hw-row').map((row) => row.dataset.key);
  assert.deepStrictEqual(fmRows, ['fm_chip', 'fm_i2c', 'fm_sound', 'i2s0_din', 'i2s0_mclk']);
  const busCard = parts.children.find((section) => section.dataset.device === 'i2s0');
  const busRows = busCard.querySelectorAll('.hw-row').map((row) => row.dataset.key);
  assert.ok(!busRows.includes('i2s0_din') && !busRows.includes('i2s0_mclk'));
  assert.ok(!hw.DEVICES.includes('adc'));
}

function test_every_label_the_page_needs_is_in_the_dictionary() {
  const {window} = loadPage();
  const t = window.jradioI18n.t;
  for (const field of hw.FIELDS) {
    if (field.fixed !== undefined) continue;
    assert.notStrictEqual(t(`hw.f.${field.key}`), `hw.f.${field.key}`, `label for ${field.key}`);
    // A key with no row of its own has no option words either.
    if (field.hidden) continue;
    /* A bus a device sits on is named by its kind and number, not looked up. */
    if (field.kind === 'choice' && !field.bus) {
      for (const option of field.options) {
        assert.notStrictEqual(t(`hw.opt.${option}`), `hw.opt.${option}`, `option ${option}`);
      }
    }
  }
  for (const device of hw.DEVICES) {
    assert.notStrictEqual(t(`hw.dev.${device}`), `hw.dev.${device}`, `device ${device}`);
  }

  for (const code of ['pin_conflict', 'pin_missing', 'pin_not_on_header', 'pin_psram', 'pin_console', 'pin_usb',
                      'usb_pin_fixed', 'bus_unwired', 'bad_value', 'sleep_not_rtc', 'ir_not_rtc', 'spi_not_iomux',
                      'spdif_on_boot_pin']) {
    assert.notStrictEqual(t(`hw.err.${code}`), `hw.err.${code}`, `report ${code}`);
  }
  for (const code of ['pin_psram', 'pin_console', 'pin_usb', 'pin_strapping', 'pin_jtag']) {
    assert.notStrictEqual(t(`hw.note.${code}`), `hw.note.${code}`, `note ${code}`);
  }
}

test_the_readme_board_is_clean();
/* The site has no device to take a language from: a switch, and on a first
 * visit the browser's language, which a press then overrides for good. */
function test_the_language_switch_and_the_first_visit() {
  {
    const {document, window, storage} = loadPage();
    const button = document.getElementById('hw-language');
    assert.equal(window.jradioI18n.language(), 'ru');
    assert.equal(button.textContent, 'EN');
    assert.equal(document.getElementById('hw-download').textContent, 'Скачать');
    button.click();
    assert.equal(window.jradioI18n.language(), 'en');
    assert.equal(document.documentElement.lang, 'en');
    assert.equal(button.textContent, 'RU');
    assert.equal(button.getAttribute('aria-label'), 'Переключить на русский');
    assert.equal(document.getElementById('hw-download').textContent, 'Download');
    assert.equal(storage['jradio.language'], 'en');
    button.click();
    assert.equal(window.jradioI18n.language(), 'ru');
  }
  // A browser in English opens the page in English...
  assert.equal(loadPage('en-US').window.jradioI18n.language(), 'en');
  // ...a Russian one in Russian.
  assert.equal(loadPage('ru-RU').window.jradioI18n.language(), 'ru');
}

test_the_cases_shared_with_the_firmware();
test_the_file_round_trips();
test_the_header_round_trips_and_names_every_option();
test_a_partial_file_means_the_defaults_for_the_rest();
test_unknown_keys_and_bad_lines_are_reported_not_dropped_silently();
test_two_signals_on_one_pin_is_a_conflict_but_a_shared_bus_is_not();
test_the_pins_the_chip_keeps_for_itself();
test_a_device_needs_the_pins_of_its_bus();
test_switching_a_device_off_and_on();
test_the_fm_tuner_asks_for_its_pins();
test_the_tuner_is_chosen_by_chip_and_sound();
test_the_jc3248w535_is_chosen_whole();
test_the_es3c28p_is_chosen_whole();
test_the_es3c28p_takes_a_dac_of_its_own();
test_the_es3n28p_is_the_es3c28p_without_touch();
test_the_es9038q2m_is_another_dac_choice();
test_the_warnings_that_do_not_stop_a_file();
test_the_header_is_the_devkit();
test_the_page_takes_the_jc3248w535_whole();
test_the_touch_card_goes_with_the_display();
test_the_page_builds_every_part_and_follows_the_clicks();
test_every_label_the_page_needs_is_in_the_dictionary();
test_the_language_switch_and_the_first_visit();
console.log('web hardware tests passed');
