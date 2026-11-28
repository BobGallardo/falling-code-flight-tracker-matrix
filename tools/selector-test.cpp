// Checks the plane-switching logic with simulated time; no panels or network needed.
#include "../src/selector.h"

#include <cstdio>

static Plane plane(const char *hex, const char *callsign, double mi) {
    Plane p;
    p.hex = hex;
    p.callsign = callsign;
    p.distanceMi = mi;
    return p;
}

static int failures = 0;
static void expect(bool ok, const char *what, double t) {
    if (!ok) { printf("FAIL at %.2fs: %s\n", t, what); ++failures; }
}

int main() {
    PlaneSelector s; // defaults: 10s minimum, 5s exit delay, 6s per plane
    std::vector<Plane> three = {plane("a1", "N879HZ", 4.0), plane("a2", "N32LP", 5.7), plane("a3", "N18327", 7.4)};
    std::vector<Plane> none;

    // 40 seconds with three planes overhead, at 20 frames per second like the real program.
    std::string last;
    int switches = 0;
    for (int frame = 0; frame <= 40 * 20; ++frame) {
        double t = frame * 0.05;
        // The feed refreshes every 2 seconds and the nearest plane changes order halfway through.
        std::vector<Plane> list = three;
        if (t >= 20) std::swap(list[0], list[1]);
        if (s.update(list, t)) {
            printf("%6.2fs  %s (%d/%d)\n", t, s.current().label().c_str(), s.index() + 1, s.count());
            if (!last.empty()) ++switches;
            // The rotation must go a1 -> a2 -> a3 -> a1 even after the distances change order.
            if (last == "a1") expect(s.current().hex == "a2", "a1 should be followed by a2", t);
            if (last == "a2") expect(s.current().hex == "a3", "a2 should be followed by a3", t);
            if (last == "a3") expect(s.current().hex == "a1", "a3 should be followed by a1", t);
            last = s.current().hex;
        }
        expect(s.active(), "plane screen should be on", t);
    }
    expect(switches >= 6, "expected a switch about every 6 seconds", 40);

    // The plane on screen leaves while others remain: the next one in the rotation takes over.
    {
        PlaneSelector r;
        r.update(three, 0);                       // showing a1
        std::vector<Plane> twoLeft = {three[1], three[2]};
        r.update(twoLeft, 2);
        expect(r.active() && r.current().hex == "a2", "a2 should replace a1 when a1 leaves", 2);
        expect(r.count() == 2, "rotation should shrink to 2", 2);
        std::vector<Plane> newcomer = {three[1], three[2], plane("a4", "SWA100", 0.5)};
        r.update(newcomer, 3);
        expect(r.current().hex == "a2" && r.count() == 3, "a newcomer joins without interrupting", 3);
    }

    // Planes leave: stays 5 more seconds, then back to the code.
    double t = 40.05;
    for (; t < 44.9; t += 0.05) { s.update(none, t); expect(s.active(), "should linger after planes leave", t); }
    for (; t < 45.2; t += 0.05) s.update(none, t);
    expect(!s.active(), "should return to the falling code", t);

    // A plane that clips the radius for one frame still gets the 10 second minimum.
    std::vector<Plane> one = {plane("b1", "UAL1259", 1.9)};
    s.update(one, 100);
    for (t = 100.05; t < 109.9; t += 0.05) { s.update(none, t); expect(s.active(), "minimum time on screen", t); }
    s.update(none, 110.1);
    expect(!s.active(), "should return after the minimum time", 110.1);

    printf(failures ? "\n%d check(s) failed\n" : "\nAll checks passed\n", failures);
    return failures ? 1 : 0;
}
