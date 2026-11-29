# Falling Code Flight Tracker

Falling Matrix-style code on HUB75 LED panels that switches to flight details when a plane passes almost directly over your home, then goes back to the code once it has passed.

It builds on [FallingCodeSim](https://github.com/BobGallardo/FallingCodeSim) and reads live aircraft data from an ADS-B receiver on your network, such as [ADS-B Ultrafeeder](https://github.com/BobGallardo/unraid-adsb-ultrafeeder) on Unraid or any readsb / tar1090 feed. The Raspberry Pi needs no radio, keyboard or buttons: it watches the feed and switches by itself.

## Contents

- [How it works](#how-it-works)
- [What the plane screen shows](#what-the-plane-screen-shows)
- [Requirements](#requirements)
- [Quick start](#quick-start)
- [Options](#options)
- [Examples](#examples)
- [Live preview in a browser](#live-preview-in-a-browser)
- [Run at boot with systemd](#run-at-boot-with-systemd)
- [Everyday commands](#everyday-commands)
- [Updating](#updating)
- [Testing without the panels](#testing-without-the-panels)
- [Troubleshooting](#troubleshooting)
- [Project layout](#project-layout)
- [Privacy](#privacy)
- [Credits and license](#credits-and-license)

## How it works

1. The falling code runs across every panel.
2. A background thread reads `aircraft.json` from your ADS-B feed every 2 seconds (`--poll-interval`), so the animation never stutters.
3. Only airborne planes with a position from the last 15 seconds count. A plane is **overhead** when it's within `--radius` miles (default 2) and, if you set `--max-altitude`, at or below that altitude.
4. Distance is measured from the receiver's antenna, using the `r_dst` value the feed reports when the receiver's location is set. If you pass `--home-lat` and `--home-lon`, distance and direction are measured from your home instead, which is useful when the antenna isn't at the same spot.
5. When a plane is overhead, the display switches to its details. The falling code keeps running dimly behind the text (`--rain-brightness`).
6. With several planes overhead, it cycles through them every 6 seconds (`--plane-cycle`). Each plane keeps its place in the rotation, and new planes join the end without interrupting the one on screen.
7. A plane stays on screen at least 10 seconds (`--min-plane-time`), so one that just clips the radius doesn't flicker. Once no plane has been overhead for 5 seconds, the display goes back to the falling code.
8. If the feed can't be reached, the falling code keeps running and the error is logged. Planes are cleared after 30 seconds without data.

## What the plane screen shows

On a display at least 96 pixels wide, such as two 64×64 panels side by side, the text is larger:

```
UAL1259   B738 N12345   1/2
────────────────────────────
ALT 16,375 ft ^
SPD 427 kt
HDG 131 SE
DST 1.4 mi NE
```

| Line | Meaning |
| --- | --- |
| Top line | Callsign. If there's none, the registration, or else the ICAO hex code. Aircraft type and registration appear only when the feed includes them (Ultrafeeder's aircraft database must be enabled). `1/2` shows the plane's place in the rotation when several are overhead. |
| `ALT` | Barometric altitude in feet. `^` means climbing and `v` means descending (more than 300 ft/min). |
| `SPD` | Ground speed in knots. |
| `HDG` | Direction the plane is travelling, in degrees and as a compass point. |
| `DST` | Distance from the antenna (or home) in miles, and the direction you'd look to see it. |

On a single 64×64 panel, the same information appears in a smaller font. Missing values show as `--`.

## Requirements

**Hardware**

- Raspberry Pi with an [Adafruit RGB Matrix Bonnet](https://www.adafruit.com/product/3211) (or HAT)
- One or more HUB75 RGB LED panels, e.g. 64×64 ([example devices](https://www.aliexpress.com/item/3256805021298783.html))

**Software**

- The [rpi-rgb-led-matrix](https://github.com/hzeller/rpi-rgb-led-matrix) library built in `~/rpi-rgb-led-matrix`. Adafruit's RGB Matrix Bonnet installer sets this up. If it's somewhere else, pass `RGB_LIB_DISTRIBUTION=/path/to/rpi-rgb-led-matrix` to `make`.
- `g++` and `make` (`sudo apt install build-essential`)
- No other libraries: HTTP, JSON and the preview web server are built in.

**An ADS-B feed on your network**

Any readsb, tar1090 or Ultrafeeder `aircraft.json` over plain `http://` works. The receiver needs its location set, unless you use `--home-lat` / `--home-lon`. For [Ultrafeeder](https://github.com/BobGallardo/unraid-adsb-ultrafeeder), the feed address depends on its Docker network:

| Ultrafeeder network | Feed URL |
| --- | --- |
| Bridge (template default) | `http://UNRAID-IP:8080/data/aircraft.json` |
| Custom network with its own IP | `http://CONTAINER-IP/data/aircraft.json` |

Check the feed from the Pi:

```bash
curl -s http://YOUR-ADSB-HOST/data/aircraft.json | head -c 300
```

## Quick start

```bash
git clone https://github.com/BobGallardo/falling-code-flight-tracker-matrix.git
cd falling-code-flight-tracker-matrix
make

# See what the tracker sees in your feed (no panels needed)
./adsb-check http://YOUR-ADSB-HOST/data/aircraft.json 2

# Run it on two 64x64 panels side by side
sudo ./falling-code-tracker --chained-matrix 2 --adsb-url http://YOUR-ADSB-HOST/data/aircraft.json
```

Press Ctrl+C to stop; the panels are cleared on exit. If another program, such as a boot service, is already driving the panels, stop it first (see [Everyday commands](#everyday-commands)).

To try the plane screen when nothing is close, use a bigger radius for a moment, e.g. `--radius 10`.

## Options

Run `./falling-code-tracker --help` for the same list.

**Display**

| Option | Default | Description |
| --- | --- | --- |
| `--width [value]` | 64 | Width of one LED panel in pixels |
| `--height [value]` | 64 | Height of one LED panel in pixels |
| `--chained-matrix [value]` | 1 | Number of chained panels |
| `--parallel [value]` | 1 | Number of parallel chains (1-3) |
| `--led-*` | | Any rpi-rgb-led-matrix [option](https://github.com/hzeller/rpi-rgb-led-matrix#changing-parameters-via-command-line-flags), passed straight to the library, e.g. `--led-pixel-mapper="U-mapper"`, `--led-brightness=60`, `--led-slowdown-gpio=2` |

The display fills every panel. `--width` and `--height` describe one panel; `--chained-matrix` and `--parallel` say how many there are. Use `--led-pixel-mapper` to arrange them, e.g. `"U-mapper"` to stack a chain or `"Rotate:90"` to turn the display.

**Falling code** (same as FallingCodeSim)

| Option | Default | Description |
| --- | --- | --- |
| `--max-chars [value]` | 100 | Number of falling characters (1-1000) |
| `--speed [value]` | 3 | Base fall speed (1-100) |
| `--speed-variance [value]` | 25 | How much speeds vary, in percent (0-100) |
| `--speed-effect [value]` | 100 | Percent of characters whose speed varies (0-100) |
| `--tail-length [value]` | 25 | Trail length (1-50) |
| `--tail-length-variance [value]` | 25 | How much trail lengths vary, in percent (0-100) |
| `--tail-length-effect [value]` | 100 | Percent of characters whose trail length varies (0-100) |

**Flight tracker**

| Option | Default | Description |
| --- | --- | --- |
| `--adsb-url [url]` | none | `aircraft.json` feed. Without it, only the falling code is shown. |
| `--radius [miles]` | 2 | Show planes within this distance |
| `--home-lat [degrees]` | none | Measure from this latitude instead of the antenna |
| `--home-lon [degrees]` | none | Measure from this longitude (use with `--home-lat`) |
| `--max-altitude [feet]` | 0 | Ignore planes above this altitude; 0 means no limit |
| `--poll-interval [seconds]` | 2 | How often to read the feed (minimum 0.5) |
| `--min-plane-time [seconds]` | 10 | Show a plane at least this long |
| `--plane-cycle [seconds]` | 6 | Time per plane when several are overhead |
| `--rain-brightness [percent]` | 20 | Falling code brightness behind plane details; 0 turns it off |
| `--font-dir [path]` | see below | Folder with `9x18B.bdf`, `6x10.bdf` and `4x6.bdf` |
| `--rain-color [hex]` | 00ff00 | Falling code color; the tail fades from it to black |
| `--title-color [hex]` | c8ffc8 | Callsign |
| `--info-color [hex]` | 00c800 | Aircraft type and registration beside the callsign |
| `--label-color [hex]` | 008c00 | ALT / SPD / HDG / DST labels and the `1/3` counter |
| `--value-color [hex]` | 78ff78 | Values after the labels |
| `--divider-color [hex]` | 004600 | Line under the callsign |
| `--web-port [port]` | 0 | Serve a live copy of the display on this port (see [Live preview](#live-preview-in-a-browser)); 0 turns it off |
| `--web-password-file [path]` | none | File with the password for making changes on the preview page; without it the page is view only |
| `--help` | | Show the options and exit |

Colors are 6 hex digits, `RRGGBB`, with or without a leading `#`. The defaults are the original green look.

Fonts are looked for in `--font-dir`, then `fonts/` next to the program, then `fonts/` in the current folder, then `/usr/local/share/falling-code-tracker/fonts` (where `sudo make install` puts them).

## Examples

Two 64×64 panels side by side, showing planes within 2 miles of the antenna:

```bash
sudo ./falling-code-tracker --chained-matrix 2 --adsb-url http://YOUR-ADSB-HOST/data/aircraft.json
```

Measure from your home instead of the antenna, with a 3-mile radius:

```bash
sudo ./falling-code-tracker --chained-matrix 2 --adsb-url http://YOUR-ADSB-HOST/data/aircraft.json \
  --radius 3 --home-lat <your latitude> --home-lon <your longitude>
```

See planes more often and for longer: a 3-mile radius catches more passes, and each plane stays on screen at least 30 seconds, even one that only clips the edge:

```bash
sudo ./falling-code-tracker --chained-matrix 2 --adsb-url http://YOUR-ADSB-HOST/data/aircraft.json \
  --radius 3 --min-plane-time 30
```

The full setup used on the original two-panel build, with dense, varied falling code, a 3-mile radius around home and a 30-second minimum per plane. This is a good starting point for your service's `ExecStart` line:

```bash
sudo ./falling-code-tracker --chained-matrix 2 --max-chars 150 --speed 3 --speed-variance 50 --speed-effect 100 \
  --tail-length 25 --tail-length-variance 80 --tail-length-effect 100 \
  --adsb-url http://YOUR-ADSB-HOST/data/aircraft.json --radius 3 --min-plane-time 30 \
  --home-lat <your latitude> --home-lon <your longitude>
```

Only low planes, e.g. approaches into a nearby airport:

```bash
sudo ./falling-code-tracker --chained-matrix 2 --adsb-url http://YOUR-ADSB-HOST/data/aircraft.json \
  --radius 3 --max-altitude 5000
```

Busier falling code with longer, more varied trails:

```bash
sudo ./falling-code-tracker --chained-matrix 2 --adsb-url http://YOUR-ADSB-HOST/data/aircraft.json \
  --max-chars 150 --speed 3 --speed-variance 50 --tail-length 25 --tail-length-variance 80
```

Plain plane screen with no falling code behind it, each plane shown for 10 seconds:

```bash
sudo ./falling-code-tracker --chained-matrix 2 --adsb-url http://YOUR-ADSB-HOST/data/aircraft.json \
  --rain-brightness 0 --plane-cycle 10
```

Four panels in a 2×2 square (one chain, folded):

```bash
sudo ./falling-code-tracker --chained-matrix 4 --led-pixel-mapper="U-mapper" \
  --adsb-url http://YOUR-ADSB-HOST/data/aircraft.json
```

A single 64×64 panel at lower brightness:

```bash
sudo ./falling-code-tracker --led-brightness=50 --adsb-url http://YOUR-ADSB-HOST/data/aircraft.json
```

Falling code only, with no feed:

```bash
sudo ./falling-code-tracker --chained-matrix 2
```

## Live preview in a browser

Add `--web-port 8080` and the tracker serves a live copy of the panels at `http://<pi-address>:8080/`. Open it on any phone or computer on the same network. The page draws every pixel as a round LED, refreshes about 20 times a second, and shows whether it is connected.

```bash
sudo ./falling-code-tracker --chained-matrix 2 --adsb-url http://192.168.1.10/data/aircraft.json --web-port 8080
```

- The tracker keeps a copy of each frame as it draws it, so the page shows exactly what the program sends to the panels, at the panels' full resolution. A screen shows colors a little differently from LEDs, so judge final colors on the panels.

**Changing colors live.** Under the preview there's a color picker and a hex box for each color. Changing them needs the password (see below). After you unlock the page, a change shows on the panels right away, with no restart. Other open copies of the page catch up within a few seconds.

- **Show test plane (20 s)** puts a made-up plane (TEST123) on the panels, so you can try the plane-screen colors when nothing is overhead.
- **Reset to startup colors** goes back to the colors the tracker started with. **Built-in defaults** goes back to the original green.
- Changes last until the tracker restarts. To keep them, press **Show command-line options**. The page lists the matching options, for example `--rain-color ff0000`, and the steps: log in to the Pi, delete any `--...-color` options on the `ExecStart` line of `/etc/systemd/system/falling-code-tracker.service`, add the new ones, then run `sudo systemctl daemon-reload` and `sudo systemctl restart falling-code-tracker`. The page shows only the color options, never the whole service line, which may hold your coordinates.
- `GET /settings` returns the colors as JSON. After `POST /login` with `password=...`, `POST /settings` with a form body like `rain=ff0000` changes them. POST requests need the header `X-Preview: 1`.

**Password for changes.** Anyone on the network can watch, but changing colors or showing the test plane needs a password. Without `--web-password-file`, the page is view only.

1. Create the password file, readable by root only. The command asks for the password without showing it. It must be at least 8 characters:

   ```bash
   sudo install -d -m 700 /etc/falling-code-tracker
   sudo bash -c 'umask 077; read -r -s -p "New preview password: " p; echo; printf "%s\n" "$p" > /etc/falling-code-tracker/web-password'
   ```

2. Add `--web-password-file /etc/falling-code-tracker/web-password` to the `ExecStart` line, then reload and restart the service.

Run step 1 again to change the password. It takes effect after a restart, which also logs everyone out.

How the login works:

- The tracker reads the file while it still runs as root, before the LED library drops to the `daemon` user, so the file can stay `chmod 600`. It warns if other users can read it.
- The right password gives the browser a random session cookie (`HttpOnly`, `SameSite=Strict`) that lasts 12 hours, or until **Lock** or a restart.
- After 5 wrong passwords in a row, logins pause for a minute.
- The page uses plain HTTP, so the password crosses your network unencrypted when you log in. That's fine for a home network. Don't expose the port to the internet.
- `GET /frame` returns the latest frame as raw bytes: width and height as 2-byte little-endian numbers, then one R, G, B byte per pixel, row by row. Use it if you want to build your own viewer.
- Viewing needs no login. Anyone who can reach the port can watch, so keep it on your home network and don't forward the port on your router.
- Pick a port that nothing else uses. Port 80 is often taken by another web server, such as lighttpd.

## Run at boot with systemd

The included `falling-code-tracker.service` starts the tracker at boot and restarts it if it stops.

1. Build and install the program and fonts:

   ```bash
   make
   sudo make install
   ```

2. Edit `falling-code-tracker.service`. In the `ExecStart` line, replace `YOUR-ADSB-HOST` with your feed's address, match the panel options to your setup, and add `--home-lat` / `--home-lon` if you want them. Keep your real address and coordinates in the installed copy only, not in a public repo.

3. Install and start the service:

   ```bash
   sudo cp falling-code-tracker.service /etc/systemd/system/
   sudo systemctl daemon-reload
   sudo systemctl disable --now falling-code.service   # only if you used FallingCodeSim's service
   sudo systemctl enable --now falling-code-tracker.service
   ```

Only one program can drive the panels at a time. The service has `Conflicts=falling-code.service`, so starting it stops FallingCodeSim's service.

## Everyday commands

Status and logs:

```bash
systemctl status falling-code-tracker.service           # running? recent log lines
journalctl -u falling-code-tracker.service -f           # follow the log live (Ctrl+C to stop)
journalctl -u falling-code-tracker.service --since today
```

The log shows the feed being watched, feed errors and recoveries, and each plane as it appears:

```
Watching http://YOUR-ADSB-HOST/data/aircraft.json for planes within 2 mi of home
Showing SWA4936 (1/2, 1.8 mi)
Showing N3056Y (2/2, 1.9 mi)
No planes overhead; back to the falling code
```

Start, stop and restart:

```bash
sudo systemctl restart falling-code-tracker.service
sudo systemctl stop falling-code-tracker.service        # panels go dark until started again
sudo systemctl start falling-code-tracker.service
```

Change settings, such as the radius:

```bash
sudo nano /etc/systemd/system/falling-code-tracker.service   # edit the ExecStart line
sudo systemctl daemon-reload
sudo systemctl restart falling-code-tracker.service
```

Turn starting at boot on or off:

```bash
sudo systemctl enable falling-code-tracker.service
sudo systemctl disable falling-code-tracker.service
```

Switch back to FallingCodeSim's falling code only, and back again:

```bash
sudo systemctl disable --now falling-code-tracker.service && sudo systemctl enable --now falling-code.service
sudo systemctl disable --now falling-code.service && sudo systemctl enable --now falling-code-tracker.service
```

Run by hand for testing while the service is installed:

```bash
sudo systemctl stop falling-code-tracker.service
sudo ./falling-code-tracker --chained-matrix 2 --adsb-url http://YOUR-ADSB-HOST/data/aircraft.json --radius 10
sudo systemctl start falling-code-tracker.service
```

## Updating

After pulling or changing the code:

```bash
cd ~/falling-code-flight-tracker-matrix
git pull
make && make test
sudo systemctl stop falling-code-tracker.service
sudo make install
sudo systemctl start falling-code-tracker.service
```

`sudo make install` only replaces the program and fonts. Your installed service file and its settings are left alone.

## Testing without the panels

Print every plane the tracker can see and which ones count as overhead:

```bash
./adsb-check http://YOUR-ADSB-HOST/data/aircraft.json                 # 2-mile radius
./adsb-check http://YOUR-ADSB-HOST/data/aircraft.json 10              # 10-mile radius
./adsb-check http://YOUR-ADSB-HOST/data/aircraft.json 5 10000         # under 10,000 ft
./adsb-check http://YOUR-ADSB-HOST/data/aircraft.json 2 0 <lat> <lon> # measured from home
```

The arguments are, in order: feed URL, radius in miles, maximum altitude in feet (0 = any), and home latitude and longitude.

Run the simulated test of the plane switching (rotation order, minimum time on screen, returning to the code):

```bash
make test
```

## Troubleshooting

| Problem | What to check |
| --- | --- |
| Planes never appear | Run `./adsb-check` with your feed URL and a large radius. If it shows planes but none are overhead, increase `--radius` or check `--max-altitude`. If it shows none, check the receiver's location setting or use `--home-lat` / `--home-lon`. |
| `ADS-B feed error: can't connect ... Connection refused` | Wrong address or port. Ultrafeeder in bridge mode uses port 8080; with its own IP it uses port 80. Try the URL with `curl` from the Pi. |
| `ADS-B feed error: server replied: HTTP/1.1 404` | The path is wrong. It should end in `/data/aircraft.json`. |
| `URL must start with http://` | HTTPS isn't supported. Use the feed's plain `http://` address on your local network. |
| `Could not load fonts` | Run `sudo make install`, or pass `--font-dir` pointing at the repo's `fonts/` folder. |
| `Could not initialize matrix` | Run with `sudo`, and make sure no other program or service is driving the panels. |
| Only part of the display lights up | Check `--width`, `--height`, `--chained-matrix` and `--parallel` against your panels. |
| Flicker or noise on the panels | Try `--led-slowdown-gpio=2` (or higher) and see the [rpi-rgb-led-matrix troubleshooting guide](https://github.com/hzeller/rpi-rgb-led-matrix#troubleshooting). |
| No type or registration on the plane screen | The feed doesn't include them. Enable the aircraft database in Ultrafeeder (tar1090). |
| Distances look a little off | The receiver's location may be rough, or the antenna isn't at your home. Use `--home-lat` / `--home-lon`. |

## Project layout

```
src/main.cpp                  Display, falling code, plane screen, options
src/adsb.cpp, src/adsb.h      HTTP download and aircraft.json parsing
src/selector.h                Decides when to show planes and which one
src/json.h                    Small built-in JSON parser
src/colors.h                  Color settings shared by the options and the page
src/preview.h                 Keeps a copy of each frame for the preview page
src/web.cpp, src/web.h        Built-in web server for the preview page
tools/adsb-check.cpp          Feed checker (no panels needed)
tools/selector-test.cpp       Simulated test of the plane switching
fonts/                        BDF fonts used on the plane screen
include/led-matrix-c.h        rpi-rgb-led-matrix C API header
falling-code-tracker.service  systemd service (edit before installing)
Makefile                      make, make test, sudo make install, make clean
```

## Privacy

Your home coordinates and the address of your receiver reveal where you live. Keep them in the installed service file at `/etc/systemd/system/falling-code-tracker.service`, not in this repo or any public copy of it. The repo's service file uses the placeholder `YOUR-ADSB-HOST` on purpose.

## Credits and license

- Falling code animation from [FallingCodeSim](https://github.com/BobGallardo/FallingCodeSim).
- LED panel driver: [rpi-rgb-led-matrix](https://github.com/hzeller/rpi-rgb-led-matrix) by Henner Zeller. This repo includes its `led-matrix-c.h` header.
- Fonts: public-domain X11 misc-fixed BDF fonts from rpi-rgb-led-matrix (see `fonts/README-fonts.txt`).
- Aircraft data: your own ADS-B receiver, e.g. [SDR-Enthusiasts Ultrafeeder](https://github.com/sdr-enthusiasts/docker-adsb-ultrafeeder).

Licensed under the GNU General Public License v3.0. See [LICENSE](LICENSE).
