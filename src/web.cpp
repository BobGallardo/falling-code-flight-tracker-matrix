// Small built-in web server for the live preview page. Handles one short request at a time,
// which is plenty for a few people watching on the local network.

#include "web.h"

#include <arpa/inet.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <netinet/in.h>
#include <poll.h>
#include <string>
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
  :root { color-scheme: dark; }
  html, body { margin: 0; height: 100%; background: #050705; color: #7fbf7f;
    font: 14px/1.4 ui-monospace, SFMono-Regular, Menlo, Consolas, monospace; }
  main { min-height: 100%; display: flex; flex-direction: column; align-items: center;
    justify-content: center; gap: 14px; padding: 16px; box-sizing: border-box; }
  .frame { padding: 10px; background: #000; border-radius: 6px;
    box-shadow: 0 0 0 1px #1a241a, 0 10px 40px rgba(0,0,0,.6); max-width: 100%; box-sizing: border-box; }
  canvas { display: block; max-width: 100%; height: auto; }
  .status { display: flex; gap: 18px; font-size: 12px; color: #4f7a4f; }
  .dot { display: inline-block; width: 8px; height: 8px; border-radius: 50%; background: #3a3a3a;
    margin-right: 6px; vertical-align: 0; }
  .live .dot { background: #3f3; box-shadow: 0 0 6px #3f3; }
  .down .dot { background: #c33; }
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
</main>
<script>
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
async function loop() {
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
loop();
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

static void respond(int fd, const char *status, const char *type, const std::string &body) {
    std::string head = std::string("HTTP/1.1 ") + status + "\r\n"
        "Content-Type: " + type + "\r\n"
        "Content-Length: " + std::to_string(body.size()) + "\r\n"
        "Cache-Control: no-store\r\n"
        "Connection: close\r\n\r\n";
    if (sendAll(fd, head.data(), head.size())) sendAll(fd, body.data(), body.size());
}

static void handle(int fd, FrameStore &frames) {
    // Only the request line matters; read until the end of the headers or a small limit.
    std::string req;
    char buf[1024];
    while (req.size() < 8192 && req.find("\r\n\r\n") == std::string::npos) {
        ssize_t n = recv(fd, buf, sizeof(buf), 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        req.append(buf, static_cast<size_t>(n));
    }
    size_t sp1 = req.find(' ');
    size_t sp2 = sp1 == std::string::npos ? sp1 : req.find(' ', sp1 + 1);
    if (sp2 == std::string::npos) return;
    std::string method = req.substr(0, sp1);
    std::string path = req.substr(sp1 + 1, sp2 - sp1 - 1);
    size_t q = path.find('?');
    if (q != std::string::npos) path.resize(q);

    if (method != "GET") {
        respond(fd, "405 Method Not Allowed", "text/plain", "Only GET is supported\n");
    } else if (path == "/" || path == "/index.html") {
        respond(fd, "200 OK", "text/html; charset=utf-8", std::string(kPage, sizeof(kPage) - 1));
    } else if (path == "/frame") {
        std::string body;
        {
            std::lock_guard<std::mutex> g(frames.lock);
            body.reserve(4 + frames.pixels.size());
            body.push_back(static_cast<char>(frames.width & 0xff));
            body.push_back(static_cast<char>(frames.width >> 8));
            body.push_back(static_cast<char>(frames.height & 0xff));
            body.push_back(static_cast<char>(frames.height >> 8));
            body.append(reinterpret_cast<const char *>(frames.pixels.data()), frames.pixels.size());
        }
        respond(fd, "200 OK", "application/octet-stream", body);
    } else {
        respond(fd, "404 Not Found", "text/plain", "Not found\n");
    }
}

bool runWebServer(int port, FrameStore &frames, const std::atomic<bool> &running) {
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
    std::cerr << "Preview page at http://<this-pi>:" << port << "/" << std::endl;

    while (running) {
        pollfd p{server, POLLIN, 0};
        if (poll(&p, 1, 250) <= 0) continue;   // Wake up regularly to notice shutdown
        int client = accept(server, nullptr, nullptr);
        if (client < 0) continue;
        // A slow or stuck browser must not hold up everyone else.
        timeval tv{2, 0};
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        handle(client, frames);
        close(client);
    }
    close(server);
    return true;
}
