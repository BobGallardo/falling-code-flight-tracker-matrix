// Reads aircraft from a readsb / tar1090 / Ultrafeeder aircraft.json feed.
#pragma once

#include <string>
#include <vector>

struct Plane {
    std::string hex;          // ICAO 24-bit address, e.g. "a22936"
    std::string callsign;     // Flight number or tail number, trimmed; may be empty
    std::string type;         // Aircraft type, e.g. "B738" (only if the feed's aircraft database is enabled)
    std::string registration;// Registration, e.g. "N12345" (only with the aircraft database)
    bool onGround = false;
    bool hasAltitude = false;
    int altitudeFt = 0;       // Barometric altitude in feet
    bool hasVerticalRate = false;
    int verticalRateFpm = 0;  // Feet per minute, positive = climbing
    bool hasSpeed = false;
    double speedKt = 0;       // Ground speed in knots
    bool hasTrack = false;
    double trackDeg = 0;      // Direction of travel, degrees from north
    bool hasPosition = false;
    double lat = 0, lon = 0;  // Plane position
    double distanceMi = 0;    // Distance in statute miles from the antenna, or from home if set
    bool hasDirection = false;
    double directionDeg = 0;  // Direction to the plane from the antenna (or home), degrees from north

    // Callsign if known, otherwise the registration, otherwise the hex address.
    std::string label() const;
};

// Downloads an http:// URL (no HTTPS). Returns false and sets error on failure.
bool httpGet(const std::string &url, std::string &body, std::string &error, int timeoutSeconds = 5);

// Optional home location. When set, distances and directions are measured from it
// instead of from the receiver's antenna.
struct Home {
    bool set = false;
    double lat = 0, lon = 0;
};

// Parses aircraft.json. Only aircraft with a recent position (seen within maxPositionAgeSeconds)
// are returned. Without a home location, each plane also needs r_dst (the distance from the
// antenna, provided when the receiver's location is set).
bool parseAircraft(const std::string &jsonText, std::vector<Plane> &planes, std::string &error,
                   const Home &home = Home(), double maxPositionAgeSeconds = 15);

// Planes within radiusMi of the antenna (and at or below maxAltitudeFt when it's above 0),
// airborne, nearest first.
std::vector<Plane> overheadPlanes(const std::vector<Plane> &planes, double radiusMi, int maxAltitudeFt);

// "N", "NE", "E", ... for a bearing in degrees.
const char *compassPoint(double degrees);
