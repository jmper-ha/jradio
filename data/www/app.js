(() => {
  'use strict';

  /* The dictionary lives in i18n.js, which every page loads before this one.
     Looked up per call rather than cached: the language changes while the page
     is open, from this browser or from the device's own screen. */
  const t = (key, values) => window.jradioI18n.t(key, values);

  const socketState = document.querySelector('#socket-state');
  const playlistLink = document.querySelector('#playlist-link');
  const sourceTabs = document.querySelector('#source-tabs');
  const modeLabel = document.querySelector('#mode-label');
  const playbackState = document.querySelector('#playback-state');
  const trackTitle = document.querySelector('#track-title');
  const trackArtist = document.querySelector('#track-artist');
  const trackContext = document.querySelector('#track-context');
  const playToggle = document.querySelector('#play-toggle');
  const previousItem = document.querySelector('#previous-item');
  const nextItem = document.querySelector('#next-item');
  const nextTrack = document.querySelector('#next-track');
  const likeTrack = document.querySelector('#like-track');
  const dislikeTrack = document.querySelector('#dislike-track');
  const trackCover = document.querySelector('#track-cover');
  const trackProgress = document.querySelector('#track-progress');
  const trackElapsed = document.querySelector('#track-elapsed');
  const trackTotal = document.querySelector('#track-total');
  const progressRail = document.querySelector('#progress-rail');
  const progressFill = document.querySelector('#progress-fill');
  const progressSeek = document.querySelector('#progress-seek');
  const volumeControl = document.querySelector('#volume-control');
  const volumeInput = document.querySelector('#volume-input');
  const volumeValue = document.querySelector('#volume-value');
  const toneOpen = document.querySelector('#tone-open');
  const tonePanel = document.querySelector('#tone-panel');
  const toneBackdrop = document.querySelector('#tone-backdrop');
  const toneClose = document.querySelector('#tone-close');
  const toneBass = document.querySelector('#tone-bass');
  const toneTreble = document.querySelector('#tone-treble');
  const toneBassValue = document.querySelector('#tone-bass-value');
  const toneTrebleValue = document.querySelector('#tone-treble-value');
  const toneBalance = document.querySelector('#tone-balance');
  const toneBalanceValue = document.querySelector('#tone-balance-value');
  const toneLoudness = Array.from(document.querySelectorAll('[data-loudness]'));
  const toneLoudnessTrebleRow = document.querySelector('#tone-loudness-treble-row');
  const toneLoudnessTreble = document.querySelector('#tone-loudness-treble');
  const toneReset = document.querySelector('#tone-reset');
  const toneLevel = document.querySelector('#tone-level');
  const toneLevelStatus = document.querySelector('#tone-level-status');
  const toneNudgeRow = document.querySelector('#tone-nudge-row');
  const toneNudge = document.querySelector('#tone-nudge');
  const toneNudgeValue = document.querySelector('#tone-nudge-value');
  const streamMeta = document.querySelector('#stream-meta');
  const playerError = document.querySelector('#player-error');
  const commandStatus = document.querySelector('#command-status');
  const sleepTimer = document.querySelector('#sleep-timer');
  const sleepRemaining = document.querySelector('#sleep-remaining');
  const alarmRow = document.querySelector('#alarm-row');
  const alarmLabel = document.querySelector('#alarm-label');
  const alarmDaysOut = document.querySelector('#alarm-days');
  const mediaList = document.querySelector('#media-list');
  const listTitle = document.querySelector('#list-title');
  const listCount = document.querySelector('#list-count');
  const listItems = document.querySelector('#list-items');
  const listEmpty = document.querySelector('#list-empty');
  const listLoading = document.querySelector('#list-loading');
  const listLoadingText = document.querySelector('#list-loading-text');
  const listFailed = document.querySelector('#list-failed');
  const listRetry = document.querySelector('#list-retry');
  const listOffline = document.querySelector('#list-offline');
  const listSearch = document.querySelector('#list-search');
  const playerBar = document.querySelector('#player-bar');
  const playerExpand = document.querySelector('#player-expand');

  /* The device sends the state already worded - out of the same table its own
     screen reads - so this is only the fallback for a frame that arrived
     without one. */
  const playbackKeys = Object.freeze({
    stopped: 'state.stopped', connecting: 'state.connecting', playing: 'state.playing',
    paused: 'state.paused', reconnecting: 'state.reconnecting', error: 'state.error',
    unknown: 'state.unknown',
  });
  const listKeys = Object.freeze({
    stations: {title: 'list.stations', aria: 'list.stations_list'},
    folders: {title: 'list.folders', aria: 'list.folders_list'},
    files: {title: 'list.files', aria: 'list.files_list'},
  });
  const reconnectDelays = Object.freeze([500, 1000, 2000, 4000, 8000]);
  /* Once a second while a track is running, and rarely otherwise. The device
     serves this from the single HTTP worker that also carries the WebSocket
     broadcasts, so an idle browser left open overnight must not keep asking at
     playing speed. */
  const progressActiveDelay = 1000;
  const progressIdleDelay = 5000;

  const state = {
    connected: false,
    capabilities: [],
    activeSource: 'none',
    player: {
      state: 'stopped',
      mode: t('state.no_source'),
      artist: '',
      title: '',
      context: '',
      codec: '',
      bitrate_kbps: 0,
      sample_rate_hz: 0,
      error: '',
    },
    list: {kind: '', active_index: null, items: [], path: '', revision: null, has_parent: false},
    /* Null until the device says. It is a device setting rather than anything
       to do with the track, so it arrives in the settings section of the
       snapshot and is pushed again whenever the knob moves. */
    volume: null,
    /* What the device answered last: the timer that is set, and how long it
       has left. Both come from /api/progress, which the page already polls -
       a countdown is exactly the kind of number that must not cost a push a
       second. */
    sleep: {minutes: 0, remaining: 0},
    alarm: {enabled: false, time: '', days: 0},
  };

  const volume = {holding: false, busy: false, queued: null};

  // Neither listing travels over the socket: a directory of long names, or a
  // catalogue of up to 99 stations, dwarfs the frame budget, so the socket
  // carries a revision and a count and the entries come from GET /api/files or
  // GET /api/stations. Tracked here so a reply for a listing the user has
  // already left can be discarded - opening two folders quickly is enough to
  // make the replies arrive out of order.
  //
  // The kind is tracked beside the revision because the two lists share one
  // counter: switching between them without it looks like the revision the
  // browser already has, and the new list would never be fetched.
  // The source is tracked beside the kind: internet radio and the rotor share
  // one kind ("stations"), so on the kind alone a move from one catalogue to
  // the other is indistinguishable from "the same list" - the previous
  // source's stations stayed on screen, and a click on a row selected that
  // index in the new catalogue.
  let listFetchKind = null;
  let listFetchSource = null;
  let listFetchRevision = null;
  let listShownKind = null;
  let listShownSource = null;
  let listShownRevision = null;

  /* Position, buffer fill and the cover do not travel over the socket. The
     device rebuilds its snapshot on every change and sends a diff, so a
     counter that ticks would push a frame a second to every open browser for
     something one card shows. They come over REST instead, polled only while
     there is something to poll for. */
  const progress = {
    timer: null, wanted: false, source: '', coverUrl: '',
    elapsed: null, total: null,
    // The device's word on whether this track can be jumped; null unsaid.
    seekable: null,
    /* True from the moment the handle is touched until the device answers the
       jump. While it is set the poll leaves the handle alone, or the position
       would be dragged back out from under the pointer once a second. */
    seeking: false, seekRequest: '',
  };

  let socket = null;
  let reconnectTimer = null;
  let reconnectAttempt = 0;
  let requestSequence = 0;
  let lastRevision = null;
  let haveSnapshot = false;
  const pendingCommands = new Map();

  function isObject(value) {
    return value !== null && typeof value === 'object' && !Array.isArray(value);
  }

  function safeString(value, fallback = '') {
    return typeof value === 'string' ? value : fallback;
  }

  function safeInteger(value, fallback = 0) {
    return Number.isSafeInteger(value) ? value : fallback;
  }

  function normalizePlayer(value) {
    const player = isObject(value) ? value : {};
    const normalized = {
      state: safeString(player.state, 'unknown'),
      mode: safeString(player.mode, t('state.no_source')),
      artist: safeString(player.artist),
      title: safeString(player.title),
      context: safeString(player.context),
      codec: safeString(player.codec),
      bitrate_kbps: safeInteger(player.bitrate_kbps),
      sample_rate_hz: safeInteger(player.sample_rate_hz),
      error: safeString(player.error),
      // What needs a network: with none, the two sources that stream from the
      // internet are shown but cannot be started, as on the device itself.
      wifi_connected: player.wifi_connected === true,
      wired: player.wired === true,
    };
    if (Number.isInteger(player.wifi_rssi_dbm)) {
      normalized.wifi_rssi_dbm = player.wifi_rssi_dbm;
    }
    /* Absent unless the track belongs to an account's library, which is the
       device's way of saying there is no mark to draw - so it stays absent
       here rather than becoming a false "not liked". */
    if (typeof player.liked === 'boolean') {
      normalized.liked = player.liked;
      /* Sent together with the like and never on its own, so one test covers
         both marks - and an old device that sends only `liked` still draws a
         heart rather than nothing. */
      normalized.disliked = player.disliked === true;
    }
    return normalized;
  }

  function setConnected(connected) {
    state.connected = connected;
    socketState.textContent = connected ? t('socket.online') : t('socket.offline');
    socketState.classList.toggle('is-online', connected);
    socketState.classList.toggle('is-offline', !connected);
    socketState.classList.remove('is-connecting');
    // Through renderPlayer(), not straight to updateControlAvailability(): the
    // baseline it applies is "connected", and several buttons are disabled for
    // reasons of their own on top of that.
    renderPlayer();
  }

  /* Whether what this control is pointed at can do anything without a network:
     one of the two sources that stream from the internet, or - before any
     source has been chosen - the station list the device describes by default,
     which is the state the page opens in.

     Marked separately from a closed socket: that is this page losing the
     device, this is the device having no network. */
  function offlineNow(source, kind) {
    if (state.player.wifi_connected === true) return false;
    return needsNetworkSource(source) || kind === 'stations';
  }

  function updateControlAvailability() {
    document.querySelectorAll('button[data-command], #play-toggle').forEach((button) => {
      // A source tab answers for the source it names; every other control - the
      // play key above all - answers for whatever is active.
      const noNetwork = button.dataset.source !== undefined
        ? offlineNow(button.dataset.source, '')
        : offlineNow(state.activeSource, state.list.kind);
      button.disabled = !state.connected || noNetwork;
      button.classList.toggle('is-unavailable', noNetwork);
      button.title = noNetwork ? t('state.no_network') : '';
    });
  }

  function sourceSignature(capabilities) {
    return capabilities.map((source) => `${source.id}\u0000${source.label}\u0000${source.list_kind || ''}`).join('\u0001');
  }

  function normalizeCapabilities(value) {
    if (!Array.isArray(value)) return state.capabilities;
    return value
      .filter((item) => isObject(item) && typeof item.id === 'string' && typeof item.label === 'string')
      .map((item) => ({
        id: item.id,
        label: item.label,
        list_kind: safeString(item.list_kind),
      }));
  }

  /* The same marks the device's home-screen carousel uses, redrawn as SVG:
     the antenna for internet radio, the flash drive standing up, the card and
     the rotor's spark. The spark's outline is the device's own geometry -
     twelve graded rays measured off the service's icon, the numbers copied
     from tools/gen_feed_icons.py - so the two faces show one shape.

     They replace the labels on a phone, where four words of Russian do not fit
     across the header. Ours, never the device's strings, so they are safe to
     hand to innerHTML. */
  const sourceIcons = Object.freeze({
    internet_radio:
      '<svg class="source-icon" viewBox="0 0 24 24" aria-hidden="true" focusable="false">' +
      '<circle cx="12" cy="8" r="2.2"/>' +
      '<path class="stroke" d="M9.1 11.4a4.4 4.4 0 0 1 0-6.8M14.9 4.6a4.4 4.4 0 0 1 0 6.8' +
      'M6.6 13.9a7.9 7.9 0 0 1 0-11.8M17.4 2.1a7.9 7.9 0 0 1 0 11.8"/>' +
      '<path class="stroke thick" d="M12 12.8v8.4"/></svg>',
    usb:
      '<svg class="source-icon" viewBox="0 0 24 24" aria-hidden="true" focusable="false">' +
      '<path fill-rule="evenodd" d="M9.5 2.2h5a.8.8 0 0 1 .8.8v5.4H8.7V3a.8.8 0 0 1 .8-.8Z' +
      'M9.89 3.94h1.72v2.11H9.89Zm2.5 0h1.72v2.11h-1.72Z"/>' +
      '<path class="stroke" d="M7 8.2h10v11a2.2 2.2 0 0 1-2.2 2.2H9.2A2.2 2.2 0 0 1 7 19.2Z"/>' +
      '<rect x="8.6" y="12.2" width="6.8" height="2" rx="0.9"/></svg>',
    sd:
      '<svg class="source-icon" viewBox="0 0 24 24" aria-hidden="true" focusable="false">' +
      '<path class="stroke" d="M16.2 2.4 18.6 4.8V19a2.4 2.4 0 0 1-2.4 2.4H7.8A2.4 2.4 0 0 1 5.4 19' +
      'V4.8a2.4 2.4 0 0 1 2.4-2.4Z"/>' +
      '<path class="stroke" d="M8.6 6.2v2.6M11.2 6.2v2.6M13.8 6.2v2.6"/></svg>',
    /* The same mark the panel draws - a disc with three keyholes; see
       draw_dlna() in tools/gen_feed_icons.py. The slits reach the rim, which is
       what makes it recognisable, so the disc is painted as a square clipped to
       a circle and the keyholes are punched out of it: a slit that stopped
       short of the edge reads as a dented circle instead. */
    dlna:
      '<svg class="source-icon" viewBox="0 0 24 24" aria-hidden="true" focusable="false">' +
      '<defs><clipPath id="dlna-disc"><circle cx="12" cy="12" r="10.9"/></clipPath></defs>' +
      '<path clip-path="url(#dlna-disc)" fill-rule="evenodd" d="M0 0h24v24H0Z' +
      'M0 5.6h12.69a2.7 2.7 0 1 0 0 2.8H0Z' +
      'M24 10.6H11.31a2.7 2.7 0 1 1 0 2.8H24Z' +
      'M0 15.6h12.69a2.7 2.7 0 1 0 0 2.8H0Z"/></svg>',
    /* A receiver with its whip aerial: the air, not the internet. */
    fm:
      '<svg class="source-icon" viewBox="0 0 24 24" aria-hidden="true" focusable="false">' +
      '<path class="stroke" d="M5 9.5h14a1.6 1.6 0 0 1 1.6 1.6v7.3A1.6 1.6 0 0 1 19 20H5' +
      'a1.6 1.6 0 0 1-1.6-1.6v-7.3A1.6 1.6 0 0 1 5 9.5ZM6.5 9.5l10-5.7M13.6 13.2h4M13.6 16.4h4"/>' +
      '<circle cx="8.6" cy="14.8" r="2.3"/></svg>',
    /* The rune, as the panel draws it: a stem with the two bows. */
    bluetooth:
      '<svg class="source-icon" viewBox="0 0 24 24" aria-hidden="true" focusable="false">' +
      '<path class="stroke" d="M7 7.5l9 9-4.5 4.5V3l4.5 4.5-9 9"/></svg>',
    yandex:
      '<svg class="source-icon" viewBox="0 0 24 24" aria-hidden="true" focusable="false">' +
      '<path d="M20.43 12.93 16.86 12.18 19.55 16.11 15.83 13.15 17.02 18.79 14.26 13.63' +
      ' 11.74 20.37 12.21 13.07 4.94 16.88 10.86 11.29 3.57 10.24 10.79 9.42 5.90 5.89' +
      ' 11.52 8.02 9.50 3.93 12.84 7.09 13.27 3.62 14.64 6.90 16.71 4.86 16.30 7.68' +
      ' 19.05 6.89 17.28 9.11 20.27 9.70 17.43 10.77Z"/></svg>',
  });

  /* The sources that need the network, named in one place: the strip, the list
     and the playlist link all have to agree about them. A media server is on
     the LAN rather than on the internet, but with no join there is nothing to
     search for and nothing to stream. */
  function needsNetworkSource(source) {
    return source === 'internet_radio' || source === 'yandex' || source === 'dlna';
  }

  function renderSources() {
    const previousSignature = sourceTabs.dataset.signature || '';
    const nextSignature = sourceSignature(state.capabilities);
    if (previousSignature !== nextSignature) {
      const buttons = state.capabilities.map((source) => {
        const button = document.createElement('button');
        button.type = 'button';
        button.className = 'source-tab';
        button.dataset.command = 'source.open';
        button.dataset.source = source.id;
        const icon = sourceIcons[source.id];
        if (icon) {
          button.innerHTML = icon;
          // Only where there is a mark to show instead: an unknown source
          // keeps its words rather than becoming a blank square.
          button.dataset.icon = '1';
        }
        /* The label stays in the button even when the icon replaces it - on a
           phone it is clipped, not removed, so the button still has a name to
           be read out. */
        const label = document.createElement('span');
        label.className = 'source-tab-label';
        label.textContent = source.label;
        button.append(label);
        /* As the remote's source key: the source plays where it was left,
           and opens on its list only when there is nothing to resume. */
        button.addEventListener('click', () => {
          sendCommand('source.open', {source: source.id});
        });
        return button;
      });
      sourceTabs.replaceChildren(...buttons);
      sourceTabs.dataset.signature = nextSignature;
    }

    sourceTabs.querySelectorAll('button[data-source]').forEach((button) => {
      const active = button.dataset.source === state.activeSource;
      button.classList.toggle('is-active', active);
      button.setAttribute('aria-pressed', String(active));
      button.disabled = !state.connected;
    });
    sourceTabs.hidden = state.capabilities.length === 0;
  }

  function updatePlaylistLink() {
    /* The stations page has a tab for each: the radio's playlist, and the
       tuner's presets, which it opens on when the tuner is what is playing. */
    playlistLink.hidden = state.activeSource !== 'internet_radio' && state.activeSource !== 'fm';
    playlistLink.href = state.activeSource === 'fm' ? '/playlist#fm' : '/playlist';
  }

  function stateLabel(value) {
    return t(playbackKeys[value] || playbackKeys.unknown);
  }

  function formatTime(seconds) {
    const whole = Math.max(0, Math.trunc(seconds));
    const minutes = Math.trunc((whole % 3600) / 60);
    const rest = String(whole % 60).padStart(2, '0');
    const hours = Math.trunc(whole / 3600);
    // Minutes are padded only once there are hours in front of them, which is
    // how every player writes it - and how the device's own screen does.
    return hours > 0
      ? `${hours}:${String(minutes).padStart(2, '0')}:${rest}`
      : `${minutes}:${rest}`;
  }

  function renderVolume() {
    const known = Number.isSafeInteger(state.volume);
    volumeControl.hidden = !known;
    if (!known) return;
    volumeInput.disabled = !state.connected;
    /* Left alone while the handle is held and while a change is in flight: the
       device pushes its own level about four times a second, and it would drag
       the handle back out from under the pointer. */
    if (volume.holding || volume.busy) return;
    volumeInput.value = String(state.volume);
    volumeValue.textContent = String(state.volume);
  }

  function holdVolume() {
    volume.holding = true;
    volumeValue.textContent = String(volumeInput.value);
  }

  /* Over REST rather than as a socket command: the volume is a stored device
     setting, not a piece of playback state, and this is the same endpoint the
     settings page writes - so the device applies it by exactly one path. Each
     write is a rewrite of settings.csv, which is why only one is ever in the
     air and the rest are coalesced. */
  function sendVolume(target) {
    volume.busy = true;
    window.fetch('/api/settings', {
      method: 'POST',
      headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({field: 'volume', value: target}),
    })
      .then((response) => {
        if (!response || response.ok !== true) throw new Error('request failed');
        /* What the device now has. Without this the handle would flick back to
           the level of the last push - the device sends its own about four
           times a second, and one of them lands during the write. */
        state.volume = target;
      })
      .catch(() => {
        commandStatus.textContent = t('player.volume_failed');
        commandStatus.classList.add('is-error');
      })
      .then(() => {
        volume.busy = false;
        const queued = volume.queued;
        volume.queued = null;
        if (queued !== null && queued !== state.volume) {
          sendVolume(queued);
          return;
        }
        // Back to whatever the device last said, which after a refused write
        // is the level it still has.
        renderVolume();
      });
  }

  function commitVolume() {
    volume.holding = false;
    const level = Number(volumeInput.value);
    if (!Number.isFinite(level)) return;
    const target = Math.round(level);
    if (volume.busy) {
      /* Held down, an arrow key fires a change per repeat. Remembering the
         last one instead of dropping it is what keeps the device from ending
         up a step behind where the handle was left. */
      volume.queued = target;
      return;
    }
    sendVolume(target);
  }

  /* The tone, as the device last said, and what the panel is doing with it.
     Each field is written on its own and one at a time, the way the volume
     is: a drag fires an input per pixel, and only the newest of those that
     arrive while a write is in the air is worth sending after it. */
  const tone = {
    values: {tone_bass: 0, tone_treble: 0, balance: 0, loudness: 'off', loudness_treble: true,
             level_normalize: false},
    // The levelling's reading from the position poll; null while it is off.
    level: null,
    /* The station's nudge, sent over the socket rather than as a setting:
       it belongs to the station playing, not to the device. The newest one
       moved to while a send is in the air goes after it, as for the tone. */
    nudgeSentAt: 0,
    nudgeQueued: null,
    held: '',
    busy: {},
    queued: {},
    open: false,
    pushedHistory: false,
  };
  const TONE_LOUDNESS = ['off', 'weak', 'medium', 'strong'];

  function toneText(db) {
    const sign = db > 0 ? '+' : '';
    return `${sign}${db} ${t('player.db')}`;
  }

  /* "Л3" or "П3", the way the device's own row shows it, rather than a sign
     the listener has to decode. */
  function balanceText(step) {
    if (step === 0) return '0';
    return t(step < 0 ? 'player.balance_left' : 'player.balance_right') + Math.abs(step);
  }

  function renderTone() {
    // A page without the panel - the tests' smaller ones - has nothing to draw.
    if (!tonePanel) return;
    const v = tone.values;
    // A handle under a finger is left where the finger is.
    if (tone.held !== 'tone_bass') toneBass.value = String(v.tone_bass);
    if (tone.held !== 'tone_treble') toneTreble.value = String(v.tone_treble);
    toneBassValue.textContent = toneText(Number(toneBass.value));
    toneTrebleValue.textContent = toneText(Number(toneTreble.value));
    if (tone.held !== 'balance') toneBalance.value = String(v.balance);
    toneBalanceValue.textContent = balanceText(Number(toneBalance.value));
    for (const button of toneLoudness) {
      button.setAttribute('aria-checked', String(button.dataset.loudness === v.loudness));
    }
    toneLoudnessTreble.checked = v.loudness_treble === true;
    toneLoudnessTrebleRow.hidden = v.loudness === 'off';
    toneLevel.checked = v.level_normalize === true;
    const levelText = v.level_normalize ? levelStatusText(tone.level) : '';
    toneLevelStatus.textContent = levelText;
    toneLevelStatus.hidden = levelText === '';
    const nudge = isObject(tone.level) && Number.isSafeInteger(tone.level.nudge_db)
      ? tone.level.nudge_db : null;
    toneNudgeRow.hidden = nudge === null;
    // Held, or just sent and not yet back through the poll: left where it is.
    if (nudge !== null && tone.held !== 'nudge' && Date.now() - tone.nudgeSentAt > 2500) {
      toneNudge.value = String(nudge);
    }
    toneNudgeValue.textContent = toneText(Number(toneNudge.value));
    toneOpen.classList.toggle('is-active',
      v.tone_bass !== 0 || v.tone_treble !== 0 || v.balance !== 0 || v.loudness !== 'off');
  }

  function applyTone(value) {
    const v = tone.values;
    for (const field of ['tone_bass', 'tone_treble', 'balance']) {
      if (Number.isSafeInteger(value[field]) && !tone.busy[field]) v[field] = value[field];
    }
    if (TONE_LOUDNESS.includes(value.loudness) && !tone.busy.loudness) v.loudness = value.loudness;
    if (typeof value.loudness_treble === 'boolean' && !tone.busy.loudness_treble) {
      v.loudness_treble = value.loudness_treble;
    }
    if (typeof value.level_normalize === 'boolean' && !tone.busy.level_normalize) {
      v.level_normalize = value.level_normalize;
    }
    renderTone();
  }

  /* One decimal, and no minus: the words say which way. A decimal comma in
     Russian, as on the panel. */
  function levelDb(db) {
    const english = Boolean(window.jradioI18n.language) && window.jradioI18n.language() === 'en';
    const text = Math.abs(db).toFixed(1);
    return english ? text : text.replace('.', ',');
  }

  /* What the levelling is doing with what is playing, in a line. The case
     that matters most is the one where it cannot do it: at full volume a quiet
     station has no room to be lifted, and without saying so the switch looks
     as if it does nothing. */
  function levelStatusText(level) {
    if (!isObject(level) || typeof level.phase !== 'string') return '';
    const gain = Number(level.gain_db);
    const wanted = Number(level.wanted_db);
    if (!Number.isFinite(gain) || !Number.isFinite(wanted)) return '';
    if (level.phase === 'measuring') return t('level.measuring');
    if (level.fixed === true) return t('level.tags', {db: (gain > 0 ? '+' : gain < 0 ? '−' : '') + levelDb(gain)});
    let text;
    if (level.capped === true && wanted > 0) {
      text = t('level.capped', {db: levelDb(wanted)});
    } else if (Math.abs(gain) < 0.5) {
      text = t('level.even');
    } else {
      text = t(gain < 0 ? 'level.louder' : 'level.quieter', {db: levelDb(gain)});
    }
    const after = level.phase === 'settled' ? t('level.kept') : t('level.learning');
    return `${text} · ${after}`;
  }

  function applyLevel(payload) {
    const was = JSON.stringify(tone.level);
    tone.level = isObject(payload) ? payload : null;
    if (JSON.stringify(tone.level) !== was && tonePanel) renderTone();
  }

  /* Over REST, as the volume: these are stored settings, and the settings
     endpoint is the one path the device applies them by. */
  function sendTone(field, value) {
    if (tone.busy[field]) {
      tone.queued[field] = value;
      return;
    }
    tone.busy[field] = true;
    window.fetch('/api/settings', {
      method: 'POST',
      headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({field, value}),
    })
      .then((response) => {
        if (!response || response.ok !== true) throw new Error('request failed');
        tone.values[field] = value;
      })
      .catch(() => {
        commandStatus.textContent = t('player.tone_failed');
        commandStatus.classList.add('is-error');
      })
      .then(() => {
        tone.busy[field] = false;
        const queued = tone.queued[field];
        delete tone.queued[field];
        if (queued !== undefined && queued !== tone.values[field]) {
          sendTone(field, queued);
          return;
        }
        renderTone();
      });
  }

  function sendNudge(db) {
    if (Date.now() - tone.nudgeSentAt < 250) {
      // A drag fires an input per pixel; the last of a burst goes shortly.
      if (tone.nudgeQueued === null) {
        window.setTimeout(() => {
          const queued = tone.nudgeQueued;
          tone.nudgeQueued = null;
          if (queued !== null) sendNudge(queued);
        }, 250);
      }
      tone.nudgeQueued = db;
      return;
    }
    tone.nudgeSentAt = Date.now();
    sendCommand('player.level_nudge', {db});
  }

  /* Under its button on a wide screen; on a phone the stylesheet makes it a
     sheet from the bottom and these are left alone. Raised when its bottom
     would pass the window's: on a 1366x768 laptop it ran off the screen and
     had to be zoomed out to reach (2026-11-20). */
  function placeTonePanel() {
    if (window.matchMedia && window.matchMedia('(max-width: 720px)').matches) {
      tonePanel.style.top = '';
      tonePanel.style.left = '';
      return;
    }
    const button = toneOpen.getBoundingClientRect();
    const width = tonePanel.offsetWidth || 340;
    const left = Math.max(8, Math.min(button.right - width, window.innerWidth - width - 8));
    const height = tonePanel.offsetHeight || 0;
    const room = window.innerHeight || 0;
    let top = button.bottom + 8;
    if (room > 0 && top + height > room - 8) top = Math.max(8, room - height - 8);
    tonePanel.style.top = `${Math.round(top)}px`;
    tonePanel.style.left = `${Math.round(left)}px`;
  }

  function openTone() {
    if (tone.open) return;
    tone.open = true;
    renderTone();
    tonePanel.hidden = false;
    toneBackdrop.hidden = false;
    toneOpen.setAttribute('aria-expanded', 'true');
    placeTonePanel();
    /* A phone's back gesture closes a sheet rather than leaving the page:
       the panel stands in the history while it is open. */
    if (window.history && typeof window.history.pushState === 'function') {
      window.history.pushState({tonePanel: true}, '');
      tone.pushedHistory = true;
    }
    toneClose.focus();
  }

  function closeTone(fromHistory = false) {
    if (!tone.open) return;
    tone.open = false;
    tone.held = '';
    tonePanel.hidden = true;
    toneBackdrop.hidden = true;
    toneOpen.setAttribute('aria-expanded', 'false');
    if (tone.pushedHistory) {
      tone.pushedHistory = false;
      if (!fromHistory) window.history.back();
    }
    toneOpen.focus();
  }

  function bindToneSlider(input, field) {
    input.addEventListener('input', () => {
      tone.held = field;
      const db = Math.round(Number(input.value));
      if (field === 'balance') {
        toneBalanceValue.textContent = balanceText(db);
      } else {
        (field === 'tone_bass' ? toneBassValue : toneTrebleValue).textContent = toneText(db);
      }
      // Sent while it moves: the point of the panel is hearing the change.
      sendTone(field, db);
    });
    input.addEventListener('change', () => { tone.held = ''; });
    // A double tap puts it back to flat.
    input.addEventListener('dblclick', () => {
      tone.held = '';
      input.value = '0';
      sendTone(field, 0);
      tone.values[field] = 0;
      renderTone();
    });
  }

  function bindTonePanel() {
    toneOpen.addEventListener('click', () => (tone.open ? closeTone() : openTone()));
    toneClose.addEventListener('click', () => closeTone());
    toneBackdrop.addEventListener('click', () => closeTone());
    bindToneSlider(toneBass, 'tone_bass');
    bindToneSlider(toneTreble, 'tone_treble');
    bindToneSlider(toneBalance, 'balance');
    for (const button of toneLoudness) {
      button.addEventListener('click', () => {
        const name = button.dataset.loudness;
        tone.values.loudness = name;
        renderTone();
        sendTone('loudness', name);
      });
    }
    toneLoudnessTreble.addEventListener('change', () => {
      tone.values.loudness_treble = toneLoudnessTreble.checked;
      sendTone('loudness_treble', toneLoudnessTreble.checked);
    });
    toneNudge.addEventListener('input', () => {
      tone.held = 'nudge';
      const db = Math.round(Number(toneNudge.value));
      toneNudgeValue.textContent = toneText(db);
      sendNudge(db);
    });
    toneNudge.addEventListener('change', () => { tone.held = ''; });
    toneNudge.addEventListener('dblclick', () => {
      tone.held = '';
      toneNudge.value = '0';
      toneNudgeValue.textContent = toneText(0);
      sendNudge(0);
    });
    toneLevel.addEventListener('change', () => {
      tone.values.level_normalize = toneLevel.checked;
      renderTone();
      sendTone('level_normalize', toneLevel.checked);
    });
    toneReset.addEventListener('click', () => {
      tone.held = '';
      for (const [field, flat] of [['tone_bass', 0], ['tone_treble', 0], ['balance', 0],
                                   ['loudness', 'off']]) {
        tone.values[field] = flat;
        sendTone(field, flat);
      }
      renderTone();
    });
    window.addEventListener('keydown', (event) => {
      if (event.key === 'Escape' && tone.open) closeTone();
    });
    window.addEventListener('popstate', () => {
      if (tone.open) closeTone(true);
    });
    window.addEventListener('resize', () => { if (tone.open) placeTonePanel(); });
  }

  function applySettings(value) {
    if (!isObject(value)) return;
    applyTone(value);
    /* The language is a device setting like any other, so it arrives here -
       which is what makes the switch on the settings page, and the row on the
       device's own screen, relabel this tab without a reload. */
    if (typeof value.language === 'string' &&
        window.jradioI18n.setLanguage(value.language)) {
      /* The markup is relabelled by i18n itself; these are the parts this page
         drew, which it has to draw again. */
      renderPlayer();
      renderList();
      renderSources();
      /* The connection chip too: it is written when the socket opens, which is
         before the device has said which language it wants. */
      setConnected(state.connected);
    }
    applyAlarm(value);
    const level = value.volume;
    if (!Number.isSafeInteger(level) || level < 0 || level > 100) return;
    state.volume = level;
    renderVolume();
  }

  /* Which days, in as few words as the three common answers allow: a whole
     week, the working ones, the other two. Anything else is the short day
     names, which is what a list of four days has to be. Sunday is bit 0, the
     device's own numbering; the names read Monday first. */
  const ALARM_DAY_KEYS = ['alarm.sun', 'alarm.mon', 'alarm.tue', 'alarm.wed', 'alarm.thu',
                          'alarm.fri', 'alarm.sat'];
  const ALARM_DAYS_ALL = 0x7f;
  const ALARM_WEEKDAYS = 0x3e;
  const ALARM_WEEKEND = 0x41;

  function alarmDaysText(days) {
    if (days === ALARM_DAYS_ALL) return t('alarm.every_day');
    if (days === ALARM_WEEKDAYS) return t('alarm.weekdays');
    if (days === ALARM_WEEKEND) return t('alarm.weekend');
    const names = [];
    for (let day = 1; day <= 7; day += 1) {
      const bit = day % 7;
      if ((days & (1 << bit)) !== 0) names.push(t(ALARM_DAY_KEYS[bit]));
    }
    return names.join(' ');
  }

  function renderAlarm() {
    const shown = state.alarm.enabled && state.alarm.time !== '';
    alarmRow.hidden = !shown;
    if (!shown) {
      alarmLabel.textContent = '';
      alarmDaysOut.textContent = '';
      return;
    }
    alarmLabel.textContent = t('alarm.at', {time: state.alarm.time});
    alarmDaysOut.textContent = alarmDaysText(state.alarm.days);
  }

  /* Off the settings frame, which is where it is set and where it changes.
     Nothing polls for it: an alarm is a time, not a countdown. */
  function applyAlarm(value) {
    if (typeof value.alarm_enabled === 'boolean') state.alarm.enabled = value.alarm_enabled;
    if (typeof value.alarm_time === 'string') state.alarm.time = value.alarm_time;
    if (Number.isSafeInteger(value.alarm_days)) state.alarm.days = value.alarm_days;
    renderAlarm();
  }

  function paintProgress(elapsed, total) {
    // Pinned at the end rather than allowed past it: a variable-bitrate file
    // routinely outlives the device's estimate of its length.
    const percent = total > 0 ? Math.min(100, Math.round((elapsed / total) * 100)) : 0;
    trackElapsed.textContent = formatTime(elapsed);
    trackTotal.textContent = formatTime(total);
    progressFill.style.width = `${percent}%`;
    // The handle's own value is a count of seconds, which read aloud is a
    // number nobody wants; this is the same time the label shows.
    progressSeek.setAttribute('aria-valuetext', formatTime(elapsed));
  }

  function renderProgress() {
    const known = Number.isFinite(progress.total) && progress.total > 0 &&
      Number.isFinite(progress.elapsed);
    trackProgress.hidden = !known;
    if (!known) {
      progressSeek.disabled = true;
      progressRail.classList.remove('is-seekable');
      return;
    }
    /* Only what the device says can be jumped: a stream has no position to
       move to, and a media server's track only when its server takes a Range.
       Offering the handle elsewhere would be a control that can only be told
       no. A device older than the page sends no answer, and there it was the
       two drives alone. */
    const canJump = progress.seekable !== null
      ? progress.seekable
      : state.activeSource === 'usb' || state.activeSource === 'sd';
    const seekable = state.connected && canJump &&
      (state.player.state === 'playing' || state.player.state === 'paused');
    progressSeek.disabled = !seekable;
    progressRail.classList.toggle('is-seekable', seekable);
    progressSeek.max = String(progress.total);
    if (progress.seeking) return;
    progressSeek.value = String(progress.elapsed);
    paintProgress(progress.elapsed, progress.total);
  }

  function beginSeek() {
    if (progressSeek.disabled) return;
    const target = Number(progressSeek.value);
    if (!Number.isFinite(target)) return;
    progress.seeking = true;
    paintProgress(target, progress.total);
  }

  function commitSeek() {
    const target = Number(progressSeek.value);
    const id = progressSeek.disabled || !Number.isFinite(target)
      ? null
      : sendCommand('player.seek', {position: Math.round(target)});
    if (id === null) {
      // Nothing was sent, so the handle has to go back to where the track is.
      progress.seeking = false;
      renderProgress();
      return;
    }
    progress.seekRequest = id;
  }

  function renderCover(cover) {
    const present = isObject(cover) && cover.present === true;
    /* Where the device hands over an address - the rotor's tracks, whose
       pictures the service serves at any size - the browser fetches it
       itself and gets one drawn for this screen rather than the 96 px the
       panel decoded. Everything else comes from the device.

       The device's own pictures are named in the query string by their
       signature - a checksum of the bytes they were decoded from - so the
       browser fetches one exactly when it changes and takes it from its cache
       the rest of the time; 27 KB once a second would be the alternative.
       The generation is only the fallback: it counts from zero at every boot,
       so the same ?g= meant a different picture after a restart, and the
       day-long cache handed back whichever one that browser saw first. */
    const remote = present && typeof cover.url === 'string' &&
                   cover.url.indexOf('http://') === 0 ? cover.url : '';
    let url = '';
    if (present) {
      const signature = safeInteger(cover.signature);
      url = remote || (signature > 0
        ? `/api/cover?s=${signature}`
        : `/api/cover?g=${safeInteger(cover.generation)}`);
    }
    if (url !== progress.coverUrl) {
      progress.coverUrl = url;
      if (present) trackCover.src = url;
      else trackCover.removeAttribute('src');
    }
    trackCover.hidden = !present;
  }

  function clearProgress() {
    progress.elapsed = null;
    progress.total = null;
    progress.seekable = null;
    progress.seeking = false;
    progress.seekRequest = '';
    renderProgress();
    renderCover(null);
  }

  function applyProgress(payload) {
    const value = isObject(payload) ? payload : {};
    progress.elapsed = Number.isSafeInteger(value.elapsed_seconds)
      ? value.elapsed_seconds : null;
    progress.total = Number.isSafeInteger(value.total_seconds)
      ? value.total_seconds : null;
    progress.seekable = typeof value.seekable === 'boolean' ? value.seekable : null;
    renderProgress();
    renderCover(value.cover);
    applySleep(value.sleep);
    applyLevel(value.level);
  }

  /* "44:59". Minutes and seconds rather than the panel's whole minutes: the
     page is looked at while the timer is being set, and a number that only
     moves once a minute reads as one that is not running at all. */
  function sleepRemainingText(seconds) {
    if (!Number.isSafeInteger(seconds) || seconds <= 0) return '';
    const minutes = Math.floor(seconds / 60);
    const rest = seconds % 60;
    return `${minutes}:${String(rest).padStart(2, '0')}`;
  }

  /* Nothing at all while no timer is running: this is a reading, and a
     reading of nothing is a line that has to be read to find out it says
     nothing. The timer is set on the settings page. */
  function renderSleep() {
    const armed = state.sleep.minutes > 0;
    sleepTimer.hidden = !armed;
    sleepRemaining.textContent = armed ? sleepRemainingText(state.sleep.remaining) : '';
  }

  /* Two ways in, and they carry different halves. The socket says what is set
     - armed, cancelled, run out - because that is a change and changes are
     pushed; the position poll brings the seconds, because a countdown ticks
     and ticking things are polled. A frame without the remainder therefore
     leaves the remainder alone. */
  function applySleep(payload) {
    const value = isObject(payload) ? payload : {};
    const was = state.sleep.minutes;
    state.sleep.minutes = Number.isSafeInteger(value.minutes) ? value.minutes : 0;
    if (Number.isSafeInteger(value.remaining_seconds)) {
      state.sleep.remaining = value.remaining_seconds;
    } else if (state.sleep.minutes === 0) {
      state.sleep.remaining = 0;
    }
    renderSleep();
    /* A timer that has just been set, or has just run out, changes the answer
       to "is there anything to poll for" - see progressWanted(). */
    if ((was > 0) !== (state.sleep.minutes > 0)) syncProgressPolling();
  }

  // Nothing to ask about while the socket is down or the source is stopped:
  // neither a position nor a cover exists then - and the sleep timer says so
  // over the socket, which is what turns the poll back on for its countdown.
  function progressWanted() {
    if (!state.connected) return false;
    // A running timer keeps the fast cadence with the player stopped: the
    // countdown is a ticking number and has to look like one.
    if (state.sleep.minutes > 0) return true;
    return state.activeSource !== 'none' &&
      (state.player.state === 'playing' || state.player.state === 'paused' ||
       state.player.state === 'connecting');
  }

  function scheduleProgress(delay) {
    if (progress.timer !== null) window.clearTimeout(progress.timer);
    progress.timer = window.setTimeout(() => {
      progress.timer = null;
      pollProgress();
    }, delay);
  }

  function pollProgress() {
    if (!progressWanted()) {
      scheduleProgress(progressIdleDelay);
      return;
    }
    window.fetch('/api/progress', {cache: 'no-store'})
      .then((response) => {
        if (!response || response.ok !== true) throw new Error('request failed');
        return response.json();
      })
      .then((payload) => {
        applyProgress(payload);
        scheduleProgress(progressActiveDelay);
      })
      // Quietly: the socket already says when the device is unreachable, and a
      // second message about it would only cover the command status line.
      .catch(() => scheduleProgress(progressIdleDelay));
  }

  /* Restarted only when the answer to "is there anything to poll for" changes,
     or when the source does. Restarting on every player update would reset the
     one-second cadence each time a station's ICY title changed. */
  function syncProgressPolling() {
    const wanted = progressWanted();
    if (wanted === progress.wanted && state.activeSource === progress.source) return;
    progress.wanted = wanted;
    progress.source = state.activeSource;
    if (!wanted) clearProgress();
    scheduleProgress(0);
  }

  function renderPlayer() {
    const player = state.player;
    const playing = player.state === 'playing';
    /* First, so the refinements below survive: this sets every command button
       to whether the socket is up, and running it afterwards would enable the
       ones that have a second reason to be disabled. */
    updateControlAvailability();

    modeLabel.textContent = safeString(player.mode, t('state.no_source'));
    playbackState.textContent = stateLabel(player.state);
    playbackState.dataset.state = safeString(player.state, 'unknown');
    trackTitle.textContent = safeString(player.title) || safeString(player.context) || t('player.nothing_playing');
    /* Emptied rather than hidden: the panel's height is the list's top edge,
       and a station that names no performer used to pull the list up by two
       lines - the row under the pointer was then not the row it clicked. CSS
       holds an empty line's space; hiding it cannot, because `hidden` takes
       the line out of the layout altogether. */
    trackArtist.textContent = safeString(player.artist);
    const context = safeString(player.context);
    // The context repeats the title on a station that sends nothing else.
    trackContext.textContent = context === trackTitle.textContent ? '' : context;

    /* Only the rotor has a next track. A station has none, and a file list
       advances on its own when a track ends. */
    const skippable = state.activeSource === 'yandex';
    nextTrack.hidden = !skippable;
    nextTrack.disabled = !skippable || !state.connected ||
      (player.state !== 'playing' && player.state !== 'paused');

    /* Shown for the rotor and nowhere else: a station and a file are in
       nobody's library, and an empty heart there would offer a button that can
       only be refused.

       Tied to the source rather than to the mark the device sends, because
       between two rotor tracks it sends none - and hiding the pair there made
       them vanish on every skip, taking the buttons either side of them along
       for the ride. They stay, greyed, until the next track says what it is. */
    const likeable = state.activeSource === 'yandex';
    const markable = likeable && typeof player.liked === 'boolean' && state.connected &&
      (player.state === 'playing' || player.state === 'paused');
    likeTrack.hidden = !likeable;
    likeTrack.disabled = !markable;
    likeTrack.classList.toggle('is-liked', markable && player.liked === true);
    likeTrack.setAttribute('aria-pressed', String(markable && player.liked === true));

    /* Its own button rather than a second meaning of the heart: the device has
       one key and has to overload it, the browser has room for both. The two
       marks exclude each other, so pressing one takes the other off without
       the browser having to ask for that. */
    dislikeTrack.hidden = !likeable;
    dislikeTrack.disabled = !markable;
    dislikeTrack.classList.toggle('is-disliked', markable && player.disliked === true);
    dislikeTrack.setAttribute('aria-pressed', String(markable && player.disliked === true));

    /* The two track keys, the browser's copy of the buttons on the front of
       the device. They move what is playing along the list it came from - the
       neighbouring file in the directory, the neighbouring station in the
       catalog, the neighbouring track of an open container on a media server -
       so they belong to the sources that are a list. The rotor is
       not one: its next track is the skip button above, and it has no previous
       one at all. Nothing wraps, so at either end of the list the key does
       nothing; the device refuses it rather than rolling over. The tuner has
       them too, as on the device: there they search the band for the nearest
       station down or up, which is the chip's own seek. And a phone over
       Bluetooth, whose own previous and next they become - the remote's keys
       did that all along, and the page had no arrows for it. */
    const steppable = state.activeSource === 'usb' || state.activeSource === 'sd' ||
      state.activeSource === 'internet_radio' || state.activeSource === 'dlna' ||
      state.activeSource === 'fm' || state.activeSource === 'bluetooth';
    const stepReady = steppable && state.connected &&
      player.state !== 'stopped' && player.state !== 'error';
    previousItem.hidden = !steppable;
    nextItem.hidden = !steppable;
    previousItem.disabled = !stepReady;
    nextItem.disabled = !stepReady;

    playToggle.classList.toggle('is-playing', playing);
    playToggle.setAttribute('aria-label', t(playing ? 'player.pause' : 'player.play'));
    playToggle.setAttribute('aria-pressed', String(playing));

    const metadata = [];
    const codec = safeString(player.codec).trim();
    const bitrate = safeInteger(player.bitrate_kbps);
    if (codec) metadata.push(codec.toUpperCase());
    if (bitrate > 0) metadata.push(`${bitrate} ${t('unit.kbps')}`);
    const sampleRate = safeInteger(player.sample_rate_hz);
    if (sampleRate > 0) metadata.push(`${sampleRate} ${t('unit.hz')}`);
    if (player.wired) metadata.push(t('player.wired'));
    else if (Number.isInteger(player.wifi_rssi_dbm)) metadata.push(`Wi-Fi ${player.wifi_rssi_dbm} ${t('unit.dbm')}`);
    streamMeta.textContent = metadata.length > 0
      ? metadata.join(' · ')
      : t('player.no_stream_info');

    playerError.textContent = safeString(player.error);
    playerError.hidden = playerError.textContent.length === 0;
    renderVolume();
    syncProgressPolling();
  }

  function listSignature(items) {
    return items
      .map((item) => `${item.index}\u0000${item.label}\u0000${item.meta || ''}` +
                     `\u0000${item.note || ''}` +
                     `\u0000${item.icon === undefined ? '-' : item.icon}` +
                     `\u0000${item.isPlaylist ? 'p' : item.isDirectory ? 'd' : 'f'}` +
                     `\u0000${item.isPlayable === false ? '0' : '1'}`)
      .join('\u0001');
  }

  function normalizeList(value) {
    if (!isObject(value)) return null;
    const active_index = value.active_index === null || Number.isSafeInteger(value.active_index)
      ? value.active_index
      : null;
    /* An empty kind is the device saying there is no list - the phone's
       source. Refused as unknown, it left the radio's stations on the page
       after a switch to Bluetooth (2026-11-06). */
    const kind = safeString(value.kind);
    if (kind !== 'files' && kind !== 'stations' && kind !== '') return null;
    // Both listings arrive as a header only; the entries are fetched
    // separately, so the ones already on screen are kept until they do - but
    // only when they belong to the same source: rows of a catalogue that has
    // been left cannot stay, their indices no longer mean what they did.
    const files = kind === 'files';
    const keep = state.list.kind === kind && listShownSource === state.activeSource;
    return {
      kind,
      active_index,
      // The folder ".." came out of; brought into view, and given the focus.
      cursor_index: Number.isSafeInteger(value.cursor_index) ? value.cursor_index : null,
      items: keep ? state.list.items : [],
      path: files ? safeString(value.path) : '',
      revision: Number.isSafeInteger(value.revision) ? value.revision : null,
      has_parent: files && value.has_parent === true,
    };
  }

  /* The format used to be appended to the name and a directory marked with a
     slash. The name is now just the name: the format moves to its own column
     on the right, a directory is known by its icon, and a long name is
     truncated on itself rather than on a trailing file type. */
  function fileEntryMeta(entry) {
    return entry.kind === 'dir' ? '' : safeString(entry.format);
  }

  function normalizeFileEntries(payload) {
    if (!isObject(payload) || !Array.isArray(payload.items)) return null;
    return payload.items
      .filter((item) => isObject(item) && Number.isSafeInteger(item.index) && typeof item.name === 'string')
      .map((item) => ({
        index: item.index,
        label: item.name,
        meta: fileEntryMeta(item),
        // A playlist opens a listing the way a folder does, so the row gets
        // the same "Открыть" action - but not the same glyph: it is not a
        // place on the drive, it names tracks from anywhere on it.
        isDirectory: item.kind === 'dir' || item.kind === 'playlist',
        isPlaylist: item.kind === 'playlist',
        /* Only a media server says this, and only about a track: a video, or a
           codec the firmware has no decoder for. Absent means playable, which
           is what every row on a volume is - the drive's listing already leaves
           out what cannot be opened. */
        isPlayable: item.playable !== false,
      }));
  }

  /* Pictures belong to the radio's stations and the FM presets. Yandex's
     stations have none and never will, so their rows get no tile at all -
     a column of empty ones would only push every name to the right. */
  function normalizeStationEntries(payload, activeSource) {
    if (!isObject(payload) || !Array.isArray(payload.items)) return null;
    const pictured = activeSource !== 'yandex';
    return payload.items
      .filter((item) => isObject(item) && Number.isSafeInteger(item.index) &&
                        typeof item.label === 'string')
      .map((item) => ({index: item.index, label: item.label, meta: '',
                       note: item.note === 'artist' ? t('list.note_artist') : '',
                       icon: !pictured ? undefined
                         : typeof item.icon === 'string' ? item.icon : ''}));
  }

  /* Two kinds of list, and for the browsable one the address depends on which
     source is open: a media server browses exactly like a volume - a tree, a
     place in it, somewhere above - so the page draws it the same way, and the
     only difference is where the row names come from. Keying the URL off the
     kind alone would send a DLNA browse to /api/files and get the drive's
     files back under the server's heading. */
  const listingSources = {
    files: {
      url: (source) => (source === 'dlna' ? '/api/dlna' : '/api/files'),
      parse: normalizeFileEntries,
      error: (source) => (source === 'dlna'
        ? t('list.read_failed_dlna')
        : t('list.read_failed_files')),
    },
    stations: {
      url: () => '/api/stations',
      parse: normalizeStationEntries,
      error: () => t('list.read_failed_stations'),
    },
  };

  async function loadListing(kind, revision) {
    const source = listingSources[kind];
    if (!source) return;
    const activeSource = state.activeSource;
    // Guard against the same listing being fetched twice: player updates
    // arrive far more often than a listing changes.
    if (listFetchKind === kind && listFetchSource === activeSource &&
        listFetchRevision === revision) return;
    if (listShownKind === kind && listShownSource === activeSource &&
        listShownRevision === revision) return;
    listFetchKind = kind;
    listFetchSource = activeSource;
    listFetchRevision = revision;
    try {
      const response = await fetch(source.url(activeSource), {cache: 'no-store'});
      if (!response.ok) throw new Error(`status ${response.status}`);
      const payload = await response.json();
      const entries = source.parse(payload, activeSource);
      if (!entries) throw new Error('unexpected payload');
      // The device may have moved on while this was in flight. Trust the
      // revision the response carries, not the one that triggered the fetch.
      if (state.list.kind !== kind) return;
      /* And the source too: the device fetches the rotor's catalogue over the
         network, so a reply to a request sent before the switch arrives after
         it. The reply names the source it belongs to.

         Until a source is selected there is nothing to compare against: the
         device serves the radio catalogue under its own name while the page
         knows only "none". The reply is accepted, and still tracked as
         "none" - the first selection of a source refetches the list. */
      if (state.activeSource !== activeSource) return;
      if (activeSource !== 'none' && typeof payload.source === 'string' &&
          payload.source !== activeSource) return;
      if (listShownKind === kind && listShownRevision !== null &&
          Number.isSafeInteger(payload.revision) && payload.revision < listShownRevision) {
        return;
      }
      const previousList = state.list;
      const files = kind === 'files';
      state.list = {
        ...state.list,
        items: entries,
        path: files ? safeString(payload.path, state.list.path) : '',
        has_parent: files && payload.has_parent === true,
        /* Only a media server sends this, and only while its search is still
           running. An empty listing means two different things either side of
           it - "still looking" and "nothing on this network" - and the page
           has no way to tell them apart on its own. */
        searching: files && payload.searching === true,
        /* The rotor's list is fetched by the device and can fail; an empty one
           is otherwise a wait, and the page said "loading" for ever. */
        catalogFailed: !files && payload.catalog === 'failed',
      };
      listShownKind = kind;
      listShownSource = activeSource;
      listShownRevision = Number.isSafeInteger(payload.revision) ? payload.revision : revision;
      renderList(previousList);
      /* A listing that arrives takes down the complaint that one could not
         be read. Only that complaint: the line is shared with command results,
         and clearing it wholesale would swallow somebody else's message. */
      if (listingErrorShown) {
        listingErrorShown = false;
        commandStatus.textContent = '';
        commandStatus.classList.remove('is-error');
      }
    } catch (error) {
      listingErrorShown = true;
      commandStatus.textContent = source.error(activeSource);
      commandStatus.classList.add('is-error');
    } finally {
      if (listFetchKind === kind && listFetchSource === activeSource &&
          listFetchRevision === revision) {
        listFetchKind = null;
        listFetchSource = null;
        listFetchRevision = null;
      }
    }
  }

  function syncListing() {
    if (!listingSources[state.list.kind]) {
      listShownKind = null;
      listShownSource = null;
      listShownRevision = null;
      return;
    }
    if (state.list.revision === null) return;
    if (state.list.kind !== listShownKind || listShownSource !== state.activeSource ||
        state.list.revision !== listShownRevision) {
      loadListing(state.list.kind, state.list.revision);
    }
  }

  /* The search lives in the browser alone: all 99 stations have already
     arrived, and asking the device for a filtered list would pay another
     request for what is on the page. The "up" row is never hidden - it is
     navigation, not an entry. */
  function applyListFilter() {
    const query = listSearch.value.trim().toLowerCase();
    let shown = 0;
    Array.from(listItems.children).forEach((row) => {
      const button = row.children[0];
      if (!button || button.dataset.index === undefined) return;
      /* By class, not by place: a station row starts with its picture's
         tile, and its empty text matched nothing - the search found no
         station at all, only files. */
      const label = Array.from(button.children)
        .find((child) => child.className === 'list-item-label');
      const text = label ? String(label.textContent).toLowerCase() : '';
      const match = query === '' || text.includes(query);
      row.hidden = !match;
      if (match) shown += 1;
    });
    const total = state.list.items.length;
    listCount.textContent = query === '' ? String(total) : `${shown}/${total}`;
  }

  /* The list is on screen before a source is selected: with none active the
     device still reports the "stations" kind and serves the station catalogue.
     The device itself only opens that list through the menu, which has already
     selected the source. So the browser names the owner of the list it is
     showing: the first source with the same list kind, which for the station
     catalogue shown in this state is internet radio. */
  function listOwnerSource() {
    const kind = state.list.kind;
    if (!kind) return null;
    const active = state.capabilities.find((source) => source.id === state.activeSource);
    if (active && active.list_kind === kind) return null;
    const owner = state.capabilities.find((source) => source.list_kind === kind);
    return owner ? owner.id : null;
  }

  /* A browse the device has been asked for and has not answered yet.
     Opening a container on a media server is an HTTP round trip on the device's
     side, and a large one is several: the rows on the page do not move for a
     second or two, so without this the click reads as ignored. The revision is
     what says the answer arrived - it is the only field that moves when a
     listing is replaced by one of the same length. */
  /* Whether the line currently showing is ours, so that a listing which
     succeeds can retract a listing error without touching anything else. */
  let listingErrorShown = false;
  let listBusyRevision = null;
  let listBusySince = 0;
  /* Long enough for the slowest browse the device makes, short enough that a
     container that will not open stops claiming to be loading. */
  const LIST_BUSY_TIMEOUT_MS = 20000;

  function noteBrowseStarted() {
    listBusyRevision = state.list.revision;
    listBusySince = Date.now();
    renderList(state.list);
  }

  function listIsBusy() {
    if (listBusyRevision === null) return false;
    if (state.list.revision !== listBusyRevision) {
      listBusyRevision = null;
      return false;
    }
    if (Date.now() - listBusySince >= LIST_BUSY_TIMEOUT_MS) {
      listBusyRevision = null;
      return false;
    }
    return true;
  }

  function selectListItem(index) {
    const owner = listOwnerSource();
    // Two commands rather than one: the device takes them off its queue in
    // order, and by the time the second is read the source is already set.
    if (owner !== null) sendCommand('source.select', {source: owner});
    sendCommand('list.select', {index});
    /* Only for a row that opens something: a track starts playing and the
       player block answers for itself. */
    const row = state.list.items.find((item) => item.index === index);
    if (row && row.isDirectory) noteBrowseStarted();
  }

  function focusedListIndex() {
    const focused = document.activeElement;
    if (!(focused instanceof HTMLElement) || !listItems.contains(focused)) return null;
    const value = Number(focused.dataset.index);
    return Number.isSafeInteger(value) ? value : null;
  }

  function buildParentRow() {
    const row = document.createElement('li');
    const button = document.createElement('button');
    const label = document.createElement('span');

    button.type = 'button';
    button.className = 'list-item';
    button.classList.add('is-directory');
    button.dataset.command = 'browse.up';
    label.className = 'list-item-label';
    label.textContent = t('list.parent');
    button.append(label);
    button.addEventListener('click', () => {
      sendCommand('browse.up');
      noteBrowseStarted();
    });
    button.disabled = !state.connected;
    row.append(button);
    return row;
  }

  function rebuildListIfNeeded(previousList) {
    const previousSignature = listSignature(previousList.items);
    const nextSignature = listSignature(state.list.items);
    const parentChanged = Boolean(previousList.has_parent) !== Boolean(state.list.has_parent);
    if (previousSignature === nextSignature && !parentChanged) return;

    const scrollTop = listItems.scrollTop;
    const focusIndex = focusedListIndex();
    const entries = state.list.items.map((item) => {
      const row = document.createElement('li');
      const button = document.createElement('button');
      const label = document.createElement('span');
      const marker = document.createElement('span');
      const meta = document.createElement('span');

      button.type = 'button';
      button.className = 'list-item';
      // Modifier through classList, matching how is-active is applied below.
      button.classList.toggle('is-directory', Boolean(item.isDirectory));
      button.classList.toggle('is-playlist', Boolean(item.isPlaylist));
      /* Shown and refused rather than hidden: a listing that drops what it
         cannot play looks exactly like a server with files missing, and the
         user would go looking on the server for a track that is right there. */
      const unplayable = item.isPlayable === false;
      button.classList.toggle('is-unplayable', unplayable);
      button.disabled = unplayable;
      button.dataset.command = 'list.select';
      button.dataset.index = String(item.index);
      label.className = 'list-item-label';
      label.textContent = item.label || t('player.untitled');
      /* Yandex names a wave "in the style of" an artist after the artist
         alone; said beside the name, in grey, so it is not read as theirs. */
      if (safeString(item.note) !== '') {
        const note = document.createElement('span');
        note.className = 'list-item-note';
        note.textContent = item.note;
        label.append(note);
      }
      marker.className = 'active-marker';
      // A directory is opened, never played, so the playing marker would be
      // meaningless on one.
      marker.textContent = item.isDirectory ? t('list.open')
        : unplayable ? t('list.unsupported') : t('list.playing');
      marker.setAttribute('aria-hidden', 'true');
      /* CSS draws two of the bars as pseudo-elements; the third has to be a
         node, because one element has only two of them. */
      marker.append(document.createElement('i'));
      meta.className = 'list-item-meta';
      meta.textContent = safeString(item.meta);
      meta.hidden = meta.textContent.length === 0;
      /* A station's picture in front of its name, as the panel has it on the
         player - or, without one, the player's own stand-in: the note on an
         empty tile, so the names line up down the list whether a station has
         a picture or not. Station lists that can have pictures only: a file
         row has its own marks. */
      if (item.icon !== undefined) {
        const tile = document.createElement('span');
        tile.className = 'list-item-icon';
        if (item.icon !== '') {
          const picture = document.createElement('img');
          picture.alt = '';
          picture.loading = 'lazy';
          picture.decoding = 'async';
          picture.src = `/api/station-icon?file=${encodeURIComponent(item.icon)}`;
          tile.append(picture);
        }
        button.append(tile);
      }
      button.append(label, marker, meta);
      button.addEventListener('click', () => {
        selectListItem(item.index);
      });
      row.append(button);
      return row;
    });

    // The parent row belongs to the listing rather than to any entry, so it is
    // prepended here instead of being carried in the items array - that keeps
    // every item index equal to the device's own index.
    if (state.list.has_parent) entries.unshift(buildParentRow());
    listItems.replaceChildren(...entries);
    listItems.scrollTop = scrollTop;
    if (focusIndex !== null) {
      const target = Array.from(listItems.querySelectorAll('button[data-index]'))
        .find((button) => Number(button.dataset.index) === focusIndex);
      if (target) target.focus({preventScroll: true});
      listItems.scrollTop = scrollTop;
    }
  }

  /* The row that is playing, brought into the list's view when it is out of
     it: the page opens - after the playlist editor, say - with the list at its
     top, and a station far down it was playing where nobody could see it.
     Once for each list and each station on it, and only when the row is out of
     sight, so a list the listener has scrolled away from stays where they put
     it until something else starts playing. */
  let revealedRow = '';
  function revealActiveRow() {
    const cursor = state.list.active_index === null && Number.isSafeInteger(state.list.cursor_index);
    const target = cursor ? state.list.cursor_index : state.list.active_index;
    if (listItems.hidden || target === null || target === undefined) return;
    const key = `${state.activeSource}|${state.list.revision}|${target}`;
    if (key === revealedRow) return;
    const button = Array.from(listItems.querySelectorAll('button[data-index]'))
      .find((node) => Number(node.dataset.index) === target);
    // Not built yet: the rows come over REST after the snapshot; try again then.
    if (!button || typeof button.getBoundingClientRect !== 'function') return;
    const view = listItems.getBoundingClientRect();
    const row = button.getBoundingClientRect();
    if (view.height === 0) return;  // laid out yet: asked again on the next update
    revealedRow = key;
    /* The way back into the folder just left is one Enter away, as it is one
       press of the encoder on the panel. */
    if (cursor && typeof button.focus === 'function') button.focus({preventScroll: true});
    if (row.top >= view.top && row.bottom <= view.bottom) return;
    // In the middle of the view, so the rows on either side of it show too.
    listItems.scrollTop += (row.top - view.top) - (view.height - row.height) / 2;
  }

  function renderList(previousList = {items: []}) {
    const activeCapability = state.capabilities.find((source) => source.id === state.activeSource);
    const kind = state.list.kind || (activeCapability && activeCapability.list_kind) || '';
    const label = listKeys[kind] || null;
    const applicable = Boolean(label);

    mediaList.hidden = !applicable;
    if (!applicable) return;

    // The current directory is the useful heading for a file listing: "Файлы"
    // alone leaves the user with no idea where they are.
    listTitle.textContent = kind === 'files' && state.list.path
      ? state.list.path
      : t(label.title);
    listItems.setAttribute('aria-label', t(label.aria));
    mediaList.dataset.kind = kind;
    rebuildListIfNeeded(previousList);
    listCount.textContent = String(state.list.items.length);
    // A subdirectory with no playable files still offers the way back, so the
    // list is only truly empty when there is nothing to click at all.
    const rowCount = state.list.items.length + (state.list.has_parent ? 1 : 0);
    /* The rotor's stations are fetched from the service after the source is
       selected, so an empty list right after the switch means the device is
       still asking - not that there is nothing. The other sources are read
       from the device itself and are empty only when they really are. */
    const browsing = listIsBusy();
    /* The device is still looking for a server. It says so itself rather than
       being guessed at from an empty list, because the search takes a second
       or two and used to look exactly like a network with nothing on it. */
    const searching = state.list.searching === true;
    const failed = rowCount === 0 && state.list.catalogFailed === true &&
      state.activeSource === 'yandex';
    const waiting = !failed && (browsing || searching ||
      (rowCount === 0 && state.connected && state.activeSource === 'yandex'));
    /* With no network these two have nothing to offer: the stations cannot be
       played and the rotor's list was never fetched. Judged by the kind rather
       than by the active source, because the page opens before any source is
       chosen and the device still describes the station catalogue there - which
       is exactly how a device with no Wi-Fi came to be greeted by a full list
       of stations and no way to start any of them. */
    const offline = offlineNow(state.activeSource, kind);
    listOffline.hidden = !offline;
    listCount.hidden = offline;
    /* Two different waits share this line, and they are not the same news: one
       is a list being fetched for the first time, the other is a container the
       device is opening while its rows are still on screen. */
    if (listLoadingText) {
      listLoadingText.textContent = searching ? t('list.searching_server')
        : browsing ? t('list.opening_folder')
        : t('list.loading');
    }
    /* An empty root on a media server is not an empty list, it is a network
       with no server answering on it - which is something the user can act on,
       and the same words the panel puts on its own screen. An empty *folder*
       is an ordinary empty folder, and saying the server was not found there
       is a lie about a server that plainly answered. */
    listEmpty.textContent = state.activeSource !== 'dlna' ? t('list.empty')
      : state.list.has_parent ? t('list.folder_empty')
      : t('list.no_server');
    listLoading.hidden = offline || !waiting;
    if (listFailed) listFailed.hidden = offline || !failed;
    listEmpty.hidden = offline || rowCount !== 0 || waiting || failed;
    listItems.hidden = offline || rowCount === 0;
    /* The rows stay up while a browse is in flight - they are still what the
       device is showing - but dimmed, so the loading line above them is not
       contradicted by a list that looks current. */
    listItems.classList.toggle('is-stale', waiting && rowCount !== 0);

    listItems.querySelectorAll('button').forEach((button) => {
      /* Two reasons a row can be dead, and this pass runs after the rows are
         built: without the second term it would hand the click back to a row
         the device has said it cannot play. */
      button.disabled = !state.connected || button.classList.contains('is-unplayable');
      if (button.dataset.index === undefined) return;
      const active = Number(button.dataset.index) === state.list.active_index;
      button.classList.toggle('is-active', active);
      if (active) {
        button.setAttribute('aria-current', 'true');
      } else {
        button.removeAttribute('aria-current');
      }
    });

    // The filter is applied last: the rows may have just been rebuilt, and
    // they come back visible.
    applyListFilter();
    revealActiveRow();

    // Every path that changes the list ends here, so this is the single place
    // the REST fetch needs to be triggered from.
    syncListing();
  }

  function applySnapshot(message) {
    state.capabilities = normalizeCapabilities(message.capabilities);
    state.activeSource = safeString(message.active_source, 'none');
    if (isObject(message.player)) state.player = normalizePlayer(message.player);
    const nextList = normalizeList(message.list);
    const previousList = state.list;
    if (nextList) state.list = nextList;
    applySettings(message.settings);
    applySleep(message.sleep);
    renderSources();
    updatePlaylistLink();
    renderPlayer();
    renderList(previousList);
  }

  function applyCapabilities(message) {
    state.capabilities = normalizeCapabilities(message.capabilities);
    renderSources();
    updatePlaylistLink();
    renderList(state.list);
  }

  function applyPlayer(message) {
    state.activeSource = safeString(message.active_source, state.activeSource);
    if (isObject(message.player)) state.player = normalizePlayer(message.player);
    renderSources();
    updatePlaylistLink();
    renderPlayer();
    renderList(state.list);
  }

  function applyList(message) {
    const nextList = normalizeList(message.list);
    if (!nextList) return;
    const previousList = state.list;
    state.list = nextList;
    renderList(previousList);
  }

  function handleCommandResult(message) {
    const id = safeString(message.id);
    if (!pendingCommands.has(id)) return;
    pendingCommands.delete(id);
    if (id === progress.seekRequest) {
      /* Answered, so the handle belongs to the poll again - including when the
         device refused the jump, which is how it snaps back to where the track
         actually is. Asked straight away rather than at the next tick: the
         position has just moved by however far the jump went. */
      progress.seekRequest = '';
      progress.seeking = false;
      scheduleProgress(0);
    }
    if (message.ok === false) {
      commandStatus.textContent = safeString(message.error, t('player.command_failed'));
      commandStatus.classList.add('is-error');
    } else if (message.ok === true) {
      commandStatus.textContent = '';
      commandStatus.classList.remove('is-error');
    }
  }

  function validRevision(message) {
    const revision = message.revision;
    return Number.isSafeInteger(revision) && revision >= 0;
  }

  function acceptSnapshotRevision(message) {
    if (!validRevision(message) ||
        (haveSnapshot && message.revision <= lastRevision)) {
      return false;
    }
    lastRevision = message.revision;
    haveSnapshot = true;
    return true;
  }

  function acceptSectionRevision(message) {
    if (!haveSnapshot || !validRevision(message) ||
        message.revision <= lastRevision) {
      return false;
    }
    lastRevision = message.revision;
    return true;
  }

  function handleMessage(event) {
    let message;
    try {
      message = JSON.parse(event.data);
    } catch (_error) {
      return;
    }
    if (!isObject(message) || typeof message.type !== 'string') return;

    switch (message.type) {
      case 'snapshot':
        if (!acceptSnapshotRevision(message)) break;
        applySnapshot(message);
        break;
      case 'capabilities.update':
        if (!acceptSectionRevision(message)) break;
        applyCapabilities(message);
        break;
      case 'player.update':
        if (!acceptSectionRevision(message)) break;
        applyPlayer(message);
        break;
      case 'list.update':
        if (!acceptSectionRevision(message)) break;
        applyList(message);
        break;
      case 'wifi.update':
        acceptSectionRevision(message);
        break;
      /* The knob on the device moves this, and nothing else would tell the
         browser: it is why the settings travel over the socket at all. */
      case 'settings.update':
        if (!acceptSectionRevision(message)) break;
        applySettings(message.settings);
        applySleep(message.sleep);
        break;
      case 'command.result':
        handleCommandResult(message);
        break;
      default:
        break;
    }
  }

  // Returns the request id, or null when nothing was sent. The jump needs it:
  // it holds the handle until the device answers that exact command.
  function sendCommand(action, fields = {}) {
    if (!state.connected || !socket || socket.readyState !== WebSocket.OPEN) return null;
    requestSequence += 1;
    const id = `web-${requestSequence}`;
    const command = {type: 'command', id, action, ...fields};
    const frame = JSON.stringify(command);
    if (frame.length > 512) {
      commandStatus.textContent = t('player.command_too_long');
      commandStatus.classList.add('is-error');
      return null;
    }
    commandStatus.textContent = '';
    commandStatus.classList.remove('is-error');
    pendingCommands.set(id, action);
    socket.send(frame);
    return id;
  }

  function scheduleReconnect() {
    if (reconnectTimer !== null) return;
    const delay = reconnectDelays[Math.min(reconnectAttempt, reconnectDelays.length - 1)];
    reconnectAttempt += 1;
    reconnectTimer = window.setTimeout(() => {
      reconnectTimer = null;
      connect();
    }, delay);
  }

  /* A phone keeps a tab for weeks and hands it back without loading anything,
     so after an update it went on running the old page against the new device:
     the source tabs still only opened a list, long after they had learnt to
     resume. Asked on every connection, since an update reboots the device and
     a tab woken from the background has lost its socket either way. The first
     answer is the version this page came with. */
  let loadedWebVersion = null;

  function reloadOnNewWebVersion() {
    window.fetch('/api/about', {cache: 'no-store'})
      .then((response) => (response && response.ok === true ? response.json() : null))
      .then((about) => {
        // A missing stamp says nothing about which page this is.
        const version = about && about.web && about.web.present === true ? about.web.version : '';
        if (!version) return;
        if (loadedWebVersion === null) loadedWebVersion = version;
        else if (version !== loadedWebVersion) window.location.reload();
      })
      .catch(() => {});
  }

  function connect() {
    if (socket && (socket.readyState === WebSocket.OPEN || socket.readyState === WebSocket.CONNECTING)) return;
    const protocol = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
    socketState.textContent = reconnectAttempt === 0 ? t('socket.connecting') : t('socket.offline');
    socketState.classList.add('is-connecting');
    socketState.classList.remove('is-online');

    const currentSocket = new WebSocket(`${protocol}//${window.location.host}/ws`);
    socket = currentSocket;
    lastRevision = null;
    haveSnapshot = false;
    currentSocket.addEventListener('open', () => {
      if (socket !== currentSocket) return;
      reconnectAttempt = 0;
      setConnected(true);
      reloadOnNewWebVersion();
    });
    currentSocket.addEventListener('message', (event) => {
      if (socket !== currentSocket) return;
      handleMessage(event);
    });
    currentSocket.addEventListener('close', () => {
      if (socket !== currentSocket) return;
      socket = null;
      pendingCommands.clear();
      setConnected(false);
      scheduleReconnect();
    });
    currentSocket.addEventListener('error', () => {
      if (socket === currentSocket) currentSocket.close();
    });
  }

  playToggle.addEventListener('click', () => sendCommand('player.toggle'));
  previousItem.addEventListener('click', () => sendCommand('player.previous_item'));
  nextItem.addEventListener('click', () => sendCommand('player.next_item'));
  nextTrack.addEventListener('click', () => sendCommand('player.next'));
  // input fires all the way through a drag, change once it is let go: the bar
  // follows the handle, and only the release is worth a command.
  progressSeek.addEventListener('input', beginSeek);
  progressSeek.addEventListener('change', commitSeek);
  volumeInput.addEventListener('input', holdVolume);
  volumeInput.addEventListener('change', commitVolume);
  if (tonePanel) bindTonePanel();

  listSearch.addEventListener('input', applyListFilter);
  /* The device moves the list's revision as the fetch starts again, and the
     listing that follows says "loading"; until it arrives the spinner stands
     in for it, so a press is seen to do something. */
  if (listRetry) {
    listRetry.addEventListener('click', () => {
      state.list = {...state.list, catalogFailed: false};
      renderList(state.list);
      fetch('/api/yandex', {
        method: 'POST',
        headers: {'Content-Type': 'application/json'},
        body: JSON.stringify({action: 'refresh'}),
      }).catch(() => {});
    });
  }
  /* Folded away on a phone the bar shows only the cover, the title and pause;
     the position, the volume and the stream's numbers live in the expanded
     card. On a large screen the button is hidden - everything fits there. */
  playerExpand.addEventListener('click', () => {
    const expanded = playerBar.classList.toggle('is-expanded');
    playerExpand.setAttribute('aria-expanded', String(expanded));
    playerExpand.setAttribute('aria-label',
      expanded ? t('player.collapse') : t('player.expand'));
  });
  likeTrack.addEventListener('click', () => sendCommand('player.like'));
  dislikeTrack.addEventListener('click', () => sendCommand('player.dislike'));
  renderSources();
  updatePlaylistLink();
  renderSleep();
  renderAlarm();
  renderPlayer();
  renderList();
  scheduleProgress(progressIdleDelay);
  connect();
})();
