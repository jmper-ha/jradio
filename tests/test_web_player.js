'use strict';

const assert = require('assert');
const fs = require('fs');
const vm = require('vm');

let documentRef;

class ClassList {
  constructor() {
    this.values = new Set();
  }

  add(...names) {
    names.forEach((name) => this.values.add(name));
  }

  remove(...names) {
    names.forEach((name) => this.values.delete(name));
  }

  toggle(name, force) {
    const enabled = force === undefined ? !this.values.has(name) : force;
    if (enabled) this.values.add(name);
    else this.values.delete(name);
    return enabled;
  }

  contains(name) {
    return this.values.has(name);
  }
}

class Element {
  constructor(tag = 'div') {
    this.tagName = tag.toUpperCase();
    this.children = [];
    this.dataset = {};
    this.classList = new ClassList();
    this.listeners = {};
    this.attributes = {};
    this.textContent = '';
    this.hidden = false;
    this.disabled = false;
    this.scrollTop = 0;
    /* setProperty is needed as much as plain assignment: the player bar paints
       its own --played variable through it. */
    this.style = {
      setProperty(name, value) { this[name] = value; },
    };
    this.value = '';
  }

  append(...items) {
    this.children.push(...items);
  }

  replaceChildren(...items) {
    this.children = [...items];
  }

  addEventListener(type, callback) {
    (this.listeners[type] ||= []).push(callback);
  }

  emit(type, event = {}) {
    for (const callback of this.listeners[type] || []) callback(event);
  }

  setAttribute(name, value) {
    this.attributes[name] = String(value);
  }

  removeAttribute(name) {
    delete this.attributes[name];
  }

  contains(target) {
    return this === target || this.children.some((item) =>
      typeof item.contains === 'function' && item.contains(target));
  }

  getBoundingClientRect() {
    return {top: 60, bottom: 90, left: 700, right: 730, width: 30, height: 30};
  }

  get offsetWidth() {
    return 340;
  }

  get offsetHeight() {
    return 560;
  }

  focus() {
    documentRef.activeElement = this;
  }

  querySelectorAll(selector) {
    return walk(this).filter((item) => matches(item, selector));
  }
}

const ids = [
  'socket-state', 'playlist-link', 'source-tabs', 'mode-label', 'playback-state',
  'track-title', 'track-artist', 'track-context', 'play-toggle', 'next-track',
  'like-track', 'dislike-track', 'previous-item', 'next-item',
  'track-cover', 'track-progress', 'track-elapsed', 'track-total',
  'progress-rail', 'progress-fill', 'progress-seek',
  'volume-control', 'volume-input', 'volume-value',
  'sleep-timer', 'sleep-remaining', 'alarm-row', 'alarm-label', 'alarm-days',
  'stream-meta', 'player-error', 'command-status', 'media-list',
  'list-title', 'list-count', 'list-items', 'list-empty', 'list-offline', 'list-loading', 'list-loading-text', 'list-search',
  'player-bar', 'player-expand',
  'tone-open', 'tone-panel', 'tone-backdrop', 'tone-close', 'tone-bass', 'tone-treble',
  'tone-bass-value', 'tone-treble-value', 'tone-balance', 'tone-balance-value',
  'tone-loudness-treble-row', 'tone-loudness-treble',
  'tone-reset', 'tone-level', 'tone-level-status', 'tone-nudge-row', 'tone-nudge', 'tone-nudge-value',
];
const buttonIds = new Set([
  'play-toggle', 'next-track', 'like-track', 'dislike-track', 'previous-item',
  'next-item',
]);
const elements = Object.fromEntries(ids.map((id) => [
  `#${id}`,
  new Element(buttonIds.has(id) ? 'button' : 'div'),
]));
// The four loudness buttons, found by their data-loudness.
const loudnessButtons = ['off', 'weak', 'medium', 'strong'].map((name) => {
  const button = new Element('button');
  button.dataset.loudness = name;
  return button;
});
const body = new Element('body');
body.append(...Object.values(elements), ...loudnessButtons);

function walk(root) {
  return (root.children || []).flatMap((item) => [item, ...walk(item)]);
}

function matches(item, selector) {
  return selector.split(',').some((part) => {
    const value = part.trim();
    if (value === '#play-toggle') return item === elements['#play-toggle'];
    if (value === 'button[data-command]') {
      return item.tagName === 'BUTTON' && item.dataset.command !== undefined;
    }
    if (value === 'button[data-source]') {
      return item.tagName === 'BUTTON' && item.dataset.source !== undefined;
    }
    if (value === '[data-loudness]') return item.dataset.loudness !== undefined;
    if (value === 'button[data-index]') {
      return item.tagName === 'BUTTON' && item.dataset.index !== undefined;
    }
    return false;
  });
}

documentRef = {
  activeElement: null,
  /* The i18n pass walks the markup for `data-i18n` attributes, which this fake
     DOM has none of - the page's elements are built here rather than parsed
     from index.html. It finds nothing and leaves the rest alone, which is the
     right answer: what the tests below check is the text this page writes
     itself. */
  documentElement: {lang: 'ru'},
  querySelector: (selector) => elements[selector],
  querySelectorAll: (selector) => [body, ...walk(body)]
    .filter((item) => matches(item, selector)),
  createElement: (tag) => new Element(tag),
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

  addEventListener(type, callback) {
    (this.listeners[type] ||= []).push(callback);
  }

  emit(type, event = {}) {
    for (const callback of this.listeners[type] || []) callback(event);
  }

  send(frame) {
    this.sent.push(frame);
  }

  close() {
    this.readyState = 3;
    this.emit('close');
  }
}

const timers = [];
const timerHandles = new Map();
const progressCalls = [];
// What GET /api/progress would answer; each test sets it before firing the
// timer the page schedules.
let progressReply = {cover: {present: false, generation: 0, width: 0, height: 0}};
let progressFails = false;
let aboutReply = {web: {version: 'v1.0.0', present: true}};
let reloads = 0;
const context = {
  console,
  document: documentRef,
  HTMLElement: Element,
  WebSocket: FakeWebSocket,
  window: {
    location: {protocol: 'http:', host: 'radio.local', reload() { reloads += 1; }},
    innerWidth: 1200,
    innerHeight: 900,
    listeners: {},
    addEventListener(type, callback) { (this.listeners[type] ||= []).push(callback); },
    emit(type, event = {}) { for (const callback of this.listeners[type] || []) callback(event); },
    // A wide screen: the panel is placed under its button.
    matchMedia: () => ({matches: false}),
    history: {
      pushed: 0,
      backs: 0,
      pushState() { this.pushed += 1; },
      back() { this.backs += 1; },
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
    fetch(url, options) {
      if (url === '/api/about') {
        if (aboutReply === null) return Promise.reject(new Error('offline'));
        return Promise.resolve({ok: true, json: () => Promise.resolve(aboutReply)});
      }
      // The station names are fetched, not sent in the frame; this test is
      // about the player controls, so it answers that once and lets the
      // progress poll have the rest.
      if (typeof url === 'string' && url.startsWith('/api/stations')) {
        return Promise.resolve({
          ok: true,
          json: () => Promise.resolve({
            kind: 'stations', revision: 1, count: 1,
            items: [{index: 0, label: 'Радио Шоколад'}],
          }),
        });
      }
      progressCalls.push({url, options});
      if (progressFails) return Promise.reject(new Error('offline'));
      return Promise.resolve({ok: true, json: () => Promise.resolve(progressReply)});
    },
  },
};

// The page reschedules its poll on every answer, so a test that wants one poll
// takes the newest live timer rather than shifting the queue.
function firePendingTimer() {
  for (let index = timers.length - 1; index >= 0; --index) {
    if (!timers[index].cleared && !timers[index].fired) {
      timers[index].fired = true;
      timers[index].callback();
      return true;
    }
  }
  return false;
}

function settle() {
  return new Promise((resolve) => setImmediate(resolve));
}

// The reconnect timer has to be picked out by its delay now that the progress
// poll keeps one of its own in the same queue.
function fireReconnect(delay) {
  for (let index = timers.length - 1; index >= 0; --index) {
    const entry = timers[index];
    if (!entry.cleared && !entry.fired && entry.delay === delay) {
      entry.fired = true;
      entry.callback();
      return true;
    }
  }
  return false;
}

function player(title, rssi) {
  const value = {
    state: 'playing',
    mode: 'Интернет-радио',
    artist: '',
    title,
    context: '',
    codec: 'MP3',
    bitrate_kbps: 128,
    sample_rate_hz: 44100,
    error: '',
    // The device is on a network unless a test says otherwise: without one the
    // radio tab is deliberately unusable, which every other test would trip on.
    wifi_connected: true,
  };
  if (rssi !== undefined) value.wifi_rssi_dbm = rssi;
  return value;
}

function sendEvent(socket, payload) {
  socket.emit('message', {data: JSON.stringify(payload)});
}

const baseSnapshot = {
  capabilities: [{
    id: 'internet_radio',
    label: 'Интернет-радио',
    list_kind: 'stations',
  }],
  active_source: 'internet_radio',
  list: {
    kind: 'stations',
    active_index: 0,
    revision: 1,
    count: 1,
  },
  wifi: {},
  settings: {
    language: 'ru', home_screen: 'text', scroll: 'bounce', autoplay: false,
    yandex_music: true, flip_vertical: false, flip_horizontal: false,
    brightness: 45, volume: 62,
    available: {home_screen: true, yandex_music: true},
    brightness_min: 10, brightness_max: 90,
  },
};

vm.createContext(context);
// The dictionary first, the way every page loads it.
vm.runInContext(fs.readFileSync('data/www/i18n.js', 'utf8'), context);
vm.runInContext(fs.readFileSync('data/www/app.js', 'utf8'), context);

const first = FakeWebSocket.instances[0];
assert.equal(first.url, 'ws://radio.local/ws');
first.readyState = FakeWebSocket.OPEN;
first.emit('open');

assert.equal(elements['#playlist-link'].hidden, true);
elements['#play-toggle'].emit('click');
assert.deepEqual(JSON.parse(first.sent.at(-1)), {
  type: 'command', id: 'web-1', action: 'player.toggle',
});
sendEvent(first, {
  type: 'command.result', id: 'web-1', ok: false,
  error: 'Команда отклонена до snapshot',
});
assert.equal(elements['#command-status'].textContent,
  'Команда отклонена до snapshot');

sendEvent(first, {
  type: 'player.update', revision: 2,
  active_source: 'internet_radio', player: player('До snapshot'),
});
assert.equal(elements['#track-title'].textContent, 'Нет воспроизведения');

sendEvent(first, {
  type: 'snapshot', revision: 2, ...baseSnapshot,
  player: player('Новое', -55),
});
assert.equal(elements['#track-title'].textContent, 'Новое');
assert.match(elements['#stream-meta'].textContent, /Wi-Fi -55/);
// Codec, bitrate and sample rate all reach the stream metadata line.
assert.match(elements['#stream-meta'].textContent, /MP3/);
assert.match(elements['#stream-meta'].textContent, /128 кбит\/с/);
assert.match(elements['#stream-meta'].textContent, /44100 Гц/);
assert.equal(elements['#playlist-link'].hidden, false);
/* The volume rides in the snapshot's settings section rather than in the
   player: it is a stored device setting, not a piece of playback state. */
assert.equal(elements['#volume-control'].hidden, false);
assert.equal(elements['#volume-input'].value, '62');
assert.equal(elements['#volume-value'].textContent, '62');



sendEvent(first, {
  type: 'player.update', revision: 1,
  active_source: 'internet_radio', player: player('Старое'),
});
assert.equal(elements['#track-title'].textContent, 'Новое');

sendEvent(first, {
  type: 'player.update', revision: 3,
  active_source: 'internet_radio', player: player('Актуальное'),
});
assert.equal(elements['#track-title'].textContent, 'Актуальное');
assert.doesNotMatch(elements['#stream-meta'].textContent, /Wi-Fi/);

first.emit('close');
assert.ok(fireReconnect(500));

const second = FakeWebSocket.instances[1];
second.readyState = FakeWebSocket.OPEN;
second.emit('open');
sendEvent(second, {
  type: 'player.update', revision: 99,
  active_source: 'internet_radio', player: player('До второго snapshot'),
});
assert.equal(elements['#track-title'].textContent, 'Актуальное');
sendEvent(second, {
  type: 'snapshot', revision: 1, ...baseSnapshot,
  player: player('Новое соединение'),
});
assert.equal(elements['#track-title'].textContent, 'Новое соединение');

sendEvent(first, {
  type: 'player.update', revision: 99,
  active_source: 'internet_radio', player: player('Старый сокет'),
});
first.emit('close');
assert.equal(elements['#track-title'].textContent, 'Новое соединение');
assert.equal(elements['#socket-state'].textContent, 'Подключено');
assert.equal(elements['#play-toggle'].disabled, false);

elements['#play-toggle'].emit('click');
assert.deepEqual(JSON.parse(second.sent.at(-1)), {
  type: 'command', id: 'web-2', action: 'player.toggle',
});

/* The skip button belongs to the rotor alone: a station has no next track,
   and a file list advances by itself when one ends. */
assert.equal(elements['#next-track'].hidden, true);
sendEvent(second, {
  type: 'player.update', revision: 2, active_source: 'yandex',
  player: {state: 'playing', mode: 'ЯМузыка', artist: 'Des Rocs',
           title: 'Never Ending Moment', context: 'Моя волна', codec: 'MP3',
           bitrate_kbps: 320, sample_rate_hz: 44100, error: ''},
});
assert.equal(elements['#next-track'].hidden, false);
assert.equal(elements['#next-track'].disabled, false);
/* The rotor is not a list: its chain has no previous track and no index in
   anything, so the two track keys are absent rather than merely disabled. */
assert.equal(elements['#previous-item'].hidden, true);
assert.equal(elements['#next-item'].hidden, true);
/* And the playlist editor is not offered for it: that list is the catalog
   file, which has nothing to do with the account's stations. */
assert.equal(elements['#playlist-link'].hidden, true);
elements['#next-track'].emit('click');
assert.equal(JSON.parse(second.sent.at(-1)).action, 'player.next');

/* The two marks belong to the rotor, so they are on screen for the whole of
   it - the frame above carried no "liked", and they wait greyed rather than
   disappearing. Hiding them between tracks made them blink out on every skip
   and shifted the buttons either side of them. */
assert.equal(elements['#like-track'].hidden, false);
assert.equal(elements['#like-track'].disabled, true);
assert.equal(elements['#dislike-track'].hidden, false);
assert.equal(elements['#dislike-track'].disabled, true);
assert.equal(elements['#like-track'].classList.values.has('is-liked'), false);
sendEvent(second, {
  type: 'player.update', revision: 3, active_source: 'yandex',
  player: {state: 'playing', mode: 'ЯМузыка', artist: 'Des Rocs',
           title: 'Never Ending Moment', context: 'Моя волна', codec: 'MP3',
           bitrate_kbps: 320, sample_rate_hz: 44100, error: '', liked: false},
});
assert.equal(elements['#like-track'].hidden, false);
assert.equal(elements['#like-track'].classList.values.has('is-liked'), false);
assert.equal(elements['#like-track'].attributes['aria-pressed'], 'false');
elements['#like-track'].emit('click');
assert.equal(JSON.parse(second.sent.at(-1)).action, 'player.like');

/* The rejection appears and disappears with the like, because the device sends
   the two together: one test of "does this track belong to a library" decides
   both buttons. */
assert.equal(elements['#dislike-track'].hidden, false);
assert.equal(elements['#dislike-track'].classList.values.has('is-disliked'), false);
assert.equal(elements['#dislike-track'].attributes['aria-pressed'], 'false');
elements['#dislike-track'].emit('click');
assert.equal(JSON.parse(second.sent.at(-1)).action, 'player.dislike');

/* The device answers with the mark it actually got, so the heart fills in only
   once Yandex has taken it - never on the press alone. */
sendEvent(second, {
  type: 'player.update', revision: 4, active_source: 'yandex',
  player: {state: 'playing', mode: 'ЯМузыка', artist: 'Des Rocs',
           title: 'Never Ending Moment', context: 'Моя волна', codec: 'MP3',
           bitrate_kbps: 320, sample_rate_hz: 44100, error: '', liked: true},
});
assert.equal(elements['#like-track'].classList.values.has('is-liked'), true);
assert.equal(elements['#like-track'].attributes['aria-pressed'], 'true');
assert.equal(elements['#dislike-track'].classList.values.has('is-disliked'), false);

/* And the other way: the two marks exclude each other, so the frame that says
   one is set says the other is not, and the browser draws exactly what it was
   told rather than working it out. */
sendEvent(second, {
  type: 'player.update', revision: 5, active_source: 'yandex',
  player: {state: 'playing', mode: 'ЯМузыка', artist: 'Des Rocs',
           title: 'Never Ending Moment', context: 'Моя волна', codec: 'MP3',
           bitrate_kbps: 320, sample_rate_hz: 44100, error: '',
           liked: false, disliked: true},
});
assert.equal(elements['#like-track'].classList.values.has('is-liked'), false);
assert.equal(elements['#dislike-track'].classList.values.has('is-disliked'), true);
assert.equal(elements['#dislike-track'].attributes['aria-pressed'], 'true');

/* A device that sends only the like - an older one, or one whose frame lost
   the field - still draws a heart rather than nothing at all. */
sendEvent(second, {
  type: 'player.update', revision: 6, active_source: 'yandex',
  player: {state: 'playing', mode: 'ЯМузыка', artist: 'Des Rocs',
           title: 'Never Ending Moment', context: 'Моя волна', codec: 'MP3',
           bitrate_kbps: 320, sample_rate_hz: 44100, error: '', liked: true},
});
assert.equal(elements['#like-track'].hidden, false);
assert.equal(elements['#dislike-track'].classList.values.has('is-disliked'), false);

/* Stopped, there is nothing to skip. The button stays in place rather than
   disappearing, so the controls do not move under the cursor. */
sendEvent(second, {
  type: 'player.update', revision: 7, active_source: 'yandex',
  player: {state: 'stopped', mode: 'ЯМузыка', artist: '', title: '',
           context: 'Моя волна', codec: '', bitrate_kbps: 0,
           sample_rate_hz: 0, error: ''},
});
assert.equal(elements['#next-track'].hidden, false);
assert.equal(elements['#next-track'].disabled, true);
/* And with nothing playing there is no track to mark - the pair stays in
   place, greyed, for the same reason the skip button does. */
assert.equal(elements['#like-track'].hidden, false);
assert.equal(elements['#like-track'].disabled, true);
assert.equal(elements['#dislike-track'].hidden, false);
assert.equal(elements['#dislike-track'].disabled, true);

/* Back on the radio it goes away again. */
sendEvent(second, {
  type: 'player.update', revision: 8, active_source: 'internet_radio',
  player: player('Радио снова'),
});
assert.equal(elements['#next-track'].hidden, true);
assert.equal(elements['#like-track'].hidden, true);
assert.equal(elements['#dislike-track'].hidden, true);

/* The catalog is a list, so the two track keys are back - they move the
   playing station along it, exactly as the buttons on the front do. */
assert.equal(elements['#previous-item'].hidden, false);
assert.equal(elements['#next-item'].hidden, false);
assert.equal(elements['#previous-item'].disabled, false);
elements['#next-item'].emit('click');
assert.equal(JSON.parse(second.sent.at(-1)).action, 'player.next_item');
elements['#previous-item'].emit('click');
assert.equal(JSON.parse(second.sent.at(-1)).action, 'player.previous_item');

/* The tuner has the two keys as well: on the device they search the band for
   the nearest station, and the browser's copy asks for the same. */
sendEvent(second, {
  type: 'player.update', revision: 8, active_source: 'fm',
  player: {state: 'playing', mode: 'FM-радио', artist: '', title: 'RADIO 7',
           context: '104.7 МГц', codec: 'FM', bitrate_kbps: 0, sample_rate_hz: 0, error: ''},
});
assert.equal(elements['#previous-item'].hidden, false);
assert.equal(elements['#next-item'].hidden, false);
assert.equal(elements['#next-item'].disabled, false);
elements['#next-item'].emit('click');
assert.equal(JSON.parse(second.sent.at(-1)).action, 'player.next_item');
/* A phone over Bluetooth too: the keys are its own previous and next, as the
   remote's are. */
sendEvent(second, {
  type: 'player.update', revision: 8, active_source: 'bluetooth',
  player: {state: 'playing', mode: 'Bluetooth', artist: 'Des Rocs', title: 'Never Ending Moment',
           context: '', codec: 'SBC', bitrate_kbps: 0, sample_rate_hz: 44100, error: ''},
});
assert.equal(elements['#previous-item'].hidden, false);
assert.equal(elements['#next-item'].hidden, false);
assert.equal(elements['#previous-item'].disabled, false);
elements['#previous-item'].emit('click');
assert.equal(JSON.parse(second.sent.at(-1)).action, 'player.previous_item');
sendEvent(second, {
  type: 'player.update', revision: 8, active_source: 'internet_radio',
  player: player('Радио снова'),
});

(async () => {
  /* Position and cover come over REST rather than the socket: the device
     diffs its snapshot and broadcasts on every change, so a second counter
     would push a frame a second to every open browser. */
  sendEvent(second, {
    type: 'player.update', revision: 9, active_source: 'usb',
    player: {state: 'playing', mode: 'USB-накопитель', artist: 'Kaleo',
             title: 'Way Down We Go', context: '/usb0/Kaleo', codec: 'MP3',
             bitrate_kbps: 320, sample_rate_hz: 44100, error: ''},
  });
  progressReply = {
    elapsed_seconds: 74, total_seconds: 217,
    cover: {present: true, generation: 4, width: 96, height: 96},
  };
  assert.ok(firePendingTimer());
  await settle();
  assert.equal(progressCalls.at(-1).url, '/api/progress');
  assert.equal(elements['#track-progress'].hidden, false);
  assert.equal(elements['#track-elapsed'].textContent, '1:14');
  assert.equal(elements['#track-total'].textContent, '3:37');
  assert.equal(elements['#progress-fill'].style.width, '34%');
  /* The handle counts seconds, which read aloud is a number nobody wants; what
     it announces is the same time the label shows. */
  assert.equal(elements['#progress-seek'].attributes['aria-valuetext'], '1:14');
  assert.equal(elements['#progress-seek'].value, '74');
  assert.equal(elements['#progress-seek'].max, '217');
  assert.equal(elements['#progress-seek'].disabled, false);

  /* Dragging the handle: the bar and the time follow it, and nothing is sent
     until it is let go. */
  const beforeDrag = second.sent.length;
  elements['#progress-seek'].value = '150';
  elements['#progress-seek'].emit('input');
  assert.equal(elements['#track-elapsed'].textContent, '2:30');
  assert.equal(elements['#progress-fill'].style.width, '69%');
  assert.equal(second.sent.length, beforeDrag);

  elements['#progress-seek'].emit('change');
  const seekFrame = JSON.parse(second.sent.at(-1));
  assert.equal(seekFrame.action, 'player.seek');
  assert.equal(seekFrame.position, 150);

  /* Until the device answers that exact command the poll leaves the handle
     alone: an answer still describing the old position would drag it back. */
  progressReply = {
    elapsed_seconds: 75, total_seconds: 217,
    cover: {present: true, generation: 4, width: 96, height: 96},
  };
  assert.ok(firePendingTimer());
  await settle();
  assert.equal(elements['#progress-seek'].value, '150');

  sendEvent(second, {type: 'command.result', id: seekFrame.id, ok: true});
  progressReply = {
    elapsed_seconds: 151, total_seconds: 217,
    cover: {present: true, generation: 4, width: 96, height: 96},
  };
  assert.ok(firePendingTimer());
  await settle();
  assert.equal(elements['#progress-seek'].value, '151');
  assert.equal(elements['#track-elapsed'].textContent, '2:31');
  /* The generation is in the URL, so the browser fetches the picture exactly
     when it changes and takes it from its own cache the rest of the time. */
  assert.equal(elements['#track-cover'].hidden, false);
  assert.equal(elements['#track-cover'].src, '/api/cover?g=4');

  /* A track whose length the device cannot estimate yet loses the bar and
     keeps the cover: a bar drawn at nothing would claim a position. */
  progressReply = {cover: {present: true, generation: 4, width: 96, height: 96}};
  assert.ok(firePendingTimer());
  await settle();
  assert.equal(elements['#track-progress'].hidden, true);
  assert.equal(elements['#track-cover'].hidden, false);
  // Nothing to jump to without a length, so the handle goes with the bar.
  assert.equal(elements['#progress-seek'].disabled, true);

  /* The picture is named by what it is, not by how many covers have gone by:
     the generation restarts at zero on every boot, and the day-long cache on
     /api/cover then hands back whichever picture that browser saw first under
     the same ?g=. */
  progressReply = {
    cover: {present: true, generation: 4, signature: 3735928559, width: 96, height: 96},
  };
  assert.ok(firePendingTimer());
  await settle();
  assert.equal(elements['#track-cover'].src, '/api/cover?s=3735928559');

  /* Where the device hands over an address - the rotor's tracks - the browser
     fetches the picture itself, at the size the page draws rather than the
     96 px the panel decoded. */
  progressReply = {
    cover: {
      present: true, generation: 4, width: 96, height: 96,
      url: 'http://avatars.yandex.net/get-music-content/1/a.a.1/400x400',
    },
  };
  assert.ok(firePendingTimer());
  await settle();
  assert.equal(elements['#track-cover'].src,
               'http://avatars.yandex.net/get-music-content/1/a.a.1/400x400');

  // An address the device did not mean is ignored rather than loaded: only a
  // plain http:// picture address is followed.
  progressReply = {
    cover: {present: true, generation: 6, width: 96, height: 96, url: 'javascript:0'},
  };
  assert.ok(firePendingTimer());
  await settle();
  assert.equal(elements['#track-cover'].src, '/api/cover?g=6');

  // And a track with no picture at all takes the tile away rather than
  // leaving the previous album's cover under a new title.
  progressReply = {cover: {present: false, generation: 5, width: 0, height: 0}};
  assert.ok(firePendingTimer());
  await settle();
  assert.equal(elements['#track-cover'].hidden, true);

  // With nothing playing there is nothing to ask about, so the poll goes
  // quiet instead of running all night in a forgotten tab.
  sendEvent(second, {
    type: 'player.update', revision: 10, active_source: 'usb',
    player: {state: 'stopped', mode: 'USB-накопитель', artist: '', title: '',
             context: '/usb0/Kaleo', codec: '', bitrate_kbps: 0,
             sample_rate_hz: 0, error: ''},
  });
  const quiet = progressCalls.length;
  assert.ok(firePendingTimer());
  await settle();
  assert.equal(progressCalls.length, quiet);
  assert.equal(elements['#track-progress'].hidden, true);
  // Stopped, the track keys have no place in the list to move from.
  assert.equal(elements['#previous-item'].disabled, true);
  assert.equal(elements['#next-item'].disabled, true);

  /* The knob on the front of the device moves the volume and nothing else
     would tell the browser, which is the whole reason the settings travel over
     the socket. */
  sendEvent(second, {type: 'settings.update', revision: 11, settings: {volume: 30}});
  assert.equal(elements['#volume-input'].value, '30');
  assert.equal(elements['#volume-value'].textContent, '30');

  // The readout follows the handle; nothing is written until it is let go.
  const beforeVolume = progressCalls.length;
  elements['#volume-input'].value = '80';
  elements['#volume-input'].emit('input');
  assert.equal(elements['#volume-value'].textContent, '80');
  assert.equal(progressCalls.length, beforeVolume);
  // And a push landing mid-drag must not pull the handle out from under it.
  sendEvent(second, {type: 'settings.update', revision: 12, settings: {volume: 31}});
  assert.equal(elements['#volume-input'].value, '80');

  elements['#volume-input'].emit('change');
  await settle();
  const volumePost = progressCalls.filter((call) => call.url === '/api/settings').at(-1);
  assert.equal(volumePost.options.method, 'POST');
  assert.deepEqual(JSON.parse(volumePost.options.body), {field: 'volume', value: 80});
  /* Written over REST rather than as a socket command: the volume is a stored
     setting, and this is the endpoint the settings page uses too. The handle
     stays where it was put rather than flicking back to the level of the last
     push. */
  assert.equal(elements['#volume-input'].value, '80');

  /* Each write rewrites settings.csv, so only one is ever in the air. A change
     arriving while one is - an arrow key held down fires one per repeat - is
     remembered rather than dropped, or the device would end a step behind
     where the handle was left. */
  const beforeBurst = progressCalls.filter((call) => call.url === '/api/settings').length;
  elements['#volume-input'].value = '90';
  elements['#volume-input'].emit('change');
  elements['#volume-input'].value = '95';
  elements['#volume-input'].emit('change');
  elements['#volume-input'].value = '99';
  elements['#volume-input'].emit('change');
  await settle();
  const burst = progressCalls.filter((call) => call.url === '/api/settings');
  assert.equal(burst.length - beforeBurst, 2);
  assert.deepEqual(JSON.parse(burst.at(-1).options.body),
                   {field: 'volume', value: 99});
  assert.equal(elements['#volume-input'].value, '99');

  /* Where the device says, its word decides: a media server's track that
     takes a Range gets the handle, and a file the device cannot jump in -
     however it came to be one - does not. */
  sendEvent(second, {
    type: 'player.update', revision: 800, active_source: 'dlna',
    player: {state: 'playing', mode: 'DLNA', artist: 'KISS', title: 'Deuce',
             context: 'Alive!', codec: 'MP3', bitrate_kbps: 320, sample_rate_hz: 44100,
             error: ''},
  });
  progressReply = {
    elapsed_seconds: 30, total_seconds: 226, seekable: true,
    cover: {present: true, generation: 4, width: 96, height: 96},
  };
  assert.ok(firePendingTimer());
  await settle();
  assert.equal(elements['#progress-seek'].disabled, false);
  progressReply = {
    elapsed_seconds: 31, total_seconds: 226, seekable: false,
    cover: {present: true, generation: 4, width: 96, height: 96},
  };
  assert.ok(firePendingTimer());
  await settle();
  assert.equal(elements['#track-progress'].hidden, false);
  assert.equal(elements['#progress-seek'].disabled, true);

  // No network: the two sources that stream from the internet stay on the
  // strip and stop being pressable, the same answer the device's own screen
  // gives. Removing them would reshuffle the strip every time the Wi-Fi drops.
  sendEvent(second, {
    type: 'player.update', revision: 900, active_source: 'internet_radio',
    player: {...player('Радио'), wifi_connected: false},
  });
  const tabOf = (id) => elements['#source-tabs'].children.find(
    (child) => child.dataset && child.dataset.source === id);
  assert.equal(tabOf('internet_radio').disabled, true);
  assert.ok(tabOf('internet_radio').classList.values.has('is-unavailable'));
  /* And the stations go with them: the page opens on internet radio, so a
     device with no Wi-Fi used to be greeted by a full list nothing could
     start. */
  assert.equal(elements['#list-offline'].hidden, false);
  assert.equal(elements['#list-items'].hidden, true);
  assert.equal(elements['#list-empty'].hidden, true);
  assert.equal(elements['#list-count'].hidden, true);
  /* And the play key with them: it restarts the last station, so leaving it
     live turned a hidden list into a connection attempt that ends in
     "Connection error" on the device. */
  assert.equal(elements['#play-toggle'].disabled, true);
  assert.ok(elements['#play-toggle'].classList.values.has('is-unavailable'));
  sendEvent(second, {
    type: 'player.update', revision: 901, active_source: 'internet_radio',
    player: {...player('Радио'), wifi_connected: true},
  });
  assert.equal(tabOf('internet_radio').disabled, false);
  assert.ok(!tabOf('internet_radio').classList.values.has('is-unavailable'));
  assert.equal(elements['#list-offline'].hidden, true);
  assert.equal(elements['#list-count'].hidden, false);
  assert.equal(elements['#play-toggle'].disabled, false);
  /* A tab does what the remote's source key does: the device resumes the
     source where it was left, so it asks for that rather than a bare select. */
  tabOf('internet_radio').emit('click');
  const opened = JSON.parse(second.sent.at(-1));
  assert.equal(opened.action, 'source.open');
  assert.equal(opened.source, 'internet_radio');

  /* The case that got through: nothing has been selected yet, so the source is
     "none" and reads as needing nothing - while the list the device describes
     there is the station catalogue, and the play key restarts the last station
     out of it. This is the state the page opens in. */
  sendEvent(second, {
    type: 'snapshot', revision: 910, ...baseSnapshot,
    active_source: 'none',
    player: {...player('Радио'), wifi_connected: false},
  });
  assert.equal(elements['#list-offline'].hidden, false);
  assert.equal(elements['#list-items'].hidden, true);
  assert.equal(elements['#play-toggle'].disabled, true);

  /* The performer and the context line stay in the layout with nothing in
     them. The panel's height is the list's top edge, and a station naming only
     itself used to shorten the panel by two lines - the list jumped up, and
     the row under the pointer was no longer the one about to be clicked. An
     emptied line is what CSS can hold the space for; a hidden one it cannot. */
  sendEvent(second, {
    type: 'player.update', revision: 911, active_source: 'internet_radio',
    player: {...player('Never Ending Moment'), artist: 'Des Rocs', context: 'Радио Шоколад'},
  });
  assert.equal(elements['#track-artist'].textContent, 'Des Rocs');
  assert.equal(elements['#track-context'].textContent, 'Радио Шоколад');
  /* A station sending no track name puts its own name in the title, and the
     context line would then say it twice: it is emptied rather than filled and
     hidden, so the line it occupies stays exactly as tall. */
  sendEvent(second, {
    type: 'player.update', revision: 912, active_source: 'internet_radio',
    player: {...player('Европа плюс'), context: 'Европа плюс'},
  });
  assert.equal(elements['#track-title'].textContent, 'Европа плюс');
  assert.equal(elements['#track-artist'].textContent, '');
  assert.equal(elements['#track-artist'].hidden, false);
  assert.equal(elements['#track-context'].textContent, '');
  assert.equal(elements['#track-context'].hidden, false);

  /* A media server is a list source too, so the two track keys belong to it -
     an open container is a run of tracks and the keys walk it. They were
     missing on the page while the same two buttons on the front of the device
     worked: which sources are a list is decided here by a list of its own, and
     this one had never been added to it. */
  sendEvent(second, {
    type: 'player.update', revision: 913, active_source: 'dlna',
    player: {...player('Steam Powered Stories'), context: 'The Cog Is Dead'},
  });
  assert.equal(elements['#previous-item'].hidden, false);
  assert.equal(elements['#next-item'].hidden, false);
  assert.equal(elements['#next-item'].disabled, false);
  elements['#next-item'].emit('click');
  assert.equal(JSON.parse(second.sent.at(-1)).action, 'player.next_item');
  elements['#previous-item'].emit('click');
  assert.equal(JSON.parse(second.sent.at(-1)).action, 'player.previous_item');

  /* The sleep timer is a reading here and set on the settings page. Whether
     one is running arrives over the socket, because that is a change; how
     long is left comes with the position poll, because that ticks. */
  assert.equal(elements['#sleep-timer'].hidden, true);

  sendEvent(second, {
    type: 'settings.update', revision: 920, settings: {volume: 30},
    sleep: {minutes: 45},
  });
  assert.equal(elements['#sleep-timer'].hidden, false);
  // Nothing yet: the frame says a timer is running, not how far it has got.
  assert.equal(elements['#sleep-remaining'].textContent, '');

  progressReply = {
    elapsed_seconds: 12, total_seconds: 100,
    cover: {present: false, generation: 0, width: 0, height: 0},
    sleep: {minutes: 45, remaining_seconds: 2699},
  };
  assert.ok(firePendingTimer());
  await settle();
  assert.equal(elements['#sleep-remaining'].textContent, '44:59');

  /* And when it runs out the row goes away rather than sticking at one minute
     - the device sends zero, which is the whole of "no timer". */
  sendEvent(second, {
    type: 'settings.update', revision: 921, settings: {volume: 30},
    sleep: {minutes: 0},
  });
  assert.equal(elements['#sleep-timer'].hidden, true);
  assert.equal(elements['#sleep-remaining'].textContent, '');

  /* The alarm is a reading too, and a plainer one: it is a time, not a
     countdown, so nothing polls for it and the settings frame is the whole
     story. Days are the device's bits, Sunday as 0. */
  assert.equal(elements['#alarm-row'].hidden, true);

  sendEvent(second, {
    type: 'settings.update', revision: 922,
    settings: {volume: 30, alarm_enabled: true, alarm_time: '07:30', alarm_days: 0x3e},
  });
  assert.equal(elements['#alarm-row'].hidden, false);
  assert.equal(elements['#alarm-label'].textContent, 'Будильник 07:30');
  // Monday to Friday has a name; a list of five short ones would not read.
  assert.equal(elements['#alarm-days'].textContent, 'по будням');

  sendEvent(second, {
    type: 'settings.update', revision: 923,
    settings: {volume: 30, alarm_enabled: true, alarm_time: '07:30', alarm_days: 0x22},
  });
  // Monday first, whatever order the bits are in.
  assert.equal(elements['#alarm-days'].textContent, 'Пн Пт');

  sendEvent(second, {
    type: 'settings.update', revision: 924,
    settings: {volume: 30, alarm_enabled: false, alarm_time: '07:30', alarm_days: 0x7f},
  });
  assert.equal(elements['#alarm-row'].hidden, true);
  assert.equal(elements['#alarm-label'].textContent, '');

  /* The tone panel. It reads the tone from the same settings frame as the
     volume, lights its button while the sound is not flat, and writes each
     control as it moves, one write per field in the air at a time. */
  const tonePosts = () => progressCalls
    .filter((call) => call.url === '/api/settings' && call.options && call.options.method === 'POST')
    .map((call) => JSON.parse(call.options.body));
  sendEvent(second, {
    type: 'settings.update', revision: 925,
    settings: {volume: 30, tone_bass: 4, tone_treble: -3, balance: 2, loudness: 'off',
               loudness_treble: true},
  });
  assert.equal(elements['#tone-open'].classList.contains('is-active'), true);

  elements['#tone-open'].emit('click');
  assert.equal(elements['#tone-panel'].hidden, false);
  assert.equal(elements['#tone-backdrop'].hidden, false);
  assert.equal(elements['#tone-open'].attributes['aria-expanded'], 'true');
  assert.equal(context.window.history.pushed, 1);
  // Under its button, its right edge on the button's.
  assert.equal(elements['#tone-panel'].style.top, '98px');
  assert.equal(elements['#tone-panel'].style.left, '390px');
  // A window too short for it under its button - a 1366x768 laptop - has it
  // raised to end 8 px above the window's bottom.
  context.window.innerHeight = 620;
  context.window.emit('resize');
  assert.equal(elements['#tone-panel'].style.top, '52px');
  context.window.innerHeight = 900;
  context.window.emit('resize');
  assert.equal(elements['#tone-panel'].style.top, '98px');
  assert.equal(elements['#tone-bass'].value, '4');
  assert.equal(elements['#tone-bass-value'].textContent, '+4 дБ');
  assert.equal(elements['#tone-treble-value'].textContent, '-3 дБ');
  // The balance as a side and a step, the way the device shows it.
  assert.equal(elements['#tone-balance'].value, '2');
  assert.equal(elements['#tone-balance-value'].textContent, 'П2');
  // Loudness off: its treble switch is not offered.
  assert.equal(elements['#tone-loudness-treble-row'].hidden, true);
  assert.equal(loudnessButtons[0].attributes['aria-checked'], 'true');

  // A drag is sent as it moves; while a write is out the newest value waits.
  const before = tonePosts().length;
  elements['#tone-bass'].value = '5';
  elements['#tone-bass'].emit('input');
  elements['#tone-bass'].value = '6';
  elements['#tone-bass'].emit('input');
  elements['#tone-bass'].value = '7';
  elements['#tone-bass'].emit('input');
  assert.equal(elements['#tone-bass-value'].textContent, '+7 дБ');
  await settle();
  await settle();
  const sent = tonePosts().slice(before);
  assert.deepEqual(sent[0], {field: 'tone_bass', value: 5});
  assert.deepEqual(sent.at(-1), {field: 'tone_bass', value: 7});
  assert.ok(sent.length <= 2);
  // A push arriving under the finger does not move the handle.
  sendEvent(second, {
    type: 'settings.update', revision: 926,
    settings: {volume: 30, tone_bass: 5, tone_treble: -3, loudness: 'off', loudness_treble: true},
  });
  assert.equal(elements['#tone-bass'].value, '7');
  elements['#tone-bass'].emit('change');

  // Loudness is four buttons; choosing one shows its treble switch.
  loudnessButtons[2].emit('click');
  await settle();
  assert.deepEqual(tonePosts().at(-1), {field: 'loudness', value: 'medium'});
  assert.equal(loudnessButtons[2].attributes['aria-checked'], 'true');
  assert.equal(loudnessButtons[0].attributes['aria-checked'], 'false');
  assert.equal(elements['#tone-loudness-treble-row'].hidden, false);

  // Reset is the four back to flat, the balance to the middle; the button goes dark.
  elements['#tone-reset'].emit('click');
  await settle();
  const resetPosts = tonePosts().slice(-4);
  assert.deepEqual(resetPosts.map((post) => post.field).sort(),
                   ['balance', 'loudness', 'tone_bass', 'tone_treble']);
  assert.equal(elements['#tone-balance-value'].textContent, '0');
  assert.equal(elements['#tone-open'].classList.contains('is-active'), false);
  assert.equal(elements['#tone-bass-value'].textContent, '0 дБ');

  // Escape closes it, and takes back the history step it added.
  context.window.emit('keydown', {key: 'Escape'});
  assert.equal(elements['#tone-panel'].hidden, true);
  assert.equal(elements['#tone-backdrop'].hidden, true);
  assert.equal(context.window.history.backs, 1);
  // A phone's back gesture closes it without going back a second time.
  elements['#tone-open'].emit('click');
  context.window.emit('popstate');
  assert.equal(elements['#tone-panel'].hidden, true);
  assert.equal(context.window.history.backs, 1);

  /* Levelling: a switch in the tone panel and a line under it from the
     position poll - nothing while it is off, and the case where a quiet
     station cannot be lifted said in words. */
  assert.equal(elements['#tone-level-status'].hidden, true);
  sendEvent(second, {
    type: 'settings.update', revision: 930,
    settings: {volume: 30, tone_bass: 0, tone_treble: 0, loudness: 'off', loudness_treble: true,
               level_normalize: true},
  });
  assert.equal(elements['#tone-level'].checked, true);
  const levelLine = async (level) => {
    progressReply = {cover: {present: false, generation: 0, width: 0, height: 0}, level};
    assert.ok(firePendingTimer());
    await settle();
    return elements['#tone-level-status'].hidden ? '' : elements['#tone-level-status'].textContent;
  };
  assert.equal(await levelLine({phase: 'measuring', gain_db: 0, wanted_db: 0, capped: false, fixed: false}),
               'Подбирается уровень…');
  assert.equal(await levelLine({phase: 'learning', gain_db: -2.4, wanted_db: -6, capped: false, fixed: false}),
               'Станция громче, убавлено на 2,4 дБ · подбирается');
  assert.equal(await levelLine({phase: 'settled', gain_db: 3, wanted_db: 3, capped: false, fixed: false}),
               'Станция тише, поднято на 3,0 дБ · запомнено');
  assert.equal(await levelLine({phase: 'settled', gain_db: 4, wanted_db: 4, capped: true, fixed: false}),
               'Станция тише на 4,0 дБ, громче уже некуда · запомнено');
  assert.equal(await levelLine({phase: 'settled', gain_db: 0.2, wanted_db: 0.2, capped: false, fixed: false}),
               'Уровень в норме · запомнено');
  const levelPosts = () => tonePosts().filter((post) => post.field === 'level_normalize');
  elements['#tone-level'].checked = false;
  elements['#tone-level'].emit('change');
  await settle();
  assert.deepEqual(levelPosts().at(-1), {field: 'level_normalize', value: false});
  assert.equal(elements['#tone-level-status'].hidden, true);

  /* The station's nudge: a slider there only while the poll says the source
     takes one, working with the levelling off, and sent over the socket. */
  assert.equal(elements['#tone-nudge-row'].hidden, true);
  progressReply = {cover: {present: false, generation: 0, width: 0, height: 0},
                   level: {phase: 'off', gain_db: 0, wanted_db: 0, capped: false, fixed: false, nudge_db: -2}};
  assert.ok(firePendingTimer());
  await settle();
  assert.equal(elements['#tone-nudge-row'].hidden, false);
  assert.equal(elements['#tone-nudge'].value, '-2');
  assert.equal(elements['#tone-nudge-value'].textContent, '-2 дБ');
  assert.equal(elements['#tone-level-status'].hidden, true);
  elements['#tone-nudge'].value = '3';
  elements['#tone-nudge'].emit('input');
  const nudgeFrame = JSON.parse(second.sent.at(-1));
  assert.equal(nudgeFrame.action, 'player.level_nudge');
  assert.equal(nudgeFrame.db, 3);
  assert.equal(elements['#tone-nudge-value'].textContent, '+3 дБ');
  elements['#tone-nudge'].emit('change');
  // A file or a Yandex track takes none: the row goes.
  progressReply = {cover: {present: false, generation: 0, width: 0, height: 0}};
  assert.ok(firePendingTimer());
  await settle();
  assert.equal(elements['#tone-nudge-row'].hidden, true);

  second.emit('close');
  assert.equal(elements['#socket-state'].textContent, 'Нет связи');
  assert.equal(elements['#play-toggle'].disabled, true);
  assert.equal(elements['#volume-input'].disabled, true);

  // Two connections on one version so far: nothing to reload for.
  assert.equal(reloads, 0);
  const reopen = async () => {
    const before = FakeWebSocket.instances.length;
    FakeWebSocket.instances.at(-1).emit('close');
    assert.ok(firePendingTimer());
    assert.equal(FakeWebSocket.instances.length, before + 1);
    const socket = FakeWebSocket.instances.at(-1);
    socket.readyState = FakeWebSocket.OPEN;
    socket.emit('open');
    await settle();
  };
  // No answer, or a device with no stamp, says nothing about the page.
  aboutReply = null;
  await reopen();
  aboutReply = {web: {version: '', present: false}};
  await reopen();
  assert.equal(reloads, 0);
  // Back on the same version, then the update.
  aboutReply = {web: {version: 'v1.0.0', present: true}};
  await reopen();
  assert.equal(reloads, 0);
  aboutReply = {web: {version: 'v1.0.1', present: true}};
  await reopen();
  assert.equal(reloads, 1);

  console.log('web player tests passed');
})().catch((error) => {
  console.error(error);
  process.exit(1);
});
