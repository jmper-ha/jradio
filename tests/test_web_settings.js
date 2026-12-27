'use strict';

const assert = require('assert');
const fs = require('fs');
const vm = require('vm');

class ClassList {
  constructor() { this.values = new Set(); }
  add(...names) { names.forEach((name) => this.values.add(name)); }
  remove(...names) { names.forEach((name) => this.values.delete(name)); }
  toggle(name, force) {
    const enabled = force === undefined ? !this.values.has(name) : force;
    if (enabled) this.values.add(name); else this.values.delete(name);
    return enabled;
  }
  contains(name) { return this.values.has(name); }
}

class Element {
  constructor() {
    this.children = [];
    this.classList = new ClassList();
    this.listeners = {};
    this.textContent = '';
    this.value = '';
    this.hidden = false;
    this.disabled = false;
    this.dataset = {};
    this.type = '';
    this.attributes = {};
  }
  /* A real file input drops its selection when its value is cleared, and the
     page leans on exactly that to stop the same upload being restored twice. */
  set value(next) {
    this.currentValue = String(next);
    if (this.currentValue === '' && Array.isArray(this.files)) this.files = [];
  }
  get value() { return this.currentValue; }
  setAttribute(name, value) { this.attributes[name] = String(value); }
  getAttribute(name) { return Object.hasOwn(this.attributes, name) ? this.attributes[name] : null; }
  addEventListener(type, callback) { (this.listeners[type] ||= []).push(callback); }
  emit(type, event = {}) {
    event.preventDefault ||= () => {};
    for (const callback of this.listeners[type] || []) callback(event);
  }
  replaceChildren(...items) { this.children = items; }
  append(...items) { this.children.push(...items); }
  /* Enough of a selector engine for the folding sections: a class name, looked
     for among this element's own children. */
  querySelector(selector) {
    const name = selector.replace('.', '');
    return this.children.find((child) => child.classList.values.has(name)) || null;
  }
}

/* The five folding sections of the settings page, as the markup builds them:
   a card holding the heading's button and the body that folds away. */
const SECTION_NAMES = ['device', 'remote', 'backup', 'wifi', 'yandex', 'about'];
const sectionCards = SECTION_NAMES.map((name) => {
  const card = new Element();
  card.dataset.section = name;
  const toggle = new Element();
  toggle.classList.add('card-toggle');
  const body = new Element();
  body.classList.add('card-body');
  card.append(toggle, body);
  card.toggle = toggle;
  card.body = body;
  return card;
});
const section = Object.fromEntries(sectionCards.map((card) => [card.dataset.section, card]));

const ids = [
  'socket-state', 'wifi-form', 'wifi-ssid', 'wifi-password', 'wifi-password-reveal',
  'wifi-submit',
  'about-firmware', 'about-built', 'about-web', 'about-idf', 'about-notice',
  'about-module-label', 'about-module',
  'about-author',
  'wifi-status', 'wifi-active', 'wifi-ip', 'wifi-host', 'saved-networks',
  'saved-networks-empty', 'wifi-add', 'wifi-cancel', 'wifi-scan',
  'wifi-scan-block', 'scan-networks', 'scan-empty', 'wifi-chosen',
  'wifi-chosen-name', 'wifi-ssid-row',
  'yandex-status', 'yandex-code-block', 'yandex-url', 'yandex-code',
  'yandex-countdown', 'yandex-link', 'yandex-cancel', 'yandex-forget',
  'yandex-refresh', 'yandex-stations-block', 'yandex-stations',
  'yandex-stations-empty',
  'device-status', 'device-language', 'device-home-screen', 'device-home-screen-row',
  'device-feed-reverse', 'device-feed-reverse-row',
  'device-power-restore', 'device-power-restore-row', 'device-power-restore-note',
  'device-scroll', 'device-buffer-view', 'device-buffer-view-row', 'device-files-end',
  'device-autoplay', 'device-yandex', 'device-yandex-row',
  'device-dlna', 'device-dlna-row',
  'bt-output-block', 'device-bt-output', 'bt-speakers', 'bt-speakers-empty',
  'bt-chosen', 'bt-chosen-name', 'bt-chosen-state', 'bt-scan',
  'device-brightness',
  'device-brightness-value', 'device-ws2812-group', 'device-ws2812-enabled',
  'device-ws2812-brightness', 'device-ws2812-brightness-row',
  'device-ws2812-brightness-value', 'device-flip-vertical', 'device-flip-horizontal', 'device-invert-colors',
  'device-volume-step', 'device-volume-step-value',
  'device-style', 'style-backdrop', 'style-dialog', 'style-restart', 'style-cancel',
  'device-theme', 'device-theme-reset', 'device-theme-reset-row',
  'device-theme-ground', 'device-theme-ground-row',
  'device-theme-text', 'device-theme-text-row',
  'device-theme-artist', 'device-theme-artist-row',
  'device-theme-secondary', 'device-theme-secondary-row',
  'device-theme-dim', 'device-theme-dim-row',
  'device-theme-accent', 'device-theme-accent-row',
  'device-theme-saver', 'device-theme-saver-row', 'device-theme-source',
  'device-theme-source-row',
  'device-theme-classic', 'device-theme-minimal',
  'device-min-theme', 'device-min-theme-reset', 'device-min-theme-reset-row',
  'device-min-theme-ground', 'device-min-theme-ground-row',
  'device-min-theme-text', 'device-min-theme-text-row',
  'device-min-theme-artist', 'device-min-theme-artist-row',
  'device-min-theme-station', 'device-min-theme-station-row',
  'device-min-theme-dim', 'device-min-theme-dim-row',
  'device-min-theme-accent', 'device-min-theme-accent-row',
  'device-min-theme-spectrum', 'device-min-theme-spectrum-row',
  'device-fm-gain', 'device-fm-gain-value', 'device-fm-gain-block',
  'device-spdif-output', 'device-spdif-block', 'device-soft-start', 'device-radio-covers', 'device-song-id',
  'device-auto-brightness', 'device-auto-brightness-row',
  'device-screensaver', 'device-screensaver-after', 'device-idle-brightness',
  'device-idle-brightness-value', 'device-screensaver-after-row', 'device-screensaver-when',
  'device-screensaver-when-row',
  'device-idle-brightness-row',
  'device-timezone', 'device-ntp', 'sleep-select', 'device-name', 'device-name-note',
  'device-alarm', 'device-alarm-time', 'device-alarm-station', 'device-alarm-volume',
  'device-alarm-volume-value', 'device-alarm-time-row', 'device-alarm-days-row',
  'device-alarm-station-row', 'device-alarm-volume-row',
  'device-alarm-source', 'device-alarm-source-row', 'device-alarm-fm-station',
  'device-alarm-fm-station-row', 'device-alarm-off', 'device-alarm-off-time',
  'device-alarm-off-time-row', 'device-alarm-off-days-row', 'device-alarm-off-note',
  'device-timer-off',
  'device-weather', 'device-weather-latitude', 'device-weather-longitude',
  'device-weather-key', 'device-weather-key-row', 'device-weather-now-row',
  'device-weather-now',
  'backup-status', 'backup-file', 'backup-restore',
  'remote-card',
];
const elements = Object.fromEntries(ids.map((id) => [`#${id}`, new Element()]));
/* The alarm's seven day buttons, in the order the markup puts them and each
   carrying the bit the device uses - Sunday is 0, and it is last on the page. */
const alarmDayChips = [1, 2, 3, 4, 5, 6, 0].map((day) => {
  const chip = new Element();
  chip.dataset.day = String(day);
  return chip;
});
const alarmDayByBit = Object.fromEntries(alarmDayChips.map((chip) => [chip.dataset.day, chip]));
// The switch-off alarm's own seven.
const alarmOffDayChips = [1, 2, 3, 4, 5, 6, 0].map((day) => {
  const chip = new Element();
  chip.dataset.day = String(day);
  return chip;
});
const alarmOffDayByBit =
  Object.fromEntries(alarmOffDayChips.map((chip) => [chip.dataset.day, chip]));
elements['#wifi-form'].elements = {
  ssid: elements['#wifi-ssid'],
  password: elements['#wifi-password'],
};

const documentRef = {
  /* The i18n pass walks the markup for `data-i18n`; these elements are built
     here rather than parsed from settings.html, so it finds none and leaves
     them alone. What the tests below check is the text the page writes. */
  documentElement: {lang: 'ru'},
  querySelectorAll(selector) {
    if (selector === '.card[data-section]') return sectionCards;
    if (selector === '#device-alarm-days [data-day]') return alarmDayChips;
    if (selector === '#device-alarm-off-days [data-day]') return alarmOffDayChips;
    return [];
  },
  querySelector(selector) { return elements[selector]; },
  createElement() { return new Element(); },
};

class FakeWebSocket {
  static CONNECTING = 0;
  static OPEN = 1;
  static instances = [];
  constructor(url) {
    this.url = url;
    this.readyState = FakeWebSocket.CONNECTING;
    this.listeners = {};
    this.sent = [];
    FakeWebSocket.instances.push(this);
  }
  addEventListener(type, callback) { (this.listeners[type] ||= []).push(callback); }
  emit(type, event = {}) {
    for (const callback of this.listeners[type] || []) callback(event);
  }
  send(frame) { this.sent.push(frame); }
  close() { this.readyState = 3; this.emit('close'); }
}

const timers = [];
const fetchCalls = [];
let sleepPostFails = false;
// Answers the Yandex Music polling; each test sets what the device would say.
let yandexReply = {
  state: 'idle', error: 'none', user_code: '', verification_url: '',
  seconds_left: 0,
};
let yandexFetchFails = false;
/* The remote's table as the device answers it: the kit remote's keys, nothing
   armed. */
let remoteReply = {
  available: true, learning: null, revision: 0,
  keys: {power: 'nec:0:45', volume_up: 'nec:0:15', volume_down: null, ok: 'nec:0:09'},
};
const remoteLearns = [];
let remoteFetches = 0;
// What GET /api/settings would answer. Deliberately not the defaults: a page
// that ignored the document entirely would still look right against them.
let settingsReply = {
  language: 'ru', home_screen: 'text', feed_reverse: false, scroll: 'bounce', buffer_view: 'graph',
  autoplay: false, power_restore: 'off', files_end: 'repeat',
  yandex_music: true, dlna: false, flip_vertical: false, flip_horizontal: true,
  invert_colors: true, volume_step: 7, style: 'minimal', theme: 'custom',
  tone_bass: 4, tone_treble: -3, loudness: 'off', loudness_treble: true, tone_min: -12, tone_max: 12,
  theme_ground: '#000000', theme_text: '#ffffff', theme_artist: '#e8e8e8',
  theme_secondary: '#e0e6ea', theme_dim: '#b0bec5', theme_accent: '#ffb74d',
  theme_saver: '#000000', theme_source: '#ffb74d',
  min_theme: 'standard', min_theme_ground: '#0b0b0c', min_theme_text: '#f2f2ef',
  min_theme_artist: '#d8d8d4', min_theme_station: '#b8b8b4', min_theme_dim: '#9a9a96',
  min_theme_accent: '#ffb347', min_theme_spectrum: '#6a6a66',
  brightness: 45, volume: 62, ws2812_enabled: true, ws2812_brightness: 40,
  available: {home_screen: true, yandex_music: false, dlna: true, bt_output: true, ws2812: true},
  brightness_min: 10, brightness_max: 90, volume_step_min: 1, volume_step_max: 20,
  screensaver: 'clock', screensaver_seconds: 120, screensaver_brightness: 15,
  idle_brightness_min: 5, idle_brightness_max: 50,
  screensaver_seconds_choices: [15, 30, 60, 120, 300, 600],
  timezone: 'asia/yekaterinburg', ntp_server: 'ntp.example.lan',
  device_name: '', device_name_default: 'jradio-B670',
  weather: 'off', weather_latitude: '55.75', weather_longitude: '37.62',
  openweathermap_key_set: false, weather_state: 'off', weather_http_status: 0,
  weather_report: null,
  /* Not the defaults: Tuesday and Thursday at twenty to seven, the second
     station, quietly - a page that ignored these would still look right
     against 07:00 every day. */
  alarm_enabled: true, alarm_time: '06:40', alarm_days: 0x14, alarm_station: 2,
  alarm_volume: 25,
  alarm_off_enabled: false, alarm_off_time: '23:00', alarm_off_days: 0x7f,
  timezones: [
    {id: 'europe/moscow', label: 'Москва (UTC+3)'},
    {id: 'asia/yekaterinburg', label: 'Екатеринбург (UTC+5)'},
  ],
};
/* The radio catalogue the alarm's picker is filled from. Three stations, so a
   picker that numbered them from zero is caught. */
let stationsReply = {
  kind: 'stations', source: 'internet_radio', revision: 4, count: 3,
  items: [{index: 0, label: 'Радио Рекорд'}, {index: 1, label: 'Jazz FM'},
          {index: 2, label: 'Nightwave Plaza'}],
};
let settingsPostFails = false;
// GET /api/about. The versions differ on purpose: a page that ignored the
// answer and printed the same string twice would still look right if they
// matched.
let aboutReply = {
  firmware: {version: 'v1.2.0', built: 'Sep  6 2026', present: true},
  web: {version: 'v1.1.0', built: '2026-09-01', present: true},
  idf: 'v5.5.5', matched: false, author: 'someone@example.com',
};
// What window.confirm() answers, and every question it was asked.
let confirmAnswer = true;
const confirmCalls = [];
// The scan the setup page runs: what POST /api/wifi-scan reports and what the
// GET after it answers.
let scanStartOk = true;
let scanReply = {state: 'done', networks: []};
/* The module's speaker list: what GET /api/bt/speakers reports, and what a
   choice posted to /api/bt/speaker comes back as. */
let speakersReply = {available: true, scanning: false, connected: false, chosen: '', chosen_name: '',
                     known: [], found: []};
const speakerPosts = [];
const speakerForgets = [];
// What POST /api/restore answers, and the status it answers with.
let restoreReply = {restored: ['wifi.json', 'settings.csv'], warnings: [], reboot: true};
let restoreOk = true;
let restoreFetchFails = false;

const timerHandles = new Map();
// What the browser remembers between loads: the language and the open section.
const store = {};
/* How wide the page is being looked at. The sections fold on a phone and stand
   open on a screen with room for the two columns, so both have to be drivable.
   Everything below is a phone unless a test says otherwise. */
let narrowScreen = true;
const mediaListeners = [];
const resize = (narrow) => {
  narrowScreen = narrow;
  for (const listener of mediaListeners) listener({matches: narrow});
};
let reloads = 0;
const context = {
  console,
  document: documentRef,
  WebSocket: FakeWebSocket,
  window: {
    location: {protocol: 'http:', host: 'radio.local', reload() { reloads += 1; }},
    matchMedia: () => ({
      get matches() { return narrowScreen; },
      addEventListener: (type, callback) => { mediaListeners.push(callback); },
    }),
    localStorage: {
      getItem: (key) => (Object.hasOwn(store, key) ? store[key] : null),
      setItem: (key, value) => { store[key] = String(value); },
    },
    setTimeout(callback, delay) {
      timers.push({callback, delay});
      timerHandles.set(timers.length, timers[timers.length - 1]);
      return timers.length;
    },
    clearTimeout(handle) {
      const entry = timerHandles.get(handle);
      if (entry) entry.cleared = true;
    },
    confirm(message) {
      confirmCalls.push(message);
      return confirmAnswer;
    },
    fetch(url, options) {
      fetchCalls.push({url, options});
      if (String(url).startsWith('/api/wifi-scan')) {
        if (options && options.method === 'POST') {
          return Promise.resolve({ok: scanStartOk, json: () => Promise.resolve({})});
        }
        return Promise.resolve({ok: true, json: () => Promise.resolve(scanReply)});
      }
      if (String(url).startsWith('/api/bt/forget')) {
        const body = JSON.parse(options.body);
        speakerForgets.push(body.address);
        speakersReply = {...speakersReply,
                         known: speakersReply.known.filter((entry) => entry.address !== body.address),
                         chosen: speakersReply.chosen === body.address ? '' : speakersReply.chosen,
                         chosen_name: speakersReply.chosen === body.address ? '' : speakersReply.chosen_name};
        return Promise.resolve({ok: true, json: () => Promise.resolve(speakersReply)});
      }
      if (String(url).startsWith('/api/bt/speaker')) {
        if (options && options.method === 'POST' && typeof options.body === 'string') {
          const body = JSON.parse(options.body);
          speakerPosts.push(body);
          /* Chosen is known, as the device does it. */
          const known = [{address: body.address, name: body.name}]
            .concat(speakersReply.known.filter((entry) => entry.address !== body.address));
          speakersReply = {...speakersReply, chosen: body.address, chosen_name: body.name,
                           known: body.address ? known : speakersReply.known};
        }
        return Promise.resolve({ok: true, json: () => Promise.resolve(speakersReply)});
      }
      if (String(url).startsWith('/api/remote/learn')) {
        const body = JSON.parse(options.body);
        remoteLearns.push(body.function);
        remoteReply = {...remoteReply, learning: body.function, revision: remoteReply.revision + 1};
        return Promise.resolve({ok: true, json: () => Promise.resolve({ok: true})});
      }
      if (String(url).startsWith('/api/remote/forget')) {
        const body = JSON.parse(options.body);
        remoteReply = {...remoteReply, keys: {...remoteReply.keys, [body.function]: null},
                       revision: remoteReply.revision + 1};
        return Promise.resolve({ok: true, json: () => Promise.resolve({ok: true})});
      }
      if (String(url).startsWith('/api/remote')) {
        remoteFetches += 1;
        return Promise.resolve({ok: true, json: () => Promise.resolve(remoteReply)});
      }
      if (String(url).startsWith('/api/stations?source=fm')) {
        return Promise.resolve({ok: true, json: () => Promise.resolve({
          kind: 'stations', source: 'fm', items: [{label: '88.3 Ретро'}, {label: '101.7 Джаз'}]})});
      }
      if (String(url).startsWith('/api/stations')) {
        return Promise.resolve({ok: true, json: () => Promise.resolve(stationsReply)});
      }
      if (String(url).startsWith('/api/sleep-timer')) {
        if (sleepPostFails) return Promise.reject(new Error('refused'));
        const asked = JSON.parse(options.body);
        return Promise.resolve({
          ok: true,
          json: () => Promise.resolve({minutes: asked.minutes,
                                       remaining_seconds: asked.minutes * 60}),
        });
      }
      if (String(url).startsWith('/api/settings')) {
        if (options && options.method === 'POST' && settingsPostFails) {
          return Promise.reject(new Error('refused'));
        }
        return Promise.resolve({
          ok: true,
          json: () => Promise.resolve(settingsReply),
        });
      }
      if (String(url).startsWith('/api/restore')) {
        if (restoreFetchFails) return Promise.reject(new Error('offline'));
        return Promise.resolve({ok: restoreOk, json: () => Promise.resolve(restoreReply)});
      }
      if (String(url).startsWith('/api/restart')) {
        return Promise.resolve({ok: true, json: () => Promise.resolve({ok: true})});
      }
      if (String(url).startsWith('/api/about')) {
        return Promise.resolve({ok: true, json: () => Promise.resolve(aboutReply)});
      }
      if (yandexFetchFails) return Promise.reject(new Error('offline'));
      return Promise.resolve({
        ok: true,
        json: () => Promise.resolve(yandexReply),
      });
    },
  },
};

function sendEvent(socket, payload) {
  socket.emit('message', {data: JSON.stringify(payload)});
}

function snapshot(revision, wifi) {
  return {
    type: 'snapshot', revision, capabilities: [], active_source: 'none',
    player: {}, list: {kind: '', active_index: null, items: []}, wifi,
  };
}

vm.createContext(context);
vm.runInContext(fs.readFileSync('data/www/i18n.js', 'utf8'), context);
vm.runInContext(fs.readFileSync('data/www/settings.js', 'utf8'), context);

const first = FakeWebSocket.instances[0];
assert.equal(first.url, 'ws://radio.local/ws');
first.readyState = FakeWebSocket.OPEN;
first.emit('open');

sendEvent(first, {
  type: 'wifi.update', revision: 5,
  wifi: {mode: 'sta_connected', active_ssid: 'stale', saved: [{ssid: 'stale', blocked: false}]},
});
assert.notEqual(elements['#wifi-active'].textContent, 'stale');

sendEvent(first, snapshot(5, {
  mode: 'sta_connected', active_ssid: 'home', ip: '192.168.1.10', host: 'jradio-home',
  save_pending: false, last_error: 0, saved: [{ssid: 'home', blocked: false}],
}));
assert.equal(elements['#wifi-active'].textContent, 'home');
// The name the board answers to over mDNS, with the suffix it answers on.
assert.equal(elements['#wifi-host'].textContent, 'jradio-home.local');
assert.equal(elements['#saved-networks'].children.length, 1);

// The field starts hidden, whatever the markup happened to say.
assert.equal(elements['#wifi-password'].type, 'password');
assert.equal(elements['#wifi-password-reveal'].textContent, 'Показать');
assert.equal(elements['#wifi-password-reveal'].getAttribute('aria-pressed'), 'false');

// And the button shows it, then hides it again.
elements['#wifi-password-reveal'].emit('click');
assert.equal(elements['#wifi-password'].type, 'text');
assert.equal(elements['#wifi-password-reveal'].textContent, 'Скрыть');
assert.equal(elements['#wifi-password-reveal'].getAttribute('aria-pressed'), 'true');
elements['#wifi-password-reveal'].emit('click');
assert.equal(elements['#wifi-password'].type, 'password');
assert.equal(elements['#wifi-password-reveal'].textContent, 'Показать');

elements['#wifi-ssid'].value = 'new-ap';
elements['#wifi-password'].value = 'topsecret42';
// Revealed while it is being typed, which is the whole point of the button.
elements['#wifi-password-reveal'].emit('click');
assert.equal(elements['#wifi-password'].type, 'text');
elements['#wifi-form'].emit('submit');
assert.equal(elements['#wifi-password'].value, '');
/* Sending empties the field, and a field left in "text" would then show the
   next password before anyone asked. */
assert.equal(elements['#wifi-password'].type, 'password');
assert.equal(elements['#wifi-password-reveal'].getAttribute('aria-pressed'), 'false');
assert.equal(elements['#wifi-submit'].disabled, true);
assert.equal(elements['#wifi-status'].textContent, 'Проверка…');
assert.deepEqual(JSON.parse(first.sent.at(-1)), {
  type: 'command', id: 'settings-1', action: 'wifi.save',
  ssid: 'new-ap', password: 'topsecret42',
});

elements['#wifi-password'].value = 'must-not-send';
elements['#wifi-form'].emit('submit');
assert.equal(first.sent.length, 1);
assert.equal(elements['#wifi-password'].value, '');

sendEvent(first, {type: 'command.result', id: 'settings-1', ok: true});
sendEvent(first, {
  type: 'wifi.update', revision: 6,
  wifi: {mode: 'sta_connecting', active_ssid: 'new-ap', ip: '',
    save_pending: true, last_error: 0, saved: [{ssid: 'home', blocked: false}]},
});
assert.equal(elements['#wifi-status'].textContent, 'Подключение…');
assert.equal(elements['#wifi-submit'].disabled, true);

sendEvent(first, {
  type: 'wifi.update', revision: 7,
  wifi: {mode: 'sta_connected', active_ssid: 'new-ap', ip: '192.168.1.20',
    save_pending: false, last_error: 0, saved: [{ssid: 'home', blocked: false}, {ssid: 'new-ap', blocked: false}]},
});
assert.equal(elements['#wifi-status'].textContent, 'Сохранено');
assert.equal(elements['#wifi-submit'].disabled, false);

elements['#wifi-ssid'].value = 'bad-ap';
elements['#wifi-password'].value = 'wrong';
elements['#wifi-form'].emit('submit');
sendEvent(first, {type: 'command.result', id: 'settings-2', ok: true});
sendEvent(first, {
  type: 'wifi.update', revision: 8,
  wifi: {mode: 'sta_connected', active_ssid: 'home', ip: '192.168.1.10',
    save_pending: false, last_error: 202, saved: [{ssid: 'home', blocked: false}, {ssid: 'new-ap', blocked: false}]},
});
assert.match(elements['#wifi-status'].textContent, /парол/i);
assert.equal(elements['#wifi-submit'].disabled, false);

sendEvent(first, {
  type: 'wifi.update', revision: 7,
  wifi: {mode: 'sta_connected', active_ssid: 'stale', ip: '',
    save_pending: false, last_error: 0, saved: []},
});
assert.equal(elements['#wifi-active'].textContent, 'home');

first.emit('close');
assert.equal(timers[0].delay, 500);
timers.shift().callback();
const second = FakeWebSocket.instances[1];
second.readyState = FakeWebSocket.OPEN;
second.emit('open');
sendEvent(second, snapshot(1, {
  mode: 'sta_connected', active_ssid: 'home', ip: '192.168.1.10',
  save_pending: false, last_error: 0, saved: [{ssid: 'home', blocked: false}],
}));
assert.equal(elements['#wifi-active'].textContent, 'home');
sendEvent(second, {
  type: 'wifi.update', revision: 2,
  wifi: {mode: 'sta_connecting', active_ssid: 'other', ip: '',
    save_pending: true, last_error: 0, saved: [{ssid: 'home', blocked: false}]},
});
sendEvent(second, {
  type: 'wifi.update', revision: 3,
  wifi: {mode: 'sta_connected', active_ssid: 'other', ip: '192.168.1.11',
    save_pending: false, last_error: 0, saved: [{ssid: 'home', blocked: false}, {ssid: 'other', blocked: false}]},
});
assert.equal(elements['#wifi-status'].textContent, 'Сохранено');
assert.equal(elements['#wifi-submit'].disabled, false);
sendEvent(first, snapshot(99, {
  mode: 'sta_connected', active_ssid: 'old-socket', ip: '',
  save_pending: false, last_error: 0, saved: []},
));
assert.equal(elements['#wifi-active'].textContent, 'other');
// On the cable: Wi-Fi is off and the page says so rather than naming a network.
sendEvent(second, {
  type: 'wifi.update', revision: 4,
  wifi: {mode: 'sta_connected', active_ssid: '', ip: '192.168.1.163', wired: true,
    save_pending: false, last_error: 0, saved: [{ssid: 'home', blocked: false}]},
});
assert.equal(elements['#wifi-active'].textContent, 'Кабель (Ethernet)');
assert.equal(elements['#wifi-status'].textContent, 'Подключено кабелем, Wi-Fi выключен');
assert.equal(elements['#wifi-ip'].textContent, '192.168.1.163');

// Yandex Music: REST, so everything below settles on microtasks rather than
// on socket frames. The synchronous assertions above all ran before the very
// first fetch resolved, which is why this part is at the end and async.
/* Asks the page for the device document again the way a change does: a
   coordinate written back unchanged is the cheapest request that answers with
   the whole document. */
async function refreshSettings() {
  elements['#device-weather-latitude'].value = settingsReply.weather_latitude;
  elements['#device-weather-latitude'].emit('change');
  await settle();
}

async function settle() {
  // Deep enough for the longest chain on the page: a refused settings write
  // falls into its catch, re-reads the document and only then reports.
  for (let step = 0; step < 24; step += 1) await Promise.resolve();
}

/* Runs the page again, which is the only way to see what a different answer
   to a load-time request produces: the About card is fetched once and never
   polled, because versions cannot change while the device runs.

   The second run re-queries the same fake elements and adds another set of
   listeners to them, so this is only safe at the very end of the file - which
   is where the About assertions are. */
async function reload() {
  vm.runInContext(fs.readFileSync('data/www/i18n.js', 'utf8'), context);
vm.runInContext(fs.readFileSync('data/www/settings.js', 'utf8'), context);
  await settle();
}

/* The speaker line's own 4 s re-read sits in the same list; it is not the
   Yandex poll. */
function lastYandexTimer() {
  return timers.filter((entry) => !entry.cleared && entry.delay !== 4000).at(-1);
}

(async () => {
  await settle();
  assert.ok(fetchCalls.some((call) => call.url === '/api/yandex'));
  assert.equal(elements['#yandex-status'].textContent, 'Аккаунт не привязан');
  assert.equal(elements['#yandex-link'].hidden, false);
  assert.equal(elements['#yandex-cancel'].hidden, true);
  assert.equal(elements['#yandex-forget'].hidden, true);
  assert.equal(elements['#yandex-code-block'].hidden, true);
  // Nothing is happening, so the page must not poll every couple of seconds.
  assert.equal(lastYandexTimer().delay, 15000);

  yandexReply = {
    state: 'waiting', error: 'none', user_code: 'gm2anfv7',
    verification_url: 'https://ya.ru/device', seconds_left: 287,
  };
  elements['#yandex-link'].emit('click');
  await settle();
  const post = fetchCalls.find((call) => call.options && call.options.method === 'POST');
  assert.deepEqual(JSON.parse(post.options.body), {action: 'begin'});
  assert.equal(elements['#yandex-code'].textContent, 'gm2anfv7');
  assert.equal(elements['#yandex-url'].href, 'https://ya.ru/device');
  assert.equal(elements['#yandex-code-block'].hidden, false);
  assert.match(elements['#yandex-countdown'].textContent, /287/);
  assert.equal(elements['#yandex-link'].hidden, true);
  assert.equal(elements['#yandex-cancel'].hidden, false);
  // A live code needs a visible countdown, so the poll tightens up.
  assert.equal(lastYandexTimer().delay, 2000);

  // The address comes off the network and is written into a link the visitor
  // clicks; anything but http(s) must not survive into href.
  yandexReply = {
    state: 'waiting', error: 'none', user_code: 'abcd1234',
    verification_url: 'javascript:alert(1)', seconds_left: 100,
  };
  lastYandexTimer().callback();
  await settle();
  assert.equal(elements['#yandex-url'].href, '#');
  assert.equal(elements['#yandex-url'].textContent, 'javascript:alert(1)');

  yandexReply = {
    state: 'authorized', error: 'none', user_code: '', verification_url: '',
    seconds_left: 0,
  };
  lastYandexTimer().callback();
  await settle();
  assert.equal(elements['#yandex-status'].textContent, 'Аккаунт привязан');
  assert.equal(elements['#yandex-forget'].hidden, false);
  assert.equal(elements['#yandex-link'].hidden, true);
  assert.equal(elements['#yandex-cancel'].hidden, true);
  assert.equal(elements['#yandex-code-block'].hidden, true);

  // Linked, and the dashboard is on its way.
  yandexReply = {
    state: 'authorized', error: 'none', user_code: '', verification_url: '',
    seconds_left: 0, catalog: 'loading', stations: [],
  };
  lastYandexTimer().callback();
  await settle();
  assert.equal(elements['#yandex-status'].textContent, 'Загрузка станций…');
  assert.equal(elements['#yandex-refresh'].disabled, true);
  // Polls quickly, so the list appears without the visitor doing anything.
  assert.equal(lastYandexTimer().delay, 2000);

  yandexReply = {
    state: 'authorized', error: 'none', user_code: '', verification_url: '',
    seconds_left: 0, catalog: 'ready',
    stations: [
      {id: 'user:onyourwave', name: 'Моя волна'},
      {id: 'genre:jazz', name: 'Джаз'},
      {id: 'micro-genre:swing', name: 'Свинг'},
    ],
  };
  lastYandexTimer().callback();
  await settle();
  assert.equal(elements['#yandex-stations-block'].hidden, false);
  assert.equal(elements['#yandex-stations'].children.length, 3);
  assert.equal(elements['#yandex-stations'].children[0].textContent, 'Моя волна');
  assert.equal(elements['#yandex-stations-empty'].hidden, true);
  assert.equal(elements['#yandex-refresh'].hidden, false);
  assert.equal(elements['#yandex-refresh'].disabled, false);
  // Nothing left to wait for, so back to the slow poll.
  assert.equal(lastYandexTimer().delay, 15000);

  elements['#yandex-refresh'].emit('click');
  await settle();
  assert.deepEqual(
    JSON.parse(fetchCalls.filter((call) => call.options && call.options.method === 'POST')
      .at(-1).options.body),
    {action: 'refresh'});

  // Junk in the stations array must not reach the page.
  yandexReply = {
    state: 'authorized', error: 'none', user_code: '', verification_url: '',
    seconds_left: 0, catalog: 'ready',
    stations: [{name: 'Джаз'}, {id: 'x'}, 'not an object', null, {name: 42}],
  };
  lastYandexTimer().callback();
  await settle();
  assert.equal(elements['#yandex-stations'].children.length, 1);
  assert.equal(elements['#yandex-stations'].children[0].textContent, 'Джаз');

  // Unlinked: the stations belonged to that account and go with it.
  yandexReply = {
    state: 'idle', error: 'none', user_code: '', verification_url: '',
    seconds_left: 0, catalog: 'empty', stations: [],
  };
  lastYandexTimer().callback();
  await settle();
  assert.equal(elements['#yandex-stations-block'].hidden, true);
  assert.equal(elements['#yandex-refresh'].hidden, true);

  yandexReply = {
    state: 'failed', error: 'timeout', user_code: '', verification_url: '',
    seconds_left: 0,
  };
  lastYandexTimer().callback();
  await settle();
  assert.match(elements['#yandex-status'].textContent, /истёк/);
  assert.equal(elements['#yandex-status'].classList.values.has('is-error'), true);
  // A failed attempt is offered again rather than leaving a dead end.
  assert.equal(elements['#yandex-link'].hidden, false);

  yandexFetchFails = true;
  lastYandexTimer().callback();
  await settle();
  assert.equal(elements['#yandex-status'].textContent, 'Нет связи с устройством');
  // Still scheduled: the device coming back must not need a page reload.
  assert.equal(lastYandexTimer().delay, 15000);

  /* The device settings, which are the same settings.csv the panel writes.
     The values above are what the device answered on load - a page that
     ignored the document would have to show the HTML defaults instead. */
  assert.equal(elements['#device-status'].textContent, 'Готово');
  assert.equal(elements['#device-language'].value, 'ru');
  assert.equal(elements['#device-scroll'].value, 'bounce');
  assert.equal(elements['#device-buffer-view'].value, 'graph');
  // The style chosen is the minimal one, which has no choice of buffer view.
  assert.equal(elements['#device-buffer-view-row'].hidden, true);
  assert.equal(elements['#device-autoplay'].checked, false);
  assert.equal(elements['#device-files-end'].value, 'repeat');
  assert.equal(elements['#device-flip-horizontal'].checked, true);
  assert.equal(elements['#device-invert-colors'].checked, true);
  assert.equal(elements['#device-style'].value, 'minimal');
  // The custom theme: its seven colours shown, with the way back to Standard.
  assert.equal(elements['#device-theme'].value, 'custom');
  assert.equal(elements['#device-theme-ground'].value, '#000000');
  assert.equal(elements['#device-theme-accent'].value, '#ffb74d');
  assert.equal(elements['#device-theme-ground-row'].hidden, false);
  assert.equal(elements['#device-theme-dim-row'].hidden, false);
  assert.equal(elements['#device-theme-saver'].value, '#000000');
  assert.equal(elements['#device-theme-saver-row'].hidden, false);
  assert.equal(elements['#device-theme-source'].value, '#ffb74d');
  assert.equal(elements['#device-theme-source-row'].hidden, false);
  assert.equal(elements['#device-theme-reset-row'].hidden, false);
  /* The style chosen is the minimal one, so its theme is what the page shows:
     the classic block steps aside, and the minimal one's colours wait behind
     its own Custom. */
  assert.equal(elements['#device-theme-minimal'].hidden, false);
  assert.equal(elements['#device-theme-classic'].hidden, true);
  assert.equal(elements['#device-min-theme'].value, 'standard');
  assert.equal(elements['#device-min-theme-accent-row'].hidden, true);
  assert.equal(elements['#device-min-theme-reset-row'].hidden, true);
  assert.equal(elements['#device-volume-step'].value, '7');
  assert.equal(elements['#device-volume-step-value'].textContent, '7');
  assert.equal(elements['#device-volume-step'].min, '1');
  assert.equal(elements['#device-volume-step'].max, '20');
  assert.equal(elements['#device-brightness'].value, '45');
  assert.equal(elements['#device-brightness-value'].textContent, '45');
  // The slider stops where the encoder does, and the device says where.
  assert.equal(elements['#device-brightness'].min, '10');
  assert.equal(elements['#device-brightness'].max, '90');
  /* The screensaver's three rows, the same way: the mode is a choice, the
     wait is a number picked off the device's own list, and the idle level a
     slider with the device's own window. */
  assert.equal(elements['#device-screensaver'].value, 'clock');
  assert.equal(elements['#device-screensaver-after'].value, '120');
  assert.deepEqual(elements['#device-screensaver-after'].children.map((o) => o.value),
                   ['15', '30', '60', '120', '300', '600']);
  assert.equal(elements['#device-idle-brightness'].value, '15');
  assert.equal(elements['#device-idle-brightness-value'].textContent, '15');
  assert.equal(elements['#device-idle-brightness'].min, '5');
  assert.equal(elements['#device-idle-brightness'].max, '50');
  /* The wait and the idle level exist only while the screensaver is on, the
     way the device's own screen drops those rows: with the mode off there
     is nothing for them to mean. The fixture has the clock on. */
  assert.equal(elements['#device-screensaver-after-row'].hidden, false);
  assert.equal(elements['#device-idle-brightness-row'].hidden, false);
  /* A build without Yandex Music has no such row on its own screen either, so
     the switch goes away rather than sitting there changing nothing. The media
     server is built into this fixture, so its row stays and shows the state
     the device reported. */
  assert.equal(elements['#device-yandex-row'].hidden, true);
  assert.equal(elements['#device-dlna-row'].hidden, false);
  assert.equal(elements['#device-dlna'].checked, false);
  assert.equal(elements['#device-home-screen-row'].hidden, false);
  // The carousel's direction is the carousel's: the fixture's home is a list.
  assert.equal(elements['#device-feed-reverse-row'].hidden, true);
  // The fixture's board says nothing of waking from sleep: no power-cut switch.
  assert.equal(elements['#device-power-restore-row'].hidden, true);
  /* The Bluetooth block is on the page while the module answers, and the
     speaker beside its switch comes from its own endpoint: none chosen yet. */
  assert.equal(elements['#bt-output-block'].hidden, false);
  await settle();
  assert.equal(elements['#bt-chosen-name'].textContent, 'не выбрана');
  /* A scan: the line says "looking" from the click on, through the first
     answer (the module has not begun yet) and the polls while it runs, and
     only the poll that sees it over lets the list speak. Then a click saves
     the address and the name, and the chosen one is a known speaker with
     its mark and its own "forget" - the found row for it goes. */
  speakersReply = {...speakersReply, scanning: false, found: []};
  elements['#bt-scan'].emit('click');
  await settle();
  assert.ok(fetchCalls.some((call) => call.url === '/api/bt/speakers?scan=1'));
  assert.equal(elements['#bt-speakers-empty'].hidden, false);
  assert.ok(elements['#bt-speakers-empty'].textContent.startsWith('Ищем'));
  assert.equal(elements['#bt-scan'].disabled, true);
  assert.equal(elements['#bt-scan'].textContent, 'Ищем…');
  speakersReply = {...speakersReply, scanning: true};
  timers.filter((entry) => !entry.cleared && entry.delay === 1000).at(-1).callback();
  await settle();
  assert.ok(elements['#bt-speakers-empty'].textContent.startsWith('Ищем'));
  speakersReply = {...speakersReply, scanning: false,
                   found: [{address: '3D:AB:55:FA:58:FC', name: 'JBL Flip', rssi: -60},
                           {address: '01:02:03:04:05:06', name: '', rssi: -80}]};
  timers.filter((entry) => !entry.cleared && entry.delay === 1000).at(-1).callback();
  await settle();
  assert.equal(elements['#bt-speakers-empty'].hidden, true);
  assert.equal(elements['#bt-scan'].disabled, false);
  assert.equal(elements['#bt-scan'].textContent, 'Найти колонки');
  const speakerRows = elements['#bt-speakers'].children;
  assert.equal(speakerRows.length, 2);
  assert.equal(speakerRows[0].children[0].textContent, 'JBL Flip');
  assert.equal(speakerRows[1].children[0].textContent, 'без имени');
  speakerRows[0].children[0].emit('click');
  await settle();
  assert.deepEqual(speakerPosts[speakerPosts.length - 1], {address: '3D:AB:55:FA:58:FC', name: 'JBL Flip'});
  assert.equal(elements['#bt-chosen-name'].textContent, 'JBL Flip');
  const knownRows = elements['#bt-speakers'].children;
  assert.equal(knownRows.length, 2);
  assert.equal(knownRows[0].children[0].textContent, 'JBL Flip');
  assert.equal(knownRows[0].children[1].textContent, '✓');
  assert.equal(knownRows[0].children[2].textContent, 'Забыть');
  assert.equal(knownRows[1].children[0].textContent, 'без имени');
  /* Forgetting the chosen one: the row goes, the choice with it. */
  knownRows[0].children[2].emit('click');
  await settle();
  assert.deepEqual(speakerForgets, ['3D:AB:55:FA:58:FC']);
  assert.equal(elements['#bt-chosen-name'].textContent, 'не выбрана');
  // Still in the scan's list, as a find again - with its signal, no "forget".
  assert.equal(elements['#bt-speakers'].children.length, 2);
  assert.equal(elements['#bt-speakers'].children[0].children[0].textContent, 'JBL Flip');
  assert.ok(elements['#bt-speakers'].children[0].children[1].textContent.endsWith('dBm'));
  /* The phone has the module: the search button is off, the line beside
     the speaker says why, and a click starts nothing. */
  speakersReply = {...speakersReply, chosen: '3D:AB:55:FA:58:FC', chosen_name: 'JBL Flip', phone: true};
  elements['#bt-scan'].disabled = false;
  timers.filter((entry) => !entry.cleared && entry.delay === 1000).at(-1).callback();
  await settle();
  assert.equal(elements['#bt-scan'].disabled, true);
  assert.equal(elements['#bt-chosen-state'].textContent, '(модуль занят телефоном)');
  assert.equal(elements['#bt-speakers-empty'].hidden, false);
  const beforePhoneClick = fetchCalls.length;
  elements['#bt-scan'].emit('click');
  await settle();
  assert.equal(fetchCalls.length, beforePhoneClick);
  speakersReply = {...speakersReply, phone: false, chosen: '', chosen_name: ''};
  timers.filter((entry) => !entry.cleared && entry.delay === 4000).at(-1).callback();
  await settle();
  assert.equal(elements['#bt-scan'].disabled, false);

  /* The speaker comes and goes on its own, and no frame says so: the line is
     re-read every few seconds, so a speaker that reconnected while the page
     was open shows as connected without a reload. */
  speakersReply = {...speakersReply, chosen: '3D:AB:55:FA:58:FC', chosen_name: 'JBL Flip', connected: true};
  /* The scan's own poll is still pending from above; let it run out first,
     as it would on the device once the module reports the scan over. */
  timers.filter((entry) => !entry.cleared && entry.delay === 1000).at(-1).callback();
  await settle();
  const speakerRefresh = timers.filter((entry) => !entry.cleared && entry.delay === 4000).at(-1);
  assert.ok(speakerRefresh);
  const beforeSpeakerRefresh = fetchCalls.length;
  speakerRefresh.callback();
  await settle();
  assert.equal(fetchCalls.slice(beforeSpeakerRefresh).filter((call) => call.url === '/api/bt/speakers').length, 1);
  assert.equal(elements['#bt-chosen-state'].textContent, '(подключена)');
  assert.ok(timers.filter((entry) => !entry.cleared && entry.delay === 4000).length >= 2);

  settingsReply = {...settingsReply, autoplay: true};
  elements['#device-autoplay'].checked = true;
  elements['#device-autoplay'].emit('change');
  await settle();
  const settingsPost = fetchCalls
    .filter((call) => call.url === '/api/settings' && call.options &&
                      call.options.method === 'POST')
    .at(-1);
  assert.deepEqual(JSON.parse(settingsPost.options.body),
                   {field: 'autoplay', value: true});
  assert.equal(elements['#device-status'].textContent, 'Сохранено');
  assert.equal(elements['#device-autoplay'].disabled, false);

  // The external WS2812 strip is a separate setting: it is visible only on
  // builds with the driver, and brightness remains adjustable while it is off.
  assert.equal(elements['#device-ws2812-group'].hidden, false);
  assert.equal(elements['#device-ws2812-enabled'].checked, true);
  assert.equal(elements['#device-ws2812-brightness'].value, '40');
  assert.equal(elements['#device-ws2812-brightness-row'].hidden, false);
  elements['#device-ws2812-enabled'].checked = false;
  elements['#device-ws2812-enabled'].emit('change');
  await settle();
  assert.deepEqual(
    JSON.parse(fetchCalls.filter((call) => call.url === '/api/settings' && call.options &&
                                           call.options.method === 'POST')
      .at(-1).options.body),
    {field: 'ws2812_enabled', value: false});
  // The brightness slider posts one percentage after it is released.
  elements['#device-ws2812-brightness'].value = '65';
  elements['#device-ws2812-brightness'].emit('input');
  assert.equal(elements['#device-ws2812-brightness-value'].textContent, '65');
  elements['#device-ws2812-brightness'].emit('change');
  await settle();
  assert.deepEqual(
    JSON.parse(fetchCalls.filter((call) => call.url === '/api/settings' && call.options &&
                                           call.options.method === 'POST')
      .at(-1).options.body),
    {field: 'ws2812_brightness', value: 65});

  /* The sleep timer sits among the settings and is set like one, but it goes
     to its own endpoint: it is never written to the card, because what would
     be saved is a deadline. */
  assert.equal(elements['#sleep-select'].children.length, 7);
  assert.equal(elements['#sleep-select'].children[0].textContent, 'Выключен');
  assert.equal(elements['#sleep-select'].children[3].textContent, '45 мин');

  elements['#sleep-select'].value = '45';
  elements['#sleep-select'].emit('change');
  await settle();
  const sleepPost = fetchCalls.filter((call) => call.url === '/api/sleep-timer').at(-1);
  assert.equal(sleepPost.options.method, 'POST');
  assert.deepEqual(JSON.parse(sleepPost.options.body), {minutes: 45});
  assert.equal(elements['#device-status'].textContent, 'Сохранено');
  assert.equal(elements['#sleep-select'].disabled, false);

  /* The alarm. What the device answered is on the page: the time, the two
     days as pressed chips, the station by the number the device numbers it
     with, and the volume. */
  assert.equal(elements['#device-alarm'].checked, true);
  assert.equal(elements['#device-alarm-time'].value, '06:40');
  assert.equal(elements['#device-alarm-station'].value, '2');
  assert.equal(elements['#device-alarm-volume'].value, '25');
  assert.equal(elements['#device-alarm-volume-value'].textContent, '25');
  // Tuesday and Thursday - bits 2 and 4 - and nothing else.
  assert.equal(alarmDayByBit['2'].classList.values.has('is-on'), true);
  assert.equal(alarmDayByBit['4'].classList.values.has('is-on'), true);
  assert.equal(alarmDayByBit['1'].classList.values.has('is-on'), false);
  assert.equal(alarmDayByBit['0'].classList.values.has('is-on'), false);
  /* The picker is filled from the device's own catalogue, numbered from one
     the way the panel prints it - not from the playlist file, whose rows the
     browser would have to count itself. */
  assert.equal(elements['#device-alarm-station'].children.length, 3);
  assert.equal(elements['#device-alarm-station'].children[0].value, '1');
  assert.equal(elements['#device-alarm-station'].children[1].textContent, '2. Jazz FM');

  // Pressing a day sends the whole mask, since that is what the device stores.
  settingsReply = {...settingsReply, alarm_days: 0x54};
  alarmDayByBit['6'].emit('click');
  await settle();
  assert.deepEqual(
    JSON.parse(fetchCalls.filter((call) => call.url === '/api/settings' && call.options &&
                                           call.options.method === 'POST').at(-1).options.body),
    {field: 'alarm_days', value: 0x54});

  /* Down to one day, and then the rule: the last one standing cannot be
     turned off. An alarm switched on with no day to ring on looks armed and
     never goes off, so the click is refused here as well as in the firmware
     and nothing is sent. */
  settingsReply = {...settingsReply, alarm_days: 0x14};
  alarmDayByBit['6'].emit('click');
  await settle();
  settingsReply = {...settingsReply, alarm_days: 0x04};
  alarmDayByBit['4'].emit('click');
  await settle();
  assert.equal(alarmDayByBit['2'].classList.values.has('is-on'), true);
  const beforeLastDay = fetchCalls.length;
  alarmDayByBit['2'].emit('click');
  await settle();
  assert.equal(fetchCalls.length, beforeLastDay);
  assert.equal(alarmDayByBit['2'].classList.values.has('is-on'), true);
  assert.equal(elements['#device-status'].textContent, 'Нужен хотя бы один день');

  /* Switched off, the four rows go and the values stay: they are still on the
     card, and switching it back on has to bring them back as they were rather
     than at the defaults. */
  settingsReply = {...settingsReply, alarm_enabled: false};
  elements['#device-alarm'].checked = false;
  elements['#device-alarm'].emit('change');
  await settle();
  assert.equal(elements['#device-alarm-time-row'].hidden, true);
  assert.equal(elements['#device-alarm-days-row'].hidden, true);
  assert.equal(elements['#device-alarm-station-row'].hidden, true);
  assert.equal(elements['#device-alarm-volume-row'].hidden, true);
  assert.equal(elements['#device-alarm-time'].value, '06:40');
  assert.equal(elements['#device-alarm-station'].value, '2');
  assert.equal(elements['#device-alarm-volume'].value, '25');
  assert.equal(alarmDayByBit['2'].classList.values.has('is-on'), true);

  settingsReply = {...settingsReply, alarm_enabled: true};
  elements['#device-alarm'].checked = true;
  elements['#device-alarm'].emit('change');
  await settle();
  assert.equal(elements['#device-alarm-time-row'].hidden, false);
  assert.equal(elements['#device-alarm-days-row'].hidden, false);
  assert.equal(elements['#device-alarm-time'].value, '06:40');

  /* No tuner: the choice is the radio or the last source, and the radio's
     station. */
  assert.equal(elements['#device-alarm-source-row'].hidden, false);
  assert.equal(elements['#device-alarm-station-row'].hidden, false);
  assert.equal(elements['#device-alarm-fm-station-row'].hidden, true);
  assert.ok(!fetchCalls.some((call) => String(call.url).startsWith('/api/stations?source=fm')));

  /* The switch-off alarm: its own switch, and its time, days and note only
     while that is on - whatever the alarm itself is doing. */
  assert.equal(elements['#device-alarm-off-time-row'].hidden, true);
  assert.equal(elements['#device-alarm-off-days-row'].hidden, true);
  assert.equal(elements['#device-alarm-off-note'].hidden, true);
  settingsReply = {...settingsReply, alarm_off_enabled: true, alarm_off_time: '23:00',
                   alarm_off_days: 0x7f};
  elements['#device-alarm-off'].checked = true;
  elements['#device-alarm-off'].emit('change');
  await settle();
  const lastOffPost = () => JSON.parse(fetchCalls.filter(
    (call) => call.url === '/api/settings' && call.options &&
              call.options.method === 'POST').at(-1).options.body);
  assert.deepEqual(lastOffPost(), {field: 'alarm_off_enabled', value: true});
  assert.equal(elements['#device-alarm-off-time-row'].hidden, false);
  assert.equal(elements['#device-alarm-off-days-row'].hidden, false);
  assert.equal(elements['#device-alarm-off-note'].hidden, false);
  assert.equal(elements['#device-alarm-off-time'].value, '23:00');
  settingsReply = {...settingsReply, alarm_off_time: '22:30'};
  elements['#device-alarm-off-time'].value = '22:30';
  elements['#device-alarm-off-time'].emit('change');
  await settle();
  assert.deepEqual(lastOffPost(), {field: 'alarm_off_time', value: '22:30'});
  // Its days are its own: Saturday off here leaves the alarm's chips alone.
  settingsReply = {...settingsReply, alarm_off_days: 0x3f};
  alarmOffDayByBit['6'].emit('click');
  await settle();
  assert.deepEqual(lastOffPost(), {field: 'alarm_off_days', value: 0x3f});
  assert.equal(alarmOffDayByBit['6'].classList.values.has('is-on'), false);
  assert.equal(alarmDayByBit['2'].classList.values.has('is-on'), true);

  /* A tuner: the choice appears, and FM swaps the station row for the
     presets', filled from the device's own list. */
  settingsReply = {...settingsReply, available: {...settingsReply.available, fm: true},
                   alarm_source: 'fm', alarm_fm_station: 2};
  elements['#device-alarm-source'].value = 'fm';
  elements['#device-alarm-source'].emit('change');
  await settle();
  assert.deepEqual(
    JSON.parse(fetchCalls.filter((call) => call.url === '/api/settings' && call.options &&
                                           call.options.method === 'POST').at(-1).options.body),
    {field: 'alarm_source', value: 'fm'});
  assert.equal(elements['#device-alarm-source-row'].hidden, false);
  assert.equal(elements['#device-alarm-station-row'].hidden, true);
  assert.equal(elements['#device-alarm-fm-station-row'].hidden, false);
  assert.equal(elements['#device-alarm-fm-station'].children.length, 2);
  assert.equal(elements['#device-alarm-fm-station'].children[1].textContent, '2. 101.7 Джаз');
  assert.equal(elements['#device-alarm-fm-station'].value, '2');
  settingsReply = {...settingsReply, alarm_fm_station: 1};
  elements['#device-alarm-fm-station'].value = '1';
  elements['#device-alarm-fm-station'].emit('change');
  await settle();
  assert.deepEqual(
    JSON.parse(fetchCalls.filter((call) => call.url === '/api/settings' && call.options &&
                                           call.options.method === 'POST').at(-1).options.body),
    {field: 'alarm_fm_station', value: 1});
  // Back to the radio: its station again, as it was.
  settingsReply = {...settingsReply, alarm_source: 'radio'};
  elements['#device-alarm-source'].value = 'radio';
  elements['#device-alarm-source'].emit('change');
  await settle();
  assert.equal(elements['#device-alarm-station-row'].hidden, false);
  assert.equal(elements['#device-alarm-fm-station-row'].hidden, true);
  assert.equal(elements['#device-alarm-station'].value, '2');
  // The last source: no station row at all - it plays whatever was on.
  settingsReply = {...settingsReply, alarm_source: 'last'};
  elements['#device-alarm-source'].value = 'last';
  elements['#device-alarm-source'].emit('change');
  await settle();
  assert.deepEqual(
    JSON.parse(fetchCalls.filter((call) => call.url === '/api/settings' && call.options &&
                                           call.options.method === 'POST').at(-1).options.body),
    {field: 'alarm_source', value: 'last'});
  assert.equal(elements['#device-alarm-station-row'].hidden, true);
  assert.equal(elements['#device-alarm-fm-station-row'].hidden, true);
  settingsReply = {...settingsReply, alarm_source: 'radio'};
  elements['#device-alarm-source'].value = 'radio';
  elements['#device-alarm-source'].emit('change');
  await settle();

  /* A slider writes when it is let go, not while it is being dragged: the
     readout follows the handle on its own. Brightness is the page's only
     slider now - the volume left it, having a knob on the device and a
     control on the player page already. */
  const beforeDrag = fetchCalls.length;
  elements['#device-brightness'].value = '30';
  elements['#device-brightness'].emit('input');
  assert.equal(elements['#device-brightness-value'].textContent, '30');
  assert.equal(fetchCalls.length, beforeDrag);
  settingsReply = {...settingsReply, brightness: 30};
  elements['#device-brightness'].emit('change');
  await settle();
  assert.deepEqual(
    JSON.parse(fetchCalls.filter((call) => call.url === '/api/settings' &&
                                           call.options &&
                                           call.options.method === 'POST')
      .at(-1).options.body),
    {field: 'brightness', value: 30});

  // The encoder's step is a slider of the same kind: written when let go.
  const beforeStep = fetchCalls.length;
  elements['#device-volume-step'].value = '3';
  elements['#device-volume-step'].emit('input');
  assert.equal(elements['#device-volume-step-value'].textContent, '3');
  assert.equal(fetchCalls.length, beforeStep);
  settingsReply = {...settingsReply, volume_step: 3};
  elements['#device-volume-step'].emit('change');
  await settle();
  assert.deepEqual(
    JSON.parse(fetchCalls.filter((call) => call.url === '/api/settings' &&
                                           call.options &&
                                           call.options.method === 'POST')
      .at(-1).options.body),
    {field: 'volume_step', value: 3});


  /* A colour goes out when the picker closes, as the text the picker holds;
     the reset is one write of `true`. */
  elements['#device-theme-accent'].value = '#ff0000';
  elements['#device-theme-accent'].emit('input');
  elements['#device-theme-accent'].emit('change');
  await settle();
  const lastPost = () => JSON.parse(fetchCalls.filter((call) => call.url === '/api/settings' &&
                                                                 call.options &&
                                                                 call.options.method === 'POST')
    .at(-1).options.body);
  assert.deepEqual(lastOffPost(), {field: 'theme_accent', value: '#ff0000'});
  elements['#device-theme-reset'].emit('click');
  await settle();
  assert.deepEqual(lastOffPost(), {field: 'theme_reset', value: true});
  // Off Custom, the colours and the reset go - their values stay on the card.
  settingsReply = {...settingsReply, theme: 'contrast'};
  elements['#device-theme'].value = 'contrast';
  elements['#device-theme'].emit('change');
  await settle();
  assert.deepEqual(lastOffPost(), {field: 'theme', value: 'contrast'});
  assert.equal(elements['#device-theme-ground-row'].hidden, true);
  assert.equal(elements['#device-theme-reset-row'].hidden, true);
  // The minimal theme goes by its own fields.
  settingsReply = {...settingsReply, min_theme: 'custom'};
  elements['#device-min-theme'].value = 'custom';
  elements['#device-min-theme'].emit('change');
  await settle();
  assert.deepEqual(lastOffPost(), {field: 'min_theme', value: 'custom'});
  assert.equal(elements['#device-min-theme-station-row'].hidden, false);
  assert.equal(elements['#device-min-theme-reset-row'].hidden, false);
  elements['#device-min-theme-accent'].value = '#4fc3f7';
  elements['#device-min-theme-accent'].emit('input');
  elements['#device-min-theme-accent'].emit('change');
  await settle();
  assert.deepEqual(lastOffPost(), {field: 'min_theme_accent', value: '#4fc3f7'});
  assert.equal(elements['#device-min-theme-spectrum-row'].hidden, false);
  elements['#device-min-theme-spectrum'].value = '#33cc66';
  elements['#device-min-theme-spectrum'].emit('input');
  elements['#device-min-theme-spectrum'].emit('change');
  await settle();
  assert.deepEqual(lastOffPost(), {field: 'min_theme_spectrum', value: '#33cc66'});
  elements['#device-min-theme-reset'].emit('click');
  await settle();
  assert.deepEqual(lastOffPost(), {field: 'min_theme_reset', value: true});
  /* The style is drawn only at boot: a change asks first, and "Отмена" puts
     the list back without a write. */
  const stylePosts = () => fetchCalls.filter((call) => call.url === '/api/settings' &&
      call.options && call.options.method === 'POST' &&
      JSON.parse(call.options.body).field === 'style').length;
  const stylePostsBefore = stylePosts();
  elements['#device-style'].value = 'standard';
  elements['#device-style'].emit('change');
  await settle();
  assert.equal(elements['#style-dialog'].hidden, false);
  assert.equal(elements['#style-backdrop'].hidden, false);
  assert.equal(stylePosts(), stylePostsBefore);
  elements['#style-cancel'].emit('click');
  assert.equal(elements['#style-dialog'].hidden, true);
  assert.equal(elements['#device-style'].value, 'minimal');
  assert.equal(stylePosts(), stylePostsBefore);
  // The style goes by name, like the theme, and brings its theme back with it.
  settingsReply = {...settingsReply, style: 'standard'};
  elements['#device-style'].value = 'standard';
  elements['#device-style'].emit('change');
  await settle();
  elements['#style-restart'].emit('click');
  await settle();
  assert.equal(elements['#style-dialog'].hidden, true);
  assert.deepEqual(lastOffPost(), {field: 'style', value: 'standard'});
  // Saved, then the restart, then the page reloads once the device is back.
  assert.equal(fetchCalls.at(-1).url, '/api/restart');
  assert.equal(fetchCalls.at(-1).options.method, 'POST');
  assert.equal(elements['#device-status'].textContent, 'Перезагрузка…');
  const restartLook = timers.filter((timer) => timer.delay === 3000).at(-1);
  restartLook.callback();
  await settle();
  assert.equal(reloads, 1);
  assert.equal(elements['#device-theme-classic'].hidden, false);
  assert.equal(elements['#device-theme-minimal'].hidden, true);
  assert.equal(elements['#device-buffer-view-row'].hidden, false);

  /* The wait goes out as a number, the way the slider's value does, even
     though it is picked off a list: the device validates it against the same
     list and stores seconds, not a row. */
  settingsReply = {...settingsReply, screensaver_seconds: 300};
  elements['#device-screensaver-after'].value = '300';
  elements['#device-screensaver-after'].emit('change');
  await settle();
  assert.deepEqual(
    JSON.parse(fetchCalls.filter((call) => call.url === '/api/settings' &&
                                           call.options &&
                                           call.options.method === 'POST')
      .at(-1).options.body),
    {field: 'screensaver_seconds', value: 300});
  settingsReply = {...settingsReply, screensaver: 'dim'};
  elements['#device-screensaver'].value = 'dim';
  elements['#device-screensaver'].emit('change');
  await settle();
  assert.deepEqual(
    JSON.parse(fetchCalls.filter((call) => call.url === '/api/settings' &&
                                           call.options &&
                                           call.options.method === 'POST')
      .at(-1).options.body),
    {field: 'screensaver', value: 'dim'});
  settingsReply = {...settingsReply, screensaver: 'off'};
  elements['#device-screensaver'].value = 'off';
  elements['#device-screensaver'].emit('change');
  await settle();
  assert.equal(elements['#device-screensaver-after-row'].hidden, true);
  assert.equal(elements['#device-idle-brightness-row'].hidden, true);
  assert.equal(elements['#device-screensaver-when-row'].hidden, true);
  settingsReply = {...settingsReply, screensaver: 'blank'};
  elements['#device-screensaver'].value = 'blank';
  elements['#device-screensaver'].emit('change');
  await settle();
  assert.equal(elements['#device-screensaver-after-row'].hidden, false);
  assert.equal(elements['#device-idle-brightness-row'].hidden, false);
  assert.equal(elements['#device-screensaver-when-row'].hidden, false);
  // When it comes on is a word, like the mode.
  settingsReply = {...settingsReply, screensaver_when: 'idle'};
  elements['#device-screensaver-when'].value = 'idle';
  elements['#device-screensaver-when'].emit('change');
  await settle();
  assert.deepEqual(
    JSON.parse(fetchCalls.filter((call) => call.url === '/api/settings' &&
                                           call.options &&
                                           call.options.method === 'POST')
      .at(-1).options.body),
    {field: 'screensaver_when', value: 'idle'});
  // What the sleep timer ends in: a word too, and never hidden.
  settingsReply = {...settingsReply, timer_off: 'pause'};
  elements['#device-timer-off'].value = 'pause';
  elements['#device-timer-off'].emit('change');
  await settle();
  assert.deepEqual(
    JSON.parse(fetchCalls.filter((call) => call.url === '/api/settings' &&
                                           call.options &&
                                           call.options.method === 'POST')
      .at(-1).options.body),
    {field: 'timer_off', value: 'pause'});
  /* The carousel brings its direction switch with it, and the switch posts a
     bool like any other. */
  settingsReply = {...settingsReply, home_screen: 'feed'};
  elements['#device-home-screen'].value = 'feed';
  elements['#device-home-screen'].emit('change');
  await settle();
  assert.equal(elements['#device-feed-reverse-row'].hidden, false);
  assert.equal(elements['#device-feed-reverse'].checked, false);
  settingsReply = {...settingsReply, feed_reverse: true};
  elements['#device-feed-reverse'].checked = true;
  elements['#device-feed-reverse'].emit('change');
  await settle();
  assert.deepEqual(
    JSON.parse(fetchCalls.filter((call) => call.url === '/api/settings' &&
                                           call.options &&
                                           call.options.method === 'POST')
      .at(-1).options.body),
    {field: 'feed_reverse', value: true});
  assert.equal(elements['#device-feed-reverse'].checked, true);
  /* A board that can wake again offers the power-on choice. Asleep at every
     power-on only where something is sure to wake it: a receiver with no
     Power key set would leave a radio that never comes back. */
  const powerOptions = ['off', 'smart', 'sleep'].map((value) => ({value, disabled: false}));
  elements['#device-power-restore'].options = powerOptions;
  settingsReply = {...settingsReply,
                   available: {...settingsReply.available, sleep: true, sleep_at_power_on: false}};
  elements['#device-home-screen'].emit('change');
  await settle();
  assert.equal(elements['#device-power-restore-row'].hidden, false);
  assert.equal(elements['#device-power-restore'].value, 'off');
  assert.equal(powerOptions[2].disabled, true);
  assert.match(elements['#device-power-restore-note'].textContent, /недоступно/);
  settingsReply = {...settingsReply, available: {...settingsReply.available, sleep_at_power_on: true}};
  elements['#device-home-screen'].emit('change');
  await settle();
  assert.equal(powerOptions[2].disabled, false);
  settingsReply = {...settingsReply, power_restore: 'sleep'};
  elements['#device-power-restore'].value = 'sleep';
  elements['#device-power-restore'].emit('change');
  await settle();
  assert.deepEqual(
    JSON.parse(fetchCalls.filter((call) => call.url === '/api/settings' &&
                                           call.options &&
                                           call.options.method === 'POST')
      .at(-1).options.body),
    {field: 'power_restore', value: 'sleep'});
  assert.equal(elements['#device-power-restore'].value, 'sleep');
  settingsReply = {...settingsReply, power_restore: 'off',
                   available: {...settingsReply.available, sleep: false,
                               sleep_at_power_on: false}};
  /* The S/PDIF switch only on a board with the output, and a bool when it is
     there. */
  assert.equal(elements['#device-spdif-block'].hidden, true);
  settingsReply = {...settingsReply, available: {...settingsReply.available, spdif: true}};
  elements['#device-home-screen'].emit('change');
  await settle();
  assert.equal(elements['#device-spdif-block'].hidden, false);
  settingsReply = {...settingsReply, spdif_output: true};
  elements['#device-spdif-output'].checked = true;
  elements['#device-spdif-output'].emit('change');
  await settle();
  assert.deepEqual(
    JSON.parse(fetchCalls.filter((call) => call.url === '/api/settings' &&
                                           call.options &&
                                           call.options.method === 'POST')
      .at(-1).options.body),
    {field: 'spdif_output', value: true});
  settingsReply = {...settingsReply, spdif_output: false,
                   available: {...settingsReply.available, spdif: false}};
  /* The auto brightness switch only with a light sensor; on, the slider
     shows the sensor's level, reaches down to its 5 and cannot be moved. */
  assert.equal(elements['#device-auto-brightness-row'].hidden, true);
  settingsReply = {...settingsReply, available: {...settingsReply.available, light: true}};
  elements['#device-home-screen'].emit('change');
  await settle();
  assert.equal(elements['#device-auto-brightness-row'].hidden, false);
  assert.equal(elements['#device-brightness'].disabled, false);
  settingsReply = {...settingsReply, auto_brightness: true, brightness: 5};
  elements['#device-auto-brightness'].checked = true;
  elements['#device-auto-brightness'].emit('change');
  await settle();
  assert.deepEqual(
    JSON.parse(fetchCalls.filter((call) => call.url === '/api/settings' &&
                                           call.options &&
                                           call.options.method === 'POST')
      .at(-1).options.body),
    {field: 'auto_brightness', value: true});
  assert.equal(elements['#device-brightness'].disabled, true);
  assert.equal(elements['#device-brightness'].min, '5');
  assert.equal(elements['#device-brightness-value'].textContent, '5');
  // The idle level is the sensor's as well.
  assert.equal(elements['#device-idle-brightness-row'].hidden, true);
  settingsReply = {...settingsReply, auto_brightness: false, brightness: 50};
  elements['#device-auto-brightness'].checked = false;
  elements['#device-auto-brightness'].emit('change');
  await settle();
  assert.equal(elements['#device-brightness'].disabled, false);
  assert.notEqual(elements['#device-brightness'].min, '5');
  assert.equal(elements['#device-idle-brightness-row'].hidden,
               settingsReply.screensaver === 'off');
  settingsReply = {...settingsReply, available: {...settingsReply.available, light: false}};
  // A build with nowhere else to go has no carousel, whatever the card says.
  settingsReply = {...settingsReply, available: {...settingsReply.available, home_screen: false}};
  elements['#device-home-screen'].emit('change');
  await settle();
  assert.equal(elements['#device-feed-reverse-row'].hidden, true);
  settingsReply = {...settingsReply, home_screen: 'text', feed_reverse: false,
                   available: {...settingsReply.available, home_screen: true}};
  elements['#device-home-screen'].value = 'text';
  elements['#device-home-screen'].emit('change');
  await settle();

  /* A write the device refuses puts the control back to what it actually
     holds: a switch left showing a change that never landed is worse than no
     answer at all. */
  settingsPostFails = true;
  elements['#device-flip-vertical'].checked = true;
  elements['#device-flip-vertical'].emit('change');
  await settle();
  assert.equal(elements['#device-status'].textContent, 'Не удалось сохранить');
  assert.equal(elements['#device-status'].classList.values.has('is-error'), true);
  assert.equal(elements['#device-flip-vertical'].checked, false);
  // And the fields are usable again rather than left disabled by the failure.
  assert.equal(elements['#device-flip-vertical'].disabled, false);

  settingsPostFails = false;
  settingsReply = {...settingsReply, language: 'en'};
  elements['#device-language'].value = 'en';
  elements['#device-language'].emit('change');
  await settle();
  assert.deepEqual(
    JSON.parse(fetchCalls.filter((call) => call.url === '/api/settings' &&
                                           call.options &&
                                           call.options.method === 'POST')
      .at(-1).options.body),
    {field: 'language', value: 'en'});
  /* The page itself is now in English - which is the whole point of the
     switch, and what it did not do before: it used to relabel the device's
     screen and leave the browser in Russian. */
  assert.equal(elements['#device-status'].textContent, 'Saved');
  assert.equal(documentRef.documentElement.lang, 'en');

  // Back to Russian, which is the language the rest of this file is written in.
  settingsReply = {...settingsReply, language: 'ru'};
  elements['#device-language'].value = 'ru';
  elements['#device-language'].emit('change');
  await settle();
  assert.equal(documentRef.documentElement.lang, 'ru');
  assert.equal(elements['#device-status'].textContent, 'Сохранено');


  /* The other direction, which is what makes this a settings page and not a
     form: the knob and the buttons on the device move these values, and the
     socket is what says so. Nothing else could - settings.csv is eleven reads
     and there is no signal in it that anything has changed. */
  sendEvent(second, {
    type: 'settings.update', revision: 9,
    settings: {...settingsReply, brightness: 70, scroll: 'left', buffer_view: 'text'},
    /* The sleep timer rides in the same frame, which is how a timer set on
       the device - or in another browser - reaches this menu. */
    sleep: {minutes: 30},
  });
  assert.equal(elements['#sleep-select'].value, '30');
  assert.equal(elements['#device-brightness'].value, '70');
  assert.equal(elements['#device-brightness-value'].textContent, '70');
  assert.equal(elements['#device-scroll'].value, 'left');
  /* The buffer reading has the same two-way life as the rest: it is changed
     on the device screen as readily as here. */
  assert.equal(elements['#device-buffer-view'].value, 'text');

  // A push landing while a slider is held must not pull it out from under the
  // pointer; the next one is 250 ms away.
  elements['#device-brightness'].value = '55';
  elements['#device-brightness'].emit('input');
  assert.equal(elements['#device-brightness-value'].textContent, '55');
  sendEvent(second, {
    type: 'settings.update', revision: 10,
    settings: {...settingsReply, brightness: 15},
  });
  assert.equal(elements['#device-brightness'].value, '55');

  settingsReply = {...settingsReply, brightness: 55};
  elements['#device-brightness'].emit('change');
  await settle();
  assert.deepEqual(
    JSON.parse(fetchCalls.filter((call) => call.url === '/api/settings' &&
                                           call.options &&
                                           call.options.method === 'POST')
      .at(-1).options.body),
    {field: 'brightness', value: 55});
  assert.equal(elements['#device-brightness'].value, '55');

  // A stale revision is ignored here as it is everywhere else on the socket.
  sendEvent(second, {
    type: 'settings.update', revision: 4,
    settings: {...settingsReply, brightness: 90},
  });
  assert.equal(elements['#device-brightness'].value, '55');


  // Each saved network carries its own buttons, and which ones depends on where
  // it sits in the list and whether it is the one holding the connection.
  sendEvent(second, {
    type: 'wifi.update', revision: 30,
    wifi: {mode: 'sta_connected', active_ssid: 'other', ip: '192.168.1.11',
      save_pending: false, last_error: 0,
      saved: [{ssid: 'home', blocked: false}, {ssid: 'other', blocked: true}]},
  });
  const savedRows = elements['#saved-networks'].children;
  assert.equal(savedRows.length, 2);
  const labelsOf = (row) => row.children.map((child) => child.textContent);
  // The first row is the one the device tries first, and says so.
  assert.ok(labelsOf(savedRows[0]).includes('первая'));
  assert.ok(!labelsOf(savedRows[0]).includes('Сделать первой'));
  assert.ok(labelsOf(savedRows[1]).includes('Сделать первой'));
  assert.ok(labelsOf(savedRows[1]).includes('выключена до перезагрузки'));
  // Only the network carrying the connection can be disconnected from.
  assert.ok(!labelsOf(savedRows[0]).includes('Отключиться'));
  assert.ok(labelsOf(savedRows[1]).includes('Отключиться'));

  const buttonOf = (row, action) =>
    row.children.find((child) => child.dataset && child.dataset.action === action);

  // Forgetting is asked about first, and a "no" sends nothing at all.
  confirmAnswer = false;
  const sentBeforeForget = second.sent.length;
  buttonOf(savedRows[0], 'wifi.forget').emit('click');
  assert.equal(second.sent.length, sentBeforeForget);
  assert.match(confirmCalls.at(-1), /Забыть сеть «home»/);
  // It is not the active network, so nothing is promised about this page.
  assert.ok(!/эта страница/.test(confirmCalls.at(-1)));

  confirmAnswer = true;
  buttonOf(savedRows[0], 'wifi.forget').emit('click');
  assert.deepEqual(JSON.parse(second.sent.at(-1)),
    {type: 'command', id: 'settings-3', action: 'wifi.forget', ssid: 'home'});
  // One at a time: the device runs them serially anyway.
  const sentAfterForget = second.sent.length;
  buttonOf(savedRows[1], 'wifi.forget').emit('click');
  assert.equal(second.sent.length, sentAfterForget);
  /* The acknowledgement only says the command was queued: the work runs on the
     device afterwards, and a name that is no longer saved is refused there
     with nothing sent back. So "Готово" waits for the list to prove it. */
  sendEvent(second, {type: 'command.result', id: 'settings-3', ok: true});
  assert.equal(elements['#wifi-status'].textContent, 'Выполняем…');
  sendEvent(second, {
    type: 'wifi.update', revision: 33,
    wifi: {mode: 'sta_connected', active_ssid: 'other', ip: '192.168.1.11',
      save_pending: false, last_error: 0, saved: [{ssid: 'other', blocked: true}]},
  });
  assert.equal(elements['#wifi-status'].textContent, 'Готово');

  // A device that never carries it out says so on a timer rather than leaving
  // the page reporting work that did not happen.
  const rowsAfterForget = elements['#saved-networks'].children;
  buttonOf(rowsAfterForget[0], 'wifi.forget').emit('click');
  sendEvent(second, {type: 'command.result', id: 'settings-4', ok: true});
  const editTimeout = timers.filter((entry) => !entry.cleared && entry.delay === 5000).at(-1);
  editTimeout.cleared = true;
  editTimeout.callback();
  assert.equal(elements['#wifi-status'].textContent, 'Устройство не выполнило команду');

  // Disconnecting warns that it takes this page down, and names no network: the
  // device knows which one is carrying the connection.
  sendEvent(second, {
    type: 'wifi.update', revision: 34,
    wifi: {mode: 'sta_connected', active_ssid: 'other', ip: '192.168.1.11',
      save_pending: false, last_error: 0,
      saved: [{ssid: 'home', blocked: false}, {ssid: 'other', blocked: false}]},
  });
  const rows2 = elements['#saved-networks'].children;
  buttonOf(rows2[1], 'wifi.disconnect').emit('click');
  assert.match(confirmCalls.at(-1), /Отключиться от сети «other»/);
  assert.match(confirmCalls.at(-1), /эта страница перестанет отвечать/);
  assert.deepEqual(JSON.parse(second.sent.at(-1)),
    {type: 'command', id: 'settings-5', action: 'wifi.disconnect'});
  sendEvent(second, {type: 'command.result', id: 'settings-5', ok: true});
  // Switched off is what proves it landed, the same way a missing row proves a
  // forget did.
  sendEvent(second, {
    type: 'wifi.update', revision: 35,
    wifi: {mode: 'sta_connected', active_ssid: 'other', ip: '192.168.1.11',
      save_pending: false, last_error: 0,
      saved: [{ssid: 'home', blocked: false}, {ssid: 'other', blocked: true}]},
  });
  assert.equal(elements['#wifi-status'].textContent, 'Готово');

  // Reordering changes nothing that needs undoing, so it just happens.
  const confirmsBeforePriority = confirmCalls.length;
  buttonOf(elements['#saved-networks'].children[1], 'wifi.prioritize').emit('click');
  assert.equal(confirmCalls.length, confirmsBeforePriority);
  assert.deepEqual(JSON.parse(second.sent.at(-1)),
    {type: 'command', id: 'settings-6', action: 'wifi.prioritize', ssid: 'other'});
  sendEvent(second, {type: 'command.result', id: 'settings-6', ok: false, error: 'Занято'});
  assert.equal(elements['#wifi-status'].textContent, 'Занято');

  // A sixth network is something the visitor can act on, unlike a failed write.
  sendEvent(second, {
    type: 'wifi.update', revision: 36,
    wifi: {mode: 'sta_connected', active_ssid: 'other', ip: '192.168.1.11',
      save_pending: false, last_error: 257,
      saved: [{ssid: 'home', blocked: false}]},
  });
  assert.match(elements['#wifi-status'].textContent, /максимум 5 сетей/);

  // With no network at all the way in is the list of what is around, so the
  // page asks for it itself rather than waiting to be told to.
  scanReply = {state: 'done', networks: [
    {ssid: 'neighbour', rssi: -42, secure: true},
    {ssid: 'cafe', rssi: -81, secure: false},
  ]};
  sendEvent(second, {
    type: 'wifi.update', revision: 37,
    wifi: {mode: 'ap_setup', active_ssid: 'jradio-1A2B', ip: '192.168.4.1',
      save_pending: false, last_error: 0, saved: []},
  });
  assert.equal(elements['#wifi-scan-block'].hidden, false);
  // Nothing for it to open that the list has not already opened.
  assert.equal(elements['#wifi-add'].hidden, true);
  await settle();
  assert.ok(fetchCalls.some((call) => call.url === '/api/wifi-scan' &&
                                      call.options && call.options.method === 'POST'));
  const scanTimer = timers.filter((entry) => !entry.cleared && entry.delay === 700).at(-1);
  scanTimer.cleared = true;
  scanTimer.callback();
  await settle();
  const scanRows = elements['#scan-networks'].children;
  // Two networks, strongest first as the device sorted them, plus the way in
  // for a network that never announces itself.
  assert.equal(scanRows.length, 3);
  assert.equal(scanRows[0].children[0].textContent, 'neighbour');
  assert.match(scanRows[0].children[1].textContent, /-42 dBm/);
  assert.match(scanRows[1].children[1].textContent, /-81 dBm/);
  assert.ok(scanRows[1].children.some((child) => child.textContent === 'без пароля'));
  assert.equal(scanRows[2].children[0].textContent, 'Другая сеть…');

  // Picking one off the list means the name is shown, not typed.
  scanRows[0].children[0].emit('click');
  assert.equal(elements['#wifi-form'].hidden, false);
  assert.equal(elements['#wifi-chosen-name'].textContent, 'neighbour');
  assert.equal(elements['#wifi-ssid-row'].hidden, true);
  elements['#wifi-password'].value = 'letmein';
  elements['#wifi-form'].emit('submit');
  assert.deepEqual(JSON.parse(second.sent.at(-1)),
    {type: 'command', id: 'settings-7', action: 'wifi.save',
     ssid: 'neighbour', password: 'letmein'});

  // A hidden network is reached by typing, which is what the last row is for.
  scanRows[2].children[0].emit('click');
  assert.equal(elements['#wifi-ssid-row'].hidden, false);
  assert.equal(elements['#wifi-chosen'].hidden, true);

  // The About card. Its whole reason for existing is the case where the two
  // halves disagree, so that is what the reply above sets up.
  assert.ok(fetchCalls.some((call) => call.url === '/api/about'));
  assert.equal(elements['#about-firmware'].textContent, 'v1.2.0');
  assert.equal(elements['#about-built'].textContent, 'Sep  6 2026');
  assert.equal(elements['#about-web'].textContent, 'v1.1.0');
  assert.equal(elements['#about-idf'].textContent, 'v5.5.5');
  assert.equal(elements['#about-notice'].hidden, false);
  // No module answered: no line for it at all, rather than "unknown".
  assert.equal(elements['#about-module'].hidden, true);
  assert.equal(elements['#about-module-label'].hidden, true);
  // The address is the device's answer, not a string written into the page,
  // and it is offered as something to write to.
  assert.equal(elements['#about-author'].textContent, 'someone@example.com');
  assert.equal(elements['#about-author'].href, 'mailto:someone@example.com');

  // Agreement is the quiet case; a module that answers gets its line.
  aboutReply = {
    firmware: {version: 'v1.2.0', built: 'Sep  6 2026', present: true},
    web: {version: 'v1.2.0', built: '2026-09-06', present: true},
    idf: 'v5.5.5', matched: true, author: 'someone@example.com',
    module: {present: true, version: '1.0.0'},
  };
  await reload();
  assert.equal(elements['#about-web'].textContent, 'v1.2.0');
  assert.equal(elements['#about-notice'].hidden, true);
  assert.equal(elements['#about-module'].hidden, false);
  assert.equal(elements['#about-module'].textContent, '1.0.0');

  // A web half the device could not read says so, and does *not* raise the
  // mismatch notice: an image flashed before the stamp existed is old, not
  // mismatched, and crying wolf there would teach the reader to ignore it.
  aboutReply = {
    firmware: {version: 'v1.2.0', built: 'Sep  6 2026', present: true},
    web: {version: '', built: '', present: false},
    idf: 'v5.5.5', matched: false, author: 'someone@example.com',
  };
  await reload();
  assert.equal(elements['#about-web'].textContent, 'неизвестно');
  assert.equal(elements['#about-notice'].hidden, true);

  /* The clock. The zone menu is built from what the device sent, not from the
     markup: the list lives in the firmware, and a page carrying its own copy
     would offer a zone the device cannot translate the day one is added. */
  assert.equal(elements['#device-timezone'].children.length, 2);
  assert.equal(elements['#device-timezone'].children[0].value, 'europe/moscow');
  assert.equal(elements['#device-timezone'].children[1].textContent, 'Екатеринбург (UTC+5)');
  assert.equal(elements['#device-timezone'].value, 'asia/yekaterinburg');
  assert.equal(elements['#device-ntp'].value, 'ntp.example.lan');

  elements['#device-timezone'].value = 'europe/moscow';
  elements['#device-timezone'].emit('change');
  await settle();
  assert.deepEqual(JSON.parse(fetchCalls.at(-1).options.body),
                   {field: 'timezone', value: 'europe/moscow'});

  /* Typing is not saving: a write per keystroke would put a dozen half-typed
     host names on the card, each one a flash erase. */
  const beforeTyping = fetchCalls.length;
  elements['#device-ntp'].value = 'ntp.example.l';
  elements['#device-ntp'].emit('input');
  await settle();
  assert.equal(fetchCalls.length, beforeTyping);

  /* And the field being typed into is not overwritten by an answer arriving
     underneath it. */
  sendEvent(first, {
    type: 'settings.update', revision: 20,
    settings: Object.assign({}, settingsReply, {volume: 71}),
  });
  assert.equal(elements['#device-ntp'].value, 'ntp.example.l');

  elements['#device-ntp'].value = '  time.cloudflare.com  ';
  elements['#device-ntp'].emit('change');
  await settle();
  // Trimmed on the way out: a host name with a space at either end resolves
  // to nothing, and the space is a typo rather than a choice.
  assert.deepEqual(JSON.parse(fetchCalls.at(-1).options.body),
                   {field: 'ntp_server', value: 'time.cloudflare.com'});

  /* The device's name: empty on the card, so the field is empty and the
     built-in name stands in as its placeholder; typed, it is sent trimmed.
     The note names Bluetooth only on a board with the module - this one. */
  assert.ok(elements['#device-name-note'].textContent.includes('Bluetooth'));
  assert.equal(elements['#device-name'].value, '');
  assert.equal(elements['#device-name'].placeholder, 'jradio-B670');
  elements['#device-name'].value = ' Кухня ';
  elements['#device-name'].emit('change');
  await settle();
  assert.deepEqual(JSON.parse(fetchCalls.at(-1).options.body),
                   {field: 'device_name', value: 'Кухня'});

  /* The weather. Off on this device, so the key row and the reading are both
     out of the way, and the coordinates show what the card holds. */
  assert.equal(elements['#device-weather'].value, 'off');
  assert.equal(elements['#device-weather-latitude'].value, '55.75');
  assert.equal(elements['#device-weather-longitude'].value, '37.62');
  assert.equal(elements['#device-weather-key-row'].hidden, true);
  assert.equal(elements['#device-weather-now-row'].hidden, true);

  /* The weather screen is not on offer while the weather is off, and comes
     back with a service. */
  const saverOptions = ['off', 'dim', 'blank', 'clock', 'clock_still', 'weather'].map((value) => {
    const option = new Element();
    option.value = value;
    return option;
  });
  elements['#device-screensaver'].options = saverOptions;
  await refreshSettings();
  assert.equal(saverOptions[5].disabled, true);
  assert.equal(saverOptions[3].disabled, false);
  assert.equal(saverOptions[4].disabled, false);

  /* Choosing the service that wants a key brings the key row out, and the
     device says there is no key yet. The field carries nothing: the device
     never sends a key back, only whether it has one. */
  settingsReply = {...settingsReply, weather: 'openweathermap', weather_state: 'no_key'};
  elements['#device-weather'].value = 'openweathermap';
  elements['#device-weather'].emit('change');
  await settle();
  assert.deepEqual(JSON.parse(fetchCalls.at(-1).options.body),
                   {field: 'weather', value: 'openweathermap'});
  assert.equal(elements['#device-weather-key-row'].hidden, false);
  assert.equal(elements['#device-weather-key'].value, '');
  assert.equal(elements['#device-weather-key'].placeholder, 'не задан');
  assert.equal(elements['#device-weather-now-row'].hidden, false);
  assert.equal(elements['#device-weather-now'].textContent, 'нет ключа');
  assert.equal(saverOptions[5].disabled, false);

  /* The key goes out as its own field and comes back as a state, never as
     itself; the field is emptied once the device has it. */
  settingsReply = {...settingsReply, openweathermap_key_set: true, weather_state: 'waiting'};
  elements['#device-weather-key'].value = ' 0123456789abcdef0123456789abcdef ';
  elements['#device-weather-key'].emit('change');
  await settle();
  assert.deepEqual(JSON.parse(fetchCalls.at(-1).options.body),
                   {field: 'openweathermap_key', value: '0123456789abcdef0123456789abcdef'});
  assert.equal(elements['#device-weather-key'].value, '');
  assert.equal(elements['#device-weather-key'].placeholder, 'задан');
  assert.equal(elements['#device-weather-now'].textContent, 'ожидание ответа…');
  /* "Waiting" asks again on its own a few seconds later, so the line does not
     say so until somebody reloads. */
  const waitingRefresh = timers.at(-1);
  assert.equal(waitingRefresh.delay, 5000);
  const beforeRefresh = fetchCalls.length;
  settingsReply = {...settingsReply, weather_state: 'ok', weather_http_status: 200,
                   weather_report: {temperature: 13, icon: 'partly_cloudy_night'}};
  waitingRefresh.callback();
  await settle();
  assert.equal(fetchCalls.length, beforeRefresh + 1);
  assert.equal(elements['#device-weather-now'].textContent, '+13°, переменная облачность');
  assert.equal(elements['#device-weather-now'].classList.values.has('is-ok'), true);

  /* A refused key is said as such, not as a number. And a service that is
     simply down says which number it answered. */
  settingsReply = {...settingsReply, weather_state: 'failed', weather_http_status: 401,
                   weather_report: null};
  await refreshSettings();
  assert.equal(elements['#device-weather-now'].textContent, 'ключ не принят');
  assert.equal(elements['#device-weather-now'].classList.values.has('is-ok'), false);
  settingsReply = {...settingsReply, weather: 'wttr', weather_http_status: 503};
  await refreshSettings();
  assert.equal(elements['#device-weather-now'].textContent, 'сервис ответил 503');
  assert.equal(elements['#device-weather-key-row'].hidden, true);
  /* Below zero the sign is the reading's own; zero has none. */
  settingsReply = {...settingsReply, weather_state: 'ok', weather_http_status: 200,
                   weather_report: {temperature: -7, icon: 'snow'}};
  await refreshSettings();
  assert.equal(elements['#device-weather-now'].textContent, '-7°, снег');
  settingsReply = {...settingsReply, weather_report: {temperature: 0, icon: 'none'}};
  await refreshSettings();
  assert.equal(elements['#device-weather-now'].textContent, '0°');

  /* A live update over the socket carries the service but not the state, and
     leaves the line alone rather than blanking it. */
  sendEvent(second, {
    type: 'settings.update', revision: 40,
    settings: {...settingsReply, weather: 'open_meteo'},
  });
  assert.equal(elements['#device-weather'].value, 'open_meteo');
  assert.equal(elements['#device-weather-now'].textContent, '0°');

  /* Off takes the line away with it. */
  settingsReply = {...settingsReply, weather: 'off', weather_state: 'off', weather_report: null};
  await refreshSettings();
  assert.equal(elements['#device-weather-now-row'].hidden, true);
  assert.equal(saverOptions[5].disabled, true);

  /* Backup and restore. Nothing is chosen yet, so there is nothing to send -
     a Restore button that is live before a file is picked is a click that
     reaches the device with an empty body. */
  assert.equal(elements['#backup-restore'].disabled, true);

  const archive = {name: 'jradio-20260908.zip'};
  elements['#backup-file'].files = [archive];
  elements['#backup-file'].emit('change');
  assert.equal(elements['#backup-restore'].disabled, false);
  assert.equal(elements['#backup-status'].textContent, 'Выбран файл: jradio-20260908.zip');

  // Answering no to the question leaves the device alone.
  confirmAnswer = false;
  const beforeRefusal = fetchCalls.length;
  elements['#backup-restore'].emit('click');
  await settle();
  assert.equal(fetchCalls.length, beforeRefusal);
  assert.equal(confirmCalls.at(-1).includes('jradio-20260908.zip'), true);

  confirmAnswer = true;
  elements['#backup-restore'].emit('click');
  await settle();
  const restoreCall = fetchCalls.at(-1);
  // The name travels in the query: a single file is recognised by it, and an
  // archive would otherwise arrive with nothing to call it.
  assert.equal(restoreCall.url, '/api/restore?name=jradio-20260908.zip');
  assert.equal(restoreCall.options.method, 'POST');
  assert.equal(restoreCall.options.body, archive);
  assert.equal(elements['#backup-status'].textContent,
               'Восстановлено: wifi.json, settings.csv. Устройство перезагружается…');
  assert.equal(elements['#backup-status'].classList.values.has('is-success'), true);
  /* Cleared afterwards: the same file sent again after the reboot would put
     back settings that were deliberately changed in between. */
  assert.equal(elements['#backup-file'].value, '');
  assert.equal(elements['#backup-restore'].disabled, true);

  // A file the device wrote but cannot read back is not a success.
  elements['#backup-file'].files = [{name: 'wifi.json'}];
  elements['#backup-file'].emit('change');
  restoreReply = {restored: ['wifi.json'], warnings: ['wifi.json'], reboot: true};
  elements['#backup-restore'].emit('click');
  await settle();
  assert.equal(fetchCalls.at(-1).url, '/api/restore?name=wifi.json');
  assert.equal(elements['#backup-status'].textContent.includes('не смогло прочитать'), true);
  assert.equal(elements['#backup-status'].classList.values.has('is-error'), true);

  /* A refusal is said in Russian, by code: matching on the device's English
     sentence would leave the page blank the day one of them is reworded. */
  elements['#backup-file'].files = [{name: 'explorer.zip'}];
  elements['#backup-file'].emit('change');
  restoreOk = false;
  restoreReply = {error: 'compressed'};
  elements['#backup-restore'].emit('click');
  await settle();
  assert.equal(elements['#backup-status'].textContent.startsWith('Архив упакован способом'), true);
  assert.equal(elements['#backup-status'].classList.values.has('is-error'), true);
  // The choice survives a refusal, so the same file can be sent again.
  assert.equal(elements['#backup-restore'].disabled, false);

  // A code this page has never heard of still says something.
  restoreReply = {error: 'something-new'};
  elements['#backup-restore'].emit('click');
  await settle();
  assert.equal(elements['#backup-status'].textContent, 'Устройство не приняло файл');

  // And a device that vanished mid-upload is not silence either.
  restoreFetchFails = true;
  elements['#backup-restore'].emit('click');
  await settle();
  assert.equal(elements['#backup-status'].textContent, 'Не удалось отправить файл');
  restoreFetchFails = false;
  restoreOk = true;

  /* The other direction, which is what makes this one switch rather than two:
     the language turned on the device's own screen arrives over the socket and
     relabels this page. Revisions well past anything above, since a stale one
     is ignored by design. */
  assert.equal(documentRef.documentElement.lang, 'ru');
  sendEvent(second, {
    type: 'settings.update', revision: 90,
    settings: {...settingsReply, language: 'en'},
  });
  assert.equal(documentRef.documentElement.lang, 'en');
  assert.equal(elements['#device-language'].value, 'en');
  /* The account card too, and this is the trap it guards: its status words
     used to be frozen into a lookup table when the page loaded, so the first
     language the page ever saw was the one it kept for ever. */
  await settle();
  /* Whatever the card is saying at this point, it is saying it in English -
     which it could not before: its words were frozen into a lookup table when
     the page loaded, so the first language the page ever saw was the one it
     kept for ever. (The device is unreachable here, from a test above, so what
     it says is the failure line.) */
  assert.equal(elements['#yandex-status'].textContent, 'No connection to the device');
  sendEvent(second, {
    type: 'settings.update', revision: 91,
    settings: {...settingsReply, language: 'ru'},
  });
  assert.equal(documentRef.documentElement.lang, 'ru');

  /* The page folds away into five headings, which is what makes it a page a
     phone can hold: the markup arrives with the device section open and the
     rest as one line each. */
  assert.equal(section.device.body.hidden, false);
  assert.equal(section.wifi.body.hidden, true);
  assert.equal(section.device.toggle.getAttribute('aria-expanded'), 'true');
  assert.equal(section.about.toggle.getAttribute('aria-expanded'), 'false');

  // Opening one folds whatever was open: never two at a time.
  section.wifi.toggle.emit('click');
  assert.equal(section.wifi.body.hidden, false);
  assert.equal(section.device.body.hidden, true);
  assert.equal(section.device.classList.values.has('is-collapsed'), true);
  assert.equal(section.wifi.classList.values.has('is-collapsed'), false);
  assert.equal(SECTION_NAMES.filter((name) => !section[name].body.hidden).length, 1);
  assert.equal(section.device.toggle.getAttribute('aria-expanded'), 'false');
  assert.equal(section.wifi.toggle.getAttribute('aria-expanded'), 'true');

  // Tapping the open one folds it: "none of these" has to be sayable, or
  // something is always eating half the screen.
  section.wifi.toggle.emit('click');
  assert.equal(section.wifi.body.hidden, true);
  assert.equal(SECTION_NAMES.some((name) => !section[name].body.hidden), false);

  /* A screen with room for the two columns shows the lot, as it always has:
     the fold is an answer to a phone, and clicking a heading there does
     nothing. */
  section.about.toggle.emit('click');
  resize(false);
  assert.equal(SECTION_NAMES.every((name) => !section[name].body.hidden), true);
  assert.equal(section.device.toggle.getAttribute('tabindex'), '-1');
  section.wifi.toggle.emit('click');
  assert.equal(SECTION_NAMES.every((name) => !section[name].body.hidden), true);
  // Turned back on its side, the phone folds again around what was open.
  resize(true);
  assert.equal(SECTION_NAMES.filter((name) => !section[name].body.hidden).join(), 'about');
  assert.equal(section.about.toggle.getAttribute('tabindex'), '0');

  /* The remote's card is a doorway to its own page, and only a board with a
     receiver has one: the card stays hidden until a frame says so, and the
     table itself is never fetched here. */
  const remoteCard = elements['#remote-card'];
  assert.equal(remoteCard.hidden, true);
  const remoteFetchesBefore = remoteFetches;
  sendEvent(second, {
    type: 'settings.update', revision: 120,
    settings: {...settingsReply, available: {...settingsReply.available, remote: true},
               remote_learning: null, remote_revision: 0},
  });
  await settle();
  assert.equal(remoteCard.hidden, false);
  assert.equal(remoteFetches, remoteFetchesBefore);
  sendEvent(second, {
    type: 'settings.update', revision: 121,
    settings: {...settingsReply, available: {...settingsReply.available, remote: false}},
  });
  assert.equal(remoteCard.hidden, true);
  assert.equal(remoteLearns.length, 0);

  /* And the choice outlives the load, so a device that reboots after a restore
     comes back with the section that was being worked in. */
  section.yandex.toggle.emit('click');
  assert.equal(store['jradio.settings.section'], 'yandex');
  for (const card of sectionCards) {
    card.body.hidden = false;
    card.classList.remove('is-collapsed');
    card.toggle.listeners = {};
  }
  vm.runInContext(fs.readFileSync('data/www/settings.js', 'utf8'), context);
  assert.equal(section.yandex.body.hidden, false);
  assert.equal(section.device.body.hidden, true);

  console.log('web settings tests passed');
})().catch((error) => {
  console.error(error);
  process.exit(1);
});
