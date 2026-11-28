// Prints what the tracker sees in an aircraft.json feed, without touching the LED panels.
// Usage: ./adsb-check <aircraft.json URL> [radius miles] [max altitude ft] [home lat] [home lon]
#include "../src/adsb.h"

#include <cstdio>
#include <cstdlib>

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <aircraft.json URL> [radius miles, default 2] [max altitude ft, default 0 = any] [home lat] [home lon]\n", argv[0]);
        return 2;
    }
    double radius = argc > 2 ? atof(argv[2]) : 2.0;
    int maxAlt = argc > 3 ? atoi(argv[3]) : 0;
    Home home;
    if (argc > 5) { home.set = true; home.lat = atof(argv[4]); home.lon = atof(argv[5]); }

    std::string body, error;
    if (!httpGet(argv[1], body, error)) {
        fprintf(stderr, "Fetch failed: %s\n", error.c_str());
        return 1;
    }
    std::vector<Plane> planes;
    if (!parseAircraft(body, planes, error, home)) {
        fprintf(stderr, "Parse failed: %s\n", error.c_str());
        return 1;
    }

    printf("%zu aircraft with a recent position (distances from %s):\n", planes.size(), home.set ? "home" : "the antenna");
    printf("  %-9s %-7s %-8s %8s %6s %5s %8s\n", "LABEL", "TYPE", "REG", "ALT ft", "KT", "HDG", "DIST mi");
    for (const auto &p : planes) {
        char alt[16];
        if (p.onGround) snprintf(alt, sizeof(alt), "ground");
        else if (p.hasAltitude) snprintf(alt, sizeof(alt), "%d", p.altitudeFt);
        else snprintf(alt, sizeof(alt), "?");
        printf("  %-9s %-7s %-8s %8s %6.0f %5.0f %8.1f %s\n", p.label().c_str(), p.type.c_str(),
               p.registration.c_str(), alt, p.speedKt, p.trackDeg, p.distanceMi,
               p.hasDirection ? compassPoint(p.directionDeg) : "");
    }

    auto over = overheadPlanes(planes, radius, maxAlt);
    printf("\n%zu overhead (within %.1f mi%s):\n", over.size(), radius, maxAlt > 0 ? ", under the altitude limit" : "");
    for (const auto &p : over) printf("  %s at %.1f mi\n", p.label().c_str(), p.distanceMi);
    return 0;
}
