(() => {
  'use strict';

  const isWebView2 = !!(window.chrome && window.chrome.webview);
  const ASSET_BASE = isWebView2 ? 'https://swmp.assets' : '/assets';
  let assetVer = 1;
  const assetUrl = (rel) => `${ASSET_BASE}/${rel}${assetVer > 1 ? `?v=${assetVer}` : ''}`;

  let catalog = null;
  let state = null;
  let selectedSlot = 0; // 0 = Base, 1..6 = Fighter Pilot
  let activeTab = 'hangar';
  let modalCtx = null;
  let netFieldsInitialized = false;
  let offlinePreview = false;
  let flashSlotKey = null;
  let lastPolledRev = 0;
  let lastCatalogRev = 0;
  let statePollInFlight = false;

  const post = (obj) => {
    if (isWebView2) {
      window.chrome.webview.postMessage(obj);
      return;
    }
    fetch('/api/cmd', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(obj),
    })
      .then((r) => (r.ok ? r.json() : null))
      .then((msg) => {
        if (msg && msg.type === 'state') {
          applyIncomingState(msg);
        }
      })
      .catch(() => {});
  };

  // Transition trackers for LoL-style audio cues & waiting timer
  let prevNetState = -1;
  let prevConnected = false;
  let prevLaunchPhase = 0;
  let prevLogTail = '';
  let waitStartedAtMs = 0;

  const $ = (id) => document.getElementById(id);

  const persistProfileInputs = () => {
    const nameEl = $('inp-name');
    const ipEl = $('inp-ip');
    const portEl = $('inp-port');
    if (!nameEl || !ipEl || !portEl) return;
    post({
      cmd: 'setProfile',
      name: nameEl.value.trim(),
      ip: ipEl.value.trim(),
      port: parseInt(portEl.value, 10) || 27015,
    });
  };

  // Official StandartColors.xml category hex colors
  const CAT_COLORS = {
    bigGuns:        '#FFC040', // ColorBigGun
    smallGuns:      '#F0F020', // ColorSmallGun
    rockets:        '#80FF80', // ColorRocket
    fighterSystems: '#40C0FF', // ColorSystem
    setBaseTurret:  '#FFA060', // ColorTurret
    setBaseSystem:  '#60A0FF', // ColorBaseSystem
    empty:          '#408080', // IntFonPas
  };

  const FRAME_ID_MAP = {
    bigGuns:        'biggun',
    smallGuns:      'smallgun',
    rockets:        'rocket',
    fighterSystems: 'system',
    setBaseTurret:  'turret',
    setBaseSystem:  'basesystem',
  };

  const tr = (key, fallback = '') => {
    if (catalog && catalog.strings && typeof catalog.strings[key] === 'string') {
      return catalog.strings[key];
    }
    return fallback || key;
  };

  const trFmt = (key, ...args) => {
    let s = tr(key, key);
    args.forEach((arg, idx) => {
      s = s.split(`{${idx}}`).join(String(arg));
    });
    return s;
  };

  const fmtCr = (n) => {
    const v = Math.max(0, Math.round(Number(n) || 0));
    return String(v).replace(/\B(?=(\d{3})+(?!\d))/g, ' ');
  };

  const crUnit = () => tr('unit.cr', 'Cr');
  const labelHead = (key, fallback) => tr(key, fallback).split(':')[0].replace('{0}', '').trim();

  const safeItem = (arr, idx) => {
    if (!Array.isArray(arr) || arr.length === 0) return null;
    const i = Math.max(0, Math.min(arr.length - 1, Number(idx) || 0));
    return arr[i];
  };

  const imgHtml = (url, cls = '', alt = '') =>
    `<img class="${cls}" src="${url}" alt="${alt}" onerror="this.style.visibility='hidden'" />`;

  const pilotIconUrl = (pilot, variant) => {
    if (!pilot) return '';
    const useAlt = !!variant && !!pilot.hasAlt && !!pilot.altXmlName;
    const xml = useAlt ? pilot.altXmlName : pilot.xmlName;
    return assetUrl(`pilot/${xml}.png`);
  };

  const baseVariantSpec = (fleet) => {
    const idx = fleet && fleet.base ? fleet.base.hullVariant : 0;
    return safeItem(catalog && catalog.baseVariants, idx) || {
      idx: 0,
      xmlName: 'Mothership',
      name: (catalog && catalog.baseHull) ? catalog.baseHull.name : 'Mothership',
    };
  };

  const fighterSkinSpec = (hull, skinIdx) => {
    if (!hull) return { idx: 0, xmlName: '', factionKey: 'pl', name: '' };
    return safeItem(hull.skins, skinIdx) || { idx: 0, xmlName: hull.xmlName, factionKey: 'pl', name: '' };
  };

  // ---------- Star Wolves Audio Engine (BGM .ogg + Low-Latency WebAudio .wav SFX) ----------
  const AudioEngine = (() => {
    const tracks = ['music_menu', 'music_hangar', 'music_ambient1', 'music_ambient5'];
    const sfxIds = [
      'sfx_hover', 'sfx_click', 'sfx_select', 'sfx_equip', 'sfx_connect',
      'sfx_chat', 'sfx_ready', 'sfx_unready', 'sfx_launch', 'sfx_error',
    ];
    let trackIdx = 0;
    let bgmEl = null;
    let ctx = null;
    const sfxBuffers = new Map();
    let sfxEnabled = true;
    let musicEnabled = true;
    let muteInitDone = false;
    let lastHoverMs = 0;
    let pausedByGame = false;

    function ensureAudioCtx() {
      if (!ctx) {
        const AC = window.AudioContext || window.webkitAudioContext;
        if (AC) ctx = new AC();
      }
      if (ctx && ctx.state === 'suspended') {
        ctx.resume().catch(() => {});
      }
      return ctx;
    }

    async function preloadSfx() {
      const ac = ensureAudioCtx();
      if (!ac) return;
      for (const id of sfxIds) {
        try {
          const resp = await fetch(assetUrl(`audio/${id}`));
          if (!resp.ok) continue;
          const arr = await resp.arrayBuffer();
          const buf = await ac.decodeAudioData(arr);
          sfxBuffers.set(id, buf);
        } catch (_) {}
      }
    }

    function playSfx(id, vol = 0.42) {
      if (!sfxEnabled) return;
      if (id === 'sfx_hover') {
        const now = performance.now();
        if (now - lastHoverMs < 60) return;
        lastHoverMs = now;
        vol = 0.22;
      }
      const ac = ensureAudioCtx();
      const buf = sfxBuffers.get(id);
      if (ac && buf) {
        try {
          const src = ac.createBufferSource();
          src.buffer = buf;
          const gain = ac.createGain();
          gain.gain.value = vol;
          src.connect(gain);
          gain.connect(ac.destination);
          src.start(0);
          return;
        } catch (_) {}
      }
    }

    function playTrack(idx) {
      if (!bgmEl) {
        bgmEl = new Audio();
        bgmEl.volume = 0.24;
        bgmEl.addEventListener('ended', () => {
          trackIdx = (trackIdx + 1) % tracks.length;
          playTrack(trackIdx);
        });
      }
      bgmEl.src = assetUrl(`audio/${tracks[idx % tracks.length]}`);
      if (musicEnabled && !pausedByGame) {
        bgmEl.play().catch(() => {});
      }
    }

    function initFromState(defaultMuteMusic) {
      if (!muteInitDone) {
        muteInitDone = true;
        musicEnabled = !defaultMuteMusic;
        updateAudioButtons();
        if (musicEnabled) playTrack(0);
      }
    }

    function setInGamePaused(inGame) {
      if (pausedByGame === inGame) return;
      pausedByGame = inGame;
      if (!bgmEl) return;
      if (inGame) bgmEl.pause();
      else if (musicEnabled) bgmEl.play().catch(() => {});
    }

    function toggleMusic() {
      musicEnabled = !musicEnabled;
      if (!bgmEl && musicEnabled) playTrack(0);
      else if (bgmEl) {
        if (musicEnabled && !pausedByGame) bgmEl.play().catch(() => {});
        else bgmEl.pause();
      }
      updateAudioButtons();
      playSfx('sfx_click');
    }

    function toggleSfx() {
      sfxEnabled = !sfxEnabled;
      updateAudioButtons();
      if (sfxEnabled) playSfx('sfx_click');
    }

    function isMusicOn() { return musicEnabled && !pausedByGame; }
    function isSfxOn() { return sfxEnabled; }

    function kickOnUserGesture() {
      ensureAudioCtx();
      if (bgmEl && musicEnabled && !pausedByGame && bgmEl.paused) {
        bgmEl.play().catch(() => {});
      }
    }

    preloadSfx();
    window.addEventListener('pointerdown', kickOnUserGesture, { once: true });

    return { playSfx, initFromState, setInGamePaused, toggleMusic, toggleSfx, isMusicOn, isSfxOn };
  })();

  function updateAudioButtons() {
    const mBtn = $('btn-music');
    const sBtn = $('btn-sfx');
    if (mBtn) {
      mBtn.classList.toggle('muted', !AudioEngine.isMusicOn());
      $('lbl-music').textContent = AudioEngine.isMusicOn()
        ? tr('audio.music_on', 'MUS: ON')
        : tr('audio.music_off', 'MUS: OFF');
    }
    if (sBtn) {
      sBtn.classList.toggle('muted', !AudioEngine.isSfxOn());
      sBtn.textContent = AudioEngine.isSfxOn()
        ? tr('audio.sfx_on', 'SFX: ON')
        : tr('audio.sfx_off', 'SFX: OFF');
    }
  }

  // ---------- Ambient Floating Space Dust Canvas ----------
  function startFxCanvas() {
    const canvas = $('fx-canvas');
    if (!canvas) return;
    const ctx = canvas.getContext('2d');
    let parts = [];

    const resize = () => {
      canvas.width = window.innerWidth;
      canvas.height = window.innerHeight;
      parts = Array.from({ length: 58 }, () => ({
        x: Math.random() * canvas.width,
        y: Math.random() * canvas.height,
        r: Math.random() * 1.5 + 0.4,
        a: Math.random() * 0.42 + 0.12,
        vx: (Math.random() - 0.5) * 0.12,
        vy: -(Math.random() * 0.16 + 0.04),
      }));
    };
    resize();
    window.addEventListener('resize', resize);

    const frame = () => {
      ctx.clearRect(0, 0, canvas.width, canvas.height);
      for (const p of parts) {
        p.x += p.vx;
        p.y += p.vy;
        if (p.y < -3) { p.y = canvas.height + 2; p.x = Math.random() * canvas.width; }
        if (p.x < -3) p.x = canvas.width + 2;
        if (p.x > canvas.width + 3) p.x = -2;
        ctx.fillStyle = `rgba(128, 232, 232, ${p.a})`;
        ctx.fillRect(p.x, p.y, p.r, p.r);
      }
      requestAnimationFrame(frame);
    };
    requestAnimationFrame(frame);
  }

  function applyStaticLabels() {
    if (!catalog) return;
    $('brand-title').textContent = tr('app.brand_title', 'STAR WOLVES');
    $('brand-sub').textContent = tr('app.brand_sub', 'MULTIPLAYER CLIENT');
    $('tab-btn-hangar').textContent = tr('tab.hangar', 'HANGAR & SHOP');
    $('tab-btn-lobby').textContent = tr('tab.lobby', 'LOBBY & CHAT');
    $('btn-host').textContent = tr('btn.host', 'HOST');
    $('btn-join').textContent = tr('btn.join', 'JOIN');
    $('btn-disc').textContent = tr('btn.disconnect', 'DISCONNECT');
    $('lbl-mode').textContent = tr('lbl.mission_mode', 'MISSION MODE');
    $('lbl-budget').textContent = tr('hangar.budget_label', tr('lbl.fleet_budget', 'FLEET BUDGET'));
    $('lbl-roster-title').textContent = tr('roster.title', 'SQUADRON ROSTER');
    $('btn-starter').textContent = tr('btn.starter_squad', 'STARTER SQUAD');
    $('btn-clear-pilots').textContent = tr('btn.clear_pilots', 'CLEAR PILOTS');
    $('lbl-stage-title').textContent = tr('hangar.stage_title', 'TACTICAL HANGAR');
    $('locked-banner').textContent = tr('gate.locked_banner', 'SQUADRON LOCKED (READY)');
    $('lbl-comms-title').textContent = tr('lobby.comms_title', 'COMMS & MISSION LOG');
    $('lbl-partner-title').textContent = tr('lobby.partner_title', 'PARTNER SQUADRON PREVIEW');
    $('btn-send-chat').textContent = tr('btn.send', 'SEND');
    $('lbl-tray-hint').textContent = tr('lobby.tray_hint', '');
    $('pill-coop-rewards').textContent = tr('lobby.coop_rewards', '');
    $('inp-chat').placeholder = tr('lobby.chat_placeholder', 'Type message...');
    $('picker-close').textContent = tr('hangar.picker_close', 'CLOSE');
    $('lbl-squad-paint').textContent = tr('hangar.squad_paint', 'Squadron:');
    $('btn-lang').textContent = (catalog.activeLang || 'pl').toUpperCase();
    $('btn-browse-game').textContent = tr('btn.browse_game', 'BROWSE...');
    $('btn-locate-game').textContent = tr('btn.locate_game', 'LOCATE EXE');
    updateAudioButtons();

    const selSquadSkin = $('sel-squad-skin');
    if (selSquadSkin && Array.isArray(catalog.squadSkins)) {
      const prevSkin = selSquadSkin.value;
      selSquadSkin.innerHTML = catalog.squadSkins
        .map((s) => `<option value="${s.key}">${s.name}</option>`)
        .join('');
      if (prevSkin) selSquadSkin.value = prevSkin;
    }

    const selMode = $('sel-mode');
    const prevMode = selMode.value;
    selMode.innerHTML = `
      <option value="0">${tr('mode.coop', 'CO-OP: Pirate Waves')}</option>
      <option value="1">${tr('mode.duel', '1v1 Duel')}</option>
    `;
    if (prevMode !== '') selMode.value = prevMode;

    const legendItems = [
      [CAT_COLORS.bigGuns, labelHead('slot.big_gun', 'Big Gun').replace('{0}', '').trim()],
      [CAT_COLORS.smallGuns, labelHead('slot.small_gun', 'SmallGun').replace('{0}', '').trim()],
      [CAT_COLORS.rockets, labelHead('slot.rocket', 'Rocket').replace('{0}', '').trim()],
      [CAT_COLORS.fighterSystems, labelHead('slot.system', 'System').replace('{0}', '').trim()],
      [CAT_COLORS.setBaseTurret, labelHead('slot.turret', 'Turret').replace('{0}', '').trim()],
      [CAT_COLORS.setBaseSystem, tr('hangar.cat_base_systems', 'Base Systems')],
    ];
    $('blueprint-legend').innerHTML = legendItems
      .map(([col, lbl]) => `
        <span class="leg-item" style="color:${col}">
          <span class="leg-swatch" style="background:${col}"></span>${lbl}
        </span>
      `).join('');
  }

  function renderLobbyGate() {
    if (!catalog || !state) return;
    const gate = $('lobby-gate');
    const card = $('gate-card');

    // Reset offline preview automatically once networking begins
    if (state.netState > 0 || state.launchPhase > 0) {
      offlinePreview = false;
    }

    if (state.launchPhase >= 1) {
      gate.classList.remove('hidden');
      card.innerHTML = `
        <div class="radar-spinner">
          <div class="radar-ring-outer"></div>
          <div class="radar-ring-inner"></div>
          <div class="radar-core"></div>
        </div>
        <div class="gate-title" style="color:var(--col-biggun)">${tr('gate.launching_title', 'MISSION ACCEPTED')}</div>
        <div class="gate-desc">${tr('gate.launching_desc', 'Launching Star Wolves...')}</div>
      `;
      return;
    }

    if (state.netState === 1 || state.netState === 2) {
      gate.classList.remove('hidden');
      const isHostWait = state.netState === 1;
      const elapsedSec = waitStartedAtMs ? Math.max(0, Math.floor((Date.now() - waitStartedAtMs) / 1000)) : 0;
      const mm = String(Math.floor(elapsedSec / 60)).padStart(2, '0');
      const ss = String(elapsedSec % 60).padStart(2, '0');

      const title = isHostWait ? tr('gate.waiting_host_title', 'WAITING FOR PARTNER') : tr('gate.joining_title', 'CONNECTING');
      const desc = isHostWait
        ? trFmt('gate.waiting_host_desc', $('inp-port').value.trim() || state.port)
        : trFmt('gate.joining_desc', $('inp-ip').value.trim() || state.targetIp, $('inp-port').value.trim() || state.port);

      card.innerHTML = `
        <div class="radar-spinner">
          <div class="radar-ring-outer"></div>
          <div class="radar-ring-inner"></div>
          <div class="radar-core"></div>
        </div>
        <div class="gate-title">${title}</div>
        <div class="gate-desc">${desc}</div>
        <div class="gate-timer" id="gate-timer">${mm}:${ss}</div>
        <button class="btn-modern danger sfx-hover" id="gate-cancel">${tr('gate.btn_cancel', 'CANCEL')}</button>
      `;
      $('gate-cancel').onclick = () => {
        AudioEngine.playSfx('sfx_click');
        post({ cmd: 'disconnect' });
      };
      return;
    }

    if (state.netState === 0 && !offlinePreview) {
      gate.classList.remove('hidden');
      card.innerHTML = `
        <div class="gate-brand">
          <div class="gate-brand-main">${tr('app.brand_title', 'STAR WOLVES')}</div>
          <div class="gate-brand-sub">${tr('app.brand_sub', 'MULTIPLAYER')}</div>
        </div>
        <div class="gate-title">${tr('gate.title_offline', 'MULTIPLAYER LOBBY')}</div>
        <div class="gate-desc">${tr('gate.desc_offline', 'Host or join a match to configure your fleet.')}</div>
        <div class="gate-form">
          <input class="sw-input" id="gate-name" type="text" maxlength="24" value="${$('inp-name').value}" spellcheck="false" />
          <input class="sw-input" id="gate-ip" type="text" maxlength="40" value="${$('inp-ip').value}" spellcheck="false" />
          <input class="sw-input" id="gate-port" type="text" maxlength="6" value="${$('inp-port').value}" spellcheck="false" />
        </div>
        <div class="gate-btn-row">
          <button class="btn-chamfer ready-btn sfx-hover" id="gate-host">${tr('gate.btn_host', 'HOST LOBBY')}</button>
          <button class="btn-chamfer launch-btn sfx-hover" id="gate-join">${tr('gate.btn_join', 'JOIN LOBBY')}</button>
        </div>
        <button class="gate-link sfx-hover" id="gate-preview">${tr('gate.btn_offline_preview', 'Offline hangar preview')}</button>
      `;

      const syncToHeader = () => {
        $('inp-name').value = $('gate-name').value;
        $('inp-ip').value = $('gate-ip').value;
        $('inp-port').value = $('gate-port').value;
      };
      $('gate-name').oninput = syncToHeader;
      $('gate-ip').oninput = syncToHeader;
      $('gate-port').oninput = syncToHeader;
      $('gate-name').onchange = () => { syncToHeader(); persistProfileInputs(); };
      $('gate-ip').onchange = () => { syncToHeader(); persistProfileInputs(); };
      $('gate-port').onchange = () => { syncToHeader(); persistProfileInputs(); };

      $('gate-host').onclick = () => {
        syncToHeader();
        AudioEngine.playSfx('sfx_click');
        post({ cmd: 'host', name: $('inp-name').value.trim(), port: parseInt($('inp-port').value, 10) || 27015 });
      };
      $('gate-join').onclick = () => {
        syncToHeader();
        AudioEngine.playSfx('sfx_click');
        post({ cmd: 'join', name: $('inp-name').value.trim(), ip: $('inp-ip').value.trim(), port: parseInt($('inp-port').value, 10) || 27015 });
      };
      $('gate-preview').onclick = () => {
        syncToHeader();
        persistProfileInputs();
        AudioEngine.playSfx('sfx_select');
        offlinePreview = true;
        renderLobbyGate();
      };
      return;
    }

    gate.classList.add('hidden');
  }

  function renderHeaderAndStrip() {
    if (!catalog || !state) return;

    if (!netFieldsInitialized) {
      $('inp-name').value = state.playerName || 'Player';
      $('inp-ip').value = state.targetIp || '127.0.0.1';
      $('inp-port').value = String(state.port || 27015);
      netFieldsInitialized = true;
    }

    const active = !!state.isActive;
    $('inp-name').disabled = active;
    $('inp-ip').disabled = active;
    $('inp-port').disabled = active;
    $('btn-host').classList.toggle('hidden', active);
    $('btn-join').classList.toggle('hidden', active);
    $('btn-disc').classList.toggle('hidden', !active);

    const badge = $('net-badge');
    badge.className = 'net-badge';
    if (state.netState === 3) {
      badge.textContent = tr('net.host_live', 'HOST LIVE');
      badge.classList.add('host-live');
    } else if (state.netState === 4) {
      badge.textContent = tr('net.linked', 'LINKED');
      badge.classList.add('linked');
    } else if (state.netState === 1) {
      badge.textContent = tr('net.hosting', 'HOSTING...');
      badge.classList.add('hosting');
    } else if (state.netState === 2) {
      badge.textContent = tr('net.joining', 'JOINING...');
      badge.classList.add('joining');
    } else {
      badge.textContent = tr('net.offline', 'OFFLINE');
      badge.classList.add('offline');
    }

    const canHostEdit = (!state.isActive || state.isHost) && !state.localReady;
    const selMode = $('sel-mode');
    selMode.value = String(state.customMode || 0);
    selMode.disabled = !canHostEdit;

    const selBudget = $('sel-budget');
    const presets = state.budgetPresets || [100000, 200000, 350000, 600000, 1000000, 1500000, 2500000, 4000000, 6000000, 10000000];
    const desiredList = presets.includes(state.budgetCredits)
      ? presets
      : [...presets, state.budgetCredits].sort((a, b) => a - b);
    selBudget.innerHTML = desiredList
      .map((b) => `<option value="${b}">${fmtCr(b)} ${crUnit()}</option>`)
      .join('');
    selBudget.value = String(state.budgetCredits);
    selBudget.disabled = !canHostEdit;

    const spent = state.localSpent || 0;
    const budget = Math.max(1, state.budgetCredits || 200000);
    const over = spent > budget;
    const pct = Math.min(100, Math.round((spent / budget) * 100));

    const readout = $('budget-readout');
    readout.textContent = `${fmtCr(spent)} / ${fmtCr(budget)} ${crUnit()}`;
    readout.classList.toggle('over', over);

    const remEl = $('budget-rem');
    remEl.textContent = over
      ? trFmt('budget.over', fmtCr(spent), fmtCr(budget), fmtCr(spent - budget))
      : `(${fmtCr(budget - spent)} ${crUnit()})`;
    remEl.style.color = over ? '#FF3B3B' : '#60C0C0';

    const fill = $('budget-bar-fill');
    fill.style.width = `${pct}%`;
    fill.classList.toggle('over', over);

    const locBtn = $('btn-locate-game');
    if (locBtn) {
      locBtn.classList.toggle('hidden', !!state.gameExeReady);
      locBtn.title = state.gameExe || tr('lobby.game_path_hint', 'Click to locate StarWolves.exe');
    }

    // Ready Lock-In styling on Hangar controls
    const locked = !!state.localReady;
    $('squad-panel').classList.toggle('fleet-locked', locked);
    $('blueprint-panel').classList.toggle('fleet-locked', locked);
    $('locked-banner').classList.toggle('hidden', !locked);

    const selSquadSkin = $('sel-squad-skin');
    const btnVarA = $('btn-squad-var-a');
    const btnVarB = $('btn-squad-var-b');
    if (selSquadSkin && state.localFleet && Array.isArray(state.localFleet.pilots)) {
      selSquadSkin.disabled = locked;
      const counts = {};
      let varBCount = 0;
      let activeAltCount = 0;
      state.localFleet.pilots.forEach((ps) => {
        if (!ps.active) return;
        const h = safeItem(catalog.hulls, ps.hullIdx);
        const sk = fighterSkinSpec(h, ps.skinIdx);
        const fk = sk.factionKey || 'pl';
        counts[fk] = (counts[fk] || 0) + 1;
        const p = safeItem(catalog.fighterPilots, ps.pilotIdx);
        if (p && p.hasAlt) {
          activeAltCount++;
          if (ps.pilotVariant) varBCount++;
        }
      });
      const domFaction = Object.entries(counts).sort((a, b) => b[1] - a[1])[0]?.[0] || 'pl';
      if (Array.from(selSquadSkin.options).some((o) => o.value === domFaction)) {
        selSquadSkin.value = domFaction;
      }
      if (btnVarA && btnVarB) {
        const allB = activeAltCount > 0 && varBCount === activeAltCount;
        const allA = varBCount === 0;
        btnVarA.disabled = locked;
        btnVarB.disabled = locked;
        btnVarA.classList.toggle('active', allA);
        btnVarB.classList.toggle('active', allB);
        btnVarB.classList.toggle('alt-b', allB);
      }
    }
  }

  function renderRosterList() {
    if (!catalog || !state) return;
    const fleet = state.localFleet;
    const list = $('roster-list');
    const cr = crUnit();

    const basePilot = safeItem(catalog.basePilots, fleet.base.pilotIdx);
    const baseVar = baseVariantSpec(fleet);
    const baseHullName = baseVar ? baseVar.name : (catalog.baseHull ? catalog.baseHull.name : 'Mothership');
    let html = `
      <div class="unit-card sfx-hover ${selectedSlot === 0 ? 'selected' : ''}" data-slot="0">
        <div class="grp-bar grp-0"></div>
        <div class="fr82-mini">
          ${imgHtml(assetUrl(`hull/${baseVar.xmlName}.png`), 'item-img', baseHullName)}
          ${imgHtml(assetUrl('frame/fighter.png'), 'frame-overlay')}
        </div>
        <div class="pilot-mini">
          ${basePilot ? imgHtml(pilotIconUrl(basePilot, fleet.base.pilotVariant), '', basePilot.name) : ''}
        </div>
        <div class="unit-meta">
          <div class="unit-name">${trFmt('roster.base_tag', baseHullName)}</div>
          <div class="unit-sub">${basePilot ? trFmt('roster.cmd_prefix', basePilot.name) : ''}</div>
        </div>
        <div class="unit-cost">${fmtCr(fleet.base.cost)} ${cr}</div>
      </div>
    `;

    fleet.pilots.forEach((ps, idx) => {
      const slot = idx + 1;
      const sel = selectedSlot === slot ? 'selected' : '';
      if (!ps.active) {
        html += `
          <div class="unit-card empty-slot sfx-hover ${sel}" data-slot="${slot}">
            <div class="grp-bar grp-${slot}"></div>
            <div class="empty-slot-label">${tr('hangar.empty_slot_click', '+ EMPTY SLOT')}</div>
          </div>
        `;
      } else {
        const hull = safeItem(catalog.hulls, ps.hullIdx);
        const skin = fighterSkinSpec(hull, ps.skinIdx);
        const pilot = safeItem(catalog.fighterPilots, ps.pilotIdx);
        html += `
          <div class="unit-card sfx-hover ${sel}" data-slot="${slot}">
            <div class="grp-bar grp-${slot}"></div>
            <div class="fr82-mini">
              ${hull ? imgHtml(assetUrl(`hull/${skin.xmlName}.png`), 'item-img', hull.name) : ''}
              ${imgHtml(assetUrl('frame/fighter.png'), 'frame-overlay')}
            </div>
            <div class="pilot-mini">
              ${pilot ? imgHtml(pilotIconUrl(pilot, ps.pilotVariant), '', pilot.name) : ''}
            </div>
            <div class="unit-meta">
              <div class="unit-name">[P${slot}] ${hull ? hull.name : ''}</div>
              <div class="unit-sub">${pilot ? pilot.name : ''}</div>
            </div>
            <div class="unit-cost">${fmtCr(ps.cost)} ${cr}</div>
          </div>
        `;
      }
    });

    list.innerHTML = html;
    list.querySelectorAll('.unit-card').forEach((card) => {
      card.addEventListener('click', () => {
        const slot = Number(card.dataset.slot);
        if (slot > 0 && !state.localFleet.pilots[slot - 1].active) {
          if (state.localReady) { AudioEngine.playSfx('sfx_error'); return; }
          selectedSlot = slot;
          AudioEngine.playSfx('sfx_equip');
          post({ cmd: 'setPilotActive', slot, active: true });
        } else {
          selectedSlot = slot;
          AudioEngine.playSfx('sfx_select');
          renderHangarBlueprint();
          renderRosterList();
        }
      });
    });
  }

  function renderHangarBlueprint() {
    if (!catalog || !state) return;
    const fleet = state.localFleet;
    const teleEl = $('unit-telemetry-bar');
    const stageEl = $('blueprint-stage');
    const cr = crUnit();

    const isBase = selectedSlot === 0;
    const ps = isBase ? null : fleet.pilots[selectedSlot - 1];

    if (!isBase && (!ps || !ps.active)) {
      teleEl.innerHTML = `<div class="tele-title">${trFmt('ship.inactive_title', selectedSlot)}</div>`;
      stageEl.innerHTML = `
        <div class="empty-bay-box">
          <div class="tele-title">${trFmt('ship.inactive_title', selectedSlot)}</div>
          <div class="tele-sub">${tr('hangar.empty_slot_desc', 'Click below to deploy a fighter')}</div>
          <button class="btn-chamfer ready-btn sfx-hover" id="btn-deploy-empty">${tr('hangar.btn_deploy', 'DEPLOY PILOT')}</button>
        </div>
      `;
      $('btn-deploy-empty').onclick = () => {
        if (state.localReady) { AudioEngine.playSfx('sfx_error'); return; }
        AudioEngine.playSfx('sfx_equip');
        post({ cmd: 'setPilotActive', slot: selectedSlot, active: true });
      };
      return;
    }

    const hull = isBase ? catalog.baseHull : safeItem(catalog.hulls, ps.hullIdx);
    const baseVar = isBase ? baseVariantSpec(fleet) : null;
    const fSkin = !isBase ? fighterSkinSpec(hull, ps.skinIdx) : null;
    const hullThumbXml = isBase ? baseVar.xmlName : (fSkin ? fSkin.xmlName : hull.xmlName);
    const pilot = isBase
      ? safeItem(catalog.basePilots, fleet.base.pilotIdx)
      : safeItem(catalog.fighterPilots, ps.pilotIdx);
    const pilotVar = isBase ? (fleet.base.pilotVariant || 0) : (ps.pilotVariant || 0);
    const unitCost = isBase ? fleet.base.cost : ps.cost;
    const titleStr = isBase
      ? (baseVar ? baseVar.name : tr('ship.base_title', 'MOTHERSHIP'))
      : trFmt('ship.pilot_title', selectedSlot, hull ? hull.name : '');
    const canPickSkin = !isBase && hull && Array.isArray(hull.skins) && hull.skins.length > 1;
    const hasPilotAlt = !!(pilot && pilot.hasAlt);

    teleEl.innerHTML = `
      <div class="tele-left">
        <div class="pilot-portrait-btn sfx-hover" id="btn-pick-pilot" title="${tr('hangar.btn_change_pilot', 'CHANGE PILOT')}">
          ${pilot ? imgHtml(pilotIconUrl(pilot, pilotVar), '', pilot.name) : ''}
        </div>
        <div class="hull-thumb-btn sfx-hover" id="btn-pick-hull" title="${isBase ? tr('hangar.picker_base_variant', 'BASE VARIANT') : tr('hangar.btn_change_hull', 'CHANGE HULL')}">
          ${hull ? imgHtml(assetUrl(`hull/${hullThumbXml}.png`), 'item-img', titleStr) : ''}
          ${imgHtml(assetUrl('frame/fighter.png'), 'frame-overlay')}
        </div>
        <div class="tele-info">
          <div class="tele-title">${titleStr}</div>
          <div class="tele-sub">${pilot ? `${pilot.name} — ${pilot.role}` : ''}</div>
          <div class="tele-bars">
            <span class="tele-stat"><span class="lbl">${labelHead('ship.hp', 'HP')}</span>${hull ? hull.hp : 0}</span>
            <span class="tele-stat"><span class="lbl">${labelHead('ship.shield', 'SHIELD')}</span>${hull ? hull.shield : 0}</span>
            <span class="tele-stat"><span class="lbl">${labelHead('ship.total_cost', 'COST')}</span><span style="color:var(--col-biggun)">${fmtCr(unitCost)} ${cr}</span></span>
          </div>
        </div>
      </div>
      <div class="tele-actions">
        <button class="btn-modern sfx-hover" id="act-pilot">${tr('hangar.btn_change_pilot', 'PILOT')}</button>
        ${hasPilotAlt ? `
          <div class="var-switch tele-var-pill" title="${tr('hangar.squad_variant', 'Variant')}">
            <button class="var-btn sfx-hover ${pilotVar === 0 ? 'active' : ''}" id="act-var-a" type="button">A</button>
            <button class="var-btn sfx-hover ${pilotVar !== 0 ? 'active alt-b' : ''}" id="act-var-b" type="button">B</button>
          </div>` : ''}
        ${isBase
          ? `<button class="btn-modern sfx-hover" id="act-base-var">${tr('hangar.btn_base_variant', 'BASE')}</button>`
          : `<button class="btn-modern sfx-hover" id="act-hull">${tr('hangar.btn_change_hull', 'HULL')}</button>`}
        ${canPickSkin ? `<button class="btn-modern sfx-hover" id="act-skin">${tr('hangar.btn_skin', 'SKIN')}</button>` : ''}
        <button class="btn-modern cyan sfx-hover" id="act-auto">${tr('btn.auto_equip', 'AUTO')}</button>
        <button class="btn-modern sfx-hover" id="act-strip">${tr('btn.strip_modules', 'STRIP')}</button>
        ${!isBase ? `<button class="btn-modern danger sfx-hover" id="act-rem">${tr('hangar.btn_remove', 'REMOVE')}</button>` : ''}
      </div>
    `;

    $('btn-pick-pilot').onclick = $('act-pilot').onclick = () => {
      if (state.localReady) { AudioEngine.playSfx('sfx_error'); return; }
      AudioEngine.playSfx('sfx_click');
      openPilotPicker(isBase);
    };
    if (hasPilotAlt) {
      $('act-var-a').onclick = () => {
        if (state.localReady) { AudioEngine.playSfx('sfx_error'); return; }
        AudioEngine.playSfx('sfx_select');
        post(isBase ? { cmd: 'setBasePilotVariant', val: 0 } : { cmd: 'setPilotVariant', slot: selectedSlot, val: 0 });
      };
      $('act-var-b').onclick = () => {
        if (state.localReady) { AudioEngine.playSfx('sfx_error'); return; }
        AudioEngine.playSfx('sfx_select');
        post(isBase ? { cmd: 'setBasePilotVariant', val: 1 } : { cmd: 'setPilotVariant', slot: selectedSlot, val: 1 });
      };
    }
    if (isBase) {
      $('btn-pick-hull').onclick = $('act-base-var').onclick = () => {
        if (state.localReady) { AudioEngine.playSfx('sfx_error'); return; }
        AudioEngine.playSfx('sfx_click');
        openBaseVariantPicker();
      };
    } else {
      $('btn-pick-hull').onclick = $('act-hull').onclick = () => {
        if (state.localReady) { AudioEngine.playSfx('sfx_error'); return; }
        AudioEngine.playSfx('sfx_click');
        openHullPicker();
      };
      if (canPickSkin) {
        $('act-skin').onclick = () => {
          if (state.localReady) { AudioEngine.playSfx('sfx_error'); return; }
          AudioEngine.playSfx('sfx_click');
          openSkinPicker();
        };
      }
      $('act-rem').onclick = () => {
        if (state.localReady) { AudioEngine.playSfx('sfx_error'); return; }
        AudioEngine.playSfx('sfx_unready');
        post({ cmd: 'setPilotActive', slot: selectedSlot, active: false });
      };
    }
    $('act-auto').onclick = () => {
      if (state.localReady) { AudioEngine.playSfx('sfx_error'); return; }
      AudioEngine.playSfx('sfx_equip');
      post({ cmd: 'autoEquip', slot: selectedSlot });
    };
    $('act-strip').onclick = () => {
      if (state.localReady) { AudioEngine.playSfx('sfx_error'); return; }
      AudioEngine.playSfx('sfx_click');
      post({ cmd: 'stripShip', slot: selectedSlot });
    };

    const slots = (hull && Array.isArray(hull.slots)) ? hull.slots : [];
    const slotHtml = slots.map((sl) => {
      let modCatalog = null;
      let valIdx = 0;
      let catKey = '';

      if (isBase) {
        if (sl.type === 'TurretModule') {
          catKey = 'setBaseTurret';
          modCatalog = catalog.turrets;
          valIdx = fleet.base.turrets[sl.catIdx] || 0;
        } else {
          catKey = 'setBaseSystem';
          modCatalog = catalog.baseSystems;
          valIdx = fleet.base.systems[sl.catIdx] || 0;
        }
      } else {
        if (sl.type === 'BigGun') {
          catKey = 'bigGuns';
          modCatalog = catalog.bigGuns;
          valIdx = ps.bigGuns[sl.catIdx] || 0;
        } else if (sl.type === 'SmallGun') {
          catKey = 'smallGuns';
          modCatalog = catalog.smallGuns;
          valIdx = ps.smallGuns[sl.catIdx] || 0;
        } else if (sl.type === 'RocketModule') {
          catKey = 'rockets';
          modCatalog = catalog.rockets;
          valIdx = ps.rockets[sl.catIdx] || 0;
        } else {
          catKey = 'fighterSystems';
          modCatalog = catalog.fighterSystems;
          valIdx = ps.systems[sl.catIdx] || 0;
        }
      }

      const mod = safeItem(modCatalog, valIdx);
      const isEmpty = !mod || valIdx === 0;
      const frameId = FRAME_ID_MAP[catKey] || 'empty';
      const catColor = CAT_COLORS[catKey] || '#C0F0F0';
      const leftPct = (sl.x / 512) * 100;
      const topPct = (sl.y / 340) * 100;

      let posCls = sl.alignRight ? 'pos-left' : 'pos-right';
      if (isBase && sl.y >= 240 && sl.x > 60 && sl.x < 380) {
        posCls = 'pos-above';
      }

      const modLabel = isEmpty ? tr('hangar.slot_empty', 'Empty') : mod.name;
      const priceSpan = !isEmpty ? `<span class="mod-cr">${fmtCr(mod.cost)}</span>` : '';
      const slotKey = `${selectedSlot}:${catKey}:${sl.catIdx}`;
      const flashCls = (flashSlotKey === slotKey) ? 'flash' : '';

      return `
        <div class="bp-slot sfx-hover ${flashCls}" style="left:${leftPct.toFixed(2)}%;top:${topPct.toFixed(2)}%"
             data-cat="${catKey}" data-ship="${selectedSlot}" data-mslot="${sl.catIdx}" data-cur="${valIdx}"
             title="${modLabel}${!isEmpty ? ` (${fmtCr(mod.cost)} ${cr})` : ''}">
          ${!isEmpty && mod.xmlName
            ? imgHtml(assetUrl(`module/${mod.xmlName}.png`), 'slot-icon', modLabel)
            : `<span class="slot-plus" style="color:${catColor}">+</span>`}
          ${imgHtml(assetUrl(`frame/${frameId}.png`), 'slot-frame')}
          <div class="bp-label ${posCls}" style="color:${catColor};border-color:${catColor}66">
            ${modLabel}${priceSpan}
          </div>
        </div>
      `;
    }).join('');
    flashSlotKey = null;

    stageEl.innerHTML = `
      <div class="blueprint-canvas">
        <div class="bp-radar-sweep"></div>
        ${hull ? imgHtml(assetUrl(`blueprint/${hull.xmlName}.png`), 'blueprint-wireframe', hull.name) : ''}
        ${slotHtml}
      </div>
    `;

    stageEl.querySelectorAll('.bp-slot').forEach((tile) => {
      tile.addEventListener('click', () => {
        if (state.localReady) { AudioEngine.playSfx('sfx_error'); return; }
        AudioEngine.playSfx('sfx_click');
        openModulePicker(
          tile.dataset.cat,
          Number(tile.dataset.ship),
          Number(tile.dataset.mslot),
          Number(tile.dataset.cur)
        );
      });
    });
  }

  // ---------- Shop / Pilot / Hull Modal ----------
  function showModal(title, sub, renderItemsFn) {
    modalCtx = renderItemsFn;
    $('picker-title').textContent = title;
    $('picker-sub').textContent = sub;
    $('picker-search').value = '';
    $('picker-modal').classList.remove('hidden');
    renderModalGrid('');
    $('picker-search').focus();
  }

  function closeModal() {
    $('picker-modal').classList.add('hidden');
    modalCtx = null;
  }

  function renderModalGrid(query) {
    if (!modalCtx) return;
    $('picker-grid').innerHTML = modalCtx(query.trim().toLowerCase());
    $('picker-grid').querySelectorAll('.pick-card').forEach((card) => {
      card.addEventListener('click', () => {
        AudioEngine.playSfx('sfx_equip');
        const idx = Number(card.dataset.idx);
        if (card.dataset.action === 'pilotBase') post({ cmd: 'setBasePilot', val: idx });
        else if (card.dataset.action === 'baseVariant') post({ cmd: 'setBaseVariant', val: idx });
        else if (card.dataset.action === 'pilotFighter') post({ cmd: 'setPilotIdx', slot: selectedSlot, val: idx });
        else if (card.dataset.action === 'hull') post({ cmd: 'setPilotHull', slot: selectedSlot, val: idx });
        else if (card.dataset.action === 'fighterSkin') post({ cmd: 'setPilotSkin', slot: selectedSlot, val: idx });
        else if (card.dataset.action === 'setBaseTurret') {
          flashSlotKey = `0:setBaseTurret:${card.dataset.mslot}`;
          post({ cmd: 'setBaseTurret', slot: Number(card.dataset.mslot), val: idx });
        } else if (card.dataset.action === 'setBaseSystem') {
          flashSlotKey = `0:setBaseSystem:${card.dataset.mslot}`;
          post({ cmd: 'setBaseSystem', slot: Number(card.dataset.mslot), val: idx });
        } else if (card.dataset.action === 'fighterMod') {
          flashSlotKey = `${card.dataset.ship}:${card.dataset.cat}:${card.dataset.mslot}`;
          post({ cmd: 'setFighterModule', slot: Number(card.dataset.ship), cat: card.dataset.cat, mSlot: Number(card.dataset.mslot), val: idx });
        }
        closeModal();
      });
    });
  }

  function openPilotPicker(forBase) {
    const pilots = forBase ? catalog.basePilots : catalog.fighterPilots;
    const curVal = forBase ? state.localFleet.base.pilotIdx : state.localFleet.pilots[selectedSlot - 1].pilotIdx;
    const curVar = forBase ? (state.localFleet.base.pilotVariant || 0) : (state.localFleet.pilots[selectedSlot - 1].pilotVariant || 0);
    const rem = Math.max(0, state.budgetCredits - state.localSpent);
    showModal(
      tr('hangar.picker_pilot', 'SELECT PILOT'),
      `${tr('hangar.budget_label', 'BUDGET')}: ${fmtCr(rem)} ${crUnit()}`,
      (q) => pilots
        .filter((p) => !q || p.name.toLowerCase().includes(q) || p.role.toLowerCase().includes(q))
        .map((p) => `
          <div class="pick-card sfx-hover ${p.idx === curVal ? 'current' : ''}"
               data-action="${forBase ? 'pilotBase' : 'pilotFighter'}" data-idx="${p.idx}">
            <div class="pick-frame-box">${imgHtml(pilotIconUrl(p, curVar), 'portrait-img', p.name)}</div>
            <div class="pick-name">${p.name}</div>
            <div class="pick-meta">${p.role}</div>
            <div class="pick-cost">${fmtCr(p.cost)} ${crUnit()}</div>
          </div>
        `).join('')
    );
  }

  function openBaseVariantPicker() {
    const variants = catalog.baseVariants || [];
    const curVal = state.localFleet.base.hullVariant || 0;
    showModal(
      tr('hangar.picker_base_variant', 'SELECT MOTHERSHIP VARIANT'),
      tr('ship.base_title', 'MOTHERSHIP'),
      (q) => variants
        .filter((v) => !q || v.name.toLowerCase().includes(q))
        .map((v) => `
          <div class="pick-card sfx-hover ${v.idx === curVal ? 'current' : ''}" data-action="baseVariant" data-idx="${v.idx}">
            <div class="pick-frame-box">
              ${imgHtml(assetUrl(`hull/${v.xmlName}.png`), 'item-img', v.name)}
              ${imgHtml(assetUrl('frame/fighter.png'), 'frame-overlay')}
            </div>
            <div class="pick-name">${v.name}</div>
            <div class="pick-meta">HP 2000 • SH 200 • W:4 • S:5</div>
            <div class="pick-cost">0 ${crUnit()}</div>
          </div>
        `).join('')
    );
  }

  function openSkinPicker() {
    const ps = state.localFleet.pilots[selectedSlot - 1];
    const hull = safeItem(catalog.hulls, ps.hullIdx);
    const skins = (hull && Array.isArray(hull.skins)) ? hull.skins : [];
    const curVal = ps.skinIdx || 0;
    showModal(
      tr('hangar.picker_skin', 'SELECT HULL SKIN'),
      hull ? hull.name : '',
      (q) => skins
        .filter((s) => !q || s.name.toLowerCase().includes(q))
        .map((s) => `
          <div class="pick-card sfx-hover ${s.idx === curVal ? 'current' : ''}" data-action="fighterSkin" data-idx="${s.idx}">
            <div class="pick-frame-box">
              ${imgHtml(assetUrl(`hull/${s.xmlName}.png`), 'item-img', s.name)}
              ${imgHtml(assetUrl('frame/fighter.png'), 'frame-overlay')}
            </div>
            <div class="pick-name">${s.name}</div>
            <div class="pick-meta">${hull.name}</div>
            <div class="pick-cost">0 ${crUnit()}</div>
          </div>
        `).join('')
    );
  }

  function openHullPicker() {
    const ps = state.localFleet.pilots[selectedSlot - 1];
    const curVal = ps.hullIdx;
    const curHull = safeItem(catalog.hulls, curVal);
    const curFk = fighterSkinSpec(curHull, ps.skinIdx).factionKey || 'pl';
    const rem = Math.max(0, state.budgetCredits - state.localSpent);
    showModal(
      tr('hangar.picker_hull', 'SELECT HULL'),
      `${tr('hangar.budget_label', 'BUDGET')}: ${fmtCr(rem)} ${crUnit()}`,
      (q) => catalog.hulls
        .filter((h) => !q || h.name.toLowerCase().includes(q))
        .map((h) => {
          const matchSkin = (Array.isArray(h.skins) && h.skins.find((s) => s.factionKey === curFk)) || (h.skins && h.skins[0]);
          const previewXml = matchSkin ? matchSkin.xmlName : h.xmlName;
          return `
            <div class="pick-card sfx-hover ${h.idx === curVal ? 'current' : ''}" data-action="hull" data-idx="${h.idx}">
              <div class="pick-frame-box">
                ${imgHtml(assetUrl(`hull/${previewXml}.png`), 'item-img', h.name)}
                ${imgHtml(assetUrl('frame/fighter.png'), 'frame-overlay')}
              </div>
              <div class="pick-name">${h.name}</div>
              <div class="pick-meta">HP ${h.hp} • SH ${h.shield} • CD:${h.bigGuns} MD:${h.smallGuns} R:${h.rockets} S:${h.systems}</div>
              <div class="pick-cost">${fmtCr(h.cost)} ${crUnit()}</div>
            </div>
          `;
        }).join('')
    );
  }

  function openModulePicker(catKey, shipSlot, mSlot, curVal) {
    const catMap = {
      setBaseTurret: catalog.turrets,
      setBaseSystem: catalog.baseSystems,
      bigGuns: catalog.bigGuns,
      smallGuns: catalog.smallGuns,
      rockets: catalog.rockets,
      fighterSystems: catalog.fighterSystems,
    };
    const items = catMap[catKey] || [];
    const action = (catKey === 'setBaseTurret' || catKey === 'setBaseSystem') ? catKey : 'fighterMod';
    const rem = Math.max(0, state.budgetCredits - state.localSpent);
    const curCost = (safeItem(items, curVal)?.cost) || 0;
    const frameId = FRAME_ID_MAP[catKey] || 'empty';
    const col = CAT_COLORS[catKey] || '#C0F0F0';

    showModal(
      tr('hangar.picker_module', 'MODULE SHOP'),
      `${tr('hangar.budget_label', 'BUDGET')}: ${fmtCr(rem)} ${crUnit()}`,
      (q) => items
        .filter((m) => !q || m.name.toLowerCase().includes(q))
        .map((m) => {
          const isEmpty = m.idx === 0;
          const delta = m.cost - curCost;
          const unaffordable = delta > (state.budgetCredits - state.localSpent);
          return `
            <div class="pick-card sfx-hover ${m.idx === curVal ? 'current' : ''} ${unaffordable ? 'unaffordable' : ''}"
                 data-action="${action}" data-cat="${catKey}" data-ship="${shipSlot}" data-mslot="${mSlot}" data-idx="${m.idx}">
              <div class="pick-frame-box">
                ${!isEmpty ? imgHtml(assetUrl(`module/${m.xmlName}.png`), 'item-img', m.name) : `<span class="slot-plus" style="color:${col}">&#x2205;</span>`}
                ${imgHtml(assetUrl(`frame/${isEmpty ? 'empty' : frameId}.png`), 'frame-overlay')}
              </div>
              <div class="pick-name" style="color:${isEmpty ? '#60C0C0' : col}">${isEmpty ? tr('hangar.picker_empty', '[Empty]') : m.name}</div>
              <div class="pick-cost">${isEmpty ? '0 ' + crUnit() : fmtCr(m.cost) + ' ' + crUnit()}</div>
            </div>
          `;
        }).join('')
    );
  }

  function renderLobbyTab() {
    if (!catalog || !state) return;

    const binPill = $('pill-game-bin');
    binPill.textContent = state.gameExeReady ? tr('lobby.game_ready', 'StarWolves.exe [READY]') : tr('lobby.game_missing', 'StarWolves.exe [MISSING]');
    binPill.title = state.gameExe || tr('lobby.game_path_hint', 'Click to locate StarWolves.exe');
    binPill.classList.toggle('bad', !state.gameExeReady);

    const upd = state.update || {};
    const swPill = $('pill-swmp-ver');
    if (swPill) {
      swPill.textContent = `SW-MP ${state.localSwMp || ''}${upd.latestSwMp ? ` / ${upd.latestSwMp}` : ''}`;
      swPill.className = 'info-pill ' + (state.swMpMismatch ? 'bad' : (upd.swMpUpdateAvail ? 'warn' : 'green'));
    }
    const dxPill = $('pill-dx12-ver');
    if (dxPill) {
      const dxLoc = (state.localDx12 && state.localDx12 !== 'none') ? state.localDx12 : tr('upd.dx12_none', 'Not installed');
      dxPill.textContent = `DX12 ${dxLoc}${upd.latestDx12 ? ` / ${upd.latestDx12}` : ''}`;
      dxPill.className = 'info-pill ' + (state.dx12Mismatch || upd.dx12UpdateAvail ? 'warn' : (state.localDx12 && state.localDx12 !== 'none' ? 'green' : ''));
    }
    const btnCheckUpd = $('btn-check-updates');
    if (btnCheckUpd) {
      btnCheckUpd.disabled = !!(upd.checking || upd.busyTarget);
      btnCheckUpd.textContent = upd.checking ? tr('upd.checking', 'CHECKING...') : tr('upd.btn_check', 'CHECK UPDATES');
    }
    const btnLobbyDx12 = $('btn-install-dx12');
    if (btnLobbyDx12) {
      const canDx12Act = !!state.gameExeReady && !!upd.latestDx12 && !upd.busyTarget
        && (!state.localDx12 || state.localDx12 === 'none' || upd.dx12UpdateAvail);
      btnLobbyDx12.classList.toggle('hidden', !canDx12Act);
      btnLobbyDx12.textContent = (state.localDx12 && state.localDx12 !== 'none')
        ? tr('upd.btn_update_dx12', 'UPDATE DX12')
        : tr('upd.btn_install_dx12', 'INSTALL DX12');
    }

    const postEl = $('post-banner');
    if (state.lastMatchSummary) {
      postEl.textContent = state.lastMatchSummary;
      postEl.classList.remove('hidden');
    } else {
      postEl.classList.add('hidden');
    }

    const logFeed = $('log-feed');
    const wasAtBottom = logFeed.scrollHeight - logFeed.scrollTop - logFeed.clientHeight < 36;
    logFeed.innerHTML = (state.logs || []).map((line) => {
      let cls = 'log-line';
      if (line.includes('[CHAT]')) cls += ' chat';
      else if (line.includes('[HANGAR]') || line.includes('[SHOP]')) cls += ' hangar';
      else if (line.includes('[LAUNCH]') || line.includes('[POST-GAME]')) cls += ' launch';
      else if (line.includes('ERR') || line.includes('Failed') || line.includes('Missing')) cls += ' err';
      const esc = line.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
      return `<div class="${cls}">${esc}</div>`;
    }).join('');
    if (wasAtBottom || logFeed.scrollTop === 0) {
      logFeed.scrollTop = logFeed.scrollHeight;
    }

    const pEl = $('partner-roster');
    if (!state.hasRemoteFleet) {
      pEl.innerHTML = `<div class="partner-empty">${tr('lobby.no_partner_fleet', 'Waiting for partner...')}</div>`;
      return;
    }

    const pf = state.remoteFleet;
    const cr = crUnit();
    const bp = safeItem(catalog.basePilots, pf.base.pilotIdx);
    const pBaseVar = baseVariantSpec(pf);
    let html = `
      <div class="unit-card">
        <div class="grp-bar grp-0"></div>
        <div class="fr82-mini">
          ${imgHtml(assetUrl(`hull/${pBaseVar.xmlName}.png`), 'item-img')}
          ${imgHtml(assetUrl('frame/fighter.png'), 'frame-overlay')}
        </div>
        <div class="pilot-mini">${bp ? imgHtml(pilotIconUrl(bp, pf.base.pilotVariant)) : ''}</div>
        <div class="unit-meta">
          <div class="unit-name">${trFmt('roster.base_tag', pBaseVar.name)}</div>
          <div class="unit-sub">${bp ? trFmt('roster.cmd_prefix', bp.name) : ''}</div>
        </div>
        <div class="unit-cost">${fmtCr(pf.base.cost)} ${cr}</div>
      </div>
    `;
    pf.pilots.forEach((ps, i) => {
      if (!ps.active) return;
      const h = safeItem(catalog.hulls, ps.hullIdx);
      const sk = fighterSkinSpec(h, ps.skinIdx);
      const p = safeItem(catalog.fighterPilots, ps.pilotIdx);
      html += `
        <div class="unit-card">
          <div class="grp-bar grp-${i + 1}"></div>
          <div class="fr82-mini">
            ${h ? imgHtml(assetUrl(`hull/${sk.xmlName}.png`), 'item-img') : ''}
            ${imgHtml(assetUrl('frame/fighter.png'), 'frame-overlay')}
          </div>
          <div class="pilot-mini">${p ? imgHtml(pilotIconUrl(p, ps.pilotVariant)) : ''}</div>
          <div class="unit-meta">
            <div class="unit-name">[P${i + 1}] ${h ? h.name : ''}</div>
            <div class="unit-sub">${p ? p.name : ''}</div>
          </div>
          <div class="unit-cost">${fmtCr(ps.cost)} ${cr}</div>
        </div>
      `;
    });
    pEl.innerHTML = html;
  }

  function renderLaunchDeck() {
    if (!catalog || !state) return;
    const cr = crUnit();
    const localOver = state.localSpent > state.budgetCredits;

    const youCard = $('card-you');
    const youDot = $('you-dot');
    youCard.className = 'player-card';
    youDot.className = 'status-dot';
    let youStatus = tr('status.configuring', 'CONFIGURING');
    if (localOver) {
      youStatus = tr('status.over_budget', 'OVER BUDGET');
      youCard.classList.add('over');
      youDot.classList.add('bad');
    } else if (state.localReady) {
      youStatus = tr('status.ready', 'READY');
      youCard.classList.add('ready');
      youDot.classList.add('ready');
    } else {
      youDot.classList.add('wait');
    }
    $('you-title').textContent = `${tr('card.you', 'YOU')} — ${youStatus}`;
    $('you-summary').textContent = `${trFmt('hangar.units_short', state.localUnits || 1)}  •  ${fmtCr(state.localSpent)} ${cr}`;

    const pCard = $('card-partner');
    const pDot = $('partner-dot');
    pCard.className = 'player-card right';
    pDot.className = 'status-dot';
    const pLabel = state.remoteName || tr('card.partner', 'PARTNER');
    const verTag = (state.remoteSwMp || state.remoteDx12)
      ? `  •  SW:${state.remoteSwMp || '?'} DX12:${state.remoteDx12 || '?'}`
      : '';
    if (!state.isConnected) {
      $('partner-title').textContent = `${tr('card.partner', 'PARTNER')} — ${tr('status.offline', 'OFFLINE')}`;
      $('partner-summary').textContent = tr('card.waiting_partner', 'Waiting...');
    } else if (state.remoteReady) {
      pCard.classList.add('ready');
      pDot.classList.add('ready');
      $('partner-title').textContent = `${pLabel} — ${tr('status.ready', 'READY')}`;
      $('partner-summary').textContent = `${trFmt('hangar.units_short', state.remoteUnits || 1)}  •  ${fmtCr(state.remoteSpent)} ${cr}${verTag}`;
    } else {
      pDot.classList.add('wait');
      $('partner-title').textContent = `${pLabel} — ${tr('status.configuring', 'CONFIGURING')}`;
      $('partner-summary').textContent = state.hasRemoteFleet
        ? `${trFmt('hangar.units_short', state.remoteUnits || 1)}  •  ${fmtCr(state.remoteSpent)} ${cr}${verTag}`
        : `${tr('card.waiting_partner', 'Waiting...')}${verTag}`;
    }

    const rBtn = $('btn-ready');
    const lBtn = $('btn-launch');
    if (state.launchPhase > 0) {
      rBtn.disabled = true;
      rBtn.className = 'btn-chamfer ready-btn is-ready sfx-hover';
      rBtn.textContent = tr('status.ready', 'READY');
      lBtn.disabled = true;
      lBtn.textContent = tr('btn.launching', 'LAUNCHING...');
      return;
    }

    if (!state.isConnected) {
      rBtn.disabled = true;
      rBtn.className = 'btn-chamfer ready-btn sfx-hover';
      rBtn.textContent = tr('btn.connect_first', 'CONNECT FIRST');
    } else if (state.swMpMismatch) {
      rBtn.disabled = true;
      rBtn.className = 'btn-chamfer ready-btn sfx-hover';
      rBtn.textContent = tr('btn.swmp_mismatch', 'SW-MP MISMATCH');
    } else if (localOver && !state.localReady) {
      rBtn.disabled = true;
      rBtn.className = 'btn-chamfer ready-btn sfx-hover';
      rBtn.textContent = tr('btn.over_budget', 'OVER BUDGET');
    } else if (state.localReady) {
      rBtn.disabled = false;
      rBtn.className = 'btn-chamfer ready-btn is-ready sfx-hover';
      rBtn.textContent = tr('btn.ready_edit', 'READY (EDIT)');
    } else {
      rBtn.disabled = false;
      rBtn.className = 'btn-chamfer ready-btn sfx-hover';
      rBtn.textContent = tr('btn.mark_ready', 'MARK READY');
    }

    const bothReady = state.isConnected && !state.swMpMismatch && state.localReady && state.remoteReady && state.hasRemoteFleet
      && !localOver && (state.remoteSpent <= state.budgetCredits) && state.gameExeReady;

    if (!state.isConnected) {
      lBtn.disabled = true;
      lBtn.textContent = tr('btn.waiting_partner', 'WAITING FOR PARTNER');
    } else if (state.swMpMismatch) {
      lBtn.disabled = true;
      lBtn.textContent = tr('btn.swmp_mismatch', 'SW-MP MISMATCH');
    } else if (!bothReady) {
      lBtn.disabled = true;
      lBtn.textContent = state.gameExeReady ? tr('btn.need_both_ready', 'NEED BOTH READY') : tr('lobby.game_missing', 'EXE MISSING');
    } else if (state.isHost) {
      lBtn.disabled = false;
      lBtn.textContent = tr('btn.launch_mission', 'LAUNCH MISSION');
    } else {
      lBtn.disabled = true;
      lBtn.textContent = tr('btn.both_ready_host', 'BOTH READY (HOST LAUNCHES)');
    }
  }

  function renderUpdateBar() {
    if (!catalog || !state) return;
    const bar = $('update-bar');
    const msgEl = $('update-msg');
    const progWrap = $('update-prog-wrap');
    const progFill = $('update-prog-fill');
    const btnSw = $('btn-upd-swmp');
    const btnDx = $('btn-upd-dx12');
    const u = state.update || {};

    const showSwBtn = !!u.swMpUpdateAvail && !u.busyTarget && !state.launchPhase;
    const showDxBtn = !!state.gameExeReady && !!u.latestDx12 && !u.busyTarget && !state.launchPhase
      && (!!u.dx12UpdateAvail || (!!state.dx12Mismatch && (!state.localDx12 || state.localDx12 === 'none')));

    btnSw.classList.toggle('hidden', !showSwBtn);
    btnDx.classList.toggle('hidden', !showDxBtn);
    btnSw.textContent = trFmt('upd.btn_update_swmp_ver', u.latestSwMp || '');
    btnDx.textContent = (!state.localDx12 || state.localDx12 === 'none')
      ? trFmt('upd.btn_install_dx12_ver', u.latestDx12 || '')
      : trFmt('upd.btn_update_dx12_ver', u.latestDx12 || '');

    progWrap.classList.toggle('hidden', !u.busyTarget);
    progFill.style.width = `${Math.max(0, Math.min(100, u.progressPct || 0))}%`;

    const msgs = [];
    if (u.busyTarget) {
      msgs.push(`${u.statusText || 'Updating...'} (${u.progressPct || 0}%)`);
    } else {
      if (state.swMpMismatch) {
        msgs.push(trFmt('upd.swmp_mismatch_msg', state.localSwMp || '?', state.remoteSwMp || '?'));
      }
      if (u.swMpUpdateAvail) {
        msgs.push(trFmt('upd.swmp_avail_msg', state.localSwMp || '', u.latestSwMp || ''));
      }
      if (state.dx12Mismatch) {
        msgs.push(trFmt('upd.dx12_mismatch_msg', state.localDx12 || 'none', state.remoteDx12 || 'none'));
      }
      if (u.dx12UpdateAvail) {
        msgs.push(trFmt('upd.dx12_avail_msg', state.localDx12 || '', u.latestDx12 || ''));
      }
      if (u.errorText) {
        msgs.push(u.errorText);
      }
    }

    const visible = msgs.length > 0 || showSwBtn || showDxBtn;
    bar.classList.toggle('hidden', !visible);
    bar.classList.toggle('mismatch', !!state.swMpMismatch);
    bar.classList.toggle('warn', !state.swMpMismatch && (!!state.dx12Mismatch || !!u.errorText));
    msgEl.textContent = msgs.join('   |   ');
  }

  function handleStateAudioTransitions() {
    if (!state) return;
    AudioEngine.initFromState(!!state.defaultMuteMusic);
    AudioEngine.setInGamePaused(state.launchPhase >= 2);
    updateAudioButtons();

    if (prevNetState !== state.netState) {
      if (state.netState === 1 || state.netState === 2) {
        waitStartedAtMs = Date.now();
      }
      prevNetState = state.netState;
    }

    if (!prevConnected && state.isConnected) {
      AudioEngine.playSfx('sfx_connect', 0.52);
    }
    prevConnected = !!state.isConnected;

    if (prevLaunchPhase === 0 && state.launchPhase >= 1) {
      AudioEngine.playSfx('sfx_launch', 0.55);
    }
    prevLaunchPhase = state.launchPhase;

    const logs = state.logs || [];
    const tail = logs.length > 0 ? logs[logs.length - 1] : '';
    if (prevLogTail && tail !== prevLogTail && tail.includes('[CHAT]')) {
      AudioEngine.playSfx('sfx_chat', 0.42);
    }
    prevLogTail = tail;
  }

  function renderAll() {
    handleStateAudioTransitions();
    renderHeaderAndStrip();
    renderUpdateBar();
    renderRosterList();
    renderHangarBlueprint();
    renderLobbyTab();
    renderLaunchDeck();
    renderLobbyGate();
  }

  function bindUiEvents() {
    // Global delegated LoL-style hover SFX
    document.addEventListener('pointerover', (e) => {
      const el = e.target.closest('.sfx-hover');
      if (el && !el.disabled && el !== e.relatedTarget?.closest?.('.sfx-hover')) {
        AudioEngine.playSfx('sfx_hover');
      }
    });

    // Live 1s timer update for the waiting radar gate
    setInterval(() => {
      if (state && (state.netState === 1 || state.netState === 2) && state.launchPhase === 0) {
        const tm = $('gate-timer');
        if (tm && waitStartedAtMs) {
          const sec = Math.max(0, Math.floor((Date.now() - waitStartedAtMs) / 1000));
          tm.textContent = `${String(Math.floor(sec / 60)).padStart(2, '0')}:${String(sec % 60).padStart(2, '0')}`;
        }
      }
    }, 500);

    $('drag-header').addEventListener('mousedown', (e) => {
      if (e.button === 0 && !e.target.closest('.no-drag')) {
        post({ cmd: 'windowDrag' });
      }
    });
    $('btn-win-min').onclick = () => { AudioEngine.playSfx('sfx_click'); post({ cmd: 'windowMinimize' }); };
    $('btn-win-close').onclick = () => { AudioEngine.playSfx('sfx_click'); post({ cmd: 'windowClose' }); };

    document.querySelectorAll('.nav-tab').forEach((tab) => {
      tab.addEventListener('click', () => {
        AudioEngine.playSfx('sfx_select');
        activeTab = tab.dataset.tab;
        document.querySelectorAll('.nav-tab').forEach((t) => t.classList.toggle('active', t === tab));
        $('view-hangar').classList.toggle('active', activeTab === 'hangar');
        $('view-lobby').classList.toggle('active', activeTab === 'lobby');
        $('sw-backdrop').classList.toggle('lobby-mode', activeTab === 'lobby');
      });
    });

    $('inp-name').onchange = persistProfileInputs;
    $('inp-name').onblur = persistProfileInputs;
    $('inp-ip').onchange = persistProfileInputs;
    $('inp-ip').onblur = persistProfileInputs;
    $('inp-port').onchange = persistProfileInputs;
    $('inp-port').onblur = persistProfileInputs;

    $('btn-host').onclick = () => {
      AudioEngine.playSfx('sfx_click');
      post({ cmd: 'host', name: $('inp-name').value.trim(), port: parseInt($('inp-port').value, 10) || 27015 });
    };
    $('btn-join').onclick = () => {
      AudioEngine.playSfx('sfx_click');
      post({ cmd: 'join', name: $('inp-name').value.trim(), ip: $('inp-ip').value.trim(), port: parseInt($('inp-port').value, 10) || 27015 });
    };
    $('btn-disc').onclick = () => {
      AudioEngine.playSfx('sfx_click');
      post({ cmd: 'disconnect' });
    };

    $('btn-music').onclick = () => AudioEngine.toggleMusic();
    $('btn-sfx').onclick = () => AudioEngine.toggleSfx();

    $('btn-lang').onclick = () => {
      AudioEngine.playSfx('sfx_click');
      if (!catalog || !Array.isArray(catalog.langs) || catalog.langs.length < 2) return;
      const curIdx = catalog.langs.findIndex((l) => l.code === catalog.activeLang);
      const next = catalog.langs[(curIdx + 1) % catalog.langs.length];
      post({ cmd: 'setLang', code: next.code });
    };

    const triggerBrowseGame = () => {
      AudioEngine.playSfx('sfx_click');
      post({ cmd: 'browseGame' });
    };
    $('btn-browse-game').onclick = triggerBrowseGame;
    $('btn-locate-game').onclick = triggerBrowseGame;
    $('pill-game-bin').onclick = triggerBrowseGame;
    $('btn-upd-swmp').onclick = () => { AudioEngine.playSfx('sfx_click'); post({ cmd: 'updateSwMp' }); };
    $('btn-upd-dx12').onclick = () => { AudioEngine.playSfx('sfx_click'); post({ cmd: 'updateDx12' }); };
    $('btn-install-dx12').onclick = () => { AudioEngine.playSfx('sfx_click'); post({ cmd: 'updateDx12' }); };
    $('btn-check-updates').onclick = () => { AudioEngine.playSfx('sfx_click'); post({ cmd: 'checkUpdates' }); };

    $('sel-mode').onchange = (e) => {
      AudioEngine.playSfx('sfx_select');
      post({ cmd: 'setMode', mode: parseInt(e.target.value, 10) || 0 });
    };
    $('sel-budget').onchange = (e) => {
      AudioEngine.playSfx('sfx_select');
      post({ cmd: 'setBudget', budget: parseInt(e.target.value, 10) || 200000 });
    };
    $('btn-starter').onclick = () => {
      if (state && state.localReady) { AudioEngine.playSfx('sfx_error'); return; }
      AudioEngine.playSfx('sfx_equip');
      post({ cmd: 'applyStarter' });
    };
    $('btn-clear-pilots').onclick = () => {
      if (state && state.localReady) { AudioEngine.playSfx('sfx_error'); return; }
      AudioEngine.playSfx('sfx_click');
      post({ cmd: 'clearPilots' });
    };
    $('sel-squad-skin').onchange = (e) => {
      if (state && state.localReady) { AudioEngine.playSfx('sfx_error'); return; }
      AudioEngine.playSfx('sfx_equip');
      post({ cmd: 'setSquadSkin', faction: e.target.value });
    };
    $('btn-squad-var-a').onclick = () => {
      if (state && state.localReady) { AudioEngine.playSfx('sfx_error'); return; }
      AudioEngine.playSfx('sfx_select');
      post({ cmd: 'setSquadPilotVariant', val: 0 });
    };
    $('btn-squad-var-b').onclick = () => {
      if (state && state.localReady) { AudioEngine.playSfx('sfx_error'); return; }
      AudioEngine.playSfx('sfx_select');
      post({ cmd: 'setSquadPilotVariant', val: 1 });
    };

    $('btn-ready').onclick = () => {
      if (!state || !state.isConnected) { AudioEngine.playSfx('sfx_error'); return; }
      if (!state.localReady && state.localSpent > state.budgetCredits) {
        AudioEngine.playSfx('sfx_error');
        return;
      }
      AudioEngine.playSfx(state.localReady ? 'sfx_unready' : 'sfx_ready', 0.5);
      post({ cmd: 'toggleReady' });
    };
    $('btn-launch').onclick = () => {
      AudioEngine.playSfx('sfx_launch', 0.55);
      post({ cmd: 'launchMission' });
    };

    const sendChat = () => {
      const inp = $('inp-chat');
      const txt = inp.value.trim();
      if (!txt) return;
      inp.value = '';
      AudioEngine.playSfx('sfx_click');
      post({ cmd: 'sendChat', text: txt });
    };
    $('btn-send-chat').onclick = sendChat;
    $('inp-chat').addEventListener('keydown', (e) => {
      if (e.key === 'Enter') sendChat();
    });

    $('picker-close').onclick = () => { AudioEngine.playSfx('sfx_click'); closeModal(); };
    $('picker-modal').addEventListener('click', (e) => {
      if (e.target === $('picker-modal')) closeModal();
    });
    $('picker-search').addEventListener('input', (e) => renderModalGrid(e.target.value));
    window.addEventListener('keydown', (e) => {
      if (e.key === 'Escape') closeModal();
    });
  }

  function applyIncomingState(msg) {
    if (!msg || typeof msg !== 'object') return;
    if (msg.rev) lastPolledRev = msg.rev;
    if (msg.catalogRev && lastCatalogRev && msg.catalogRev !== lastCatalogRev) {
      assetVer++;
      if (!isWebView2) {
        fetchCatalogHttp();
      }
    }
    if (msg.catalogRev) lastCatalogRev = msg.catalogRev;
    state = msg;
    if (catalog) renderAll();
  }

  async function fetchCatalogHttp() {
    try {
      const resp = await fetch(`/api/catalog?v=${Date.now()}`);
      if (!resp.ok) return;
      const msg = await resp.json();
      if (msg && msg.type === 'catalog') {
        catalog = msg;
        applyStaticLabels();
        if (state) renderAll();
      }
    } catch (_) {}
  }

  async function pollStateHttp() {
    if (statePollInFlight) return;
    statePollInFlight = true;
    try {
      const resp = await fetch(`/api/state?rev=${lastPolledRev}&catRev=${lastCatalogRev}`);
      if (resp.status === 200) {
        const msg = await resp.json();
        applyIncomingState(msg);
      }
    } catch (_) {}
    statePollInFlight = false;
  }

  if (isWebView2) {
    document.body.classList.add('webview2-mode');
    window.chrome.webview.addEventListener('message', (ev) => {
      const msg = ev.data;
      if (!msg || typeof msg !== 'object') return;
      if (msg.type === 'catalog') {
        if (catalog) assetVer++;
        catalog = msg;
        applyStaticLabels();
        if (state) renderAll();
      } else if (msg.type === 'state') {
        applyIncomingState(msg);
      }
    });
  } else {
    document.body.classList.add('browser-mode');
  }

  startFxCanvas();
  bindUiEvents();
  if (isWebView2) {
    post({ cmd: 'ready' });
  } else {
    fetchCatalogHttp().then(() => pollStateHttp());
    setInterval(pollStateHttp, 150);
  }
})();
