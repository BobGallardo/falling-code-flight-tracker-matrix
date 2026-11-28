# Falling Code Flight Tracker

Falling Matrix-style code on HUB75 LED panels that switches to flight details when a plane passes almost directly over your home.

It builds on [FallingCodeSim](https://github.com/BobGallardo/FallingCodeSim) and reads live aircraft data from an ADS-B receiver on your network, such as [ADS-B Ultrafeeder](https://github.com/BobGallardo/unraid-adsb-ultrafeeder) on Unraid or any readsb / tar1090 feed. The Pi needs no radio and no buttons: it watches the feed and switches by itself.

## How it works

- The falling code runs normally.
- Every few seconds the program reads `aircraft.json` from your feed. By default it uses each plane's distance from the receiver's antenna, so the receiver needs its location set (Ultrafeeder's `READSB_LAT` / `READSB_LON`). To measure from somewhere else, such as your home when the antenna is elsewhere, pass `--home-lat` and `--home-lon`.
- When an airborne plane comes within `--radius` miles (default 2), the display shows its callsign, altitude (with ^ climbing / v descending), speed, heading and distance and direction from the antenna. Aircraft type and registration appear when the feed includes them.
- With several planes overhead, it cycles through them, nearest first.
- Once no plane is inside the radius, it goes back to the falling code. It stays on the plane screen at least `--min-plane-time` seconds so the display doesn't flicker.
- If the feed can't be reached, the falling code keeps running and the error is logged.

## Usage

    sudo ./falling-code-tracker [options]

Display options:

    --width [value]                 Set the width of one LED panel (default: 64)
    --height [value]                Set the height of one LED panel (default: 64)
    --chained-matrix [value]        Set the number of chained matrix panels (default: 1)
    --parallel [value]              Set the number of parallel chains (1-3, default: 1)

Falling code options (same as FallingCodeSim):

    --max-chars [value]             Set the maximum number of characters (1-1000, default: 100)
    --speed [value]                 Set the base speed for falling characters (1-100, default: 3)
    --speed-variance [value]        Set the speed variance (0-100, default: 25)
    --speed-effect [value]          Set the percentage of characters affected by speed variance (0-100, default: 100)
    --tail-length [value]           Set the default length of the trails (1-50, default: 25)
    --tail-length-variance [value]  Set the tail length variance as a percentage (0-100, default: 25)
    --tail-length-effect [value]    Set the percentage of characters affected by tail length variance (0-100, default: 100)

Flight tracker options:

    --adsb-url [url]                aircraft.json feed, e.g. http://192.168.1.10/data/aircraft.json
                                    (without it, only the falling code is shown)
    --radius [miles]                Show planes within this distance of the antenna (default: 2)
    --home-lat [degrees]            Measure distance from this latitude instead of the antenna
    --home-lon [degrees]            Measure distance from this longitude (use with --home-lat)
    --max-altitude [feet]           Ignore planes above this altitude (default: 0 = no limit)
    --poll-interval [seconds]       How often to read the feed (default: 2)
    --min-plane-time [seconds]      Show a plane at least this long (default: 10)
    --plane-cycle [seconds]         Time per plane when several are overhead (default: 6)
    --rain-brightness [percent]     Falling code brightness behind plane details (0-100, default: 20)
    --font-dir [path]               Folder containing the .bdf fonts
    --help                          Display this help and exit

Panel layout: the display fills every panel. `--width` and `--height` describe one panel, `--chained-matrix` and `--parallel` say how many there are, and any `--led-*` option goes straight to the [rpi-rgb-led-matrix](https://github.com/hzeller/rpi-rgb-led-matrix#changing-parameters-via-command-line-flags) library, e.g. `--led-pixel-mapper="U-mapper"`. Displays at least 96 pixels wide use larger text.

Feed URL: for Ultrafeeder in bridge mode use `http://UNRAID-IP:8080/data/aircraft.json`; with its own IP on a custom network use `http://CONTAINER-IP/data/aircraft.json`.

Examples:

    sudo ./falling-code-tracker --chained-matrix 2 --adsb-url http://192.168.1.10/data/aircraft.json
    sudo ./falling-code-tracker --chained-matrix 2 --adsb-url http://192.168.1.10/data/aircraft.json --radius 3 --max-altitude 15000

## Check the feed without the panels

`adsb-check` prints every plane the tracker can see and which ones count as overhead:

    ./adsb-check http://192.168.1.10/data/aircraft.json 2
    ./adsb-check http://192.168.1.10/data/aircraft.json 2 0 <home lat> <home lon>   # measure from home

Run the simulated test of the plane switching with `make test`.

## Build and run at boot

Prerequisites:

* Raspberry Pi with an [Adafruit RGB Matrix Bonnet](https://www.adafruit.com/product/3211) and HUB75 RGB panels
* The [rpi-rgb-led-matrix](https://github.com/hzeller/rpi-rgb-led-matrix) library built in `~/rpi-rgb-led-matrix` (or set `RGB_LIB_DISTRIBUTION`)
* An ADS-B feed on your network with the receiver's location set

Build and install the program and its fonts:

    make
    sudo make install

Install the included systemd service, then start it now and at every boot. Edit the `ExecStart` line in `falling-code-tracker.service` first: replace `YOUR-ADSB-HOST` with your feed's address and match the panel options to your setup, and add `--home-lat` / `--home-lon` there if you want them. Keep your coordinates in the installed copy only, not in a public repo. The service stops `falling-code.service` from FallingCodeSim if it's running, because only one program can drive the panels.

    sudo cp falling-code-tracker.service /etc/systemd/system/
    sudo systemctl daemon-reload
    sudo systemctl disable --now falling-code.service   # if you used FallingCodeSim
    sudo systemctl enable --now falling-code-tracker.service

Logs, including feed errors and planes as they pass:

    journalctl -u falling-code-tracker.service -f

## Credits

Includes [led-matrix-c.h](https://github.com/hzeller/rpi-rgb-led-matrix) and public-domain X11 misc-fixed BDF fonts from that library (see `fonts/README-fonts.txt`).
