// Opt-in fast earthquake alerts using public USGS global GeoJSON summary feeds.
// Privacy-first: off by default; when enabled, fetches global feed without ever transmitting user coordinates,
// and performs all Haversine distance, bearing, magnitude, and age filtering strictly locally on this PC.
#pragma once
#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>
#include <functional>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <atomic>
#include <chrono>

namespace quakes {

struct Quake {
    std::string id;              // unique USGS event id (e.g. "us7000abcd")
    double mag = 0.0;            // Richter / moment magnitude
    std::string place;           // USGS place description (e.g. "120 km SW of Galle, Sri Lanka")
    double timeSec = 0.0;        // event origin time (UTC unix seconds)
    double lat = 0.0, lon = 0.0; // epicenter coordinates
    double depthKm = 0.0;        // hypocenter depth in km
    bool tsunami = false;        // USGS tsunami-info link flag (informational only; NOT an official tsunami warning/advisory)
    std::string alert;           // PAGER alert level ("green", "yellow", "orange", "red", or "")
    double distKm = 0.0;         // great-circle distance from observer (computed locally)
    double bearing = 0.0;        // initial bearing from observer in degrees (0=N, 90=E)
};

constexpr double kUrgentMaxAgeSec = 20.0 * 60.0;   // only fresh events (<= 20m old) trigger urgent banners or sound

struct Data {
    bool valid = false;
    double fetched = 0.0;        // unix time fetched
    double feedMinMag = 2.5;     // minimum magnitude covered by the fetched USGS feed (e.g. 2.5, 1.0, or 4.5 backup)
    std::string source;          // "USGS"
    std::vector<Quake> list;     // global events from feed
};

// Parse USGS GeoJSON FeatureCollection (e.g. 2.5_day.geojson / 4.5_day.geojson). Portable C++17.
bool parseUsgsGeoJson(const std::string& json, double now, Data& out, std::string& err);

// Local Haversine geometry and filtering (never sends coordinates to any server).
double distanceKm(double lat1, double lon1, double lat2, double lon2);
double bearingDeg(double lat1, double lon1, double lat2, double lon2);
const char* compass(double deg);

// Filter global events locally to those within `radiusKm`, magnitude >= `minMag`, and age <= `maxAgeSec`.
// Returns matching events sorted newest first (ties broken by higher magnitude, then closer distance).
std::vector<Quake> filterNear(const std::vector<Quake>& all, double lat, double lon,
                              double radiusKm, double minMag, double now, double maxAgeSec = 24.0 * 3600.0);

// Formatting helpers for banner and Today panel.
std::string where(const Quake& q);                       // "380 km SE"
std::string ageText(double timeSec, double now);         // "just now", "3m ago", "2h ago"
const char* severityLabel(double mag, bool tsunami);     // "GREAT EARTHQUAKE", "MAJOR EARTHQUAKE", "STRONG EARTHQUAKE", ...

// Fast background USGS poller (disabled by default: zero network traffic until enabled).
// Worker thread owns a shared_ptr<State> so even if a scoped Poller is destroyed while a fetch stalls past finish(),
// the detached worker never touches freed stack/member memory.
class Poller {
public:
    using FetchFn = std::function<bool(double now, Data& out, std::string& err)>;
    using NowFn   = std::function<double()>;
    using LogFn   = std::function<void(const std::string&)>;

private:
    struct State {
        std::mutex mu;
        std::condition_variable cv;
        bool stop = false, refresh = false, oneShot = false, ready = false, busy = false, enabled = false, intervalChanged = false;
        Data result;
        double lastTry = 0.0, lastOk = 0.0;
        std::string lastErr;
        double pollIntervalSec = 60.0;    // fast 60-second seismic polling when enabled
        double retryBaseSec = 15.0;       // quick retry on transient drop, capped at pollIntervalSec * 5
        std::atomic<bool> exited{true};
        FetchFn fetchFn;
        NowFn nowFn;
        LogFn logFn;
    };
    std::shared_ptr<State> st_ = std::make_shared<State>();

public:
    std::mutex& mu = st_->mu;
    std::condition_variable& cv = st_->cv;
    bool& stop = st_->stop;
    bool& refresh = st_->refresh;
    bool& oneShot = st_->oneShot;
    bool& ready = st_->ready;
    bool& busy = st_->busy;
    bool& enabled = st_->enabled;
    Data& result = st_->result;
    double& lastTry = st_->lastTry;
    double& lastOk = st_->lastOk;
    std::string& lastErr = st_->lastErr;
    double& pollIntervalSec = st_->pollIntervalSec;
    double& retryBaseSec = st_->retryBaseSec;
    std::thread th;
    std::atomic<bool>& exited = st_->exited;

    Poller() = default;
    Poller(const Poller&) = delete;
    Poller& operator=(const Poller&) = delete;
    ~Poller() { stopAsync(); finish(200); }

    void start(FetchFn fetchFn, NowFn nowFn, LogFn logFn = {}) {
        if (th.joinable()) { stopAsync(); finish(200); }
        {
            std::lock_guard<std::mutex> l(st_->mu);
            st_->fetchFn = std::move(fetchFn);
            st_->nowFn = std::move(nowFn);
            st_->logFn = std::move(logFn);
            st_->stop = false;
        }
        st_->exited = false;
        std::shared_ptr<State> st = st_;
        th = std::thread([st = std::move(st)]() mutable { runLoop(std::move(st)); });
    }
    void stopAsync() { { std::lock_guard<std::mutex> l(st_->mu); st_->stop = true; } st_->cv.notify_all(); }
    bool isEnabled() { std::lock_guard<std::mutex> l(st_->mu); return st_->enabled; }
    bool finish(unsigned waitMs) {
        if (!th.joinable()) return true;
        const auto t0 = std::chrono::steady_clock::now();
        while (!st_->exited && std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count() < (long long)waitMs) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if (st_->exited) { th.join(); return true; }
        th.detach();
        return false;
    }
    void configure(bool on, double intervalSec = -1.0) {
        {
            std::lock_guard<std::mutex> l(st_->mu);
            const bool turningOn = on && !st_->enabled;
            st_->enabled = on;
            if (intervalSec > 0.0) {
                const double diff = intervalSec - st_->pollIntervalSec;
                if (diff > 0.5 || diff < -0.5) {
                    st_->pollIntervalSec = intervalSec;
                    st_->intervalChanged = true;
                }
            }
            if (turningOn) st_->refresh = true;
            if (!on) st_->refresh = false;
        }
        st_->cv.notify_all();
    }
    void requestOneShot() {
        {
            std::lock_guard<std::mutex> l(st_->mu);
            if (st_->enabled) st_->refresh = true;
            else st_->oneShot = true;
        }
        st_->cv.notify_all();
    }

private:
    static void runLoop(std::shared_ptr<State> st) {
        struct ExitFlag { std::atomic<bool>& f; ~ExitFlag() { f = true; } } exitFlag{st->exited};
        int failures = 0;
        for (;;) {
            bool wasOneShot = false;
            FetchFn fetchFn; NowFn nowFn; LogFn logFn;
            {
                std::unique_lock<std::mutex> l(st->mu);
                st->cv.wait(l, [&] { return st->stop || st->enabled || st->oneShot; });
                if (st->stop) return;
                wasOneShot = !st->enabled && st->oneShot;
                st->oneShot = false;
                st->refresh = false;
                st->busy = true;
                fetchFn = st->fetchFn;
                nowFn = st->nowFn;
                logFn = st->logFn;
                st->lastTry = nowFn ? nowFn() : 0.0;
            }
            Data d; std::string err;
            const double tNow = nowFn ? nowFn() : 0.0;
            const bool ok = fetchFn ? fetchFn(tNow, d, err) : false;
            if (logFn) {
                if (ok) {
                    char buf[160];
                    std::snprintf(buf, sizeof(buf), "Quakes: %s, %d global events (24h)", d.source.c_str(), (int)d.list.size());
                    logFn(buf);
                } else {
                    logFn("Quakes: " + err);
                }
            }
            std::unique_lock<std::mutex> l(st->mu);
            st->busy = false;
            if (ok) { st->result = std::move(d); st->ready = true; failures = 0; st->lastOk = nowFn ? nowFn() : tNow; st->lastErr.clear(); }
            else { ++failures; st->lastErr = err; }
            if (st->stop) return;
            if (wasOneShot || !st->enabled) continue;
            const auto waitStart = std::chrono::steady_clock::now();
            while (!st->stop && !st->refresh && !st->oneShot && st->enabled) {
                st->intervalChanged = false;
                const double waitSec = ok ? st->pollIntervalSec : std::min(st->pollIntervalSec * 5.0, st->retryBaseSec * (1 << std::min(failures, 4)));
                const double elapsedSec = std::chrono::duration<double>(std::chrono::steady_clock::now() - waitStart).count();
                const double remSec = waitSec - elapsedSec;
                if (remSec <= 0.001) break;
                st->cv.wait_for(l, std::chrono::milliseconds((long long)std::max(1.0, remSec * 1000.0)), [&] {
                    return st->stop || st->refresh || st->oneShot || !st->enabled || st->intervalChanged;
                });
            }
            if (st->stop) return;
        }
    }
};

#ifdef _WIN32
bool fetch(double now, Data& out, std::string& err);
#endif

} // namespace quakes
