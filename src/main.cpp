// Falling code + overhead flight tracker for HUB75 LED panels on a Raspberry Pi.
//
// Shows the falling-code animation from FallingCodeSim. When a plane from an ADS-B feed
// (readsb / tar1090 / Ultrafeeder aircraft.json) comes within a set distance of the antenna,
// the display switches to that plane's details, then goes back to the code once it has passed.

#include "led-matrix-c.h"
#include "led-matrix.h"
#include "graphics.h"
#include "adsb.h"
#include "colors.h"
#include "preview.h"
#include "selector.h"
#include "web.h"

#include <atomic>
#include <chrono>
#include <climits>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <vector>

// ---- Display and animation settings (same options and defaults as FallingCodeSim) ----
int matrixWidth = 64;            // Width of one LED panel
int matrixHeight = 64;           // Height of one LED panel
int chainedMatrix = 1;           // Number of chained panels
int parallelChains = 1;          // Number of parallel chains (1-3)
int maxCharacters = 100;         // Number of falling characters
float fallSpeed = 3;             // Base fall speed (1-100)
int fallSpeedVariance = 25;      // Speed variance percent (0-100)
int fallSpeedEffect = 100;       // Percent of characters affected by speed variance
int tailLength = 25;             // Trail length (1-50)
int tailLengthVariance = 25;     // Trail length variance percent (0-100)
int tailLengthEffect = 100;      // Percent of characters affected by trail variance

// ---- Flight tracker settings ----
std::string adsbUrl;             // aircraft.json URL; empty = falling code only
double overheadRadiusMi = 2.0;   // Show planes within this many miles of the antenna (or home)
Home home;                       // Optional home location to measure from instead of the antenna
int maxAltitudeFt = 0;           // Ignore planes above this altitude; 0 = no limit
double pollIntervalSec = 2.0;    // How often to read the feed
double minPlaneTimeSec = 10.0;   // Stay on the plane screen at least this long
double exitDelaySec = 5.0;       // Go back to the code this long after the last plane leaves the radius
double planeCycleSec = 6.0;      // With several planes overhead, show each for this long
int rainBrightness = 20;         // Brightness percent of the falling code behind plane details; 0 = off
std::string fontDir;             // Folder with the .bdf fonts
int webPort = 0;                 // Port for the live preview web page; 0 = off
std::string webPasswordFile;     // File holding the password for changes from the page
std::string webPassword;         // Read from webPasswordFile; empty = page is view only
Colors startColors;              // Colors from the command line (defaults are the original look)
const double testPlaneSec = 20;  // How long the preview page's test plane stays on screen

int canvasWidth = 0;             // Full display size, read from the library after setup
int canvasHeight = 0;

static std::atomic<bool> running(true);
static void onSignal(int) { running = false; }

struct Character {
    int x, y;
    int tailLength;
    float fallSpeed;
};
std::vector<Character> characters;

void printHelp() {
    std::cout << "Falling Code Flight Tracker\n"
              << "Usage (run with sudo for necessary privileges):\n"
              << "  sudo ./falling-code-tracker [options]\n"
              << "Display options:\n"
              << "  --width [value]                 Set the width of one LED panel (default: 64)\n"
              << "  --height [value]                Set the height of one LED panel (default: 64)\n"
              << "  --chained-matrix [value]        Set the number of chained matrix panels (default: 1)\n"
              << "  --parallel [value]              Set the number of parallel chains (1-3, default: 1)\n"
              << "Falling code options:\n"
              << "  --max-chars [value]             Set the maximum number of characters (1-1000, default: 100)\n"
              << "  --speed [value]                 Set the base speed for falling characters (1-100, default: 3)\n"
              << "  --speed-variance [value]        Set the speed variance (0-100, default: 25)\n"
              << "  --speed-effect [value]          Set the percentage of characters affected by speed variance (0-100, default: 100)\n"
              << "  --tail-length [value]           Set the default length of the trails (1-50, default: 25)\n"
              << "  --tail-length-variance [value]  Set the tail length variance as a percentage (0-100, default: 25)\n"
              << "  --tail-length-effect [value]    Set the percentage of characters affected by tail length variance (0-100, default: 100)\n"
              << "Flight tracker options:\n"
              << "  --adsb-url [url]                aircraft.json feed, e.g. http://192.168.1.10/data/aircraft.json\n"
              << "                                  (without it, only the falling code is shown)\n"
              << "  --radius [miles]                Show planes within this distance of the antenna (default: 2)\n"
              << "  --home-lat [degrees]            Measure distance from this latitude instead of the antenna\n"
              << "  --home-lon [degrees]            Measure distance from this longitude (use with --home-lat)\n"
              << "  --max-altitude [feet]           Ignore planes above this altitude (default: 0 = no limit)\n"
              << "  --poll-interval [seconds]       How often to read the feed (default: 2)\n"
              << "  --min-plane-time [seconds]      Show a plane at least this long (default: 10)\n"
              << "  --plane-cycle [seconds]         Time per plane when several are overhead (default: 6)\n"
              << "  --rain-brightness [percent]     Falling code brightness behind plane details (0-100, default: 20)\n"
              << "  --font-dir [path]               Folder containing the .bdf fonts\n"
              << "Colors (6 hex digits, RRGGBB; the defaults are the original look):\n"
              << "  --rain-color [hex]              Falling code (default: 00ff00)\n"
              << "  --title-color [hex]             Callsign (default: c8ffc8)\n"
              << "  --info-color [hex]              Type and registration beside the callsign (default: 00c800)\n"
              << "  --label-color [hex]             ALT/SPD/HDG/DST labels and the 1/3 counter (default: 008c00)\n"
              << "  --value-color [hex]             Values after the labels (default: 78ff78)\n"
              << "  --divider-color [hex]           Line under the callsign (default: 004600)\n"
              << "Preview:\n"
              << "  --web-port [port]               Serve a live copy of the display, with live color controls,\n"
              << "                                  at http://<pi>:<port>/ (default: 0 = off)\n"
              << "  --web-password-file [path]      File with the password for making changes on the page; without\n"
              << "                                  it the page is view only. Keep it readable by root only.\n"
              << "  --help                          Display this help and exit\n"
              << "Panel layout:\n"
              << "  Any --led-* option is passed to the rpi-rgb-led-matrix library. Use\n"
              << "  --led-pixel-mapper to arrange panels, e.g. \"U-mapper\" or \"Rotate:90\".\n"
              << "Examples:\n"
              << "  sudo ./falling-code-tracker --chained-matrix 2 --adsb-url http://192.168.1.10/data/aircraft.json\n"
              << "  sudo ./falling-code-tracker --chained-matrix 2 --adsb-url http://192.168.1.10/data/aircraft.json --radius 3 --max-altitude 15000\n";
}

// Handles --rain-color and the other color options. Returns true if it used the value.
static bool parseColorOption(const char *option, const char *value) {
    int n;
    const ColorField *fields = colorFields(n);
    for (int i = 0; i < n; ++i) {
        if (strcmp(option, fields[i].flag) != 0) continue;
        if (!value) return false;
        if (!parseHexColor(value, startColors.*(fields[i].member)))
            std::cerr << option << " needs 6 hex digits like 00ff00; got \"" << value << "\", keeping "
                      << toHex(startColors.*(fields[i].member)) << std::endl;
        return true;
    }
    return false;
}

// Reads the preview page password. Runs before the LED library drops root, so the file can
// (and should) be readable by root only. Returns "" if there is no usable password.
static std::string readPasswordFile(const std::string &path) {
    struct stat st;
    if (stat(path.c_str(), &st) != 0) {
        std::cerr << "Can't read --web-password-file " << path << ": " << strerror(errno) << std::endl;
        return "";
    }
    if (st.st_mode & 077)
        std::cerr << "Warning: " << path << " can be read by other users. Fix with: sudo chmod 600 " << path << std::endl;
    std::ifstream in(path);
    std::string line;
    if (!in || !std::getline(in, line)) {
        std::cerr << "Can't read --web-password-file " << path << std::endl;
        return "";
    }
    while (!line.empty() && isspace(static_cast<unsigned char>(line.back()))) line.pop_back();
    if (line.size() < 8) {
        std::cerr << "The password in " << path << " is shorter than 8 characters; changes from the page stay off." << std::endl;
        return "";
    }
    return line;
}

void parseArguments(int argc, char **argv) {
    bool homeLatSet = false, homeLonSet = false;
    for (int i = 1; i < argc; ++i) {
        const char *a = argv[i];
        bool hasValue = i + 1 < argc;
        if (strcmp(a, "--help") == 0) { printHelp(); exit(0); }
        else if (strcmp(a, "--width") == 0 && hasValue) matrixWidth = atoi(argv[++i]);
        else if (strcmp(a, "--height") == 0 && hasValue) matrixHeight = atoi(argv[++i]);
        else if (strcmp(a, "--chained-matrix") == 0 && hasValue) chainedMatrix = atoi(argv[++i]);
        else if (strcmp(a, "--parallel") == 0 && hasValue) parallelChains = atoi(argv[++i]);
        else if (strcmp(a, "--max-chars") == 0 && hasValue) maxCharacters = atoi(argv[++i]);
        else if (strcmp(a, "--speed") == 0 && hasValue) fallSpeed = atof(argv[++i]);
        else if (strcmp(a, "--speed-variance") == 0 && hasValue) fallSpeedVariance = atoi(argv[++i]);
        else if (strcmp(a, "--speed-effect") == 0 && hasValue) fallSpeedEffect = atoi(argv[++i]);
        else if (strcmp(a, "--tail-length") == 0 && hasValue) tailLength = atoi(argv[++i]);
        else if (strcmp(a, "--tail-length-variance") == 0 && hasValue) tailLengthVariance = atoi(argv[++i]);
        else if (strcmp(a, "--tail-length-effect") == 0 && hasValue) tailLengthEffect = atoi(argv[++i]);
        else if (strcmp(a, "--adsb-url") == 0 && hasValue) adsbUrl = argv[++i];
        else if (strcmp(a, "--radius") == 0 && hasValue) overheadRadiusMi = atof(argv[++i]);
        else if (strcmp(a, "--home-lat") == 0 && hasValue) { home.lat = atof(argv[++i]); homeLatSet = true; }
        else if (strcmp(a, "--home-lon") == 0 && hasValue) { home.lon = atof(argv[++i]); homeLonSet = true; }
        else if (strcmp(a, "--max-altitude") == 0 && hasValue) maxAltitudeFt = atoi(argv[++i]);
        else if (strcmp(a, "--poll-interval") == 0 && hasValue) pollIntervalSec = atof(argv[++i]);
        else if (strcmp(a, "--min-plane-time") == 0 && hasValue) minPlaneTimeSec = atof(argv[++i]);
        else if (strcmp(a, "--plane-cycle") == 0 && hasValue) planeCycleSec = atof(argv[++i]);
        else if (strcmp(a, "--rain-brightness") == 0 && hasValue) rainBrightness = atoi(argv[++i]);
        else if (strcmp(a, "--font-dir") == 0 && hasValue) fontDir = argv[++i];
        else if (strcmp(a, "--web-port") == 0 && hasValue) webPort = atoi(argv[++i]);
        else if (strcmp(a, "--web-password-file") == 0 && hasValue) webPasswordFile = argv[++i];
        else if (strncmp(a, "--led-", 6) == 0) continue; // Handled by the LED library
        else if (parseColorOption(a, hasValue ? argv[i + 1] : nullptr)) ++i;
        else std::cerr << "Unknown option or missing value for: " << a << std::endl;
    }
    if (homeLatSet != homeLonSet)
        std::cerr << "--home-lat and --home-lon must be used together; measuring from the antenna." << std::endl;
    home.set = homeLatSet && homeLonSet;
    // Keep values in ranges that can't break the animation.
    if (maxCharacters < 1) maxCharacters = 1;
    if (tailLength < 1) tailLength = 1;
    if (fallSpeedVariance < 0) fallSpeedVariance = 0;
    if (tailLengthVariance < 0) tailLengthVariance = 0;
    if (pollIntervalSec < 0.5) pollIntervalSec = 0.5;
    if (planeCycleSec < 1) planeCycleSec = 1;
    if (rainBrightness < 0) rainBrightness = 0;
    if (rainBrightness > 100) rainBrightness = 100;
    if (!webPasswordFile.empty()) webPassword = readPasswordFile(webPasswordFile);
    if (webPort < 0 || webPort > 65535) {
        std::cerr << "--web-port must be 1-65535; preview turned off." << std::endl;
        webPort = 0;
    }
}

// ---- Falling code ----

void initCharacters() {
    characters.resize(maxCharacters);
    for (auto &character : characters) {
        character.x = rand() % canvasWidth;
        character.y = -(rand() % canvasHeight);

        character.tailLength = tailLength;
        if (rand() % 100 < tailLengthEffect) {
            float tailVariance = 1.0f + (rand() % (2 * tailLengthVariance + 1) - tailLengthVariance) / 100.0f;
            character.tailLength = static_cast<int>(tailLength * tailVariance);
        }
        if (character.tailLength < 1) character.tailLength = 1;

        character.fallSpeed = fallSpeed;
        if (rand() % 100 < fallSpeedEffect) {
            float speedAdjustment = 1.0f + (rand() % (2 * fallSpeedVariance + 1) - fallSpeedVariance) / 100.0f;
            character.fallSpeed = fallSpeed * speedAdjustment;
        }
    }
}

// Moves the characters and draws them at the given brightness (0-100 percent).
void updateAndDrawCharacters(rgb_matrix::Canvas *canvas, const Rgb &color, int brightnessPercent) {
    for (auto &character : characters) {
        character.y += character.fallSpeed;
        if (character.y - character.tailLength > canvasHeight) {
            character.y = -character.tailLength;
            character.x = rand() % canvasWidth;
        }
        if (brightnessPercent <= 0) continue;
        for (int j = 0; j < character.tailLength; ++j) {
            int tailY = character.y - j;
            if (tailY < 0 || tailY >= canvasHeight) continue;
            int intensity = (255 * (character.tailLength - j)) / character.tailLength;
            intensity = intensity * brightnessPercent / 100;
            canvas->SetPixel(character.x, tailY, color.r * intensity / 255, color.g * intensity / 255,
                             color.b * intensity / 255);
        }
    }
}

// ---- Flight feed, read on a background thread so the animation never stutters ----

struct FeedState {
    std::mutex lock;
    std::vector<Plane> overhead;     // Planes inside the radius, nearest first
    bool haveData = false;
};
static FeedState feed;

static double nowSeconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

void feedLoop() {
    std::string lastError;
    double lastSuccess = 0;
    while (running) {
        std::string body, error;
        std::vector<Plane> planes;
        bool ok = httpGet(adsbUrl, body, error) && parseAircraft(body, planes, error, home);
        if (ok) {
            auto over = overheadPlanes(planes, overheadRadiusMi, maxAltitudeFt);
            {
                std::lock_guard<std::mutex> g(feed.lock);
                feed.overhead = over;
                feed.haveData = true;
            }
            if (!lastError.empty()) std::cerr << "ADS-B feed working again" << std::endl;
            lastError.clear();
            lastSuccess = nowSeconds();
        } else {
            if (error != lastError) std::cerr << "ADS-B feed error: " << error << std::endl;
            lastError = error;
            // After 30 seconds without data, stop showing planes that may be long gone.
            if (nowSeconds() - lastSuccess > 30) {
                std::lock_guard<std::mutex> g(feed.lock);
                feed.overhead.clear();
            }
        }
        for (double waited = 0; running && waited < pollIntervalSec; waited += 0.1) usleep(100000);
    }
}

// ---- Plane screen ----

struct Fonts {
    rgb_matrix::Font *title = nullptr;   // Callsign
    rgb_matrix::Font *info = nullptr;    // Detail lines
};

static std::string exeDir() {
    char buf[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0) return ".";
    buf[n] = 0;
    std::string p(buf);
    size_t slash = p.rfind('/');
    return slash == std::string::npos ? "." : p.substr(0, slash);
}

static rgb_matrix::Font *loadFontFrom(const std::vector<std::string> &dirs, const char *name) {
    for (const auto &d : dirs) {
        std::string path = d + "/" + name;
        if (access(path.c_str(), R_OK) == 0) {
            auto *f = new rgb_matrix::Font;
            if (f->LoadFont(path.c_str())) return f;
            delete f;
        }
    }
    return nullptr;
}

bool loadFonts(Fonts &fonts) {
    std::vector<std::string> dirs;
    if (!fontDir.empty()) dirs.push_back(fontDir);
    dirs.push_back(exeDir() + "/fonts");
    dirs.push_back("fonts");
    dirs.push_back("/usr/local/share/falling-code-tracker/fonts");

    // Bigger text when the display is at least two panels wide.
    bool wide = canvasWidth >= 96;
    fonts.title = loadFontFrom(dirs, wide ? "9x18B.bdf" : "6x10.bdf");
    fonts.info = loadFontFrom(dirs, wide ? "6x10.bdf" : "4x6.bdf");
    if (!fonts.title || !fonts.info) {
        std::cerr << "Could not load fonts. Looked in:";
        for (const auto &d : dirs) std::cerr << " " << d;
        std::cerr << "\nUse --font-dir to point at the folder with 9x18B.bdf, 6x10.bdf and 4x6.bdf." << std::endl;
        return false;
    }
    return true;
}

static std::string withCommas(int n) {
    std::string s = std::to_string(n < 0 ? -n : n);
    for (int i = static_cast<int>(s.size()) - 3; i > 0; i -= 3) s.insert(i, ",");
    return n < 0 ? "-" + s : s;
}

// Draws "LABEL value" with the label dimmer than the value. Returns the x after the text.
static int drawText(rgb_matrix::Canvas *c, const rgb_matrix::Font *f, int x, int y, const Rgb &color,
                    const char *text) {
    return rgb_matrix::DrawText(c, *f, x, y, rgb_matrix::Color(color.r, color.g, color.b), nullptr, text, 0);
}

static int drawField(rgb_matrix::Canvas *c, const rgb_matrix::Font *f, const Colors &colors, int x, int y,
                     const char *label, const std::string &value) {
    x += drawText(c, f, x, y, colors.label, label);
    x += drawText(c, f, x, y, colors.label, " ");
    x += drawText(c, f, x, y, colors.value, value.c_str());
    return x;
}

void drawPlane(rgb_matrix::Canvas *c, const Fonts &fonts, const Colors &colors, const Plane &p, int index,
               int count) {
    int titleBase = fonts.title->baseline();
    int titleHeight = fonts.title->height();
    int infoBase = fonts.info->baseline();
    int infoHeight = fonts.info->height();
    const int left = 1;

    // Callsign, then type and registration if the feed has them.
    int x = left + drawText(c, fonts.title, left, titleBase, colors.title, p.label().c_str());
    std::string extra = p.type;
    if (!p.registration.empty() && p.registration != p.label())
        extra += (extra.empty() ? "" : " ") + p.registration;
    const int charW = canvasWidth >= 96 ? 6 : 4; // width of one character in the info font

    // "1/3" in the top-right corner when several planes are overhead.
    int rightEdge = canvasWidth;
    if (count > 1) {
        std::string pos = std::to_string(index + 1) + "/" + std::to_string(count);
        int w = static_cast<int>(pos.size()) * charW;
        if (x + 4 + w <= canvasWidth) {
            drawText(c, fonts.info, canvasWidth - w - 1, titleBase, colors.label, pos.c_str());
            rightEdge = canvasWidth - w - 4;
        }
    }
    // Small text sits on the callsign's baseline, only if it fits.
    if (!extra.empty() && x + 4 + static_cast<int>(extra.size()) * charW <= rightEdge)
        drawText(c, fonts.info, x + 4, titleBase, colors.info, extra.c_str());

    int dividerY = titleHeight - 1;
    rgb_matrix::DrawLine(c, 0, dividerY, canvasWidth - 1, dividerY, rgb_matrix::Color(colors.divider.r, colors.divider.g, colors.divider.b));

    int lineY = dividerY + 2 + infoBase;
    int step = infoHeight + 1;

    std::string alt = p.hasAltitude ? withCommas(p.altitudeFt) + " ft" : "--";
    if (p.hasVerticalRate && p.verticalRateFpm > 300) alt += " ^";
    else if (p.hasVerticalRate && p.verticalRateFpm < -300) alt += " v";
    drawField(c, fonts.info, colors, left, lineY, "ALT", alt);
    lineY += step;

    char buf[32];
    if (p.hasSpeed) snprintf(buf, sizeof(buf), "%.0f kt", p.speedKt);
    drawField(c, fonts.info, colors, left, lineY, "SPD", p.hasSpeed ? buf : "--");
    lineY += step;

    if (p.hasTrack) snprintf(buf, sizeof(buf), "%.0f %s", p.trackDeg, compassPoint(p.trackDeg));
    drawField(c, fonts.info, colors, left, lineY, "HDG", p.hasTrack ? buf : "--");
    lineY += step;

    snprintf(buf, sizeof(buf), "%.1f mi%s%s", p.distanceMi, p.hasDirection ? " " : "",
             p.hasDirection ? compassPoint(p.directionDeg) : "");
    drawField(c, fonts.info, colors, left, lineY, "DST", buf);
}

// A made-up plane that uses every color, for trying colors from the preview page.
static const Plane &testPlane() {
    static Plane p = [] {
        Plane t;
        t.hex = "test00";
        t.callsign = "TEST123";
        t.type = "B738";
        t.registration = "N12345";
        t.hasAltitude = true; t.altitudeFt = 4500;
        t.hasVerticalRate = true; t.verticalRateFpm = -800;
        t.hasSpeed = true; t.speedKt = 210;
        t.hasTrack = true; t.trackDeg = 135;
        t.distanceMi = 1.2;
        t.hasDirection = true; t.directionDeg = 300;
        return t;
    }();
    return p;
}

// ---- Main ----

int main(int argc, char **argv) {
    struct RGBLedMatrixOptions options;
    memset(&options, 0, sizeof(options));

    parseArguments(argc, argv); // Parse first so the settings reach the library

    options.rows = matrixHeight;
    options.cols = matrixWidth;
    options.chain_length = chainedMatrix;
    options.parallel = parallelChains;

    struct RGBLedMatrix *matrix = led_matrix_create_from_options(&options, &argc, &argv);
    if (matrix == NULL) {
        std::cerr << "Could not initialize matrix. Make sure you're running with appropriate permissions.\n";
        return 1;
    }
    struct LedCanvas *canvas = led_matrix_create_offscreen_canvas(matrix);
    led_canvas_get_size(canvas, &canvasWidth, &canvasHeight);

    signal(SIGINT, onSignal);
    signal(SIGTERM, onSignal);
    srand(time(NULL));
    initCharacters();

    Fonts fonts;
    std::thread feedThread;
    bool tracking = false;
    // Fonts are also needed for the preview page's test plane.
    bool haveFonts = (!adsbUrl.empty() || webPort > 0) && loadFonts(fonts);
    if (adsbUrl.empty()) {
        std::cerr << "No --adsb-url given; showing the falling code only." << std::endl;
    } else if (haveFonts) {
        tracking = true;
        feedThread = std::thread(feedLoop);
        std::cerr << "Watching " << adsbUrl << " for planes within " << overheadRadiusMi << " mi of "
                  << (home.set ? "home" : "the antenna") << std::endl;
    } else {
        std::cerr << "Showing the falling code only." << std::endl;
    }

    // Live preview: draw through a mirror that keeps a copy of each frame for the web page.
    MirrorCanvas mirror(canvasWidth, canvasHeight);
    FrameStore frames;
    ColorStore colorStore;
    colorStore.startup = startColors;
    colorStore.set(startColors);
    std::atomic<bool> testPlaneWanted(false);
    double testPlaneUntil = 0;
    std::thread webThread;
    if (webPort > 0)
        webThread = std::thread([&] { runWebServer(webPort, WebContext{frames, colorStore, testPlaneWanted, running, webPassword}); });

    PlaneSelector selector;
    selector.minPlaneTimeSec = minPlaneTimeSec;
    selector.exitDelaySec = exitDelaySec;
    selector.planeCycleSec = planeCycleSec;

    while (running) {
        double now = nowSeconds();

        if (tracking) {
            std::vector<Plane> overhead;
            {
                std::lock_guard<std::mutex> g(feed.lock);
                overhead = feed.overhead;
            }
            if (selector.update(overhead, now)) {
                if (selector.active())
                    std::cerr << "Showing " << selector.current().label() << " (" << selector.index() + 1 << "/"
                              << selector.count() << ", " << std::fixed << std::setprecision(1) << selector.current().distanceMi
                              << " mi)" << std::defaultfloat << std::endl;
                else
                    std::cerr << "No planes overhead; back to the falling code" << std::endl;
            }
        }

        // The C API's LedCanvas is the library's FrameCanvas, so the C++ drawing calls can use it.
        rgb_matrix::Canvas *panel = reinterpret_cast<rgb_matrix::FrameCanvas *>(canvas);
        mirror.setTarget(panel);
        rgb_matrix::Canvas *draw = webPort > 0 ? static_cast<rgb_matrix::Canvas *>(&mirror) : panel;

        if (testPlaneWanted.exchange(false)) {
            if (haveFonts) {
                testPlaneUntil = now + testPlaneSec;
                std::cerr << "Showing the test plane from the preview page" << std::endl;
            } else {
                std::cerr << "Can't show the test plane: fonts didn't load" << std::endl;
            }
        }
        bool testing = now < testPlaneUntil;

        const Colors colors = colorStore.get();
        draw->Clear();
        if (testing) {
            updateAndDrawCharacters(draw, colors.rain, rainBrightness);
            drawPlane(draw, fonts, colors, testPlane(), 0, 2);
        } else if (selector.active()) {
            updateAndDrawCharacters(draw, colors.rain, rainBrightness);
            drawPlane(draw, fonts, colors, selector.current(), selector.index(), selector.count());
        } else {
            updateAndDrawCharacters(draw, colors.rain, 100);
        }
        if (webPort > 0) frames.publish(mirror);
        canvas = led_matrix_swap_on_vsync(matrix, canvas);
        usleep(50000);
    }

    if (feedThread.joinable()) feedThread.join();
    if (webThread.joinable()) webThread.join();
    delete fonts.title;
    delete fonts.info;
    led_matrix_delete(matrix); // Clears the panels
    return 0;
}
