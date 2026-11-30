// Live geomagnetic space weather (NOAA SWPC Planetary Kp-Index) for Aurora Borealis / Australis.
// Parsing and geomagnetic visibility math are portable C++17; WinHTTP fetch is Windows-only.
#pragma once
#include <algorithm>
#include <cstdio>
#include <memory>
#include <string>
#include <functional>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <atomic>
#include <chrono>

namespace spacewx {

// Maximum observation age (seconds) for driving real-time aurora & Sky storm badge (6 hours = 2 NOAA 3-hour Kp bars).
constexpr double kLiveMaxAgeSec = 6.0 * 3600.0;
// Maximum observation age (seconds) accepted when parsing a NOAA SWPC Kp feed (24 hours).
constexpr double kFeedMaxAgeSec = 24.0 * 3600.0;

struct Data {
    bool valid = false;
    double fetched = 0;        // unix time fetched
    double updated = 0;        // unix time of latest Kp observation
    double kp = 0.0;           // latest 3-hour planetary Kp index (0..9)
    double kpMax24h = 0.0;     // peak Kp strictly from observations within [now - 24h, now + 15m]
    bool hasMax24h = false;
    std::string source;        // "NOAA SWPC"
};

// Parse NOAA SWPC planetary K-index JSON (array-of-arrays or array-of-objects).
bool parseNoaaKp(const std::string& json, double now, Data& out, std::string& err);

// Freshness checks (separate observation timestamp from fetch time).
bool isLive(const Data& d, double now);
bool isStale(const Data& d, double now);
std::string ageLabel(double obsTime, double now);

// NOAA G-scale storm level (0 = G0 Quiet, 1 = G1 Minor [Kp 5-..5+], ..., 4 = G4 Severe [Kp 8-..9-], 5 = G5 Extreme [Kp 9o]).
int stormScale(double kp);

// Human-readable geomagnetic status ("Quiet", "Unsettled", "Active", "G1 Minor Storm", ...).
const char* scaleLabel(double kp);

// Approximate lowest geographic latitude (degrees, abs) where aurora reaches the horizon at a given Kp.
double auroraMinAbsLat(double kp);

// Smooth aurora visibility strength (0..1) for an observer's latitude and live Kp index.
// When globalStormGlow is true, strong storms (Kp >= 4.67) produce a subtle high-altitude glow at any latitude.
float auroraVisibility(double kp, double latDeg, bool globalStormGlow = false);

// Background NOAA Kp poller with separate recurring toggle (`configure`) and non-recurring manual refresh (`requestOneShot`).
// Worker thread owns a shared_ptr<State> so destroying a scoped Poller during a stalled fetch never causes UAF.
class Poller {
public:
    using FetchFn = std::function<bool(double now, Data& out, std::string& err)>;
    using NowFn   = std::function<double()>;
    using LogFn   = std::function<void(const std::string&)>;

private:
    struct State {
        std::mutex mu;
        std::condition_variable cv;
        bool stop = false, refresh = false, oneShot = false, ready = false, busy = false, enabled = true;
        Data result;
        double lastTry = 0, lastOk = 0;
        std::string lastErr;
        double pollIntervalSec = 45.0 * 60.0;
        double retryBaseSec = 180.0;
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
    // Enable or disable recurring background polling (wakes immediately on OFF -> ON).
    void configure(bool on) {
        {
            std::lock_guard<std::mutex> l(st_->mu);
            const bool turningOn = on && !st_->enabled;
            st_->enabled = on;
            if (turningOn) st_->refresh = true;
            if (!on) st_->refresh = false;
        }
        st_->cv.notify_all();
    }
    // Request a single immediate fetch WITHOUT turning on recurring polling if `enabled` is false.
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
                    std::snprintf(buf, sizeof(buf), "SpaceWx: NOAA Kp %.2f (%s, 24h max %.2f)", d.kp, scaleLabel(d.kp), d.kpMax24h);
                    logFn(buf);
                } else {
                    logFn("SpaceWx: " + err);
                }
            }
            std::unique_lock<std::mutex> l(st->mu);
            st->busy = false;
            if (ok) { st->result = d; st->ready = true; failures = 0; st->lastOk = nowFn ? nowFn() : tNow; st->lastErr.clear(); }
            else { ++failures; st->lastErr = err; }
            if (st->stop) return;
            // If this was a manual one-shot while disabled (or user switched off during fetch), return directly to idle wait!
            if (wasOneShot || !st->enabled) continue;
            const double waitSec = ok ? st->pollIntervalSec : std::min(st->pollIntervalSec, st->retryBaseSec * (1 << std::min(failures, 4)));
            st->cv.wait_for(l, std::chrono::milliseconds((long long)std::max(1.0, waitSec * 1000.0)), [&] {
                return st->stop || st->refresh || st->oneShot || !st->enabled;
            });
            if (st->stop) return;
        }
    }
};

#ifdef _WIN32
bool fetch(double now, Data& out, std::string& err);
#endif

} // namespace spacewx
