let g_cards_list = [];

function switchTab(tab, btn) {
  document.querySelectorAll('.tab-content').forEach(t => t.classList.remove('active'));
  document.querySelectorAll('.tab-btn').forEach(b => b.classList.remove('active'));
  document.getElementById(tab + '-tab').classList.add('active');
  if (btn) {
    btn.classList.add('active');
  } else {
    const buttons = document.querySelectorAll('.tab-btn');
    for (let i = 0; i < buttons.length; i++) {
      if (buttons[i].getAttribute('onclick') && buttons[i].getAttribute('onclick').indexOf("'" + tab + "'") !== -1) {
        buttons[i].classList.add('active');
        break;
      }
    }
  }

  if (tab === 'cards') {
    //loadCards();
  } else if (tab === 'enabled-cards') {
    if (!g_cards_list || g_cards_list.length === 0)
    loadEnabledCards();
  } else if (tab === 'logs') {
    loadLogs();
  } else if (tab === 'config') {
    loadConfig();
  } else if (tab === 'barrier') {
    loadBarrierConfig();
  } else if (tab === 'firmware') {
    loadFirmwareVersion();
  } else if (tab === 'device') {
    loadDeviceInfo();
  }
}

function addCard() {
  const formattedInput = document.getElementById('cardIdFormatted');
  const rawInput = document.getElementById('cardIdRaw');

  let id = null;

  if (formattedInput && formattedInput.value.trim()) {
    const parts = formattedInput.value.trim().split('-');
    if (parts.length === 2) {
      const facility = parseInt(parts[0], 10);
      const card = parseInt(parts[1], 10);
      if (!isNaN(facility) && !isNaN(card)) {
        id = buildWiegand26(facility, card);
      }
    }
  }

  if (id === null && rawInput && rawInput.value.trim()) {
    id = Number(rawInput.value.trim());
  }

  if (id === null) {
    setStatus('Enter a card ID (raw or FC-CARD)', 'error');
    return;
  }

  fetch('/card', { method: 'PUT', body: String(id) })
    .then(r => r.text())
    .then(txt => {
      if (txt === 'OK') {
        setStatus('Card added!', 'success');
        if (rawInput) rawInput.value = '';
        if (formattedInput) formattedInput.value = '';
      } else {
        setStatus('Error: ' + txt, 'error');
      }
    })
    .catch(e => setStatus('Add card error: ' + e, 'error'));
}

function delCard() {
  const formattedInput = document.getElementById('cardIdFormatted');
  const rawInput = document.getElementById('cardIdRaw');

  let id = null;

  if (formattedInput && formattedInput.value.trim()) {
    const parts = formattedInput.value.trim().split('-');
    if (parts.length === 2) {
      const facility = parseInt(parts[0], 10);
      const card = parseInt(parts[1], 10);
      if (!isNaN(facility) && !isNaN(card)) {
        id = buildWiegand26(facility, card);
      }
    }
  }

  if (id === null && rawInput && rawInput.value.trim()) {
    id = Number(rawInput.value.trim());
  }

  if (id === null) {
    setStatus('Enter a card ID (raw or FC-CARD)', 'error');
    return;
  }

  fetch('/card', { method: 'DELETE', body: String(id) })
    .then(r => r.text())
    .then(txt => {
      if (txt === 'OK') {
        setStatus('Card deleted!', 'success');
        if (rawInput) rawInput.value = '';
        if (formattedInput) formattedInput.value = '';
        // Remove from local list
        if (Array.isArray(g_cards_list)) {
          g_cards_list = g_cards_list.filter(c => c.card !== id);
        }
      } else {
        setStatus('Error: ' + txt, 'error');
      }
    })
    .catch(e => setStatus('Delete card error: ' + e, 'error'));
}

function callAction(action) {
  return fetch('/actions', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ action: action })
  })
    .then(r => r.text())
    .then(txt => txt);
}

function callMotorAction(action) {
  const speedInput = document.getElementById('motor_speed_percent');
  let speed = speedInput ? parseInt(speedInput.value, 10) : 8;
  if (isNaN(speed)) speed = 8;
  if (speed < 1) speed = 1;
  if (speed > 100) speed = 100;
  if (speedInput) speedInput.value = speed;

  return fetch('/actions', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ action: action, speed: speed })
  })
    .then(r => r.text())
    .then(txt => txt);
}

function toggleStressload(checkbox) {
  const action = checkbox.checked ? 'enable_stressload' : 'disable_stressload';
  callAction(action)
    .then(txt => {
      if (txt.startsWith('OK')) {
        setStatus('Stressload ' + (checkbox.checked ? 'enabled' : 'disabled'), 'success');
      } else {
        setStatus('Error: ' + txt, 'error');
      }
    })
    .catch(e => setStatus('Stressload toggle error: ' + e, 'error'));
}

let demoTimer = null;
let demoCounter = 0;

function toggleDemoCards() {
  const btn = document.getElementById('demoBtn');
  const statusEl = document.getElementById('demoStatus');
  const intervalInput = document.getElementById('demoInterval');
  const readerSelect = document.getElementById('simulateReader');

  if (demoTimer) {
    // Stop
    clearInterval(demoTimer);
    demoTimer = null;
    btn.textContent = 'Send Demo Card';
    btn.style.background = '';
    if (statusEl) statusEl.textContent = 'Stopped';
    intervalInput.disabled = false;
    return;
  }

  // Start
  const intervalMs = Math.max(100, parseInt(intervalInput.value) || 2000);
  intervalInput.value = intervalMs;

  demoCounter = 0;
  btn.textContent = 'Stop Demo';
  btn.style.background = '#c0392b';
  intervalInput.disabled = true;
  if (statusEl) statusEl.textContent = 'Running (every ' + intervalMs + 'ms)';

  const reader = readerSelect ? Number(readerSelect.value) : 1;

  // Send first immediately
  sendOneDemoCard(reader);

  demoTimer = setInterval(() => {
    sendOneDemoCard(reader);
  }, intervalMs);
}

function sendOneDemoCard(reader) {
  demoCounter++;
  let cardId;
  const useExisting = (Math.random() < 0.5) && g_cards_list && g_cards_list.length > 0;

  if (useExisting) {
    const idx = Math.floor(Math.random() * g_cards_list.length);
    cardId = g_cards_list[idx].card;
  } else {
    const facility = Math.floor(Math.random() * 256);
    const card = Math.floor(Math.random() * 65536);
    cardId = buildWiegand26(facility, card);
  }

  fetch('/simulate', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ card: cardId, reader: reader })
  })
    .then(r => r.text())
    .then(txt => {
      const statusEl = document.getElementById('demoStatus');
      if (statusEl) {
        statusEl.textContent = 'Sent #' + demoCounter + ' (' + txt + ')';
      }
    })
    .catch(e => {
      const statusEl = document.getElementById('demoStatus');
      if (statusEl) statusEl.textContent = 'Error: ' + e;
    });
}

function reconnectWifi() {
  setStatus('Reconnecting WiFi...', '');
  callAction('wifi_reconnect')
    .then(txt => {
      if (txt.startsWith('OK')) {
        setStatus('WiFi reconnect requested', 'success');
      } else {
        setStatus('Error: ' + txt, 'error');
      }
    })
    .catch(e => setStatus('WiFi reconnect error: ' + e, 'error'));
}

function rebroadcastWs() {
  setStatus('Rebroadcasting status...', '');
  callAction('ws_rebroadcast')
    .then(txt => {
      if (txt.startsWith('OK')) {
        setStatus('Status broadcast sent', 'success');
      } else {
        setStatus('Error: ' + txt, 'error');
      }
    })
    .catch(e => setStatus('Rebroadcast error: ' + e, 'error'));
}

function formatFs() {
  if (!confirm('WARNING: This will erase ALL data on LittleFS (web files, logs, cards). Continue?')) return;
  setStatus('Formatting LittleFS...', 'error');
  callAction('format_fs')
    .then(txt => {
      setStatus('LittleFS formatted. Rebooting...', 'error');
    })
    .catch(e => setStatus('Format error: ' + e, 'error'));
}

function syncFullCardsAction() {
  showEnabledCardsLoading();
  setStatus('Syncing cards...', '');
  callAction('sync_cards')
    .then(txt => {
      if (txt.startsWith('OK')) {
        setStatus('Cards synced', 'success');
        loadEnabledCards();
      } else {
        setStatus('Error: ' + txt, 'error');
      }
    })
    .catch(e => setStatus('Sync cards error: ' + e, 'error'));
}

function scanWifiAction() {
  const statusDiv = document.getElementById('wifi-scan-status');
  const list = document.getElementById('wifi-scan-results');
  statusDiv.innerHTML = '<p class="status">Scanning via actions...</p>';
  list.innerHTML = '';

  callAction('scan_wifi')
    .then(txt => {
      try {
        const aps = JSON.parse(txt);
        statusDiv.innerHTML = '<p class="status success">Found ' + aps.length + ' network(s)</p>';
        aps.sort((a, b) => b.rssi - a.rssi);
        for (const ap of aps) {
          const li = document.createElement('li');
          li.style.marginBottom = '6px';
          const ssid = (ap.ssid && ap.ssid.length) ? ap.ssid : '(hidden)';
          const auth = authModeToStr(ap.authmode);
          const sec = ap.authmode === 0 ? '' : ' 🔒';
          li.innerHTML = '<strong>' + escapeHtml(ssid) + '</strong>'
            + sec + ' — ch ' + ap.channel + ', ' + ap.rssi + ' dBm, ' + auth
            + ' <button style="margin-left:8px; padding:2px 8px;" '
            + 'onclick="useScanResult(\'' + escapeAttr(ssid) + '\')">Use</button>';
          list.appendChild(li);
        }
      } catch (e) {
        statusDiv.innerHTML = '<p class="status error">Error parsing: ' + escapeHtml(txt) + '</p>';
      }
    })
    .catch(e => {
      statusDiv.innerHTML = '<p class="status error">Error: ' + e + '</p>';
    });
}

function buildWiegand26(facility, card) {
    // 24 bits de datos
    const data24 = ((facility & 0xFF) << 16) | (card & 0xFFFF);

    const first12 = (data24 >> 12) & 0xFFF;
    const last12 = data24 & 0xFFF;

    // Paridad PAR sobre primeros 12 bits
    let ones1 = 0;
    for (let i = 0; i < 12; i++) {
        if (first12 & (1 << i)) ones1++;
    }
    const p1 = ones1 & 1; // 1 si cantidad impar

    // Paridad IMPAR sobre últimos 12 bits
    let ones2 = 0;
    for (let i = 0; i < 12; i++) {
        if (last12 & (1 << i)) ones2++;
    }
    const p2 = (ones2 & 1) ? 0 : 1;

    // Armar W26 completo
    return (
        (p1 << 25) |
        ((facility & 0xFF) << 17) |
        ((card & 0xFFFF) << 1) |
        p2
    ) >>> 0;
}

function simulateCardRead() {
  const formattedInput = document.getElementById('simulateCardFormatted');
  const rawInput = document.getElementById('simulateCardId');
  const reader = Number(document.getElementById('simulateReader').value);

  let cardId = null;

  if (formattedInput && formattedInput.value.trim()) {
    const parts = formattedInput.value.trim().split('-');
    if (parts.length === 2) {
      const facility = parseInt(parts[0], 10);
      const card = parseInt(parts[1], 10);
      if (!isNaN(facility) && !isNaN(card)) {
        cardId = buildWiegand26(facility, card)
      }
    }
  }

  if (cardId === null && rawInput && rawInput.value.trim()) {
    cardId = Number(rawInput.value.trim());
  }

  if (cardId === null) {
    setStatus('Enter a card ID (raw or FC-CARD)', 'error');
    return;
  }

  fetch('/simulate', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ card: cardId, reader: reader })
  })
    .then(r => r.text())
    .then(txt => {
      if (txt === 'OK') {
        setStatus('Card simulated!', 'success');
        if (rawInput) rawInput.value = '';
        if (formattedInput) formattedInput.value = '';
      } else {
        setStatus('Error: ' + txt, 'error');
      }
    })
    .catch(e => setStatus('Simulate error: ' + e, 'error'));
}

function testRelay(target) {
  fetch('/test', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ target: target })
  })
    .then(r => r.text())
    .then(txt => {
      if (txt === 'OK') {
        setStatus('Test ' + target + ' OK', 'success');
      } else {
        setStatus('Error: ' + txt, 'error');
      }
    })
    .catch(e => setStatus('Test error: ' + e, 'error'));
}

function triggerBarrier(target) {
  fetch('/barrier', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ target: target })
  })
    .then(r => r.text())
    .then(txt => {
      if (txt === 'OK') {
        setStatus('Barrier ' + target + ' triggered', 'success');
      } else {
        setStatus('Error: ' + txt, 'error');
      }
    })
    .catch(e => setStatus('Barrier error: ' + e, 'error'));
}

function toggleBarrier(target) {
  fetch('/barrier', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ target: target, state: 0 })
  })
    .then(r => r.text())
    .then(txt => {
    })
    .catch(e => setStatus('Barrier error: ' + e, 'error'));
}

function loadConfig() {
  fetch('/config')
    .then(r => r.json())
    .then(cfg => {
      document.getElementById('url_n33bec').value = cfg.url_n33bec;
      document.getElementById('cod_tema').value = cfg.cod_tema;
      document.getElementById('rex1_relay_gpio').value = cfg.rex1_relay_gpio;
      document.getElementById('rex2_relay_gpio').value = cfg.rex2_relay_gpio;
      document.getElementById('port1_relay_gpio').value = cfg.port1_relay_gpio;
      document.getElementById('port1_relay2_gpio').value = cfg.port1_relay2_gpio;
      document.getElementById('port2_relay_gpio').value = cfg.port2_relay_gpio;
      document.getElementById('port2_relay2_gpio').value = cfg.port2_relay2_gpio;
      document.getElementById('rex1_relay_duration_ms').value = cfg.rex1_relay_duration_ms;
      document.getElementById('rex2_relay_duration_ms').value = cfg.rex2_relay_duration_ms;
      document.getElementById('port1_relay_duration_ms').value = cfg.port1_relay_duration_ms;
      document.getElementById('port1_relay2_duration_ms').value = cfg.port1_relay2_duration_ms;
      document.getElementById('port2_relay_duration_ms').value = cfg.port2_relay_duration_ms;
      document.getElementById('port2_relay2_duration_ms').value = cfg.port2_relay2_duration_ms;
      document.getElementById('input_debounce_ms').value = cfg.input_debounce_ms;
      document.getElementById('device_id').value = cfg.device_id;
      document.getElementById('keep_alive_secs').value = cfg.keep_alive_secs;
      document.getElementById('door_alarm_secs').value = cfg.door_alarm_secs;
      document.getElementById('door_open_alarm_buzzer_duration_secs').value = cfg.door_open_alarm_buzzer_duration_secs;
      document.getElementById('invert_door1').value = cfg.invert_door1;
      document.getElementById('invert_door2').value = cfg.invert_door2;
      setStatus('Config loaded', 'success');
    })
    .catch(e => setStatus('Load error: ' + e, 'error'));
}

function saveConfig() {
  const cfg = {
    url_n33bec: document.getElementById('url_n33bec').value,
    cod_tema: document.getElementById('cod_tema').value,
    rex1_relay_gpio: parseInt(document.getElementById('rex1_relay_gpio').value),
    rex2_relay_gpio: parseInt(document.getElementById('rex2_relay_gpio').value),
    port1_relay_gpio: parseInt(document.getElementById('port1_relay_gpio').value),
    port1_relay2_gpio: parseInt(document.getElementById('port1_relay2_gpio').value),
    port2_relay_gpio: parseInt(document.getElementById('port2_relay_gpio').value),
    port2_relay2_gpio: parseInt(document.getElementById('port2_relay2_gpio').value),
    rex1_relay_duration_ms: parseInt(document.getElementById('rex1_relay_duration_ms').value),
    rex2_relay_duration_ms: parseInt(document.getElementById('rex2_relay_duration_ms').value),
    port1_relay_duration_ms: parseInt(document.getElementById('port1_relay_duration_ms').value),
    port1_relay2_duration_ms: parseInt(document.getElementById('port1_relay2_duration_ms').value),
    port2_relay_duration_ms: parseInt(document.getElementById('port2_relay_duration_ms').value),
    port2_relay2_duration_ms: parseInt(document.getElementById('port2_relay2_duration_ms').value),
    input_debounce_ms: parseInt(document.getElementById('input_debounce_ms').value),
    device_id: parseInt(document.getElementById('device_id').value),
    keep_alive_secs: parseInt(document.getElementById('keep_alive_secs').value),
    door_alarm_secs: parseInt(document.getElementById('door_alarm_secs').value),
    door_open_alarm_buzzer_duration_secs: parseInt(document.getElementById('door_open_alarm_buzzer_duration_secs').value),
    invert_door1: parseInt(document.getElementById('invert_door1').value),
    invert_door2: parseInt(document.getElementById('invert_door2').value)
  };

  fetch('/config', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(cfg)
  })
    .then(r => r.text())
    .then(txt => {
      if (txt === 'OK') {
        setStatus('Config saved!', 'success');
      } else {
        setStatus('Error: ' + txt, 'error');
      }
    })
    .catch(e => setStatus('Save error: ' + e, 'error'));
}

function rebootDevice() {
  setOtaStatus('Rebooting device...', 'success');
  setStatus('Rebooting device...', 'success');
  fetch('/reboot', { method: 'POST' })
    .then(r => r.text())
    .then(txt => {
      if (txt.startsWith('OK')) {
        setOtaStatus('Reboot command sent.', 'success');
        setStatus('Reboot command sent.', 'success');
      } else {
        setOtaStatus('Reboot failed: ' + txt, 'error');
        setStatus('Reboot failed: ' + txt, 'error');
      }
    })
    .catch(e => {
      setOtaStatus('Reboot error: ' + e, 'error')
      setStatus('Reboot error: ' + e, 'error')

    });
}

function loadBarrierConfig() {
  fetch('/barrier_config')
    .then(r => r.json())
    .then(cfg => {
      document.getElementById('barrier_opening_ms').value = cfg.barrier_opening_ms;
      document.getElementById('barrier_closing_ms').value = cfg.barrier_closing_ms;
      document.getElementById('barrier_open_ms').value = cfg.barrier_open_ms;
      if (cfg.loop_active_high !== undefined) {
        document.getElementById('loop_active_high').value = cfg.loop_active_high;
      }
      if (cfg.loop_no_object_threshold_secs !== undefined) {
        document.getElementById('loop_no_object_threshold_secs').value = cfg.loop_no_object_threshold_secs;
      }
      if (cfg.motor_speed_percent !== undefined) {
        document.getElementById('motor_speed_percent').value = cfg.motor_speed_percent;
      }
      setStatus('Barrier config loaded', 'success');
    })
    .catch(e => setStatus('Load barrier error: ' + e, 'error'));
}

function saveBarrierConfig() {
  const cfg = {
    barrier_opening_ms: parseInt(document.getElementById('barrier_opening_ms').value),
    barrier_closing_ms: parseInt(document.getElementById('barrier_closing_ms').value),
    barrier_open_ms: parseInt(document.getElementById('barrier_open_ms').value),
    loop_active_high: parseInt(document.getElementById('loop_active_high').value),
    loop_no_object_threshold_secs: parseInt(document.getElementById('loop_no_object_threshold_secs').value),
    motor_speed_percent: parseInt(document.getElementById('motor_speed_percent').value)
  };

  fetch('/barrier_config', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(cfg)
  })
    .then(r => r.text())
    .then(txt => {
      if (txt === 'OK') {
        setStatus('Barrier config saved!', 'success');
      } else {
        setStatus('Error: ' + txt, 'error');
      }
    })
    .catch(e => setStatus('Save barrier error: ' + e, 'error'));
}

function formatBytes(bytes) {
  if (typeof bytes !== 'number' || bytes < 0) {
    return 'unknown';
  }

  if (bytes < 1024) {
    return bytes + ' B';
  }

  const units = ['KB', 'MB', 'GB', 'TB'];
  let value = bytes / 1024;
  let unitIndex = 0;

  while (value >= 1024 && unitIndex < units.length - 1) {
    value /= 1024;
    unitIndex += 1;
  }

  return value.toFixed(value >= 10 ? 1 : 0) + ' ' + units[unitIndex];
}

function loadFirmwareVersion(timeoutMs = 5000) {
  const controller = new AbortController();

  const timeoutId = setTimeout(() => {
    controller.abort();
  }, timeoutMs);

  return fetch('/version', {
    signal: controller.signal
  })
    .then(r => {
      clearTimeout(timeoutId);

      if (!r.ok) {
        throw new Error('HTTP ' + r.status);
      }

      return r.json();
    })
    .then(data => {
      const versionEl = document.getElementById('firmware-version');
      const extraVersionEl = document.getElementById('extra-firmware-version');
      const fsEl = document.getElementById('filesystem-info');

      if (versionEl) {
        versionEl.innerText = 'Version: ' + data.version;
      }

      if (extraVersionEl) {
        extraVersionEl.innerText =
          'Date: ' + data.date + ' ' + data.time;
      }

      if (fsEl) {
        const total = data.fs_total_bytes || 0;
        const free = data.fs_free_bytes || 0;

        fsEl.innerText =
          'Filesystem: ' +
          formatBytes(total) +
          ' total, ' +
          formatBytes(free) +
          ' free';
      }

      return data.version;
    })
    .catch(err => {
      clearTimeout(timeoutId);

      if (err.name === 'AbortError') {
        throw new Error('Request timed out after ' + timeoutMs + ' ms');
      }

      throw err;
    });
}

function loadFirmwareVersionOld() {
  return fetch('/version')
    .then(r => {
      if (!r.ok) {
        throw new Error('HTTP ' + r.status);
      }
      return r.json();
    })
    .then(data => {
      const versionEl = document.getElementById('firmware-version');
      const extraVersionEl = document.getElementById('extra-firmware-version');
      const fsEl = document.getElementById('filesystem-info');

      if (versionEl) {
        versionEl.innerText = 'Version: ' + data.version;
      }

      if (extraVersionEl) {
        extraVersionEl.innerText = 'Date: ' + data.date + ' ' + data.time;
        // ' vesion-app-ota: '+data.version_ota;
      }

      if (fsEl) {
        const total = data.fs_total_bytes || 0;
        const free = data.fs_free_bytes || 0;
        fsEl.innerText =
          'Filesystem: ' + formatBytes(total) + ' total, ' + formatBytes(free) + ' free';
      }

      return data.version;
    });
}

function formatUptime(seconds) {
  if (typeof seconds !== 'number' || seconds < 0) {
    return 'N/A';
  }
  const days = Math.floor(seconds / 86400);
  const hours = Math.floor((seconds % 86400) / 3600);
  const minutes = Math.floor((seconds % 3600) / 60);
  const secs = Math.floor(seconds % 60);
  return days + 'd ' + hours + 'h ' + minutes + 'm ' + secs + 's';
}

function loadInfo() {
  fetch('/info')
    .then(r => {
      if (!r.ok) {
        throw new Error('HTTP ' + r.status);
      }
      return r.json();
    })
    .then(data => {
      const infoContent = document.getElementById('info-content');
      const infoTitle = document.getElementById('info-title');
      if (!infoContent) return;

      let html = '<p><strong>Device ID:</strong> ' + (data.device_id !== undefined ? data.device_id : 'N/A') + '</p>';
      html += '<p><strong>WiFi IP:</strong> ' + (data.wifi_ip || 'N/A') + '</p>';
      html += '<p><strong>ETH IP:</strong> ' + (data.eth_ip || 'N/A') + '</p>';
      html += '<p><strong>Uptime:</strong> ' + formatUptime(data.uptime_sec) + '</p>';

      infoTitle.innerHTML = (data.is_barrier) ? "Access Barrier" : "Access Door"
      infoContent.innerHTML = html;
    })
    .catch(e => {
      const infoContent = document.getElementById('info-content');
      if (infoContent) {
        infoContent.innerHTML = '<p>Error loading info: ' + e.message + '</p>';
      }
    });
}

function loadDeviceInfo() {
  fetch('/device_info')
    .then(r => {
      if (!r.ok) {
        throw new Error('HTTP ' + r.status);
      }
      return r.json();
    })
    .then(data => {
      const infoDiv = document.getElementById('device-info');
      if (!infoDiv) return;

      let html = '<p><strong>MAC Address:</strong> ' + (data.mac || 'N/A') + '</p>';
      html += '<p><strong>Chip Model:</strong> ' + (data.chip_model || 'N/A') + '</p>';
      html += '<p><strong>Chip Cores:</strong> ' + (data.chip_cores || 'N/A') + '</p>';
      html += '<p><strong>Chip Revision:</strong> ' + (data.chip_revision || 'N/A') + '</p>';
      html += '<p><strong>SDK Version:</strong> ' + (data.sdk_version || 'N/A') + '</p>';
      html += '<p><strong>Free Heap:</strong> ' + formatBytes(data.free_heap || 0) + '</p>';
      html += '<p><strong>Minimum Free Heap:</strong> ' + formatBytes(data.min_free_heap || 0) + '</p>';
      html += '<p><strong>Largest Free Heap:</strong> ' + formatBytes(data.largest_free_heap || 0) + '</p>';
      html += '<p><strong>Flash Size:</strong> ' + formatBytes(data.flash_size || 0) + '</p>';
      html += '<p><strong>Flash Speed:</strong> ' + (data.flash_speed || 'N/A') + 'Hz</p>';
      html += '<p><strong>Flash Mode:</strong> ' + (data.flash_mode || 'N/A') + '</p>';
      html += '<p><strong>RTC Time:</strong> ' + (data.rtc_time_ts ? new Date(data.rtc_time_ts * 1000).toLocaleString() : 'Error') + '</p>';
      //html += '<p><strong>SNTP Time:</strong> ' + (data.sntp_time_ts ? new Date(data.sntp_time_ts * 1000).toLocaleString() : 'Timeout') + '</p>';
      html += '<p><strong>System Time:</strong> ' + (data.system_time_ts ? new Date(data.system_time_ts * 1000).toLocaleString() : 'N/A') + '</p>';
      html += '<p><strong>Last Sync Id:</strong> ' + (data.last_sync_id !== undefined ? data.last_sync_id : 'N/A') + '</p>';
      html += '<p><strong>Reset Reason:</strong> ' + (data.reset_reason !== undefined ? resetReasonToStr(data.reset_reason) : 'N/A') + '</p>';

      infoDiv.innerHTML = html;
    })
    .catch(e => {
      const infoDiv = document.getElementById('device-info');
      if (infoDiv) {
        infoDiv.innerHTML = '<p>Error loading device info: ' + e.message + '</p>';
      }
    });
}

function renderQrCode(uri) {
  const canvas = document.createElement('canvas');
  const qrDiv = document.getElementById('dpp-qrcode');
  qrDiv.innerHTML = '';
  qrDiv.appendChild(canvas);
  QRCode.toCanvas(canvas, uri, {
    width: 256,
    margin: 2,
    color: { dark: '#000', light: '#fff' }
  }, function (error) {
    if (error) {
      qrDiv.innerHTML = '<p>Failed to render QR code: ' + error.message + '</p>';
    }
  });
}

function statusColor(status) {
  const colors = {
    connected: 'success',
    dpp_ready: 'success',
    dpp_listening: '',
    connecting: '',
    disconnected: 'error',
    dpp_failed: 'error'
  };
  return colors[status] || '';
}

let lastWifiData = null;

function handleWifiUpdate(data) {
  lastWifiData = data;
  console.log('WiFi status:', data);
  const statusEl = document.getElementById('wifi-status');
  const detailsEl = document.getElementById('wifi-details');
  const qrDiv = document.getElementById('dpp-qrcode');
  const uriDiv = document.getElementById('dpp-uri');
  const dppStatusDiv = document.getElementById('dpp-status');

  if (statusEl) {
    const cls = statusColor(data.status);
    statusEl.innerHTML = '<strong>Status:</strong> ' + data.status + (data.connected ? ' (connected)' : '');
    statusEl.className = 'status ' + cls;
  }

  if (detailsEl) {
    let html = '';
    if (data.ssid) {
      html += '<p><strong>SSID:</strong> ' + data.ssid + '</p>';
    }
    if (data.ip) {
      html += '<p><strong>IP:</strong> ' + data.ip + '</p>';
    }
    detailsEl.innerHTML = html;
  }

  if (qrDiv && uriDiv && dppStatusDiv) {
    console.log('DPP URI:', data.dpp_uri);
    if (data.dpp_uri) {
      renderQrCode(data.dpp_uri);
      uriDiv.textContent = data.dpp_uri;
      dppStatusDiv.innerHTML = '';
    } else {
      const waitingMsg = (data.status === 'dpp_listening')
        ? 'listening for bootstrap...'
        : 'waiting for bootstrap.';
      qrDiv.innerHTML = '<p>No DPP URI available yet. DPP enrollee is ' + waitingMsg + '</p>';
      uriDiv.textContent = '';
      if (data.status === 'dpp_failed') {
        dppStatusDiv.innerHTML = '<p class="status error">DPP authentication failed.</p>';
      }
    }
  }
}

function updateIoStatus(io) {
  const ledMap = {
    door1: { el: 'led-door1', activeHigh: true },
    door2: { el: 'led-door2', activeHigh: true },
    rex1: { el: 'led-rex1', activeHigh: false },
    rex2: { el: 'led-rex2', activeHigh: false },
    rele1: { el: 'led-rele1', activeHigh: true },
    rele2: { el: 'led-rele2', activeHigh: true },
    rele3: { el: 'led-rele3', activeHigh: true }
  };

  for (const [key, cfg] of Object.entries(ledMap)) {
    const el = document.getElementById(cfg.el);
    if (!el) continue;
    const val = io[key] ? 1 : 0;
    const isActive = cfg.activeHigh ? (val === 1) : (val === 0);
    if (isActive) {
      el.classList.add('on');
    } else {
      el.classList.remove('on');
    }
  }
}

function updateBarrierStatus(io) {
  if (!io) return;

  const ledMap = {
    rex1: { el: 'bar-led-rex1', activeHigh: false },
    rex2: { el: 'bar-led-rex2', activeHigh: false },
    loop: { el: 'bar-led-loop', activeHigh: !!io.loop_active_high },
    finish_up: { el: 'bar-led-finish-up', activeHigh: false },
    finish_down: { el: 'bar-led-finish-down', activeHigh: false },
    rele1: { el: 'bar-led-rele1', activeHigh: true },
    rele2: { el: 'bar-led-rele2', activeHigh: true },
    rele3: { el: 'bar-led-rele3', activeHigh: true }
  };

  for (const [key, cfg] of Object.entries(ledMap)) {
    const el = document.getElementById(cfg.el);
    if (!el) continue;
    const val = io[key] ? 1 : 0;
    const isActive = cfg.activeHigh ? (val === 1) : (val === 0);
    if (isActive) {
      el.classList.add('on');
    } else {
      el.classList.remove('on');
    }
  }

  const semRed = document.getElementById('sem-red');
  const semGreen = document.getElementById('sem-green');
  if (semRed && semGreen) {
    if (io.rele3) {
      semRed.classList.remove('on');
      semGreen.classList.add('on');
    } else {
      semRed.classList.add('on');
      semGreen.classList.remove('on');
    }
  }

  if (typeof io.position === 'number') {
    const arm = document.getElementById('barrier-arm');
    const posLabel = document.getElementById('barrier-position');
    if (arm) {
      const angle = -(io.position / 100) * 90;
      arm.style.transform = `translateY(-50%) rotate(${angle}deg)`;
    }
    if (posLabel) {
      posLabel.textContent = io.position + '%';
    }
  }

  if (typeof io.time_up_ms === 'number') {
    const el = document.getElementById('barrier-time-up');
    if (el) el.textContent = io.time_up_ms;
  }
  if (typeof io.time_down_ms === 'number') {
    const el = document.getElementById('barrier-time-down');
    if (el) el.textContent = io.time_down_ms;
  }
  if (typeof io.open_hold_ms === 'number') {
    const el = document.getElementById('barrier-open-hold');
    if (el) el.textContent = io.open_hold_ms;
  }

  if (io.status) {
    const statusEl = document.getElementById('barrier-status');
    if (statusEl) {
      statusEl.textContent = io.status;
      statusEl.className = 'barrier-status';
      if (io.status.indexOf('Error') !== -1 || io.status.indexOf('Stuck') !== -1) {
        statusEl.classList.add('error');
        if (io.status.indexOf('Stuck') !== -1) {
          statusEl.classList.add('stuck');
        }
      }
    }
  }
}

function regenerateDppBootstrap() {
  const dppStatusDiv = document.getElementById('dpp-status');
  dppStatusDiv.innerHTML = '<p class="status">Regenerating QR code...</p>';

  fetch('/dpp/bootstrap', { method: 'POST' })
    .then(r => r.text())
    .then(txt => {
      if (txt.startsWith('OK')) {
        dppStatusDiv.innerHTML = '<p class="status success">QR code regenerated. Scan the new code to provision.</p>';
      } else {
        dppStatusDiv.innerHTML = '<p class="status error">Error: ' + txt + '</p>';
      }
    })
    .catch(e => {
      dppStatusDiv.innerHTML = '<p class="status error">Error: ' + e + '</p>';
    });
}

function authModeToStr(m) {
  const map = {
    0: 'OPEN', 1: 'WEP', 2: 'WPA_PSK', 3: 'WPA2_PSK',
    5: 'WPA2_ENTERPRISE', 6: 'WPA3_PSK', 7: 'WPA2_WPA3_PSK'
  };
  return map[m] || ('AUTH_' + m);
}

function useScanResult(ssid) {
  document.getElementById('wifi-ssid').value = ssid;
  document.getElementById('wifi-password').focus();
}

function connectWifi() {
  const ssid = document.getElementById('wifi-ssid').value.trim();
  const password = document.getElementById('wifi-password').value;
  const statusDiv = document.getElementById('wifi-connect-status');

  if (!ssid) {
    statusDiv.innerHTML = '<p class="status error">SSID is required</p>';
    return;
  }

  statusDiv.innerHTML = '<p class="status">Connecting to "' + escapeHtml(ssid) + '"...</p>';

  fetch('/wifi/connect', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ ssid: ssid, password: password })
  })
    .then(r => r.text())
    .then(txt => {
      if (txt.startsWith('OK')) {
        statusDiv.innerHTML = '<p class="status success">Connect requested. Watch WiFi status above for the result.</p>';
      } else {
        statusDiv.innerHTML = '<p class="status error">' + escapeHtml(txt) + '</p>';
      }
    })
    .catch(e => {
      statusDiv.innerHTML = '<p class="status error">Error: ' + e + '</p>';
    });
}

function loadWifiCredentials() {
  const statusDiv = document.getElementById('wifi-connect-status');
  statusDiv.innerHTML = '<p class="status">Loading...</p>';

  fetch('/wifi/credentials')
    .then(r => r.json())
    .then(data => {
      if (data && data.configured) {
        document.getElementById('wifi-ssid').value = data.ssid || '';
        statusDiv.innerHTML = '<p class="status success">Loaded saved credentials.</p>';
      } else {
        statusDiv.innerHTML = '<p class="status">No saved credentials.</p>';
      }
    })
    .catch(e => {
      statusDiv.innerHTML = '<p class="status error">Error: ' + e + '</p>';
    });
}

function clearWifiCredentials() {
  const statusDiv = document.getElementById('wifi-connect-status');
  if (!confirm('Clear saved WiFi credentials?')) return;

  fetch('/wifi/credentials', { method: 'DELETE' })
    .then(r => r.text())
    .then(txt => {
      if (txt.startsWith('OK')) {
        document.getElementById('wifi-ssid').value = '';
        document.getElementById('wifi-password').value = '';
        statusDiv.innerHTML = '<p class="status success">Saved credentials cleared.</p>';
      } else {
        statusDiv.innerHTML = '<p class="status error">' + escapeHtml(txt) + '</p>';
      }
    })
    .catch(e => {
      statusDiv.innerHTML = '<p class="status error">Error: ' + e + '</p>';
    });
}

function escapeHtml(s) {
  return String(s == null ? '' : s)
    .replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;').replace(/'/g, '&#39;');
}

function escapeAttr(s) {
  return String(s == null ? '' : s).replace(/'/g, "\\'").replace(/"/g, '&quot;');
}

document.addEventListener('DOMContentLoaded', () => {
  const cb = document.getElementById('wifi-show-pass');
  const pw = document.getElementById('wifi-password');
  if (cb && pw) {
    cb.addEventListener('change', () => {
      pw.type = cb.checked ? 'text' : 'password';
    });
  }
});

async function waitForFirmwareApplied() {
  const maxRetries = 60;

  for (let i = 0; i < maxRetries; i++) {
    try {
      const version = await loadFirmwareVersion(1500);

      setOtaStatus(
        'Firmware applied successfully. Running version: ' + version,
        'success'
      );
      return;
    } catch (e) {
      // El equipo sigue reiniciando
    }

    await new Promise(resolve => setTimeout(resolve, 1000));
  }

  setOtaStatus(
    'Timeout waiting for device to come back online.',
    'error'
  );
}

function uploadFirmware() {
  const file = document.getElementById('firmwareFile').files[0];

  if (!file) {
    setOtaStatus('Select a firmware binary first.', 'error');
    return;
  }

  setOtaStatus('Uploading firmware...', 'success');

  fetch('/ota', {
    method: 'POST',
    body: file
  })
    .then(r => r.text())
    .then(txt => {
      if (txt.startsWith('OK')) {
        setOtaStatus(
          'Firmware upload accepted. Waiting for reboot...',
          'success'
        );

        waitForFirmwareApplied();
      } else {
        setOtaStatus('Upload failed: ' + txt, 'error');
      }
    })
    .catch(e => setOtaStatus('Upload error: ' + e, 'error'));
}

function uploadStorageImage() {
  const file = document.getElementById('storageFile').files[0];
  if (!file) {
    setStorageStatus('Select a web bundle first.', 'error');
    return;
  }

  setStorageStatus('Uploading web bundle...', 'success');

  fetch('/storage', {
    method: 'POST',
    body: file
  })
    .then(r => r.text())
    .then(txt => {
      if (txt.startsWith('OK')) {
        setStorageStatus('Web bundle uploaded. Files updated.', 'success');
      } else {
        setStorageStatus('Upload failed: ' + txt, 'error');
      }
    })
    .catch(e => setStorageStatus('Upload error: ' + e, 'error'));
}

document.addEventListener('DOMContentLoaded', () => {
  loadInfo();
  loadFirmwareVersion();
  const activeBtn = document.querySelector('.tab-btn.active');
  const tab = activeBtn ? (activeBtn.getAttribute('onclick') || '').replace("switchTab('", "").replace("', this)", "") : 'cards';
  switchTab(tab, activeBtn);
});

function setStatus(msg, cls) {
  const st = document.getElementById('config-status');
  st.innerText = msg;
  st.className = 'status ' + cls;
}

function setOtaStatus(msg, cls) {
  const st = document.getElementById('ota-status');
  st.innerText = msg;
  st.className = 'status ' + cls;
}

function setStorageStatus(msg, cls) {
  const st = document.getElementById('storage-status');
  st.innerText = msg;
  st.className = 'status ' + cls;
}


function appendLiveEntry(card, ts, ok, tipo_habilitacion, time_consuming, port_id) {
  const ul = document.getElementById('live');
  if (!ul) return;

  const li = document.createElement('li');
  const readableTime = formatTimestamp(ts);
  const eventDisplay = ok ? 'CARD PASSED' : 'CARD DENIED';
  const valueDisplay = wiegand26ToFcCard(card);
  const tipoLabel = tipo_habilitacion === 'P' ? 'Permanent' : tipo_habilitacion === 'T' ? 'Temporary' : 'Unknown';
  const tipoClass = tipo_habilitacion === 'P' ? 'tipo-permanent' : tipo_habilitacion === 'T' ? 'tipo-temporary' : 'tipo-unknown';
  const eventClass = ok ? 'event-passed' : 'event-denied';
  const timeMs = typeof time_consuming === 'number' ? time_consuming / 1000 : 0;
  const timeDisplay = timeMs > 0 ? (timeMs < 1000 ? timeMs.toFixed(0) + ' ms' : (timeMs / 1000).toFixed(2) + ' s') : '';

  li.innerHTML = `${readableTime} - <span class="${eventClass}">${eventDisplay}</span> - Port${port_id} - ${valueDisplay} - <span class="${tipoClass}">${tipoLabel}</span> - <span class="time-consumed">${timeDisplay}</span>`;
  ul.insertBefore(li, ul.firstChild);
  while (ul.children.length > 50) {
    ul.removeChild(ul.lastChild);
  }

  updateLastCardRead(port_id, card, ok, ts);
}

function updateLastCardRead(port_id, card, ok, ts) {
  const elId = port_id === 1 ? 'card-port1' : 'card-port2';
  const el = document.getElementById(elId);
  if (!el) return;

  const valueDisplay = wiegand26ToFcCard(card);
  el.textContent = valueDisplay;

  el.classList.remove('pass', 'deny');
  if (typeof ok === 'boolean') {
    el.classList.add(ok ? 'pass' : 'deny');
  }
}

let ws = null;
let reconnectTimer = null;

function connectWebSocket() {
  if (ws && (
    ws.readyState === WebSocket.OPEN ||
    ws.readyState === WebSocket.CONNECTING
  )) {
    return;
  }

  console.log('Connecting WebSocket...');

  ws = new WebSocket(`ws://${location.host}/ws`);

  ws.onopen = () => {
    console.log('WebSocket connected');
    ws.send('init');
  };

  ws.onmessage = (e) => {
    try {
      const data = JSON.parse(e.data);
      if (data.wifi) {
        handleWifiUpdate(data.wifi);
      } else if (data.card) {
        appendLiveEntry(data.card, data.ts, data.ok, data.tipo_habilitacion, data.time_consuming, data.port_id);
      } else if (data.io) {
        updateIoStatus(data.io);
      } else if (data.barrier) {
        updateBarrierStatus(data.barrier);
      }
    } catch (err) {
      console.error('WebSocket message parse error:', err, e.data);
    }
  };

  ws.onclose = (event) => {
    console.log(
      `WebSocket disconnected (code=${event.code}), reconnecting in 2s...`
    );

    ws = null;

    clearTimeout(reconnectTimer);
    reconnectTimer = setTimeout(connectWebSocket, 2000);
  };

  ws.onerror = (err) => {
    console.error('WebSocket error:', err);
  };
}

// Start connection
connectWebSocket();

function showEnabledCardsLoading() {
  const container = document.getElementById('enabled-cards-list');
  const countEl = document.getElementById('enabled-cards-count');
  if (countEl) countEl.textContent = '(loading...)';
  container.innerHTML = '';
  for (let i = 0; i < 8; i++) {
    const div = document.createElement('div');
    div.className = 'card skeleton';
    div.innerHTML = '<div class="skeleton-line"></div><div class="skeleton-line short"></div>';
    container.appendChild(div);
  }
}

function loadEnabledCards() {
  showEnabledCardsLoading();
  fetch('/cards')
    .then(r => r.json())
    .then(cards => {
      g_cards_list=cards;
      const container = document.getElementById('enabled-cards-list');
      const countEl = document.getElementById('enabled-cards-count');
      container.innerHTML = '';

      const count = Array.isArray(cards) ? cards.length : Object.keys(cards).length;
      if (countEl) countEl.textContent = `(${count})`;

      if (Array.isArray(cards)) {
        cards.forEach(row => {
          const div = document.createElement('div');
          div.className = 'card';
          div.innerText = wiegand26ToFcCard(row.card) + ' (' + row.card + ')';
          container.appendChild(div);
        });
      } else {
        Object.keys(cards).forEach(key => {
          const div = document.createElement('div');
          div.className = 'card';
          div.innerText = key + ' : ' + cards[key];
          container.appendChild(div);
        });
      }
    })
    .catch(e => {
      document.getElementById('enabled-cards-list').innerText = 'Error loading cards: ' + e;
    });
}

function resetReasonToStr(v) {
  const num = Number(v);
  const reasons = [
    "ESP_RST_UNKNOWN",
    "ESP_RST_POWERON",
    "ESP_RST_EXT",
    "ESP_RST_SW",
    "ESP_RST_PANIC",
    "ESP_RST_INT_WDT",
    "ESP_RST_TASK_WDT",
    "ESP_RST_WDT",
    "ESP_RST_DEEPSLEEP",
    "ESP_RST_BROWNOUT",
    "ESP_RST_SDIO",
    "ESP_RST_USB",
    "ESP_RST_JTAG",
    "ESP_RST_EFUSE",
    "ESP_RST_PWR_GLITCH",
    "ESP_RST_CPU_LOCKUP"
  ];
  const labels = [
    "Reset reason unknown",
    "Power-on reset",
    "Reset by external pin",
    "Software reset",
    "Panic/exception reset",
    "Interrupt watchdog reset",
    "Task watchdog reset",
    "Other watchdog reset",
    "Woke from deep sleep",
    "Brownout reset",
    "SDIO reset",
    "USB peripheral reset",
    "JTAG reset",
    "eFuse error reset",
    "Power glitch reset",
    "CPU lockup reset"
  ];
  if (!isNaN(num) && num >= 0 && num < reasons.length) {
    return labels[num] + " (" + reasons[num] + ")";
  }
  return "UNKNOWN RESET (" + v + ")";
}

function formatTimestamp(ts) {
  const ms = Math.floor(ts / 1000);
  const micros = ts % 1000000;

  const base = new Date(ms).toLocaleString();

  return `${base}.${String(micros).padStart(6, "0")}`;
}

function wiegand26ToFcCard(value) {
  const raw = Number(value);
  const facility = (raw >>> 17) & 0xFF;
  const card = (raw >>> 1) & 0xFFFF;
  return String(facility).padStart(3, '0') + '-' + String(card).padStart(5, '0');
}

function loadLogs() {
  const btn = document.getElementById('logsRefreshBtn');
  const loadingEl = document.getElementById('logs-loading');
  const container = document.getElementById('logs-list');

  if (btn) btn.disabled = true;
  if (loadingEl) { loadingEl.style.display = 'inline'; loadingEl.textContent = 'Loading...'; }
  if (container) container.innerHTML = '';

  fetch('/logs')
    .then(r => r.json())
    .then(logs => {
      const sorted = logs.sort((a, b) => b.ts - a.ts);
      const countEl = document.getElementById('logs-count');
      if (countEl) countEl.textContent = `(${sorted.length})`;

      sorted
        .forEach(log => {
          const div = document.createElement('div');
          div.className = 'card';

          if (typeof log === 'object') {
            const readableTime = formatTimestamp(log.ts);
            let valueDisplay = log.value;
            let eventDisplay = "";

            if (log.event_id == 1) {
              eventDisplay = "SYSTEM START";
              if (!isNaN(Number(log.value)) && Number(log.value) >= 0 && Number(log.value) < 16) {
                valueDisplay = resetReasonToStr(log.value);
              }
            } else if (log.event_id == 10) {
              eventDisplay = "CARD PASSED";
            } else if (log.event_id == 11) {
              eventDisplay = "CARD DENIED";
            } else if (log.event_id == 6) {
              eventDisplay = "REX";
            } else if (log.event_id == 5) {
              eventDisplay = "DOOR";
            } else if (log.event_id == 2) {
              eventDisplay = "POWER";
            } else if (log.event_id == 7) {
              eventDisplay = "DOOR ALARM" ;
            }else {
              eventDisplay = "EVENT" + log.event_id;
            }

            if (log.event_id == 10 || log.event_id == 11) {
              valueDisplay = `${wiegand26ToFcCard(log.value)} (${log.value})`;
            }

            div.innerText = `${readableTime} - ${eventDisplay} - Port${log.port_id} - ${valueDisplay}`;
          } else {
            div.innerText = log;
          }

          container.appendChild(div);
        });
    })
    .catch(e => {
      const container = document.getElementById('logs-list');
      container.innerText = 'Error loading logs: ' + e;
    })
    .finally(() => {
      if (btn) btn.disabled = false;
      if (loadingEl) loadingEl.style.display = 'none';
    });
}
