/* 时光映射 WebUI —— 无框架、无外部依赖 */
(() => {
'use strict';

const $ = (s, root = document) => root.querySelector(s);
const $$ = (s, root = document) => Array.from(root.querySelectorAll(s));
const esc = (s) => String(s == null ? '' : s).replace(/[&<>"']/g, c => ({
  '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;'
}[c]));

const state = {
  tab: 'dashboard',
  config: null,
  profile: null,
  profiles: [],
  status: null,
  originalName: '',
  selected: null,
  dirty: false,
  canvasMode: 'select',
  drag: null,
  capture: null,
  saving: false,
  pendingAdd: null,
  canvas: { w: 1920, h: 1080, bg: null, img: null, profile: null },
};

const CODE_TO_KEY = {
  KeyA:'A',KeyB:'B',KeyC:'C',KeyD:'D',KeyE:'E',KeyF:'F',KeyG:'G',KeyH:'H',KeyI:'I',KeyJ:'J',
  KeyK:'K',KeyL:'L',KeyM:'M',KeyN:'N',KeyO:'O',KeyP:'P',KeyQ:'Q',KeyR:'R',KeyS:'S',KeyT:'T',
  KeyU:'U',KeyV:'V',KeyW:'W',KeyX:'X',KeyY:'Y',KeyZ:'Z',
  Digit1:'1',Digit2:'2',Digit3:'3',Digit4:'4',Digit5:'5',Digit6:'6',Digit7:'7',Digit8:'8',Digit9:'9',Digit0:'0',
  Enter:'ENTER',Escape:'ESC',Backspace:'BACKSPACE',Tab:'TAB',Space:'SPACE',
  Minus:'MINUS',Equal:'EQUAL',BracketLeft:'LBRACKET',BracketRight:'RBRACKET',Backslash:'BACKSLASH',
  Semicolon:'SEMICOLON',Quote:'QUOTE',Backquote:'GRAVE',Comma:'COMMA',Period:'PERIOD',Slash:'SLASH',
  CapsLock:'CAPSLOCK',
  F1:'F1',F2:'F2',F3:'F3',F4:'F4',F5:'F5',F6:'F6',F7:'F7',F8:'F8',F9:'F9',F10:'F10',F11:'F11',F12:'F12',
  ShiftLeft:'LSHIFT',ShiftRight:'RSHIFT',ControlLeft:'LCTRL',ControlRight:'RCTRL',
  AltLeft:'LALT',AltRight:'RALT',MetaLeft:'LGUI',MetaRight:'RGUI',
  ArrowUp:'UP',ArrowDown:'DOWN',ArrowLeft:'LEFT',ArrowRight:'RIGHT',
  Insert:'INSERT',Delete:'DELETE',Home:'HOME',End:'END',PageUp:'PAGEUP',PageDown:'PAGEDOWN',
  NumLock:'NUMLOCK',NumpadDivide:'NUMPAD_SLASH',NumpadMultiply:'NUMPAD_ASTERISK',
  NumpadSubtract:'NUMPAD_MINUS',NumpadAdd:'NUMPAD_PLUS',NumpadEnter:'NUMPAD_ENTER',
  Numpad1:'NUMPAD1',Numpad2:'NUMPAD2',Numpad3:'NUMPAD3',Numpad4:'NUMPAD4',Numpad5:'NUMPAD5',
  Numpad6:'NUMPAD6',Numpad7:'NUMPAD7',Numpad8:'NUMPAD8',Numpad9:'NUMPAD9',Numpad0:'NUMPAD0',
  NumpadDecimal:'NUMPAD_PERIOD',
};
const MOUSE_TO_KEY = ['LMB','MMB','RMB','MB4','MB5'];
const KEY_LABELS = {
  LSHIFT:'左Shift', RSHIFT:'右Shift', LCTRL:'左Ctrl', RCTRL:'右Ctrl',
  LALT:'左Alt', RALT:'右Alt', SPACE:'空格', ENTER:'回车', ESC:'Esc',
  BACKSPACE:'退格', TAB:'Tab', CAPSLOCK:'Caps', LMB:'左键', RMB:'右键',
  MMB:'中键', MB4:'侧键1', MB5:'侧键2', GRAVE:'`', MINUS:'-', EQUAL:'=',
  LBRACKET:'[', RBRACKET:']', BACKSLASH:'\\', SEMICOLON:';', QUOTE:"'",
  COMMA:',', PERIOD:'.', SLASH:'/', UP:'↑', DOWN:'↓', LEFT:'←', RIGHT:'→',
};
const displayKey = (k) => KEY_LABELS[k] || k || '-';
const PORT_ROTATION = { bottom:0, right:270, top:180, left:90 };
const rotationToPort = (r) => Object.keys(PORT_ROTATION).find(k => PORT_ROTATION[k] === Number(r)) || 'bottom';

function defaultProfile() {
  return {
    schema: 1, name: 'FPS 默认', rotation: 0, screenW: 0, screenH: 0,
    wheel: {
      enabled: true, center: { x: 0.18, y: 0.72 }, radius: 0.075, sprintRadius: 0.145,
      up: 'W', down: 'S', left: 'A', right: 'D', sprint: 'LSHIFT', sprintMode: 'hold',
    },
    view: {
      enabled: true, center: { x: 0.74, y: 0.44 }, w: 0.34, h: 0.46,
      sensX: 1, sensY: 1, releaseMs: 0, activate: 'always', activateKey: 'RMB',
    },
    keys: [
      { key:'B', x:0.55, y:0.82, radius:0.040, mode:'tap', holdMs:45, repeatMs:0, priority:24 },
      { key:'C', x:0.64, y:0.88, radius:0.040, mode:'tap', holdMs:45, repeatMs:0, priority:23 },
      { key:'E', x:0.79, y:0.27, radius:0.036, mode:'tap', holdMs:45, repeatMs:0, priority:22 },
      { key:'Q', x:0.86, y:0.27, radius:0.036, mode:'tap', holdMs:45, repeatMs:0, priority:21 },
      { key:'R', x:0.91, y:0.69, radius:0.038, mode:'tap', holdMs:45, repeatMs:0, priority:15 },
      { key:'SPACE', x:0.82, y:0.90, radius:0.045, mode:'hold', holdMs:45, repeatMs:0, priority:35 },
      { key:'LMB', x:0.91, y:0.80, radius:0.052, mode:'hold', holdMs:45, repeatMs:0, priority:80 },
      { key:'RMB', x:0.94, y:0.39, radius:0.045, mode:'hold', holdMs:45, repeatMs:0, priority:25 },
    ],
    rapid: { enabled:false, toggle:'V', intervalMs:90, pressMs:35 },
    recoil: { enabled:false, hold:'RMB', strength:0.08 },
  };
}
function defaultConfig() {
  return {
    target:'android', pollingHz:500, pointerToggleKey:'F8', activeProfile:'FPS 默认',
    iosTouch:true, iosMaxContacts:5, iosSensitivity:1,
    wifi:{ ssid:'TimeMapping', channel:6 },
  };
}

/* ---------------- API ---------------- */
async function api(path, opts = {}) {
  const init = Object.assign({ cache:'no-store' }, opts);
  init.headers = Object.assign({}, opts.headers || {});
  if (init.body && !init.headers['Content-Type']) init.headers['Content-Type'] = 'application/json';
  const res = await fetch(path, init);
  if (!res.ok) {
    let msg = res.status + ' ' + res.statusText;
    try {
      const j = await res.json();
      if (j && j.error) msg = j.error;
    } catch (_) {}
    throw new Error(msg);
  }
  const ct = res.headers.get('content-type') || '';
  return ct.includes('application/json') ? res.json() : res.text();
}

function toast(msg, isErr = false) {
  const el = $('#toast');
  el.textContent = msg;
  el.className = 'toast show' + (isErr ? ' err' : '');
  clearTimeout(el._t);
  el._t = setTimeout(() => { el.className = 'toast'; }, 2200);
}

function markDirty() {
  state.dirty = true;
  $('#dirtyBadge').classList.remove('hidden');
}

/* ---------------- 载入 ---------------- */
async function loadAll() {
  try {
    const [cfg, plist, status] = await Promise.all([
      api('/api/config'), api('/api/profiles'), api('/api/status'),
    ]);
    state.config = cfg;
    state.profiles = plist.profiles || [];
    state.status = status;
    let name = cfg.activeProfile || plist.active || state.profiles[0] || 'FPS 默认';
    let profile;
    try {
      profile = await api('/api/profile', { method:'POST', body: JSON.stringify({ action:'get', name }) });
    } catch (_) {
      name = state.profiles[0] || 'FPS 默认';
      try { profile = await api('/api/profile', { method:'POST', body: JSON.stringify({ action:'get', name }) }); }
      catch (_) { profile = defaultProfile(); }
    }
    state.profile = normalizeProfile(profile);
    state.originalName = name;
    state.config.activeProfile = name;
    state.dirty = false;
    $('#dirtyBadge').classList.add('hidden');
    renderAll();
    updateTopStatus();
  } catch (err) {
    toast('无法连接设备：' + err.message, true);
    if (!state.profile) state.profile = defaultProfile();
    if (!state.config) state.config = defaultConfig();
    renderAll();
  }
}

function normalizeProfile(p) {
  const d = defaultProfile();
  p = p || {};
  p.schema = 1;
  p.name = p.name || d.name;
  p.rotation = Number(p.rotation) || 0;
  p.screenW = Number(p.screenW) || 0;
  p.screenH = Number(p.screenH) || 0;
  p.wheel = Object.assign({}, d.wheel, p.wheel || {});
  p.wheel.center = Object.assign({}, d.wheel.center, (p.wheel && p.wheel.center) || {});
  p.view = Object.assign({}, d.view, p.view || {});
  p.view.center = Object.assign({}, d.view.center, (p.view && p.view.center) || {});
  p.keys = Array.isArray(p.keys) ? p.keys.map(k => Object.assign({
    key:'G', x:0.5, y:0.5, radius:0.04, mode:'tap', holdMs:45, repeatMs:0, priority:30,
  }, k)) : d.keys;
  p.rapid = Object.assign({}, d.rapid, p.rapid || {});
  p.recoil = Object.assign({}, d.recoil, p.recoil || {});
  return p;
}

function renderAll() {
  updateTopStatus();
  fillMappingForm();
  renderDashboard();
  renderProfiles();
  fillSettings();
  updateTargetUI();
  drawEditor();
  drawMini();
}

/* ---------------- 导航 ---------------- */
function switchTab(name) {
  state.tab = name;
  $$('.tab-page').forEach(el => el.classList.add('hidden'));
  const page = $('#tab-' + name);
  if (page) page.classList.remove('hidden');
  $$('.bottom-nav button').forEach(b => b.classList.toggle('active', b.dataset.tab === name));
  if (history.replaceState) history.replaceState(null, '', '#' + name);
  if (name === 'dashboard') renderDashboard();
  if (name === 'mapping') { fillMappingForm(); drawEditor(); }
  if (name === 'profiles') renderProfiles();
  if (name === 'settings') fillSettings();
  window.scrollTo({ top: 0, behavior: 'smooth' });
}

/* ---------------- 状态 ---------------- */
function updateTopStatus() {
  const s = state.status;
  const link = s && s.link;
  const usb = s && s.usb;
  const lp = $('#linkPill');
  lp.className = 'pill ' + (link && link.online ? 'ok' : 'err');
  lp.innerHTML = '<i class="dot"></i><span>' + (link && link.online ? '输入板在线' : '输入板离线') + '</span>';
  const up = $('#usbPill');
  up.className = 'pill ' + (usb && usb.mounted ? 'ok' : 'pill-muted');
  up.innerHTML = '<i class="dot"></i><span>' + (usb && usb.mounted ? '手机已连接' : '手机未连接') + '</span>';
}

function fmtBytes(n) {
  n = Number(n) || 0;
  if (n < 1024) return n + ' B';
  if (n < 1048576) return (n / 1024).toFixed(1) + ' KB';
  return (n / 1048576).toFixed(2) + ' MB';
}
function fmtUptime(s) {
  s = Number(s) || 0;
  const d = Math.floor(s / 86400), h = Math.floor(s % 86400 / 3600), m = Math.floor(s % 3600 / 60);
  if (d) return d + '天' + h + '时';
  if (h) return h + '时' + m + '分';
  if (m) return m + '分';
  return Math.floor(s % 60) + '秒';
}

async function refreshStatus() {
  try {
    const s = await api('/api/status');
    state.status = s;
    updateTopStatus();
    if (state.tab === 'dashboard') renderDashboard();
    if (state.tab === 'settings') fillDeviceInfo();
  } catch (_) {
    $('#linkPill').className = 'pill err';
    $('#usbPill').className = 'pill err';
  }
}

function renderDashboard() {
  const s = state.status || {};
  const link = s.link || {};
  const usb = s.usb || {};
  const eng = s.engine || {};
  const wifi = s.wifi || {};
  const cfg = state.config || defaultConfig();

  $('#heroProfile').textContent = cfg.activeProfile || (state.profile && state.profile.name) || '-';
  $('#heroPoll').textContent = (s.pollingHz || cfg.pollingHz || 500) + ' Hz';
  const paused = !!eng.paused;
  $('#heroPause').textContent = paused ? '已暂停' : '映射中';
  $('#heroPause').className = 'pill ' + (paused ? 'warn' : 'ok');
  $('#pauseBtn').textContent = paused ? '继续映射' : '暂停映射';
  const pointerSupported = !!eng.pointerSupported;
  $('#pointerModeLabel').textContent = eng.pointerMode ? '指针' : '视角';
  $('#dashPointerBtn').disabled = !pointerSupported;
  $('#dashPointerBtn').title = pointerSupported ? (displayKey(cfg.pointerToggleKey || 'F8') + ' 切换指针/视角') : '当前目标不支持；iOS 请切换原生光标模式';

  $('#statLink').textContent = link.online ? '在线' : '离线';
  $('#statLink').style.color = link.online ? 'var(--ok)' : 'var(--danger)';
  $('#statLinkSub').textContent = 'RX ' + (link.rxFrames || 0) + ' · CRC ' + (link.crcErrors || 0);
  $('#statUsb').textContent = usb.mounted ? '已连接' : '未连接';
  $('#statUsb').style.color = usb.mounted ? 'var(--ok)' : 'var(--warn)';
  $('#statUsbSub').textContent = '触摸 ' + (usb.touchReports || 0) + ' · 键盘 ' + (usb.keyboardReports || 0);
  $('#statTouch').textContent = (eng.touchCount != null ? eng.touchCount : usb.touchCount || 0) + ' / 10';
  $('#statTicks').textContent = Number(eng.ticks || 0).toLocaleString();
  $('#statRate').textContent = (s.pollingHz || cfg.pollingHz || 500) + ' Hz';
  $('#statHeap').textContent = fmtBytes(s.freeHeap);
  $('#statUptime').textContent = fmtUptime(s.uptimeS);
  $('#statIp').textContent = wifi.ip || s.ip || '-';
  $('#previewHint').textContent = (cfg.target === 'ios'
    ? 'iOS 混合（触摸+鼠标）'
    : 'Android 触摸') + ' · ' + (state.profile ? state.profile.keys.length : 0) + ' 个按键';

  updateTargetUI();
  drawMini();
}

function updateTargetUI() {
  const target = (state.config && state.config.target) || 'android';
  $$('#targetToggle button').forEach(b => b.classList.toggle('active', b.dataset.target === target));
  if ($('#cTarget')) $('#cTarget').value = target;
}

async function setTarget(target) {
  if (!state.config) return;
  state.config.target = target;
  updateTargetUI();
  try {
    const payload = configPayload({ includeWifi: true, includePassword: false });
    const r = await api('/api/config', { method:'PUT', body: JSON.stringify(payload) });
    toast(target === 'ios' ? '已切换 iOS 混合模式' : '已切换 Android 触摸');
    if (r.rebootRequired) toast('已保存；重启开发板后 USB 身份/触点数生效');
    await refreshStatus();
  } catch (e) { toast('切换失败：' + e.message, true); }
}

function configPayload(opts = {}) {
  const c = state.config || defaultConfig();
  const w = c.wifi || {};
  const wifi = { ssid: w.ssid || 'TimeMapping', channel: Number(w.channel) || 6 };
  if (opts.includePassword) wifi.password = w.password || '';
  else wifi.password = '';
  return {
    target: c.target || 'android',
    pollingHz: Number(c.pollingHz) || 500,
    pointerToggleKey: c.pointerToggleKey || 'F8',
    activeProfile: c.activeProfile || (state.profile && state.profile.name) || 'FPS 默认',
    iosTouch: true,
    iosNativeCursor: false,
    iosMaxContacts: Number(c.iosMaxContacts) === 10 ? 10 : 5,
    iosSensitivity: Number(c.iosSensitivity) || 1,
    wifi,
  };
}

async function postAction(action, extra = {}) {
  return api('/api/action', { method:'POST', body: JSON.stringify(Object.assign({ action }, extra)) });
}

/* ---------------- 映射表单 ---------------- */
function fillMappingForm() {
  const p = state.profile;
  const c = state.config || defaultConfig();
  if (!p) return;
  $('#editorProfileName').textContent = p.name;
  $('#pName').value = p.name;
  $('#pRotation').value = String(p.rotation || 0);
  $('#portOrientation').value = rotationToPort(p.rotation);
  $('#cPolling').value = String(c.pollingHz || 500);
  if ($('#pointerKeySelect')) $('#pointerKeySelect').value = c.pointerToggleKey || 'F8';
  $('#cIosMax').value = Number(c.iosMaxContacts) === 10 ? '10' : '5';
  $('#cIosSens').value = c.iosSensitivity == null ? 1 : c.iosSensitivity;
  $('#cTarget').value = c.target || 'android';

  $('#wEnabled').checked = !!p.wheel.enabled;
  $('#wX').value = p.wheel.center.x;
  $('#wY').value = p.wheel.center.y;
  $('#wRadius').value = p.wheel.radius;
  $('#wSprintRadius').value = p.wheel.sprintRadius;
  $('#wSprintMode').value = p.wheel.sprintMode || 'hold';
  $('#wUpLabel').textContent = displayKey(p.wheel.up);
  $('#wDownLabel').textContent = displayKey(p.wheel.down);
  $('#wLeftLabel').textContent = displayKey(p.wheel.left);
  $('#wRightLabel').textContent = displayKey(p.wheel.right);
  $('#wSprintLabel').textContent = displayKey(p.wheel.sprint);

  $('#vEnabled').checked = !!p.view.enabled;
  $('#vX').value = p.view.center.x;
  $('#vY').value = p.view.center.y;
  $('#vW').value = p.view.w;
  $('#vH').value = p.view.h;
  $('#vSensX').value = p.view.sensX;
  $('#vSensY').value = p.view.sensY;
  $('#vRelease').value = p.view.releaseMs;
  $('#vActivate').value = p.view.activate || 'always';
  $('#vActivateLabel').textContent = displayKey(p.view.activateKey || 'RMB');

  $('#rEnabled').checked = !!p.rapid.enabled;
  $('#rInterval').value = p.rapid.intervalMs;
  $('#rPress').value = p.rapid.pressMs;
  $('#rToggleLabel').textContent = displayKey(p.rapid.toggle || 'V');
  $('#rcEnabled').checked = !!p.recoil.enabled;
  $('#rcStrength').value = p.recoil.strength;
  $('#rcHoldLabel').textContent = displayKey(p.recoil.hold || 'RMB');

  loadCanvasSettings();
  renderKeyList();
  updateWarnings();
  updateProfileJson();
  $('#dirtyBadge').classList.toggle('hidden', !state.dirty);
}

function setPath(obj, path, value) {
  const parts = path.split('.');
  let o = obj;
  for (let i = 0; i < parts.length - 1; i++) {
    if (!o[parts[i]] || typeof o[parts[i]] !== 'object') o[parts[i]] = {};
    o = o[parts[i]];
  }
  o[parts[parts.length - 1]] = value;
}

function onProfileNumber(path, isInt) {
  return (e) => {
    let v = parseFloat(e.target.value);
    if (!isFinite(v)) return;
    if (isInt) v = Math.round(v);
    setPath(state.profile, path, v);
    markDirty();
    drawEditor();
    updateWarnings();
  };
}

function bindNumber(id, path, isInt = false) {
  const el = $(id);
  if (el) el.addEventListener('input', onProfileNumber(path, isInt));
}
function bindCheck(id, path, after) {
  const el = $(id);
  if (el) el.addEventListener('change', () => {
    setPath(state.profile, path, el.checked); markDirty(); drawEditor(); if (after) after();
  });
}
function bindSelect(id, path) {
  const el = $(id);
  if (!el) return;
  el.addEventListener('change', () => { setPath(state.profile, path, el.value); markDirty(); drawEditor(); updateWarnings(); });
}

function updateWarnings() {
  const p = state.profile;
  const box = $('#editorWarnings');
  if (!p || !box) return;
  const warns = [];
  if ((state.config && state.config.target) === 'ios') {
    warns.push('iOS 混合模式：触摸需在 iPhone/iPad 打开“辅助功能 → 缩放”；画面放大时三指双击恢复。');
    warns.push('iPhone 指针需在“辅助触控 → 设备”连接鼠标；iPad 原生支持。F8 或概览“鼠标模式”切换指针/视角。');
    warns.push('切换 iPhone/iPad 触点数后需重启开发板，USB 描述符才会切换。');
  }
  if (!p.view.enabled) {
    warns.push('FPS 视角区已关闭：视角模式不会再产生视角触点；需要视角请打开“FPS 视角区”开关。');
  } else if (p.view.activate === 'button') {
    warns.push('视角区当前是“按住指定键”激活：不按住激活键时鼠标移动不会产生视角触点。');
  }
  const wheelKeys = [p.wheel.up, p.wheel.down, p.wheel.left, p.wheel.right, p.wheel.sprint]
    .filter(Boolean).map(k => String(k).toUpperCase());
  if (p.wheel.enabled) {
    const seen = {};
    for (const k of wheelKeys) {
      if (seen[k]) warns.push('轮盘按键重复：' + displayKey(k));
      seen[k] = true;
    }
  }
  p.keys.forEach((k, i) => {
    const name = String(k.key || '').toUpperCase();
    if (p.wheel.enabled && wheelKeys.includes(name)) {
      warns.push('按键 ' + displayKey(k.key) + ' 与 WASD 轮盘冲突，轮盘优先；请修改按键或停用轮盘。');
    }
    const dup = p.keys.findIndex((x, j) => j !== i && String(x.key).toUpperCase() === name);
    if (dup >= 0 && dup < i) warns.push('按键 ' + displayKey(k.key) + ' 重复绑定。');
  });
  if (p.target === 'ios') {}
  box.innerHTML = warns.slice(0, 5).map(w => '<div class="warn-item">' + esc(w) + '</div>').join('');
}

function updateProfileJson() {
  const el = $('#profileJson');
  if (el && state.profile) el.value = JSON.stringify(state.profile, null, 2);
}

/* ---------------- 按键列表 ---------------- */
function renderKeyList() {
  const list = $('#keyList');
  if (!list || !state.profile) return;
  if (!state.profile.keys.length) {
    list.innerHTML = '<div class="empty">还没有按键映射，点击右上角“添加”或画布空白处添加。</div>';
    return;
  }
  list.innerHTML = state.profile.keys.map((k, i) => {
    const sel = state.selected && state.selected.type === 'key' && state.selected.index === i;
    return `<div class="key-item ${sel ? 'selected' : ''}" data-ki="${i}">
      <div class="key-item-head">
        <div class="kname"><button data-capture-key="${i}">${esc(displayKey(k.key))}</button><span class="tag">${k.mode === 'hold' ? '按住' : '点按'}</span></div>
        <div><button class="btn ghost small" data-select-key="${i}">选中</button></div>
      </div>
      <div class="mini-fields">
        <label>X<input type="number" min="0" max="1" step="0.001" data-kf="x" data-ki="${i}" value="${Number(k.x).toFixed(3)}"></label>
        <label>Y<input type="number" min="0" max="1" step="0.001" data-kf="y" data-ki="${i}" value="${Number(k.y).toFixed(3)}"></label>
        <label>半径<input type="number" min="0.005" max="0.3" step="0.001" data-kf="radius" data-ki="${i}" value="${Number(k.radius).toFixed(3)}"></label>
        <label>模式<select data-kf="mode" data-ki="${i}"><option value="tap"${k.mode === 'tap' ? ' selected' : ''}>点按</option><option value="hold"${k.mode === 'hold' ? ' selected' : ''}>按住</option></select></label>
        <label>脉冲 ms<input type="number" min="5" max="1000" step="5" data-kf="holdMs" data-ki="${i}" value="${k.holdMs || 45}"></label>
        <label>重复 ms<input type="number" min="0" max="5000" step="10" data-kf="repeatMs" data-ki="${i}" value="${k.repeatMs || 0}"></label>
        <label>优先级<input type="number" min="0" max="90" step="1" data-kf="priority" data-ki="${i}" value="${k.priority || 30}"></label>
        <label>&nbsp;<button class="btn danger small" data-del-key="${i}">删除</button></label>
      </div>
    </div>`;
  }).join('');
  $$('#keyList [data-select-key]').forEach(btn => {
    btn.onclick = (e) => {
      e.stopPropagation();
      state.selected = { type:'key', index: Number(btn.dataset.selectKey) };
      renderKeyList(); drawEditor();
    };
  });
  $$('#keyList [data-del-key]').forEach(btn => {
    btn.onclick = (e) => {
      e.stopPropagation();
      const i = Number(btn.dataset.delKey);
      state.profile.keys.splice(i, 1);
      if (state.selected && state.selected.type === 'key') state.selected = null;
      markDirty(); renderKeyList(); drawEditor(); updateWarnings(); updateProfileJson();
    };
  });
  $$('#keyList [data-capture-key]').forEach(btn => {
    btn.onclick = (e) => {
      e.stopPropagation();
      const i = Number(btn.dataset.captureKey);
      beginCapture({ type:'binding', index:i });
    };
  });
}

/* 事件委托：按键卡片里的数字/下拉 */
$('#keyList').addEventListener('input', (e) => {
  const el = e.target;
  if (!el.dataset.kf) return;
  const i = Number(el.dataset.ki);
  const k = state.profile.keys[i];
  if (!k) return;
  let v = el.value;
  if (['x','y','radius'].includes(el.dataset.kf)) v = parseFloat(v);
  else if (['holdMs','repeatMs','priority'].includes(el.dataset.kf)) v = parseInt(v, 10);
  if (typeof v === 'number' && !isFinite(v)) return;
  k[el.dataset.kf] = v;
  markDirty(); drawEditor(); updateWarnings(); updateProfileJson();
});

function addKeyAt(x, y, key) {
  if (!state.profile) return;
  const used = new Set(state.profile.keys.map(k => String(k.key).toUpperCase()));
  let k = String(key || '').toUpperCase();
  if (!k) {
    const candidates = ['G','H','J','K','L','N','M','T','Y','U','I','O','P','F','Z','X'];
    k = candidates.find(v => !used.has(v)) || 'G';
  }
  if (used.has(k)) {
    toast('按键 ' + displayKey(k) + ' 已经绑定过了', true);
    return;
  }
  state.profile.keys.push({
    key:k, x: Math.min(0.98, Math.max(0.02, x)), y: Math.min(0.98, Math.max(0.02, y)),
    radius:0.04, mode:'tap', holdMs:45, repeatMs:0, priority:30,
  });
  state.selected = { type:'key', index: state.profile.keys.length - 1 };
  state.pendingAdd = null;
  $('#addKeyCard')?.classList.add('hidden');
  markDirty(); renderKeyList(); drawEditor(); updateWarnings(); updateProfileJson();
}

const ADD_KEY_OPTIONS = Array.from(new Set([
  ...Object.values(CODE_TO_KEY),
  ...MOUSE_TO_KEY,
]));

function initPointerKeyOptions() {
  const sel = $('#pointerKeySelect');
  if (!sel) return;
  sel.innerHTML = ADD_KEY_OPTIONS
    .map(k => `<option value="${k}">${esc(displayKey(k))}</option>`)
    .join('');
}
initPointerKeyOptions();

function fillAddKeyOptions() {
  const sel = $('#addKeySelect');
  if (!sel || !state.profile) return;
  const used = new Set(state.profile.keys.map(k => String(k.key).toUpperCase()));
  const opts = ADD_KEY_OPTIONS.filter(k => !used.has(k));
  sel.innerHTML = opts.map(k => `<option value="${k}">${esc(displayKey(k))}</option>`).join('');
}

function showAddKey(x, y) {
  if (!state.profile) return;
  state.pendingAdd = { x: Math.min(0.98, Math.max(0.02, x)), y: Math.min(0.98, Math.max(0.02, y)) };
  state.selected = null;
  fillAddKeyOptions();
  $('#addKeyPos').textContent = `位置 ${state.pendingAdd.x.toFixed(3)}, ${state.pendingAdd.y.toFixed(3)}，选择要映射的键`;
  $('#addKeyCard').classList.remove('hidden');
  renderKeyList();
  drawEditor();
  $('#addKeySelect').focus();
}

function hideAddKey() {
  state.pendingAdd = null;
  $('#addKeyCard')?.classList.add('hidden');
  drawEditor();
}

/* ---------------- 画布 ---------------- */
function canvasMetrics(canvas) {
  const rect = canvas.getBoundingClientRect();
  const dpr = Math.min(window.devicePixelRatio || 1, 2);
  if (canvas.width !== Math.round(rect.width * dpr) || canvas.height !== Math.round(rect.height * dpr)) {
    canvas.width = Math.max(1, Math.round(rect.width * dpr));
    canvas.height = Math.max(1, Math.round(rect.height * dpr));
  }
  const ctx = canvas.getContext('2d');
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  return { ctx, w: rect.width, h: rect.height };
}

function applyCanvasAspect() {
  const c = state.canvas || { w: 1920, h: 1080 };
  const ratio = `${Math.max(1, c.w)} / ${Math.max(1, c.h)}`;
  $$('.screen-wrap').forEach(el => { el.style.aspectRatio = ratio; });
}

function canvasStorageKey() {
  return 'tm.canvas.' + ((state.profile && state.profile.name) || 'default');
}

function loadCanvasSettings() {
  const name = (state.profile && state.profile.name) || 'default';
  if (state.canvas && state.canvas.profile === name) return;
  state.canvas = { w: 1920, h: 1080, bg: null, img: null, profile: name };
  try {
    const raw = localStorage.getItem(canvasStorageKey());
    if (raw) {
      const v = JSON.parse(raw);
      if (Number(v.w) >= 320) state.canvas.w = Number(v.w);
      if (Number(v.h) >= 320) state.canvas.h = Number(v.h);
      if (typeof v.bg === 'string' && v.bg.startsWith('data:image/')) state.canvas.bg = v.bg;
    }
  } catch (_) {}
  if (state.profile && Number(state.profile.screenW) >= 320 && Number(state.profile.screenH) >= 320) {
    state.canvas.w = Number(state.profile.screenW);
    state.canvas.h = Number(state.profile.screenH);
  }
  const w = $('#cvW'), h = $('#cvH');
  if (w) w.value = state.canvas.w;
  if (h) h.value = state.canvas.h;
  applyCanvasAspect();
  if (state.canvas.bg) {
    const img = new Image();
    img.onload = () => { state.canvas.img = img; drawEditor(); drawMini(); };
    img.src = state.canvas.bg;
  }
}

function saveCanvasSettings() {
  if (!state.canvas) return;
  try {
    localStorage.setItem(canvasStorageKey(), JSON.stringify({
      w: state.canvas.w, h: state.canvas.h, bg: state.canvas.bg || null,
    }));
  } catch (_) {
    toast('画布设置过大，无法保存到本地', true);
  }
}

function setCanvasBackground(file) {
  if (!file) return;
  const reader = new FileReader();
  reader.onload = () => {
    const img = new Image();
    img.onload = () => {
      const maxW = 1600;
      const scale = Math.min(1, maxW / img.width);
      const cv = document.createElement('canvas');
      cv.width = Math.max(1, Math.round(img.width * scale));
      cv.height = Math.max(1, Math.round(img.height * scale));
      cv.getContext('2d').drawImage(img, 0, 0, cv.width, cv.height);
      state.canvas.bg = cv.toDataURL('image/jpeg', 0.78);
      const store = new Image();
      store.onload = () => { state.canvas.img = store; saveCanvasSettings(); drawEditor(); drawMini(); };
      store.src = state.canvas.bg;
      if (img.width && img.height) {
        state.canvas.w = img.width; state.canvas.h = img.height;
        if (state.profile) {
          state.profile.screenW = img.width;
          state.profile.screenH = img.height;
        }
        $('#cvW').value = img.width; $('#cvH').value = img.height;
        applyCanvasAspect();
        markDirty(); updateProfileJson();
      }
    };
    img.src = reader.result;
  };
  reader.readAsDataURL(file);
}

function drawScene(canvas, editable) {
  if (!canvas || !state.profile) return;
  const { ctx, w, h } = canvasMetrics(canvas);
  if (w < 4 || h < 4) return;
  const p = state.profile;
  ctx.clearRect(0, 0, w, h);
  const bg = ctx.createLinearGradient(0, 0, w, h);
  bg.addColorStop(0, '#0a111a'); bg.addColorStop(1, '#070b10');
  ctx.fillStyle = bg; ctx.fillRect(0, 0, w, h);
  if (state.canvas && state.canvas.img) {
    ctx.save();
    ctx.globalAlpha = 0.52;
    ctx.drawImage(state.canvas.img, 0, 0, w, h);
    ctx.restore();
    ctx.fillStyle = 'rgba(5,8,13,.28)';
    ctx.fillRect(0, 0, w, h);
  }

  // 屏幕参考网格
  ctx.strokeStyle = 'rgba(148,163,184,.08)';
  ctx.lineWidth = 1;
  for (let i = 1; i < 10; i++) {
    ctx.beginPath(); ctx.moveTo(w * i / 10, 0); ctx.lineTo(w * i / 10, h); ctx.stroke();
    ctx.beginPath(); ctx.moveTo(0, h * i / 10); ctx.lineTo(w, h * i / 10); ctx.stroke();
  }
  ctx.strokeStyle = 'rgba(94,234,212,.18)';
  ctx.lineWidth = 1.5;
  ctx.strokeRect(0.5, 0.5, w - 1, h - 1);
  ctx.fillStyle = 'rgba(143,161,179,.55)';
  ctx.font = '600 10px ui-monospace,monospace';
  ctx.textAlign = 'left'; ctx.textBaseline = 'top';
  ctx.fillText('SCREEN 0,0', 10, 9);
  ctx.textAlign = 'right';
  ctx.fillText('1,1', w - 10, h - 14);

  if (state.pendingAdd) {
    const px = w * state.pendingAdd.x, py = h * state.pendingAdd.y;
    ctx.strokeStyle = '#fbbf24'; ctx.lineWidth = 2;
    ctx.beginPath(); ctx.arc(px, py, 9, 0, Math.PI * 2); ctx.stroke();
    ctx.beginPath(); ctx.moveTo(px - 13, py); ctx.lineTo(px + 13, py); ctx.moveTo(px, py - 13); ctx.lineTo(px, py + 13); ctx.stroke();
    ctx.fillStyle = '#fbbf24'; ctx.textAlign = 'left';
    ctx.fillText('新按键', px + 12, py + 4);
  }

  const cx = (v) => v * w, cy = (v) => v * h;

  // 视角区
  if (p.view.enabled) {
    const vx = cx(p.view.center.x - p.view.w / 2), vy = cy(p.view.center.y - p.view.h / 2);
    const vw = p.view.w * w, vh = p.view.h * h;
    ctx.fillStyle = 'rgba(56,189,248,.09)';
    ctx.strokeStyle = 'rgba(56,189,248,.65)';
    ctx.lineWidth = 1.5;
    roundRect(ctx, vx, vy, vw, vh, Math.min(14, vw / 8));
    ctx.fill(); ctx.stroke();
    ctx.fillStyle = 'rgba(125,211,252,.9)';
    ctx.font = '600 10px system-ui,sans-serif';
    ctx.textAlign = 'center'; ctx.textBaseline = 'middle';
    ctx.fillText('VIEW', cx(p.view.center.x), vy + 14);
    cross(ctx, cx(p.view.center.x), cy(p.view.center.y), 7, 'rgba(56,189,248,.9)');
    if (editable) {
      handle(ctx, cx(p.view.center.x), cy(p.view.center.y), 'view');
      handle(ctx, vx + vw, vy + vh, 'resize');
    }
  }

  // WASD 轮盘
  if (p.wheel.enabled) {
    const wx = cx(p.wheel.center.x), wy = cy(p.wheel.center.y);
    /* 归一化 Y 半径在屏幕上对应物理半径；用画布高度而不是宽度，
     * 否则横屏/竖屏下 UI 圆和实际映射长度会不一致。 */
    const wheelR = Math.max(8, p.wheel.radius * h);
    const sprintR = Math.max(10, p.wheel.sprintRadius * h);
    ctx.setLineDash([5, 5]);
    ctx.strokeStyle = 'rgba(94,234,212,.5)';
    ctx.lineWidth = 1.3;
    ctx.beginPath(); ctx.arc(wx, wy, wheelR, 0, Math.PI * 2); ctx.stroke();
    ctx.strokeStyle = 'rgba(94,234,212,.25)';
    ctx.beginPath(); ctx.arc(wx, wy, sprintR, 0, Math.PI * 2); ctx.stroke();
    ctx.setLineDash([]);
    // 方向提示
    ctx.fillStyle = 'rgba(94,234,212,.16)';
    ctx.beginPath(); ctx.arc(wx, wy, Math.max(11, wheelR * 0.5), 0, Math.PI * 2); ctx.fill();
    ctx.strokeStyle = 'rgba(94,234,212,.9)'; ctx.lineWidth = 1.6;
    const r = Math.max(9, wheelR);
    line(ctx, wx, wy, wx, wy - r * 1.15); line(ctx, wx, wy, wx - r * 1.15, wy);
    line(ctx, wx, wy, wx, wy + r * 1.15); line(ctx, wx, wy, wx + r * 1.15, wy);
    ctx.fillStyle = 'rgba(167,243,208,.95)';
    ctx.font = '700 9px system-ui'; ctx.textAlign = 'center'; ctx.textBaseline = 'middle';
    ctx.fillText('W', wx, wy - r * 1.35);
    ctx.fillText('S', wx, wy + r * 1.35);
    ctx.fillText('A', wx - r * 1.35, wy);
    ctx.fillText('D', wx + r * 1.35, wy);
    if (editable) {
      handle(ctx, wx, wy, 'wheel');
      handle(ctx, wx + wheelR, wy, 'radius');
    }
  }

  // 按键触点
  p.keys.forEach((k, i) => {
    const x = cx(k.x), y = cy(k.y), r = Math.max(9, k.radius * h);
    const selected = editable && state.selected && state.selected.type === 'key' && state.selected.index === i;
    ctx.beginPath(); ctx.arc(x, y, r, 0, Math.PI * 2);
    ctx.fillStyle = selected ? 'rgba(251,113,133,.24)' : 'rgba(251,191,36,.15)';
    ctx.fill();
    ctx.lineWidth = selected ? 2.5 : 1.4;
    ctx.strokeStyle = selected ? '#fb7185' : 'rgba(251,191,36,.85)';
    ctx.stroke();
    ctx.fillStyle = selected ? '#fecdd3' : '#fde68a';
    ctx.font = '700 ' + (r > 20 ? 11 : 9) + 'px system-ui,sans-serif';
    ctx.textAlign = 'center'; ctx.textBaseline = 'middle';
    const label = displayKey(k.key);
    ctx.fillText(label.length > 6 ? label.slice(0, 6) : label, x, y);
    if (selected) {
      ctx.setLineDash([3, 4]);
      ctx.strokeStyle = 'rgba(251,113,133,.6)';
      ctx.beginPath(); ctx.arc(x, y, r + 5, 0, Math.PI * 2); ctx.stroke();
      ctx.setLineDash([]);
    }
  });
  if (!p.keys.length && editable) {
    ctx.fillStyle = 'rgba(143,161,179,.65)';
    ctx.font = '12px system-ui'; ctx.textAlign = 'center'; ctx.textBaseline = 'middle';
    ctx.fillText('点击“添加按键”或空白处新增触点', w / 2, h / 2 + 34);
  }
}

function roundRect(ctx, x, y, w, h, r) {
  ctx.beginPath();
  ctx.moveTo(x + r, y);
  ctx.arcTo(x + w, y, x + w, y + h, r);
  ctx.arcTo(x + w, y + h, x, y + h, r);
  ctx.arcTo(x, y + h, x, y, r);
  ctx.arcTo(x, y, x + w, y, r);
  ctx.closePath();
}
function cross(ctx, x, y, r, color) {
  ctx.strokeStyle = color; ctx.lineWidth = 1.2;
  ctx.beginPath(); ctx.moveTo(x - r, y); ctx.lineTo(x + r, y); ctx.moveTo(x, y - r); ctx.lineTo(x, y + r); ctx.stroke();
}
function line(ctx, x1, y1, x2, y2) {
  ctx.beginPath(); ctx.moveTo(x1, y1); ctx.lineTo(x2, y2); ctx.stroke();
}
function handle(ctx, x, y, type) {
  ctx.beginPath(); ctx.arc(x, y, 5.5, 0, Math.PI * 2);
  ctx.fillStyle = type === 'resize' ? '#7dd3fc' : type === 'view' ? '#38bdf8' : type === 'radius' ? '#5eead4' : '#5eead4';
  ctx.fill();
  ctx.strokeStyle = 'rgba(8,12,18,.9)'; ctx.lineWidth = 2; ctx.stroke();
}

function drawEditor() { drawScene($('#screen'), true); }
function drawMini() { drawScene($('#miniScreen'), false); }

/* 拖拽 */
function canvasPoint(canvas, ev) {
  const r = canvas.getBoundingClientRect();
  return { x: (ev.clientX - r.left) / r.width, y: (ev.clientY - r.top) / r.height };
}
function dist(a, b) { return Math.hypot(a.x - b.x, a.y - b.y); }

function hitTest(pt) {
  const p = state.profile;
  if (!p) return null;
  // 按键优先
  for (let i = p.keys.length - 1; i >= 0; i--) {
    const k = p.keys[i];
    if (dist(pt, k) <= Math.max(0.028, k.radius)) return { type:'key', index:i };
  }
  if (p.view.enabled) {
    const halfW = p.view.w / 2, halfH = p.view.h / 2;
    const resize = { x: p.view.center.x + halfW, y: p.view.center.y + halfH };
    if (dist(pt, resize) <= 0.03) return { type:'view-resize' };
    const center = { x:p.view.center.x, y:p.view.center.y };
    if (dist(pt, center) <= 0.032) return { type:'view' };
    if (Math.abs(pt.x - center.x) <= halfW && Math.abs(pt.y - center.y) <= halfH) return { type:'view' };
  }
  if (p.wheel.enabled) {
    const edge = { x:p.wheel.center.x + p.wheel.radius * (p.screenH > 0 && p.screenW > 0 ? p.screenH / p.screenW : 1), y:p.wheel.center.y };
    if (dist(pt, edge) <= 0.03) return { type:'wheel-radius' };
    if (dist(pt, p.wheel.center) <= 0.035) return { type:'wheel' };
  }
  return null;
}

function onPointerDown(ev) {
  if (!state.profile || ev.button !== 0) return;
  const canvas = $('#screen');
  const pt = canvasPoint(canvas, ev);
  const hit = hitTest(pt);
  if (!hit) {
    showAddKey(pt.x, pt.y);
    state.canvasMode = 'select';
    $$('#canvasMode button').forEach(b => b.classList.toggle('active', b.dataset.mode === 'select'));
    ev.preventDefault();
    return;
  }
  hideAddKey();
  if (hit.type === 'key') {
    state.selected = { type:'key', index:hit.index };
    renderKeyList(); drawEditor();
    state.drag = { ...hit, start:pt, moved:false };
  } else {
    state.selected = { type:hit.type };
    state.drag = { ...hit, start:pt, moved:false };
    drawEditor();
  }
  canvas.setPointerCapture && canvas.setPointerCapture(ev.pointerId);
  ev.preventDefault();
}

function onPointerMove(ev) {
  if (!state.drag || !state.profile) return;
  const pt = canvasPoint($('#screen'), ev);
  const p = state.profile;
  const d = state.drag;
  const clamp = (v) => Math.min(0.995, Math.max(0.005, v));
  if (d.type === 'key') {
    p.keys[d.index].x = clamp(pt.x);
    p.keys[d.index].y = clamp(pt.y);
  } else if (d.type === 'wheel') {
    p.wheel.center.x = clamp(pt.x); p.wheel.center.y = clamp(pt.y);
  } else if (d.type === 'wheel-radius') {
    p.wheel.radius = Math.min(0.5, Math.max(0.01, dist(pt, p.wheel.center)));
  } else if (d.type === 'view') {
    p.view.center.x = clamp(pt.x); p.view.center.y = clamp(pt.y);
  } else if (d.type === 'view-resize') {
    p.view.w = Math.min(1, Math.max(0.03, Math.abs(pt.x - p.view.center.x) * 2));
    p.view.h = Math.min(1, Math.max(0.03, Math.abs(pt.y - p.view.center.y) * 2));
  }
  d.moved = true;
  markDirty(); drawEditor();
}

function onPointerUp() {
  if (!state.drag) return;
  state.drag = null;
  fillMappingForm();
  drawEditor();
}

$('#screen').addEventListener('pointerdown', onPointerDown);
window.addEventListener('pointermove', onPointerMove);
window.addEventListener('pointerup', onPointerUp);

/* ---------------- 键位捕获 ---------------- */
function beginCapture(target) {
  if (state.capture) return;
  state.capture = { target, keyHandler:null, mouseHandler:null };
  $('#captureOverlay').classList.remove('hidden');
  state.capture.keyHandler = (e) => {
    e.preventDefault(); e.stopPropagation();
    const k = CODE_TO_KEY[e.code] || (e.key && e.key.length === 1 ? e.key.toUpperCase() : null);
    if (!k) return;
    finishCapture(k, false);
  };
  state.capture.mouseHandler = (e) => {
    if (e.target && e.target.closest && e.target.closest('#captureCancel')) return;
    e.preventDefault(); e.stopPropagation();
    const k = MOUSE_TO_KEY[e.button] || null;
    if (!k) return;
    finishCapture(k, true);
  };
  window.addEventListener('keydown', state.capture.keyHandler, true);
  window.addEventListener('mousedown', state.capture.mouseHandler, true);
  window.addEventListener('contextmenu', preventCtx, true);
}
function preventCtx(e) { e.preventDefault(); }
function cancelCapture() {
  if (!state.capture) return;
  window.removeEventListener('keydown', state.capture.keyHandler, true);
  window.removeEventListener('mousedown', state.capture.mouseHandler, true);
  window.removeEventListener('contextmenu', preventCtx, true);
  state.capture = null;
  $('#captureOverlay').classList.add('hidden');
}
function finishCapture(key, isMouse) {
  const cap = state.capture;
  if (!cap) return;
  const t = cap.target;
  if (t.type === 'binding') {
    const b = state.profile.keys[t.index];
    if (b) b.key = key;
  } else if (t.type === 'wheel') {
    if (isMouse) { toast('WASD 轮盘键必须是键盘键', true); cancelCapture(); return; }
    state.profile.wheel[t.field] = key;
  } else if (t.type === 'pointerToggle') {
    state.config.pointerToggleKey = key;
  } else if (t.type === 'viewActivate') {
    state.profile.view.activateKey = key;
    state.profile.view.activate = 'button';
  } else if (t.type === 'rapid') {
    state.profile.rapid.toggle = key;
  } else if (t.type === 'recoil') {
    state.profile.recoil.hold = key;
  }
  cancelCapture();
  markDirty();
  fillMappingForm();
  drawEditor();
  updateProfileJson();
  toast('已设置：' + displayKey(key));
}

/* ---------------- 保存方案 ---------------- */
function validateProfile() {
  const p = state.profile;
  if (!p.name || !p.name.trim()) return '方案名称不能为空';
  if (p.name.length > 31) return '方案名称最多 31 个字符';
  if (/[\/\\]/.test(p.name) || p.name.includes('..')) return '方案名称不能包含 / \\ 或 ..';
  for (const k of p.keys) {
    if (!(k.x >= 0 && k.x <= 1 && k.y >= 0 && k.y <= 1)) return '触点坐标必须在 0..1';
    if (!(k.radius >= 0.005 && k.radius <= 0.3)) return '触点半径必须在 0.005..0.3';
  }
  if (p.wheel.enabled) {
    if (!p.view.enabled) {
    warns.push('FPS 视角区已关闭：视角模式不会再产生视角触点；需要视角请打开“FPS 视角区”开关。');
  } else if (p.view.activate === 'button') {
    warns.push('视角区当前是“按住指定键”激活：不按住激活键时鼠标移动不会产生视角触点。');
  }
  const wheelKeys = [p.wheel.up, p.wheel.down, p.wheel.left, p.wheel.right, p.wheel.sprint]
      .filter(Boolean).map(k => String(k).toUpperCase());
    if (new Set(wheelKeys).size !== wheelKeys.length) return 'WASD 轮盘的按键不能重复。';
    for (const k of p.keys) {
      const name = String(k.key || '').toUpperCase();
      if (wheelKeys.includes(name)) {
        return '按键 ' + displayKey(k.key) + ' 与 WASD 轮盘冲突。请先修改轮盘键，或停用轮盘。';
      }
    }
  }
  const seen = new Set();
  for (const k of p.keys) {
    const name = String(k.key || '').toUpperCase();
    if (seen.has(name)) return '按键 ' + displayKey(k.key) + ' 重复绑定。';
    seen.add(name);
  }
  return null;
}

async function saveAll() {
  if (state.saving) return;
  const err = validateProfile();
  if (err) { toast(err, true); return; }
  state.saving = true;
  const buttons = [$('#saveProfileBtn'), $('#saveProfileBtn2'), $('#saveProfileBtn3')].filter(Boolean);
  buttons.forEach(b => { b.disabled = true; b.textContent = '保存中…'; });
  try {
    state.profile.name = state.profile.name.trim();
    const cfgPayload = configPayload({ includeWifi:true, includePassword:false });
    cfgPayload.activeProfile = state.profile.name;
    // 先保存方案，再更新全局配置；config PUT 会按 activeProfile 热加载。
    await api('/api/profile', {
      method:'POST', body: JSON.stringify({ action:'save', name: state.profile.name, profile: state.profile }),
    });
    const cfgResp = await api('/api/config', { method:'PUT', body: JSON.stringify(cfgPayload) });
    state.config.activeProfile = state.profile.name;
    state.originalName = state.profile.name;
    state.dirty = false;
    $('#dirtyBadge').classList.add('hidden');
    toast(cfgResp.rebootRequired
      ? '方案已保存；iOS USB 身份将在重启后生效'
      : '方案已保存并热加载');
    await loadAll();
  } catch (e) {
    toast('保存失败：' + e.message, true);
  } finally {
    state.saving = false;
    buttons.forEach((b, i) => {
      b.disabled = false;
      b.textContent = i === 0 ? '保存方案' : (i === 1 ? '保存方案' : '保存并应用');
    });
  }
}

/* ---------------- 方案库 ---------------- */
function renderProfiles() {
  const box = $('#profileList');
  if (!box) return;
  const active = state.config ? state.config.activeProfile : '';
  $('#profileCount').textContent = (state.profiles || []).length + ' 个';
  if (!state.profiles || !state.profiles.length) {
    box.innerHTML = '<div class="empty">暂无方案。点击右上角新建。</div>';
    return;
  }
  box.innerHTML = state.profiles.map(name => {
    const isActive = name === active;
    return `<div class="profile-item ${isActive ? 'active' : ''}">
      <div>
        <div class="pname">${esc(name)} ${isActive ? '<span class="pill ok"><i class="dot"></i><span>当前</span></span>' : ''}</div>
        <div class="pmeta">${isActive ? '已加载到映射引擎' : '点击激活后立即生效'}</div>
      </div>
      <div class="pactions">
        ${isActive ? '' : `<button class="btn ghost small" data-activate="${esc(name)}">激活</button>`}
        <button class="btn ghost small" data-edit="${esc(name)}">编辑</button>
        <button class="btn ghost small" data-dup="${esc(name)}">复制</button>
        <button class="btn ghost small" data-export="${esc(name)}">导出</button>
        ${isActive || name === 'FPS 默认' || name === 'ABCD 动作' ? '' : `<button class="btn danger small" data-del="${esc(name)}">删除</button>`}
      </div>
    </div>`;
  }).join('');
  $$('#profileList [data-activate]').forEach(b => b.onclick = () => activateProfile(b.dataset.activate));
  $$('#profileList [data-edit]').forEach(b => b.onclick = () => editProfile(b.dataset.edit));
  $$('#profileList [data-dup]').forEach(b => b.onclick = () => duplicateProfile(b.dataset.dup));
  $$('#profileList [data-export]').forEach(b => b.onclick = () => exportProfile(b.dataset.export));
  $$('#profileList [data-del]').forEach(b => b.onclick = () => deleteProfile(b.dataset.del));
}

async function activateProfile(name) {
  try {
    await api('/api/profile', { method:'POST', body: JSON.stringify({ action:'activate', name }) });
    toast('已激活：' + name);
    await loadAll();
    switchTab('mapping');
  } catch (e) { toast('激活失败：' + e.message, true); }
}
async function editProfile(name) {
  try {
    const p = await api('/api/profiles/' + encodeURIComponent(name));
    state.profile = normalizeProfile(p);
    state.originalName = name;
    state.config.activeProfile = name;
    if (state.config) state.config.activeProfile = name;
    state.selected = null;
    state.dirty = false;
    $('#dirtyBadge').classList.add('hidden');
    fillMappingForm(); drawEditor(); switchTab('mapping');
    toast('正在编辑：' + name);
  } catch (e) { toast('读取失败：' + e.message, true); }
}
async function duplicateProfile(name) {
  const newName = await promptModal('复制方案', '新方案名称', name + ' 副本');
  if (!newName) return;
  try {
    const p = await api('/api/profiles/' + encodeURIComponent(name));
    p.name = newName.trim();
    await api('/api/profiles/' + encodeURIComponent(p.name), { method:'PUT', body: JSON.stringify(p) });
    toast('已复制');
    await loadAll();
  } catch (e) { toast('复制失败：' + e.message, true); }
}
async function deleteProfile(name) {
  const ok = await confirmModal('删除方案', '确定删除“' + name + '”？此操作不可撤销。', '删除');
  if (!ok) return;
  try {
    await api('/api/profiles/' + encodeURIComponent(name), { method:'DELETE' });
    toast('已删除'); await loadAll();
  } catch (e) { toast('删除失败：' + e.message, true); }
}
async function exportProfile(name) {
  try {
    const p = await api('/api/profiles/' + encodeURIComponent(name));
    const blob = new Blob([JSON.stringify(p, null, 2)], { type:'application/json' });
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = name.replace(/[\\/:*?"<>|]/g, '_') + '.timemapping.json';
    document.body.appendChild(a); a.click(); a.remove();
    setTimeout(() => URL.revokeObjectURL(a.href), 2000);
    toast('已导出');
  } catch (e) { toast('导出失败：' + e.message, true); }
}
async function newProfile() {
  const name = await promptModal('新建方案', '给新方案起个名字', '我的方案');
  if (!name) return;
  const p = JSON.parse(JSON.stringify(state.profile || defaultProfile()));
  p.name = name.trim();
  try {
    await api('/api/profiles/' + encodeURIComponent(p.name), { method:'PUT', body: JSON.stringify(p) });
    state.profile = p; state.originalName = p.name;
    toast('已创建，正在编辑');
    await loadAll();
    await editProfile(p.name);
  } catch (e) { toast('创建失败：' + e.message, true); }
}

/* 导入 */
$('#importFile').addEventListener('change', async (e) => {
  const f = e.target.files && e.target.files[0];
  if (!f) return;
  try {
    const text = await f.text();
    const p = JSON.parse(text);
    if (!p || !Array.isArray(p.keys) || !p.wheel) throw new Error('不是有效的方案 JSON');
    p.name = p.name || f.name.replace(/\.json$/i, '');
    state.profile = normalizeProfile(p);
    state.originalName = state.profile.name;
    state.selected = null; state.dirty = true;
    fillMappingForm(); drawEditor(); switchTab('mapping');
    toast('已导入到编辑器，请检查后保存');
  } catch (err) { toast('导入失败：' + err.message, true); }
  e.target.value = '';
});

/* ---------------- 设置 ---------------- */
function fillSettings() {
  const c = state.config || defaultConfig();
  const w = c.wifi || {};
  $('#wifiSsid').value = w.ssid || 'TimeMapping';
  $('#wifiChannel').value = String(w.channel || 6);
  $('#wifiPass').value = '';
  fillDeviceInfo();
}
function fillDeviceInfo() {
  const s = state.status || {};
  const wifi = s.wifi || {};
  $('#wifiIp').value = wifi.ip || '-';
  $('#devVersion').textContent = s.version || '-';
  $('#devLink').textContent = (s.link && s.link.online) ? '在线' : '离线';
  $('#devUsb').textContent = (s.usb && s.usb.mounted) ? '已连接' : '未连接';
  $('#devHeap').textContent = fmtBytes(s.freeHeap);
  $('#devSsid').textContent = wifi.ssid || (state.config && state.config.wifi && state.config.wifi.ssid) || '-';
}

async function saveSettings() {
  const ssid = $('#wifiSsid').value.trim();
  if (!ssid) { toast('SSID 不能为空', true); return; }
  const pass = $('#wifiPass').value;
  if (pass && pass.length < 8) { toast('WiFi 密码至少 8 位，或留空保持原密码', true); return; }
  const payload = configPayload({ includeWifi:true, includePassword:false });
  payload.wifi = { ssid, password: pass, channel: Number($('#wifiChannel').value) || 6 };
  try {
    const r = await api('/api/config', { method:'PUT', body: JSON.stringify(payload) });
    toast('设置已保存');
    await loadAll();
    if (r.rebootRequired) {
      const ok = await confirmModal('需要重启', r.rebootReason || '参数已修改，重启后生效。现在重启吗？', '立即重启');
      if (ok) { await postAction('reboot'); toast('设备正在重启…'); }
    }
  } catch (e) { toast('保存失败：' + e.message, true); }
}

/* ---------------- 弹窗 ---------------- */
function confirmModal(title, text, okText = '确定') {
  return new Promise(resolve => {
    const modal = $('#modal');
    $('#modalTitle').textContent = title;
    $('#modalText').textContent = text;
    $('#modalOk').textContent = okText;
    modal.classList.remove('hidden');
    const done = (v) => {
      modal.classList.add('hidden');
      $('#modalOk').onclick = null; $('#modalCancel').onclick = null;
      resolve(v);
    };
    $('#modalOk').onclick = () => done(true);
    $('#modalCancel').onclick = () => done(false);
  });
}
function promptModal(title, text, def = '') {
  return new Promise(resolve => {
    const modal = $('#modal');
    $('#modalTitle').textContent = title;
    $('#modalText').textContent = text + '（输入后点击确定）';
    const old = $('#modalText');
    const input = document.createElement('input');
    input.type = 'text'; input.value = def; input.maxLength = 31;
    input.style.cssText = 'width:100%;margin-top:12px;background:#080c12;border:1px solid #243244;border-radius:9px;padding:10px;color:#e8f0f7';
    old.appendChild(document.createElement('br'));
    old.appendChild(input);
    $('#modalOk').textContent = '确定';
    modal.classList.remove('hidden');
    setTimeout(() => input.focus(), 50);
    const done = (v) => {
      modal.classList.add('hidden');
      $('#modalOk').onclick = null; $('#modalCancel').onclick = null;
      resolve(v);
    };
    input.addEventListener('keydown', e => { if (e.key === 'Enter') done(input.value.trim()); });
    $('#modalOk').onclick = () => done(input.value.trim());
    $('#modalCancel').onclick = () => done(null);
  });
}

/* ---------------- 初始化事件 ---------------- */
$$('.bottom-nav button').forEach(b => b.onclick = () => switchTab(b.dataset.tab));
$('#refreshBtn').onclick = () => { refreshStatus(); toast('状态已刷新'); };
$$('#targetToggle button').forEach(b => b.onclick = () => setTarget(b.dataset.target));
$('#pauseBtn').onclick = async () => {
  try { await postAction('pause'); await refreshStatus(); } catch (e) { toast(e.message, true); }
};
$('#resetBtn').onclick = async () => {
  try { await postAction('reset'); toast('触点已释放'); } catch (e) { toast(e.message, true); }
};
$('#testTouchBtn').onclick = async () => {
  try { await postAction('test-touch', { x:0.5, y:0.5, ms:180 }); toast('已发送中心触点测试'); }
  catch (e) { toast(e.message, true); }
};
$('#testMouseBtn').onclick = async () => {
  try { await postAction('test-mouse', { dx:60, dy:0 }); toast('已发送鼠标右移测试'); }
  catch (e) { toast(e.message, true); }
};
$('#dashEditBtn').onclick = () => switchTab('mapping');
$('#dashPointerBtn').onclick = async () => {
  try {
    const r = await postAction('toggle-pointer');
    if (!r.ok) toast('当前目标不支持指针切换；iOS 请用原生光标模式', true);
    else toast(r.pointerMode ? '已切换到指针模式' : '已切换到视角模式');
    await refreshStatus();
  } catch (e) { toast(e.message, true); }
};
$('#dashProfilesBtn').onclick = () => switchTab('profiles');
$('#dashSettingsBtn').onclick = () => switchTab('settings');
$('#dashRebootBtn').onclick = async () => {
  if (await confirmModal('重启主控板', '重启会断开手机 USB 枚举约 2 秒，确定继续？', '重启')) {
    await postAction('reboot'); toast('正在重启…');
  }
};
$('#saveProfileBtn').onclick = saveAll;
$('#saveProfileBtn2').onclick = saveAll;
$('#saveProfileBtn3').onclick = saveAll;
$('#reloadProfileBtn').onclick = loadAll;
$('#addKeyBtn').onclick = () => showAddKey(0.5, 0.5);
$('#addKeyConfirm').onclick = () => {
  if (!state.pendingAdd) return;
  addKeyAt(state.pendingAdd.x, state.pendingAdd.y, $('#addKeySelect').value);
};
$('#addKeyClose').onclick = () => { hideAddKey(); drawEditor(); };
$('#addKeySelect').onchange = () => {};
$('#cvW').addEventListener('input', e => {
  const v = Number(e.target.value);
  if (v >= 320) {
    state.canvas.w = v;
    if (state.profile) state.profile.screenW = v;
    applyCanvasAspect(); saveCanvasSettings(); markDirty(); updateProfileJson(); drawEditor();
  }
});
$('#cvH').addEventListener('input', e => {
  const v = Number(e.target.value);
  if (v >= 320) {
    state.canvas.h = v;
    if (state.profile) state.profile.screenH = v;
    applyCanvasAspect(); saveCanvasSettings(); markDirty(); updateProfileJson(); drawEditor();
  }
});
$('#cvBg').addEventListener('change', e => { setCanvasBackground(e.target.files && e.target.files[0]); });
$('#cvBgClear').onclick = () => {
  state.canvas.bg = null; state.canvas.img = null; saveCanvasSettings(); drawEditor(); drawMini();
};
$('#deleteSelectedBtn').onclick = () => {
  if (state.selected && state.selected.type === 'key') {
    state.profile.keys.splice(state.selected.index, 1);
    state.selected = null;
    markDirty(); fillMappingForm(); drawEditor(); updateWarnings(); updateProfileJson();
  } else {
    toast('请先在画布或列表中选中一个按键', true);
  }
};
$$('#canvasMode button').forEach(b => b.onclick = () => {
  state.canvasMode = b.dataset.mode;
  $$('#canvasMode button').forEach(x => x.classList.toggle('active', x === b));
});
$('#pName').addEventListener('input', e => {
  state.profile.name = e.target.value;
  $('#editorProfileName').textContent = e.target.value || '-';
  markDirty(); updateProfileJson();
});
$('#pRotation').addEventListener('change', e => {
  state.profile.rotation = Number(e.target.value);
  $('#portOrientation').value = rotationToPort(state.profile.rotation);
  markDirty(); drawEditor(); updateProfileJson();
});
$('#portOrientation').addEventListener('change', e => {
  state.profile.rotation = PORT_ROTATION[e.target.value] || 0;
  $('#pRotation').value = String(state.profile.rotation);
  markDirty(); drawEditor(); updateProfileJson();
});
$('#cPolling').addEventListener('change', e => { state.config.pollingHz = Number(e.target.value); markDirty(); });
$('#pointerKeySelect').addEventListener('change', async e => {
  state.config.pointerToggleKey = e.target.value;
  markDirty();
  try {
    const cfg = configPayload({ includeWifi:true, includePassword:false });
    cfg.activeProfile = state.config.activeProfile || (state.profile && state.profile.name) || 'FPS 默认';
    await api('/api/config', { method:'PUT', body: JSON.stringify(cfg) });
    toast('切换键已应用：' + displayKey(e.target.value));
  } catch (err) {
    toast('切换键保存失败：' + err.message, true);
  }
});
$('#cIosMax').addEventListener('change', e => {
  state.config.iosMaxContacts = Number(e.target.value) === 10 ? 10 : 5;
  markDirty();
  updateWarnings();
});
$('#cIosSens').addEventListener('input', e => { const v = parseFloat(e.target.value); if (isFinite(v)) { state.config.iosSensitivity = v; markDirty(); } });
$('#cTarget').addEventListener('change', e => { state.config.target = e.target.value; updateTargetUI(); markDirty(); });$('#wEnabled').addEventListener('change', e => { state.profile.wheel.enabled = e.target.checked; markDirty(); drawEditor(); updateWarnings(); updateProfileJson(); });
$('#vEnabled').addEventListener('change', e => { state.profile.view.enabled = e.target.checked; markDirty(); drawEditor(); updateProfileJson(); });
$('#wSprintMode').addEventListener('change', e => { state.profile.wheel.sprintMode = e.target.value; markDirty(); updateProfileJson(); });
$('#vActivate').addEventListener('change', e => { state.profile.view.activate = e.target.value; markDirty(); updateProfileJson(); });
$('#rEnabled').addEventListener('change', e => { state.profile.rapid.enabled = e.target.checked; markDirty(); updateProfileJson(); });
$('#rcEnabled').addEventListener('change', e => { state.profile.recoil.enabled = e.target.checked; markDirty(); updateProfileJson(); });

bindNumber('#wX', 'wheel.center.x'); bindNumber('#wY', 'wheel.center.y');
bindNumber('#wRadius', 'wheel.radius'); bindNumber('#wSprintRadius', 'wheel.sprintRadius');
bindNumber('#vX', 'view.center.x'); bindNumber('#vY', 'view.center.y');
bindNumber('#vW', 'view.w'); bindNumber('#vH', 'view.h');
bindNumber('#vSensX', 'view.sensX'); bindNumber('#vSensY', 'view.sensY');
bindNumber('#vRelease', 'view.releaseMs', true);
bindNumber('#rInterval', 'rapid.intervalMs', true); bindNumber('#rPress', 'rapid.pressMs', true);
bindNumber('#rcStrength', 'recoil.strength');

$$('[data-capture]').forEach(btn => {
  btn.onclick = () => {
    const path = btn.dataset.capture;
    if (path.startsWith('wheel.')) beginCapture({ type:'wheel', field:path.split('.')[1] });
    else if (path === 'view.activateKey') beginCapture({ type:'viewActivate' });
    else if (path === 'rapid.toggle') beginCapture({ type:'rapid' });
    else if (path === 'recoil.hold') beginCapture({ type:'recoil' });
  };
});
$('#captureCancel').onclick = cancelCapture;

$('#applyJsonBtn').onclick = () => {
  try {
    const p = JSON.parse($('#profileJson').value);
    if (!p || !Array.isArray(p.keys) || !p.wheel || !p.view) throw new Error('缺少 keys/wheel/view');
    state.profile = normalizeProfile(p);
    state.selected = null; markDirty();
    fillMappingForm(); drawEditor(); toast('JSON 已应用，记得保存');
  } catch (e) { toast('JSON 无效：' + e.message, true); }
};

$('#newProfileBtn').onclick = newProfile;
$('#importProfileBtn').onclick = () => $('#importFile').click();
$('#saveSettingsBtn').onclick = saveSettings;
$('#rebootBtn').onclick = async () => {
  if (await confirmModal('重启设备', '确定重启主控板？', '重启')) { await postAction('reboot'); toast('正在重启…'); }
};
$('#releaseBtn').onclick = async () => {
  try { await postAction('reset'); toast('已释放所有触点'); } catch (e) { toast(e.message, true); }
};

window.addEventListener('resize', () => { drawEditor(); drawMini(); });
document.addEventListener('visibilitychange', () => { if (!document.hidden) refreshStatus(); });

// 启动
loadAll();
setInterval(refreshStatus, 2500);
const initialTab = (location.hash || '').replace('#', '');
if (['dashboard', 'mapping', 'profiles', 'settings'].includes(initialTab)) {
  setTimeout(() => switchTab(initialTab), 0);
}
window.addEventListener('hashchange', () => {
  const t = (location.hash || '').replace('#', '');
  if (['dashboard', 'mapping', 'profiles', 'settings'].includes(t) && t !== state.tab) switchTab(t);
});

// 开发诊断：?debug=1 时把超宽元素写入 DOM，方便无头浏览器检查布局。
if (location.search.includes('debug=1')) {
  setTimeout(() => {
    const rows = ['innerWidth=' + innerWidth + ' docScrollWidth=' + document.documentElement.scrollWidth +
                  ' bodyScrollWidth=' + document.body.scrollWidth];
    document.querySelectorAll('body *').forEach(el => {
      const r = el.getBoundingClientRect();
      if (r.right > innerWidth + 1 && r.width > 0) {
        rows.push(el.tagName + '.' + String(el.className || '').replace(/\s+/g, '.') +
                  ' left=' + r.left.toFixed(1) + ' right=' + r.right.toFixed(1) + ' w=' + r.width.toFixed(1));
      }
    });
    const pre = document.createElement('pre');
    pre.id = 'layoutDebug';
    pre.style.cssText = 'position:fixed;left:0;top:0;z-index:999;max-height:80vh;overflow:auto;background:#000;color:#0f0;font:10px monospace;padding:8px;white-space:pre-wrap';
    pre.textContent = rows.slice(0, 80).join('\n');
    document.body.appendChild(pre);
  }, 1800);
}
})();
