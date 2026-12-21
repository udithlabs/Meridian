// Request-tracked location coordinator shared by src/main.cpp and tests/audit_300_test.cpp.
// Guarantees:
// 1. Request identity (`locGen` + `locBusy`) is reserved BEFORE foreground WinRT GPS consent runs, and revalidated afterward.
// 2. Non-Allowed consent results (Denied, Unspecified/init/timeout/cancelled) stop cleanly without launching a worker.
//    Only Unavailable (OS genuinely lacks WinRT Geolocation API) proceeds with explicit `SystemGpsLegacyOnly` mode (F09).
// 3. Every spawned worker is tracked with its own `cancelled` and `exited` flags so superseded lookups are cancelled promptly
//    and `finish(waitMs)` returns `true` ONLY when ALL outstanding workers have exited and been joined within the deadline (F08).
#pragma once
#ifdef _WIN32
#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "app.h"
#include "locate.h"

namespace locflow {

struct LocState {
    std::mutex mu;
    bool done = false;
    uint64_t gen = 0;
    bool autoRun = false;
    bool useGps = false;
    locate::GpsMode mode = locate::GpsMode::NetworkIp;
    locate::Found r;
    std::atomic<bool> cancelled{false};
    std::atomic<bool> exited{false};
};

using ConsentFn = std::function<locate::GpsAccess(std::string& detailOut)>;
using FindExFn  = std::function<locate::Found(const std::string& ua, locate::GpsMode mode, const std::atomic<bool>& cancelled)>;
using ToastFn   = std::function<void(const std::wstring&)>;
using LogFn     = std::function<void(const std::string&)>;

struct Locator {
    struct WorkerSlot {
        std::thread th;
        std::shared_ptr<LocState> state;
    };
    std::shared_ptr<LocState> st;          // newest pending result awaiting UI poll
    std::vector<WorkerSlot> workers;       // ALL outstanding workers (newest + any superseded still finishing)
    ~Locator() { finish(200); }

    void reapExited() {
        for (auto it = workers.begin(); it != workers.end();) {
            if (!it->state || it->state->exited.load(std::memory_order_acquire)) {
                if (it->th.joinable()) it->th.join();
                it = workers.erase(it);
            } else {
                ++it;
            }
        }
    }

    void cancelActive() {
        if (st) st->cancelled.store(true, std::memory_order_release);
        for (auto& w : workers) {
            if (w.state) w.state->cancelled.store(true, std::memory_order_release);
        }
    }

    size_t outstandingCount() {
        reapExited();
        return workers.size();
    }

    void start(uint64_t gen, bool autoMode, locate::GpsMode mode, const std::string& ua, FindExFn finder = nullptr) {
        cancelActive();
        reapExited();
        auto s = std::make_shared<LocState>();
        s->gen = gen;
        s->autoRun = autoMode;
        s->useGps = (mode != locate::GpsMode::NetworkIp);
        s->mode = mode;
        st = s;
        std::thread th([s, ua, mode, fn = std::move(finder)]() {
            struct ExitGuard {
                std::shared_ptr<LocState> state;
                ~ExitGuard() { state->exited.store(true, std::memory_order_release); }
            } guard{s};
            locate::Found f = fn ? fn(ua, mode, s->cancelled) : locate::findEx(ua, mode, &s->cancelled);
            std::lock_guard<std::mutex> l(s->mu);
            s->r = std::move(f);
            s->done = true;
        });
        workers.push_back({std::move(th), std::move(s)});
    }

    bool poll(locate::Found& out, uint64_t& genOut, bool& autoOut, bool& gpsOut) {
        reapExited();
        if (!st) return false;
        {
            std::lock_guard<std::mutex> l(st->mu);
            if (!st->done) return false;
            out = st->r;
            genOut = st->gen;
            autoOut = st->autoRun;
            gpsOut = st->useGps;
        }
        st.reset();
        return true;
    }

    // Signals cancellation on ALL workers and waits up to one shared deadline (`waitMs`).
    // Returns true ONLY if EVERY outstanding worker (including superseded ones) exited and was joined within `waitMs` (F08).
    bool finish(DWORD waitMs) {
        cancelActive();
        const ULONGLONG t0 = GetTickCount64();
        for (;;) {
            reapExited();
            if (workers.empty()) return true;
            if (GetTickCount64() - t0 >= waitMs) break;
            Sleep(10);
        }
        reapExited();
        if (workers.empty()) return true;
        for (auto& w : workers) {
            if (w.th.joinable()) w.th.detach();
        }
        workers.clear();
        st.reset();
        return false;
    }
};

// Starts a location lookup on `a` using `loc`. Returns true iff a background worker was launched.
inline bool beginLocateRequest(app::App& a, Locator& loc, bool autoMode, const bool& stillRunning,
                               const std::string& ua, const ConsentFn& consentFn, FindExFn findFn,
                               const ToastFn& toastFn, const LogFn& logFn,
                               const std::function<void()>& onModalTick = nullptr) {
    if (a.locBusy) {
        if (toastFn) toastFn(L"Already looking for your location");
        return false;
    }
    if (autoMode && a.st.useGps) return false;
    const bool useGps = !autoMode && a.st.useGps;

    const uint64_t gen = ++a.locGen;
    a.locBusy = true;
    a.locRunningGps = useGps;
    a.locErr.clear();

    locate::GpsMode mode = locate::GpsMode::NetworkIp;
    if (useGps) {
        std::string why;
        auto isAborted = [&a, gen, &stillRunning]() {
            MSG qm{};
            return a.locGen != gen || !a.st.useGps || !stillRunning || weather::cancelled() ||
                   PeekMessageW(&qm, nullptr, WM_QUIT, WM_QUIT, PM_NOREMOVE) != FALSE;
        };
        const locate::GpsAccess acc = consentFn
            ? consentFn(why)
            : locate::requestSystemGpsAccess(why, isAborted, onModalTick);
        if (isAborted()) {
            if (a.locGen == gen) a.locBusy = false;
            if (logFn) logFn("Location: System GPS request cancelled during permission check");
            return false;
        }
        if (acc == locate::GpsAccess::Denied) {
            a.locBusy = false;
            a.locErr = "System GPS is blocked: " + (why.empty() ? std::string("Windows is not letting desktop apps access your location") : why) +
                       ". Click OPEN WINDOWS LOCATION SETTINGS below, turn on Location services and 'Let desktop apps access your location', or turn off Use system GPS.";
            if (logFn) logFn("Location: System GPS consent denied");
            if (toastFn) toastFn(L"System GPS blocked by Windows privacy settings");
            return false;
        }
        if (acc == locate::GpsAccess::Unspecified) {
            a.locBusy = false;
            a.locErr = "System GPS permission did not succeed: " + (why.empty() ? std::string("Windows returned an unspecified permission error") : why) +
                       ". Check Windows Location settings or try again.";
            if (logFn) logFn("Location: System GPS consent unspecified or preflight failed");
            if (toastFn) toastFn(L"System GPS permission could not be confirmed");
            return false;
        }
        // Allowed -> WinRT high-accuracy GPS; Unavailable -> OS truly lacks WinRT Geolocation, pass explicit legacy-only mode (F09).
        mode = (acc == locate::GpsAccess::Unavailable) ? locate::GpsMode::SystemGpsLegacyOnly : locate::GpsMode::SystemGpsWinRt;
    }

    loc.start(gen, autoMode, mode, ua, std::move(findFn));
    if (!autoMode && toastFn) toastFn(useGps ? L"Asking Windows System GPS\u2026" : L"Finding your location via network\u2026");
    return true;
}

inline bool completeLocateResult(app::App& a, const locate::Found& f, uint64_t reqGen, bool autoMode, bool reqGps,
                                 double nowSec, const std::function<void()>& onApplied,
                                 const ToastFn& toastFn, const LogFn& logFn) {
    if (reqGen != a.locGen) {
        if (logFn) logFn("Discarded stale location result after a newer user change.");
        return false;
    }
    a.locBusy = false;
    if (!autoMode && reqGps != a.st.useGps) {
        if (logFn) logFn("Discarded stale location result after GPS mode changed.");
        return false;
    }
    if (autoMode && a.located) {
        if (f.ok && logFn) logFn("Location lookup completed after a manual place change.");
        return false;
    }
    if (!f.ok) {
        a.locErr = f.err;
        if (logFn) logFn("Location: " + f.err);
        if (toastFn) toastFn(autoMode ? L"Could not find your location. Press FIND MY LOCATION in Settings > Place" : L"Could not find your location");
        return false;
    }
    a.home.name = f.name.empty() ? std::string("My location") : f.name;
    a.home.lat = std::max(-89.0, std::min(89.0, std::round(f.lat * 10000.0) / 10000.0));
    a.home.lon = std::max(-180.0, std::min(180.0, std::round(f.lon * 10000.0) / 10000.0));
    a.home.tz.clear();
    if (!autoMode || a.placeIdx < 0) a.placeIdx = -1;
    a.located = true;
    a.deferAutoLocate = false;
    a.locSource = f.source;
    a.locAcc = f.accuracyM;
    a.locAt = nowSec;
    a.locErr.clear();
    a.homeCountry = f.country;
    a.homeRegion = f.region;
    a.edInit = false;
    if (onApplied) onApplied();
    if (logFn) logFn("Location lookup succeeded via " + f.source);
    return true;
}

} // namespace locflow
#endif
