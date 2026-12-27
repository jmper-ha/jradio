(() => {
  'use strict';

  const t = (key, values) => window.jradioI18n.t(key, values);

  const socketState = document.querySelector('#socket-state');
  const form = document.querySelector('#wifi-form');
  const ssidInput = document.querySelector('#wifi-ssid');
  const passwordInput = document.querySelector('#wifi-password');
  const passwordReveal = document.querySelector('#wifi-password-reveal');
  const submitButton = document.querySelector('#wifi-submit');
  const wifiStatus = document.querySelector('#wifi-status');
  const wifiActive = document.querySelector('#wifi-active');
  const wifiIp = document.querySelector('#wifi-ip');
  const wifiHost = document.querySelector('#wifi-host');
  const savedNetworks = document.querySelector('#saved-networks');
  const savedNetworksEmpty = document.querySelector('#saved-networks-empty');
  const wifiAdd = document.querySelector('#wifi-add');
  const wifiCancel = document.querySelector('#wifi-cancel');
  const wifiScan = document.querySelector('#wifi-scan');
  const wifiScanBlock = document.querySelector('#wifi-scan-block');
  const scanNetworks = document.querySelector('#scan-networks');
  const scanEmpty = document.querySelector('#scan-empty');
  const wifiChosen = document.querySelector('#wifi-chosen');
  const wifiChosenName = document.querySelector('#wifi-chosen-name');
  const wifiSsidRow = document.querySelector('#wifi-ssid-row');
  const aboutFirmware = document.querySelector('#about-firmware');
  const aboutBuilt = document.querySelector('#about-built');
  const aboutWeb = document.querySelector('#about-web');
  const aboutIdf = document.querySelector('#about-idf');
  const aboutModuleLabel = document.querySelector('#about-module-label');
  const aboutModule = document.querySelector('#about-module');
  const aboutNotice = document.querySelector('#about-notice');
  const aboutAuthor = document.querySelector('#about-author');
  const yandexStatus = document.querySelector('#yandex-status');
  const yandexCodeBlock = document.querySelector('#yandex-code-block');
  const yandexUrl = document.querySelector('#yandex-url');
  const yandexCode = document.querySelector('#yandex-code');
  const yandexCountdown = document.querySelector('#yandex-countdown');
  const yandexLink = document.querySelector('#yandex-link');
  const yandexCancel = document.querySelector('#yandex-cancel');
  const yandexForget = document.querySelector('#yandex-forget');
  const yandexRefresh = document.querySelector('#yandex-refresh');
  const yandexStationsBlock = document.querySelector('#yandex-stations-block');
  const yandexStations = document.querySelector('#yandex-stations');
  const yandexStationsEmpty = document.querySelector('#yandex-stations-empty');
  const deviceStatus = document.querySelector('#device-status');
  const deviceTimezone = document.querySelector('#device-timezone');
  const sleepSelect = document.querySelector('#sleep-select');
  const alarmDayChips = Array.from(document.querySelectorAll('#device-alarm-days [data-day]'));
  const alarmOffDayChips =
    Array.from(document.querySelectorAll('#device-alarm-off-days [data-day]'));
  const alarmOffDaysRow = document.querySelector('#device-alarm-off-days-row');
  const alarmOffNote = document.querySelector('#device-alarm-off-note');
  const alarmDaysRow = document.querySelector('#device-alarm-days-row');
  const alarmStation = document.querySelector('#device-alarm-station');
  const alarmFmStation = document.querySelector('#device-alarm-fm-station');
  const alarmSourceFm = document.querySelector('#device-alarm-source option[value="fm"]');
  // Rows the field table cannot gate on its own: each hangs on two settings.
  const alarmRows = {
    source: document.querySelector('#device-alarm-source-row'),
    station: document.querySelector('#device-alarm-station-row'),
    fmStation: document.querySelector('#device-alarm-fm-station-row'),
  };
  const backupStatus = document.querySelector('#backup-status');
  const backupFile = document.querySelector('#backup-file');
  const backupRestore = document.querySelector('#backup-restore');
  const deviceBrightness = document.querySelector('#device-brightness');
  const ws2812Group = document.querySelector('#device-ws2812-group');
  const ws2812Enabled = document.querySelector('#device-ws2812-enabled');
  const ws2812Brightness = document.querySelector('#device-ws2812-brightness');
  const deviceIdleBrightness = document.querySelector('#device-idle-brightness');
  const deviceVolumeStep = document.querySelector('#device-volume-step');
  const deviceFmGain = document.querySelector('#device-fm-gain');
  const deviceScreensaverAfter = document.querySelector('#device-screensaver-after');
  const weatherNowRow = document.querySelector('#device-weather-now-row');
  const weatherNow = document.querySelector('#device-weather-now');
  /* The device's own settings screen, field for field, in the order and with
     the wording it uses - so that "Скроллинг: Влево-вправо" means the same
     thing in both places. `row` and `gate` belong to the fields the device
     itself can be without: a build with no Yandex Music or no media server has
     no switch for it, and a board with only one place to go has no home screen
     to choose. */
  const deviceFields = [
    {field: 'language', kind: 'choice', node: document.querySelector('#device-language')},
    {field: 'home_screen', kind: 'choice', node: document.querySelector('#device-home-screen'),
     row: document.querySelector('#device-home-screen-row'), gate: 'home_screen'},
    /* Which way the encoder turns the carousel. Only the carousel has one, so
       the row is there only while the carousel is the home screen. */
    {field: 'feed_reverse', kind: 'switch', node: document.querySelector('#device-feed-reverse'),
     row: document.querySelector('#device-feed-reverse-row'), gate: 'home_screen',
     when: {field: 'home_screen', is: 'feed'}},
    {field: 'scroll', kind: 'choice', node: document.querySelector('#device-scroll')},
    // The minimal style draws the buffer one way only.
    {field: 'buffer_view', kind: 'choice', node: document.querySelector('#device-buffer-view'),
     row: document.querySelector('#device-buffer-view-row'), when: {field: 'style', not: 'minimal'}},
    {field: 'autoplay', kind: 'switch', node: document.querySelector('#device-autoplay')},
    {field: 'power_restore', kind: 'choice', node: document.querySelector('#device-power-restore'),
     row: document.querySelector('#device-power-restore-row'), gate: 'sleep'},
    {field: 'files_end', kind: 'choice', node: document.querySelector('#device-files-end')},
    {field: 'yandex_music', kind: 'switch', node: document.querySelector('#device-yandex'),
     row: document.querySelector('#device-yandex-row'), gate: 'yandex_music'},
    {field: 'dlna', kind: 'switch', node: document.querySelector('#device-dlna'),
     row: document.querySelector('#device-dlna-row'), gate: 'dlna'},
    {field: 'bt_output', kind: 'switch', node: document.querySelector('#device-bt-output'),
     row: document.querySelector('#bt-output-block'), gate: 'bt_output'},
    {field: 'timezone', kind: 'choice', node: deviceTimezone},
    {field: 'ntp_server', kind: 'text', node: document.querySelector('#device-ntp')},
    /* Empty means the built-in name; the placeholder says what that is. */
    {field: 'device_name', kind: 'text', node: document.querySelector('#device-name'),
     placeholderField: 'device_name_default'},
    {field: 'weather', kind: 'choice', node: document.querySelector('#device-weather')},
    {field: 'weather_latitude', kind: 'text',
     node: document.querySelector('#device-weather-latitude')},
    {field: 'weather_longitude', kind: 'text',
     node: document.querySelector('#device-weather-longitude')},
    /* A secret: sent like a text field, never sent back. The row exists only
       while the service that wants it is the chosen one. */
    {field: 'openweathermap_key', kind: 'secret',
     node: document.querySelector('#device-weather-key'),
     row: document.querySelector('#device-weather-key-row')},
    {field: 'brightness', kind: 'number', node: deviceBrightness,
     output: document.querySelector('#device-brightness-value')},
    {field: 'ws2812_enabled', kind: 'switch', node: ws2812Enabled,
     row: ws2812Group},
    {field: 'ws2812_brightness', kind: 'number', node: ws2812Brightness,
     output: document.querySelector('#device-ws2812-brightness-value'),
     row: document.querySelector('#device-ws2812-brightness-row')},
    /* Only on a board with a light sensor. While it is on, the slider above
       shows the level the sensor chose and cannot be moved. */
    {field: 'auto_brightness', kind: 'switch', node: document.querySelector('#device-auto-brightness'),
     row: document.querySelector('#device-auto-brightness-row'), gate: 'light'},
    {field: 'screensaver', kind: 'choice', node: document.querySelector('#device-screensaver')},
    /* A number picked off a list rather than a slider: the wait is one of six
       steps the device names, and a slider would offer every second between.
       Both rows exist only while the screensaver is on - `when` names the
       field and the value that hides them, the way the device's own screen
       drops the rows. A switch gates its rows through `whenOn` instead: the
       alarm's four are only there while it is on. */
    {field: 'screensaver_seconds', kind: 'number',
     node: document.querySelector('#device-screensaver-after'),
     row: document.querySelector('#device-screensaver-after-row'),
     when: {field: 'screensaver', not: 'off'}},
    /* From the last touch whatever plays, or only once the music has stopped:
       a radio on a shelf that keeps its screen while it plays. */
    {field: 'screensaver_when', kind: 'choice',
     node: document.querySelector('#device-screensaver-when'),
     row: document.querySelector('#device-screensaver-when-row'),
     when: {field: 'screensaver', not: 'off'}},
    {field: 'screensaver_brightness', kind: 'number', node: deviceIdleBrightness,
     output: document.querySelector('#device-idle-brightness-value'),
     row: document.querySelector('#device-idle-brightness-row'),
     when: {field: 'screensaver', not: 'off'}},
    {field: 'alarm_enabled', kind: 'switch', node: document.querySelector('#device-alarm')},
    /* An <input type="time"> hands over "07:30", which is what the device
       stores and what it sends back, so it travels as text like a host
       name. */
    {field: 'alarm_time', kind: 'text', node: document.querySelector('#device-alarm-time'),
     row: document.querySelector('#device-alarm-time-row'), whenOn: 'alarm_enabled'},
    /* The days are not here: seven buttons are one answer, and the rule that
       the last one cannot be turned off has nowhere to live in this table. */
    /* The source and its station have no `row` here: each row hangs on two
       settings at once - the alarm being on and the source - and
       applyAlarmRows() below gates them. */
    {field: 'alarm_source', kind: 'choice', node: document.querySelector('#device-alarm-source')},
    {field: 'alarm_station', kind: 'number', node: alarmStation},
    {field: 'alarm_fm_station', kind: 'number', node: alarmFmStation},
    {field: 'alarm_volume', kind: 'number',
     node: document.querySelector('#device-alarm-volume'),
     output: document.querySelector('#device-alarm-volume-value'),
     row: document.querySelector('#device-alarm-volume-row'), whenOn: 'alarm_enabled'},
    {field: 'alarm_off_enabled', kind: 'switch', node: document.querySelector('#device-alarm-off')},
    {field: 'alarm_off_time', kind: 'text', node: document.querySelector('#device-alarm-off-time'),
     row: document.querySelector('#device-alarm-off-time-row'), whenOn: 'alarm_off_enabled'},
    // Ungated: the sleep timer ends the same way, switch-off alarm or not.
    {field: 'timer_off', kind: 'choice', node: document.querySelector('#device-timer-off')},
    {field: 'flip_vertical', kind: 'switch', node: document.querySelector('#device-flip-vertical')},
    {field: 'flip_horizontal', kind: 'switch',
     node: document.querySelector('#device-flip-horizontal')},
    {field: 'invert_colors', kind: 'switch', node: document.querySelector('#device-invert-colors')},
    {field: 'style', kind: 'choice', node: document.querySelector('#device-style')},
    {field: 'theme', kind: 'choice', node: document.querySelector('#device-theme')},
    {field: 'theme_ground', kind: 'text', node: document.querySelector('#device-theme-ground'),
     row: document.querySelector('#device-theme-ground-row'), when: {field: 'theme', is: 'custom'}},
    {field: 'theme_text', kind: 'text', node: document.querySelector('#device-theme-text'),
     row: document.querySelector('#device-theme-text-row'), when: {field: 'theme', is: 'custom'}},
    {field: 'theme_artist', kind: 'text', node: document.querySelector('#device-theme-artist'),
     row: document.querySelector('#device-theme-artist-row'), when: {field: 'theme', is: 'custom'}},
    {field: 'theme_secondary', kind: 'text', node: document.querySelector('#device-theme-secondary'),
     row: document.querySelector('#device-theme-secondary-row'), when: {field: 'theme', is: 'custom'}},
    {field: 'theme_dim', kind: 'text', node: document.querySelector('#device-theme-dim'),
     row: document.querySelector('#device-theme-dim-row'), when: {field: 'theme', is: 'custom'}},
    {field: 'theme_accent', kind: 'text', node: document.querySelector('#device-theme-accent'),
     row: document.querySelector('#device-theme-accent-row'), when: {field: 'theme', is: 'custom'}},
    {field: 'theme_saver', kind: 'text', node: document.querySelector('#device-theme-saver'),
     row: document.querySelector('#device-theme-saver-row'), when: {field: 'theme', is: 'custom'}},
    // The lit icon in the player's row of sources.
    {field: 'theme_source', kind: 'text', node: document.querySelector('#device-theme-source'),
     row: document.querySelector('#device-theme-source-row'), when: {field: 'theme', is: 'custom'}},
    // The minimal style's own theme: two presets and seven colours.
    {field: 'min_theme', kind: 'choice', node: document.querySelector('#device-min-theme')},
    {field: 'min_theme_ground', kind: 'text', node: document.querySelector('#device-min-theme-ground'),
     row: document.querySelector('#device-min-theme-ground-row'), when: {field: 'min_theme', is: 'custom'}},
    {field: 'min_theme_text', kind: 'text', node: document.querySelector('#device-min-theme-text'),
     row: document.querySelector('#device-min-theme-text-row'), when: {field: 'min_theme', is: 'custom'}},
    {field: 'min_theme_artist', kind: 'text', node: document.querySelector('#device-min-theme-artist'),
     row: document.querySelector('#device-min-theme-artist-row'), when: {field: 'min_theme', is: 'custom'}},
    {field: 'min_theme_station', kind: 'text', node: document.querySelector('#device-min-theme-station'),
     row: document.querySelector('#device-min-theme-station-row'), when: {field: 'min_theme', is: 'custom'}},
    {field: 'min_theme_dim', kind: 'text', node: document.querySelector('#device-min-theme-dim'),
     row: document.querySelector('#device-min-theme-dim-row'), when: {field: 'min_theme', is: 'custom'}},
    {field: 'min_theme_accent', kind: 'text', node: document.querySelector('#device-min-theme-accent'),
     row: document.querySelector('#device-min-theme-accent-row'), when: {field: 'min_theme', is: 'custom'}},
    {field: 'min_theme_spectrum', kind: 'text', node: document.querySelector('#device-min-theme-spectrum'),
     row: document.querySelector('#device-min-theme-spectrum-row'), when: {field: 'min_theme', is: 'custom'}},
    {field: 'volume_step', kind: 'number', node: deviceVolumeStep,
     output: document.querySelector('#device-volume-step-value')},
    {field: 'fm_gain', kind: 'number', node: deviceFmGain,
     output: document.querySelector('#device-fm-gain-value'),
     row: document.querySelector('#device-fm-gain-block'), gate: 'fm'},
    {field: 'spdif_output', kind: 'switch', node: document.querySelector('#device-spdif-output'),
     row: document.querySelector('#device-spdif-block'), gate: 'spdif'},
    {field: 'soft_start', kind: 'switch', node: document.querySelector('#device-soft-start')},
    {field: 'radio_covers', kind: 'switch', node: document.querySelector('#device-radio-covers')},
    {field: 'song_id', kind: 'choice', node: document.querySelector('#device-song-id')},
  ];

  const reconnectDelays = Object.freeze([500, 1000, 2000, 4000, 8000]);
  const passwordErrors = new Set([2, 15, 202, 204]);
  let socket = null;
  let reconnectTimer = null;
  let reconnectAttempt = 0;
  let requestSequence = 0;
  let lastRevision = null;
  let haveSnapshot = false;
  let connected = false;
  let saveInFlight = false;
  let saveAccepted = false;
  let expectedSsid = '';
  let pendingRequestId = '';
  // Forgetting, reordering and switching a network off share one slot: the
  // device runs them one at a time, and two at once would only queue anyway.
  let editRequestId = '';
  /* What the edit was supposed to do, kept until the list proves it happened.
     The acknowledgement cannot: it says the command was queued, and the work
     runs on the device afterwards - a name that is no longer saved, or a busy
     device, is refused there with nothing sent back. So the answer is read off
     the list itself, and a timeout says so when it never changes. */
  let editPending = null;
  let editTimer = null;
  let apMode = false;
  // The name the form is about to send. Empty means it is typed in instead,
  // which is how a hidden network and "Другая сеть…" are reached.
  let chosenSsid = '';
  let scanTimer = null;
  let scanning = false;
  let scanRequested = false;
  // The last Wi-Fi state the device sent. Read before an edit is sent: the
  // device refuses one while a save is still waiting for its IP, and a refusal
  // it never hears about is worse than a button that says why it is not ready.
  let lastWifi = null;
  let yandexTimer = null;
  let yandexBusy = false;
  let deviceBusy = false;
  /* The light sensor sets the brightness: the slider is a reading then, and
     it reaches down to the sensor's lowest, below the hand's. */
  let brightnessSensed = false;
  let brightnessMin = deviceBrightness.min || '10';
  const SENSED_BRIGHTNESS_MIN = '5';
  // The field whose handle is being held right now, if any. A push from the
  // device must not move a control the visitor has hold of.
  let deviceHeld = '';

  function isObject(value) {
    return value !== null && typeof value === 'object' && !Array.isArray(value);
  }


  function safeString(value, fallback = '') {
    return typeof value === 'string' ? value : fallback;
  }

  function normalizeWifi(value) {
    const wifi = isObject(value) ? value : {};
    return {
      mode: safeString(wifi.mode, 'unknown'),
      active_ssid: safeString(wifi.active_ssid),
      ip: safeString(wifi.ip),
      host: safeString(wifi.host),
      save_pending: wifi.save_pending === true,
      wired: wifi.wired === true,
      last_error: Number.isSafeInteger(wifi.last_error) ? wifi.last_error : 0,
      // The order is the order the device tries them in, so it is never sorted
      // here: the first row is the one that gets the first attempt.
      saved: Array.isArray(wifi.saved)
        ? wifi.saved
            .filter((item) => isObject(item) && typeof item.ssid === 'string' && item.ssid)
            .map((item) => ({ssid: item.ssid, blocked: item.blocked === true}))
        : [],
    };
  }

  function setConnected(value) {
    connected = value;
    socketState.textContent = value ? t('wifi.connected') : t('wifi.no_link');
    socketState.classList.toggle('is-online', value);
    socketState.classList.toggle('is-offline', !value);
    socketState.classList.remove('is-connecting');
    submitButton.disabled = !value || saveInFlight;
  }

  function networkButton(label, action, ssid) {
    const button = document.createElement('button');
    button.type = 'button';
    button.textContent = label;
    button.classList.add('secondary-button');
    button.dataset.action = action;
    button.dataset.ssid = ssid;
    button.addEventListener('click', () => editNetwork(action, ssid));
    return button;
  }

  function tag(label) {
    const node = document.createElement('span');
    node.textContent = label;
    node.classList.add('network-tag');
    return node;
  }

  function renderSavedNetworks(wifi) {
    const rows = wifi.saved.map((network, index) => {
      const row = document.createElement('li');
      const name = document.createElement('span');
      name.textContent = network.ssid;
      name.classList.add('network-name');
      row.append(name);
      // Only worth saying when there is a choice to be first among.
      if (index === 0 && wifi.saved.length > 1) row.append(tag(t('wifi.first')));
      if (network.blocked) row.append(tag(t('wifi.disabled_until_reboot')));
      if (index > 0) row.append(networkButton(t('wifi.make_first'), 'wifi.prioritize', network.ssid));
      if (wifi.mode === 'sta_connected' && network.ssid === wifi.active_ssid) {
        row.append(networkButton(t('wifi.disconnect'), 'wifi.disconnect', network.ssid));
      }
      row.append(networkButton(t('wifi.forget'), 'wifi.forget', network.ssid));
      return row;
    });
    savedNetworks.replaceChildren(...rows);
    savedNetworks.hidden = rows.length === 0;
    savedNetworksEmpty.hidden = rows.length !== 0;
  }

  function failureText(error) {
    if (passwordErrors.has(error)) return t('wifi.bad_password');
    // ESP_ERR_NO_MEM as the device reports it: the list holds five networks and
    // this one would have been the sixth. Worth its own words - the visitor can
    // do something about it, unlike a write that failed.
    if (error === 257) return t('wifi.full');
    if (error === 258) return t('wifi.bad_name');
    if (error < 0 || error >= 256) return t('wifi.write_failed');
    if (error === 201) return t('wifi.ap_not_found');
    return t('wifi.connect_failed', {code: error});
  }

  function setWifiStatus(message, error = false) {
    wifiStatus.textContent = message;
    wifiStatus.classList.toggle('is-error', error);
    wifiStatus.classList.remove('is-success');
  }

  /* Forgetting and switching off both take the connection down with them when
     they land on the network this very page is reachable over, so both ask
     first and say so. */
  function editConfirmText(action, ssid, isActive) {
    if (action === 'wifi.forget') {
      return isActive
        ? t('wifi.forget_active_confirm', {ssid}) + t('wifi.page_stops')
        : t('wifi.forget_confirm', {ssid});
    }
    return t('wifi.disconnect_confirm', {ssid}) + t('wifi.page_stops');
  }

  function editSatisfied(wifi) {
    if (!editPending) return false;
    if (editPending.action === 'wifi.forget') {
      return !wifi.saved.some((network) => network.ssid === editPending.ssid);
    }
    if (editPending.action === 'wifi.prioritize') {
      return wifi.saved.length > 0 && wifi.saved[0].ssid === editPending.ssid;
    }
    return wifi.saved.some((network) => network.ssid === editPending.ssid && network.blocked);
  }

  function finishEdit(message, error) {
    if (editTimer !== null) {
      window.clearTimeout(editTimer);
      editTimer = null;
    }
    editPending = null;
    editRequestId = '';
    setWifiStatus(message, error);
  }

  function editNetwork(action, ssid) {
    if (!connected || editPending || !socket || socket.readyState !== WebSocket.OPEN) return;
    if (lastWifi && lastWifi.save_pending) {
      setWifiStatus(t('wifi.busy'), true);
      return;
    }
    const isActive = wifiActive.textContent === ssid;
    if (action !== 'wifi.prioritize' &&
        !window.confirm(editConfirmText(action, ssid, isActive))) {
      return;
    }
    requestSequence += 1;
    editRequestId = `settings-${requestSequence}`;
    setWifiStatus(action === 'wifi.prioritize' ? t('settings.reorder') : t('common.working'));
    const frame = action === 'wifi.disconnect'
      ? {type: 'command', id: editRequestId, action}
      : {type: 'command', id: editRequestId, action, ssid};
    editPending = {action, ssid};
    /* Switching off usually takes this page down with it - the device leaves
       the network the page arrived over - so a timeout here is expected and
       only spoken about while the socket is still up. */
    editTimer = window.setTimeout(() => {
      editTimer = null;
      if (editPending && connected) finishEdit(t('common.device_refused'), true);
    }, 5000);
    socket.send(JSON.stringify(frame));
  }

  function finishSave(message, error = false) {
    wifiStatus.textContent = message;
    wifiStatus.classList.toggle('is-error', error);
    wifiStatus.classList.toggle('is-success', !error && message === t('common.saved'));
    saveInFlight = false;
    saveAccepted = false;
    pendingRequestId = '';
    expectedSsid = '';
    submitButton.disabled = !connected;
    // The form has done its job; leaving it open invites a second attempt at
    // something that already worked.
    if (!error) hideForm();
  }

  /* Shows the password while it is being typed. A field that hides what is in
     it is where a wrong character goes unnoticed, and on a phone keyboard that
     is most of them - so the reveal exists. Kept in a variable rather than read
     back off the input: the state belongs to this page, and reading a DOM
     attribute to decide what to do to it is how the two drift apart.

     Every path that empties the field turns it off again. The field is cleared
     the moment a password is sent, and a form left in "text" would then show
     the *next* password before anyone asked it to. */
  let passwordVisible = false;

  function setPasswordVisible(visible) {
    passwordVisible = visible;
    passwordInput.type = visible ? 'text' : 'password';
    passwordReveal.textContent = visible ? t('common.hide') : t('common.show');
    passwordReveal.setAttribute('aria-pressed', visible ? 'true' : 'false');
  }

  function clearPassword() {
    passwordInput.value = '';
    setPasswordVisible(false);
  }

  function showForm(ssid) {
    chosenSsid = ssid;
    form.hidden = false;
    // Picked off the list of what is around, the name is shown rather than
    // typed: there is nothing to get wrong about it.
    wifiChosen.hidden = !ssid;
    wifiChosenName.textContent = ssid || '—';
    wifiSsidRow.hidden = Boolean(ssid);
    if (!ssid) ssidInput.value = '';
    clearPassword();
    submitButton.disabled = !connected || saveInFlight;
  }

  function hideForm() {
    chosenSsid = '';
    form.hidden = true;
    ssidInput.value = '';
    clearPassword();
  }

  function signalLabel(rssi) {
    const bars = rssi >= -55 ? 4 : rssi >= -67 ? 3 : rssi >= -78 ? 2 : 1;
    return '▮'.repeat(bars) + '▯'.repeat(4 - bars);
  }

  function renderScan(networks) {
    const rows = networks
      .filter((network) => isObject(network) && typeof network.ssid === 'string' && network.ssid)
      .map((network) => {
        const row = document.createElement('li');
        const pick = document.createElement('button');
        pick.type = 'button';
        pick.textContent = network.ssid;
        pick.classList.add('network-name');
        pick.addEventListener('click', () => showForm(network.ssid));
        row.append(pick);
        const rssi = Number.isSafeInteger(network.rssi) ? network.rssi : -100;
        row.append(tag(`${signalLabel(rssi)} ${rssi} dBm`));
        if (network.secure === false) row.append(tag(t('wifi.open_network')));
        return row;
      });
    // A hidden network never announces itself, so there has to be a way in that
    // does not go through the list.
    const other = document.createElement('li');
    const otherPick = document.createElement('button');
    otherPick.type = 'button';
    otherPick.textContent = t('wifi.other_network');
    otherPick.classList.add('network-name');
    otherPick.addEventListener('click', () => showForm(''));
    other.append(otherPick);
    rows.push(other);
    scanNetworks.replaceChildren(...rows);
    scanNetworks.hidden = false;
    scanEmpty.hidden = true;
  }

  function pollScan(attempt) {
    scanTimer = window.setTimeout(() => {
      scanTimer = null;
      window.fetch('/api/wifi-scan')
        .then((response) => response.json())
        .then((body) => {
          const state = safeString(isObject(body) ? body.state : '', 'failed');
          if (state === 'scanning' && attempt < 15) {
            pollScan(attempt + 1);
            return;
          }
          scanning = false;
          if (state !== 'done') {
            scanEmpty.textContent = t('wifi.scan_failed');
            return;
          }
          renderScan(Array.isArray(body.networks) ? body.networks : []);
        })
        .catch(() => {
          scanning = false;
          scanEmpty.textContent = t('wifi.scan_failed');
        });
    }, 700);
  }

  function startScan() {
    if (scanning) return;
    if (scanTimer !== null) {
      window.clearTimeout(scanTimer);
      scanTimer = null;
    }
    scanning = true;
    scanNetworks.replaceChildren();
    scanNetworks.hidden = true;
    scanEmpty.textContent = t('wifi.scanning');
    scanEmpty.hidden = false;
    window.fetch('/api/wifi-scan', {method: 'POST'})
      .then((response) => {
        if (!response.ok) throw new Error('refused');
        pollScan(0);
      })
      .catch(() => {
        scanning = false;
        scanEmpty.textContent = t('wifi.scan_start_failed');
      });
  }

  /* The speaker the module sends to. The list comes from a scan the module
     runs; a click saves the choice through its own endpoint (it is an address
     and a name, not a settings field), and the device applies it the way it
     applies every setting. Polled while the module says it is scanning. */
  const btSpeakers = document.querySelector('#bt-speakers');
  const btSpeakersEmpty = document.querySelector('#bt-speakers-empty');
  const btChosenName = document.querySelector('#bt-chosen-name');
  const btChosenState = document.querySelector('#bt-chosen-state');
  const btScanButton = document.querySelector('#bt-scan');
  const themeResetRow = document.querySelector('#device-theme-reset-row');
  const themeResetButton = document.querySelector('#device-theme-reset');
  const themeClassic = document.querySelector('#device-theme-classic');
  const themeMinimal = document.querySelector('#device-theme-minimal');
  const minThemeResetRow = document.querySelector('#device-min-theme-reset-row');
  const minThemeResetButton = document.querySelector('#device-min-theme-reset');
  /* The style is drawn only at boot, so a change of it asks first whether to
     restart now; until it is either, the list shows what the device holds. */
  const styleBackdrop = document.querySelector('#style-backdrop');
  const styleDialog = document.querySelector('#style-dialog');
  const styleRestartButton = document.querySelector('#style-restart');
  const styleCancelButton = document.querySelector('#style-cancel');
  let styleHeld = '';
  let btTimer = null;
  /* idle | starting (asked, the module not yet begun) | scanning | done */
  let btScan = 'idle';
  let btLoaded = false;

  function renderSpeakers(body) {
    const chosen = safeString(body.chosen);
    const chosenName = safeString(body.chosen_name);
    btChosenName.textContent = chosen ? (chosenName || chosen) : t('bt.none');
    /* The phone has the module: the speaker waits, and so does the search -
       the button is off rather than opening a search that ends at once. */
    const phone = body.phone === true;
    const connected = body.connected === true;
    btChosenState.textContent = chosen
      ? (phone ? t('bt.phone') : connected ? t('bt.connected') : t('bt.disconnected'))
      : '';
    /* The speakers known come first and stay: a tap chooses, "forget"
       unpairs. What a scan found follows, without those already known. */
    const valid = (speaker) => isObject(speaker) && typeof speaker.address === 'string';
    const known = (Array.isArray(body.known) ? body.known : []).filter(valid);
    const found = (Array.isArray(body.found) ? body.found : []).filter(valid)
      .filter((speaker) => !known.some((entry) => entry.address === speaker.address));
    const pickButton = (speaker) => {
      const pick = document.createElement('button');
      pick.type = 'button';
      const name = safeString(speaker.name) || t('bt.unnamed');
      pick.textContent = name;
      pick.classList.add('network-name');
      pick.addEventListener('click', () => chooseSpeaker(speaker.address, name));
      return pick;
    };
    const rows = known.map((speaker) => {
      const row = document.createElement('li');
      row.append(pickButton(speaker));
      if (speaker.address === chosen) {
        row.append(tag(phone ? '✓' : connected ? t('bt.playing') : '✓'));
      }
      const forget = document.createElement('button');
      forget.type = 'button';
      forget.textContent = t('bt.forget');
      forget.classList.add('secondary-button');
      forget.addEventListener('click', () => forgetSpeaker(speaker.address));
      row.append(forget);
      return row;
    }).concat(found.map((speaker) => {
      const row = document.createElement('li');
      row.append(pickButton(speaker));
      const rssi = Number.isSafeInteger(speaker.rssi) ? speaker.rssi : -100;
      row.append(tag(`${signalLabel(rssi)} ${rssi} dBm`));
      return row;
    }));
    btSpeakers.replaceChildren(...rows);
    btSpeakers.hidden = rows.length === 0;
    /* The line under the list follows the page's own idea of the scan, not
       the device's flag alone: the first answer after the click comes before
       the module has begun, and "nothing found" for that instant, then
       "looking" a second later, was a line that flashed shut and open. */
    if (body.scanning === true) btScan = 'scanning';
    else if (btScan === 'scanning') btScan = 'done';
    /* The button itself shows the scan: pressed down and saying so while it
       runs, so a second press is not a press that did nothing. */
    const running = btScan === 'starting' || btScan === 'scanning';
    btScanButton.disabled = phone || running;
    btScanButton.textContent = running ? t('bt.scanning_button') : t('bt.scan');
    if (phone) {
      btSpeakersEmpty.textContent = t('bt.phone_note');
      btSpeakersEmpty.hidden = false;
    } else if (btScan === 'starting' || btScan === 'scanning') {
      btSpeakersEmpty.textContent = t('bt.scanning');
      btSpeakersEmpty.hidden = false;
    } else if (btScan === 'done' && found.length === 0) {
      btSpeakersEmpty.textContent = t('bt.scan_empty');
      btSpeakersEmpty.hidden = false;
    } else {
      btSpeakersEmpty.hidden = true;
    }
  }

  function forgetSpeaker(address) {
    window.fetch('/api/bt/forget', {
      method: 'POST',
      headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({address}),
    })
      .then((response) => response.json())
      .then((body) => { if (isObject(body)) renderSpeakers(body); })
      .catch(() => {});
  }

  function pollSpeakers(attempt) {
    btTimer = window.setTimeout(() => {
      window.fetch('/api/bt/speakers', {cache: 'no-store'})
        .then((response) => response.json())
        .then((body) => {
          if (!isObject(body)) throw new Error('bad body');
          renderSpeakers(body);
          /* On until the module has begun and finished; a module that never
             begins is given up on after the attempts. */
          if ((btScan === 'starting' || btScan === 'scanning') && attempt < 30) {
            pollSpeakers(attempt + 1);
          } else {
            btTimer = null;
            if (btScan === 'starting') {
              btScan = 'idle';
              btScanButton.disabled = false;
              btScanButton.textContent = t('bt.scan');
              btSpeakersEmpty.textContent = t('bt.scan_failed');
              btSpeakersEmpty.hidden = false;
            }
          }
        })
        .catch(() => {
          btTimer = null;
          btScan = 'idle';
          btScanButton.disabled = false;
          btScanButton.textContent = t('bt.scan');
          btSpeakersEmpty.textContent = t('bt.scan_failed');
          btSpeakersEmpty.hidden = false;
        });
    }, 1000);
  }

  function startSpeakerScan() {
    if (btTimer !== null || btScanButton.disabled) return;
    btScan = 'starting';
    btScanButton.disabled = true;
    btScanButton.textContent = t('bt.scanning_button');
    btSpeakersEmpty.textContent = t('bt.scanning');
    btSpeakersEmpty.hidden = false;
    window.fetch('/api/bt/speakers?scan=1', {cache: 'no-store'})
      .then((response) => response.json())
      .then((body) => {
        if (!isObject(body)) throw new Error('bad body');
        renderSpeakers(body);
        /* The module may have had to change role first; the scan itself
           starts a moment later, so the poll goes on either way. */
        pollSpeakers(0);
      })
      .catch(() => {
        btScan = 'idle';
        btScanButton.disabled = false;
        btScanButton.textContent = t('bt.scan');
        btSpeakersEmpty.textContent = t('bt.scan_failed');
        btSpeakersEmpty.hidden = false;
      });
  }

  function chooseSpeaker(address, name) {
    window.fetch('/api/bt/speaker', {
      method: 'POST',
      headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({address, name: address ? name : ''}),
    })
      .then((response) => response.json())
      .then((body) => { if (isObject(body)) renderSpeakers(body); })
      .catch(() => {});
  }

  /* The speaker connects and drops on its own - switched off, walked out of
     range, back again - and no frame carries that, so the line beside the
     switch is re-read every few seconds while the page is on screen. Not
     during a scan: that poll refreshes it already. */
  let btRefreshTimer = null;
  function scheduleSpeakerRefresh() {
    if (btRefreshTimer !== null) return;
    btRefreshTimer = window.setTimeout(() => {
      btRefreshTimer = null;
      if (document.hidden || btTimer !== null) {
        scheduleSpeakerRefresh();
        return;
      }
      loadSpeakers();
    }, 4000);
  }

  function loadSpeakers() {
    window.fetch('/api/bt/speakers', {cache: 'no-store'})
      .then((response) => response.json())
      .then((body) => { if (isObject(body)) renderSpeakers(body); })
      .catch(() => {})
      .finally(scheduleSpeakerRefresh);
  }

  btScanButton.addEventListener('click', startSpeakerScan);

  /* The remote control has a page of its own - learning thirty keys is not a
     card's worth of rows - and this page only says whether there is one to
     go to: the receiver is a part of the board, and a board without it has
     nothing to learn. */
  const remoteCard = document.querySelector('#remote-card');
  function applyRemote(payload) {
    const available = isObject(payload.available) ? payload.available : {};
    remoteCard.hidden = available.remote !== true;
  }

  function applyWifiMode(wifi) {
    const wasApMode = apMode;
    /* The setup AP exactly, not merely "not connected": while an attempt is
       still running the radio is busy with it, and a scan would interrupt the
       very connection it is meant to help set up. */
    apMode = wifi.mode === 'ap_setup';
    wifiScanBlock.hidden = !apMode;
    wifiScan.hidden = !apMode;
    // With no network the list of what is around is the way in, so there is
    // nothing for "Добавить сеть" to open that is not already open.
    wifiAdd.hidden = apMode;
    if (apMode && !wasApMode) hideForm();
    if (apMode && !scanRequested) {
      scanRequested = true;
      startScan();
    }
    if (!apMode) scanRequested = false;
  }

  function applyWifi(value) {
    const wifi = normalizeWifi(value);
    lastWifi = wifi;
    const editDone = editSatisfied(wifi);
    wifiActive.textContent = wifi.wired ? t('wifi.wired_active') : wifi.active_ssid || '—';
    wifiIp.textContent = wifi.ip || '—';
    // Answered over mDNS only once the station is on the network.
    wifiHost.textContent = wifi.ip && wifi.host ? `${wifi.host}.local` : '—';
    renderSavedNetworks(wifi);
    applyWifiMode(wifi);
    if (editDone) {
      finishEdit(t('common.ready'), false);
      return;
    }

    if (!saveInFlight) {
      if (wifi.save_pending) {
        saveInFlight = true;
        wifiStatus.textContent = t('wifi.connecting');
        wifiStatus.classList.remove('is-error', 'is-success');
      } else if (wifi.last_error !== 0) {
        wifiStatus.textContent = failureText(wifi.last_error);
        wifiStatus.classList.add('is-error');
      } else {
        wifiStatus.textContent = wifi.wired ? t('wifi.wired')
          : wifi.mode === 'sta_connected' ? t('wifi.connected') : t('wifi.setup_ready');
        wifiStatus.classList.remove('is-error', 'is-success');
      }
      submitButton.disabled = !connected || saveInFlight;
      return;
    }

    if (wifi.save_pending) {
      wifiStatus.textContent = t('wifi.connecting');
      wifiStatus.classList.remove('is-error', 'is-success');
      submitButton.disabled = true;
      return;
    }
    if (wifi.last_error !== 0) {
      finishSave(failureText(wifi.last_error), true);
      return;
    }
    if (!expectedSsid) {
      finishSave(wifi.mode === 'sta_connected' ? t('common.saved') : t('wifi.setup_ready'));
      return;
    }
    /* On the cable the radio stays off: the network is written without a
       join to prove it, and tried when the cable goes. */
    if (saveAccepted && wifi.wired && wifi.saved.some((network) => network.ssid === expectedSsid)) {
      finishSave(t('wifi.saved_wired'));
      return;
    }
    if (saveAccepted && wifi.mode === 'sta_connected' &&
        wifi.active_ssid === expectedSsid &&
        wifi.saved.some((network) => network.ssid === expectedSsid)) {
      finishSave(t('common.saved'));
    }
  }

  function validRevision(message) {
    return Number.isSafeInteger(message.revision) && message.revision >= 0;
  }

  function handleCommandResult(message) {
    const id = safeString(message.id);
    if (editRequestId && id === editRequestId) {
      // A refusal is final; an acceptance only means it was queued, so that
      // one keeps waiting for the list to change.
      if (message.ok !== true) {
        finishEdit(safeString(message.error, t('common.command_failed')), true);
      } else if (lastWifi && editSatisfied(lastWifi)) {
        // Already the way it was asked to be - a reorder of a network that is
        // first anyway. Nothing will change, so nothing will arrive to prove it.
        finishEdit(t('common.ready'), false);
      }
      return;
    }
    if (!saveInFlight || id !== pendingRequestId) return;
    if (message.ok === true) {
      saveAccepted = true;
      return;
    }
    finishSave(safeString(message.error, t('common.command_failed')), true);
  }

  function handleMessage(event) {
    let message;
    try { message = JSON.parse(event.data); } catch (_error) { return; }
    if (!isObject(message) || typeof message.type !== 'string') return;
    if (message.type === 'command.result') {
      handleCommandResult(message);
      return;
    }
    if (message.type === 'snapshot') {
      if (!validRevision(message) || (haveSnapshot && message.revision <= lastRevision)) return;
      lastRevision = message.revision;
      haveSnapshot = true;
      applyWifi(message.wifi);
      // Absent until the device has published its own; the REST load on page
      // open is what fills the fields in the meantime.
      if (isObject(message.settings)) applyLiveSettings(message.settings);
      /* Beside the settings and not inside them, because it is not one - see
         applySleepTimer(). The REST document carries it inside, where it is
         one member of the page's own document. */
      applySleepTimer(message.sleep);
      return;
    }
    if (message.type === 'wifi.update') {
      if (!haveSnapshot || !validRevision(message) || message.revision <= lastRevision) return;
      lastRevision = message.revision;
      applyWifi(message.wifi);
      return;
    }
    if (message.type === 'settings.update') {
      if (!haveSnapshot || !validRevision(message) || message.revision <= lastRevision) return;
      lastRevision = message.revision;
      applyLiveSettings(message.settings);
      applySleepTimer(message.sleep);
    }
  }

  function submitWifi(event) {
    event.preventDefault();
    // Picked off the list of what is around, or typed in when it was not there.
    const ssid = chosenSsid || ssidInput.value.trim();
    const password = passwordInput.value;
    clearPassword();
    if (!connected || saveInFlight || !socket || socket.readyState !== WebSocket.OPEN) return;
    if (!ssid) {
      wifiStatus.textContent = t('wifi.need_ssid');
      wifiStatus.classList.add('is-error');
      return;
    }
    requestSequence += 1;
    pendingRequestId = `settings-${requestSequence}`;
    expectedSsid = ssid;
    saveInFlight = true;
    saveAccepted = false;
    wifiStatus.textContent = t('common.checking');
    wifiStatus.classList.remove('is-error', 'is-success');
    submitButton.disabled = true;
    const frame = JSON.stringify({
      type: 'command', id: pendingRequestId, action: 'wifi.save', ssid, password,
    });
    socket.send(frame);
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

  function connect() {
    if (socket && (socket.readyState === WebSocket.OPEN || socket.readyState === WebSocket.CONNECTING)) return;
    const protocol = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
    socketState.textContent = reconnectAttempt === 0 ? t('wifi.connecting') : t('wifi.no_link');
    socketState.classList.add('is-connecting');
    const currentSocket = new WebSocket(`${protocol}//${window.location.host}/ws`);
    socket = currentSocket;
    lastRevision = null;
    haveSnapshot = false;
    currentSocket.addEventListener('open', () => {
      if (socket !== currentSocket) return;
      reconnectAttempt = 0;
      setConnected(true);
    });
    currentSocket.addEventListener('message', (event) => {
      if (socket === currentSocket) handleMessage(event);
    });
    currentSocket.addEventListener('close', () => {
      if (socket !== currentSocket) return;
      socket = null;
      setConnected(false);
      scheduleReconnect();
    });
    currentSocket.addEventListener('error', () => {
      if (socket === currentSocket) currentSocket.close();
    });
  }

  /* The device settings run over REST for the same reason the Yandex section
     below does: they change when someone changes them and never on their own,
     so they have no business in the diff stream that carries the player.

     Neither this page nor the device screen owns them - both write settings.csv
     through the same setters, and the device is told to re-read after a write
     from here. That also means the values shown were read when the page loaded:
     turn the knob on the device and this page will not notice until it is
     reloaded. */

  /* A change made at the device - the volume knob, the encoder in the settings
     screen, a button on the front. It arrives over the socket rather than
     being polled, because settings.csv is eleven reads and nothing else would
     say when it had changed.

     Dropped outright while a control is held or a write of ours is in flight:
     the device pushes about four times a second, and the next one is 250 ms
     away. */
  function applyLiveSettings(payload) {
    if (deviceBusy || deviceHeld !== '') return;
    applyDeviceSettings(payload);
  }

  function setDeviceDisabled(disabled) {
    for (const entry of deviceFields) entry.node.disabled = disabled;
    deviceBrightness.disabled = disabled || brightnessSensed;
    sleepSelect.disabled = disabled;
    for (const chip of alarmDayChips) chip.disabled = disabled;
    for (const chip of alarmOffDayChips) chip.disabled = disabled;
  }

  /* The zones come from the device rather than sitting in the markup: the list
     lives in the firmware, and a page carrying its own copy would offer a zone
     the device cannot translate the day one is added. Only the REST document
     carries it - a live update leaves the options alone. */
  function fillTimezones(zones) {
    if (!Array.isArray(zones) || zones.length === 0) return;
    const ids = zones.map((zone) => zone && zone.id).join('\n');
    if (deviceTimezone.dataset.zones === ids) return;
    deviceTimezone.dataset.zones = ids;
    deviceTimezone.replaceChildren(...zones.map((zone) => {
      const option = document.createElement('option');
      option.value = String(zone.id);
      option.textContent = String(zone.label === undefined ? zone.id : zone.label);
      return option;
    }));
  }

  /* The waits the device offers, as it names them. The page carries a
     default list so it is usable before the answer arrives; the device's
     replaces it, so a step added in the firmware needs no page change. */
  function fillSecondsChoices(choices) {
    if (!Array.isArray(choices) || choices.length === 0) return;
    if (!choices.every((value) => Number.isSafeInteger(value) && value > 0)) return;
    const key = choices.join(',');
    if (deviceScreensaverAfter.dataset.choices === key) return;
    deviceScreensaverAfter.dataset.choices = key;
    deviceScreensaverAfter.replaceChildren(...choices.map((value) => {
      const option = document.createElement('option');
      option.value = String(value);
      option.textContent = String(value);
      return option;
    }));
  }

  /* The sleep timer. It sits among the device settings on this page and
     behaves like them, but it goes to its own endpoint and is never written to
     the card: what would be saved is a deadline - see sleep_timer.h. The
     lengths: a quarter of an hour apart up to an hour, then the two somebody
     puts a whole record on for. */
  const sleepChoices = [0, 15, 30, 45, 60, 90, 120];

  function renderSleepChoices() {
    const chosen = sleepSelect.value;
    sleepSelect.replaceChildren(...sleepChoices.map((minutes) => {
      const option = document.createElement('option');
      option.value = String(minutes);
      option.textContent = minutes === 0 ? t('sleep.off') : t('sleep.minutes', {n: minutes});
      return option;
    }));
    sleepSelect.value = chosen === '' ? '0' : chosen;
  }

  /* Both the REST document and the live frame carry it, in the same shape.
     Left alone while the menu is open under a finger. */
  function applySleepTimer(payload) {
    if (!isObject(payload) || !Number.isSafeInteger(payload.minutes)) return;
    if (document.activeElement === sleepSelect) return;
    sleepSelect.value = String(payload.minutes);
  }

  function sendSleepTimer(minutes) {
    sleepSelect.disabled = true;
    window.fetch('/api/sleep-timer', {
      method: 'POST',
      headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({minutes}),
    })
      .then((response) => {
        if (!response || response.ok !== true) throw new Error('request failed');
        return response.json();
      })
      // What the device now holds, not what was asked for: it is the one that
      // decides, and it is what the player page will be counting down.
      .then((payload) => {
        applySleepTimer(payload);
        deviceStatus.textContent = t('common.saved');
        deviceStatus.classList.remove('is-error');
        deviceStatus.classList.add('is-success');
      })
      .catch(() => {
        deviceStatus.textContent = t('sleep.failed');
        deviceStatus.classList.remove('is-success');
        deviceStatus.classList.add('is-error');
      })
      .then(() => { sleepSelect.disabled = false; });
  }

  /* The alarm's days: seven buttons carrying the device's own bits, Sunday as
     bit 0 the way struct tm counts, Monday first for the reader.
   
     One rule, and it is refused here as well as in the firmware: the last day
     standing cannot be turned off. An alarm switched on with no day to ring on
     is the one state worth making unreachable - it looks armed and never goes
     off. */
  const ALARM_DAYS_ALL = 0x7f;

  /* One set of chips and the field it writes: the alarm's and the
     switch-off alarm's work the same way, each on its own mask. */
  function dayPicker(chips, field) {
    let days = ALARM_DAYS_ALL;
    function render() {
      for (const chip of chips) {
        const bit = 1 << Number.parseInt(chip.dataset.day, 10);
        const on = (days & bit) !== 0;
        chip.classList.toggle('is-on', on);
        chip.setAttribute('aria-pressed', on ? 'true' : 'false');
      }
    }
    function apply(mask) {
      if (!Number.isSafeInteger(mask) || mask <= 0 || mask > ALARM_DAYS_ALL) return;
      days = mask;
      render();
    }
    function toggle(chip) {
      const bit = 1 << Number.parseInt(chip.dataset.day, 10);
      const next = days ^ bit;
      if (next === 0) {
        deviceStatus.textContent = t('alarm.one_day');
        deviceStatus.classList.remove('is-success');
        deviceStatus.classList.add('is-error');
        return;
      }
      apply(next);
      sendDeviceChange(field, next);
    }
    function bind() {
      for (const chip of chips) chip.addEventListener('click', () => { toggle(chip); });
      render();
    }
    return {apply, bind};
  }
  const alarmDayPicker = dayPicker(alarmDayChips, 'alarm_days');
  const alarmOffDayPicker = dayPicker(alarmOffDayChips, 'alarm_off_days');

  /* The station picker. Off /api/stations with the source named rather than
     out of the playlist file: what the alarm stores is a row number, and the
     device is what numbers the rows - a browser counting lines of a CSV would
     be one malformed line away from dialling something else.

     The number may arrive before the list does, since they come from two
     requests, so it is kept here and applied again once the options exist. */
  let alarmStationWanted = 0;
  // Whether the options are there yet, and whether they are the empty-playlist
  // line. Kept here rather than read back off the <select>, which is one more
  // thing that can be in a state nobody expected.
  let alarmStationsFilled = false;
  let alarmStationsEmpty = false;
  let alarmStationEmptyOption = null;

  function fillAlarmStations(labels) {
    alarmStationsFilled = true;
    alarmStationsEmpty = labels.length === 0;
    if (alarmStationsEmpty) {
      alarmStationEmptyOption = document.createElement('option');
      alarmStationEmptyOption.value = '0';
      alarmStationEmptyOption.textContent = t('alarm.no_stations');
      alarmStation.replaceChildren(alarmStationEmptyOption);
      return;
    }
    alarmStationEmptyOption = null;
    alarmStation.replaceChildren(...labels.map((label, index) => {
      const option = document.createElement('option');
      option.value = String(index + 1);
      // The number the device itself shows, counting from one.
      option.textContent = `${index + 1}. ${label}`;
      return option;
    }));
    alarmStation.value = String(alarmStationWanted);
    // A station number the playlist no longer reaches: a <select> answers ''
    // to that, and the first row is the honest thing to show instead.
    if (alarmStation.value === '') alarmStation.value = '1';
  }

  function loadAlarmStations() {
    window.fetch('/api/stations?source=internet_radio', {headers: {Accept: 'application/json'}})
      .then((response) => {
        if (!response || response.ok !== true) throw new Error('request failed');
        return response.json();
      })
      .then((payload) => {
        if (!isObject(payload) || !Array.isArray(payload.items)) return;
        fillAlarmStations(payload.items.map((item) => (
          isObject(item) && typeof item.label === 'string' ? item.label : '')));
      })
      // A picker that could not be filled keeps whatever it had; the rest of
      // the page is still usable, and the alarm keeps the station it was set
      // to either way.
      .catch(() => {});
  }

  /* The FM presets for the alarm, the same way and for the same reason as the
     radio's stations above: the device numbers the rows. Asked once, and only
     on a board with a tuner. */
  let alarmFmWanted = 0;
  let alarmFmFilled = false;
  let alarmFmEmpty = false;
  let alarmFmLoaded = false;

  function fillAlarmFmStations(labels) {
    alarmFmFilled = true;
    alarmFmEmpty = labels.length === 0;
    if (alarmFmEmpty) {
      const option = document.createElement('option');
      option.value = '0';
      option.setAttribute('data-i18n', 'alarm.no_fm_stations');
      option.textContent = t('alarm.no_fm_stations');
      alarmFmStation.replaceChildren(option);
      return;
    }
    alarmFmStation.replaceChildren(...labels.map((label, index) => {
      const option = document.createElement('option');
      option.value = String(index + 1);
      option.textContent = `${index + 1}. ${label}`;
      return option;
    }));
    alarmFmStation.value = String(alarmFmWanted);
    if (alarmFmStation.value === '') alarmFmStation.value = '1';
  }

  function loadAlarmFmStations() {
    window.fetch('/api/stations?source=fm', {headers: {Accept: 'application/json'}})
      .then((response) => {
        if (!response || response.ok !== true) throw new Error('request failed');
        return response.json();
      })
      .then((payload) => {
        if (!isObject(payload) || !Array.isArray(payload.items)) return;
        fillAlarmFmStations(payload.items.map((item) => (
          isObject(item) && typeof item.label === 'string' ? item.label : '')));
      })
      .catch(() => { alarmFmLoaded = false; });
  }

  /* The alarm's rows that hang on two settings. Remembered between frames:
     a live update over the socket may carry the switch without the source,
     and the rows must not fall back to a guess in between. */
  const alarmState = {enabled: false, source: 'radio', fm: false};

  function applyAlarmRows(payload, available) {
    if (typeof payload.alarm_enabled === 'boolean') alarmState.enabled = payload.alarm_enabled;
    if (typeof payload.alarm_source === 'string') alarmState.source = payload.alarm_source;
    if (typeof available.fm === 'boolean') alarmState.fm = available.fm;
    const on = alarmState.enabled;
    // FM is offered only where there is a tuner; without one it rings the radio.
    // The last source needs no station: it plays whatever was on.
    const fm = alarmState.fm && alarmState.source === 'fm';
    const last = alarmState.source === 'last';
    alarmRows.source.hidden = !on;
    if (alarmSourceFm) {
      alarmSourceFm.hidden = !alarmState.fm;
      alarmSourceFm.disabled = !alarmState.fm;
    }
    alarmRows.station.hidden = !on || fm || last;
    alarmRows.fmStation.hidden = !on || !fm;
    if (alarmState.fm && !alarmFmLoaded) {
      alarmFmLoaded = true;
      loadAlarmFmStations();
    }
    if (Number.isSafeInteger(payload.alarm_fm_station)) {
      alarmFmWanted = payload.alarm_fm_station;
      if (alarmFmFilled && !alarmFmEmpty) alarmFmStation.value = String(alarmFmWanted);
    }
  }

  function applyDeviceSettings(payload) {
    if (!isObject(payload)) return false;
    applyLanguage(payload);
    applySleepTimer(payload.sleep);
    const available = isObject(payload.available) ? payload.available : {};
    // Before the values below, or the zone would be set on an empty list.
    fillTimezones(payload.timezones);
    fillSecondsChoices(payload.screensaver_seconds_choices);
    if (Number.isSafeInteger(payload.idle_brightness_min) &&
        Number.isSafeInteger(payload.idle_brightness_max)) {
      deviceIdleBrightness.min = String(payload.idle_brightness_min);
      deviceIdleBrightness.max = String(payload.idle_brightness_max);
    }
    if (Number.isSafeInteger(payload.volume_step_min) &&
        Number.isSafeInteger(payload.volume_step_max)) {
      deviceVolumeStep.min = String(payload.volume_step_min);
      deviceVolumeStep.max = String(payload.volume_step_max);
    }
    if (Number.isSafeInteger(payload.fm_gain_min) && Number.isSafeInteger(payload.fm_gain_max)) {
      deviceFmGain.min = String(payload.fm_gain_min);
      deviceFmGain.max = String(payload.fm_gain_max);
    }
    if (Number.isSafeInteger(payload.brightness_min) &&
        Number.isSafeInteger(payload.brightness_max)) {
      // The panel is unreadable below about ten and zero looks like a dead
      // device, so the slider stops where the encoder does - and the device is
      // what says where that is.
      brightnessMin = String(payload.brightness_min);
      deviceBrightness.max = String(payload.brightness_max);
    }
    if (typeof payload.auto_brightness === 'boolean') {
      brightnessSensed = payload.auto_brightness && available.light === true;
    }
    deviceBrightness.min = brightnessSensed ? SENSED_BRIGHTNESS_MIN : brightnessMin;
    deviceBrightness.disabled = deviceBusy || brightnessSensed;
    /* The weather screen needs a weather service; with none it cannot be
       chosen, and the device has already moved a weather screen to the
       clock. Before the values, so the choice below lands on a live option. */
    if (typeof payload.weather === 'string') {
      const screensaver = document.querySelector('#device-screensaver');
      for (const option of Array.from((screensaver && screensaver.options) || [])) {
        if (option.value === 'weather') option.disabled = payload.weather === 'off';
      }
    }
    /* Asleep at every power-on only where something is sure to wake it: on a
       board with only a receiver, the remote's Power key has to be set, or
       the radio would never come back. Before the values, like the weather
       screen above; the device refuses it again at power-on all the same. */
    if (typeof available.sleep_at_power_on === 'boolean') {
      const powerRestore = document.querySelector('#device-power-restore');
      for (const option of Array.from((powerRestore && powerRestore.options) || [])) {
        if (option.value === 'sleep') option.disabled = !available.sleep_at_power_on;
      }
      const note = document.querySelector('#device-power-restore-note');
      if (note) {
        note.setAttribute('data-i18n', available.sleep_at_power_on
          ? 'note.power_restore' : 'note.power_restore_no_sleep');
        note.textContent = t(note.getAttribute('data-i18n'));
      }
    }
    for (const entry of deviceFields) {
      const value = payload[entry.field];
      if (entry.kind === 'choice') {
        if (typeof value === 'string') entry.node.value = value;
      } else if (entry.kind === 'text') {
        /* Left alone while it is being typed in, and left alone when the
           answer does not carry it at all - a live update over the socket
           never does, because a time server changes once in a device's
           life. */
        if (typeof value === 'string' && deviceHeld !== entry.field) {
          entry.node.value = value;
        }
        if (entry.placeholderField && typeof payload[entry.placeholderField] === 'string') {
          entry.node.placeholder = payload[entry.placeholderField];
        }
      } else if (entry.kind === 'switch') {
        if (typeof value === 'boolean') entry.node.checked = value;
      } else if (entry.kind === 'secret') {
        /* The device says whether it has one and never what it is. The
           field is emptied once an answer arrives - what was typed is on the
           card now or was refused - and the placeholder says which state the
           device is in. Only the REST document carries the flag. */
        if (typeof payload.openweathermap_key_set === 'boolean' && deviceHeld !== entry.field) {
          entry.node.value = '';
          entry.node.placeholder =
            t(payload.openweathermap_key_set ? 'settings.key_set' : 'settings.key_unset');
        }
        if (typeof payload.weather === 'string') {
          entry.row.hidden = payload.weather !== 'openweathermap';
        }
        continue;
      } else if (Number.isSafeInteger(value)) {
        entry.node.value = String(value);
        if (entry.output) entry.output.textContent = String(value);
      }
      // A field the build does not have is taken off the page rather than
      // disabled: there is nothing behind it to explain. A field another
      // field switches off goes the same way.
      if (entry.row && entry.gate) entry.row.hidden = available[entry.gate] !== true;
      if (entry.row && entry.when && typeof payload[entry.when.field] === 'string') {
        // `not` hides the row on one value, `is` shows it on one value only.
        const shown = payload[entry.when.field];
        // A gate still applies: the field's value cannot bring back a row
        // the build does not have.
        entry.row.hidden = (entry.gate !== undefined && available[entry.gate] !== true) ||
                           (entry.when.is !== undefined ? shown !== entry.when.is
                                                        : shown === entry.when.not);
      }
      /* A row that belongs to a switch: gone while it is off, and its value
         untouched - it is still on the card, and turning the switch back on
         shows it exactly as it was. */
      if (entry.row && entry.whenOn && typeof payload[entry.whenOn] === 'boolean') {
        entry.row.hidden = payload[entry.whenOn] !== true;
      }
      // The sensor sets the resting level too.
      if (entry.node === deviceIdleBrightness && brightnessSensed) entry.row.hidden = true;
    }
    // The way back to the standard colours belongs with the colours.
    if (typeof payload.theme === 'string') themeResetRow.hidden = payload.theme !== 'custom';
    if (typeof payload.min_theme === 'string') {
      if (minThemeResetRow) minThemeResetRow.hidden = payload.min_theme !== 'custom';
    }
    /* The theme of the chosen style, which is the one the panel shows after
       its restart: picked now, it is ready when the panel comes up in it. */
    if (typeof payload.style === 'string') styleHeld = payload.style;
    if (typeof payload.style === 'string' && themeClassic && themeMinimal) {
      themeMinimal.hidden = payload.style !== 'minimal';
      themeClassic.hidden = !themeMinimal.hidden;
    }
    /* The note under the name says what the name is for, and Bluetooth is
       only one of those on a board that has the module. */
    const nameNote = document.querySelector('#device-name-note');
    if (nameNote) {
      nameNote.setAttribute('data-i18n', available.bt_output === true
        ? 'settings.device_name_note' : 'settings.device_name_note_wifi');
      nameNote.textContent = t(nameNote.getAttribute('data-i18n'));
    }
    /* The speaker beside the switch, from its own endpoint, once the block
       is on the page - once, not on every frame the device sends: the list
       changes only by a scan or a choice, and both re-fetch it themselves. */
    if (available.bt_output === true && !btLoaded) {
      btLoaded = true;
      loadSpeakers();
    }
    applyRemote(payload);
    /* Neither fits the field table above: the days are seven buttons, and
       the station's options come from their own request and may not be here
       yet. */
    alarmDayPicker.apply(payload.alarm_days);
    alarmOffDayPicker.apply(payload.alarm_off_days);
    // The days are not in the field table, so their rows are gated here.
    if (typeof payload.alarm_enabled === 'boolean') {
      alarmDaysRow.hidden = payload.alarm_enabled !== true;
    }
    if (typeof payload.alarm_off_enabled === 'boolean') {
      alarmOffDaysRow.hidden = payload.alarm_off_enabled !== true;
      alarmOffNote.hidden = payload.alarm_off_enabled !== true;
    }
    if (Number.isSafeInteger(payload.alarm_station)) {
      alarmStationWanted = payload.alarm_station;
      if (alarmStationsFilled && !alarmStationsEmpty) {
        alarmStation.value = String(alarmStationWanted);
      }
    }
    applyAlarmRows(payload, available);
    applyWeatherState(payload);
    return true;
  }

  /* What the device's weather task last said, under the picker: the reading
     when there is one, and otherwise why there is not. Only the REST document
     carries it; a live update leaves the line alone. */
  const weatherIconText = Object.freeze({
    clear_day: 'weather.clear',
    clear_night: 'weather.clear',
    partly_cloudy_day: 'weather.partly_cloudy',
    partly_cloudy_night: 'weather.partly_cloudy',
    cloudy: 'weather.cloudy',
    fog: 'weather.fog',
    rain: 'weather.rain',
    snow: 'weather.snow',
    sleet: 'weather.sleet',
    thunderstorm: 'weather.thunderstorm',
  });
  let weatherRefreshTimer = null;

  function weatherStateText(payload) {
    const report = payload.weather_report;
    if (isObject(report) && Number.isSafeInteger(report.temperature)) {
      const degrees = report.temperature > 0 ? `+${report.temperature}°` : `${report.temperature}°`;
      const key = weatherIconText[report.icon];
      return key ? `${degrees}, ${t(key)}` : degrees;
    }
    const status = Number.isSafeInteger(payload.weather_http_status) ? payload.weather_http_status : 0;
    switch (payload.weather_state) {
    case 'no_key': return t('weather.no_key');
    case 'waiting': return t('weather.waiting');
    case 'failed':
      if (status === 401 || status === 403) return t('weather.key_refused');
      return status > 0 ? t('weather.failed_status', {status}) : t('weather.failed');
    default: return '';
    }
  }

  function applyWeatherState(payload) {
    if (typeof payload.weather_state !== 'string') return;
    /* A service that is on with a task that still says off has not been
       told yet: that is a wait, not a blank. */
    if (payload.weather !== 'off' && payload.weather_state === 'off') {
      payload = {...payload, weather_state: 'waiting'};
    }
    const text = payload.weather === 'off' ? '' : weatherStateText(payload);
    weatherNowRow.hidden = text === '';
    weatherNow.textContent = text;
    weatherNow.classList.toggle('is-ok', payload.weather_state === 'ok');
    /* A service just switched on answers within a few seconds; the page asks
       again once so the line does not say "waiting" until it is reloaded. */
    if (weatherRefreshTimer !== null) {
      window.clearTimeout(weatherRefreshTimer);
      weatherRefreshTimer = null;
    }
    if (payload.weather_state === 'waiting') {
      weatherRefreshTimer = window.setTimeout(() => {
        weatherRefreshTimer = null;
        if (!deviceBusy && deviceHeld === '') refreshDeviceSettings();
      }, 5000);
    }
  }

  /* The language is a device setting like any other, so it arrives with the
     rest of them - which is what lets the row on the device's own screen
     relabel this page, and the picker on this page relabel the screen. The
     markup is relabelled by i18n itself; these are the parts the page draws,
     which have to be drawn again. */
  function applyLanguage(payload) {
    if (!isObject(payload) || typeof payload.language !== 'string') return;
    if (!window.jradioI18n.setLanguage(payload.language)) return;
    /* The Wi-Fi rows, the account card and the version card carry words this
       page builds rather than words the markup holds, so they are asked for
       again. Waiting for their own polls would leave half the page in the
       language it was in a moment ago. */
    if (lastWifi !== null) renderSavedNetworks(lastWifi);
    refreshAbout();
    refreshYandex();
  }

  function refreshDeviceSettings() {
    return window.fetch('/api/settings', {cache: 'no-store'})
      .then((response) => {
        if (!response || response.ok !== true) throw new Error('request failed');
        return response.json();
      })
      .then((payload) => {
        if (!applyDeviceSettings(payload)) throw new Error('unexpected payload');
        deviceStatus.textContent = t('common.ready');
        deviceStatus.classList.remove('is-error', 'is-success');
      })
      .catch(() => {
        deviceStatus.textContent = t('common.no_device');
        deviceStatus.classList.add('is-error');
      });
  }

  function sendDeviceChange(field, value) {
    if (deviceBusy) return Promise.resolve();
    deviceBusy = true;
    setDeviceDisabled(true);
    deviceStatus.textContent = t('settings.saving');
    deviceStatus.classList.remove('is-error', 'is-success');
    return window.fetch('/api/settings', {
      method: 'POST',
      headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({field, value}),
    })
      .then((response) => {
        if (!response || response.ok !== true) throw new Error('request failed');
        return response.json();
      })
      .then((payload) => {
        // The answer is the whole document as the device now has it, so a value
        // it refused or adjusted is what ends up on screen.
        if (!applyDeviceSettings(payload)) throw new Error('unexpected payload');
        deviceStatus.textContent = t('common.saved');
        deviceStatus.classList.add('is-success');
      })
      .catch(() => {
        // Put the controls back to what the device actually holds: a switch
        // left showing a change that never landed is worse than no answer.
        return refreshDeviceSettings().then(() => {
          deviceStatus.textContent = t('common.save_failed');
          deviceStatus.classList.add('is-error');
          deviceStatus.classList.remove('is-success');
        });
      })
      .then(() => {
        deviceBusy = false;
        setDeviceDisabled(false);
      });
  }

  /* Restarts are a few seconds of every request failing; the page is
     reloaded once the device answers again, so it shows the new firmware's
     state rather than the old one's. */
  const RESTART_FIRST_LOOK_MS = 3000;
  const RESTART_LOOK_EVERY_MS = 1500;
  const RESTART_GIVE_UP_MS = 60000;

  function waitForRestart(started) {
    window.fetch('/api/about', {cache: 'no-store'})
      .then((response) => {
        if (!response || response.ok !== true) throw new Error('not yet');
        window.location.reload();
      })
      .catch(() => {
        if (Date.now() - started >= RESTART_GIVE_UP_MS) {
          deviceStatus.textContent = t('update.no_return');
          deviceStatus.classList.add('is-error');
          return;
        }
        window.setTimeout(() => waitForRestart(started), RESTART_LOOK_EVERY_MS);
      });
  }

  function showStyleDialog(shown) {
    if (!styleDialog || !styleBackdrop) return;
    styleDialog.hidden = !shown;
    styleBackdrop.hidden = !shown;
  }

  function bindStyleField(node) {
    node.addEventListener('change', () => {
      if (String(node.value) === styleHeld) return;
      if (!styleDialog) {
        sendDeviceChange('style', String(node.value));
        return;
      }
      showStyleDialog(true);
    });
    const cancel = () => {
      showStyleDialog(false);
      node.value = styleHeld;
    };
    styleCancelButton.addEventListener('click', cancel);
    styleBackdrop.addEventListener('click', cancel);
    styleRestartButton.addEventListener('click', () => {
      const wanted = String(node.value);
      showStyleDialog(false);
      sendDeviceChange('style', wanted).then(() => {
        // Not saved - the device's answer has already put the list back.
        if (styleHeld !== wanted) return;
        setDeviceDisabled(true);
        deviceStatus.textContent = t('update.restarting');
        deviceStatus.classList.remove('is-error', 'is-success');
        return window.fetch('/api/restart', {method: 'POST'})
          .then((response) => {
            if (!response || response.ok !== true) throw new Error('request failed');
            const started = Date.now();
            window.setTimeout(() => waitForRestart(started), RESTART_FIRST_LOOK_MS);
          })
          .catch(() => {
            setDeviceDisabled(false);
            deviceStatus.textContent = t('style.restart_failed');
            deviceStatus.classList.add('is-error');
          });
      });
    });
  }

  function bindDeviceFields() {
    /* One write that puts all six back, rather than six that each repaint
       the panel on the way. */
    themeResetButton.addEventListener('click', () => { sendDeviceChange('theme_reset', true); });
    if (minThemeResetButton) {
      minThemeResetButton.addEventListener('click', () => {
        sendDeviceChange('min_theme_reset', true);
      });
    }
    renderSleepChoices();
    alarmDayPicker.bind();
    alarmOffDayPicker.bind();
    loadAlarmStations();
    /* The empty-playlist line is the only text in the picker, and it is a
       translation like the menu's. */
    window.jradioI18n.onChange(() => {
      if (alarmStationEmptyOption !== null) {
        alarmStationEmptyOption.textContent = t('alarm.no_stations');
      }
    });
    /* Built here rather than in the markup, so a language changed on the
       device or in another tab relabels the menu with everything else. */
    window.jradioI18n.onChange(renderSleepChoices);
    sleepSelect.addEventListener('change', () => {
      const minutes = Number.parseInt(sleepSelect.value, 10);
      sendSleepTimer(Number.isFinite(minutes) ? minutes : 0);
    });
    for (const entry of deviceFields) {
      if (entry.kind === 'number') {
        // The readout follows the handle; the write waits for it to be let go,
        // or a drag across the range would post every step of the way. A list
        // has no handle and no readout - only the change.
        if (entry.output) {
          entry.node.addEventListener('input', () => {
            deviceHeld = entry.field;
            entry.output.textContent = String(Number(entry.node.value));
          });
        }
        entry.node.addEventListener('change', () => {
          deviceHeld = '';
          sendDeviceChange(entry.field, Number(entry.node.value));
        });
        continue;
      }
      if (entry.kind === 'text' || entry.kind === 'secret') {
        /* Typing is not saving: the write goes out when the field is left or
           Enter is pressed, which is what `change` means for a text input. A
           per-keystroke write would put a dozen half-typed host names on the
           card, each one a flash erase. */
        entry.node.addEventListener('input', () => { deviceHeld = entry.field; });
        entry.node.addEventListener('change', () => {
          deviceHeld = '';
          sendDeviceChange(entry.field, String(entry.node.value).trim());
        });
        continue;
      }
      if (entry.field === 'style') {
        bindStyleField(entry.node);
        continue;
      }
      entry.node.addEventListener('change', () => {
        sendDeviceChange(entry.field,
                         entry.kind === 'switch' ? entry.node.checked === true
                                                 : String(entry.node.value));
      });
    }
  }

  /* Backup and restore. The archive is built and unpacked on the device, not
     here: the browser would need the same rules about which files count and
     what a restored file has to look like, and two copies of that is how the
     page and the device end up disagreeing about what a valid backup is. */
  /* Keys, not words: this is built once when the page loads, and the language
     changes afterwards. Frozen with the text in it, the first language the page
     ever saw was the one these lines kept for ever. */
  const restoreErrorText = Object.freeze({
    size: 'backup.err_size',
    incomplete: 'backup.err_incomplete',
    memory: 'backup.err_memory',
    compressed: 'backup.err_compressed',
    damaged: 'backup.err_damaged',
    malformed: 'backup.err_malformed',
    empty: 'backup.err_empty',
    'unknown-file': 'backup.err_unknown_file',
    contents: 'backup.err_contents',
    write: 'backup.err_write',
  });
  let restoreInFlight = false;

  function setBackupStatus(text, kind) {
    backupStatus.textContent = text;
    backupStatus.classList.toggle('is-error', kind === 'error');
    backupStatus.classList.toggle('is-success', kind === 'success');
  }

  function chosenFile() {
    const files = backupFile.files;
    return files && files.length > 0 ? files[0] : null;
  }

  function restoreChosenFile() {
    const file = chosenFile();
    if (file === null || restoreInFlight) return Promise.resolve();
    if (window.confirm(t('backup.confirm', {name: file.name}) +
                       t('backup.confirm_tail')) !== true) {
      return Promise.resolve();
    }
    restoreInFlight = true;
    backupRestore.disabled = true;
    setBackupStatus(t('common.sending'));
    /* The name travels in the query, because a single file is recognised by it
       - an archive says what is in it, but wifi.json on its own does not. */
    return window.fetch(`/api/restore?name=${encodeURIComponent(file.name)}`,
                        {method: 'POST', body: file})
      .then((response) => {
        if (!response) throw new Error('no answer');
        return response.json().then(
          (payload) => ({ok: response.ok === true, payload}),
          () => ({ok: response.ok === true, payload: {}}));
      })
      .then((result) => {
        if (!result.ok) {
          const code = typeof result.payload.error === 'string' ? result.payload.error : '';
          /* Two of these carry a tail the dictionary keeps separately - a
             list of file names, and a sentence about what to upload instead -
             because neither belongs inside a translated phrase. */
          const key = restoreErrorText[code];
          let text = key ? t(key) : t('backup.refused');
          if (code === 'compressed') text += t('backup.err_compressed_tail');
          if (code === 'unknown-file') text += 'wifi.json, settings.csv, yandex.json';
          setBackupStatus(text, 'error');
          return;
        }
        const restored = Array.isArray(result.payload.restored) ? result.payload.restored : [];
        const warnings = Array.isArray(result.payload.warnings) ? result.payload.warnings : [];
        if (warnings.length > 0) {
          /* Written, but the device could not read it back - the case that
             would otherwise be discovered as a device on the setup access
             point with nothing said about why. */
          setBackupStatus(t('backup.restored_warn', {files: restored.join(', ')}) +
                          t('backup.unreadable', {files: warnings.join(', ')}) +
                          t('backup.rebooting'), 'error');
        } else {
          setBackupStatus(t('backup.restored', {files: restored.join(', ')}),
                          'success');
        }
        /* The file is cleared either way: the same upload sent twice after a
           reboot would restore over settings the user may have changed since. */
        backupFile.value = '';
      })
      .catch(() => {
        setBackupStatus(t('backup.send_failed'), 'error');
      })
      .then(() => {
        restoreInFlight = false;
        backupRestore.disabled = chosenFile() === null;
      });
  }

  function bindBackup() {
    /* Set from the file input rather than trusted to the markup, the way the
       password button's label is: the two are written in different files and
       a Restore button that starts live sends an empty body. */
    backupRestore.disabled = chosenFile() === null;
    backupFile.addEventListener('change', () => {
      const file = chosenFile();
      backupRestore.disabled = file === null;
      setBackupStatus(file === null ? t('common.ready') : t('backup.chosen', {name: file.name}));
    });
    backupRestore.addEventListener('click', () => restoreChosenFile());
  }

  // Yandex Music runs over REST rather than the WebSocket: it changes a few
  // times per authorisation and never during playback, so it does not belong
  // in the live diff stream that carries the player state.
  // Keys for the same reason as restoreErrorText above.
  const yandexStateText = Object.freeze({
    idle: 'yandex.not_linked',
    requesting: 'yandex.requesting',
    waiting: 'yandex.waiting',
    authorized: 'yandex.linked',
  });
  const yandexErrorText = Object.freeze({
    network: 'yandex.no_connection',
    timeout: 'yandex.expired',
    denied: 'yandex.denied',
    server: 'yandex.server_error',
    storage: 'yandex.storage_failed',
  });

  function normalizeYandex(value) {
    const status = isObject(value) ? value : {};
    return {
      state: safeString(status.state, 'idle'),
      error: safeString(status.error, 'none'),
      userCode: safeString(status.user_code),
      verificationUrl: safeString(status.verification_url),
      secondsLeft: Number.isSafeInteger(status.seconds_left) ? status.seconds_left : 0,
      catalog: safeString(status.catalog, 'empty'),
      stations: Array.isArray(status.stations)
        ? status.stations
            .filter((item) => isObject(item) && typeof item.name === 'string')
            .map((item) => ({id: safeString(item.id), name: item.name}))
        : [],
    };
  }

  function renderYandexStations(stations) {
    const rows = stations.map((station) => {
      const row = document.createElement('li');
      row.textContent = station.name;
      return row;
    });
    yandexStations.replaceChildren(...rows);
    yandexStations.hidden = rows.length === 0;
    yandexStationsEmpty.hidden = rows.length !== 0;
  }

  function applyYandex(value) {
    const status = normalizeYandex(value);
    const failed = status.state === 'failed';
    yandexStatus.textContent = failed
      ? t(yandexErrorText[status.error] || 'yandex.link_failed')
      : t(yandexStateText[status.state] || 'yandex.not_linked');
    yandexStatus.classList.toggle('is-error', failed);
    yandexStatus.classList.toggle('is-success', status.state === 'authorized');

    const waiting = status.state === 'waiting' && status.userCode !== '';
    yandexCodeBlock.hidden = !waiting;
    if (waiting) {
      yandexCode.textContent = status.userCode;
      yandexUrl.textContent = status.verificationUrl;
      // Only ever the address the device was told to show, and only as http(s):
      // it arrives from the network, and a javascript: URL here would run in
      // the visitor's browser.
      yandexUrl.href = /^https?:\/\//.test(status.verificationUrl)
        ? status.verificationUrl : '#';
      yandexCountdown.textContent = status.secondsLeft > 0
        ? t('yandex.seconds_left', {n: status.secondsLeft}) : '';
    }

    const linked = status.state === 'authorized';
    const busyState = status.state === 'requesting' || status.state === 'waiting';
    yandexLink.hidden = busyState || linked;
    yandexCancel.hidden = !busyState;
    yandexForget.hidden = !linked;
    yandexRefresh.hidden = !linked;
    yandexLink.disabled = yandexBusy;
    yandexCancel.disabled = yandexBusy;
    yandexForget.disabled = yandexBusy;
    yandexRefresh.disabled = yandexBusy || status.catalog === 'loading';

    // Stations belong to the account that is linked right now; after an
    // unlink the block goes away rather than showing a stale list.
    yandexStationsBlock.hidden = !linked;
    if (linked) {
      renderYandexStations(status.stations);
      if (status.catalog === 'loading') {
        yandexStatus.textContent = t('yandex.loading');
      } else if (status.catalog === 'failed') {
        yandexStatus.textContent = t('yandex.list_failed');
        yandexStatus.classList.add('is-error');
        yandexStatus.classList.remove('is-success');
      }
    }
    // Keep polling while a fetch is in the air, so the list appears on its own.
    return busyState || (linked && status.catalog === 'loading');
  }

  function scheduleYandexRefresh(fast) {
    if (yandexTimer !== null) return;
    // Two seconds while a code is on screen so the countdown and the moment of
    // confirmation are visible; rarely otherwise, since nothing changes.
    yandexTimer = window.setTimeout(() => {
      yandexTimer = null;
      refreshYandex();
    }, fast ? 2000 : 15000);
  }

  /* Versions never change while the device is running, so this is fetched
     once when the page loads and never polled. */
  function applyAbout(payload) {
    if (!isObject(payload)) return;
    const firmware = isObject(payload.firmware) ? payload.firmware : {};
    const web = isObject(payload.web) ? payload.web : {};
    const named = (value) => (typeof value === 'string' && value ? value : t('common.unknown'));
    aboutFirmware.textContent = named(firmware.version);
    aboutBuilt.textContent = named(firmware.built);
    aboutWeb.textContent = named(web.version);
    aboutIdf.textContent = named(payload.idf);
    /* The Bluetooth module's firmware: a line only while a module answers,
       since a board without one has nothing to say here. */
    const module = isObject(payload.module) ? payload.module : {};
    const moduleShown = module.present === true;
    aboutModuleLabel.hidden = !moduleShown;
    aboutModule.hidden = !moduleShown;
    aboutModule.textContent = moduleShown ? named(module.version) : '';
    /* Only when the two are known and differ. A web half that could not be
       read is old, not mismatched, and the "неизвестно" beside it has already
       said so - the same rule the device's own screen follows. */
    const mismatched = firmware.present === true && web.present === true &&
                       payload.matched === false;
    aboutNotice.hidden = !mismatched;
    aboutNotice.textContent = mismatched
      ? t('about.mismatch')
      : '';
    if (typeof payload.author === 'string' && payload.author) {
      aboutAuthor.textContent = payload.author;
      aboutAuthor.href = `mailto:${payload.author}`;
    }
  }

  function refreshAbout() {
    return window.fetch('/api/about', {cache: 'no-store'})
      .then((response) => {
        if (!response || response.ok !== true) throw new Error('request failed');
        return response.json();
      })
      .then(applyAbout)
      /* A device that cannot answer leaves the dashes that are already there:
         this card is informational, and a failure notice for it would sit
         beside the connection state the page already shows. */
      .catch(() => {});
  }

  function refreshYandex() {
    return window.fetch('/api/yandex', {cache: 'no-store'})
      .then((response) => {
        if (!response || response.ok !== true) throw new Error('request failed');
        return response.json();
      })
      .then((payload) => scheduleYandexRefresh(applyYandex(payload)))
      .catch(() => {
        yandexStatus.textContent = t('common.no_device');
        yandexStatus.classList.add('is-error');
        scheduleYandexRefresh(false);
      });
  }

  function sendYandexAction(action) {
    if (yandexBusy) return Promise.resolve();
    yandexBusy = true;
    yandexLink.disabled = true;
    yandexCancel.disabled = true;
    yandexForget.disabled = true;
    yandexRefresh.disabled = true;
    return window.fetch('/api/yandex', {
      method: 'POST',
      headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({action}),
    })
      .then(() => {})
      .catch(() => {})
      .then(() => {
        yandexBusy = false;
        if (yandexTimer !== null) {
          window.clearTimeout(yandexTimer);
          yandexTimer = null;
        }
        return refreshYandex();
      });
  }

  /* The page folds: one section stands open and the rest are a heading each.
     Unfolded it is five screens of scrolling on a phone, four of them past
     sections nobody came for.

     The status stays outside the button on purpose - saved, no connection, the
     Yandex countdown: all worth reading with the section folded, and a live
     region inside a button is read out as part of the button's own name.

     Which one was open is the page's own shape rather than a device setting,
     so it is remembered here and never written to settings.csv. Storage that
     refuses to answer - a private window, site data switched off - costs the
     memory and nothing else. */
  const SECTION_KEY = 'jradio.settings.section';

  const sections = Array.from(document.querySelectorAll('.card[data-section]'))
    .map((card) => ({
      name: card.dataset.section,
      card,
      toggle: card.querySelector('.card-toggle'),
      body: card.querySelector('.card-body'),
    }))
    .filter((section) => section.toggle !== null && section.body !== null);

  function rememberedSection() {
    try {
      const stored = window.localStorage.getItem(SECTION_KEY);
      // The empty string is a real answer: everything folded, chosen by hand.
      if (stored === '' || sections.some((section) => section.name === stored)) {
        return stored;
      }
    } catch (error) {
      // See above: nothing here is worth a message.
    }
    return sections.length === 0 ? '' : sections[0].name;
  }

  let openSection = rememberedSection();

  /* Folding is a phone's answer to a long page. A screen wide enough for the
     two columns has room for the lot at once and has always shown it, so the
     fold stops at the width the stylesheet changes shape at - the number lives
     in both places because a media query cannot be read from here. */
  const narrow = typeof window.matchMedia === 'function'
    ? window.matchMedia('(max-width: 779px)')
    : null;

  function folding() {
    return narrow === null ? true : narrow.matches === true;
  }

  function applySections() {
    const fold = folding();
    for (const section of sections) {
      const open = !fold || section.name === openSection;
      section.body.hidden = !open;
      section.card.classList.toggle('is-collapsed', !open);
      section.toggle.setAttribute('aria-expanded', open ? 'true' : 'false');
      /* Nothing to disclose on a wide screen, so the heading is not something
         to land on with the keyboard either. The stylesheet takes the arrow
         and the pointer away at the same width. */
      section.toggle.setAttribute('tabindex', fold ? '0' : '-1');
    }
  }

  /* Tapping the open section folds it away: the alternative is a page where
     something is always taking up half the screen and there is no way to say
     "none of these". */
  function toggleSection(name) {
    if (!folding()) return;
    openSection = name === openSection ? '' : name;
    try {
      window.localStorage.setItem(SECTION_KEY, openSection);
    } catch (error) {
      // See rememberedSection().
    }
    applySections();
  }

  function bindSections() {
    for (const section of sections) {
      section.toggle.addEventListener('click', () => toggleSection(section.name));
    }
    /* A phone that is turned on its side crosses the width where the fold
       stops mattering, and the page has to be put right both ways. */
    if (narrow !== null && typeof narrow.addEventListener === 'function') {
      narrow.addEventListener('change', applySections);
    }
    /* The markup comes folded so a phone never paints the whole page first,
       which also means the state it carries has to be put right here - when
       the reader left another section open, and on every wide screen. */
    applySections();
  }

  form.addEventListener('submit', submitWifi);
  wifiAdd.addEventListener('click', () => showForm(''));
  wifiCancel.addEventListener('click', () => hideForm());
  passwordReveal.addEventListener('click', () => setPasswordVisible(!passwordVisible));
  /* Puts the button's label and aria-pressed where the markup says the field
     is, rather than trusting the two to have been written to agree. */
  setPasswordVisible(false);
  wifiScan.addEventListener('click', () => startScan());
  bindSections();
  bindDeviceFields();
  bindBackup();
  yandexLink.addEventListener('click', () => sendYandexAction('begin'));
  yandexCancel.addEventListener('click', () => sendYandexAction('cancel'));
  yandexForget.addEventListener('click', () => sendYandexAction('forget'));
  yandexRefresh.addEventListener('click', () => sendYandexAction('refresh'));
  setConnected(false);
  connect();
  refreshDeviceSettings();
  refreshYandex();
  refreshAbout();
})();
