// Opt-in fast earthquake alerts (USGS global GeoJSON summary feed + 100% local Haversine filtering).
#include "quakes.h"
#include "minijson.h"
#include "astro.h"
#include "util.h"
#ifdef _WIN32
#include "weather.h"
#endif
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace quakes {

namespace {

constexpr double kPi = 3.14159265358979323846;
double rad(double d) { return d * kPi / 180.0; }
double deg(double r) { return r * 180.0 / kPi; }

} // namespace

double distanceKm(double lat1, double lon1, double lat2, double lon2) {
    const double dLat = rad(lat2 - lat1), dLon = rad(lon2 - lon1);
    const double a = std::sin(dLat * 0.5) * std::sin(dLat * 0.5) +
                     std::cos(rad(lat1)) * std::cos(rad(lat2)) * std::sin(dLon * 0.5) * std::sin(dLon * 0.5);
    return 6371.0 * 2.0 * std::atan2(std::sqrt(std::max(0.0, a)), std::sqrt(std::max(0.0, 1.0 - a)));
}

double bearingDeg(double lat1, double lon1, double lat2, double lon2) {
    const double f1 = rad(lat1), f2 = rad(lat2), dl = rad(lon2 - lon1);
    const double y = std::sin(dl) * std::cos(f2);
    const double x = std::cos(f1) * std::sin(f2) - std::sin(f1) * std::cos(f2) * std::cos(dl);
    return astro::norm360(deg(std::atan2(y, x)));
}

const char* compass(double d) {
    static const char* const kPts[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    if (!std::isfinite(d)) return "N";
    return kPts[((int)std::floor(astro::norm360(d) / 45.0 + 0.5)) & 7];
}

bool parseUsgsGeoJson(const std::string& json, double now, Data& out, std::string& err) {
    mj::Value root;
    if (!mj::parse(json, root, err)) return false;
    if (root.type != mj::Value::Object) { err = "unexpected USGS response"; return false; }
    const mj::Value* feats = root.get("features");
    if (!feats || feats->type != mj::Value::Array) { err = "no features array"; return false; }

    Data d;
    d.valid = true;
    d.fetched = now;
    d.source = "USGS";
    d.list.reserve(feats->arr.size());

    for (const mj::Value& feat : feats->arr) {
        if (feat.type != mj::Value::Object) continue;
        const mj::Value* props = feat.get("properties");
        const mj::Value* geom = feat.get("geometry");
        if (!props || props->type != mj::Value::Object || !geom || geom->type != mj::Value::Object) continue;

        const mj::Value* magV = props->get("mag");
        const mj::Value* timeV = props->get("time");
        const mj::Value* coords = geom->get("coordinates");
        if (!magV || magV->type != mj::Value::Number || !std::isfinite(magV->num) || magV->num < -3.0 || magV->num > 12.0) continue;
        if (!timeV || timeV->type != mj::Value::Number || !std::isfinite(timeV->num) || timeV->num <= 0.0 || timeV->num > 7.26e12) continue;
        if (!coords || coords->type != mj::Value::Array || coords->arr.size() < 2) continue;
        if (coords->arr[0].type != mj::Value::Number || coords->arr[1].type != mj::Value::Number) continue;

        const double lon = coords->arr[0].num;
        const double lat = coords->arr[1].num;
        if (!std::isfinite(lat) || !std::isfinite(lon) || std::fabs(lat) > 90.0 || std::fabs(lon) > 180.0) continue;

        // Ignore non-earthquake event types (quarry blasts, explosions) when explicitly tagged otherwise
        if (const mj::Value* typ = props->get("type"); typ && typ->type == mj::Value::String && !typ->str.empty()) {
            if (typ->str != "earthquake") continue;
        }

        auto validId = [](const std::string& raw) -> std::string {
            std::string s = util::trim(raw);
            if (s.empty() || s.size() > 64) return {};
            for (unsigned char c : s) {
                if (c < 0x21u || c > 0x7Eu || c == ',' || c == '@' || c == '=') return {};
            }
            return s;
        };
        Quake q;
        if (const mj::Value* idV = feat.get("id"); idV && idV->type == mj::Value::String) q.id = validId(idV->str);
        if (q.id.empty()) {
            if (const mj::Value* codeV = props->get("code"); codeV && codeV->type == mj::Value::String) q.id = validId(codeV->str);
        }
        if (q.id.empty()) {
            q.id = util::fmt("eq_%.0f_%.2f_%.2f", timeV->num, lat, lon);
        }
        q.mag = magV->num;
        q.timeSec = timeV->num / 1000.0;
        if (now > 0.0 && q.timeSec > now + 15.0 * 60.0) continue; // ignore far-future corrupt timestamps
        q.lat = lat;
        q.lon = lon;
        q.depthKm = (coords->arr.size() >= 3 && coords->arr[2].type == mj::Value::Number && std::isfinite(coords->arr[2].num))
            ? std::max(0.0, coords->arr[2].num) : 0.0;
        if (const mj::Value* pl = props->get("place"); pl && pl->type == mj::Value::String) q.place = util::trim(pl->str);
        if (const mj::Value* ts = props->get("tsunami"); ts && ts->type == mj::Value::Number) q.tsunami = (ts->num > 0.5);
        if (const mj::Value* al = props->get("alert"); al && al->type == mj::Value::String) q.alert = al->str;
        d.list.push_back(std::move(q));
    }

    out = std::move(d);
    return true;
}

std::vector<Quake> filterNear(const std::vector<Quake>& all, double lat, double lon,
                              double radiusKm, double minMag, double now, double maxAgeSec) {
    std::vector<Quake> near;
    const double radCap = std::max(50.0, std::min(20000.0, radiusKm));
    for (const Quake& src : all) {
        if (!std::isfinite(src.mag) || !std::isfinite(src.lat) || !std::isfinite(src.lon) || !std::isfinite(src.timeSec)) continue;
        if (std::fabs(src.lat) > 90.0 || std::fabs(src.lon) > 180.0) continue;
        if (src.mag < minMag - 1e-6) continue;
        if (now > 0.0 && src.timeSec > 0.0) {
            const double age = now - src.timeSec;
            if (age > maxAgeSec || age < -15.0 * 60.0) continue;
        }
        const double dist = distanceKm(lat, lon, src.lat, src.lon);
        if (dist > radCap) continue;
        Quake q = src;
        q.distKm = dist;
        q.bearing = bearingDeg(lat, lon, src.lat, src.lon);
        near.push_back(std::move(q));
    }
    // Strict, total, transitive lexicographic order: newest first, then stronger, then closer, then id.
    std::sort(near.begin(), near.end(), [](const Quake& a, const Quake& b) {
        if (a.timeSec != b.timeSec) return a.timeSec > b.timeSec;
        if (a.mag != b.mag) return a.mag > b.mag;
        if (a.distKm != b.distKm) return a.distKm < b.distKm;
        return a.id < b.id;
    });
    return near;
}

std::string where(const Quake& q) {
    if (q.distKm < 15.0) return "nearby";
    return util::fmt("%.0f km %s", std::round(q.distKm / 5.0) * 5.0, compass(q.bearing));
}

std::string ageText(double timeSec, double now) {
    if (timeSec <= 0.0 || now <= 0.0) return "";
    const double age = std::max(0.0, now - timeSec);
    if (age < 90.0) return "just now";
    if (age < 3600.0) return util::fmt("%dm ago", (int)std::lround(age / 60.0));
    if (age < 48.0 * 3600.0) return util::fmt("%dh ago", (int)std::lround(age / 3600.0));
    return util::fmt("%dd ago", (int)std::lround(age / 86400.0));
}

const char* severityLabel(double mag, bool /*tsunamiInfo*/) {
    // USGS properties.tsunami is an informational link flag, NOT an official warning/advisory.
    // Standard USGS / Earthquakes Canada magnitude classification (distinct from local felt intensity).
    if (mag >= 8.0) return "GREAT EARTHQUAKE";
    if (mag >= 7.0) return "MAJOR EARTHQUAKE";
    if (mag >= 6.0) return "STRONG EARTHQUAKE";
    if (mag >= 5.0) return "MODERATE EARTHQUAKE";
    if (mag >= 4.0) return "LIGHT EARTHQUAKE";
    return "MINOR EARTHQUAKE";
}

#ifdef _WIN32
bool fetch(double now, Data& out, std::string& err) {
    // Public global summary feeds only — user coordinates are NEVER transmitted.
    // Fallback order preserves M3.5+ coverage via 1.0_day before degrading to 4.5_day (with explicit feedMinMag tagging).
    const std::string ua = weather::userAgentBase() + " (always-on clock)";
    struct FeedSpec { const char* path; double minMag; };
    static const FeedSpec kFeeds[] = {
        {"/earthquakes/feed/v1.0/summary/2.5_day.geojson", 2.5},
        {"/earthquakes/feed/v1.0/summary/1.0_day.geojson", 1.0},
        {"/earthquakes/feed/v1.0/summary/4.5_day.geojson", 4.5},
    };
    std::string firstErr;
    for (const FeedSpec& fs : kFeeds) {
        std::string body, e;
        if (weather::httpGet(L"earthquake.usgs.gov", fs.path, true, ua, body, e)) {
            if (parseUsgsGeoJson(body, now, out, e)) {
                out.feedMinMag = fs.minMag;
                return true;
            }
        }
        if (weather::cancelled()) { err = "cancelled"; return false; }
        if (firstErr.empty() && !e.empty()) firstErr = e;
    }
    err = "USGS: " + (!firstErr.empty() ? firstErr : std::string("no answer"));
    return false;
}
#endif

} // namespace quakes
