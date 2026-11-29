// Display colors: set on the command line and changeable live from the preview page.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

struct Rgb {
    uint8_t r = 0, g = 0, b = 0;
    bool operator==(const Rgb &o) const { return r == o.r && g == o.g && b == o.b; }
    bool operator!=(const Rgb &o) const { return !(*this == o); }
};

// Accepts "RRGGBB" or "#RRGGBB".
inline bool parseHexColor(const std::string &text, Rgb &out) {
    const char *s = text.c_str();
    if (*s == '#') ++s;
    if (strlen(s) != 6) return false;
    for (int i = 0; i < 6; ++i)
        if (!isxdigit(static_cast<unsigned char>(s[i]))) return false;
    unsigned v = 0;
    sscanf(s, "%6x", &v);
    out.r = (v >> 16) & 0xff; out.g = (v >> 8) & 0xff; out.b = v & 0xff;
    return true;
}

inline std::string toHex(const Rgb &c) {
    char buf[8];
    snprintf(buf, sizeof(buf), "%02x%02x%02x", c.r, c.g, c.b);
    return buf;
}

struct Colors {
    Rgb rain{0, 255, 0};          // Falling code; the tail fades from this color to black
    Rgb title{200, 255, 200};     // Callsign
    Rgb label{0, 140, 0};         // ALT / SPD / HDG / DST labels and the "1/3" counter
    Rgb value{120, 255, 120};     // Values after the labels
    Rgb info{0, 200, 0};          // Aircraft type and registration beside the callsign
    Rgb divider{0, 70, 0};        // Line under the callsign
};

// One entry per color, used for the command line, the web page and the JSON.
struct ColorField {
    const char *key;         // Name on the web page and in JSON, e.g. "rain"
    const char *flag;        // Command-line option, e.g. "--rain-color"
    const char *description;
    Rgb Colors::*member;
};

inline const ColorField *colorFields(int &count) {
    static const ColorField fields[] = {
        {"rain", "--rain-color", "Falling code", &Colors::rain},
        {"title", "--title-color", "Callsign", &Colors::title},
        {"info", "--info-color", "Type and registration", &Colors::info},
        {"label", "--label-color", "Labels (ALT, SPD...)", &Colors::label},
        {"value", "--value-color", "Values", &Colors::value},
        {"divider", "--divider-color", "Divider line", &Colors::divider},
    };
    count = sizeof(fields) / sizeof(fields[0]);
    return fields;
}

// The colors in use, shared between the drawing loop and the web server.
class ColorStore {
public:
    Colors get() {
        std::lock_guard<std::mutex> g(lock_);
        return colors_;
    }
    void set(const Colors &c) {
        std::lock_guard<std::mutex> g(lock_);
        colors_ = c;
    }
    // The colors given at startup; "Reset" on the web page goes back to these.
    Colors startup;

private:
    std::mutex lock_;
    Colors colors_;
};
