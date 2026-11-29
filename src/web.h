// Small built-in web server for the live preview page.
#pragma once

#include "preview.h"

#include <atomic>

// Serves the preview on the given port until `running` turns false. Blocks, so run it on
// its own thread. Returns false if the port could not be opened.
//   GET /       the preview page
//   GET /frame  the latest frame: 2-byte width, 2-byte height (little-endian), then RGB bytes
bool runWebServer(int port, FrameStore &frames, const std::atomic<bool> &running);
