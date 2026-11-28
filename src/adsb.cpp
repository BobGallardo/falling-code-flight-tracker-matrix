#include "adsb.h"
#include "json.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

static const double kMilesPerNauticalMile = 1.150779;

static const double kPi = 3.14159265358979323846;
static const double kEarthRadiusMi = 3958.8;

// Great-circle distance in miles and initial bearing in degrees from (lat1, lon1) to (lat2, lon2).
static void distanceAndBearing(double lat1, double lon1, double lat2, double lon2, double &miles, double &bearing) {
    double p1 = lat1 * kPi / 180, p2 = lat2 * kPi / 180;
    double dp = p2 - p1, dl = (lon2 - lon1) * kPi / 180;
    double a = sin(dp / 2) * sin(dp / 2) + cos(p1) * cos(p2) * sin(dl / 2) * sin(dl / 2);
    miles = 2 * kEarthRadiusMi * asin(std::min(1.0, sqrt(a)));
    double y = sin(dl) * cos(p2);
    double x = cos(p1) * sin(p2) - sin(p1) * cos(p2) * cos(dl);
    bearing = fmod(atan2(y, x) * 180 / kPi + 360, 360);
}

static std::string trim(const std::string &s) {
    size_t a = s.find_first_not_of(" \t");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t");
    return s.substr(a, b - a + 1);
}

std::string Plane::label() const {
    if (!callsign.empty()) return callsign;
    if (!registration.empty()) return registration;
    std::string h = hex;
    for (auto &c : h) c = toupper(static_cast<unsigned char>(c));
    return h;
}

const char *compassPoint(double degrees) {
    static const char *points[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    double d = fmod(fmod(degrees, 360.0) + 360.0, 360.0);
    return points[static_cast<int>((d + 22.5) / 45.0) % 8];
}

bool httpGet(const std::string &url, std::string &body, std::string &error, int timeoutSeconds) {
    const std::string prefix = "http://";
    if (url.compare(0, prefix.size(), prefix) != 0) {
        error = "URL must start with http://";
        return false;
    }
    std::string rest = url.substr(prefix.size());
    size_t slash = rest.find('/');
    std::string hostPort = slash == std::string::npos ? rest : rest.substr(0, slash);
    std::string path = slash == std::string::npos ? "/" : rest.substr(slash);
    std::string host = hostPort, port = "80";
    size_t colon = hostPort.rfind(':');
    if (colon != std::string::npos) {
        host = hostPort.substr(0, colon);
        port = hostPort.substr(colon + 1);
    }

    struct addrinfo hints {}, *res = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    int rc = getaddrinfo(host.c_str(), port.c_str(), &hints, &res);
    if (rc != 0) {
        error = "can't resolve " + host + ": " + gai_strerror(rc);
        return false;
    }

    int fd = -1;
    std::string connectError = "can't connect to " + hostPort;
    for (struct addrinfo *ai = res; ai; ai = ai->ai_next) {
        fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0) continue;
        struct timeval tv {timeoutSeconds, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0) break;
        connectError += std::string(": ") + strerror(errno);
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    if (fd < 0) {
        error = connectError;
        return false;
    }

    // HTTP/1.0 keeps the response simple: no chunked encoding, connection closes at the end.
    std::string request = "GET " + path + " HTTP/1.0\r\nHost: " + hostPort +
                          "\r\nUser-Agent: falling-code-tracker\r\nConnection: close\r\n\r\n";
    if (send(fd, request.data(), request.size(), 0) != static_cast<ssize_t>(request.size())) {
        error = "failed to send request to " + hostPort;
        close(fd);
        return false;
    }

    std::string response;
    char buf[8192];
    ssize_t n;
    while ((n = recv(fd, buf, sizeof(buf), 0)) > 0) {
        response.append(buf, n);
        if (response.size() > 16 * 1024 * 1024) break;
    }
    bool timedOut = n < 0;
    close(fd);

    size_t headerEnd = response.find("\r\n\r\n");
    if (headerEnd == std::string::npos) {
        error = timedOut ? "timed out reading from " + hostPort : "incomplete response from " + hostPort;
        return false;
    }
    std::string statusLine = response.substr(0, response.find("\r\n"));
    if (statusLine.find(" 200") == std::string::npos) {
        error = "server replied: " + statusLine;
        return false;
    }
    body = response.substr(headerEnd + 4);
    return true;
}

static bool number(const json::Value &obj, const char *key, double &out) {
    const json::Value *v = obj.get(key);
    if (!v || !v->isNumber()) return false;
    out = v->num;
    return true;
}

static std::string text(const json::Value &obj, const char *key) {
    const json::Value *v = obj.get(key);
    return v && v->isString() ? trim(v->str) : "";
}

bool parseAircraft(const std::string &jsonText, std::vector<Plane> &planes, std::string &error,
                   const Home &home, double maxPositionAgeSeconds) {
    json::Value root;
    if (!json::parse(jsonText, root, error)) return false;
    const json::Value *list = root.get("aircraft");
    if (!list || list->type != json::Value::Array) {
        error = "no \"aircraft\" list in the data";
        return false;
    }

    planes.clear();
    for (const auto &a : list->arr) {
        double seenPos;
        if (!number(a, "seen_pos", seenPos) || seenPos > maxPositionAgeSeconds) continue;

        Plane p;
        p.hasPosition = number(a, "lat", p.lat) && number(a, "lon", p.lon);
        double distNm;
        if (home.set && p.hasPosition) {
            distanceAndBearing(home.lat, home.lon, p.lat, p.lon, p.distanceMi, p.directionDeg);
            p.hasDirection = true;
        } else if (!home.set && number(a, "r_dst", distNm)) {
            p.distanceMi = distNm * kMilesPerNauticalMile;
            p.hasDirection = number(a, "r_dir", p.directionDeg);
        } else {
            continue;
        }
        p.hex = text(a, "hex");
        p.callsign = text(a, "flight");
        p.registration = text(a, "r");
        p.type = text(a, "t");

        const json::Value *alt = a.get("alt_baro");
        double d;
        if (alt && alt->isString() && alt->str == "ground") {
            p.onGround = true;
        } else if (alt && alt->isNumber()) {
            p.hasAltitude = true;
            p.altitudeFt = static_cast<int>(lround(alt->num));
        } else if (number(a, "alt_geom", d)) {
            p.hasAltitude = true;
            p.altitudeFt = static_cast<int>(lround(d));
        }

        if (number(a, "baro_rate", d) || number(a, "geom_rate", d)) {
            p.hasVerticalRate = true;
            p.verticalRateFpm = static_cast<int>(lround(d));
        }
        p.hasSpeed = number(a, "gs", p.speedKt);
        p.hasTrack = number(a, "track", p.trackDeg) || number(a, "true_heading", p.trackDeg);
        planes.push_back(p);
    }
    return true;
}

std::vector<Plane> overheadPlanes(const std::vector<Plane> &planes, double radiusMi, int maxAltitudeFt) {
    std::vector<Plane> out;
    for (const auto &p : planes) {
        if (p.onGround || p.distanceMi > radiusMi) continue;
        if (maxAltitudeFt > 0 && p.hasAltitude && p.altitudeFt > maxAltitudeFt) continue;
        out.push_back(p);
    }
    std::sort(out.begin(), out.end(), [](const Plane &a, const Plane &b) { return a.distanceMi < b.distanceMi; });
    return out;
}
