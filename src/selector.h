// Decides when to show the plane screen and which plane is on it.
// Kept separate from the display code so it can be tested without the panels.
#pragma once

#include "adsb.h"

#include <string>
#include <vector>

class PlaneSelector {
public:
    double minPlaneTimeSec = 10;  // Stay on the plane screen at least this long
    double exitDelaySec = 5;      // Leave this long after the last plane leaves the radius
    double planeCycleSec = 6;     // Time per plane when several are overhead

    // Call once per frame with the current overhead planes (nearest first) and the time in seconds.
    // Returns true when the plane on screen changed (or the screen switched on or off).
    bool update(const std::vector<Plane> &overhead, double now) {
        std::string before = active_ ? planes_[index_].hex : "";

        if (!overhead.empty()) {
            lastOverheadAt_ = now;
            // Keep a steady rotation: planes already on the list keep their place (with fresh data),
            // planes that left are dropped, and new ones join the end, nearest first.
            std::string current = active_ ? planes_[index_].hex : "";
            std::vector<Plane> next;
            for (const auto &old : planes_)
                for (const auto &p : overhead)
                    if (p.hex == old.hex) next.push_back(p);
            for (const auto &p : overhead) {
                bool known = false;
                for (const auto &q : next) known = known || q.hex == p.hex;
                if (!known) next.push_back(p);
            }
            // If the plane on screen left, show the one that took its place in the rotation.
            size_t keep = index_;
            planes_ = next;
            index_ = keep < planes_.size() ? keep : 0;
            bool stillHere = false;
            for (size_t i = 0; i < planes_.size(); ++i)
                if (planes_[i].hex == current) { index_ = i; stillHere = true; }
            if (active_ && !stillHere) cycleStartedAt_ = now; // give the replacement its full turn
            if (!active_) {
                active_ = true;
                enteredAt_ = cycleStartedAt_ = now;
            }
        } else if (active_ && now - lastOverheadAt_ >= exitDelaySec && now - enteredAt_ >= minPlaneTimeSec) {
            active_ = false;
            planes_.clear();
            index_ = 0;
        }

        if (active_ && planes_.size() > 1 && now - cycleStartedAt_ >= planeCycleSec) {
            index_ = (index_ + 1) % planes_.size();
            cycleStartedAt_ = now;
        }

        std::string after = active_ ? planes_[index_].hex : "";
        return after != before;
    }

    bool active() const { return active_; }
    const Plane &current() const { return planes_[index_]; }
    int index() const { return static_cast<int>(index_); }
    int count() const { return static_cast<int>(planes_.size()); }

private:
    bool active_ = false;
    std::vector<Plane> planes_;   // Planes on screen; kept briefly after they leave the radius
    size_t index_ = 0;
    double enteredAt_ = 0, lastOverheadAt_ = 0, cycleStartedAt_ = 0;
};
