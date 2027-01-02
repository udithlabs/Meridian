// Purpose: World tab orbital mechanics, curated offline catalogs (dawn greetings, city lights, migrations, on-this-day), and live WinHTTP feed poller.
// Owns: J2-perturbed Keplerian satellite propagator, next-pass predictor, CelesTrak/Crew/NOAA OVATION/USGS/NASA GIBS parsers & background worker.
// Depends on: astro.h, minijson.h, util.h, weather.h (WinHTTP helper / user-agent), robust.h.
// Do not put here: Direct2D rendering, UI layout, or Settings panel controls.
#pragma once
#include "astro.h"
#include "minijson.h"
#include "util.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>
#include <mmsystem.h>
#endif

namespace world {

// ============================================================================
//  Satellite Orbital Elements & J2-Perturbed Propagator (pure portable C++17)
// ============================================================================
enum SatId { SAT_ISS = 0, SAT_CSS = 1, SAT_HUBBLE = 2, SAT_NOAA20 = 3, SAT_TERRA = 4, SAT_COUNT = 5 };

struct OrbitElem {
    int norad = 0;
    std::string name;
    std::string shortLabel;
    double epochUnix = 0.0;        // UTC unix seconds
    double meanMotionRevDay = 15.5;
    double ecc = 0.0005;
    double incDeg = 51.64;
    double raanDeg = 0.0;
    double argpDeg = 0.0;
    double meanAnomDeg = 0.0;
    double ndotRevDay2 = 0.0;
    bool live = false;
};

struct SatPos {
    double latDeg = 0.0;
    double lonDeg = 0.0;
    double altKm = 420.0;
    double velKms = 7.66;
    double headingDeg = 90.0;      // map-space track angle
    bool valid = false;
};

struct PassInfo {
    bool found = false;
    bool overheadNow = false;
    double startUnix = 0.0;        // seconds until AOS (or current time if overhead)
    double maxElDeg = 0.0;
    double curElDeg = -90.0;
    bool visibleTwilight = false;  // satellite sunlit while observer in darkness/twilight
};

struct GlobalQuake {
    std::string id;
    std::string place;
    double lat = 0.0, lon = 0.0, mag = 0.0, depthKm = 0.0, timeSec = 0.0;
    std::string alert;             // USGS PAGER alert level ("green", "yellow", "orange", "red", or "")
    bool tsunami = false;          // USGS informational tsunami-info link flag (not an official warning)
};

inline void fillDefaultOrbits(OrbitElem out[SAT_COUNT]);

struct LiveData {
    OrbitElem sats[SAT_COUNT];
    LiveData() { fillDefaultOrbits(sats); }
    int crewCount = 0;             // populated only when live people-in-space feed succeeds (crewLive == true)
    int issExpedition = 75;
    bool crewLive = false;
    double satsFetched = 0.0;
    double crewFetched = 0.0;

    // NOAA SWPC OVATION 360x181 aurora probability grid (downsampled to 180x90: lon 0..358 step 2, lat -89..+89 step 2)
    static constexpr int kOvW = 180;
    static constexpr int kOvH = 90;
    std::vector<uint8_t> ovationGrid; // size kOvW * kOvH (0..100 probability), empty until fetched
    double ovationFetched = 0.0;

    // Recent significant global earthquakes (USGS M4.5+ 24h) for World map seismic rings
    std::vector<GlobalQuake> globalQuakes;
    double quakesFetched = 0.0;

    // Opt-in NASA GIBS VIIRS Black Marble cached JPEG path & generation counter
    std::wstring earthImgPath;
    uint32_t earthImgGen = 0;
};

inline double parseIsoUtc(const std::string& iso) {
    int y = 0, mo = 0, d = 0, hh = 0, mm = 0;
    double ss = 0.0;
    if (std::sscanf(iso.c_str(), "%d-%d-%dT%d:%d:%lf", &y, &mo, &d, &hh, &mm, &ss) < 5) return 0.0;
    return astro::daysFromCivil(y, mo, d) * 86400.0 + hh * 3600.0 + mm * 60.0 + ss;
}

// Orbit elements drift materially in LEO after ~2 weeks without a fresh CelesTrak GP update.
inline bool isOrbitStale(const OrbitElem& el, double now, double maxAgeDays = 14.0) {
    return el.epochUnix <= 0.0 || !std::isfinite(now) || std::fabs(now - el.epochUnix) > maxAgeDays * 86400.0;
}

inline int orbitAgeDays(const OrbitElem& el, double now) {
    if (el.epochUnix <= 0.0 || !std::isfinite(now)) return 9999;
    return std::max(0, (int)std::floor(std::fabs(now - el.epochUnix) / 86400.0));
}

inline void fillDefaultOrbits(OrbitElem out[SAT_COUNT]) {
    // Verified Dec 2026 CelesTrak GP snapshot — instant accurate offline fallback before live refresh completes
    out[SAT_ISS]    = {25544, "ISS (ZARYA)",     "ISS",      parseIsoUtc("2026-12-19T18:30:02.689"), 15.49925553, 0.0006912, 51.6318, 101.5701, 146.3126, 213.8303, 3.459e-5, false};
    out[SAT_CSS]    = {48274, "CSS (TIANHE)",    "TIANGONG", parseIsoUtc("2026-12-20T02:15:55.981"), 15.59345318, 0.0005334, 41.4700, 272.1795,  81.8893, 278.2550, 8.726e-5, false};
    out[SAT_HUBBLE] = {20580, "HST",             "HUBBLE",   parseIsoUtc("2026-12-20T02:18:33.772"), 15.32662315, 0.0002317, 28.4723, 248.1227,  54.0744, 306.0067, 2.757e-5, false};
    out[SAT_NOAA20] = {43013, "NOAA 20",         "NOAA-20",  parseIsoUtc("2026-12-20T01:59:40.706"), 14.19555544, 0.0001919, 98.7395, 291.8664,  88.3514, 271.7882, 1.500e-7, false};
    out[SAT_TERRA]  = {25994, "TERRA",           "TERRA",    parseIsoUtc("2026-12-20T02:57:52.388"), 14.62734207, 0.0005267, 97.9216,  36.0865, 150.4262, 232.1364, 1.350e-6, false};
}

inline bool parseCelestrakJson(const std::string& body, OrbitElem& out) {
    mj::Value root; std::string err;
    if (!mj::parse(body, root, err)) return false;
    const mj::Value* obj = nullptr;
    if (root.type == mj::Value::Array && !root.arr.empty() && root.arr[0].type == mj::Value::Object) obj = &root.arr[0];
    else if (root.type == mj::Value::Object) obj = &root;
    if (!obj) return false;

    auto gNum = [](const mj::Value* o, const char* k, double def) -> double {
        const mj::Value* v = o->get(k);
        return (v && v->type == mj::Value::Number) ? v->num : def;
    };
    auto gStr = [](const mj::Value* o, const char* k) -> std::string {
        const mj::Value* v = o->get(k);
        return (v && v->type == mj::Value::String) ? v->str : std::string();
    };

    const std::string ep = gStr(obj, "EPOCH");
    const double epUnix = parseIsoUtc(ep);
    const double mm = gNum(obj, "MEAN_MOTION", 0.0);
    const double inc = gNum(obj, "INCLINATION", -1.0);
    if (epUnix <= 0.0 || mm < 0.5 || mm > 20.0 || inc < 0.0 || inc > 180.0) return false;

    out.epochUnix = epUnix;
    out.meanMotionRevDay = mm;
    out.ecc = std::max(0.0, std::min(0.9, gNum(obj, "ECCENTRICITY", out.ecc)));
    out.incDeg = inc;
    out.raanDeg = gNum(obj, "RA_OF_ASC_NODE", out.raanDeg);
    out.argpDeg = gNum(obj, "ARG_OF_PERICENTER", out.argpDeg);
    out.meanAnomDeg = gNum(obj, "MEAN_ANOMALY", out.meanAnomDeg);
    out.ndotRevDay2 = gNum(obj, "MEAN_MOTION_DOT", 0.0);
    const std::string nm = gStr(obj, "OBJECT_NAME");
    if (!nm.empty()) out.name = nm;
    out.live = true;
    return true;
}

inline bool parseCrewJson(const std::string& body, int& countOut, int& expOut) {
    mj::Value root; std::string err;
    if (!mj::parse(body, root, err) || root.type != mj::Value::Object) return false;
    const mj::Value* vn = root.get("number");
    const int n = (vn && vn->type == mj::Value::Number) ? (int)std::lround(vn->num) : -1;
    if (n < 0 || n > 100) return false;
    countOut = n;
    const mj::Value* ve = root.get("iss_expedition");
    const int ex = (ve && ve->type == mj::Value::Number) ? (int)std::lround(ve->num) : 0;
    if (ex > 0) expOut = ex;
    return true;
}

inline bool parseOvationJson(const std::string& body, std::vector<uint8_t>& gridOut) {
    // Fast streaming scan of `"coordinates": [[lon, lat, prob], ...]` without building a 65k-node DOM!
    const size_t pos = body.find("\"coordinates\"");
    if (pos == std::string::npos) return false;
    const size_t arr = body.find('[', pos);
    if (arr == std::string::npos) return false;
    std::vector<uint8_t> g((size_t)(LiveData::kOvW * LiveData::kOvH), 0);
    const char* p = body.c_str() + arr + 1;
    const char* end = body.c_str() + body.size();
    int hits = 0;
    while (p < end) {
        while (p < end && *p != '[' && *p != ']') ++p;
        if (p >= end || *p == ']') break;
        ++p; // skip '['
        char* ep = nullptr;
        long lon = std::strtol(p, &ep, 10); if (ep == p) break; p = ep;
        while (p < end && (*p == ',' || *p == ' ')) ++p;
        long lat = std::strtol(p, &ep, 10); if (ep == p) break; p = ep;
        while (p < end && (*p == ',' || *p == ' ')) ++p;
        long prob = std::strtol(p, &ep, 10); if (ep == p) break; p = ep;
        while (p < end && *p != ']') ++p;
        if (p < end) ++p;
        if (prob > 0 && lon >= 0 && lon < 360 && lat >= -90 && lat <= 90) {
            const int gx = (int)((lon / 2) % LiveData::kOvW);
            const int gy = std::max(0, std::min(LiveData::kOvH - 1, (int)((lat + 90) / 2)));
            const uint8_t pv = (uint8_t)std::min<long>(100, prob);
            uint8_t& cell = g[(size_t)gy * (size_t)LiveData::kOvW + (size_t)gx];
            if (pv > cell) cell = pv;
            ++hits;
        }
    }
    if (hits < 50) return false;
    gridOut = std::move(g);
    return true;
}

inline bool parseGlobalQuakesJson(const std::string& body, std::vector<GlobalQuake>& out) {
    mj::Value root; std::string err;
    if (!mj::parse(body, root, err) || root.type != mj::Value::Object) return false;
    const mj::Value* feats = root.get("features");
    if (!feats || feats->type != mj::Value::Array) return false;
    auto gNum = [](const mj::Value* o, const char* k, double def) -> double {
        const mj::Value* v = o->get(k);
        return (v && v->type == mj::Value::Number) ? v->num : def;
    };
    auto gStr = [](const mj::Value* o, const char* k) -> std::string {
        const mj::Value* v = o->get(k);
        return (v && v->type == mj::Value::String) ? v->str : std::string();
    };
    std::vector<GlobalQuake> list;
    for (const auto& f : feats->arr) {
        if (f.type != mj::Value::Object) continue;
        const mj::Value* props = f.get("properties");
        const mj::Value* geom = f.get("geometry");
        if (!props || !geom || props->type != mj::Value::Object || geom->type != mj::Value::Object) continue;
        const mj::Value* coords = geom->get("coordinates");
        if (!coords || coords->type != mj::Value::Array || coords->arr.size() < 2) continue;
        const double mag = gNum(props, "mag", -1.0);
        if (!(mag >= 4.0)) continue;
        GlobalQuake q;
        q.id = gStr(&f, "id");
        q.place = gStr(props, "place");
        q.lon = coords->arr[0].number(0.0);
        q.lat = coords->arr[1].number(0.0);
        q.depthKm = coords->arr.size() >= 3 ? coords->arr[2].number(10.0) : 10.0;
        q.mag = mag;
        q.timeSec = gNum(props, "time", 0.0) / 1000.0;
        q.alert = gStr(props, "alert");
        q.tsunami = gNum(props, "tsunami", 0.0) > 0.5;
        if (q.lat >= -90.0 && q.lat <= 90.0 && q.lon >= -180.0 && q.lon <= 180.0) list.push_back(std::move(q));
    }
    std::sort(list.begin(), list.end(), [](const GlobalQuake& a, const GlobalQuake& b) {
        if (std::fabs(a.mag - b.mag) > 0.35) return a.mag > b.mag;
        return a.timeSec > b.timeSec;
    });
    if (list.size() > 14) list.resize(14);
    out = std::move(list);
    return true;
}

// Greenwich Mean Sidereal Time (radians)
inline double gmstRad(double unixSec) {
    const double jd = unixSec / 86400.0 + 2440587.5;
    const double d = jd - 2451545.0;
    const double deg = std::fmod(280.46061837 + 360.98564736629 * d, 360.0);
    return astro::rad(deg < 0.0 ? deg + 360.0 : deg);
}

// Propagate satellite in ECI/ECEF using J2 secular nodal & apsidal perturbations
inline SatPos propagateOrbit(const OrbitElem& el, double unixSec, double* ecefOut = nullptr) {
    SatPos out{};
    if (el.epochUnix <= 0.0 || el.meanMotionRevDay <= 0.1) return out;
    constexpr double kMu = 398600.4418;          // km^3/s^2
    constexpr double kRe = 6378.137;             // equatorial Earth radius (km)
    constexpr double kJ2 = 1.08262668e-3;
    constexpr double kTwoPi = 6.28318530717958647692;

    const double dtSec = unixSec - el.epochUnix;
    const double dtDays = dtSec / 86400.0;
    const double n0 = el.meanMotionRevDay * kTwoPi / 86400.0; // rad/s
    const double a = std::cbrt(kMu / (n0 * n0));
    const double e = el.ecc;
    const double inc = astro::rad(el.incDeg);
    const double p = a * (1.0 - e * e);
    const double cosI = std::cos(inc), sinI = std::sin(inc);

    // Secular J2 rates (rad/s)
    const double fac = 1.5 * kJ2 * (kRe / p) * (kRe / p) * n0;
    const double raanDot = -fac * cosI;
    const double argpDot =  fac * (2.0 - 2.5 * sinI * sinI);

    const double raan = astro::rad(el.raanDeg) + raanDot * dtSec;
    const double argp = astro::rad(el.argpDeg) + argpDot * dtSec;
    double M = astro::rad(el.meanAnomDeg) + n0 * dtSec + 0.5 * (el.ndotRevDay2 * kTwoPi / (86400.0 * 86400.0)) * dtSec * dtSec;
    M = std::fmod(M, kTwoPi);
    if (M < 0.0) M += kTwoPi;

    // Solve Kepler's equation E - e*sin(E) = M (Newton-Raphson, converges in 3 steps for LEO)
    double E = M;
    for (int k = 0; k < 5; ++k) {
        const double f = E - e * std::sin(E) - M;
        const double df = 1.0 - e * std::cos(E);
        E -= f / df;
    }
    const double cosE = std::cos(E), sinE = std::sin(E);
    const double sqrt1e2 = std::sqrt(std::max(0.0, 1.0 - e * e));
    const double nu = std::atan2(sqrt1e2 * sinE, cosE - e);
    const double r = a * (1.0 - e * cosE);
    const double u = argp + nu;

    const double cosO = std::cos(raan), sinO = std::sin(raan);
    const double cosU = std::cos(u),    sinU = std::sin(u);

    // ECI position (km)
    const double xEci = r * (cosO * cosU - sinO * sinU * cosI);
    const double yEci = r * (sinO * cosU + cosO * sinU * cosI);
    const double zEci = r * (sinU * sinI);

    // Rotate ECI -> ECEF via GMST
    const double gst = gmstRad(unixSec);
    const double cg = std::cos(gst), sg = std::sin(gst);
    const double xEcef =  xEci * cg + yEci * sg;
    const double yEcef = -xEci * sg + yEci * cg;
    const double zEcef =  zEci;

    if (ecefOut) { ecefOut[0] = xEcef; ecefOut[1] = yEcef; ecefOut[2] = zEcef; }
    const double lon = std::atan2(yEcef, xEcef);
    const double lat = std::atan2(zEcef, std::hypot(xEcef, yEcef));
    // Earth oblateness correction for accurate altitude readout (~418 km for ISS!)
    const double sinLat = std::sin(lat);
    const double rEarth = kRe * (1.0 - 0.00335281 * sinLat * sinLat);
    out.latDeg = astro::deg(lat);
    out.lonDeg = astro::deg(lon);
    out.altKm = std::max(120.0, r - rEarth);
    out.velKms = std::sqrt(kMu * (2.0 / r - 1.0 / a));
    out.valid = (std::fabs(dtDays) < 3650.0);
    return out;
}

// Compute observer elevation angle (degrees) to satellite at unixSec
inline double satElevationDeg(const OrbitElem& el, double unixSec, double obsLatDeg, double obsLonDeg) {
    double sat[3]{};
    SatPos sp = propagateOrbit(el, unixSec, sat);
    if (!sp.valid) return -90.0;
    constexpr double kRe = 6371.0;
    const double phi = astro::rad(obsLatDeg), lam = astro::rad(obsLonDeg);
    const double cp = std::cos(phi), sphi = std::sin(phi);
    const double cl = std::cos(lam), sl = std::sin(lam);
    const double ox = kRe * cp * cl, oy = kRe * cp * sl, oz = kRe * sphi;
    const double rx = sat[0] - ox, ry = sat[1] - oy, rz = sat[2] - oz;
    const double dist = std::sqrt(rx * rx + ry * ry + rz * rz);
    if (dist < 1.0) return 90.0;
    const double up = (rx * cp * cl + ry * cp * sl + rz * sphi) / dist;
    return astro::deg(std::asin(std::max(-1.0, std::min(1.0, up))));
}

// Predict the next pass (>10 deg elevation) of `el` over observer (obsLat, obsLon) within 24 hours
inline PassInfo nextSatellitePass(const OrbitElem& el, double nowUnix, double obsLatDeg, double obsLonDeg) {
    PassInfo pi{};
    pi.curElDeg = satElevationDeg(el, nowUnix, obsLatDeg, obsLonDeg);
    if (pi.curElDeg >= 10.0) {
        pi.found = true;
        pi.overheadNow = true;
        pi.startUnix = nowUnix;
        pi.maxElDeg = pi.curElDeg;
        return pi;
    }
    // Coarse 30-second scan over the next 24 hours (2880 steps -> <0.3 ms!)
    bool inPass = false;
    double aos = 0.0, maxEl = -90.0;
    for (int s = 30; s <= 86400; s += 30) {
        const double t = nowUnix + (double)s;
        const double elv = satElevationDeg(el, t, obsLatDeg, obsLonDeg);
        if (elv >= 10.0) {
            if (!inPass) {
                inPass = true;
                // Refine AOS to 3-second resolution
                aos = t;
                for (int r = 3; r <= 30; r += 3) {
                    if (satElevationDeg(el, t - (double)r, obsLatDeg, obsLonDeg) < 10.0) { aos = t - (double)(r - 3); break; }
                }
            }
            if (elv > maxEl) maxEl = elv;
        } else if (inPass) {
            pi.found = true;
            pi.startUnix = aos;
            pi.maxElDeg = maxEl;
            // Check whether observer is in twilight/night at AOS (good chance of naked-eye visibility!)
            const auto sunA = astro::sunInfo(aos, astro::Geo{obsLatDeg, obsLonDeg, "", ""});
            pi.visibleTwilight = (sunA.hor.alt < -3.0 && sunA.hor.alt > -38.0);
            return pi;
        }
    }
    return pi;
}

// ============================================================================
//  Astronomical Earth Helpers: Subsolar, Sublunar, Sunrise Region, Dawn Greetings
// ============================================================================
inline void subsolarPoint(double unixSec, double& latDeg, double& lonDeg) {
    const auto s = astro::sunInfo(unixSec, astro::Geo{0.0, 0.0, "", ""});
    latDeg = s.eq.dec;
    const double gstDeg = astro::deg(gmstRad(unixSec));
    double lon = std::fmod(s.eq.ra - gstDeg, 360.0);
    if (lon > 180.0) lon -= 360.0;
    if (lon < -180.0) lon += 360.0;
    lonDeg = lon;
}

inline void sublunarPoint(double unixSec, double& latDeg, double& lonDeg) {
    const auto m = astro::moonInfo(unixSec, astro::Geo{0.0, 0.0, "", ""});
    latDeg = m.eq.dec;
    const double gstDeg = astro::deg(gmstRad(unixSec));
    double lon = std::fmod(m.eq.ra - gstDeg, 360.0);
    if (lon > 180.0) lon -= 360.0;
    if (lon < -180.0) lon += 360.0;
    lonDeg = lon;
}

// Longitude (degrees -180..+180) of the sunrise terminator at latitude `latDeg`
inline bool sunriseLonAtLat(double subLatDeg, double subLonDeg, double latDeg, double& outSunriseLon, double& outSunsetLon) {
    const double tL = std::tan(astro::rad(latDeg));
    const double tS = std::tan(astro::rad(subLatDeg));
    const double cH = -tL * tS;
    if (cH <= -1.0 || cH >= 1.0) return false; // polar day or polar night at this latitude
    const double haDeg = astro::deg(std::acos(cH)); // 0..180
    auto wrap = [](double x) {
        x = std::fmod(x + 540.0, 360.0) - 180.0;
        return x;
    };
    outSunriseLon = wrap(subLonDeg - haDeg);
    outSunsetLon  = wrap(subLonDeg + haDeg);
    return true;
}

struct DawnSpot {
    double lat, lon;
    const char* region;
    const wchar_t* greeting;
};

// Curated global dawn greeting spots (travel west as the sunrise terminator sweeps across them!)
inline const DawnSpot* dawnCatalog(size_t& count) {
    static const DawnSpot kSpots[] = {
        { -36.8,  174.8, "New Zealand",      L"Kia ora" },
        { -33.9,  151.2, "Eastern Australia",L"Good morning" },
        {  35.7,  139.7, "Japan",            L"Ohay\u014D gozaimasu" },
        {  37.6,  127.0, "Korea",            L"Annyeonghaseyo" },
        {  31.2,  121.5, "East China",       L"Z\u01CEo shang h\u01CEo" },
        {  14.6,  121.0, "Philippines",      L"Magandang umaga" },
        {  -6.2,  106.8, "Indonesia",        L"Selamat pagi" },
        {  13.8,  100.5, "Thailand",         L"Sawasdee" },
        {  21.0,  105.8, "Vietnam",          L"Ch\u00E0o bu\u1ED5i s\u00E1ng" },
        {   6.9,   79.9, "Sri Lanka",        L"Ayubowan" },
        {  22.6,   88.4, "Eastern India",    L"Suprabh\u0101tam" },
        {  28.6,   77.2, "Northern India",   L"Suprabh\u0101tam" },
        {  25.2,   55.3, "Arabian Gulf",     L"Sabah al-khair" },
        {  55.8,   37.6, "Western Russia",   L"Dobroye utro" },
        {  41.0,   29.0, "Turkey",           L"G\u00FCnayd\u0131n" },
        {  30.0,   31.2, "Egypt",            L"Sabah al-khair" },
        {  -1.3,   36.8, "East Africa",      L"Habari za asubuhi" },
        { -26.2,   28.0, "Southern Africa",  L"Sawubona" },
        {  38.0,   23.7, "Greece",           L"Kalimera" },
        {  41.9,   12.5, "Italy",            L"Buongiorno" },
        {  52.5,   13.4, "Central Europe",   L"Guten Morgen" },
        {  59.3,   18.1, "Scandinavia",      L"God morgon" },
        {  48.9,    2.4, "France",           L"Bonjour" },
        {  51.5,   -0.1, "Britain",          L"Good morning" },
        {  40.4,   -3.7, "Spain",            L"Buenos d\u00EDas" },
        {   6.5,    3.4, "West Africa",      L"E kaaro" },
        {  64.1,  -21.9, "Iceland",          L"G\u00F3\u00F0an daginn" },
        { -23.5,  -46.6, "Brazil",           L"Bom dia" },
        { -34.6,  -58.4, "Argentina",        L"Buen d\u00EDa" },
        {   4.7,  -74.1, "Andes",            L"Buenos d\u00EDas" },
        {  40.7,  -74.0, "US East Coast",    L"Good morning" },
        {  19.4,  -99.1, "Mexico",           L"Buenos d\u00EDas" },
        {  37.8, -122.4, "US West Coast",    L"Good morning" },
        {  61.2, -149.9, "Alaska",           L"Good morning" },
        {  21.3, -157.8, "Hawaii",           L"Aloha kakahiaka" },
    };
    count = sizeof(kSpots) / sizeof(kSpots[0]);
    return kSpots;
}

inline std::string sunriseRegionLabel(double subLatDeg, double subLonDeg) {
    size_t n = 0;
    const DawnSpot* spots = dawnCatalog(n);
    double bestD = 1e9;
    const char* best = "the open ocean";
    for (size_t i = 0; i < n; ++i) {
        double srLon = 0.0, ssLon = 0.0;
        if (!sunriseLonAtLat(subLatDeg, subLonDeg, spots[i].lat, srLon, ssLon)) continue;
        double dl = std::fabs(spots[i].lon - srLon);
        if (dl > 180.0) dl = 360.0 - dl;
        if (dl < bestD) { bestD = dl; best = spots[i].region; }
    }
    if (bestD > 18.0) {
        double eqSr = 0.0, eqSs = 0.0;
        if (sunriseLonAtLat(subLatDeg, subLonDeg, 0.0, eqSr, eqSs)) {
            if (eqSr > -170.0 && eqSr < -80.0) best = "the Eastern Pacific";
            else if (eqSr >= -80.0 && eqSr < -10.0) best = "the Atlantic";
            else if (eqSr >= 45.0 && eqSr < 105.0) best = "the Indian Ocean";
            else best = "the Western Pacific";
        }
    }
    return std::string("Sunrise right now: ") + best;
}

// Calm Tide Strength readout from real Moon elongation (0=new, 180=full)
inline std::string tideStrengthNote(const astro::MoonInfo& m) {
    double ph = std::fmod(m.elongation, 360.0) / 360.0;
    if (ph < 0.0) ph += 1.0; // 0..1
    const double dNew  = std::min(ph, 1.0 - ph);
    const double dFull = std::fabs(ph - 0.5);
    const double dQ1   = std::fabs(ph - 0.25);
    const double dQ3   = std::fabs(ph - 0.75);
    if (dNew < 0.075)  return "Strong spring tides this week (new moon)";
    if (dFull < 0.075) return "Strong spring tides this week (full moon)";
    if (dQ1 < 0.075)   return "Gentle neap tides this week (first quarter)";
    if (dQ3 < 0.075)   return "Gentle neap tides this week (last quarter)";
    if (ph < 0.5)      return "Moderate tides (waxing moon)";
    return "Moderate tides (waning moon)";
}

// Seasonal solstice, equinox & orbital apsis caption (exact offline astronomy)
inline std::string solsticeNote(double unixSec, int tzOff, double obsLatDeg) {
    const util::LocalTime L = util::toLocal(unixSec, tzOff);
    const double d0 = util::localMidnight(unixSec, tzOff);
    const double d1 = d0 + 86400.0;
    const bool north = obsLatDeg >= 3.0;
    const bool south = obsLatDeg <= -3.0;

    // Exact solstice / equinox on the day or tomorrow
    for (int w = 0; w < 4; ++w) {
        const double t = astro::seasonInstant(L.y, w);
        const bool isToday = (t >= d0 && t < d1);
        const bool isTom   = (t >= d1 && t < d1 + 86400.0);
        if (!isToday && !isTom) continue;
        const char* when = isToday ? "" : " tomorrow";
        if (w == 3) {
            if (north) return std::string("December solstice") + when + " \xC2\xB7 shortest day & longest night";
            if (south) return std::string("December solstice") + when + " \xC2\xB7 longest day & shortest night";
            return std::string("December solstice") + when + " \xC2\xB7 Sun furthest south (23.4\xC2\xB0 S)";
        }
        if (w == 1) {
            if (north) return std::string("June solstice") + when + " \xC2\xB7 longest day & shortest night";
            if (south) return std::string("June solstice") + when + " \xC2\xB7 shortest day & longest night";
            return std::string("June solstice") + when + " \xC2\xB7 Sun furthest north (23.4\xC2\xB0 N)";
        }
        return std::string(w == 0 ? "March equinox" : "September equinox") + when + " \xC2\xB7 equal day and night";
    }

    const int md = L.m * 100 + L.d;
    if (md >= 101 && md <= 106) return "Earth near perihelion \xC2\xB7 closest to the Sun this year";
    if (md >= 702 && md <= 707) return "Earth near aphelion \xC2\xB7 farthest from the Sun this year";
    if (md >= 1214 && md <= 1231) {
        return north ? "December solstice \xC2\xB7 from now, the days get longer in the north"
             : south ? "December solstice \xC2\xB7 longest days of the year in the south"
                     : "December solstice \xC2\xB7 Sun furthest south over Capricorn";
    }
    if (md >= 614 && md <= 628) {
        return north ? "June solstice \xC2\xB7 longest days of the year in the north"
             : south ? "June solstice \xC2\xB7 from now, the days get longer in the south"
                     : "June solstice \xC2\xB7 Sun furthest north over Cancer";
    }
    if (md >= 316 && md <= 325) return "March equinox \xC2\xB7 day and night stand nearly equal everywhere";
    if (md >= 918 && md <= 927) return "September equinox \xC2\xB7 day and night stand nearly equal everywhere";
    // Otherwise gentle hemispheric sunlight trend
    if ((md > 1221 || md < 621)) return north ? "Days are gently growing longer in the north" : south ? "Days are gently growing shorter in the south" : "Sun moving northward toward the equator";
    return north ? "Days are gently growing shorter in the north" : south ? "Days are gently growing longer in the south" : "Sun moving southward toward the equator";
}

// ============================================================================
//  Curated Offline Catalogs: City Lights, On This Day (Pinned), Migration Trails
// ============================================================================
struct CityLight { float lat, lon, weight; };
inline const CityLight* cityLightsCatalog(size_t& count) {
    static const CityLight kCities[] = {
        // Europe & UK
        {51.5f,-0.1f,1.0f},{48.9f,2.4f,1.0f},{52.5f,13.4f,0.85f},{40.4f,-3.7f,0.85f},{41.9f,12.5f,0.85f},
        {45.5f,9.2f,0.9f},{52.4f,4.9f,0.9f},{50.8f,4.4f,0.8f},{53.5f,10.0f,0.75f},{48.2f,16.4f,0.75f},
        {52.2f,21.0f,0.75f},{50.1f,14.4f,0.7f},{59.3f,18.1f,0.75f},{59.9f,10.8f,0.65f},{60.2f,24.9f,0.65f},
        {55.8f,37.6f,1.0f},{59.9f,30.3f,0.85f},{50.5f,30.5f,0.75f},{38.0f,23.7f,0.75f},{41.0f,29.0f,0.95f},
        {38.7f,-9.1f,0.75f},{53.3f,-6.3f,0.7f},{55.9f,-3.2f,0.7f},{47.5f,19.0f,0.7f},{44.4f,26.1f,0.65f},
        // Middle East & Africa
        {30.0f,31.2f,1.0f},{31.2f,29.9f,0.8f},{24.7f,46.7f,0.9f},{25.2f,55.3f,0.95f},{25.3f,51.5f,0.8f},
        {35.7f,51.4f,0.9f},{33.3f,44.4f,0.8f},{32.1f,34.8f,0.85f},{33.9f,35.5f,0.7f},{21.5f,39.2f,0.8f},
        {33.6f,-7.6f,0.75f},{36.8f,3.1f,0.75f},{36.8f,10.2f,0.7f},{6.5f,3.4f,0.9f},{-1.3f,36.8f,0.75f},
        {9.0f,38.7f,0.7f},{-26.2f,28.0f,0.95f},{-33.9f,18.4f,0.75f},{-4.3f,15.3f,0.65f},{14.7f,-17.4f,0.65f},
        // South & Southeast Asia
        {28.6f,77.2f,1.0f},{19.1f,72.9f,1.0f},{22.6f,88.4f,0.95f},{13.1f,80.3f,0.9f},{12.9f,77.6f,0.95f},
        {17.4f,78.5f,0.9f},{23.0f,72.6f,0.85f},{26.9f,75.8f,0.8f},{31.5f,74.3f,0.9f},{24.9f,67.0f,0.9f},
        {23.8f,90.4f,0.85f},{6.9f,79.9f,0.75f},{27.7f,85.3f,0.65f},{13.8f,100.5f,0.95f},{10.8f,106.7f,0.9f},
        {21.0f,105.8f,0.85f},{3.1f,101.7f,0.9f},{1.4f,103.8f,0.95f},{-6.2f,106.8f,1.0f},{-7.3f,112.7f,0.8f},
        {14.6f,121.0f,0.95f},{16.8f,96.2f,0.65f},
        // East & Central Asia + Oceania
        {39.9f,116.4f,1.0f},{31.2f,121.5f,1.0f},{23.1f,113.3f,1.0f},{22.3f,114.2f,1.0f},{30.6f,104.1f,0.9f},
        {30.6f,114.3f,0.9f},{34.3f,108.9f,0.85f},{29.6f,106.5f,0.85f},{32.1f,118.8f,0.9f},{36.1f,120.4f,0.85f},
        {41.8f,123.4f,0.8f},{45.8f,126.5f,0.75f},{25.0f,121.5f,0.95f},{37.6f,127.0f,1.0f},{35.2f,129.1f,0.85f},
        {35.7f,139.7f,1.0f},{34.7f,135.5f,0.95f},{35.2f,136.9f,0.85f},{43.1f,141.4f,0.75f},{33.6f,130.4f,0.8f},
        {41.3f,69.3f,0.7f},{43.2f,76.9f,0.65f},{55.0f,82.9f,0.7f},{56.8f,60.6f,0.7f},{43.1f,131.9f,0.6f},
        {-33.9f,151.2f,0.9f},{-37.8f,145.0f,0.9f},{-27.5f,153.0f,0.8f},{-31.9f,115.9f,0.75f},{-36.8f,174.8f,0.75f},
        // Americas
        {40.7f,-74.0f,1.0f},{42.4f,-71.1f,0.9f},{38.9f,-77.0f,0.9f},{39.9f,-75.2f,0.85f},{41.9f,-87.6f,0.95f},
        {43.7f,-79.4f,0.9f},{45.5f,-73.6f,0.85f},{33.7f,-84.4f,0.85f},{25.8f,-80.2f,0.9f},{29.8f,-95.4f,0.95f},
        {32.8f,-96.8f,0.95f},{33.4f,-112.1f,0.85f},{34.1f,-118.2f,1.0f},{37.8f,-122.4f,0.95f},{47.6f,-122.3f,0.85f},
        {49.3f,-123.1f,0.8f},{39.7f,-105.0f,0.8f},{44.9f,-93.3f,0.75f},{19.4f,-99.1f,1.0f},{25.7f,-100.3f,0.85f},
        {20.7f,-103.3f,0.8f},{23.1f,-82.4f,0.7f},{18.5f,-69.9f,0.7f},{4.7f,-74.1f,0.85f},{10.5f,-66.9f,0.75f},
        {-12.0f,-77.0f,0.85f},{-33.4f,-70.6f,0.85f},{-34.6f,-58.4f,0.95f},{-23.5f,-46.6f,1.0f},{-22.9f,-43.2f,0.95f},
        {-15.8f,-47.9f,0.75f},{-3.7f,-38.5f,0.75f},{-8.1f,-34.9f,0.75f},{-30.0f,-51.2f,0.75f},
    };
    count = sizeof(kCities) / sizeof(kCities[0]);
    return kCities;
}

struct HistoryPin {
    int month, day;
    double lat, lon;
    const char* title;
};

inline HistoryPin onThisDayPin(double unixSec, int tzOff) {
    static const HistoryPin kPins[] = {
        { 1,  7,  45.4,   11.9, "1610 \xC2\xB7 Galileo spots Jupiter's moons (Padua)" },
        { 1, 20,  28.5,  -80.6, "1969 \xC2\xB7 First deep-space pulsar signals charted" },
        { 2,  3,  45.9,   63.3, "1966 \xC2\xB7 Luna 9 lands softly on the Moon" },
        { 2, 18,  35.2, -111.7, "1930 \xC2\xB7 Pluto discovered at Lowell Observatory" },
        { 3, 13,  51.4,   -2.4, "1781 \xC2\xB7 William Herschel discovers Uranus (Bath)" },
        { 3, 25,  52.1,    4.3, "1655 \xC2\xB7 Christiaan Huygens discovers Titan" },
        { 4, 10,  22.3, -155.5, "2019 \xC2\xB7 First black hole image unveiled (M87*)" },
        { 4, 12,  45.9,   63.3, "1961 \xC2\xB7 First human orbits Earth (Baikonur)" },
        { 4, 24,  28.6,  -80.6, "1990 \xC2\xB7 Hubble Space Telescope launches" },
        { 5,  5,  28.5,  -80.6, "1961 \xC2\xB7 Freedom 7 reaches space (Cape Canaveral)" },
        { 5, 29,   0.3,    6.7, "1919 \xC2\xB7 Solar eclipse confirms relativity (Pr\xC3\xADncipe)" },
        { 6, 15,  37.9,   23.7, "240 BC \xC2\xB7 Eratosthenes measures Earth's circumference" },
        { 6, 28,  51.5,    0.0, "1675 \xC2\xB7 Royal Observatory founded at Greenwich" },
        { 7,  4,  34.2, -118.2, "1997 \xC2\xB7 Pathfinder & Sojourner arrive on Mars" },
        { 7, 20,  28.6,  -80.6, "1969 \xC2\xB7 Apollo 11 lands on the Sea of Tranquility" },
        { 8,  6,  34.2, -118.2, "2012 \xC2\xB7 Curiosity rover touches down in Gale Crater" },
        { 8, 20,  28.5,  -80.6, "1977 \xC2\xB7 Voyager 2 begins its Grand Tour" },
        { 9,  5,  28.5,  -80.6, "1977 \xC2\xB7 Voyager 1 launches toward interstellar space" },
        { 9, 23,  52.5,   13.4, "1846 \xC2\xB7 Neptune observed at Berlin Observatory" },
        {10,  4,  45.9,   63.3, "1957 \xC2\xB7 Sputnik 1 opens the Space Age" },
        {10, 13,  51.5,    0.0, "1884 \xC2\xB7 Greenwich chosen as the Prime Meridian" },
        {10, 15,  28.5,  -80.6, "1997 \xC2\xB7 Cassini-Huygens departs for Saturn" },
        {11,  2,  45.9,   63.3, "2000 \xC2\xB7 Continuous human presence begins on the ISS" },
        {11, 20,  45.9,   63.3, "1998 \xC2\xB7 Zarya module launches to start the ISS" },
        {12,  7,  28.6,  -80.6, "1972 \xC2\xB7 Apollo 17 photographs the Blue Marble" },
        {12, 20,  28.6,  -80.6, "1968 \xC2\xB7 Apollo 8 readies for first lunar orbit" },
        {12, 25,   5.2,  -52.8, "2021 \xC2\xB7 James Webb Space Telescope launches (Kourou)" },
    };
    const util::LocalTime L = util::toLocal(unixSec, tzOff);
    const int doy = L.m * 31 + L.d;
    int bestIdx = 0, bestDiff = 9999;
    for (int i = 0; i < (int)(sizeof(kPins) / sizeof(kPins[0])); ++i) {
        const int pd = kPins[i].month * 31 + kPins[i].day;
        int d = std::abs(pd - doy);
        d = std::min(d, 372 - d);
        if (d < bestDiff) { bestDiff = d; bestIdx = i; }
    }
    return kPins[bestIdx];
}

struct MigrationRoute {
    const char* name;
    int northMonthsStart;   // months moving toward pt[count-1] (e.g. 3..6 = spring northward)
    int northMonthsEnd;
    int count;
    float lat[6];
    float lon[6];
};

inline const MigrationRoute* migrationCatalog(size_t& count) {
    static const MigrationRoute kRoutes[] = {
        // Arctic Tern: Antarctic pack ice -> Greenland/Iceland (Mar-Jun north, Aug-Nov south)
        {"ARCTIC TERN",      3, 7, 6, {-66.f,-35.f, -5.f, 22.f, 52.f, 68.f}, {-35.f,-18.f,-18.f,-22.f,-28.f,-22.f}},
        // Humpback Whales (Pacific): Hawaii/Mexico -> Alaska feeding grounds
        {"HUMPBACK WHALES",  3, 7, 5, { 21.f, 30.f, 41.f, 52.f, 58.f,  0.f}, {-156.f,-148.f,-143.f,-145.f,-151.f, 0.f}},
        // Monarch Butterfly: Central Mexico -> Great Lakes
        {"MONARCHS",         3, 7, 5, { 19.f, 27.f, 35.f, 41.f, 44.f,  0.f}, {-100.f, -99.f, -94.f, -87.f, -80.f, 0.f}},
        // Bar-tailed Godwit: New Zealand -> Yellow Sea -> Alaska
        {"BAR-TAILED GODWIT",3, 6, 5, {-38.f,-18.f,  8.f, 34.f, 61.f,  0.f}, { 174.f, 162.f, 144.f, 124.f,-164.f, 0.f}},
        // Southern Humpbacks: Antarctica -> Coral Sea / Eastern Australia
        {"SOUTHERN WHALES",  5, 9, 5, {-62.f,-48.f,-35.f,-25.f,-18.f,  0.f}, { 154.f, 155.f, 153.f, 154.f, 149.f, 0.f}},
        // Blue Whales (Indian Ocean): Sri Lanka / Maldives <-> Arabian Sea
        {"BLUE WHALES",      4, 9, 4, {  5.f,  9.f, 14.f, 18.f,  0.f,  0.f}, {  81.f,  73.f,  66.f,  60.f,   0.f, 0.f}},
    };
    count = sizeof(kRoutes) / sizeof(kRoutes[0]);
    return kRoutes;
}

// Soft crystalline harmonic chime for ISS flyover moment (zero external assets)
inline void playIssFlyoverChime() {
#ifdef _WIN32
    std::thread([]() {
        constexpr int sr = 44100;
        constexpr float dur = 2.6f;
        const int n = (int)(sr * dur);
        std::vector<int16_t> pcm((size_t)n * 2u, 0);
        struct P { float f, a, d, pan; };
        static const P ps[4] = {
            {528.0f, 0.24f, 1.35f,  0.00f},
            {792.0f, 0.14f, 1.80f, -0.22f},
            {1056.f, 0.10f, 2.30f,  0.22f},
            {1584.f, 0.05f, 3.10f,  0.00f},
        };
        for (int i = 0; i < n; ++i) {
            const float t = (float)i / (float)sr;
            const float atk = std::min(1.f, t / 0.03f);
            const float tail = t > (dur - 0.35f) ? std::max(0.f, (dur - t) / 0.35f) : 1.f;
            float L = 0.f, R = 0.f;
            for (const P& p : ps) {
                const float env = std::exp(-t * p.d) * atk * tail;
                const float s = std::sin(6.2831853f * p.f * t) * p.a * env;
                L += s * (1.f - std::max(0.f, p.pan));
                R += s * (1.f + std::min(0.f, p.pan));
            }
            pcm[(size_t)i * 2u]     = (int16_t)std::max(-32767, std::min(32767, (int)std::lround(L * 0.62f * 32767.f)));
            pcm[(size_t)i * 2u + 1] = (int16_t)std::max(-32767, std::min(32767, (int)std::lround(R * 0.62f * 32767.f)));
        }
        WAVEFORMATEX wf{};
        wf.wFormatTag = WAVE_FORMAT_PCM; wf.nChannels = 2; wf.nSamplesPerSec = sr;
        wf.wBitsPerSample = 16; wf.nBlockAlign = 4; wf.nAvgBytesPerSec = sr * 4;
        HWAVEOUT hwo = nullptr;
        if (waveOutOpen(&hwo, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR || !hwo) return;
        WAVEHDR wh{}; wh.lpData = (LPSTR)pcm.data(); wh.dwBufferLength = (DWORD)(pcm.size() * sizeof(int16_t));
        if (waveOutPrepareHeader(hwo, &wh, sizeof(wh)) == MMSYSERR_NOERROR) {
            if (waveOutWrite(hwo, &wh, sizeof(wh)) == MMSYSERR_NOERROR) while ((wh.dwFlags & WHDR_DONE) == 0) Sleep(25);
            waveOutUnprepareHeader(hwo, &wh, sizeof(wh));
        }
        waveOutClose(hwo);
    }).detach();
#endif
}

// ============================================================================
//  Non-Blocking Background Poller (CelesTrak GP + Crew + NOAA OVATION + USGS + opt-in NASA GIBS)
// ============================================================================
#ifdef _WIN32
class Poller {
public:
    struct Shared {
        std::mutex mx;
        LiveData data;
        bool needSats = true;
        bool needCrew = true;
        bool needOvation = false;
        bool needEarthImg = false;
        std::wstring cacheDir;
        std::atomic<bool> stop{false};
        std::atomic<bool> wake{false};
        std::atomic<bool> done{false};
        Shared() { fillDefaultOrbits(data.sats); }
    };

    Poller() : sh_(std::make_shared<Shared>()) {}
    ~Poller() { stopAsync(); finish(400); }

    void configure(const std::wstring& cacheDir, bool wantSats, bool wantCrew, bool wantOvation, bool wantEarthImg) {
        std::lock_guard<std::mutex> lk(sh_->mx);
        if (!cacheDir.empty()) sh_->cacheDir = cacheDir;
        sh_->needSats = wantSats;
        sh_->needCrew = wantCrew;
        sh_->needOvation = wantOvation;
        sh_->needEarthImg = wantEarthImg;
        sh_->wake.store(true);
    }

    void start() {
        if (started_) return;
        started_ = true;
        sh_->done.store(false);
        auto sh = sh_;
        th_ = std::thread([sh]() { workerLoop(sh); sh->done.store(true); });
    }

    void stopAsync() {
        sh_->stop.store(true);
        sh_->wake.store(true);
    }

    bool finish(int waitMs = 600) {
        if (!started_) return true;
        sh_->stop.store(true);
        sh_->wake.store(true);
        for (int i = 0; i < waitMs / 10; ++i) {
            if (sh_->done.load()) break;
            Sleep(10);
        }
        const bool ok = sh_->done.load();
        if (th_.joinable()) {
            if (ok) th_.join();
            else th_.detach();
        }
        started_ = false;
        return ok;
    }

    void snapshot(LiveData& out) const {
        std::lock_guard<std::mutex> lk(sh_->mx);
        out = sh_->data;
    }

private:
    std::shared_ptr<Shared> sh_;
    std::thread th_;
    bool started_ = false;

    static bool httpGet(const wchar_t* host, const wchar_t* path, std::string& out, const std::atomic<bool>& stop, size_t maxBytes = 2u * 1024u * 1024u) {
        out.clear();
        HINTERNET hSess = WinHttpOpen(L"Meridian/3.0.5.7", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!hSess) hSess = WinHttpOpen(L"Meridian/3.0.5.7", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!hSess) return false;
        WinHttpSetTimeouts(hSess, 6000, 8000, 8000, 12000);
        HINTERNET hConn = WinHttpConnect(hSess, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (!hConn) { WinHttpCloseHandle(hSess); return false; }
        HINTERNET hReq = WinHttpOpenRequest(hConn, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (!hReq) { WinHttpCloseHandle(hConn); WinHttpCloseHandle(hSess); return false; }
        bool ok = false;
        const ULONGLONG deadline = GetTickCount64() + (maxBytes > 512u * 1024u ? 60000ULL : 45000ULL);
        if (WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(hReq, nullptr)) {
            DWORD status = 0, ssz = sizeof(status);
            WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &ssz, WINHTTP_NO_HEADER_INDEX);
            if (status == 200) {
                char buf[16384];
                bool readOk = true;
                for (;;) {
                    if (stop.load() || GetTickCount64() >= deadline) { readOk = false; break; }
                    DWORD avail = 0;
                    if (!WinHttpQueryDataAvailable(hReq, &avail)) { readOk = false; break; }
                    if (avail == 0) break;
                    if (stop.load() || GetTickCount64() >= deadline) { readOk = false; break; }
                    const DWORD want = std::min<DWORD>(avail, sizeof(buf));
                    DWORD got = 0;
                    if (!WinHttpReadData(hReq, buf, want, &got)) { readOk = false; break; }
                    if (got == 0) break;
                    if (out.size() + got > maxBytes) { readOk = false; break; }
                    out.append(buf, got);
                }
                if (!readOk) out.clear();
                ok = readOk && !stop.load() && !out.empty();
            }
        }
        WinHttpCloseHandle(hReq);
        WinHttpCloseHandle(hConn);
        WinHttpCloseHandle(hSess);
        return ok;
    }

    static double unixNowSec() {
        FILETIME ft{}; GetSystemTimeAsFileTime(&ft);
        ULARGE_INTEGER u{}; u.LowPart = ft.dwLowDateTime; u.HighPart = ft.dwHighDateTime;
        return (double)(u.QuadPart - 116444736000000000ULL) / 1e7;
    }

    static double monoNowSec() {
        return (double)GetTickCount64() / 1000.0;
    }

    static void workerLoop(std::shared_ptr<Shared> sh) {
        double nextSats = 0.0, nextCrew = 0.0, nextOv = 0.0, nextEarth = 0.0;
        static const int kNorads[SAT_COUNT] = {25544, 48274, 20580, 43013, 25994};
        while (!sh->stop.load()) {
            const double now = unixNowSec();
            const double mono = monoNowSec();
            bool wSats, wCrew, wOv, wEarth;
            std::wstring cDir;
            {
                std::lock_guard<std::mutex> lk(sh->mx);
                wSats = sh->needSats; wCrew = sh->needCrew; wOv = sh->needOvation;
                wEarth = sh->needEarthImg; cDir = sh->cacheDir;
            }
            sh->wake.store(false);

            // 1. CelesTrak GP elements (refreshed at most every 6 hours to respect CelesTrak etiquette)
            if (wSats && mono >= nextSats && !sh->stop.load()) {
                bool anyOk = false;
                for (int i = 0; i < SAT_COUNT && !sh->stop.load(); ++i) {
                    wchar_t path[128];
                    swprintf(path, 128, L"/NORAD/elements/gp.php?CATNR=%d&FORMAT=json", kNorads[i]);
                    std::string body;
                    if (httpGet(L"celestrak.org", path, body, sh->stop, 65536)) {
                        OrbitElem el;
                        { std::lock_guard<std::mutex> lk(sh->mx); el = sh->data.sats[i]; }
                        if (parseCelestrakJson(body, el)) {
                            std::lock_guard<std::mutex> lk(sh->mx);
                            sh->data.sats[i] = el;
                            sh->data.satsFetched = now;
                            anyOk = true;
                        }
                    }
                }
                nextSats = monoNowSec() + (anyOk ? 6.0 * 3600.0 : 900.0);
            }

            // 2. People in space (refreshed every 6 hours)
            if (wCrew && mono >= nextCrew && !sh->stop.load()) {
                std::string body;
                bool ok = false;
                if (httpGet(L"corquaid.github.io", L"/international-space-station-APIs/JSON/people-in-space.json", body, sh->stop, 131072)) {
                    int n = 0, ex = 0;
                    if (parseCrewJson(body, n, ex)) {
                        std::lock_guard<std::mutex> lk(sh->mx);
                        sh->data.crewCount = n;
                        if (ex > 0) sh->data.issExpedition = ex;
                        sh->data.crewLive = true;
                        sh->data.crewFetched = now;
                        ok = true;
                    }
                }
                nextCrew = monoNowSec() + (ok ? 6.0 * 3600.0 : 1200.0);
            }

            // 3. NOAA SWPC OVATION aurora probability grid (refreshed every 30 min)
            if (wOv && mono >= nextOv && !sh->stop.load()) {
                std::string body;
                bool ok = false;
                if (httpGet(L"services.swpc.noaa.gov", L"/json/ovation_aurora_latest.json", body, sh->stop, 1800000)) {
                    std::vector<uint8_t> grid;
                    if (parseOvationJson(body, grid)) {
                        std::lock_guard<std::mutex> lk(sh->mx);
                        sh->data.ovationGrid = std::move(grid);
                        sh->data.ovationFetched = now;
                        ok = true;
                    }
                }
                nextOv = monoNowSec() + (ok ? 1800.0 : 600.0);
            }

            // 4. Opt-in NASA GIBS VIIRS Black Marble night-lights JPEG (cached once per 7 days)
            // (Global earthquakes & tropical storms share Meridian's core quakes::Poller and StormWorker — zero duplicate downloads!)
            if (wEarth && !cDir.empty() && mono >= nextEarth && !sh->stop.load()) {
                const DWORD dirAttr = GetFileAttributesW(cDir.c_str());
                const bool safeDir = (dirAttr != INVALID_FILE_ATTRIBUTES && (dirAttr & FILE_ATTRIBUTE_DIRECTORY) != 0 && (dirAttr & FILE_ATTRIBUTE_REPARSE_POINT) == 0);
                const std::wstring dst = cDir + L"\\world_earth_bm.jpg";
                bool haveFile = false;
                WIN32_FILE_ATTRIBUTE_DATA fad{};
                if (safeDir && GetFileAttributesExW(dst.c_str(), GetFileExInfoStandard, &fad) &&
                    !(fad.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) && fad.nFileSizeLow > 4000) {
                    haveFile = true;
                }
                if (safeDir && !haveFile) {
                    std::string jpg;
                    if (httpGet(L"gibs.earthdata.nasa.gov",
                                L"/wms/epsg4326/best/wms.cgi?SERVICE=WMS&VERSION=1.3.0&REQUEST=GetMap&LAYERS=VIIRS_Black_Marble&CRS=EPSG:4326&BBOX=-90,-180,90,180&WIDTH=1920&HEIGHT=960&FORMAT=image/jpeg&TIME=2016-01-01",
                                jpg, sh->stop, 2u * 1024u * 1024u) && jpg.size() > 4000 && (uint8_t)jpg[0] == 0xFF && (uint8_t)jpg[1] == 0xD8) {
                        const std::wstring tmp = dst + L".tmp";
                        const DWORD tmpAttr = GetFileAttributesW(tmp.c_str());
                        const DWORD dstAttr = GetFileAttributesW(dst.c_str());
                        const bool pathsSafe =
                            (tmpAttr == INVALID_FILE_ATTRIBUTES || !(tmpAttr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) &&
                            (dstAttr == INVALID_FILE_ATTRIBUTES || !(dstAttr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)));
                        if (pathsSafe) {
                            HANDLE hf = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                                    FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
                            if (hf != INVALID_HANDLE_VALUE) {
                                DWORD wr = 0;
                                const bool wOk = WriteFile(hf, jpg.data(), (DWORD)jpg.size(), &wr, nullptr) != FALSE && wr == jpg.size() && FlushFileBuffers(hf) != FALSE;
                                CloseHandle(hf);
                                if (wOk && MoveFileExW(tmp.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) haveFile = true;
                                else DeleteFileW(tmp.c_str());
                            }
                        }
                    }
                }
                if (haveFile) {
                    std::lock_guard<std::mutex> lk(sh->mx);
                    if (sh->data.earthImgPath != dst) {
                        sh->data.earthImgPath = dst;
                        ++sh->data.earthImgGen;
                    }
                }
                nextEarth = monoNowSec() + (haveFile ? 24.0 * 3600.0 : 1800.0);
            }

            // Sleep quietly in short 250ms ticks so shutdown or Settings toggle wakes immediately
            for (int k = 0; k < 20 && !sh->stop.load() && !sh->wake.load(); ++k) Sleep(250);
        }
    }
};
#endif

} // namespace world
