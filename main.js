// Fjordpulse - the settings and preset manager app (Electron).
// Windows: edits settings.json; the native "Fjordpulse Overlay.exe" draws the overlay and keeps
// running when this app is closed. Linux: presets become MangoHud config, MangoHud draws the overlay.
// Copyright (c) 2026 Jonas Olsen-Sund (LastJaegerVA). MIT License.
'use strict';
const { app, BrowserWindow, ipcMain, shell, dialog, Menu, net } = require('electron');
const path = require('path');
const fs = require('fs');
const os = require('os');
const crypto = require('crypto');
const { execFile, spawn, spawnSync } = require('child_process');
const mangohud = require('./mangohud');

const isWin = process.platform === 'win32';
const REPO = 'LastJaegerVA/fjordpulse';
const RELEASES_URL = `https://github.com/${REPO}/releases/latest`;
const PACMAN_CMD = `curl -fLo /tmp/fjordpulse.pkg.tar.xz https://github.com/${REPO}/releases/latest/download/Fjordpulse-Linux-Arch-x86_64.pkg.tar.xz && sudo pacman -U /tmp/fjordpulse.pkg.tar.xz`;

// ---------- where things live ----------
const CONF_DIR = isWin ? path.join(app.getPath('appData'), 'Fjordpulse') : path.join(app.getPath('appData'), 'fjordpulse');
const SETTINGS = path.join(CONF_DIR, 'settings.json');
const STATUS = path.join(CONF_DIR, 'status.json');
const BENCH_DIR = path.join(app.getPath('documents'), 'Fjordpulse', 'Benchmarks');
const MANGO_DIR = path.join(app.getPath('appData'), 'MangoHud');
const MANAGED = path.join(CONF_DIR, 'managed-mangohud-files.json');
const ENV_FILE = path.join(app.getPath('appData'), 'environment.d', '90-fjordpulse-mangohud.conf');
// keep Electron's own cache out of the settings folder
app.setPath('userData', path.join(CONF_DIR, 'app-data'));

const NATIVE_DIR = app.isPackaged ? path.dirname(process.execPath) : path.join(__dirname, 'dist', 'native');
const CTL = path.join(NATIVE_DIR, 'fjordpulse-ctl.exe');

// ---------- settings (same format the overlay reads) ----------
const ITEMS = ['api', 'fps', 'frametime', 'low1', 'graph', 'gpuTemp', 'gpuHotspot', 'gpuLoad', 'gpuPower', 'gpuClock', 'vram', 'cpuLoad', 'cpuClock', 'ram', 'time'];
const DEFAULT_ITEMS = { api: true, fps: true, frametime: true, low1: true, graph: true, gpuTemp: true, gpuHotspot: true, gpuLoad: true,
  gpuPower: true, gpuClock: false, vram: true, cpuLoad: true, cpuClock: true, ram: true, time: false };
const ANCHORS = ['tl', 'tc', 'tr', 'ml', 'mc', 'mr', 'bl', 'bc', 'br'];

const preset = (id, name, theme = 'classic', opacity = 50, items = DEFAULT_ITEMS) =>
  ({ id, name, theme, scale: 1, opacity, monitor: 0, anchor: 'tl', x: 16, y: 16, items: { ...items } });

function defaults() {
  const minimal = { ...DEFAULT_ITEMS };
  for (const k of ['graph', 'gpuTemp', 'gpuHotspot', 'gpuLoad', 'gpuPower', 'vram', 'cpuLoad', 'cpuClock', 'ram']) minimal[k] = false;
  return {
    version: 1, activePreset: 'full',
    presets: [preset('full', 'Full stats'), preset('minimal', 'Minimal FPS', 'classic', 35, minimal),
      preset('benchmark', 'Benchmark', 'nordlys', 50, { ...DEFAULT_ITEMS, gpuClock: true, time: true })],
    gameRules: [],
    general: { enabled: true, gamesOnly: false, trayIcon: true, hotkeys: true, autostart: false, language: 'auto', appTheme: 'midnight', updateCheck: true,
      keyToggle: 'Ctrl+Shift+F10', keyMove: 'Ctrl+Shift+F11', keyBench: 'Ctrl+Shift+F12' },
  };
}

// "Ctrl+Shift+F10": one or more modifiers and one key (same rules as the overlay)
const validHotkey = (s) => typeof s === 'string' && /^((Ctrl|Shift|Alt|Win)\+)+([A-Z0-9]|F([1-9]|1[0-9]|2[0-4])|Insert|Delete|Home|End|PageUp|PageDown|Pause|ScrollLock)$/.test(s);
const num = (v, lo, hi, d) => { const n = Number(v); return Number.isFinite(n) ? Math.min(hi, Math.max(lo, n)) : d; };

function normalise(j) {
  const d = defaults();
  if (!j || typeof j !== 'object') return d;
  const out = { version: 1, activePreset: String(j.activePreset || d.activePreset), presets: [], gameRules: [], general: { ...d.general } };
  for (const p of Array.isArray(j.presets) ? j.presets : []) {
    if (!p || !p.id) continue;
    const items = { ...DEFAULT_ITEMS };
    for (const k of ITEMS) if (typeof p.items?.[k] === 'boolean') items[k] = p.items[k];
    out.presets.push({
      id: String(p.id).slice(0, 64), name: String(p.name || p.id).slice(0, 60), theme: String(p.theme || 'classic'),
      scale: num(p.scale, 0.6, 2.5, 1), opacity: Math.round(num(p.opacity, 0, 100, 50)), monitor: Math.round(num(p.monitor, 0, 64, 0)),
      anchor: ANCHORS.includes(p.anchor) ? p.anchor : 'tl', x: Math.round(num(p.x, -10000, 10000, 16)), y: Math.round(num(p.y, -10000, 10000, 16)), items,
    });
  }
  if (!out.presets.length) out.presets = d.presets;
  if (!out.presets.some((p) => p.id === out.activePreset)) out.activePreset = out.presets[0].id;
  for (const r of Array.isArray(j.gameRules) ? j.gameRules : []) {
    const exe = String(r?.exe || '').trim().toLowerCase();
    if (exe && r.preset) out.gameRules.push({ exe, preset: String(r.preset) });
  }
  for (const [k, v] of Object.entries(j.general || {})) if (k in out.general && typeof v === typeof out.general[k]) out.general[k] = v;
  for (const k of ['keyToggle', 'keyMove', 'keyBench']) if (!validHotkey(out.general[k])) out.general[k] = d.general[k];
  return out;
}

function writeAtomic(file, text) {
  fs.mkdirSync(path.dirname(file), { recursive: true });
  const tmp = file + '.tmp';
  fs.writeFileSync(tmp, text);
  fs.renameSync(tmp, file);
}

function loadConfig() {
  try { return normalise(JSON.parse(fs.readFileSync(SETTINGS, 'utf8'))); } catch { return defaults(); }
}

function saveConfig(c) {
  const cfg = normalise(c);
  writeAtomic(SETTINGS, JSON.stringify(cfg, null, 2));
  if (isWin) ctl('reload');
  else { try { mangohud.apply(cfg, { mangoDir: MANGO_DIR, managedFile: MANAGED, benchDir: BENCH_DIR }); } catch (e) { console.error(e); } }
  return cfg;
}

// ---------- Windows: talk to the overlay through fjordpulse-ctl.exe ----------
function ctl(...args) {
  return new Promise((resolve) => {
    if (!isWin || !fs.existsSync(CTL)) return resolve({});
    execFile(CTL, args, { windowsHide: true, timeout: 20000 }, (err, stdout) => {
      try { resolve(JSON.parse(String(stdout).trim() || '{}')); } catch { resolve({}); }
    });
  });
}

// ---------- Linux: "overlay on" means MangoHud for every game ----------
const has = (cmd) => spawnSync('sh', ['-c', `command -v ${cmd}`], { stdio: 'ignore' }).status === 0;
const mangohudInstalled = () => has('mangohud') || ['/usr/share/vulkan/implicit_layer.d/MangoHud.x86_64.json', '/usr/lib/mangohud'].some((p) => fs.existsSync(p));
const globalEnabled = () => { try { return /^MANGOHUD=1$/m.test(fs.readFileSync(ENV_FILE, 'utf8')); } catch { return false; } };

let gpuName = null;
function linuxGpu() {
  if (gpuName !== null) return gpuName;
  gpuName = '';
  try {
    const out = spawnSync('lspci', [], { encoding: 'utf8', timeout: 3000 }).stdout || '';
    const lines = out.split('\n').filter((l) => /VGA|3D controller|Display controller/.test(l));
    const best = lines.find((l) => /Radeon RX|GeForce|Arc /.test(l)) || lines[0] || '';
    const m = best.match(/\[([^\]]*(Radeon|GeForce|Arc)[^\]]*)\]/);
    gpuName = m ? m[1] : best.split(': ').slice(1).join(': ');
  } catch {}
  return gpuName;
}

async function status() {
  if (isWin) {
    let s = {};
    try { s = JSON.parse(fs.readFileSync(STATUS, 'utf8')); } catch {}
    const c = await ctl('status');
    s.running = !!c.running;
    if (typeof c.autostartTask === 'boolean') s.autostartTask = c.autostartTask;
    return s;
  }
  return { running: globalEnabled(), mangohud: mangohudInstalled(), sensors: 'MangoHud', gpu: linuxGpu(), active: false };
}

async function monitors() {
  if (isWin) { const r = await ctl('monitors'); if (Array.isArray(r.monitors)) return r.monitors; }
  return [];
}

function linuxApps() {
  const found = new Map();
  const skip = new Set(['bash', 'zsh', 'fish', 'sh', 'systemd', 'dbus-daemon', 'pipewire', 'wireplumber', 'kwin_wayland', 'plasmashell', 'fjordpulse',
    'chromium', 'chrome', 'brave', 'firefox', 'steamwebhelper', 'xdg-desktop-portal', 'kded6', 'kded5', 'Xwayland', 'gnome-shell', 'sshd', 'electron']);
  const wine = new Set(['wineserver.exe', 'services.exe', 'explorer.exe', 'winedevice.exe', 'plugplay.exe', 'svchost.exe', 'rpcss.exe', 'steam.exe', 'conhost.exe', 'start.exe']);
  const uid = process.getuid();
  for (const d of fs.readdirSync('/proc')) {
    if (!/^\d+$/.test(d)) continue;
    try {
      if (fs.statSync(`/proc/${d}`).uid !== uid) continue;
      const first = fs.readFileSync(`/proc/${d}/cmdline`).toString().split('\0')[0];
      const exe = path.basename(first.replace(/\\/g, '/'));
      const low = exe.toLowerCase();
      if (!exe || skip.has(exe) || wine.has(low) || /^(kworker|Z:|C:)/.test(exe)) continue;
      if (!found.has(low)) found.set(low, exe);
    } catch {}
  }
  return [...found].sort().slice(0, 300).map(([exe, title]) => ({ exe, title }));
}

// ---------- benchmarks: Fjordpulse CSV (Windows) and MangoHud logs (Linux) ----------
function percentile(v, p) { if (!v.length) return 0; const s = [...v].sort((a, b) => a - b); return s[Math.min(s.length - 1, Math.max(0, Math.floor(p * (s.length - 1))))]; }

function parseBenchmark(file) {
  const text = fs.readFileSync(file, 'utf8');
  const lines = text.split(/\r?\n/);
  if (lines[0].startsWith('Fjordpulse benchmark')) {
    const row = { file: path.basename(file) };
    for (const l of lines.slice(1, 16)) {
      const i = l.indexOf(','); if (i < 0) continue;
      const k = l.slice(0, i), v = l.slice(i + 1);
      if (k === 'Game') row.game = v; else if (k === 'API') row.api = v; else if (k === 'Date') row.date = v;
      else if (k === 'Duration (s)') row.seconds = +v; else if (k === 'Average FPS') row.avg = +v;
      else if (k === '1% low FPS') row.low1 = +v; else if (k === '0.1% low FPS') row.low01 = +v; else if (k === 'GPU') row.gpu = v;
    }
    return row;
  }
  // MangoHud log: system info, then a header starting with "fps" that has a frametime column
  const hi = lines.findIndex((l) => /^fps,/.test(l) && l.split(',').includes('frametime'));
  if (hi < 0) return null;
  const col = lines[hi].split(',').indexOf('frametime');
  const ft = [];
  for (const l of lines.slice(hi + 1)) { const v = parseFloat(l.split(',')[col]); if (v > 0) ft.push(v); }
  if (ft.length < 3) return null;
  const total = ft.reduce((a, b) => a + b, 0) / 1000;
  const p99 = percentile(ft, 0.99), p999 = percentile(ft, 0.999);
  const stem = path.basename(file, '.csv');
  const parts = stem.split('_');
  const game = parts.length > 2 ? parts.slice(0, -2).join('_') : stem;
  const info = lines[0].startsWith('os,') ? Object.fromEntries(lines[0].split(',').map((k, i) => [k, (lines[1] || '').split(',')[i]])) : {};
  return { file: path.basename(file), game, api: '', date: new Date(fs.statSync(file).mtimeMs).toLocaleString('sv-SE'), seconds: total,
    avg: ft.length / total, low1: p99 ? 1000 / p99 : 0, low01: p999 ? 1000 / p999 : 0, gpu: info.gpu || '' };
}

function benchmarks() {
  const out = [];
  try {
    for (const f of fs.readdirSync(BENCH_DIR)) {
      if (!f.endsWith('.csv') || f.endsWith('_summary.csv')) continue;
      try { const r = parseBenchmark(path.join(BENCH_DIR, f)); if (r) out.push(r); } catch {}
    }
  } catch {}
  return out;
}
const safeName = (n) => typeof n === 'string' && n && !/[\\/:*?"<>|]/.test(n) && n !== '.' && n !== '..';

// ---------- updates (same approach as Runfjord) ----------
// Only ever asks GitHub for Fjordpulse's own latest release. Nothing is downloaded unless the user
// clicks "Update", and every download is checked against the SHA-256 checksum GitHub publishes.
function installKind() {
  if (!app.isPackaged) return 'dev';
  if (isWin) return 'windows';
  if (process.env.APPIMAGE) return 'appimage';
  if (app.getAppPath().startsWith('/opt/')) return 'pacman';
  return 'other';
}
const verParts = (v) => String(v || '').replace(/^v/, '').split(/[.-]/).slice(0, 3).map((n) => parseInt(n, 10) || 0);
function isNewer(a, b) { const x = verParts(a), y = verParts(b); for (let i = 0; i < 3; i++) if (x[i] !== y[i]) return x[i] > y[i]; return false; }

let lastRelease = null;
async function checkForUpdate() {
  const res = await net.fetch(`https://api.github.com/repos/${REPO}/releases/latest`, {
    headers: { Accept: 'application/vnd.github+json', 'User-Agent': `Fjordpulse/${app.getVersion()}` },
  });
  if (!res.ok) throw new Error(`GitHub answered ${res.status}`);
  const r = await res.json();
  const latest = String(r.tag_name || '').replace(/^v/, '');
  const kind = installKind();
  const want = kind === 'windows' ? /^Fjordpulse-Windows-Setup-.*\.exe$/i : kind === 'appimage' ? /^Fjordpulse-.*x86_64\.AppImage$/i : kind === 'pacman' ? /x86_64\.pkg\.tar\.(xz|zst)$/i : null;
  const asset = want ? (r.assets || []).find((a) => want.test(a.name)) : null;
  lastRelease = { latest, asset: asset ? { name: asset.name, url: asset.browser_download_url, size: asset.size, digest: asset.digest || '' } : null };
  return { current: app.getVersion(), latest, newer: isNewer(latest, app.getVersion()), kind, url: r.html_url || RELEASES_URL,
    canInstall: !!(asset && /^sha256:[0-9a-f]{64}$/.test(asset.digest || '')), command: kind === 'pacman' ? PACMAN_CMD : '' };
}

async function downloadVerified(asset, dest, sender) {
  const res = await net.fetch(asset.url, { headers: { 'User-Agent': `Fjordpulse/${app.getVersion()}` } });
  if (!res.ok || !res.body) throw new Error(`Download failed (${res.status})`);
  const hash = crypto.createHash('sha256');
  const out = fs.createWriteStream(dest);
  let got = 0, last = 0;
  const reader = res.body.getReader();
  try {
    for (;;) {
      const { done, value } = await reader.read();
      if (done) break;
      const buf = Buffer.from(value);
      hash.update(buf); got += buf.length;
      if (!out.write(buf)) await new Promise((r) => out.once('drain', r));
      const now = Date.now();
      if (now - last > 200) { last = now; sender.send('update:progress', asset.size ? got / asset.size : 0); }
    }
  } finally { await new Promise((r) => out.end(r)); }
  if ('sha256:' + hash.digest('hex') !== asset.digest) { try { fs.unlinkSync(dest); } catch {} throw new Error('The download did not match GitHub’s checksum, so it was not used.'); }
  sender.send('update:progress', 1);
}

async function installUpdate(sender) {
  const kind = installKind(), a = lastRelease?.asset;
  if (!a || !/^sha256:[0-9a-f]{64}$/.test(a.digest)) throw new Error('No verified download for this kind of install.');
  if (kind === 'windows') {
    const dest = path.join(os.tmpdir(), a.name.replace(/[^\w.-]/g, '_'));
    await downloadVerified(a, dest, sender);
    // The installer asks Windows for admin rights itself and closes Fjordpulse while it updates.
    const err = await shell.openPath(dest);
    if (err) throw new Error(err);
    setTimeout(() => app.quit(), 600);
    return true;
  }
  if (kind === 'appimage') {
    const target = process.env.APPIMAGE, tmp = target + '.download';
    await downloadVerified(a, tmp, sender);
    fs.chmodSync(tmp, 0o755); fs.renameSync(tmp, target);
    app.relaunch({ execPath: target, args: [] }); setTimeout(() => app.exit(0), 300);
    return true;
  }
  if (kind === 'pacman') {
    // pacman owns the files, so pacman does the update; pkexec shows the system's password window.
    if (!has('pkexec')) throw new Error('pkexec was not found. Use the command instead.');
    const dest = path.join(os.tmpdir(), `fjordpulse-update-${Date.now()}.pkg.tar.xz`);
    await downloadVerified(a, dest, sender);
    const code = await new Promise((resolve) => {
      const p = spawn('pkexec', ['pacman', '-U', '--noconfirm', dest], { stdio: 'ignore' });
      p.on('error', () => resolve(-1)); p.on('exit', (c) => resolve(c));
    });
    try { fs.unlinkSync(dest); } catch {}
    if (code !== 0) throw new Error(code === 126 || code === 127 ? 'The password window was closed, so nothing was changed.' : `pacman stopped with code ${code}.`);
    app.relaunch(); setTimeout(() => app.exit(0), 300);
    return true;
  }
  throw new Error('This install can’t update itself.');
}

// ---------- the API the window uses ----------
let win = null;
const routes = {
  async state() {
    return { config: loadConfig(), status: await status(), monitors: await monitors(), version: app.getVersion(),
      platform: isWin ? 'windows' : 'linux', benchDir: BENCH_DIR, pacmanCommand: PACMAN_CMD };
  },
  async status() { return { status: await status() }; },
  async config(body) { saveConfig(body); return { ok: true }; },
  async 'overlay/start'() {
    if (isWin) return ctl('start');
    if (!mangohudInstalled()) return { ok: false, error: 'mangohud' };
    writeAtomic(ENV_FILE, `${mangohud.HEADER}\n# Turns on MangoHud (the Fjordpulse overlay) for all Vulkan and OpenGL games.\nMANGOHUD=1\n`);
    saveConfig(loadConfig());
    return { ok: true, relogin: true };
  },
  async 'overlay/stop'() {
    if (isWin) return ctl('stop');
    try { fs.unlinkSync(ENV_FILE); } catch {}
    return { ok: true, relogin: true };
  },
  async 'overlay/move'(body) { return isWin ? ctl('move', body.on ? 'on' : 'off') : { ok: false }; },
  async apps() { return isWin ? ctl('apps') : { apps: linuxApps() }; },
  async pickexe() {
    const r = await dialog.showOpenDialog(win, { title: 'Choose the game', properties: ['openFile'],
      filters: isWin ? [{ name: 'Games', extensions: ['exe'] }] : [] });
    if (r.canceled || !r.filePaths[0]) return { ok: false };
    return { ok: true, exe: path.basename(r.filePaths[0]).toLowerCase() };
  },
  async benchmarks() { return { items: benchmarks() }; },
  async open(body) {
    if (body.what === 'benchmarks') { fs.mkdirSync(BENCH_DIR, { recursive: true }); await shell.openPath(BENCH_DIR); }
    else if (body.what === 'benchmark' && safeName(body.file)) shell.showItemInFolder(path.join(BENCH_DIR, body.file));
    else if (body.what === 'releases') shell.openExternal(RELEASES_URL);
    else if (body.what === 'github') shell.openExternal(`https://github.com/${REPO}`);
    return { ok: true };
  },
  async 'benchmark/delete'(body) {
    if (!safeName(body.file)) return { ok: false };
    try { fs.unlinkSync(path.join(BENCH_DIR, body.file)); return { ok: true }; } catch { return { ok: false }; }
  },
  async update() { try { return { ok: true, ...(await checkForUpdate()) }; } catch (e) { return { ok: false, error: String(e.message || e) }; } },
  async 'update/install'(_b, sender) { try { return { ok: await installUpdate(sender) }; } catch (e) { return { ok: false, error: String(e.message || e) }; } },
};

ipcMain.handle('api', async (e, route, body) => {
  const fn = routes[route];
  if (!fn) throw new Error('Unknown request');
  return fn(body && typeof body === 'object' ? body : {}, e.sender);
});

// ---------- window ----------
function createWindow() {
  win = new BrowserWindow({
    width: 1220, height: 820, minWidth: 900, minHeight: 600,
    backgroundColor: '#0d0f15',
    title: 'Fjordpulse',
    icon: path.join(__dirname, 'build', 'icons', isWin ? '256x256.png' : '512x512.png'),
    autoHideMenuBar: true,
    webPreferences: { preload: path.join(__dirname, 'preload.js'), contextIsolation: true, nodeIntegration: false, sandbox: true },
  });
  Menu.setApplicationMenu(null);
  win.loadFile(path.join(__dirname, 'renderer', 'index.html'));
  win.webContents.setWindowOpenHandler(({ url }) => { if (/^https:\/\//.test(url)) shell.openExternal(url); return { action: 'deny' }; });
  win.webContents.on('will-navigate', (e) => e.preventDefault());
}

if (!app.requestSingleInstanceLock()) {
  app.quit();
} else {
  app.on('second-instance', () => { if (win) { if (win.isMinimized()) win.restore(); win.focus(); } });
  app.whenReady().then(() => {
    if (!fs.existsSync(SETTINGS)) saveConfig(defaults());
    else if (!isWin) saveConfig(loadConfig()); // keep MangoHud config in step after updates
    createWindow();
  });
  // Closing the window ends the app completely. The overlay is a separate program and keeps running.
  app.on('window-all-closed', () => app.quit());
}
