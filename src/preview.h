// Keeps a copy of what is drawn on the LED panels so a web page can show it.
//
// The LED library can't read pixels back, so MirrorCanvas sits between the drawing code
// and the library's canvas: every pixel goes to the panels and also into an RGB buffer.
#pragma once

#include "canvas.h"

#include <cstdint>
#include <mutex>
#include <vector>

class MirrorCanvas : public rgb_matrix::Canvas {
public:
    MirrorCanvas(int width, int height) : w_(width), h_(height), pixels_(width * height * 3, 0) {}

    void setTarget(rgb_matrix::Canvas *target) { target_ = target; }

    int width() const override { return w_; }
    int height() const override { return h_; }

    void SetPixel(int x, int y, uint8_t r, uint8_t g, uint8_t b) override {
        if (target_) target_->SetPixel(x, y, r, g, b);
        if (x < 0 || y < 0 || x >= w_ || y >= h_) return;
        uint8_t *p = &pixels_[(y * w_ + x) * 3];
        p[0] = r; p[1] = g; p[2] = b;
    }
    void Clear() override { Fill(0, 0, 0); }
    void Fill(uint8_t r, uint8_t g, uint8_t b) override {
        if (target_) target_->Fill(r, g, b);
        for (size_t i = 0; i < pixels_.size(); i += 3) {
            pixels_[i] = r; pixels_[i + 1] = g; pixels_[i + 2] = b;
        }
    }

    const std::vector<uint8_t> &pixels() const { return pixels_; }

private:
    int w_, h_;
    rgb_matrix::Canvas *target_ = nullptr;
    std::vector<uint8_t> pixels_;   // RGB, row by row
};

// The latest finished frame, shared between the drawing loop and the web server.
struct FrameStore {
    std::mutex lock;
    int width = 0, height = 0;
    std::vector<uint8_t> pixels;

    void publish(const MirrorCanvas &c) {
        std::lock_guard<std::mutex> g(lock);
        width = c.width();
        height = c.height();
        pixels = c.pixels();
    }
};
