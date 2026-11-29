// Small built-in web server for the live preview page.
#pragma once

#include "colors.h"
#include "preview.h"

#include <atomic>

struct WebContext {
    FrameStore &frames;                 // Latest frame, for the preview
    ColorStore &colors;                 // Colors in use; the page can change them
    std::atomic<bool> &testPlaneWanted; // Set when the page asks for the test plane screen
    const std::atomic<bool> &running;   // The server stops when this turns false
    std::string password;               // Needed to make changes; empty = view only
};

// Serves the preview on the given port until ctx.running turns false. Blocks, so run it on
// its own thread. Returns false if the port could not be opened.
//   GET  /            the preview page
//   GET  /frame       the latest frame: 2-byte width, 2-byte height (little-endian), then RGB bytes
//   GET  /settings    the colors as JSON (current, startup and built-in defaults)
//   POST /login       password=... ; on success sets a session cookie
//   POST /logout      ends the session
//   POST /settings    change colors, form-encoded, e.g. rain=ff0000&title=ffffff (needs a login)
//   POST /test-plane  show a sample plane screen for a short while (needs a login)
// Viewing needs no password. Changes need a login, and are turned off entirely when no
// password is set. POST requests must also carry the header "X-Preview: 1", which stops
// other web sites from sending them through a visitor's browser.
bool runWebServer(int port, WebContext ctx);
