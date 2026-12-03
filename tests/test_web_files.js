'use strict';

// The USB listing is the one list the browser does not receive over the
// socket: the frame budget cannot hold a directory of long names, so the
// socket carries a revision and the entries arrive from GET /api/files. That
// split is what these tests cover - especially the ordering hazard it creates,
// where a reply can land after the device has already moved to another folder.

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

  focus() {
    documentRef.activeElement = this;
  }

  // Every row in view: the list is laid out, and nothing needs scrolling.
  getBoundingClientRect() {
    return {top: 0, bottom: 30, height: 30};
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
  'list-failed', 'list-retry',
  'player-bar', 'player-expand',
];
const buttonIds = new Set([
  'play-toggle', 'next-track', 'like-track', 'dislike-track', 'previous-item',
  'next-item', 'list-retry',
]);
const elements = Object.fromEntries(ids.map((id) => [
  `#${id}`,
  new Element(buttonIds.has(id) ? 'button' : 'div'),
]));
const body = new Element('body');
body.append(...Object.values(elements));

function walk(root) {
  return (root.children || []).flatMap((item) => [item, ...walk(item)]);
}

function matches(item, selector) {
  return selector.split(',').some((part) => {
    const value = part.trim();
    if (value === '#play-toggle') return item === elements['#play-toggle'];
    if (value === 'button') return item.tagName === 'BUTTON';
    if (value === 'button[data-command]') {
      return item.tagName === 'BUTTON' && item.dataset.command !== undefined;
    }
    if (value === 'button[data-source]') {
      return item.tagName === 'BUTTON' && item.dataset.source !== undefined;
    }
    if (value === 'button[data-index]') {
      return item.tagName === 'BUTTON' && item.dataset.index !== undefined;
    }
    return false;
  });
}

documentRef = {
  activeElement: null,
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

// Fetches are answered by hand so a reply can be held back and delivered late,
// which is the whole point of the revision guard.
const fetchCalls = [];
let pendingFetch = [];

function fakeFetch(url, options) {
  fetchCalls.push({url, options});
  return new Promise((resolve, reject) => {
    pendingFetch.push({resolve, reject});
  });
}

function respond(payload, {ok = true, status = 200} = {}) {
  const pending = pendingFetch.shift();
  assert.ok(pending, 'a fetch was expected but none was in flight');
  pending.resolve({ok, status, json: async () => payload});
  return flush();
}

// Two turns: one for the await on fetch, one for the await on json().
async function flush() {
  // setImmediate drains the whole microtask queue, which matters because the
  // await chain crosses the vm realm boundary and a fixed number of ticks is
  // not enough to settle it.
  for (let i = 0; i < 4; i += 1) {
    await new Promise((resolve) => setImmediate(resolve));
  }
}

const timers = [];
const context = {
  console,
  document: documentRef,
  fetch: fakeFetch,
  HTMLElement: Element,
  WebSocket: FakeWebSocket,
  Promise,
  window: {
    location: {protocol: 'http:', host: 'radio.local'},
    setTimeout(callback, delay) {
      timers.push({callback, delay});
      return timers.length;
    },
    clearTimeout() {},
    /* The progress poll, which this test never fires: it must not share the
       hand-driven queue above, or a reply meant for the directory listing
       would be handed to it instead. */
    fetch() {
      return new Promise(() => {});
    },
  },
};

function sendEvent(socket, payload) {
  socket.emit('message', {data: JSON.stringify(payload)});
}

function usbPlayer() {
  return {
    state: 'stopped',
    mode: 'USB-плеер',
    artist: '',
    title: '',
    context: '/usb0',
    codec: '',
    bitrate_kbps: 0,
    sample_rate_hz: 0,
    error: '',
    // On a network unless a test says otherwise: without one the two streaming
    // sources deliberately show no list at all.
    wifi_connected: true,
  };
}

function rows() {
  return elements['#list-items'].children.map((row) => row.children[0]);
}

// The name, past the picture's tile that a station row starts with.
function labels() {
  return rows().map((button) => button.children
    .find((child) => child.className === 'list-item-label').textContent);
}

// What each station row shows in front of its name: a picture's address, or
// '' for the empty tile; undefined for a row with no tile at all.
function icons() {
  return rows().map((button) => {
    const tile = button.children.find((child) => child.className === 'list-item-icon');
    if (!tile) return undefined;
    return tile.children.length > 0 ? tile.children[0].src : '';
  });
}

vm.createContext(context);
vm.runInContext(fs.readFileSync('data/www/i18n.js', 'utf8'), context);
vm.runInContext(fs.readFileSync('data/www/app.js', 'utf8'), context);

const socket = FakeWebSocket.instances[0];
socket.readyState = FakeWebSocket.OPEN;
socket.emit('open');

(async () => {
  // A USB snapshot carries a header only, and triggers exactly one fetch.
  sendEvent(socket, {
    type: 'snapshot',
    revision: 1,
    capabilities: [
      {id: 'internet_radio', label: 'Интернет-радио', list_kind: 'stations'},
      {id: 'usb', label: 'USB-накопитель', list_kind: 'files'},
    ],
    active_source: 'usb',
    player: usbPlayer(),
    list: {kind: 'files', active_index: null, path: '/usb0', revision: 1, has_parent: false},
    wifi: {},
  });

  assert.equal(fetchCalls.length, 1, 'a files listing must trigger a fetch');
  assert.equal(fetchCalls[0].url, '/api/files');
  assert.equal(fetchCalls[0].options.cache, 'no-store',
    'a cached listing would show a directory the device has already left');

  await respond({
    path: '/usb0',
    revision: 1,
    has_parent: false,
    items: [
      {index: 0, name: 'Альбом', kind: 'dir'},
      {index: 1, name: 'playlist.m3u', kind: 'playlist', format: 'M3U'},
      {index: 2, name: 'track.mp3', kind: 'file', format: 'MP3'},
    ],
  });

  assert.deepEqual(labels(), ['Альбом', 'playlist.m3u', 'track.mp3']);
  assert.equal(elements['#list-count'].textContent, '3');
  // The heading names the directory: "Файлы" alone leaves the user lost.
  assert.equal(elements['#list-title'].textContent, '/usb0');
  assert.ok(rows()[0].classList.contains('is-directory'));
  /* A playlist opens a listing the way a folder does, so it is acted on as
     one - it is the track rows that play. Its glyph is its own, though: the
     row carries is-playlist, and the stylesheet draws a list rather than a
     folder on it. */
  assert.ok(rows()[1].classList.contains('is-directory'));
  assert.ok(rows()[1].classList.contains('is-playlist'));
  assert.ok(!rows()[0].classList.contains('is-playlist'));
  assert.ok(!rows()[2].classList.contains('is-directory'));
  assert.ok(!rows()[2].classList.contains('is-playlist'));
  // A directory is opened, never played.
  assert.equal(rows()[0].children[1].textContent, 'Открыть');
  assert.equal(rows()[1].children[1].textContent, 'Открыть');
  assert.equal(rows()[2].children[1].textContent, 'Играет');
  // The format moved out of the name into its own column: a directory has
  // none, a file has one, and a playlist says which of the two it is.
  assert.equal(rows()[0].children[2].hidden, true);
  assert.equal(rows()[1].children[2].textContent, 'M3U');
  assert.equal(rows()[2].children[2].textContent, 'MP3');
  assert.equal(rows()[2].children[2].hidden, false);

  // Clicking an entry selects it by the device's own index.
  rows()[2].emit('click');
  assert.deepEqual(JSON.parse(socket.sent.at(-1)), {
    type: 'command', id: 'web-1', action: 'list.select', index: 2,
  });

  // Player updates repeat the same revision and must not refetch.
  const before = fetchCalls.length;
  sendEvent(socket, {
    type: 'player.update', revision: 2, active_source: 'usb', player: usbPlayer(),
  });
  assert.equal(fetchCalls.length, before, 'an unchanged revision must not refetch');

  // Entering a directory bumps the revision, which is the only signal that the
  // contents changed: the count and active index can stay identical.
  sendEvent(socket, {
    type: 'list.update',
    revision: 3,
    list: {kind: 'files', active_index: null, path: '/usb0/Альбом', revision: 2, has_parent: true},
  });
  assert.equal(fetchCalls.length, before + 1, 'a new revision must refetch');

  await respond({
    path: '/usb0/Альбом',
    revision: 2,
    has_parent: true,
    items: [{index: 0, name: 'a.mp3', kind: 'file', format: 'MP3'}],
  });

  // The parent row leads the list and is not counted as an entry.
  assert.deepEqual(labels(), ['.. (наверх)', 'a.mp3']);
  assert.equal(elements['#list-count'].textContent, '1');
  assert.equal(rows()[0].dataset.command, 'browse.up');
  assert.equal(rows()[0].dataset.index, undefined,
    'the parent row must not carry an index, or it would shift every entry');
  // The first real entry keeps the device's index 0 despite being second.
  assert.equal(rows()[1].dataset.index, '0');

  rows()[0].emit('click');
  assert.deepEqual(JSON.parse(socket.sent.at(-1)), {
    type: 'command', id: 'web-2', action: 'browse.up',
  });

  // An empty directory still shows the way back, so it is not "empty".
  sendEvent(socket, {
    type: 'list.update',
    revision: 4,
    list: {kind: 'files', active_index: null, path: '/usb0/Пусто', revision: 3, has_parent: true},
  });
  await respond({path: '/usb0/Пусто', revision: 3, has_parent: true, items: []});
  assert.deepEqual(labels(), ['.. (наверх)']);
  assert.equal(elements['#list-empty'].hidden, true);
  assert.equal(elements['#list-items'].hidden, false);

  // The ordering hazard: two directories opened in quick succession, replies
  // arriving in reverse. The stale one must not overwrite the newer listing.
  sendEvent(socket, {
    type: 'list.update',
    revision: 5,
    list: {kind: 'files', active_index: null, path: '/usb0/Первая', revision: 4, has_parent: true},
  });
  sendEvent(socket, {
    type: 'list.update',
    revision: 6,
    list: {kind: 'files', active_index: null, path: '/usb0/Вторая', revision: 5, has_parent: true},
  });
  assert.equal(pendingFetch.length, 2, 'each new revision fetches once');

  // Answer the newer request first, then let the stale one land.
  pendingFetch[1].resolve({
    ok: true,
    status: 200,
    json: async () => ({
      path: '/usb0/Вторая', revision: 5, has_parent: true,
      items: [{index: 0, name: 'new.mp3', kind: 'file', format: 'MP3'}],
    }),
  });
  await flush();
  assert.deepEqual(labels(), ['.. (наверх)', 'new.mp3']);

  pendingFetch[0].resolve({
    ok: true,
    status: 200,
    json: async () => ({
      path: '/usb0/Первая', revision: 4, has_parent: true,
      items: [{index: 0, name: 'stale.mp3', kind: 'file', format: 'MP3'}],
    }),
  });
  await flush();
  assert.deepEqual(labels(), ['.. (наверх)', 'new.mp3'],
    'a late reply for an abandoned directory must be discarded');
  assert.equal(elements['#list-title'].textContent, '/usb0/Вторая');

  pendingFetch = [];

  // A failed read says so rather than leaving the previous listing looking
  // current with no explanation.
  sendEvent(socket, {
    type: 'list.update',
    revision: 7,
    list: {kind: 'files', active_index: null, path: '/usb0/Ошибка', revision: 6, has_parent: true},
  });
  await respond({}, {ok: false, status: 404});
  assert.equal(elements['#command-status'].textContent, 'Не удалось прочитать флешку');

  // Switching back to the radio fetches the station names, the same way a
  // directory does. The two lists share one revision counter, so this also
  // covers the case that would otherwise be silent: revision 6 has already
  // been shown - for the files - and the station list must be fetched anyway
  // because it is a different list.
  fetchCalls.length = 0;
  sendEvent(socket, {
    type: 'snapshot',
    revision: 8,
    capabilities: [
      {id: 'internet_radio', label: 'Интернет-радио', list_kind: 'stations'},
      {id: 'usb', label: 'USB-накопитель', list_kind: 'files'},
    ],
    active_source: 'internet_radio',
    player: {...usbPlayer(), mode: 'Интернет-радио', context: 'Радио'},
    list: {kind: 'stations', active_index: 0, revision: 6, count: 1},
    wifi: {},
  });
  assert.equal(fetchCalls.length, 1, 'a station list is fetched, not read from the frame');
  assert.equal(fetchCalls[0].url, '/api/stations');
  await respond({kind: 'stations', revision: 6, count: 1,
                 items: [{index: 0, label: 'Радио Шоколад', icon: 's1.png'}]});
  assert.deepEqual(labels(), ['Радио Шоколад']);
  // The station's picture in front of its name, from the device by its name.
  assert.deepEqual(icons(), ['/api/station-icon?file=s1.png']);
  assert.equal(elements['#list-title'].textContent, 'Станции');
  // The search reads the name past the picture: it once read the empty tile
  // and found no station at all.
  elements['#list-search'].value = 'шокол';
  elements['#list-search'].emit('input');
  assert.equal(elements['#list-items'].children[0].hidden, false, 'a station is found by its name');
  assert.equal(elements['#list-count'].textContent, '1/1');
  elements['#list-search'].value = 'jazz';
  elements['#list-search'].emit('input');
  assert.equal(elements['#list-items'].children[0].hidden, true);
  elements['#list-search'].value = '';
  elements['#list-search'].emit('input');

  /* With no source selected the device still calls the list kind "stations"
     and serves the station catalogue. The device opens that list through its
     menu, which has already chosen the source, so a click on a row selects the
     owner of the list first. */
  socket.sent.length = 0;
  sendEvent(socket, {
    type: 'snapshot',
    revision: 9,
    capabilities: [
      {id: 'internet_radio', label: 'Интернет-радио', list_kind: 'stations'},
      {id: 'usb', label: 'USB-накопитель', list_kind: 'files'},
    ],
    active_source: 'none',
    player: {...usbPlayer(), mode: 'Нет источника', context: ''},
    list: {kind: 'stations', active_index: null, revision: 9, count: 1},
    wifi: {},
  });
  await respond({kind: 'stations', revision: 9, count: 1,
                 items: [{index: 0, label: 'Радио Шоколад'}]});
  // With no picture, the empty tile, so the names still line up.
  assert.deepEqual(icons(), ['']);
  rows()[0].emit('click');
  assert.deepEqual(socket.sent.map((frame) => JSON.parse(frame).action),
    ['source.select', 'list.select'],
    'источник выбирается перед строкой');
  assert.equal(JSON.parse(socket.sent[0]).source, 'internet_radio');
  assert.equal(JSON.parse(socket.sent[1]).index, 0);

  // And when the source is already the right one, no extra command is sent.
  socket.sent.length = 0;
  sendEvent(socket, {
    type: 'player.update', revision: 10, active_source: 'internet_radio',
    player: {...usbPlayer(), mode: 'Интернет-радио', context: 'Радио'},
  });
  rows()[0].emit('click');
  assert.deepEqual(socket.sent.map((frame) => JSON.parse(frame).action),
    ['list.select'], 'источник уже выбран - одна команда');

  /* The radio and the rotor share one list kind ("stations"), so on the kind
     alone a switch between them is indistinguishable from "the same list".
     Until this was tracked the abandoned source's stations stayed on screen
     and a click selected that index in the new catalogue: pressing "Джаз"
     started the second radio station. */
  /* The previous section left a request unanswered and it belongs to nothing
     now; replies below are handed out in order, so it has to leave the
     queue. */
  pendingFetch.length = 0;
  fetchCalls.length = 0;
  sendEvent(socket, {
    type: 'snapshot',
    revision: 11,
    capabilities: [
      {id: 'internet_radio', label: 'Интернет-радио', list_kind: 'stations'},
      {id: 'yandex', label: 'ЯМузыка', list_kind: 'stations'},
    ],
    active_source: 'yandex',
    player: {...usbPlayer(), mode: 'ЯМузыка', context: 'Моя волна'},
    list: {kind: 'stations', active_index: null, revision: 12, count: 2},
    wifi: {},
  });
  assert.deepEqual(labels(), [], 'станции прежнего источника с экрана убраны');
  assert.equal(fetchCalls.length, 1, 'список нового источника запрашивается заново');
  /* The rotor fetches its stations from the service after the switch, so the
     gap is a wait and not an answer: a spinner, not "the list is empty". */
  assert.equal(elements['#list-loading'].hidden, false, 'ждём станции ротора');
  assert.equal(elements['#list-empty'].hidden, true, 'пока не говорим, что пусто');

  // A reply from the abandoned source, late to the switch, does not land on
  // top of the new list.
  await respond({kind: 'stations', source: 'internet_radio', revision: 12, count: 1,
                 items: [{index: 0, label: 'Радио Шоколад'}]});
  assert.deepEqual(labels(), [], 'ответ от покинутого источника отброшен');

  fetchCalls.length = 0;
  sendEvent(socket, {
    type: 'list.update', revision: 13,
    list: {kind: 'stations', active_index: null, revision: 13, count: 2},
  });
  await respond({kind: 'stations', source: 'yandex', revision: 13, count: 2,
                 items: [{index: 0, label: 'Моя волна'}, {index: 1, label: 'Джаз'}]});
  assert.deepEqual(labels(), ['Моя волна', 'Джаз']);
  assert.equal(elements['#list-loading'].hidden, true, 'станции пришли - ожидание снято');
  // Yandex's stations have no pictures, so their rows get no tile at all.
  assert.deepEqual(icons(), [undefined, undefined]);

  // And back again: the same list kind, a different source, the rows change
  // once more.
  fetchCalls.length = 0;
  sendEvent(socket, {
    type: 'player.update', revision: 14, active_source: 'internet_radio',
    player: {...usbPlayer(), mode: 'Интернет-радио', context: 'Радио'},
  });
  sendEvent(socket, {
    type: 'list.update', revision: 15,
    list: {kind: 'stations', active_index: 0, revision: 14, count: 1},
  });
  /* Two requests: one for the source change, one for the list revision - the
     device sends both events in a single broadcast. The check on the source is
     kept on purpose even though the device now moves the revision too: without
     it a source that changed with no new revision would again leave someone
     else's rows on screen. The surplus reply is dropped by revision. */
  assert.equal(fetchCalls.length, 2, 'смена источника и смена ревизии, оба запроса');
  await respond({kind: 'stations', source: 'internet_radio', revision: 14, count: 1,
                 items: [{index: 0, label: 'Радио Шоколад'}]});
  assert.deepEqual(labels(), ['Радио Шоколад']);
  await respond({kind: 'stations', source: 'internet_radio', revision: 13, count: 1,
                 items: [{index: 0, label: 'Устаревший ответ'}]});
  assert.deepEqual(labels(), ['Радио Шоколад'], 'ответ с прошлой ревизией отброшен');

  /* Before the first source is chosen the page knows only "none" while the
     device serves the radio catalogue under its own name: that reply has to be
     accepted, or the list is empty after a reboot. */
  pendingFetch.length = 0;
  fetchCalls.length = 0;
  sendEvent(socket, {
    type: 'snapshot',
    revision: 16,
    capabilities: [
      {id: 'internet_radio', label: 'Интернет-радио', list_kind: 'stations'},
      {id: 'yandex', label: 'ЯМузыка', list_kind: 'stations'},
    ],
    active_source: 'none',
    player: {...usbPlayer(), mode: 'Нет источника', context: ''},
    list: {kind: 'stations', active_index: null, revision: 16, count: 1},
    wifi: {},
  });
  assert.equal(fetchCalls.length, 1);
  await respond({kind: 'stations', source: 'internet_radio', revision: 16, count: 1,
                 items: [{index: 0, label: 'Радио Шоколад'}]});
  assert.deepEqual(labels(), ['Радио Шоколад'],
    'каталог радио принимается и до выбора источника');

  /* The phone has no list: the device says so with an empty kind, and the
     radio's stations must leave the page rather than stay clickable. */
  sendEvent(socket, {
    type: 'player.update', revision: 17, active_source: 'bluetooth',
    player: {...usbPlayer(), mode: 'Bluetooth', context: ''},
  });
  sendEvent(socket, {
    type: 'list.update', revision: 18,
    list: {kind: '', active_index: null, revision: 17, count: 0},
  });
  assert.equal(elements['#media-list'].hidden, true, 'у телефона списка нет');

  /* The rotor's list is fetched by the device over HTTPS, and that can fail -
     it did whenever a wave was already playing. An empty list was then a
     spinner for ever; the device says "failed" now, and the page offers to
     try again. */
  pendingFetch.length = 0;
  fetchCalls.length = 0;
  sendEvent(socket, {
    type: 'snapshot',
    revision: 19,
    capabilities: [
      {id: 'internet_radio', label: 'Интернет-радио', list_kind: 'stations'},
      {id: 'yandex', label: 'ЯМузыка', list_kind: 'stations'},
    ],
    active_source: 'yandex',
    player: {...usbPlayer(), mode: 'ЯМузыка', context: 'Моя волна'},
    list: {kind: 'stations', active_index: null, revision: 19, count: 0},
    wifi: {},
  });
  await respond({kind: 'stations', source: 'yandex', revision: 19, count: 0,
                 catalog: 'failed', items: []});
  assert.equal(elements['#list-failed'].hidden, false, 'загрузка волн не удалась - так и сказано');
  assert.equal(elements['#list-loading'].hidden, true, 'и не «загружаем» без конца');
  assert.equal(elements['#list-empty'].hidden, true);
  fetchCalls.length = 0;
  elements['#list-retry'].emit('click');
  assert.equal(fetchCalls.length, 1);
  assert.equal(fetchCalls[0].url, '/api/yandex');
  assert.deepEqual(JSON.parse(fetchCalls[0].options.body), {action: 'refresh'});
  assert.equal(elements['#list-failed'].hidden, true, 'повтор нажат - ждём снова');
  assert.equal(elements['#list-loading'].hidden, false);


  /* A media server browses the way a volume does, so the page draws the same
     kind of list - but the names come from somewhere else. Keying the address
     off the kind alone would fetch the drive's files and show them under the
     server's heading. */
  pendingFetch.length = 0;
  fetchCalls.length = 0;
  sendEvent(socket, {
    type: 'snapshot',
    revision: 20,
    capabilities: [
      {id: 'internet_radio', label: 'Интернет-радио', list_kind: 'stations'},
      {id: 'dlna', label: 'DLNA', list_kind: 'files'},
    ],
    active_source: 'dlna',
    player: {...usbPlayer(), mode: 'DLNA', context: 'Alive!'},
    list: {kind: 'files', active_index: null, path: 'Alive!', revision: 20, has_parent: true},
    wifi: {},
  });
  assert.equal(fetchCalls.length, 1, 'выбор медиасервера запрашивает список');
  assert.equal(fetchCalls[0].url, '/api/dlna',
    'список медиасервера берётся не с /api/files');

  await respond({
    path: 'Alive!',
    revision: 20,
    has_parent: true,
    items: [
      {index: 0, name: 'Ещё альбомы', kind: 'dir'},
      {index: 1, name: 'Deuce', kind: 'file', playable: true, format: 'MP3'},
      {index: 2, name: 'Клип', kind: 'file', playable: false},
    ],
  });
  /* The way out of a container is a row like the volume's, and it is there
     because the device said so: a server's tree has no path to test for a
     root, so `has_parent` travels with the listing. */
  assert.deepEqual(labels(), ['.. (наверх)', 'Ещё альбомы', 'Deuce', 'Клип']);

  /* The row the device cannot play stays on the list - hiding it looks exactly
     like a server with files missing - and refuses the click instead. */
  const dlnaRows = rows();
  assert.equal(dlnaRows[3].disabled, true, 'нечитаемая строка не нажимается');
  assert.ok(dlnaRows[3].classList.contains('is-unplayable'));
  assert.equal(dlnaRows[2].disabled, false, 'трек остаётся нажимаемым');
  assert.ok(!dlnaRows[2].classList.contains('is-unplayable'));
  assert.ok(dlnaRows[1].classList.contains('is-directory'));

  /* Opening a container on a media server is a round trip on the device's
     side, and a large one is several. Nothing on the page moves while it runs -
     the rows are still the ones the device is showing - so a click with no
     answer for a second or two reads as ignored. */
  socket.sent.length = 0;
  rows()[1].emit('click');
  assert.deepEqual(JSON.parse(socket.sent.at(-1)).action, 'list.select');
  assert.equal(elements['#list-loading'].hidden, false, 'клик по папке показывает ожидание');
  assert.equal(elements['#list-loading-text'].textContent, 'Открываем папку…',
    'ждём папку, а не список станций');
  assert.ok(elements['#list-items'].classList.contains('is-stale'),
    'старые строки гаснут, пока идёт запрос');

  /* Selecting a track is not a browse: the player block answers for it, and a
     loading line over the list would be about the wrong thing. */
  const trackRow = rows()[2];
  trackRow.emit('click');
  assert.equal(elements['#list-loading'].hidden, false,
    'предыдущее ожидание ещё не завершилось');

  /* The answer is a moved revision. The wait ends there rather than when the
     rows arrive: the device has already changed container, and the fetch that
     follows is the page catching up. */
  sendEvent(socket, {
    type: 'list.update',
    revision: 21,
    list: {kind: 'files', active_index: null, path: 'Ещё альбомы', revision: 21,
           has_parent: true, count: 1},
  });
  assert.equal(elements['#list-loading'].hidden, true, 'ответ снимает ожидание');
  assert.ok(!elements['#list-items'].classList.contains('is-stale'));
  await respond({
    path: 'Ещё альбомы',
    revision: 21,
    has_parent: true,
    items: [{index: 0, name: 'Deuce', kind: 'file', playable: true, format: 'MP3'}],
  });
  assert.deepEqual(labels(), ['.. (наверх)', 'Deuce']);

  /* Selecting the media server is answered before the device has found one:
     the search blocks the player task for a second or two, and the active
     source and the listing revision are published before it starts. So the
     first listing of a session is routinely empty, and it used to be reported
     as a failed read - a red line over a server that was about to work, left
     standing because nothing that succeeded afterwards took it down.

     The device now says which of the two it is, and the page waits rather than
     complaining. */
  sendEvent(socket, {
    type: 'list.update',
    revision: 22,
    list: {kind: 'files', active_index: null, path: '', revision: 22, has_parent: false},
  });
  await respond({path: '', revision: 22, has_parent: false, searching: true, items: []});
  assert.equal(elements['#list-loading'].hidden, false, 'поиск сервера - это ожидание');
  assert.equal(elements['#list-loading-text'].textContent, 'Ищем медиасервер…');
  assert.equal(elements['#list-empty'].hidden, true, 'пустой список пока не новость');
  assert.equal(elements['#command-status'].textContent, '',
    'ожидание не должно выглядеть как ошибка');

  /* The search finished and found nothing. Now the empty list *is* the news,
     and it says what it means rather than "список пока пуст". */
  sendEvent(socket, {
    type: 'list.update',
    revision: 23,
    list: {kind: 'files', active_index: null, path: '', revision: 23, has_parent: false},
  });
  await respond({path: '', revision: 23, has_parent: false, searching: false, items: []});
  assert.equal(elements['#list-loading'].hidden, true);
  assert.equal(elements['#list-empty'].hidden, false);
  assert.equal(elements['#list-empty'].textContent, 'Медиасервер не найден в сети');

  /* Inside the tree the same emptiness is a different thing, and "the media
     server was not found" would be a lie about a server that has plainly
     answered. It never gets the chance to be said: a container with nothing in
     it still offers the way back, so there is a row to click and the empty
     notice stays down. The wording is corrected anyway - the notice is one
     `has_parent` away from being shown, and it should not be waiting there
     with the wrong sentence in it. */
  sendEvent(socket, {
    type: 'list.update',
    revision: 26,
    list: {kind: 'files', active_index: null, path: 'Shared Music', revision: 26,
           has_parent: true},
  });
  await respond({path: 'Shared Music', revision: 26, has_parent: true,
                 searching: false, items: []});
  assert.deepEqual(labels(), ['.. (наверх)']);
  assert.equal(elements['#list-empty'].hidden, true);
  assert.equal(elements['#list-empty'].textContent, 'В этой папке ничего нет');

  /* And a read that really fails still says so - then stops saying it as soon
     as a listing arrives. A complaint that outlives what it was about is how
     the red line came to be sitting over a server playing music. */
  sendEvent(socket, {
    type: 'list.update',
    revision: 27,
    list: {kind: 'files', active_index: null, path: 'Alive!', revision: 27, has_parent: true},
  });
  await respond({}, {ok: false, status: 500});
  assert.equal(elements['#command-status'].textContent, 'Не удалось прочитать медиасервер');

  sendEvent(socket, {
    type: 'list.update',
    revision: 28,
    list: {kind: 'files', active_index: null, path: 'Alive!', revision: 28, has_parent: true},
  });
  await respond({
    path: 'Alive!',
    revision: 28,
    has_parent: true,
    items: [{index: 0, name: 'Deuce', kind: 'file', playable: true, format: 'MP3'}],
  });
  assert.equal(elements['#command-status'].textContent, '',
    'успешный список снимает жалобу на неудачный');

  /* ".." out of an album lands on that album, not on the first folder of
     the drive: the device names its row, and the page gives it the focus. */
  pendingFetch.length = 0;
  fetchCalls.length = 0;
  sendEvent(socket, {
    type: 'snapshot',
    revision: 40,
    capabilities: [
      {id: 'internet_radio', label: 'Интернет-радио', list_kind: 'stations'},
      {id: 'usb', label: 'USB-накопитель', list_kind: 'files'},
    ],
    active_source: 'usb',
    player: usbPlayer(),
    list: {kind: 'files', active_index: null, cursor_index: 2, path: '/usb0/Music',
           revision: 40, has_parent: true},
    wifi: {},
  });
  await respond({path: '/usb0/Music', revision: 40, has_parent: true, items: [
    {index: 0, name: 'ABBA', kind: 'dir'},
    {index: 1, name: 'Beatles', kind: 'dir'},
    {index: 2, name: 'Madonna', kind: 'dir'},
  ]});
  const focused = documentRef.activeElement;
  assert.ok(focused && focused.dataset.index === '2', 'фокус на папке, из которой вышли');
  console.log('web usb tests passed');
})().catch((error) => {
  console.error(error);
  process.exit(1);
});
