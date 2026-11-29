// Small built-in web server for the live preview page. Handles one short request at a time,
// which is plenty for a few people watching on the local network.

#include "web.h"

#include <arpa/inet.h>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <chrono>
#include <map>
#include <netinet/in.h>
#include <poll.h>
#include <string>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

static const char kPage[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Matrix display preview</title>
<style>
  :root { color-scheme: dark; --fg: #9fd89f; --dim: #5d8a5d; --line: #1c2a1c; --panel: #0a0f0a; }
  html, body { margin: 0; min-height: 100%; background: #050705; color: var(--fg);
    font: 14px/1.4 ui-monospace, SFMono-Regular, Menlo, Consolas, monospace; }
  main { display: flex; flex-direction: column; align-items: center; gap: 14px;
    padding: 24px 16px 40px; box-sizing: border-box; }
  .frame { padding: 10px; background: #000; border-radius: 6px;
    box-shadow: 0 0 0 1px var(--line), 0 10px 40px rgba(0,0,0,.6); max-width: 100%; box-sizing: border-box; }
  canvas { display: block; max-width: 100%; height: auto; }
  .status { display: flex; gap: 18px; font-size: 12px; color: var(--dim); }
  .dot { display: inline-block; width: 8px; height: 8px; border-radius: 50%; background: #3a3a3a;
    margin-right: 6px; }
  .live .dot { background: #3f3; box-shadow: 0 0 6px #3f3; }
  .down .dot { background: #c33; }
  section { width: min(100%, 640px); background: var(--panel); border: 1px solid var(--line);
    border-radius: 8px; padding: 16px 18px; box-sizing: border-box; }
  h2 { margin: 0 0 12px; font-size: 13px; font-weight: 600; letter-spacing: .08em;
    text-transform: uppercase; color: var(--dim); }
  .colors { display: grid; grid-template-columns: repeat(auto-fit, minmax(270px, 1fr)); gap: 8px 20px; }
  .row { display: grid; grid-template-columns: 38px 1fr 76px; align-items: center; gap: 10px; }
  .row label { cursor: pointer; }
  .row small { display: block; color: var(--dim); font-size: 11px; }
  .row.changed label::after { content: " *"; color: #e0c060; }
  input[type=color] { width: 38px; height: 30px; padding: 0; border: 1px solid var(--line);
    border-radius: 5px; background: none; cursor: pointer; }
  input[type=text] { width: 100%; box-sizing: border-box; background: #000; color: var(--fg);
    border: 1px solid var(--line); border-radius: 5px; padding: 5px 6px; font: inherit; }
  input[type=text].bad { border-color: #c33; }
  .buttons { display: flex; flex-wrap: wrap; gap: 8px; margin-top: 16px; }
  button { background: #102010; color: var(--fg); border: 1px solid #2a4a2a; border-radius: 5px;
    padding: 7px 12px; font: inherit; cursor: pointer; }
  button:hover { background: #183018; }
  button:disabled { opacity: .5; cursor: default; }
  .lock { display: flex; flex-wrap: wrap; align-items: center; gap: 8px; margin-bottom: 14px;
    padding: 10px 12px; background: #000; border: 1px solid var(--line); border-radius: 6px; font-size: 13px; }
  .lock .who { flex: 1 1 200px; color: var(--dim); }
  .lock.open .who { color: var(--fg); }
  .lock input[type=password] { flex: 0 1 180px; background: #050705; color: var(--fg); border: 1px solid var(--line);
    border-radius: 5px; padding: 6px 8px; font: inherit; }
  .locked .colors { opacity: .55; }
  .flags { margin-top: 16px; }
  .flags p, .flags li { margin: 0 0 6px; color: var(--dim); font-size: 12px; }
  .flags ol { margin: 10px 0 0; padding-left: 20px; }
  .flags code { color: var(--fg); }
  .flags pre { margin: 0; padding: 8px 10px; background: #000; border: 1px solid var(--line);
    border-radius: 5px; white-space: pre-wrap; word-break: break-all; min-height: 1.4em; }
  .flags .copy { margin-top: 8px; }
  #msg { margin-top: 10px; min-height: 1.2em; font-size: 12px; color: var(--dim); }
  #msg.err { color: #e66; }
</style>
</head>
<body>
<main>
  <div class="frame"><canvas id="led" aria-label="Live copy of the LED matrix display"></canvas></div>
  <div class="status">
    <span id="state"><span class="dot"></span><span id="stateText">Connecting</span></span>
    <span id="size"></span>
    <span id="fps"></span>
  </div>

  <section id="controls" class="locked">
    <h2>Colors</h2>
    <form class="lock" id="lock">
      <span class="who" id="lockText">Checking...</span>
      <input type="password" id="password" placeholder="Password" autocomplete="current-password" hidden>
      <button type="submit" id="unlock" hidden>Unlock</button>
      <button type="button" id="logout" hidden>Lock</button>
    </form>
    <div class="colors" id="colors"></div>
    <div class="buttons">
      <button id="test" disabled>Show test plane (20 s)</button>
      <button id="startup" disabled>Reset to startup colors</button>
      <button id="defaults" disabled>Built-in defaults</button>
      <button id="showCli">Show command-line options</button>
    </div>
    <div id="msg"></div>
    <div class="flags" id="cli" hidden>
      <p>Changes made here last until the tracker restarts. To keep the colors shown above:</p>
      <pre id="flags"></pre>
      <button class="copy" id="copy">Copy</button>
      <ol>
        <li>Log in to the Pi: <code>ssh <span id="sshHost"></span></code></li>
        <li>Open the service file: <code>sudo nano /etc/systemd/system/falling-code-tracker.service</code></li>
        <li>On the <code>ExecStart</code> line, delete any <code>--...-color</code> options already there, then add the options above to the end of the line.</li>
        <li>Save, then apply: <code>sudo systemctl daemon-reload &amp;&amp; sudo systemctl restart falling-code-tracker</code></li>
      </ol>
    </div>
  </section>
</main>
<script>
// ---- Live display ----
const led = document.getElementById('led');
const ctx = led.getContext('2d');
const stateEl = document.getElementById('state');
const stateText = document.getElementById('stateText');
const sizeEl = document.getElementById('size');
const fpsEl = document.getElementById('fps');

const small = document.createElement('canvas');   // one canvas pixel per LED
const sctx = small.getContext('2d');
let mask = null, w = 0, h = 0, cell = 0, image = null;

function layout() {
  if (!w) return;
  const room = Math.min(window.innerWidth - 52, 1400);
  const css = Math.max(2, Math.floor(room / w));
  const dpr = window.devicePixelRatio || 1;
  cell = Math.max(2, Math.round(css * dpr));
  led.width = w * cell; led.height = h * cell;
  led.style.width = (w * css) + 'px';
  // Black sheet with a round hole for each LED.
  mask = document.createElement('canvas');
  mask.width = led.width; mask.height = led.height;
  const m = mask.getContext('2d');
  m.fillStyle = '#000'; m.fillRect(0, 0, mask.width, mask.height);
  m.globalCompositeOperation = 'destination-out';
  const r = cell * 0.42;
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    m.beginPath(); m.arc((x + .5) * cell, (y + .5) * cell, r, 0, Math.PI * 2); m.fill();
  }
}
window.addEventListener('resize', layout);

function draw() {
  ctx.globalCompositeOperation = 'source-over';
  ctx.fillStyle = '#0c110c';                       // unlit LEDs
  ctx.fillRect(0, 0, led.width, led.height);
  ctx.imageSmoothingEnabled = false;
  ctx.globalCompositeOperation = 'lighter';
  ctx.drawImage(small, 0, 0, led.width, led.height);
  ctx.globalCompositeOperation = 'source-over';
  ctx.drawImage(mask, 0, 0);
  ctx.globalCompositeOperation = 'lighter';         // soft glow over the gaps
  ctx.globalAlpha = 0.35;
  ctx.imageSmoothingEnabled = true;
  ctx.filter = 'blur(' + Math.round(cell * 0.6) + 'px)';
  ctx.drawImage(small, 0, 0, led.width, led.height);
  ctx.filter = 'none';
  ctx.globalAlpha = 1;
}

function setState(cls, text) { stateEl.className = cls; stateText.textContent = text; }

let frames = 0, lastFps = performance.now();
async function frameLoop() {
  for (;;) {
    const started = performance.now();
    try {
      const res = await fetch('frame', { cache: 'no-store' });
      if (!res.ok) throw new Error(res.status);
      const buf = new Uint8Array(await res.arrayBuffer());
      const fw = buf[0] | buf[1] << 8, fh = buf[2] | buf[3] << 8;
      if (fw && fh && buf.length >= 4 + fw * fh * 3) {
        if (fw !== w || fh !== h) {
          w = fw; h = fh; small.width = w; small.height = h;
          image = sctx.createImageData(w, h);
          sizeEl.textContent = w + ' x ' + h;
          layout();
        }
        const d = image.data;
        for (let i = 0, j = 4; i < w * h; i++, j += 3) {
          d[i * 4] = buf[j]; d[i * 4 + 1] = buf[j + 1]; d[i * 4 + 2] = buf[j + 2]; d[i * 4 + 3] = 255;
        }
        sctx.putImageData(image, 0, 0);
        draw();
        frames++;
        setState('live', 'Live');
      } else {
        setState('', 'Waiting for the first frame');
      }
    } catch (e) {
      setState('down', 'Display not reachable, retrying');
      await new Promise(r => setTimeout(r, 2000));
    }
    const now = performance.now();
    if (now - lastFps > 1000) {
      fpsEl.textContent = Math.round(frames * 1000 / (now - lastFps)) + ' fps';
      frames = 0; lastFps = now;
    }
    // The display draws about 20 frames a second; don't ask faster than that.
    const wait = 50 - (performance.now() - started);
    if (wait > 0) await new Promise(r => setTimeout(r, wait));
  }
}
frameLoop();

// ---- Color controls ----
const controlsEl = document.getElementById('controls');
const colorsEl = document.getElementById('colors');
const msgEl = document.getElementById('msg');
const flagsEl = document.getElementById('flags');
const lockText = document.getElementById('lockText');
const passwordEl = document.getElementById('password');
const unlockBtn = document.getElementById('unlock');
const logoutBtn = document.getElementById('logout');
const testBtn = document.getElementById('test');
const editButtons = [testBtn, document.getElementById('startup'), document.getElementById('defaults')];
let settings = null;            // Last answer from the server
const rows = {};                // key -> {row, picker, text}
let pending = null, sending = false, lastEdit = 0, testUntil = 0;
document.getElementById('sshHost').textContent = '<your-user>@' + location.hostname;

function message(text, isError) { msgEl.textContent = text || ''; msgEl.className = isError ? 'err' : ''; }
const post = (path, body) => fetch(path, { method: 'POST', body: body || '',
  headers: { 'Content-Type': 'application/x-www-form-urlencoded', 'X-Preview': '1' } });

function buildRows(fields) {
  for (const f of fields) {
    const row = document.createElement('div');
    row.className = 'row';
    const picker = document.createElement('input');
    picker.type = 'color'; picker.id = 'c-' + f.key; picker.disabled = true;
    const label = document.createElement('label');
    label.htmlFor = picker.id;
    label.textContent = f.description;
    const flag = document.createElement('small');
    flag.textContent = f.flag;
    const name = document.createElement('div');
    name.append(label, flag);
    const text = document.createElement('input');
    text.type = 'text'; text.maxLength = 7; text.spellcheck = false; text.disabled = true;
    text.setAttribute('aria-label', f.description + ' hex color');
    row.append(picker, name, text);
    colorsEl.append(row);
    rows[f.key] = { row, picker, text };
    picker.addEventListener('input', () => { text.value = picker.value.slice(1); text.classList.remove('bad'); send({ [f.key]: picker.value.slice(1) }); });
    text.addEventListener('input', () => {
      const v = text.value.trim().replace(/^#/, '');
      const ok = /^[0-9a-fA-F]{6}$/.test(v);
      text.classList.toggle('bad', !ok);
      if (ok) { picker.value = '#' + v.toLowerCase(); send({ [f.key]: v }); }
    });
  }
}

function showLock(s) {
  const can = s.canEdit;
  controlsEl.classList.toggle('locked', !can);
  document.getElementById('lock').classList.toggle('open', can);
  if (!s.passwordSet) lockText.textContent = 'View only. Changes are turned off because no password is set up on the Pi.';
  else if (can) lockText.textContent = 'Unlocked: changes show on the panels right away.';
  else lockText.textContent = 'Enter the password to change colors.';
  passwordEl.hidden = unlockBtn.hidden = !s.passwordSet || can;
  logoutBtn.hidden = !can;
  for (const k in rows) rows[k].picker.disabled = rows[k].text.disabled = !can;
  for (const b of editButtons) b.disabled = !can;
  if (Date.now() < testUntil) testBtn.disabled = true;
}

function show(s, force) {
  settings = s;
  if (!colorsEl.children.length) buildRows(s.fields);
  for (const f of s.fields) {
    const r = rows[f.key], v = s.colors[f.key];
    if (force || document.activeElement !== r.text) r.text.value = v;
    if (force || document.activeElement !== r.picker) r.picker.value = '#' + v;
    r.text.classList.remove('bad');
    r.row.classList.toggle('changed', v !== s.startup[f.key]);
  }
  const flags = s.fields.filter(f => s.colors[f.key] !== s.defaults[f.key])
                        .map(f => f.flag + ' ' + s.colors[f.key]);
  flagsEl.textContent = flags.length ? flags.join(' ') : '(none: these are the built-in defaults, so no color options are needed)';
  showLock(s);
}

// Answers that mean the login is missing or has run out.
async function handleRefusal(res) {
  let error = 'Change refused';
  try { error = (await res.json()).error || error; } catch (e) { }
  if (res.status === 401 && settings) { settings.canEdit = false; showLock(settings); }
  message(error, true);
}

// Sends changes as they happen, but never more than one request at a time.
function send(changes) {
  lastEdit = Date.now();
  pending = Object.assign(pending || {}, changes);
  if (!sending) flush();
}
async function flush() {
  sending = true;
  while (pending) {
    const body = new URLSearchParams(pending).toString();
    pending = null;
    try {
      const res = await post('settings', body);
      if (!res.ok) { pending = null; await handleRefusal(res); continue; }
      const answer = await res.json();
      if (!pending) show(answer);
      message('');
    } catch (e) { message('Could not reach the display', true); }
  }
  sending = false;
}

function setAll(which) {
  if (!settings) return;
  const changes = {};
  for (const f of settings.fields) changes[f.key] = settings[which][f.key];
  send(changes);
  setTimeout(() => settings && show(settings, true), 300);
}
document.getElementById('startup').onclick = () => setAll('startup');
document.getElementById('defaults').onclick = () => setAll('defaults');

testBtn.onclick = async () => {
  testBtn.disabled = true;
  try {
    const res = await post('test-plane');
    if (!res.ok) { await handleRefusal(res); testBtn.disabled = !(settings && settings.canEdit); return; }
    testUntil = Date.now() + 20000;
    message('Test plane on the display for 20 seconds');
    setTimeout(() => { message(''); if (settings) showLock(settings); }, 20000);
  } catch (err) { message('Could not reach the display', true); testBtn.disabled = false; }
};

document.getElementById('lock').onsubmit = async (e) => {
  e.preventDefault();
  unlockBtn.disabled = true;
  try {
    const res = await post('login', new URLSearchParams({ password: passwordEl.value }).toString());
    if (!res.ok) { await handleRefusal(res); passwordEl.select(); return; }
    passwordEl.value = '';
    message('');
    show(await res.json());
  } catch (err) { message('Could not reach the display', true); }
  finally { unlockBtn.disabled = false; }
};
logoutBtn.onclick = async () => {
  try { const res = await post('logout'); if (res.ok) show(await res.json()); } catch (e) { }
};

document.getElementById('showCli').onclick = (e) => {
  const cli = document.getElementById('cli');
  cli.hidden = !cli.hidden;
  e.currentTarget.textContent = cli.hidden ? 'Show command-line options' : 'Hide command-line options';
};

document.getElementById('copy').onclick = async () => {
  try { await navigator.clipboard.writeText(flagsEl.textContent); message('Copied'); }
  catch (e) {   // Clipboard needs https on most browsers; select the text instead.
    const range = document.createRange(); range.selectNodeContents(flagsEl);
    const sel = getSelection(); sel.removeAllRanges(); sel.addRange(range);
    message('Selected; press Ctrl+C or Cmd+C to copy');
  }
};

// Load the colors, then check every few seconds for changes made from another browser.
async function poll() {
  if (!sending && Date.now() - lastEdit > 2000) {
    try {
      const res = await fetch('settings', { cache: 'no-store' });
      if (res.ok) show(await res.json());
    } catch (e) { }
  }
  setTimeout(poll, settings ? 3000 : 1000);
}
poll();
</script>
</body>
</html>
)HTML";

static bool sendAll(int fd, const char *data, size_t len) {
    while (len > 0) {
        ssize_t n = send(fd, data, len, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        data += n;
        len -= static_cast<size_t>(n);
    }
    return true;
}

static void respond(int fd, const char *status, const char *type, const std::string &body,
                    const std::string &extraHeaders = "") {
    std::string head = std::string("HTTP/1.1 ") + status + "\r\n" + extraHeaders +
        "Content-Type: " + type + "\r\n"
        "Content-Length: " + std::to_string(body.size()) + "\r\n"
        "Cache-Control: no-store\r\n"
        "Connection: close\r\n\r\n";
    if (sendAll(fd, head.data(), head.size())) sendAll(fd, body.data(), body.size());
}

static void respondError(int fd, const char *status, const std::string &error) {
    respond(fd, status, "application/json", "{\"error\":\"" + error + "\"}");
}

static std::string lower(std::string s) {
    for (auto &c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return s;
}

// Value of a request header (name in lower case), or "" if missing.
static std::string header(const std::string &head, const std::string &name) {
    std::string h = lower(head);
    size_t pos = h.find("\r\n" + name + ":");
    if (pos == std::string::npos) return "";
    size_t start = pos + 3 + name.size();
    size_t end = head.find("\r\n", start);
    std::string v = head.substr(start, end - start);
    size_t a = v.find_first_not_of(" \t"), b = v.find_last_not_of(" \t");
    return a == std::string::npos ? "" : v.substr(a, b - a + 1);
}

static std::string urlDecode(const std::string &s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '+') out += ' ';
        else if (s[i] == '%' && i + 2 < s.size() && isxdigit(static_cast<unsigned char>(s[i + 1])) &&
                 isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            out += static_cast<char>(strtol(s.substr(i + 1, 2).c_str(), nullptr, 16));
            i += 2;
        } else out += s[i];
    }
    return out;
}

static std::map<std::string, std::string> parseForm(const std::string &body) {
    std::map<std::string, std::string> form;
    size_t start = 0;
    while (start <= body.size()) {
        size_t amp = body.find('&', start);
        std::string pair = body.substr(start, amp == std::string::npos ? std::string::npos : amp - start);
        size_t eq = pair.find('=');
        if (!pair.empty()) {
            if (eq == std::string::npos) form[urlDecode(pair)] = "";
            else form[urlDecode(pair.substr(0, eq))] = urlDecode(pair.substr(eq + 1));
        }
        if (amp == std::string::npos) break;
        start = amp + 1;
    }
    return form;
}

static std::string colorsJson(const Colors &c) {
    int n;
    const ColorField *fields = colorFields(n);
    std::string j = "{";
    for (int i = 0; i < n; ++i)
        j += std::string(i ? "," : "") + "\"" + fields[i].key + "\":\"" + toHex(c.*(fields[i].member)) + "\"";
    return j + "}";
}

static std::string settingsJson(ColorStore &store, bool passwordSet, bool canEdit) {
    int n;
    const ColorField *fields = colorFields(n);
    std::string j = "{\"fields\":[";
    for (int i = 0; i < n; ++i)
        j += std::string(i ? "," : "") + "{\"key\":\"" + fields[i].key + "\",\"flag\":\"" + fields[i].flag +
             "\",\"description\":\"" + fields[i].description + "\"}";
    j += "],\"colors\":" + colorsJson(store.get());
    j += ",\"startup\":" + colorsJson(store.startup);
    j += ",\"defaults\":" + colorsJson(Colors());
    j += std::string(",\"passwordSet\":") + (passwordSet ? "true" : "false");
    j += std::string(",\"canEdit\":") + (canEdit ? "true" : "false");
    return j + "}";
}

// Applies form fields like rain=ff0000. All or nothing: any bad value changes nothing.
static bool applyColors(ColorStore &store, const std::map<std::string, std::string> &form, std::string &error) {
    int n;
    const ColorField *fields = colorFields(n);
    Colors c = store.get();
    for (const auto &kv : form) {
        const ColorField *f = nullptr;
        for (int i = 0; i < n; ++i)
            if (kv.first == fields[i].key) f = &fields[i];
        if (!f) { error = "Unknown setting"; return false; }
        if (!parseHexColor(kv.second, c.*(f->member))) { error = "Colors must be 6 hex digits, like 00ff00"; return false; }
    }
    store.set(c);
    return true;
}

// ---- Logins ----
// After the right password the browser gets a random session cookie. Sessions live in memory
// only, so restarting the tracker logs everyone out.

static const char kCookie[] = "fct_session";
static const double kSessionSec = 12 * 3600;   // A login lasts this long
static const size_t kMaxSessions = 20;
static const int kMaxFailures = 5;             // Wrong passwords in a row before a pause
static const double kLockoutSec = 60;

struct Logins {
    std::map<std::string, double> sessions;    // token -> expiry time
    int failures = 0;
    double lockedUntil = 0;
};

static double secondsNow() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

static std::string randomToken() {
    unsigned char bytes[24];
    size_t got = 0;
    while (got < sizeof(bytes)) {
        ssize_t n = getrandom(bytes + got, sizeof(bytes) - got, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return "";
        got += static_cast<size_t>(n);
    }
    std::string t;
    char hex[3];
    for (unsigned char b : bytes) { snprintf(hex, sizeof(hex), "%02x", b); t += hex; }
    return t;
}

// Compares without stopping at the first difference, so timing doesn't give the password away.
static bool sameSecret(const std::string &a, const std::string &b) {
    unsigned char diff = a.size() == b.size() ? 0 : 1;
    for (size_t i = 0; i < a.size() && i < b.size(); ++i)
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    return diff == 0 && !a.empty();
}

static std::string cookieValue(const std::string &head, const std::string &name) {
    std::string all = header(head, "cookie");
    size_t pos = 0;
    while (pos < all.size()) {
        size_t end = all.find(';', pos);
        std::string part = all.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
        size_t a = part.find_first_not_of(' ');
        if (a != std::string::npos) part = part.substr(a);
        if (part.compare(0, name.size() + 1, name + "=") == 0) return part.substr(name.size() + 1);
        if (end == std::string::npos) break;
        pos = end + 1;
    }
    return "";
}

static bool loggedIn(Logins &logins, const std::string &head, double now) {
    for (auto it = logins.sessions.begin(); it != logins.sessions.end();)
        it = it->second < now ? logins.sessions.erase(it) : std::next(it);
    std::string token = cookieValue(head, kCookie);
    if (token.empty()) return false;
    for (const auto &s : logins.sessions)
        if (sameSecret(s.first, token)) return true;
    return false;
}

static void handle(int fd, WebContext &ctx, Logins &logins) {
    // Read the headers, then the body if there is one (small requests only).
    std::string req;
    char buf[1024];
    size_t headEnd;
    while ((headEnd = req.find("\r\n\r\n")) == std::string::npos) {
        if (req.size() > 8192) return;
        ssize_t n = recv(fd, buf, sizeof(buf), 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return;
        req.append(buf, static_cast<size_t>(n));
    }
    std::string head = req.substr(0, headEnd + 2);   // Keep the last \r\n so header() can find every line
    std::string body = req.substr(headEnd + 4);
    long length = atol(header(head, "content-length").c_str());
    if (length < 0 || length > 4096) { respondError(fd, "413 Payload Too Large", "Request too large"); return; }
    while (static_cast<long>(body.size()) < length) {
        ssize_t n = recv(fd, buf, sizeof(buf), 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return;
        body.append(buf, static_cast<size_t>(n));
    }
    body.resize(static_cast<size_t>(length));

    size_t sp1 = head.find(' ');
    size_t sp2 = sp1 == std::string::npos ? sp1 : head.find(' ', sp1 + 1);
    if (sp2 == std::string::npos) return;
    std::string method = head.substr(0, sp1);
    std::string path = head.substr(sp1 + 1, sp2 - sp1 - 1);
    size_t q = path.find('?');
    if (q != std::string::npos) path.resize(q);

    const double now = secondsNow();
    const bool passwordSet = !ctx.password.empty();
    const bool canEdit = passwordSet && loggedIn(logins, head, now);

    if (method == "POST") {
        // Browsers can't add this header to a request from another site without asking this
        // server first (which it never allows), so only this page can change things.
        if (header(head, "x-preview") != "1") { respondError(fd, "403 Forbidden", "Missing X-Preview header"); return; }

        if (path == "/login") {
            if (!passwordSet) { respondError(fd, "403 Forbidden", "Changes are turned off: no password is set up on the Pi"); return; }
            if (now < logins.lockedUntil) {
                respondError(fd, "429 Too Many Requests", "Too many wrong passwords. Try again in a minute.");
                return;
            }
            if (!sameSecret(parseForm(body)["password"], ctx.password)) {
                if (++logins.failures >= kMaxFailures) {
                    logins.failures = 0;
                    logins.lockedUntil = now + kLockoutSec;
                    std::cerr << "Preview page: too many wrong passwords; logins paused for a minute" << std::endl;
                }
                respondError(fd, "401 Unauthorized", "Wrong password");
                return;
            }
            logins.failures = 0;
            std::string token = randomToken();
            if (token.empty()) { respondError(fd, "500 Internal Server Error", "Could not start a session"); return; }
            if (logins.sessions.size() >= kMaxSessions) {   // Drop the one that runs out first
                auto oldest = logins.sessions.begin();
                for (auto it = logins.sessions.begin(); it != logins.sessions.end(); ++it)
                    if (it->second < oldest->second) oldest = it;
                logins.sessions.erase(oldest);
            }
            logins.sessions[token] = now + kSessionSec;
            std::string cookie = std::string("Set-Cookie: ") + kCookie + "=" + token +
                "; Path=/; Max-Age=" + std::to_string(static_cast<int>(kSessionSec)) + "; HttpOnly; SameSite=Strict\r\n";
            respond(fd, "200 OK", "application/json", settingsJson(ctx.colors, true, true), cookie);
            return;
        }
        if (path == "/logout") {
            std::string token = cookieValue(head, kCookie);
            for (auto it = logins.sessions.begin(); it != logins.sessions.end(); ++it)
                if (sameSecret(it->first, token)) { logins.sessions.erase(it); break; }
            std::string cookie = std::string("Set-Cookie: ") + kCookie + "=; Path=/; Max-Age=0; HttpOnly; SameSite=Strict\r\n";
            respond(fd, "200 OK", "application/json", settingsJson(ctx.colors, passwordSet, false), cookie);
            return;
        }

        // Everything else changes the display and needs a login.
        if (!passwordSet) { respondError(fd, "403 Forbidden", "Changes are turned off: no password is set up on the Pi"); return; }
        if (!canEdit) { respondError(fd, "401 Unauthorized", "Locked: enter the password to make changes"); return; }
        if (path == "/settings") {
            std::string error;
            if (applyColors(ctx.colors, parseForm(body), error))
                respond(fd, "200 OK", "application/json", settingsJson(ctx.colors, true, true));
            else
                respondError(fd, "400 Bad Request", error);
        } else if (path == "/test-plane") {
            ctx.testPlaneWanted = true;
            respond(fd, "200 OK", "application/json", "{}");
        } else {
            respondError(fd, "404 Not Found", "Not found");
        }
        return;
    }
    if (method != "GET") {
        respond(fd, "405 Method Not Allowed", "text/plain", "Only GET and POST are supported\n");
    } else if (path == "/" || path == "/index.html") {
        respond(fd, "200 OK", "text/html; charset=utf-8", std::string(kPage, sizeof(kPage) - 1));
    } else if (path == "/frame") {
        std::string out;
        {
            std::lock_guard<std::mutex> g(ctx.frames.lock);
            out.reserve(4 + ctx.frames.pixels.size());
            out.push_back(static_cast<char>(ctx.frames.width & 0xff));
            out.push_back(static_cast<char>(ctx.frames.width >> 8));
            out.push_back(static_cast<char>(ctx.frames.height & 0xff));
            out.push_back(static_cast<char>(ctx.frames.height >> 8));
            out.append(reinterpret_cast<const char *>(ctx.frames.pixels.data()), ctx.frames.pixels.size());
        }
        respond(fd, "200 OK", "application/octet-stream", out);
    } else if (path == "/settings") {
        respond(fd, "200 OK", "application/json", settingsJson(ctx.colors, passwordSet, canEdit));
    } else {
        respond(fd, "404 Not Found", "text/plain", "Not found\n");
    }
}

bool runWebServer(int port, WebContext ctx) {
    int server = socket(AF_INET6, SOCK_STREAM, 0);   // IPv6 socket also takes IPv4
    bool v6 = server >= 0;
    if (!v6) server = socket(AF_INET, SOCK_STREAM, 0);
    if (server < 0) {
        std::cerr << "Preview server: socket failed: " << strerror(errno) << std::endl;
        return false;
    }
    int on = 1, off = 0;
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    int rc;
    if (v6) {
        setsockopt(server, IPPROTO_IPV6, IPV6_V6ONLY, &off, sizeof(off));
        sockaddr_in6 addr{};
        addr.sin6_family = AF_INET6;
        addr.sin6_addr = in6addr_any;
        addr.sin6_port = htons(static_cast<uint16_t>(port));
        rc = bind(server, reinterpret_cast<sockaddr *>(&addr), sizeof(addr));
    } else {
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        addr.sin_port = htons(static_cast<uint16_t>(port));
        rc = bind(server, reinterpret_cast<sockaddr *>(&addr), sizeof(addr));
    }
    if (rc < 0 || listen(server, 16) < 0) {
        std::cerr << "Preview server: can't listen on port " << port << ": " << strerror(errno) << std::endl;
        close(server);
        return false;
    }
    std::cerr << "Preview page at http://<this-pi>:" << port << "/"
              << (ctx.password.empty() ? " (view only: no password set up)" : " (password needed for changes)") << std::endl;

    Logins logins;   // Only this thread handles requests, so no lock is needed

    while (ctx.running) {
        pollfd p{server, POLLIN, 0};
        if (poll(&p, 1, 250) <= 0) continue;   // Wake up regularly to notice shutdown
        int client = accept(server, nullptr, nullptr);
        if (client < 0) continue;
        // A slow or stuck browser must not hold up everyone else.
        timeval tv{2, 0};
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        handle(client, ctx, logins);
        close(client);
    }
    close(server);
    return true;
}
