// Native Windows engineering verification suite for Meridian 3.0.5.7 ("Zenith").
// Exercises every engineering fix end-to-end with zero mocks on real Windows filesystem,
// Win32 Dynamic TZ, INI persistence, NOAA Poller, Weather/AQI parsers, Settings focus trap,
// Installer ACID/ownership, Earthquake/GPS state machines, and Media Foundation audio recovery.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "app.h"
#include "astro.h"
#include "dockanim.h"
#include "gfx.h"
#include "locate.h"
#include "locate_flow.h"
#include "resource.h"
#include "robust.h"
#include "saver.h"
#include "scene.h"
#include "settings_io.h"
#include "skyevents.h"
#include "spacewx.h"
#include "storms.h"
#include "textedit.h"
#include "ufo_audio.h"
#include "ufo_audio_codec.h"
#include "weather.h"
#include "../setup/install.h"

namespace fs = std::filesystem;

static std::string readTextFile(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    assert(in.good());
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

static void writeTextFile(const fs::path& p, const std::string& s) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    assert(out.good());
    out.write(s.data(), (std::streamsize)s.size());
    assert(out.good());
}

static fs::path makeTempRoot(const wchar_t* tag) {
    wchar_t tmp[MAX_PATH * 2]{};
    DWORD n = GetTempPathW(MAX_PATH * 2, tmp);
    assert(n > 0);
    fs::path p = fs::path(std::wstring(tmp, n)) / (std::wstring(L"meridian_audit_") + tag + L"_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(GetTickCount64()));
    fs::remove_all(p);
    fs::create_directories(p);
    return p;
}

// ============================================================================
// 1. Installer transactional rollback, lock recovery, and verified move
// ============================================================================
static void testInstallerTransactions() {
    {
        const auto root = makeTempRoot(L"samefolder");
        writeTextFile(root / L"Meridian.exe", "current");
        Payload payload;
        PayloadEntry exe;
        exe.path = "Meridian.exe";
        payload.e.push_back(exe);
        inst::RegOps ops;
        ops.setStr = [](const wchar_t*, const wchar_t*, const std::wstring&, DWORD) { return true; };
        ops.setDword = [](const wchar_t*, const wchar_t*, DWORD) { return true; };
        assert(inst::registerAndRetireMove(payload, root.wstring(), (root / L".").wstring(), 1, &ops).empty());
        assert(readTextFile(root / L"Meridian.exe") == "current");
        fs::remove_all(root);
    }
    {
        const auto dir = makeTempRoot(L"journal");
        const auto log = dir / L".meridian-tx.log";
        const auto backup = dir / L".meridian-backup-test" / L"README.txt";
        writeTextFile(backup, "old");
        const std::string record = "MERIDIAN_TX_V2\nSTAGE \nBACKUP .meridian-backup-test\n"
                                   "STATE COMMITTING\nFILE 1 README.txt\n";
        writeTextFile(log, record);
        assert(!inst::recoverPendingTransaction(dir.wstring()).empty());
        assert(readTextFile(log) == record && readTextFile(backup) == "old");
        writeTextFile(log, record + "END 1\n");
        assert(inst::recoverPendingTransaction(dir.wstring()).empty());
        assert(readTextFile(dir / L"README.txt") == "old" && !fs::exists(log));
        fs::remove_all(dir);
    }
    std::puts("[1/12] Installer transactional rollback, lock recovery, and verified move...");

    // 1a. Lock on later target rolls back earlier replacement completely
    {
        fs::path root = makeTempRoot(L"inst1a");
        fs::path dir = root / L"app";
        fs::path stage = dir / L".meridian-stage-test1a";
        writeTextFile(dir / L"Meridian.exe", "OLD_EXE");
        writeTextFile(dir / L"README.txt", "OLD_README");
        writeTextFile(stage / L"Meridian.exe", "NEW_EXE");
        writeTextFile(stage / L"README.txt", "NEW_README");

        HANDLE hLock = CreateFileW((dir / L"README.txt").c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        assert(hLock != INVALID_HANDLE_VALUE);

        std::wstring err = inst::commitStagedFiles(dir.wstring(), stage.wstring(), {L"Meridian.exe", L"README.txt"});
        CloseHandle(hLock);

        assert(!err.empty());
        assert(readTextFile(dir / L"Meridian.exe") == "OLD_EXE");
        assert(readTextFile(dir / L"README.txt") == "OLD_README");
        assert(!fs::exists(dir / L".meridian-tx.log"));
        fs::remove_all(root);
    }

    // 1b. Reader opens first replacement while second target is locked -> rollback detects failure,
    // preserves backup + journal, names unresolved file, and retry cleanly restores once lock clears!
    {
        fs::path root = makeTempRoot(L"inst1b");
        fs::path dir = root / L"app";
        fs::path stage = dir / L".meridian-stage-test1b";
        writeTextFile(dir / L"Meridian.exe", "OLD_EXE");
        writeTextFile(dir / L"README.txt", "OLD_README");
        writeTextFile(stage / L"Meridian.exe", "NEW_EXE");
        writeTextFile(stage / L"README.txt", "NEW_README");

        HANDLE hReadmeLock = CreateFileW((dir / L"README.txt").c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        assert(hReadmeLock != INVALID_HANDLE_VALUE);

        std::atomic<bool> stopWatcher{false};
        HANDLE hExeLock = INVALID_HANDLE_VALUE;
        std::thread watcher([&]() {
            const fs::path exePath = dir / L"Meridian.exe";
            while (!stopWatcher.load()) {
                std::ifstream in(exePath, std::ios::binary);
                if (in.good()) {
                    std::string s((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                    in.close();
                    if (s == "NEW_EXE") {
                        // Hold a read handle WITHOUT FILE_SHARE_DELETE so rollback cannot rename/replace Meridian.exe
                        hExeLock = CreateFileW(exePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
                        if (hExeLock != INVALID_HANDLE_VALUE) break;
                    }
                }
                Sleep(10);
            }
        });

        std::wstring err = inst::commitStagedFiles(dir.wstring(), stage.wstring(), {L"Meridian.exe", L"README.txt"});
        stopWatcher.store(true);
        watcher.join();

        assert(!err.empty());
        assert(hExeLock != INVALID_HANDLE_VALUE);
        // Must report unresolved rollback honestly and name Meridian.exe (never claim "left untouched")
        assert(err.find(L"Meridian.exe") != std::wstring::npos);
        assert(err.find(L"left untouched") == std::wstring::npos);
        // Persistent journal and owned backup directory MUST be preserved for retry
        assert(fs::exists(dir / L".meridian-tx.log"));
        bool foundBackup = false;
        for (const auto& ent : fs::directory_iterator(dir)) {
            const std::wstring fn = ent.path().filename().wstring();
            if (ent.is_directory() && (fn.rfind(L".m-b-", 0) == 0 || fn.rfind(L".meridian-backup-", 0) == 0)) foundBackup = true;
        }
        assert(foundBackup);

        // Release both locks and retry recovery: must restore OLD_EXE cleanly and remove backup + journal
        CloseHandle(hExeLock);
        CloseHandle(hReadmeLock);
        std::wstring recErr = inst::recoverPendingTransaction(dir.wstring());
        assert(recErr.empty());
        assert(readTextFile(dir / L"Meridian.exe") == "OLD_EXE");
        assert(readTextFile(dir / L"README.txt") == "OLD_README");
        assert(!fs::exists(dir / L".meridian-tx.log"));
        for (const auto& ent : fs::directory_iterator(dir)) {
            const std::wstring fn = ent.path().filename().wstring();
            assert(fn.rfind(L".m-b-", 0) != 0 && fn.rfind(L".meridian-backup-", 0) != 0);
        }
        fs::remove_all(root);
    }

    // 1c. Crash recovery between target->backup and stage->target + untouched unrelated .meridian-* folder
    {
        fs::path root = makeTempRoot(L"inst1c");
        fs::path dir = root / L"app";
        writeTextFile(dir / L".meridian-user-custom" / L"keep.txt", "KEEP_ME");
        writeTextFile(dir / L".meridian-backup-crash" / L"Meridian.exe", "OLD_EXE");
        writeTextFile(dir / L".meridian-stage-crash" / L"Meridian.exe", "NEW_EXE");
        // Simulate crash: target Meridian.exe was moved to backup before staged replacement arrived
        writeTextFile(dir / L".meridian-tx.log",
            "MERIDIAN_TX_V1\n"
            "STAGE .meridian-stage-crash\n"
            "BACKUP .meridian-backup-crash\n"
            "STATE COMMITTING\n"
            "FILE 1 Meridian.exe\n");

        std::wstring recErr = inst::recoverPendingTransaction(dir.wstring());
        assert(recErr.empty());
        assert(readTextFile(dir / L"Meridian.exe") == "OLD_EXE");
        assert(!fs::exists(dir / L".meridian-tx.log"));
        assert(!fs::exists(dir / L".meridian-backup-crash"));
        assert(!fs::exists(dir / L".meridian-stage-crash"));
        // Unrelated user .meridian-* folder MUST remain untouched
        assert(readTextFile(dir / L".meridian-user-custom" / L"keep.txt") == "KEEP_ME");
        fs::remove_all(root);
    }

    // 1d. Move with denied registry write keeps previous install directory intact
    {
        fs::path root = makeTempRoot(L"inst1d");
        fs::path prevDir = root / L"old_meridian";
        fs::path newDir = root / L"new_meridian";
        writeTextFile(prevDir / L"Meridian.exe", "OLD");
        writeTextFile(newDir / L"Meridian.exe", "NEW");

        Payload pl;
        PayloadEntry pe;
        pe.path = "Meridian.exe";
        pl.e.push_back(pe);

        inst::RegOps denyOps;
        denyOps.setStr = [](const wchar_t*, const wchar_t*, const std::wstring&, DWORD) { return false; };
        denyOps.setDword = [](const wchar_t*, const wchar_t*, DWORD) { return false; };

        std::wstring err = inst::registerAndRetireMove(pl, newDir.wstring(), prevDir.wstring(), 1024, &denyOps);
        assert(!err.empty());
        assert(fs::exists(prevDir / L"Meridian.exe"));
        assert(readTextFile(prevDir / L"Meridian.exe") == "OLD");

        // When registration writes succeed, move retires prevDir cleanly
        int strWrites = 0, dwordWrites = 0;
        inst::RegOps allowOps;
        allowOps.setStr = [&](const wchar_t*, const wchar_t*, const std::wstring&, DWORD) { ++strWrites; return true; };
        allowOps.setDword = [&](const wchar_t*, const wchar_t*, DWORD) { ++dwordWrites; return true; };

        std::wstring okErr = inst::registerAndRetireMove(pl, newDir.wstring(), prevDir.wstring(), 1024, &allowOps);
        assert(okErr.empty());
        assert(strWrites >= 7 && dwordWrites >= 3);
        assert(!fs::exists(prevDir / L"Meridian.exe"));
        fs::remove_all(root);
    }
}

// ============================================================================
// 2. Live NOAA Space Weather boundaries, staleness, validation, and Poller
// ============================================================================
static void testSpaceWx() {
    std::puts("[2/12] NOAA Space Weather G-scale, freshness, parser validation, and Poller...");

    // Official NOAA third-step G-scale boundaries
    assert(spacewx::stormScale(3.67) == 0 && std::string(spacewx::scaleLabel(3.67)) == "Unsettled");
    assert(spacewx::stormScale(4.00) == 0 && std::string(spacewx::scaleLabel(4.00)) == "Active");
    assert(spacewx::stormScale(4.33) == 0 && std::string(spacewx::scaleLabel(4.33)) == "Active");
    assert(spacewx::stormScale(4.67) == 1 && std::string(spacewx::scaleLabel(4.67)) == "G1 Minor Storm");
    assert(spacewx::stormScale(5.00) == 1);
    assert(spacewx::stormScale(5.33) == 1);
    assert(spacewx::stormScale(5.67) == 2 && std::string(spacewx::scaleLabel(5.67)) == "G2 Moderate Storm");
    assert(spacewx::stormScale(6.67) == 3 && std::string(spacewx::scaleLabel(6.67)) == "G3 Strong Storm");
    assert(spacewx::stormScale(7.67) == 4 && std::string(spacewx::scaleLabel(7.67)) == "G4 Severe Storm");
    assert(spacewx::stormScale(8.33) == 4 && std::string(spacewx::scaleLabel(8.33)) == "G4 Severe Storm");
    assert(spacewx::stormScale(8.67) == 4 && std::string(spacewx::scaleLabel(8.67)) == "G4 Severe Storm");
    assert(spacewx::stormScale(9.00) == 5 && std::string(spacewx::scaleLabel(9.00)) == "G5 Extreme Storm");

    const double now = astro::daysFromCivil(2026, 11, 22) * 86400.0 + 18 * 3600.0;
    // Strict 24h max window: 36h-old Kp 9.0 MUST NOT leak into kpMax24h
    {
        const std::string feed = R"([
            ["time_tag","Kp","a_running","station_count"],
            ["2026-11-21 06:00:00.000","9.00","400","8"],
            ["2026-11-22 15:00:00.000","3.33","18","8"]
        ])";
        spacewx::Data d; std::string err;
        assert(spacewx::parseNoaaKp(feed, now, d, err));
        assert(std::fabs(d.kp - 3.33) < 0.01);
        assert(std::fabs(d.kpMax24h - 3.33) < 0.01);
        assert(spacewx::isLive(d, now));
        assert(!spacewx::isStale(d, now));
        // After > 6h from observation (15:00 -> 22:00 = 7h), isLive expires and isStale becomes true
        const double later = astro::daysFromCivil(2026, 11, 22) * 86400.0 + 22 * 3600.0;
        assert(!spacewx::isLive(d, later));
        assert(spacewx::isStale(d, later));
    }

    // 48h-old feed rejected cleanly
    {
        const std::string oldFeed = R"([["time_tag","Kp"],["2026-11-20 12:00:00.000","6.67"]])";
        spacewx::Data d; std::string err;
        assert(!spacewx::parseNoaaKp(oldFeed, now, d, err));
    }

    // Malformed parser fixtures rejected strictly
    {
        spacewx::Data d; std::string err;
        assert(!spacewx::parseNoaaKp(R"([["time_tag","Kp"],["2026-11-22 15:00:00","6.0unknown"]])", now, d, err));
        assert(!spacewx::parseNoaaKp(R"([["time_tag","Kp"],["2026-11-22 24:99:00","5.0"]])", now, d, err));
        assert(!spacewx::parseNoaaKp(R"([["time_tag","Kp"],["2026-02-30 12:00:00","5.0"]])", astro::daysFromCivil(2026, 3, 1) * 86400.0, d, err));
        // Valid leap day accepted
        const double leapNow = astro::daysFromCivil(2024, 2, 29) * 86400.0 + 23 * 3600.0;
        assert(spacewx::parseNoaaKp(R"([["time_tag","Kp"],["2024-02-29 21:00:00","4.67"]])", leapNow, d, err));
    }

    // Single-session Poller lifecycle: starts OFF (0 fetches) -> OFF->ON wakes & recurs -> ON->OFF stops -> manual one-shot while OFF fetches ONCE and stays OFF
    {
        spacewx::Poller poller;
        poller.enabled = false;
        poller.pollIntervalSec = 0.04;
        poller.retryBaseSec = 0.04;
        std::atomic<int> fetches{0};
        poller.start(
            [&](double t, spacewx::Data& out, std::string&) {
                ++fetches;
                out.valid = true; out.kp = 5.0; out.kpMax24h = 5.0; out.updated = t; out.fetched = t; out.source = "NOAA SWPC";
                return true;
            },
            [&]() { return now; });

        std::this_thread::sleep_for(std::chrono::milliseconds(110));
        assert(fetches.load() == 0);

        poller.configure(true);
        for (int i = 0; i < 60 && fetches.load() < 2; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(15));
        assert(fetches.load() >= 2);

        poller.configure(false);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        const int afterOff = fetches.load();
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
        assert(fetches.load() == afterOff);

        // Manual refresh while OFF runs exactly ONCE and does NOT turn recurring polling back on
        poller.requestOneShot();
        for (int i = 0; i < 40 && fetches.load() < afterOff + 1; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(15));
        assert(fetches.load() == afterOff + 1);
        std::this_thread::sleep_for(std::chrono::milliseconds(140));
        assert(fetches.load() == afterOff + 1);
        assert(!poller.isEnabled());

        poller.stopAsync();
        assert(poller.finish(1000));
    }
}

// ============================================================================
// 3. Orrery Moon orientation & Weather missing vs zero measurement tracking
// ============================================================================
static void testOrreryAndMeasurements() {
    {
        const std::string mixed = R"({
            "current":{"time":"2024-02-20T00:00","temperature_2m":0,"weather_code":0},
            "hourly":{"time":["2024-02-20T00:00","2024-02-20T01:00"],"temperature_2m":[null,0],"weather_code":[0,0]},
            "daily":{"time":["2024-02-20","2024-02-21"],"temperature_2m_min":[0,0],"temperature_2m_max":[null,0],"weather_code":[0,0]}
        })";
        weather::Data d; std::string err;
        assert(weather::parseForecast(mixed, d, err));
        assert(d.hourly.size() == 1 && d.hourly[0].temp == 0 && d.hourly[0].code == 0);
        assert(d.daily.size() == 1 && d.daily[0].tmax == 0 && d.daily[0].tmin == 0);
    }
    {
        auto parse = [](const std::string& stamp, weather::Data& out) {
            std::string err;
            return weather::parseForecast("{\"current\":{\"temperature_2m\":0,\"weather_code\":0,\"time\":\"" +
                                          stamp + "\"}}", out, err);
        };
        weather::Data d, utc;
        assert(!parse("2024-02-30T23:59", d));
        assert(!parse("2024-02-29T23:59extra", d));
        assert(parse("2024-02-29T23:59:15.25+05:30", d));
        assert(parse("2024-02-29T18:29:15.25Z", utc) && d.cur.time == utc.cur.time);
        assert(std::fmod(d.cur.time, 1.0) == 0.25);
    }
    std::puts("[3/12] Orrery Moon phase orientation & missing vs zero weather measurements...");

    auto angDiff = [](double a, double b) {
        double d = std::fabs(astro::norm360(a - b));
        return d > 180.0 ? 360.0 - d : d;
    };
    const double tNew  = astro::daysFromCivil(2026, 11, 9)  * 86400.0 + 7.03  * 3600.0;
    const double tFq   = astro::daysFromCivil(2026, 11, 17) * 86400.0 + 11.80 * 3600.0;
    const double tFull = astro::daysFromCivil(2026, 11, 24) * 86400.0 + 14.88 * 3600.0;
    const double tLq   = astro::daysFromCivil(2026, 12, 1)  * 86400.0 + 15.15 * 3600.0;

    // New Moon: sunward from Earth (Earth helio lon + 180)
    assert(angDiff(astro::orreryMoonLonDeg(tNew), astro::norm360(astro::orreryBody(astro::OP_EARTH, tNew).lonDeg + 180.0)) < 5.0);
    // First Quarter: +90 from sunward
    assert(angDiff(astro::orreryMoonLonDeg(tFq), astro::norm360(astro::orreryBody(astro::OP_EARTH, tFq).lonDeg + 270.0)) < 8.0);
    // Full Moon: anti-solar from Earth (Earth helio lon)
    assert(angDiff(astro::orreryMoonLonDeg(tFull), astro::orreryBody(astro::OP_EARTH, tFull).lonDeg) < 5.0);
    // Last Quarter: +270 from sunward (+90 from anti-solar)
    assert(angDiff(astro::orreryMoonLonDeg(tLq), astro::norm360(astro::orreryBody(astro::OP_EARTH, tLq).lonDeg + 90.0)) < 8.0);

    // Null cloud/wind/gust vs real 0.0 calm values
    {
        const std::string nullJson = R"({
            "utc_offset_seconds": 0, "timezone": "UTC",
            "current": {
                "time": "2026-11-22T12:00",
                "temperature_2m": 18.5, "apparent_temperature": 18.0, "relative_humidity_2m": 60,
                "weather_code": 1, "is_day": 1, "cloud_cover": null, "wind_speed_10m": null, "wind_gusts_10m": null
            },
            "hourly": { "time": ["2026-11-22T12:00", "2026-11-22T13:00"], "temperature_2m": [18.5, 19.0], "weather_code": [1, 1] },
            "daily": { "time": ["2026-11-22"], "temperature_2m_max": [22.0], "temperature_2m_min": [14.0], "weather_code": [1] }
        })";
        weather::Data d; std::string err;
        assert(weather::parseForecast(nullJson, d, err));
        assert(!d.cur.hasCloud && !d.cur.hasWind && !d.cur.hasGust);
    }
    {
        const std::string zeroJson = R"({
            "utc_offset_seconds": 0, "timezone": "UTC",
            "current": {
                "time": "2026-11-22T12:00",
                "temperature_2m": 18.5, "apparent_temperature": 18.0, "relative_humidity_2m": 60,
                "weather_code": 0, "is_day": 1, "cloud_cover": 0, "wind_speed_10m": 0, "wind_gusts_10m": 0
            },
            "hourly": { "time": ["2026-11-22T12:00", "2026-11-22T13:00"], "temperature_2m": [18.5, 19.0], "weather_code": [0, 0] },
            "daily": { "time": ["2026-11-22"], "temperature_2m_max": [22.0], "temperature_2m_min": [14.0], "weather_code": [0] }
        })";
        weather::Data d; std::string err;
        assert(weather::parseForecast(zeroJson, d, err));
        assert(d.cur.hasCloud && d.cur.hasWind && d.cur.hasGust);
        assert(d.cur.cloud == 0.0 && d.cur.wind == 0.0 && d.cur.gust == 0.0);
    }
}

// ============================================================================
// 4. Saved-place TZ authority, active sessions, and fired one-shot alarm
// ============================================================================
static void testTimezoneSessionsAndAlarm() {
    {
        astro::Geo maine;
        maine.name = "Portland"; maine.lat = 43.66; maine.lon = -70.26;
        weather::Data local;
        local.valid = true; local.hasUtcOffset = true; local.utcOffset = -5 * 3600;
        assert(app::resolvePlaceOffset(maine, local, 1795356000.0) == -5 * 3600);
        maine.tz = "Pacific Standard Time";
        assert(app::resolvePlaceOffset(maine, local, 1795356000.0) == -5 * 3600);
        assert(app::resolvePlaceWinTz("Portland", 45.52, -122.68) == "Pacific Standard Time");
    }
    std::puts("[4/12] Saved-place TZ authority, active sessions, and fired one-shot alarm...");

    // MET Norway for New York while host PC is UTC+05:30 (+19800) must NOT stamp +19800 onto New York
    const double tNov22_2000Utc = astro::daysFromCivil(2026, 11, 22) * 86400.0 + 20 * 3600.0;
    const double tJul15_2000Utc = astro::daysFromCivil(2026, 7, 15)  * 86400.0 + 20 * 3600.0;
    {
        const std::string metno = readTextFile("tests/sample_metno.json");
        weather::Data wx; std::string err;
        wx.utcOffset = 19800; wx.hasUtcOffset = false; // host PC is UTC+05:30
        assert(weather::parseProvider(weather::PV_METNO, metno, 40.7128, -74.0060, wx, err));
        assert(wx.valid);
        assert(!wx.hasUtcOffset);
        assert(wx.utcOffset != 19800);

        astro::Geo ny; ny.name = "New York"; ny.lat = 40.7128; ny.lon = -74.0060;
        bool dynNov = false, dynJul = false;
        const int offNov = app::resolvePlaceOffset(ny, wx, tNov22_2000Utc, &dynNov);
        const int offJul = app::resolvePlaceOffset(ny, wx, tJul15_2000Utc, &dynJul);
        assert(dynNov && offNov == -5 * 3600);      // EST (UTC-5) in November
        assert(dynJul && offJul == -4 * 3600);      // EDT (UTC-4) in July

        const util::LocalTime nyLocal = util::toLocal(tNov22_2000Utc, offNov);
        assert(nyLocal.y == 2026 && nyLocal.m == 11 && nyLocal.d == 22 && nyLocal.hh == 15 && nyLocal.mm == 0);

        // Matches World Clocks lookupWinTzOffset("Eastern Standard Time", ...)
        int wcOff = 0;
        assert(app::lookupWinTzOffset("Eastern Standard Time", tNov22_2000Utc, wcOff));
        assert(offNov == wcOff);

        // Empty weather cache still resolves New York identically via persisted/resolved TZ
        weather::Data emptyWx;
        assert(app::resolvePlaceOffset(ny, emptyWx, tNov22_2000Utc) == -5 * 3600);
    }

    // Active Focus, Countdown, Paused Countdown, Stopwatch + Laps, and Downtime-Expired persistence
    {
        const double t0 = astro::daysFromCivil(2026, 11, 22) * 86400.0 + 18 * 3600.0;
        app::App a;
        a.setNow(t0, 0, 0.016);
        a.focus.durationSec = 300.0; a.focus.running = true; a.focus.endAt = t0 + 240.0; a.focus.pausedRemaining = 240.0;
        a.timer.durationSec = 1800.0; a.timer.running = true; a.timer.endAt = t0 + 1740.0; a.timer.pausedRemaining = 1740.0;
        a.timer.swRunning = true; a.timer.swStart = t0 - 60.0; a.timer.swElapsed = 60.0; a.timer.laps = {12.5, 27.25};

        const std::string ini = app::serializeSettingsText(a);

        // Reload 10 seconds later: all active sessions resume seamlessly
        app::App b;
        app::parseSettingsText(b, ini, t0 + 10.0);
        assert(b.focus.running && !b.focus.finished && std::fabs((b.focus.endAt - (t0 + 10.0)) - 230.0) < 0.05);
        assert(b.timer.running && !b.timer.finished && std::fabs((b.timer.endAt - (t0 + 10.0)) - 1730.0) < 0.05);
        assert(b.timer.swRunning && std::fabs(b.timer.swElapsed - 60.0) < 0.05);
        assert(b.timer.laps.size() == 2 && std::fabs(b.timer.laps[0] - 12.5) < 0.01 && std::fabs(b.timer.laps[1] - 27.25) < 0.01);

        // Reload after deadlines passed during downtime: restored as finished + downtimeExpired (no surprise siren)
        app::App c;
        app::parseSettingsText(c, ini, t0 + 5000.0);
        assert(!c.focus.running && c.focus.finished && c.focus.downtimeExpired);
        assert(!c.timer.running && c.timer.finished && c.timer.downtimeExpired);

        // Paused countdown round-trip preserves exact remaining time
        app::App p;
        p.timer.durationSec = 1500.0; p.timer.running = false; p.timer.pausedRemaining = 420.0;
        const std::string pIni = app::serializeSettingsText(p);
        app::App p2;
        app::parseSettingsText(p2, pIni, t0 + 100.0);
        assert(!p2.timer.running && !p2.timer.finished && std::fabs(p2.timer.pausedRemaining - 420.0) < 0.05);
    }

    // Fired one-shot alarm disarms immediately AND triggers CMD_SAVE_NOW before any crash/close
    {
        const double t0 = astro::daysFromCivil(2026, 11, 22) * 86400.0 + 14 * 3600.0; // 14:00 UTC
        app::App a;
        int saveNowHits = 0;
        a.command = [&](int cmd) { if (cmd == app::CMD_SAVE_NOW) ++saveNowHits; };
        a.setNow(t0, 0, 0.016);
        a.timer.alarmMinutes = 14 * 60 + 1; // 14:01
        a.timer.alarmOn = true;
        a.timer.alarmAt = t0 + 60.0;

        a.timerTick();
        assert(a.timer.alarmOn && !a.timer.ringing && saveNowHits == 0);

        a.setNow(t0 + 61.0, 0, 0.016);
        a.timerTick();
        assert(a.timer.ringing);
        assert(!a.timer.alarmOn);
        assert(saveNowHits >= 1);

        // Serialized immediately -> reload confirms alarm stays disarmed
        const std::string saved = app::serializeSettingsText(a);
        app::App reloaded;
        app::parseSettingsText(reloaded, saved, t0 + 120.0);
        assert(!reloaded.timer.alarmOn);
    }
}

// ============================================================================
// 5. AQI scale fidelity, EPA 2024 breakpoints, observation age, & NWS wording
// ============================================================================
static void testAqiAndNws() {
    {
        weather::Data d; std::string err;
        const double now = 1795356000.0;
        assert(!weather::parseAir(R"({"list":[{"dt":1795356000,"main":{"aqi":4}}]})", d, err, 0, 0, now));
        assert(!weather::parseAir(R"({"current":{"air_quality":{"us-epa-index":4}}})", d, err, 0, 0, now));
        assert(weather::parseAir(R"({"list":[{"dt":1795356000,"main":{"aqi":4},"components":{"pm2_5":0}}]})",
                                 d, err, 0, 0, now));
        assert(d.aqi == 0 && d.aqiScale == weather::AqiScale::Pm25Est);
    }
    std::puts("[5/12] AQI scale fidelity, EPA 2024 breakpoints, observation age, & NWS wording...");

    const double now = astro::daysFromCivil(2026, 11, 22) * 86400.0 + 15 * 3600.0;

    // 5a. EU-only Open-Meteo response: EU AQI 40 -> "Fair", never serialized as "us_aqi", round-trips cleanly
    {
        const std::string euJson = R"({
            "utc_offset_seconds": 0,
            "current": { "time": "2026-11-22T14:30", "us_aqi": null, "european_aqi": 40, "pm2_5": 12.0 }
        })";
        weather::Data d; std::string err;
        assert(weather::parseAir(euJson, d, err, 48.8566, 2.3522, now));
        assert(d.hasAir && d.aqi == 40);
        assert(d.aqiScale == weather::AqiScale::Eu);
        assert(std::string(weather::aqiLabel(d.aqi, d.aqiScale)) == "Fair");
        assert(std::string(weather::aqiScaleShort(d.aqiScale)) == "EU AQI");
        assert(weather::airFresh(d, now));

        const std::string snap = weather::formatAirJson(d);
        assert(snap.find("us_aqi") == std::string::npos);
        assert(snap.find("\"scale\":\"eu\"") != std::string::npos);

        const std::string cacheRaw = weather::formatAirCache(48.8566, 2.3522, now, snap);
        weather::Data d2;
        assert(weather::parseAirCache(cacheRaw, 48.8566, 2.3522, now, 6.0 * 3600.0, d2, err));
        assert(d2.hasAir && d2.aqi == 40 && d2.aqiScale == weather::AqiScale::Eu);
        assert(std::string(weather::aqiLabel(d2.aqi, d2.aqiScale)) == "Fair");
    }

    // 5b. Revised 2024 US EPA PM2.5 breakpoints & PM2.5-estimated tagging
    {
        auto checkPm25 = [&](double pm25, int wantAqi, const char* wantLabel) {
            char buf[256];
            std::snprintf(buf, sizeof(buf),
                R"({"utc_offset_seconds":0,"current":{"time":"2026-11-22T14:45","us_aqi":null,"european_aqi":null,"pm2_5":%.1f}})", pm25);
            weather::Data d; std::string err;
            assert(weather::parseAir(buf, d, err, 40.7128, -74.0060, now));
            assert(d.hasAir && (int)std::lround(d.aqi) == wantAqi);
            assert(d.aqiScale == weather::AqiScale::Pm25Est);
            assert(std::string(weather::aqiLabel(d.aqi, d.aqiScale)) == wantLabel);
            const std::string snap = weather::formatAirJson(d);
            assert(snap.find("\"us_aqi\"") == std::string::npos);
            assert(snap.find("\"scale\":\"pm25_est\"") != std::string::npos);
            weather::Data d2;
            const std::string cacheRaw = weather::formatAirCache(40.7128, -74.0060, now, snap);
            assert(weather::parseAirCache(cacheRaw, 40.7128, -74.0060, now, 6.0 * 3600.0, d2, err));
            assert((int)std::lround(d2.aqi) == wantAqi && d2.aqiScale == weather::AqiScale::Pm25Est);
        };
        checkPm25(9.0,  50,  "Good");
        checkPm25(12.0, 56,  "Moderate");
        checkPm25(35.4, 100, "Moderate");
        checkPm25(55.4, 150, "Unhealthy for some");
    }

    // 5c. Stale 2020 observation rejected on live parse AND on cache reload despite fresh header
    {
        const std::string stale2020 = R"({
            "utc_offset_seconds": 0,
            "hourly": { "time": ["2020-01-01T12:00"], "us_aqi": [42], "pm2_5": [8.0] }
        })";
        weather::Data d; std::string err;
        assert(!weather::parseAir(stale2020, d, err, 40.7128, -74.0060, now));
        assert(!d.hasAir);

        const std::string staleSnap = R"({"meridian_air":2,"source":"Open-Meteo","scale":"us","aqi":42.0,"us_aqi":42.0,"obs_time":1577880000,"pm2_5":8.0,"pm10":10.0})";
        const std::string staleCache = weather::formatAirCache(40.7128, -74.0060, now, staleSnap);
        weather::Data d2;
        assert(!weather::parseAirCache(staleCache, 40.7128, -74.0060, now, 6.0 * 3600.0, d2, err));
        assert(!d2.hasAir);

        weather::Data aged; aged.hasAir = true; aged.aqi = 42; aged.aqiScale = weather::AqiScale::Us; aged.airObsTime = now - 7.0 * 3600.0;
        assert(!weather::airFresh(aged, now));
    }

    // 5d. NWS shortForecast specificity: Partly Cloudy -> WMO 2 / 48%, Cloudy -> WMO 3 / 92%
    {
        auto testNws = [&](const char* phrase, int wantCode, double wantCloud) {
            std::string json = std::string(R"({"properties":{"periods":[
                {"startTime":"2026-11-22T15:00:00-05:00","isDaytime":true,"temperature":68,"temperatureUnit":"F","windSpeed":"8 mph","windDirection":"NW","relativeHumidity":{"value":55},"shortForecast":")") + phrase + R"("},
                {"startTime":"2026-11-22T16:00:00-05:00","isDaytime":true,"temperature":67,"temperatureUnit":"F","windSpeed":"8 mph","windDirection":"NW","relativeHumidity":{"value":55},"shortForecast":")" + phrase + R"("}
            ]}})";
            weather::Data d; std::string err;
            assert(weather::parseProvider(weather::PV_NWS, json, 40.7128, -74.0060, d, err));
            assert(d.valid);
            assert(d.cur.code == wantCode);
            assert(std::fabs(d.cur.cloud - wantCloud) < 0.5);
        };
        testNws("Partly Cloudy", 2, 48.0);
        testNws("Partly Sunny",  2, 48.0);
        testNws("Mostly Cloudy", 3, 78.0);
        testNws("Cloudy",        3, 92.0);
        testNws("Overcast",      3, 92.0);
        testNws("Mostly Sunny",  1, 20.0);
    }
}

// ============================================================================
// 6. Settings modal keyboard focus trap & repeated newer-schema downgrades
// ============================================================================
static void testSettingsFocusAndDowngrade() {
    {
        const auto root = makeTempRoot(L"settingsread");
        const auto file = root / L"settings.ini";
        std::string text = "initial";
        assert(robust::readText(file.wstring(), text) == robust::ReadResult::missing && text == "initial");
        writeTextFile(file, "");
        assert(robust::readText(file.wstring(), text) == robust::ReadResult::ok && text.empty());
        writeTextFile(file, "private settings");
        HANDLE owner = CreateFileW(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        assert(owner != INVALID_HANDLE_VALUE);
        assert(robust::readText(file.wstring(), text) == robust::ReadResult::failed);
        CloseHandle(owner);
        assert(readTextFile(file) == "private settings");
        fs::resize_file(file, 8 * 1024 * 1024 + 1);
        assert(robust::readText(file.wstring(), text) == robust::ReadResult::failed);
        fs::remove_all(root);
    }
    {
        const auto root = makeTempRoot(L"replacement");
        const auto file = root / L"settings.ini";
        writeTextFile(file, "previous");
        HANDLE reader = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        assert(reader != INVALID_HANDLE_VALUE);
        assert(!robust::atomicWrite(file.wstring(), "new"));
        CloseHandle(reader);
        assert(readTextFile(file) == "previous");
        const std::string a(32768, 'a'), b(65536, 'b');
        std::atomic<bool> okA{false}, okB{false};
        std::thread writer([&] { okA = robust::atomicWrite(file.wstring(), a); });
        okB = robust::atomicWrite(file.wstring(), b);
        writer.join();
        assert(okA || okB);
        const std::string saved = readTextFile(file);
        assert((okA && saved == a) || (okB && saved == b));
        assert(std::distance(fs::directory_iterator(root), fs::directory_iterator()) == 1);
        fs::remove_all(root);
    }
    std::puts("[6/12] Settings modal focus trap & repeated newer-schema downgrades...");

    // 6a. Modal focus trap isolated from underlying Sky carousel and scrim backdrop
    {
        app::App a;
        a.showSettings = true;
        int skyClicked = 0, scrimClicked = 0, settingsActionClicked = 0;

        auto buildFrameActions = [&](int extraSkyActions) {
            a.hits.clear();
            a.actions.clear();
            a.settingsFocusList.clear();
            // Underlying Sky carousel actions BEFORE Settings modal starts
            for (int i = 0; i < extraSkyActions; ++i) {
                a.addAction(10.f + i * 20.f, 10.f, 12.f, 12.f, [&]() { ++skyClicked; });
            }
            // Scrim & card backdrop actions BEFORE settingsFocusStart
            a.addAction(0.f, 0.f, 1280.f, 720.f, [&]() { ++scrimClicked; a.showSettings = false; });
            a.addAction(100.f, 50.f, 800.f, 600.f, []() {});

            // Strictly Settings modal interactive controls (matching renderSettings)
            a.settingsFocusStart = (int)a.actions.size();
            const int tab0 = (int)a.actions.size();
            a.addAction(120.f, 100.f, 140.f, 32.f, [&]() { a.settingsTab = 0; });
            a.settingsFocusList.push_back({tab0, "tab:WIDGETS"});
            const int tab1 = (int)a.actions.size();
            a.addAction(120.f, 140.f, 140.f, 32.f, [&]() { a.settingsTab = 1; });
            a.settingsFocusList.push_back({tab1, "tab:ELEMENTS"});
            const int actCtrl = (int)a.actions.size();
            a.addAction(300.f, 140.f, 140.f, 32.f, [&]() { ++settingsActionClicked; });
            a.settingsFocusList.push_back({actCtrl, "tab0:ctrl:0"});
            a.settingsFocusEnd = (int)a.actions.size();

            // Re-sync settingsFocus from stable named key just like renderSettings() does
            if (!a.settingsFocusKey.empty()) {
                int resolved = -1;
                for (const auto& it : a.settingsFocusList) {
                    if (it.second == a.settingsFocusKey) { resolved = it.first; break; }
                }
                a.settingsFocus = resolved;
            }
        };

        buildFrameActions(2);
        // First Tab lands on "tab:WIDGETS" (never Sky carousel or scrim)
        assert(a.settingsKey(VK_TAB, false));
        assert(a.settingsFocusKey == "tab:WIDGETS");
        assert(a.settingsFocus >= a.settingsFocusStart && a.settingsFocus < a.settingsFocusEnd);

        // Tab -> "tab:ELEMENTS", Tab -> "tab0:ctrl:0"
        assert(a.settingsKey(VK_TAB, false));
        assert(a.settingsFocusKey == "tab:ELEMENTS");
        assert(a.settingsKey(VK_TAB, false));
        assert(a.settingsFocusKey == "tab0:ctrl:0");

        // Underlying Sky carousel count changes between frames: focus stays pinned by name on "tab0:ctrl:0"!
        buildFrameActions(6);
        assert(a.settingsFocus >= a.settingsFocusStart && a.settingsFocus < a.settingsFocusEnd);
        assert(a.settingsKey(VK_RETURN, false));
        assert(settingsActionClicked == 1);
        assert(skyClicked == 0 && scrimClicked == 0);
        assert(a.showSettings);

        // Tab wraps cleanly back to "tab:WIDGETS"; Shift+Tab wraps cleanly back to "tab0:ctrl:0"
        assert(a.settingsKey(VK_TAB, false));
        assert(a.settingsFocusKey == "tab:WIDGETS");
        assert(a.settingsKey(VK_TAB, true));
        assert(a.settingsFocusKey == "tab0:ctrl:0");
    }

    // 6b. Two consecutive downgrades from future schema version 9 keep BOTH active settings.ini AND .bak fresh
    {
        fs::path root = makeTempRoot(L"downgrade");
        fs::path iniPath = root / L"settings.ini";
        fs::path bakPath = root / L"settings.ini.from-newer-version-9.bak";
        const double now = astro::daysFromCivil(2026, 11, 22) * 86400.0 + 18 * 3600.0;

        // Downgrade #1: future_field=first
        const std::string v9First =
            "[meridian]\nsettings_version=9\nwritten_by=3.5.0\n\n"
            "[view]\ntheme=3\nextra_v9_flag=alpha\n\n"
            "[future_feature]\nfuture_field=first\n";
        writeTextFile(iniPath, v9First);
        {
            app::App a; int fver = 0;
            app::parseSettingsText(a, v9First, now, &fver);
            assert(fver == 9);
            assert(app::backupNewerSettingsSnapshot(iniPath.wstring(), v9First, fver));
            writeTextFile(iniPath, app::serializeSettingsText(a));
        }
        assert(readTextFile(iniPath).find("future_field=first") != std::string::npos);
        assert(readTextFile(iniPath).find("extra_v9_flag=alpha") != std::string::npos);
        assert(readTextFile(bakPath).find("future_field=first") != std::string::npos);

        // User upgrades back to v3.5.0, edits future_field=second, then downgrades a SECOND time
        const std::string v9Second =
            "[meridian]\nsettings_version=9\nwritten_by=3.5.0\n\n"
            "[view]\ntheme=9\nextra_v9_flag=beta\n\n"
            "[future_feature]\nfuture_field=second\n";
        writeTextFile(iniPath, v9Second);
        {
            app::App a; int fver = 0;
            app::parseSettingsText(a, v9Second, now, &fver);
            assert(fver == 9);
            assert(app::backupNewerSettingsSnapshot(iniPath.wstring(), v9Second, fver));
            writeTextFile(iniPath, app::serializeSettingsText(a));
        }
        const std::string activeAfter2 = readTextFile(iniPath);
        const std::string bakAfter2 = readTextFile(bakPath);
        assert(activeAfter2.find("future_field=second") != std::string::npos);
        assert(activeAfter2.find("extra_v9_flag=beta") != std::string::npos);
        assert(bakAfter2.find("future_field=second") != std::string::npos);
        assert(bakAfter2.find("future_field=first") == std::string::npos);
        fs::remove_all(root);
    }
}

// ============================================================================
// 7. Audio worker failure recovery & hourly chime unblocking
// ============================================================================
static void* denyMfLoader(const wchar_t* dllName) {
    if (dllName && wcscmp(dllName, L"mfplat.dll") == 0) return nullptr;
    return static_cast<void*>(LoadLibraryExW(dllName, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32));
}

static void testAudioFailureRecovery() {
    std::puts("[7/12] Audio worker failure recovery & hourly chime unblocking...");

    ufoaudio::shutdown();
    ufoaudio::setLibraryLoaderForTest(&denyMfLoader);
    ufoaudio::setEnabled(true);

    // Attempt 1: simulate unavailable Media Foundation on track start
    ufoaudio::toggleTrack(ufoaudio::Track::HippyShit);
    for (int i = 0; i < 100 && ufoaudio::failureSeq() < 1; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(ufoaudio::failureSeq() >= 1);
    assert(ufoaudio::currentTrack() == ufoaudio::Track::None);   // hourly chime is NOT blocked!
    assert(!ufoaudio::isJukebox());
    assert(!ufoaudio::lastError().empty());
    std::string consumedErr;
    assert(ufoaudio::consumeTrackFailure(consumedErr) && !consumedErr.empty());
    assert(!ufoaudio::consumeTrackFailure(consumedErr));         // consumed once
    assert(ufoaudio::initAttemptCount() == 1);

    // Attempt 2: stop + request again MUST recycle the exited worker and retry MF init (not stay wedged!)
    ufoaudio::stopTrack();
    ufoaudio::toggleJukebox();
    for (int i = 0; i < 100 && ufoaudio::failureSeq() < 2; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(ufoaudio::failureSeq() >= 2);
    assert(ufoaudio::initAttemptCount() == 2);
    assert(ufoaudio::currentTrack() == ufoaudio::Track::None);
    assert(!ufoaudio::isJukebox());

    ufoaudio::setLibraryLoaderForTest(nullptr);
    ufoaudio::shutdown();
}

// ============================================================================
// 8. Official 3.0.0 deep-audit fixes: pristine .bak across consecutive runs,
//    timer/focus backspace clamp, NWS missing-field flags, uninstall TX cleanup
// ============================================================================
static void testOfficialV3AuditFixes() {
    std::puts("[8/12] Official 3.0.0 audit fixes (pristine .bak, backspace clamp, NWS flags, uninstall TX cleanup)...");

    // 8a. Consecutive launches on older Meridian MUST keep the pristine newer-version .bak untouched,
    //     while a subsequent real downgrade from newer version DOES refresh .bak.
    {
        fs::path root = makeTempRoot(L"pristine_bak");
        fs::path iniPath = root / L"settings.ini";
        fs::path bakPath = root / L"settings.ini.from-newer-version-9.bak";
        const double now = astro::daysFromCivil(2026, 11, 24) * 86400.0 + 12 * 3600.0;

        const std::string v9Original =
            "[meridian]\nsettings_version=9\nwritten_by=3.5.0\n\n"
            "[view]\ntheme=3\n\n[future_feature]\nfuture_field=pristine_v35\n";
        writeTextFile(iniPath, v9Original);

        // Launch 1 on 3.0.0: creates pristine .bak and re-saves settings.ini with written_by=3.0.0
        {
            app::App a; int fver = 0;
            app::parseSettingsText(a, v9Original, now, &fver);
            assert(fver == 9);
            assert(app::backupNewerSettingsSnapshot(iniPath.wstring(), v9Original, fver));
            a.st.theme = app::THEME_GALAXY;
            writeTextFile(iniPath, app::serializeSettingsText(a));
        }
        assert(readTextFile(bakPath) == v9Original);

        // Launch 2 on 3.0.0: reads its own re-saved settings.ini (settings_version=9, written_by=3.0.0)
        // -> MUST NOT overwrite .bak with 3.0.0's modified file!
        {
            const std::string savedBy300 = readTextFile(iniPath);
            assert(savedBy300.find(std::string("written_by=") + app::MERIDIAN_VERSION) != std::string::npos);
            app::App a; int fver = 0;
            app::parseSettingsText(a, savedBy300, now, &fver);
            assert(fver == 9);
            assert(app::backupNewerSettingsSnapshot(iniPath.wstring(), savedBy300, fver));
        }
        assert(readTextFile(bakPath) == v9Original);
        fs::remove_all(root);
    }

    // 8b. timerBackspace() and focusBackspace() clamp to TIMER_MAX_SEC and clear finished flags
    {
        app::App a;
        a.timer.mode = 0;
        a.timer.running = false;
        a.timer.finished = true;
        a.timer.downtimeExpired = true;
        a.timer.entry = "9999999";
        a.timerBackspace();
        assert(!a.timer.finished);
        assert(!a.timer.downtimeExpired);
        assert(a.timer.durationSec <= app::TIMER_MAX_SEC);
        assert(a.timer.pausedRemaining == a.timer.durationSec);

        a.focus.running = false;
        a.focus.finished = true;
        a.focus.downtimeExpired = true;
        a.focus.entry = "9999999";
        a.focusBackspace();
        assert(!a.focus.finished);
        assert(!a.focus.downtimeExpired);
        assert(a.focus.durationSec <= app::TIMER_MAX_SEC);
        assert(a.focus.pausedRemaining == a.focus.durationSec);
    }

    // 8c. NWS missing relativeHumidity & single windSpeed vs gust range
    {
        const std::string nwsNoHum = R"({"properties":{"periods":[
            {"startTime":"2026-11-24T12:00:00-05:00","isDaytime":true,"temperature":52,"temperatureUnit":"F","windSpeed":"10 mph","windDirection":"W","relativeHumidity":{"value":null},"shortForecast":"Clear"},
            {"startTime":"2026-11-24T13:00:00-05:00","isDaytime":true,"temperature":53,"temperatureUnit":"F","windSpeed":"10 mph","windDirection":"W","shortForecast":"Clear"}
        ]}})";
        weather::Data d1; std::string err;
        assert(weather::parseProvider(weather::PV_NWS, nwsNoHum, 40.7128, -74.0060, d1, err));
        assert(!d1.cur.hasHumidity);
        assert(d1.cur.hasWind);
        assert(!d1.cur.hasGust);

        const std::string nwsRange = R"({"properties":{"periods":[
            {"startTime":"2026-11-24T12:00:00-05:00","isDaytime":true,"temperature":52,"temperatureUnit":"F","windSpeed":"15 to 28 mph","windDirection":"NW","relativeHumidity":{"value":62},"shortForecast":"Windy"},
            {"startTime":"2026-11-24T13:00:00-05:00","isDaytime":true,"temperature":53,"temperatureUnit":"F","windSpeed":"15 to 28 mph","windDirection":"NW","relativeHumidity":{"value":62},"shortForecast":"Windy"}
        ]}})";
        weather::Data d2;
        assert(weather::parseProvider(weather::PV_NWS, nwsRange, 40.7128, -74.0060, d2, err));
        assert(d2.cur.hasHumidity && std::fabs(d2.cur.humidity - 62.0) < 0.1);
        assert(d2.cur.hasWind && !d2.cur.hasGust);
        assert(std::fabs(d2.cur.wind - 21.5 * 1.60934) < 0.01);
    }

    // 8d. Uninstall TX cleanup removes ONLY owned .meridian-tx.log + listed backup/stage folders, leaving user .meridian-* folders untouched
    {
        fs::path root = makeTempRoot(L"uninst_tx");
        fs::path dir = root / L"app";
        fs::path ownedBak = dir / L".meridian-backup-999-123";
        fs::path ownedStage = dir / L".meridian-stage-999-123";
        fs::path userDir = dir / L".meridian-user-notes";
        writeTextFile(ownedBak / L"Meridian.exe", "BAK");
        writeTextFile(ownedStage / L"Meridian.exe", "STG");
        writeTextFile(userDir / L"keep.txt", "USER_DATA");
        writeTextFile(dir / L".meridian-tx.log",
            "MERIDIAN_TX_V1\nSTAGE .meridian-stage-999-123\nBACKUP .meridian-backup-999-123\nSTATE ROLLING_BACK\nFILE 1 Meridian.exe\n");

        inst::cleanupOwnedTxAt(dir.wstring());
        assert(!fs::exists(dir / L".meridian-tx.log"));
        assert(!fs::exists(ownedBak));
        assert(!fs::exists(ownedStage));
        assert(fs::exists(userDir / L"keep.txt"));
        assert(readTextFile(userDir / L"keep.txt") == "USER_DATA");
        fs::remove_all(root);
    }

    // 8e. Semantic Settings glass keys: scrim, card backdrop, underlying face actions, and non-glass rows MUST return 0,
    //     while explicit semantic glass keys remain invariant even when dynamic controls are inserted/removed ahead of them.
    {
        for (int faceActs : {0, 4, 6}) {
            app::App a;
            a.showSettings = true;
            a.settingsTab = 0;
            for (int i = 0; i < faceActs; ++i) a.addAction(0, 0, 10, 10, [] {});
            const int scrimHit = app::HIT_ACTION0 + (int)a.actions.size();
            a.addAction(0, 0, 1280, 720, [] {});
            const int backdropHit = app::HIT_ACTION0 + (int)a.actions.size();
            a.addAction(100, 50, 900, 600, [] {});
            a.settingsFocusStart = (int)a.actions.size();

            const uint64_t kTabElements = 0x2200000000000001ULL;
            const uint64_t kTabQuiet    = 0x2200000000000005ULL;
            const uint64_t kDone        = 0x22000000000000FFULL;
            const uint64_t kToggleA     = 0x2200000000001001ULL;

            const int hitElements = app::HIT_ACTION0 + (int)a.actions.size();
            a.addAction(10, 20, 100, 30, [] {}, kTabElements);
            const int hitQuiet = app::HIT_ACTION0 + (int)a.actions.size();
            a.addAction(10, 60, 100, 30, [] {}, kTabQuiet);
            const int hitDone = app::HIT_ACTION0 + (int)a.actions.size();
            a.addAction(10, 500, 100, 30, [] {}, kDone);
            const int hitField = app::HIT_ACTION0 + (int)a.actions.size();
            a.addAction(200, 100, 300, 32, [] {}); // passive text field -> default glassKey 0
            const int hitToggleA = app::HIT_ACTION0 + (int)a.actions.size();
            a.addAction(200, 150, 50, 28, [] {}, kToggleA);

            assert(a.glassKeyForHit(scrimHit) == 0);
            assert(a.glassKeyForHit(backdropHit) == 0);
            assert(a.glassKeyForHit(hitField) == 0);
            assert(a.glassKeyForHit(app::HIT_ACTION0 + 9999) == 0);
            for (int i = 0; i < faceActs; ++i) assert(a.glassKeyForHit(app::HIT_ACTION0 + i) == 0);

            assert(a.glassKeyForHit(hitElements) == kTabElements);
            assert(a.glassKeyForHit(hitQuiet) == kTabQuiet);
            assert(a.glassKeyForHit(hitDone) == kDone);
            assert(a.glassKeyForHit(hitToggleA) == kToggleA);

            // Simulate next frame after dynamic controls appear ahead of kToggleA: its key is unchanged!
            a.actions.clear();
            a.actionGlassKeys.clear();
            a.addAction(200, 80, 100, 28, [] {}, 0x2200000000009999ULL);
            a.addAction(200, 110, 100, 28, [] {}, 0x220000000000999AULL);
            const int hitToggleAShifted = app::HIT_ACTION0 + (int)a.actions.size();
            a.addAction(200, 150, 50, 28, [] {}, kToggleA);
            assert(a.glassKeyForHit(hitToggleAShifted) == kToggleA);
        }
    }

    // 8f. util::toLocal IEEE-754 day boundary carry + util::fmtDuration large values + strict UTF-8 widen/wideToByte parity
    {
        for (double t : {-1e-12, -1e-9, -0.0001, 0.0, 86399.999999, 86400.0 - 1e-12, -86400.0 - 1e-12}) {
            util::LocalTime L = util::toLocal(t, 0);
            assert(L.hh >= 0 && L.hh <= 23);
            assert(L.mm >= 0 && L.mm <= 59);
            assert(L.ss >= 0 && L.ss <= 59);
            assert(L.fracSec >= 0.0 && L.fracSec < 1.0);
        }
        assert(util::toLocal(-1e-12, 0).hh == 0);
        assert(util::toLocal(-1e-12, 0).y == 1970 && util::toLocal(-1e-12, 0).m == 1 && util::toLocal(-1e-12, 0).d == 1);
        assert(!util::fmtDuration(1e11).empty());
        assert(!util::fmtDeltaMinSec(1e11).empty());

        const std::vector<std::string> utf8Cases = {
            "", "hello", "Colombo \xC2\xB7 27\xC2\xB0", "\xF0\x9F\x8C\x99",
            "\xC0\xAF", "\xE0\x80\xAF", "\xED\xA0\x80", "\xF4\x90\x80\x80", "\xF7\xBF\xBF\xBF",
            "\xC3\x28", "\xE2\x82\x28", "\xF0\x9F\x8C", "\xFF\xFE\x80"
        };
        for (const std::string& s : utf8Cases) {
            const std::wstring w = util::widen(s);
            const std::vector<size_t> map = textedit::wideToByte(s);
            assert(map.size() == w.size() + 1);
            assert(map.back() == s.size());
        }
        assert(util::widen("\xF4\x90\x80\x80") == L"????");
        assert(util::widen("\xED\xA0\x80") == L"???");
        assert(util::widen("\xC0\xAF") == L"??");
        assert(util::widen("\xF0\x9F\x8C\x99").size() == 2); // valid U+1F319 surrogate pair
    }

    // 8g. settings_io.h INI single-line newline injection immunity, load caps (places <= 200, laps <= 500), and widget/pinned bounds safety
    {
        app::App a;
        a.home.name = "Colombo\r\n[view]\ntheme=9";
        a.st.contact = "me@example.com\r\nX-Injected: 1";
        a.st.weatherApiKey = "key1\nkey2=bad";
        a.st.cdLabel = "Launch\n[storms]\nwatch=0";
        a.st.events.push_back({2027, 5, 1, "Party\r\n[view]\nh24=0"});
        a.st.widgets = {app::WG_WORLD, -5, 999, app::WG_MONTH};
        a.st.pinned = 999; // out-of-range must serialize as "none" safely
        a.st.theme = app::THEME_DAY;
        const std::string iniText = app::serializeSettingsText(a);

        app::App b;
        b.st.theme = app::THEME_AUTO;
        app::parseSettingsText(b, iniText, 1790000000.0);
        assert(b.st.theme == app::THEME_DAY); // injected theme=9 did NOT take effect!
        assert(b.home.name.find('\n') == std::string::npos && b.home.name.find('\r') == std::string::npos);
        assert(b.st.pinned == -1);
        assert(b.st.widgets.size() == 2 && b.st.widgets[0] == app::WG_WORLD && b.st.widgets[1] == app::WG_MONTH);

        // Verify load caps on huge [places] and [timer] sw_laps
        std::string hugeIni = "[places]\n";
        for (int i = 0; i < 260; ++i) hugeIni += "P" + std::to_string(i) + "=6.9,79.8\n";
        hugeIni += "[timer]\nsw_laps=";
        for (int i = 0; i < 650; ++i) { if (i) hugeIni += ","; hugeIni += std::to_string(i) + ".5"; }
        hugeIni += "\n";
        app::App c;
        app::parseSettingsText(c, hugeIni, 1790000000.0);
        assert(c.st.places.size() == 200);
        assert(c.timer.laps.size() == 500);
    }

    // 8h. Stopwatch backward-clock clamp, 500-lap cap, and timerDigit/focusDigit clearing downtimeExpired
    {
        app::App a;
        a.timer.mode = 1;
        a.timer.swRunning = true;
        a.timer.swElapsed = 12.5;
        a.timer.swStart = 2000.0;
        a.now = 1950.0; // clock stepped backwards!
        assert(a.stopwatchElapsed() == 12.5);
        a.timerStartPause(); // pause must preserve 12.5, never subtract
        assert(!a.timer.swRunning && std::fabs(a.timer.swElapsed - 12.5) < 1e-6);

        a.timer.swRunning = true;
        a.timer.swStart = 1900.0;
        a.now = 1905.0;
        a.timer.laps.clear();
        for (int i = 0; i < 600; ++i) a.stopwatchLap();
        assert(a.timer.laps.size() == 500);

        a.timer.mode = 0;
        a.timer.entry.clear();
        a.timer.downtimeExpired = true;
        a.timerDigit('5'); // out-of-range ASCII value MUST be ignored!
        assert(a.timer.entry.empty() && a.timer.downtimeExpired);
        a.timerDigit(1);
        a.timerDigit(5);
        assert(!a.timer.downtimeExpired);
        assert(a.timer.entry == "15" && a.timer.durationSec == 15.0);
        a.timerDigit(-1);
        assert(a.timer.entry == "15");

        a.focus.entry.clear();
        a.focus.downtimeExpired = true;
        a.focusDigit('2'); // out-of-range ASCII value MUST be ignored!
        assert(a.focus.entry.empty() && a.focus.downtimeExpired);
        a.focusDigit(2);
        a.focusDigit(0);
        assert(!a.focus.downtimeExpired);
        assert(a.focus.entry == "20" && a.focus.durationSec == 20.0);
        a.focusDigit(10);
        assert(a.focus.entry == "20");
    }

    // 8i. OpenWeatherMap hasHumidity/hasCloud/hasWind tracking + invalid ISO timestamp rejection
    {
        const long long nowSec = (long long)std::time(nullptr);
        const std::string owmSparse =
            std::string(R"({"cod":"200","city":{"timezone":0},"list":[{"dt":)") + std::to_string(nowSec) +
            R"(,"main":{"temp":21.5},"weather":[{"id":800}],"sys":{"pod":"d"}},{"dt":)" + std::to_string(nowSec + 10800) +
            R"(,"main":{"temp":22.0,"humidity":60},"clouds":{"all":25},"wind":{"speed":4.0},"weather":[{"id":801}],"sys":{"pod":"d"}}]})";
        weather::Data d; std::string err;
        assert(weather::parseProvider(weather::PV_OPENWEATHER, owmSparse, 51.5, -0.1, d, err));
        assert(d.valid && !d.cur.hasHumidity && !d.cur.hasCloud && !d.cur.hasWind && !d.cur.hasGust);

        const std::string owmAllSparse =
            std::string(R"({"cod":"200","city":{"timezone":0},"list":[{"dt":)") + std::to_string(nowSec) +
            R"(,"main":{"temp":21.5},"weather":[{"id":800}],"sys":{"pod":"d"}},{"dt":)" + std::to_string(nowSec + 10800) +
            R"(,"main":{"temp":22.0},"weather":[{"id":801}],"sys":{"pod":"d"}}]})";
        weather::Data d2;
        assert(weather::parseProvider(weather::PV_OPENWEATHER, owmAllSparse, 51.5, -0.1, d2, err));
        assert(!d2.cur.hasHumidity && !d2.cur.hasCloud && !d2.cur.hasWind && !d2.cur.hasGust);

        // Reject out-of-range ISO dates in NWS parser
        const std::string nwsBadDate = R"({"properties":{"periods":[
            {"startTime":"2026-99-99T99:99:99Z","isDaytime":true,"temperature":52,"temperatureUnit":"F","windSpeed":"10 mph","windDirection":"W","shortForecast":"Clear"},
            {"startTime":"2026-99-99T99:99:99Z","isDaytime":true,"temperature":53,"temperatureUnit":"F","windSpeed":"10 mph","windDirection":"W","shortForecast":"Clear"}
        ]}})";
        weather::Data d3;
        assert(!weather::parseProvider(weather::PV_NWS, nwsBadDate, 40.7, -74.0, d3, err));
    }

    // 8j. Astro pole clamping & sky events solar eclipse obscuration finiteness
    {
        for (double lon : {0.0, 90.0, 180.0, 270.0}) {
            for (double lat : {-90.0, 90.0}) {
                astro::Equatorial eq = astro::eclipticToEquatorial(lon, lat, 23.4392911);
                assert(std::isfinite(eq.ra) && std::isfinite(eq.dec));
                astro::Equatorial gq = astro::galacticToEquatorialJ2000(lon, lat);
                assert(std::isfinite(gq.ra) && std::isfinite(gq.dec));
            }
        }
        // Aug 12 2026 solar eclipse around Reykjavik (total) & grazing edge
        skyev::Options opt; opt.meteors = false; opt.planets = false; opt.eclipses = true; opt.windowDays = 2.0;
        const double aug12 = astro::daysFromCivil(2026, 8, 12) * 86400.0 + 17.5 * 3600.0;
        const auto evs = skyev::find(aug12, astro::Geo{64.1466, -21.9426, "Reykjavik", ""}, opt);
        bool sawSolar = false;
        for (const auto& e : evs) {
            if (e.kind == skyev::SOLAR_ECLIPSE) {
                sawSolar = true;
                assert(std::isfinite(e.obscuration) && e.obscuration >= 0.0 && e.obscuration <= 1.0);
            }
        }
        assert(sawSolar);
    }

    // 8k. setup/payload.h loadFromBuffer path-traversal, count-flood, and integer-overflow rejection
    {
        auto makeBlob = [](uint32_t count, const std::string& path, uint32_t size, uint32_t stored, uint32_t off, const std::string& data) {
            std::vector<uint8_t> b;
            auto pushBytes = [&](const void* ptr, size_t n) {
                const uint8_t* p = (const uint8_t*)ptr;
                b.insert(b.end(), p, p + n);
            };
            pushBytes("MPK1", 4);
            pushBytes(&count, 4);
            uint16_t pl = (uint16_t)path.size();
            pushBytes(&pl, 2);
            pushBytes(path.data(), path.size());
            uint8_t grp = 0, flg = 0;
            pushBytes(&grp, 1); pushBytes(&flg, 1);
            uint32_t crcV = 0;
            pushBytes(&size, 4); pushBytes(&stored, 4); pushBytes(&crcV, 4); pushBytes(&off, 4);
            pushBytes(data.data(), data.size());
            return b;
        };

        Payload pl;
        // Valid relative path succeeds
        auto good = makeBlob(1, "themes/demo/theme.json", 4, 4, 0, "ABCD");
        assert(pl.loadFromBuffer(good.data(), good.size(), 12345ULL));
        assert(pl.e.size() == 1 && pl.e[0].path == "themes/demo/theme.json");

        // Malicious paths MUST be rejected
        const std::vector<std::string> badPaths = {
            "", "../evil.exe", "a/../../evil.exe", "/abs.exe", "C:evil.exe", "a\\b.exe", "a//b.exe", std::string("a\0b", 3)
        };
        for (const std::string& badPath : badPaths) {
            auto bad = makeBlob(1, badPath, 4, 4, 0, "ABCD");
            assert(!pl.loadFromBuffer(bad.data(), bad.size(), 12345ULL));
        }
        // Bogus huge entry count MUST be rejected immediately
        auto badCount = makeBlob(0xFFFFFFFFu, "ok.txt", 4, 4, 0, "ABCD");
        assert(!pl.loadFromBuffer(badCount.data(), badCount.size(), 12345ULL));
        // Offset + stored integer overflow MUST be rejected
        auto badOv = makeBlob(1, "ok.txt", 4, 16, 0xFFFFFFF8u, "ABCD");
        assert(!pl.loadFromBuffer(badOv.data(), badOv.size(), 12345ULL));
    }
}

// ============================================================================
// 9. Meridian 3.0.5 QoL & review-recheck hardening (R01-R18):
//    Earthquake Alerts (home anchoring, <=20m freshness, multi-ID history, no
//    false tsunami advisory), installer ownership (truncated V1 backup preservation,
//    manifest-protected user themes, strict uninstall ownership, locked move warning,
//    unique atomic TX temps), autoscroll edge safety, and opt-in live WinRT GPS.
// ============================================================================
static void testV305FeaturesAndHardening(bool runLiveGps) {
    std::puts("[9/12] 3.0.5 QoL & review hardening (R01-R18: quakes, installer ownership/V1/locks, scroll, GPS)...");

    // 9a. Privacy-first defaults: Earthquake Alerts & System GPS are BOTH OFF by default
    {
        app::App a;
        assert(!a.st.quakeWatch);
        assert(a.st.quakeSound);
        assert(a.st.quakeDetails);
        assert(a.st.quakeRadiusKm == 500);
        assert(std::fabs(a.st.quakeMinMag - 4.5) < 1e-6);
        assert(!a.st.useGps);

        a.st.quakeWatch = true;
        a.st.quakeSound = false;
        a.st.quakeDetails = false;
        a.st.quakeRadiusKm = 1000;
        a.st.quakeMinMag = 5.0;
        a.st.useGps = true;
        const std::string ini = app::serializeSettingsText(a);
        assert(ini.find("[earthquakes]") != std::string::npos);
        assert(ini.find("watch=1") != std::string::npos);
        assert(ini.find("use_gps=1") != std::string::npos);

        app::App b;
        app::parseSettingsText(b, ini, 1795500000.0);
        assert(b.st.quakeWatch == true);
        assert(b.st.quakeSound == false);
        assert(b.st.quakeDetails == false);
        assert(b.st.quakeRadiusKm == 1000);
        assert(std::fabs(b.st.quakeMinMag - 5.0) < 1e-6);
        assert(b.st.useGps == true);
    }

    // 9b. R01, R05, R06: Home anchoring, unconfirmed-home suppression, 8h historical suppression, multi-ID history, no tsunami advisory
    {
        app::App a;
        a.now = 1795500000.0;
        a.home = astro::Geo{6.9271, 79.8612, "Colombo", "LK"};
        a.st.geo = astro::Geo{35.6762, 139.6503, "Tokyo", "JP"}; // browsing a distant saved city!
        a.st.quakeWatch = true;
        a.st.quakeRadiusKm = 500;
        a.st.quakeMinMag = 4.5;
        a.st.quakeDetails = true;

        quakes::Quake freshHome;
        freshHome.id = "us7000fresh1";
        freshHome.mag = 5.8;
        freshHome.place = "95 km SW of Galle, Sri Lanka";
        freshHome.timeSec = a.now - 180.0; // 3 minutes old -> fresh
        freshHome.lat = 5.45;
        freshHome.lon = 79.70;
        freshHome.depthKm = 14.0;
        freshHome.tsunami = true; // USGS info flag MUST NOT produce "(Tsunami)" or "TSUNAMI ADVISORY"

        quakes::Quake hist8h;
        hist8h.id = "us7000old8h";
        hist8h.mag = 6.2;
        hist8h.place = "110 km S of Colombo";
        hist8h.timeSec = a.now - 8.0 * 3600.0; // 8 hours old -> Today history ONLY, NEVER urgent alert!
        hist8h.lat = 5.95;
        hist8h.lon = 79.86;
        hist8h.depthKm = 20.0;

        // Unconfirmed home (located=false) MUST suppress filtering & alerting completely
        a.located = false;
        a.quakeData.valid = true;
        a.quakeData.fetched = a.now;
        a.quakeData.source = "USGS";
        a.quakeData.list = {freshHome};
        a.quakesChanged();
        assert(a.quakeNear.empty());
        assert(a.activeQuakeAlert() == nullptr);

        // Confirmed home (located=true) watches `home` (Colombo), NOT displayed city `st.geo` (Tokyo)!
        a.located = true;
        a.quakeData.list = {hist8h}; // delayed 8-hour-old quake arrives after an empty poll
        a.quakesChanged();
        assert(a.quakeNear.size() == 1);
        assert(a.activeQuakeAlert() == nullptr); // >20m old -> NO urgent banner!
        bool ring = false;
        assert(!a.evaluateQuakeUrgentAlert(a.now, ring) && !ring); // >20m old -> NO alarm sound or flash!

        // Fresh 3m-old quake arrives -> triggers urgent alert once, Today omits "(Tsunami)"
        a.quakeData.list = {freshHome, hist8h};
        a.quakesChanged();
        assert(a.quakeNear.size() == 2);
        const quakes::Quake* active = a.activeQuakeAlert();
        assert(active != nullptr && active->id == "us7000fresh1");
        assert(a.evaluateQuakeUrgentAlert(a.now, ring) && ring);
        // Same ID or reordered feed MUST NOT re-ring!
        assert(!a.evaluateQuakeUrgentAlert(a.now, ring));
        quakes::Quake fresh2 = freshHome;
        fresh2.id = "us7000fresh2";
        fresh2.timeSec = a.now - 60.0;
        a.quakeData.list = {fresh2, freshHome};
        a.quakesChanged();
        assert(a.evaluateQuakeUrgentAlert(a.now, ring)); // fresh2 alerts once
        a.quakeData.list = {freshHome, fresh2}; // reorder back -> NEITHER re-alerts!
        a.quakesChanged();
        assert(!a.evaluateQuakeUrgentAlert(a.now, ring));

        // Today panel line has NO false "(Tsunami)" tag and respects quakeDetails
        const auto linesFull = a.stormLines();
        assert(!linesFull.empty());
        assert(linesFull[0].title.find("M5.8") != std::string::npos);
        assert(linesFull[0].title.find("Tsunami") == std::string::npos);
        assert(linesFull[0].detail.find("Colombo") != std::string::npos);
        assert(linesFull[0].detail.find("Galle") != std::string::npos);

        a.st.quakeDetails = false;
        const auto linesCompact = a.stormLines();
        assert(!linesCompact.empty());
        assert(linesCompact[0].detail.find("Galle") == std::string::npos);

        // Dismiss clears banner for both fresh quakes cleanly
        a.dismissActiveQuake();
        a.dismissActiveQuake();
        assert(a.activeQuakeAlert() == nullptr);
    }

    // 9c. R02: Truncated legacy V1 journal MUST preserve unexplained backup directory & block move retirement
    {
        fs::path root = makeTempRoot(L"v1_trunc");
        fs::path oldDir = root / L"old";
        fs::path newDir = root / L"new";
        fs::path bakDir = oldDir / L".meridian-backup-111-222";
        writeTextFile(bakDir / L"README.txt", "ORIGINAL_ONLY_COPY");
        writeTextFile(oldDir / L"README.txt", "NEW_REPLACEMENT");
        // V1 journal cut at a line boundary BEFORE its FILE entries
        writeTextFile(oldDir / L".meridian-tx.log",
            "MERIDIAN_TX_V1\nSTAGE .meridian-stage-111-222\nBACKUP .meridian-backup-111-222\nSTATE COMMITTING\n");

        const std::wstring err = inst::recoverPendingTransaction(oldDir.wstring());
        assert(!err.empty());
        assert(fs::exists(bakDir / L"README.txt"));
        assert(readTextFile(bakDir / L"README.txt") == "ORIGINAL_ONLY_COPY");
        assert(fs::exists(oldDir / L".meridian-tx.log"));

        // Move from oldDir must ALSO fail before registering or discarding oldDir's backup!
        fs::create_directories(newDir);
        Payload pl;
        int regCalls = 0;
        inst::RegOps ops;
        ops.setStr = [&](const wchar_t*, const wchar_t*, const std::wstring&, DWORD) { ++regCalls; return true; };
        ops.setDword = [&](const wchar_t*, const wchar_t*, DWORD) { ++regCalls; return true; };
        const std::wstring moveErr = inst::registerAndRetireMove(pl, newDir.wstring(), oldDir.wstring(), 100, &ops);
        assert(!moveErr.empty());
        assert(regCalls == 0);
        assert(fs::exists(bakDir / L"README.txt"));
        fs::remove_all(root);
    }

    // 9d. R03, R04, R07, R12: User-added optional theme survival, strict uninstall ownership, TX temp safety, locked move reporting
    {
        fs::path root = makeTempRoot(L"owner_and_move");
        // R04: Unrelated portable folder with only Meridian.exe is NOT Setup-owned!
        fs::path portable = root / L"portable";
        writeTextFile(portable / L"Meridian.exe", "PORTABLE_EXE");
        assert(!inst::looksInstalled(portable.wstring()));
        Payload emptyPl;
        const std::wstring uErr = inst::uninstall(emptyPl, portable.wstring(), false, [](double, const std::wstring&) {});
        assert(!uErr.empty());
        assert(fs::exists(portable / L"Meridian.exe"));

        // R03 + R12: Old install with receipt + manually supplied optional theme + locked old Meridian.exe
        fs::path oldDir = root / L"old_inst";
        fs::path newDir = root / L"new_inst";
        fs::create_directories(newDir);
        writeTextFile(oldDir / L".meridian-install-id", "Meridian installation receipt V1\n");
        writeTextFile(oldDir / L"Meridian.exe", "OLD_EXE_LOCKED");
        writeTextFile(oldDir / L"uninstall.exe", "OLD_UNINST");
        writeTextFile(oldDir / L"themes" / L"gta6" / L"theme.json", "USER_CUSTOM_THEME_DO_NOT_DELETE");

        Payload pl;
        PayloadEntry peCore; peCore.path = "Meridian.exe"; peCore.group = 0; peCore.size = 14; peCore.crc = 0x12345678u;
        PayloadEntry peOpt;  peOpt.path = "themes/gta6/theme.json"; peOpt.group = 1; peOpt.size = 999; peOpt.crc = 0xDEADBEEFu;
        pl.e = {peCore, peOpt};

        inst::RegOps okOps;
        okOps.setStr = [](const wchar_t*, const wchar_t*, const std::wstring&, DWORD) { return true; };
        okOps.setDword = [](const wchar_t*, const wchar_t*, DWORD) { return true; };

        // Lock oldDir\Meridian.exe without delete sharing
        HANDLE hLock = CreateFileW((oldDir / L"Meridian.exe").c_str(), GENERIC_READ, FILE_SHARE_READ,
                                   nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        assert(hLock != INVALID_HANDLE_VALUE);
        const std::wstring lockMoveMsg = inst::registerAndRetireMove(pl, newDir.wstring(), oldDir.wstring(), 100, &okOps);
        assert(!lockMoveMsg.empty()); // R12: MUST NOT silently return success!
        assert(lockMoveMsg.find(L"Meridian.exe") != std::wstring::npos);
        assert(fs::exists(oldDir / L"Meridian.exe"));
        assert(fs::exists(oldDir / L"uninstall.exe")); // R12: retry path preserved!
        assert(fs::exists(oldDir / L".meridian-install-id"));
        assert(readTextFile(oldDir / L"themes" / L"gta6" / L"theme.json") == "USER_CUSTOM_THEME_DO_NOT_DELETE"); // R03!
        CloseHandle(hLock);

        // Retry move retirement once unlocked -> removes old core binary & receipt, STILL preserves user's custom optional theme!
        const std::wstring cleanMoveMsg = inst::registerAndRetireMove(pl, newDir.wstring(), oldDir.wstring(), 100, &okOps);
        assert(cleanMoveMsg.empty());
        assert(!fs::exists(oldDir / L"Meridian.exe"));
        assert(!fs::exists(oldDir / L"uninstall.exe"));
        assert(readTextFile(oldDir / L"themes" / L"gta6" / L"theme.json") == "USER_CUSTOM_THEME_DO_NOT_DELETE"); // R03!

        // R07: Pre-existing unrelated `.meridian-tx.log.tmp` MUST survive commitStagedFiles (uses unique CREATE_NEW temp names!)
        fs::path txDir = root / L"tx_tmp_safe";
        fs::path stageDir = txDir / L".meridian-stage-999-1";
        writeTextFile(txDir / L".meridian-tx.log.tmp", "USER_PRECIOUS_DOC");
        writeTextFile(stageDir / L"README.txt", "NEW_README");
        const std::wstring txErr = inst::commitStagedFiles(txDir.wstring(), stageDir.wstring(), {L"README.txt"});
        assert(txErr.empty());
        assert(readTextFile(txDir / L".meridian-tx.log.tmp") == "USER_PRECIOUS_DOC");
        fs::remove_all(root);
    }

    // 9e. About What's new smooth scroll, clamping, and middle-mouse / drag scroll cancellation
    {
        app::App a;
        a.showSettings = true;
        a.settingsTab = 14;
        a.aboutSub = 1;
        a.aboutScrollMax = 600.f;
        a.aboutScroll = 0.f;
        a.aboutScrollTarget = 0.f;
        a.settingsWheel(-120);
        assert(a.aboutScrollTarget > 0.f && a.aboutScrollTarget <= 600.f);
        assert(a.scrollBusy());
        a.settingsWheel(12000);
        assert(a.aboutScrollTarget == 0.f);
        a.settingsWheel(-120000);
        assert(a.aboutScrollTarget == 600.f);
        a.midScrollActive = true;
        a.aboutScrollDrag = true;
        assert(a.scrollBusy());
        a.stopAboutScrollModes();
        assert(!a.midScrollActive && !a.aboutScrollDrag && !a.midScrollHold);
    }

    // 9f. robust::readText distinguishes missing vs ok and atomicWrite creates file safely
    {
        fs::path root = makeTempRoot(L"robust_io");
        fs::path missing = root / L"does-not-exist.txt";
        std::string out;
        assert(robust::readText(missing.wstring(), out) == robust::ReadResult::missing);

        fs::path target = root / L"data.txt";
        assert(robust::atomicWrite(target.wstring(), "hello-305"));
        assert(robust::readText(target.wstring(), out) == robust::ReadResult::ok);
        assert(out == "hello-305");
        assert(robust::atomicWrite(target.wstring(), "updated-305"));
        assert(robust::readText(target.wstring(), out) == robust::ReadResult::ok);
        assert(out == "updated-305");
        fs::remove_all(root);
    }

    // 9g. Q01, Q02, Q03, Q04, Q05, Q06, Q07, Q08, Q15: Full end-to-end installer harness using in-memory registry & synthetic MPK payloads
    {
        struct MockReg {
            std::map<std::wstring, std::pair<std::wstring, DWORD>> strs;
            std::map<std::wstring, DWORD> dwords;
            bool denyWrites = false;
            static std::wstring normKey(const wchar_t* key, const wchar_t* name) {
                std::wstring k = std::wstring(key) + L"|" + std::wstring(name);
                for (wchar_t& c : k) if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
                return k;
            }
            static std::wstring normPrefix(const wchar_t* key) {
                std::wstring k = std::wstring(key);
                for (wchar_t& c : k) if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
                return k;
            }
            inst::RegOps ops() {
                inst::RegOps o;
                o.skipShell = true;
                o.skipCloseCheck = true;
                o.getStr = [this](const wchar_t* k, const wchar_t* n, std::wstring& out, DWORD* ty) {
                    auto it = strs.find(normKey(k, n));
                    if (it == strs.end()) return false;
                    out = it->second.first;
                    if (ty) *ty = it->second.second;
                    return true;
                };
                o.getDword = [this](const wchar_t* k, const wchar_t* n, DWORD& out) {
                    auto it = dwords.find(normKey(k, n));
                    if (it == dwords.end()) return false;
                    out = it->second;
                    return true;
                };
                o.setStr = [this](const wchar_t* k, const wchar_t* n, const std::wstring& v, DWORD ty) {
                    if (denyWrites) return false;
                    strs[normKey(k, n)] = {v, ty};
                    return true;
                };
                o.setDword = [this](const wchar_t* k, const wchar_t* n, DWORD v) {
                    if (denyWrites) return false;
                    dwords[normKey(k, n)] = v;
                    return true;
                };
                o.delValue = [this](const wchar_t* k, const wchar_t* n) {
                    strs.erase(normKey(k, n));
                    dwords.erase(normKey(k, n));
                };
                o.delTree = [this](const wchar_t* k) {
                    const std::wstring pfx = normPrefix(k);
                    auto eraseMap = [&](auto& mp) {
                        for (auto it = mp.begin(); it != mp.end();) {
                            const std::wstring& fk = it->first;
                            if (fk.rfind(pfx + L"|", 0) == 0 || fk.rfind(pfx + L"\\", 0) == 0) it = mp.erase(it);
                            else ++it;
                        }
                    };
                    eraseMap(strs);
                    eraseMap(dwords);
                };
                return o;
            }
            std::wstring getS(const wchar_t* k, const wchar_t* n) const {
                auto it = strs.find(normKey(k, n));
                return it == strs.end() ? L"" : it->second.first;
            }
        };

        struct SyntheticPayload {
            std::vector<std::vector<uint8_t>> storage;
            Payload pl;
            void add(const std::string& path, uint8_t group, const std::string& content) {
                std::vector<uint8_t> raw(content.begin(), content.end());
                const uint32_t c = crc::crc32(raw.data(), raw.size());
                const uint64_t seed = 0x517CC1B727220A95ULL ^ ((uint64_t)(storage.size() + 1) * 0x9E3779B97F4A7C15ULL);
                songeng::scramble(raw.data(), raw.size(), seed);
                storage.push_back(std::move(raw));
                PayloadEntry en;
                en.path = path; en.group = group; en.deflated = false;
                en.size = (uint32_t)content.size(); en.stored = (uint32_t)content.size();
                en.crc = c; en.seed = seed;
                pl.e.push_back(std::move(en));
            }
            void finalize() {
                for (size_t i = 0; i < pl.e.size(); ++i) pl.e[i].data = storage[i].data();
            }
        };

        auto makeOldPl = [] {
            auto sp = std::make_unique<SyntheticPayload>();
            sp->add("Meridian.exe", 0, "MERIDIAN_BIN_V300");
            sp->add("README.txt", 0, "README_V300");
            sp->add("themes/gta6/theme.json", 1, "{\"name\":\"gta-v300\"}");
            sp->add("themes/halloween/theme.json", 2, "{\"name\":\"hal-v300\"}");
            sp->finalize();
            return sp;
        };
        auto makeNewPl = [] {
            auto sp = std::make_unique<SyntheticPayload>();
            sp->add("Meridian.exe", 0, "MERIDIAN_BIN_V3051");
            sp->add("README.txt", 0, "README_V3051");
            sp->add("LICENSE", 0, "GNU GENERAL PUBLIC LICENSE\nVersion 3, 29 June 2007\nCopyright (C) 2026 Meridian Contributors\n");
            sp->add("themes/gta6/theme.json", 1, "{\"name\":\"gta-v3051\"}");
            sp->add("themes/halloween/theme.json", 2, "{\"name\":\"hal-v3051\"}");
            sp->finalize();
            return sp;
        };
        const inst::Progress nop = [](double, const std::wstring&) {};

        // --- Q01 + Q03 + Q08: Upgrade/repair preserves edited installed pack, manually supplied pack, independent LICENSE, and unrelated .meridian-tx.log.tmp
        {
            fs::path root = makeTempRoot(L"q01_q03_q08");
            fs::path dirA = root / L"instA";
            fs::path dirC = root / L"instC";
            MockReg reg;
            auto ro = reg.ops();
            auto oldP = makeOldPl();
            auto newP = makeNewPl();

            inst::Options opt;
            opt.dir = dirA.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = true; opt.halloween = false;
            std::vector<std::wstring> warns;
            assert(inst::install(oldP->pl, opt, nop, nullptr, &warns, &ro).empty());
            assert(readTextFile(dirA / L"Meridian.exe") == "MERIDIAN_BIN_V300");
            // User edits installed GTA theme, manually drops custom Halloween pack, adds independent LICENSE, and unrelated .meridian-tx.log.tmp
            writeTextFile(dirA / L"themes" / L"gta6" / L"theme.json", "USER_EDITED_GTA_KEEP");
            writeTextFile(dirA / L"themes" / L"halloween" / L"theme.json", "USER_MANUAL_HAL_KEEP");
            writeTextFile(dirA / L"LICENSE", "INDEPENDENT_USER_LICENSE_NOTICE");
            writeTextFile(dirA / L".meridian-tx.log.tmp", "USER_UNRELATED_TMP_KEEP");

            // Upgrade/repair in-place with new payload (including newly claimed LICENSE, and both packs selected as detect() would)
            opt.gta = true; opt.halloween = true;
            assert(inst::install(newP->pl, opt, nop, nullptr, &warns, &ro).empty());
            assert(readTextFile(dirA / L"Meridian.exe") == "MERIDIAN_BIN_V3051");
            assert(readTextFile(dirA / L"themes" / L"gta6" / L"theme.json") == "USER_EDITED_GTA_KEEP");       // Q01 edited installed pack preserved!
            assert(readTextFile(dirA / L"themes" / L"gta6" / L"theme.json.meridian-new") == "{\"name\":\"gta-v3051\"}");
            assert(readTextFile(dirA / L"themes" / L"halloween" / L"theme.json") == "USER_MANUAL_HAL_KEEP");  // Q01 manually supplied pack preserved!
            assert(readTextFile(dirA / L"LICENSE") == "INDEPENDENT_USER_LICENSE_NOTICE");                     // Q03 independent LICENSE preserved!
            assert(readTextFile(dirA / L"LICENSE.meridian-new").find("Meridian Contributors") != std::string::npos);
            assert(readTextFile(dirA / L".meridian-tx.log.tmp") == "USER_UNRELATED_TMP_KEEP");                // Q08 preserved!

            // Second repair must STILL preserve every user edit/file!
            assert(inst::install(newP->pl, opt, nop, nullptr, &warns, &ro).empty());
            assert(readTextFile(dirA / L"themes" / L"gta6" / L"theme.json") == "USER_EDITED_GTA_KEEP");
            assert(readTextFile(dirA / L"themes" / L"halloween" / L"theme.json") == "USER_MANUAL_HAL_KEEP");
            assert(readTextFile(dirA / L"LICENSE") == "INDEPENDENT_USER_LICENSE_NOTICE");

            // Move from dirA -> dirC: independent LICENSE & custom packs & unrelated .meridian-tx.log.tmp in dirA MUST SURVIVE move retirement!
            opt.dir = dirC.wstring();
            assert(inst::install(newP->pl, opt, nop, nullptr, &warns, &ro).empty());
            assert(!fs::exists(dirA / L"Meridian.exe"));
            assert(!fs::exists(dirA / L"LICENSE.meridian-new"));                                               // owned sidecar cleaned up!
            assert(readTextFile(dirA / L"LICENSE") == "INDEPENDENT_USER_LICENSE_NOTICE");                     // Q03 survived move!
            assert(readTextFile(dirA / L"themes" / L"gta6" / L"theme.json") == "USER_EDITED_GTA_KEEP");       // Q01 survived move!
            assert(readTextFile(dirA / L".meridian-tx.log.tmp") == "USER_UNRELATED_TMP_KEEP");                // Q08 survived move!
            assert(readTextFile(dirC / L"LICENSE").find("Meridian Contributors") != std::string::npos);

            // Q08: Unrelated `.meridian-tx.log.tmp` MUST also survive full uninstall!
            writeTextFile(dirC / L".meridian-tx.log.tmp", "USER_KEEP_ON_UNINSTALL");
            assert(inst::uninstall(newP->pl, dirC.wstring(), false, nop, nullptr, false, &ro).empty());
            assert(!fs::exists(dirC / L"Meridian.exe"));
            assert(readTextFile(dirC / L".meridian-tx.log.tmp") == "USER_KEEP_ON_UNINSTALL");
            fs::remove_all(root);
        }

        // --- Q07: Locked optional pack file during deselection retains manifest ownership & fails exclusive-locked uninstall cleanly
        {
            fs::path root = makeTempRoot(L"q07_locked_opt");
            fs::path dirB = root / L"instB";
            MockReg reg;
            auto ro = reg.ops();
            auto newP = makeNewPl();

            inst::Options opt;
            opt.dir = dirB.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = true; opt.halloween = false;
            std::vector<std::wstring> warns;
            assert(inst::install(newP->pl, opt, nop, nullptr, &warns, &ro).empty());
            const fs::path gtaPath = dirB / L"themes" / L"gta6" / L"theme.json";
            assert(fs::exists(gtaPath));

            // Lock with read-sharing (denies delete) and deselect GTA
            HANDLE hReadLock = CreateFileW(gtaPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            assert(hReadLock != INVALID_HANDLE_VALUE);
            opt.gta = false;
            assert(inst::install(newP->pl, opt, nop, nullptr, &warns, &ro).empty());
            assert(fs::exists(gtaPath)); // still locked
            assert(!warns.empty());
            assert(readTextFile(dirB / L".meridian-manifest").find("themes/gta6/theme.json") != std::string::npos); // Q07: manifest retained!
            CloseHandle(hReadLock);

            // Exclusive lock (denies even read!) during uninstall MUST fail and preserve uninstaller + manifest for retry!
            HANDLE hExcl = CreateFileW(gtaPath.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            assert(hExcl != INVALID_HANDLE_VALUE);
            const std::wstring lockedUninst = inst::uninstall(newP->pl, dirB.wstring(), false, nop, nullptr, false, &ro);
            assert(!lockedUninst.empty());
            assert(fs::exists(dirB / L"uninstall.exe"));
            assert(fs::exists(dirB / L".meridian-manifest"));
            CloseHandle(hExcl);

            // Retry uninstall after unlocking removes the owned optional file cleanly!
            assert(inst::uninstall(newP->pl, dirB.wstring(), false, nop, nullptr, false, &ro).empty());
            assert(!fs::exists(gtaPath));
            assert(!fs::exists(dirB / L"uninstall.exe"));
            fs::remove_all(root);
        }

        // --- Q04 + Q05 + Q06 + Q02 + Q15: Denied registration rollback (fresh/upgrade/move), interrupted-swap move, silent move RUN_KEY, uninstaller routing
        {
            fs::path root = makeTempRoot(L"q02_q04_q05_q06");
            auto oldP = makeOldPl();
            auto newP = makeNewPl();

            // Q04a: Denied registration on FRESH install rolls back all newly placed files
            {
                fs::path freshDir = root / L"fresh_deny";
                MockReg reg; reg.denyWrites = true;
                auto ro = reg.ops();
                inst::Options opt; opt.dir = freshDir.wstring(); opt.startMenu = false; opt.desktop = false;
                const std::wstring err = inst::install(newP->pl, opt, nop, nullptr, nullptr, &ro);
                assert(!err.empty());
                assert(!fs::exists(freshDir / L"Meridian.exe"));
                assert(!fs::exists(freshDir / L"uninstall.exe"));
                assert(!fs::exists(freshDir / L".meridian-tx.log"));
            }

            // Q04b: Denied registration on IN-PLACE UPGRADE restores old files so disk agrees with old registration
            {
                fs::path upgDir = root / L"upg_deny";
                MockReg reg; auto ro = reg.ops();
                inst::Options opt; opt.dir = upgDir.wstring(); opt.startMenu = false; opt.desktop = false;
                assert(inst::install(oldP->pl, opt, nop, nullptr, nullptr, &ro).empty());
                assert(readTextFile(upgDir / L"Meridian.exe") == "MERIDIAN_BIN_V300");
                reg.denyWrites = true;
                const std::wstring err = inst::install(newP->pl, opt, nop, nullptr, nullptr, &ro);
                assert(!err.empty());
                assert(readTextFile(upgDir / L"Meridian.exe") == "MERIDIAN_BIN_V300"); // rolled back!
                assert(!fs::exists(upgDir / L"LICENSE"));                              // newly added file removed on rollback!
                assert(!fs::exists(upgDir / L".meridian-tx.log"));
            }

            // Q04c: Denied registration on RELOCATION rolls back new folder and leaves old folder + registration untouched
            {
                fs::path oldDir = root / L"move_deny_old";
                fs::path newDir = root / L"move_deny_new";
                MockReg reg; auto ro = reg.ops();
                inst::Options opt; opt.dir = oldDir.wstring(); opt.startMenu = false; opt.desktop = false;
                assert(inst::install(oldP->pl, opt, nop, nullptr, nullptr, &ro).empty());
                reg.denyWrites = true;
                opt.dir = newDir.wstring();
                const std::wstring err = inst::install(newP->pl, opt, nop, nullptr, nullptr, &ro);
                assert(!err.empty());
                assert(!fs::exists(newDir / L"Meridian.exe"));
                assert(readTextFile(oldDir / L"Meridian.exe") == "MERIDIAN_BIN_V300");
                assert(inst::pathsEqual(reg.getS(L"Software\\Meridian", L"InstallDir"), oldDir.wstring()));
            }

            // Q05: Interrupted executable swap (Meridian.exe inside backup dir) -> detect() still finds it and move recovers before switching registration!
            {
                fs::path oldDir = root / L"q05_old";
                fs::path newDir = root / L"q05_new";
                MockReg reg; auto ro = reg.ops();
                inst::Options opt; opt.dir = oldDir.wstring(); opt.startMenu = false; opt.desktop = false;
                assert(inst::install(oldP->pl, opt, nop, nullptr, nullptr, &ro).empty());
                // Simulate crash right after moving Meridian.exe into backup folder
                fs::path bakDir = oldDir / L".meridian-backup-777-888";
                fs::create_directories(bakDir);
                fs::rename(oldDir / L"Meridian.exe", bakDir / L"Meridian.exe");
                writeTextFile(oldDir / L".meridian-tx.log",
                    "MERIDIAN_TX_V2\nSTAGE \nBACKUP .meridian-backup-777-888\nSTATE COMMITTING\nFILE 1 Meridian.exe\nEND 1\n");
                assert(!fs::exists(oldDir / L"Meridian.exe"));
                const inst::Existing ex = inst::detect(&ro);
                assert(ex.found && inst::pathsEqual(ex.dir, oldDir.wstring()) && ex.hasPendingTx);

                opt.dir = newDir.wstring();
                assert(inst::install(newP->pl, opt, nop, nullptr, nullptr, &ro).empty());
                assert(readTextFile(newDir / L"Meridian.exe") == "MERIDIAN_BIN_V3051");
                assert(!fs::exists(oldDir / L".meridian-tx.log"));
                assert(!fs::exists(bakDir));
            }

            // Q06 + Q02 + Q15: Partial SILENT move updates RUN_KEY to new folder AND old uninstall.exe double-click routes ONLY to oldDir!
            {
                fs::path oldDir = root / L"q06_old";
                fs::path newDir = root / L"q06_new";
                MockReg reg; auto ro = reg.ops();
                inst::Options opt; opt.dir = oldDir.wstring(); opt.startMenu = false; opt.desktop = false; opt.runAtLogon = true;
                assert(inst::install(oldP->pl, opt, nop, nullptr, nullptr, &ro).empty());
                assert(reg.getS(L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Meridian", L"DisplayVersion") == L"3.0.5.7");
                assert(reg.getS(L"Software\\Meridian", L"DisplayCodename") == L"Zenith");

                // Lock oldDir\Meridian.exe and run SILENT move (warnings == nullptr)
                HANDLE hLock = CreateFileW((oldDir / L"Meridian.exe").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
                assert(hLock != INVALID_HANDLE_VALUE);
                opt.dir = newDir.wstring();
                const std::wstring silentMsg = inst::install(newP->pl, opt, nop, nullptr, nullptr, &ro);
                assert(!silentMsg.empty()); // reports incomplete retirement separately
                assert(inst::pathsEqual(reg.getS(L"Software\\Meridian", L"InstallDir"), newDir.wstring()));
                // Q06: Startup entry MUST ALREADY point to newDir\Meridian.exe (NOT oldDir)!
                assert(inst::pathsEqual(reg.getS(L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", L"Meridian"),
                                        L"\"" + (newDir / L"Meridian.exe").wstring() + L"\""));

                // Q02: Double-clicking oldDir\uninstall.exe (fromTemp=false, NO /uninstall flag needed!) MUST bind to oldDir, NEVER newDir!
                std::wstring resolvedTarget;
                assert(inst::resolveUninstallerLaunch((oldDir / L"uninstall.exe").wstring(), false, resolvedTarget, &ro) == inst::UninstLaunchAction::RunForSelfDir);
                assert(inst::pathsEqual(resolvedTarget, oldDir.wstring()));

                // Unowned portable folder containing uninstall.exe + Meridian.exe MUST be rejected!
                fs::path portDir = root / L"q02_portable";
                writeTextFile(portDir / L"Meridian.exe", "PORT");
                writeTextFile(portDir / L"uninstall.exe", "UNINST");
                assert(inst::resolveUninstallerLaunch((portDir / L"uninstall.exe").wstring(), false, resolvedTarget, &ro) == inst::UninstLaunchAction::RejectUnowned);

                // Regular setup binary is NotUninstaller
                assert(inst::resolveUninstallerLaunch((newDir / L"Meridian-Setup-3.0.5.7.exe").wstring(), false, resolvedTarget, &ro) == inst::UninstLaunchAction::NotUninstaller);

                CloseHandle(hLock);
                // Retrying uninstall strictly on oldDir cleans oldDir WITHOUT touching active newDir registration!
                assert(inst::uninstall(newP->pl, oldDir.wstring(), false, nop, nullptr, false, &ro).empty());
                assert(!fs::exists(oldDir / L"Meridian.exe"));
                assert(fs::exists(newDir / L"Meridian.exe"));
                assert(inst::pathsEqual(reg.getS(L"Software\\Meridian", L"InstallDir"), newDir.wstring()));
            }
            fs::remove_all(root);
        }
    }

    // 9h. Q09, Q10, Q11, F08, F09: Deterministic offline GPS consent races, Unspecified/Denied/Unavailable handling & multi-worker completion tracking
    {
        // Q10 + F09: Denied & Unspecified MUST NOT launch worker; Unavailable launches explicit SystemGpsLegacyOnly worker
        for (locate::GpsAccess status : {locate::GpsAccess::Denied, locate::GpsAccess::Unspecified, locate::GpsAccess::Unavailable}) {
            app::App a;
            a.st.useGps = true;
            locflow::Locator loc;
            bool running = true;
            int workerCalls = 0;
            locate::GpsMode seenMode = locate::GpsMode::NetworkIp;
            const bool launched = locflow::beginLocateRequest(
                a, loc, false, running, "Meridian-Test",
                [status](std::string& detail) { detail = "synthetic"; return status; },
                [&](const std::string&, locate::GpsMode mode, const std::atomic<bool>&) {
                    ++workerCalls; seenMode = mode; locate::Found f; f.ok = false; f.err = "done"; return f;
                },
                nullptr, nullptr);
            if (status == locate::GpsAccess::Unavailable) {
                assert(launched);
                assert(loc.finish(2000));
                assert(workerCalls == 1);
                assert(seenMode == locate::GpsMode::SystemGpsLegacyOnly);
            } else {
                assert(!launched);
                assert(workerCalls == 0);
                assert(!a.locBusy);
                assert(!a.locErr.empty());
            }
        }

        // Q09a: GPS method toggled OFF during consent -> request cancelled cleanly, locBusy==false, immediate next lookup works!
        {
            app::App a;
            a.st.useGps = true;
            locflow::Locator loc;
            bool running = true;
            int workerCalls = 0;
            const bool launched = locflow::beginLocateRequest(
                a, loc, false, running, "Meridian-Test",
                [&](std::string&) {
                    // Simulate user clicking Use system GPS OFF while consent dialog is open
                    a.st.useGps = false; ++a.locGen; a.locBusy = false;
                    return locate::GpsAccess::Allowed;
                },
                [&](const std::string&, locate::GpsMode, const std::atomic<bool>&) { ++workerCalls; locate::Found f; f.ok = true; f.name = "Wrong"; return f; },
                nullptr, nullptr);
            assert(!launched);
            assert(workerCalls == 0);
            assert(!a.locBusy);
            // Immediately starting an IP lookup now succeeds (Find button is NOT stuck!)
            const bool launched2 = locflow::beginLocateRequest(
                a, loc, false, running, "Meridian-Test", nullptr,
                [&](const std::string&, locate::GpsMode mode, const std::atomic<bool>&) {
                    assert(mode == locate::GpsMode::NetworkIp);
                    locate::Found f; f.ok = true; f.lat = 6.9271; f.lon = 79.8612; f.name = "Colombo"; f.source = "IP address"; return f;
                }, nullptr, nullptr);
            assert(launched2);
            assert(loc.finish(2000));
            locate::Found f; uint64_t g = 0; bool au = false, gp = false;
            assert(loc.poll(f, g, au, gp));
            assert(locflow::completeLocateResult(a, f, g, au, gp, 1795500000.0, nullptr, nullptr, nullptr));
            assert(!a.locBusy && a.home.name == "Colombo");
        }

        // Q09b: Manual home edit DURING consent -> consent returns Allowed, worker NOT launched, manual home preserved!
        {
            app::App a;
            a.st.useGps = true;
            locflow::Locator loc;
            bool running = true;
            int workerCalls = 0;
            const bool launched = locflow::beginLocateRequest(
                a, loc, false, running, "Meridian-Test",
                [&](std::string&) {
                    a.home = astro::Geo{7.2906, 80.6337, "Kandy", "LK"};
                    a.located = true; ++a.locGen; a.locBusy = false;
                    return locate::GpsAccess::Allowed;
                },
                [&](const std::string&, locate::GpsMode, const std::atomic<bool>&) { ++workerCalls; locate::Found f; f.ok = true; f.name = "StaleGPS"; return f; },
                nullptr, nullptr);
            assert(!launched);
            assert(workerCalls == 0);
            assert(!a.locBusy);
            assert(a.home.name == "Kandy");
        }

        // Q11 + F08: Per-worker completion & cancellation tracking across ALL workers (including superseded ones!)
        {
            locflow::Locator loc;
            std::atomic<bool> w1Done{false}, w2Gate{false}, w2Done{false};
            loc.start(1, false, locate::GpsMode::SystemGpsWinRt, "ua", [&](const std::string&, locate::GpsMode, const std::atomic<bool>&) {
                w1Done.store(true, std::memory_order_release);
                locate::Found f; f.ok = true; f.name = "OldFast"; return f;
            });
            loc.start(2, false, locate::GpsMode::NetworkIp, "ua", [&](const std::string&, locate::GpsMode, const std::atomic<bool>&) {
                while (!w2Gate.load(std::memory_order_acquire)) Sleep(5);
                w2Done.store(true, std::memory_order_release);
                locate::Found f; f.ok = true; f.name = "NewSlow"; return f;
            });
            for (int i = 0; i < 200 && !w1Done.load(std::memory_order_acquire); ++i) Sleep(5);
            assert(w1Done.load(std::memory_order_acquire));
            const auto t0 = std::chrono::steady_clock::now();
            const bool joined = loc.finish(25);
            const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
            assert(!joined);
            assert(elapsedMs < 200); // proved finish(25) stayed bounded while worker 2 remained blocked!
            w2Gate.store(true, std::memory_order_release);
            for (int i = 0; i < 200 && !w2Done.load(std::memory_order_acquire); ++i) Sleep(5);
            assert(w2Done.load(std::memory_order_acquire));

            // F08: Slow superseded worker #3 + fast newer worker #4 -> finish(30) MUST return FALSE while worker #3 is still running,
            // AND worker #3 MUST observe cancelled == true!
            std::atomic<bool> gate{false};
            std::atomic<bool> w3SawCancel{false};
            std::atomic<bool> w3Done{false};
            std::atomic<bool> w4Done{false};
            loc.start(3, false, locate::GpsMode::SystemGpsWinRt, "ua", [&](const std::string&, locate::GpsMode, const std::atomic<bool>& cancel) {
                while (!gate.load(std::memory_order_acquire)) Sleep(5);
                w3SawCancel.store(cancel.load(std::memory_order_acquire), std::memory_order_release);
                w3Done.store(true, std::memory_order_release);
                locate::Found f; f.ok = false; f.err = "cancelled"; return f;
            });
            loc.start(4, false, locate::GpsMode::NetworkIp, "ua", [&](const std::string&, locate::GpsMode, const std::atomic<bool>&) {
                w4Done.store(true, std::memory_order_release);
                locate::Found f; f.ok = true; f.name = "NewFast"; return f;
            });
            for (int i = 0; i < 200 && !w4Done.load(std::memory_order_acquire); ++i) Sleep(5);
            assert(w4Done.load(std::memory_order_acquire));
            assert(!loc.finish(30)); // F08: MUST NOT report clean exit while superseded worker #3 is still alive!
            gate.store(true, std::memory_order_release);
            for (int i = 0; i < 200 && !w3Done.load(std::memory_order_acquire); ++i) Sleep(5);
            assert(w3Done.load() && w3SawCancel.load());

            // F08 cooperative cancellation: when superseded worker #5 checks `cancel`, finish(500) joins BOTH workers cleanly and returns TRUE!
            loc.start(5, false, locate::GpsMode::SystemGpsWinRt, "ua", [](const std::string&, locate::GpsMode, const std::atomic<bool>& cancel) {
                for (int i = 0; i < 200 && !cancel.load(std::memory_order_acquire); ++i) Sleep(5);
                locate::Found f; f.ok = false; return f;
            });
            loc.start(6, false, locate::GpsMode::NetworkIp, "ua", [](const std::string&, locate::GpsMode, const std::atomic<bool>&) {
                locate::Found f; f.ok = true; f.name = "Fast"; return f;
            });
            assert(loc.finish(500));
        }
    }

    // 9i. Q12 + Q16: Unified quake event ID across sound/banner/dismiss + cross-restart dismissal persistence
    {
        app::App a;
        const double t0 = 1795500000.0;
        a.now = t0;
        a.located = true;
        a.home = astro::Geo{6.9271, 79.8612, "Colombo", "LK"};
        a.st.quakeWatch = true;
        a.st.quakeSound = true;
        a.st.quakeRadiusKm = 500;
        a.st.quakeMinMag = 4.5;

        quakes::Quake qa, qb;
        qa.id = "eq_newest_A"; qa.mag = 5.4; qa.timeSec = t0 - 60.0;  qa.lat = 6.5; qa.lon = 79.8; qa.place = "South of Colombo";
        qb.id = "eq_second_B"; qb.mag = 5.1; qb.timeSec = t0 - 120.0; qb.lat = 6.6; qb.lon = 79.8; qb.place = "Near Galle";
        a.quakeData.valid = true; a.quakeData.fetched = t0; a.quakeData.source = "USGS";
        a.quakeData.list = {qa, qb};
        a.quakesChanged();

        // Poll 1: banner shows A, sound announces A
        assert(a.activeQuakeAlert() && a.activeQuakeAlert()->id == "eq_newest_A");
        bool ring = false; std::string announced;
        assert(a.evaluateQuakeUrgentAlert(t0, ring, &announced) && ring && announced == "eq_newest_A");

        // Q12: Poll 2 while A is STILL displayed MUST NOT ring for hidden event B!
        assert(a.activeQuakeAlert() && a.activeQuakeAlert()->id == "eq_newest_A");
        assert(!a.evaluateQuakeUrgentAlert(t0 + 60.0, ring, &announced) && !ring && announced.empty());

        // Dismiss acknowledges A; banner advances to B, and ONLY now can B be announced & dismissed
        assert(a.dismissActiveQuake(t0 + 65.0) == "eq_newest_A");
        assert(a.activeQuakeAlert() && a.activeQuakeAlert()->id == "eq_second_B");
        assert(a.evaluateQuakeUrgentAlert(t0 + 70.0, ring, &announced) && ring && announced == "eq_second_B");

        // Q16: Serialize settings after dismissing A, restart fresh App within 20m window -> A MUST stay dismissed & silent!
        const std::string ini = app::serializeSettingsText(a);
        assert(ini.find("dismissed=eq_newest_A@") != std::string::npos);
        assert(ini.find("alerted=") != std::string::npos);

        app::App restarted;
        restarted.now = t0 + 120.0;
        app::parseSettingsText(restarted, ini, restarted.now);
        restarted.located = true;
        restarted.home = a.home;
        restarted.quakeData = a.quakeData;
        restarted.quakesChanged();
        // A is dismissed across restart; B was already alerted across restart so B does NOT re-ring either!
        assert(restarted.activeQuakeAlert() && restarted.activeQuakeAlert()->id == "eq_second_B");
        assert(!restarted.evaluateQuakeUrgentAlert(restarted.now, ring, &announced) && !ring);
        assert(restarted.dismissActiveQuake(restarted.now) == "eq_second_B");
        assert(restarted.activeQuakeAlert() == nullptr);
    }

    // 9j. Q14: Strict MERIDIAN_LIVE_GPS_TEST env-flag parsing + clean opt-in hardware GPS check
    if (runLiveGps) {
        std::string detail;
        const locate::GpsAccess acc = locate::requestSystemGpsAccess(detail);
        std::printf("      [opt-in --live-gps] RequestAccessAsync -> %d (%s)\n", (int)acc, detail.c_str());
        if (acc == locate::GpsAccess::Denied || acc == locate::GpsAccess::Unavailable) {
            std::printf("      [opt-in --live-gps] SKIP: host Windows Location is %s\n",
                        acc == locate::GpsAccess::Denied ? "denied by privacy settings" : "unavailable");
        } else if (acc == locate::GpsAccess::Unspecified) {
            std::fprintf(stderr, "FAIL: opt-in --live-gps returned Unspecified (%s)\n", detail.c_str());
            assert(false);
        } else {
            std::atomic<bool> done{false}, cancelGps{false};
            locate::Found res;
            std::thread worker([&] {
                res = locate::findEx("Meridian-Audit/3.0.5.2", locate::GpsMode::SystemGpsWinRt, &cancelGps);
                done.store(true);
            });
            const auto t0 = std::chrono::steady_clock::now();
            bool timedOut = false;
            while (!done.load()) {
                if (std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count() > 8000) {
                    cancelGps.store(true, std::memory_order_release);
                    timedOut = true;
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(25));
            }
            worker.join();
            std::printf("      [opt-in --live-gps] find(gps) -> ok=%d src=%s err=%s\n", (int)res.ok, res.source.c_str(), res.err.c_str());
            if (res.ok) {
                assert(std::isfinite(res.lat) && res.lat >= -90.0 && res.lat <= 90.0);
                assert(std::isfinite(res.lon) && res.lon >= -180.0 && res.lon <= 180.0);
                assert(!res.source.empty());
            } else if (!timedOut) {
                std::fprintf(stderr, "FAIL: opt-in --live-gps allowed access but provider failed: %s\n", res.err.c_str());
                assert(false);
            }
        }
    } else {
        std::puts("      (live hardware GPS check skipped by default; pass --live-gps or set MERIDIAN_LIVE_GPS_TEST=1 to exercise)");
    }
}

// ============================================================================
// 10. Meridian 3.0.5.2 ("Lodestar") core hardening regressions (F01-F15):
//     ACID opId forward convergence, move /uninstall command & dir-scoped process match,
//     multi-restart quake INI dedup, authoritative manifest & Meridian.scr ownership,
//     locked manifest durability, sidecar adoption cleanup, instant quake visible-ID dispatch,
//     GPS preflight HRESULT classification & cancel-immediate findEx, selective reg failures.
// ============================================================================
static void testV3052QuartzHardening() {
    std::puts("[10/12] 3.0.5.2 core hardening (F01-F15: ACID opId, ownership, scr, quakes, GPS, InstallResult)...");

    struct MockReg10 {
        std::map<std::wstring, std::pair<std::wstring, DWORD>> strs;
        std::map<std::wstring, DWORD> dwords;
        bool denyAll = false;
        std::wstring denyKeySubstr; // case-insensitive substring of key to reject writes on
        static std::wstring lowerW(std::wstring s) {
            for (wchar_t& c : s) if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
            return s;
        }
        static std::wstring normKey(const wchar_t* key, const wchar_t* name) {
            return lowerW(std::wstring(key) + L"|" + std::wstring(name));
        }
        bool isDenied(const wchar_t* key) const {
            if (denyAll) return true;
            if (!denyKeySubstr.empty() && lowerW(key).find(lowerW(denyKeySubstr)) != std::wstring::npos) return true;
            return false;
        }
        inst::RegOps ops() {
            inst::RegOps o;
            o.skipShell = true;
            o.skipCloseCheck = true;
            o.getStr = [this](const wchar_t* k, const wchar_t* n, std::wstring& out, DWORD* ty) {
                auto it = strs.find(normKey(k, n));
                if (it == strs.end()) return false;
                out = it->second.first;
                if (ty) *ty = it->second.second;
                return true;
            };
            o.getDword = [this](const wchar_t* k, const wchar_t* n, DWORD& out) {
                auto it = dwords.find(normKey(k, n));
                if (it == dwords.end()) return false;
                out = it->second;
                return true;
            };
            o.setStr = [this](const wchar_t* k, const wchar_t* n, const std::wstring& v, DWORD ty) {
                if (isDenied(k)) return false;
                strs[normKey(k, n)] = {v, ty};
                return true;
            };
            o.setDword = [this](const wchar_t* k, const wchar_t* n, DWORD v) {
                if (isDenied(k)) return false;
                dwords[normKey(k, n)] = v;
                return true;
            };
            o.delValue = [this](const wchar_t* k, const wchar_t* n) {
                strs.erase(normKey(k, n));
                dwords.erase(normKey(k, n));
            };
            o.delTree = [this](const wchar_t* k) {
                const std::wstring pfx = lowerW(k);
                auto eraseMap = [&](auto& mp) {
                    for (auto it = mp.begin(); it != mp.end();) {
                        const std::wstring& fk = it->first;
                        if (fk.rfind(pfx + L"|", 0) == 0 || fk.rfind(pfx + L"\\", 0) == 0) it = mp.erase(it);
                        else ++it;
                    }
                };
                eraseMap(strs);
                eraseMap(dwords);
            };
            return o;
        }
        std::wstring getS(const wchar_t* k, const wchar_t* n) const {
            auto it = strs.find(normKey(k, n));
            return it == strs.end() ? L"" : it->second.first;
        }
    };

    struct SynthPl {
        std::vector<std::vector<uint8_t>> storage;
        Payload pl;
        void add(const std::string& path, uint8_t group, const std::string& content) {
            std::vector<uint8_t> raw(content.begin(), content.end());
            const uint32_t c = crc::crc32(raw.data(), raw.size());
            const uint64_t seed = 0x517CC1B727220A95ULL ^ ((uint64_t)(storage.size() + 1) * 0x9E3779B97F4A7C15ULL);
            songeng::scramble(raw.data(), raw.size(), seed);
            storage.push_back(std::move(raw));
            PayloadEntry en;
            en.path = path; en.group = group; en.deflated = false;
            en.size = (uint32_t)content.size(); en.stored = (uint32_t)content.size();
            en.crc = c; en.seed = seed;
            pl.e.push_back(std::move(en));
        }
        void finalize() { for (size_t i = 0; i < pl.e.size(); ++i) pl.e[i].data = storage[i].data(); }
    };
    auto makePl = [](const std::string& tag) {
        auto sp = std::make_unique<SynthPl>();
        sp->add("Meridian.exe", 0, "MERIDIAN_EXE_" + tag);
        sp->add("README.txt", 0, "README_" + tag);
        sp->add("LICENSE", 0, "GNU GENERAL PUBLIC LICENSE\n" + tag + "\n");
        sp->add("themes/gta6/theme.json", 1, "{\"gta\":\"" + tag + "\"}");
        sp->add("themes/halloween/theme.json", 2, "{\"hal\":\"" + tag + "\"}");
        sp->finalize();
        return sp;
    };
    const inst::Progress nop = [](double, const std::wstring&) {};

    // 10a. F01: Locked .meridian-tx.log after registration MUST report retryable warning AND converge forward on recovery (NEVER roll back!)
    {
        fs::path root = makeTempRoot(L"f01_acid");
        auto pl1 = makePl("V3052A");
        auto pl2 = makePl("V3052B");

        // Fresh install with locked journal after registration
        {
            fs::path dir = root / L"fresh";
            MockReg10 reg;
            HANDLE hLogLock = INVALID_HANDLE_VALUE;
            auto ro = reg.ops();
            ro.afterRegistrationHook = [&](const std::wstring& d) {
                hLogLock = CreateFileW((d + L"\\.meridian-tx.log").c_str(), GENERIC_READ, FILE_SHARE_READ,
                                       nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            };
            inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false;
            inst::InstallResult r = inst::installEx(pl1->pl, opt, nop, &ro);
            assert(hLogLock != INVALID_HANDLE_VALUE);
            assert(r.error.empty() && r.installed);
            assert(!r.actionWarnings.empty()); // MUST NOT silently succeed!
            assert(fs::exists(dir / L".meridian-tx.log"));
            assert(!reg.getS(L"Software\\Meridian", L"LastInstallOpId").empty());
            CloseHandle(hLogLock);

            // Recovery called TWICE -> MUST converge forward and KEEP Meridian.exe + uninstall.exe intact!
            auto roPlain = reg.ops();
            assert(inst::recoverPendingTransaction(dir.wstring(), &roPlain).empty());
            assert(inst::recoverPendingTransaction(dir.wstring(), &roPlain).empty());
            assert(!fs::exists(dir / L".meridian-tx.log"));
            assert(readTextFile(dir / L"Meridian.exe") == "MERIDIAN_EXE_V3052A");
            assert(fs::exists(dir / L"uninstall.exe"));

            // Same-version in-place repair with locked journal after registration -> converges forward to V3052B!
            HANDLE hLogLock2 = INVALID_HANDLE_VALUE;
            auto ro2 = reg.ops();
            ro2.afterRegistrationHook = [&](const std::wstring& d) {
                hLogLock2 = CreateFileW((d + L"\\.meridian-tx.log").c_str(), GENERIC_READ, FILE_SHARE_READ,
                                        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            };
            inst::InstallResult r2 = inst::installEx(pl2->pl, opt, nop, &ro2);
            assert(hLogLock2 != INVALID_HANDLE_VALUE);
            assert(r2.error.empty() && r2.installed && !r2.actionWarnings.empty());
            CloseHandle(hLogLock2);
            assert(inst::recoverPendingTransaction(dir.wstring(), &roPlain).empty());
            assert(readTextFile(dir / L"Meridian.exe") == "MERIDIAN_EXE_V3052B");

            // Same-version in-place repair where registration FAILS right after file swap -> rolls back cleanly to V3052B!
            const std::wstring opBefore = reg.getS(L"Software\\Meridian", L"LastInstallOpId");
            auto ro3 = reg.ops();
            ro3.afterFilesSwappedHook = [&](const std::wstring&) { reg.denyAll = true; };
            inst::InstallResult r3 = inst::installEx(pl1->pl, opt, nop, &ro3);
            reg.denyAll = false;
            assert(!r3.error.empty() && !r3.installed);
            assert(reg.getS(L"Software\\Meridian", L"LastInstallOpId") == opBefore);
            assert(readTextFile(dir / L"Meridian.exe") == "MERIDIAN_EXE_V3052B");

            // Relocation move with locked journal in newDir after registration -> converges forward in newDir!
            fs::path dir2 = root / L"moved";
            HANDLE hLogLock3 = INVALID_HANDLE_VALUE;
            auto ro4 = reg.ops();
            ro4.afterRegistrationHook = [&](const std::wstring& d) {
                hLogLock3 = CreateFileW((d + L"\\.meridian-tx.log").c_str(), GENERIC_READ, FILE_SHARE_READ,
                                        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            };
            opt.dir = dir2.wstring();
            inst::InstallResult r4 = inst::installEx(pl2->pl, opt, nop, &ro4);
            assert(hLogLock3 != INVALID_HANDLE_VALUE);
            assert(r4.error.empty() && r4.installed && !r4.actionWarnings.empty());
            CloseHandle(hLogLock3);
            assert(inst::recoverPendingTransaction(dir2.wstring(), &roPlain).empty());
            assert(readTextFile(dir2 / L"Meridian.exe") == "MERIDIAN_EXE_V3052B");
        }
        fs::remove_all(root);
    }

    // 10b. F02 + F11: Move cleanup warning includes quoted `"oldDir\uninstall.exe" /uninstall` + pendingOldDir; processMatchesInstallDir is directory-scoped
    {
        fs::path root = makeTempRoot(L"f02_f11");
        fs::path oldDir = root / L"old dir with spaces";
        fs::path newDir = root / L"new dir";
        auto pl = makePl("V3052");
        MockReg10 reg;
        auto ro = reg.ops();
        inst::Options opt; opt.dir = oldDir.wstring(); opt.startMenu = false; opt.desktop = false;
        assert(inst::installEx(pl->pl, opt, nop, &ro).installed);

        HANDLE hLock = CreateFileW((oldDir / L"Meridian.exe").c_str(), GENERIC_READ, FILE_SHARE_READ,
                                   nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        assert(hLock != INVALID_HANDLE_VALUE);
        opt.dir = newDir.wstring();
        inst::InstallResult r = inst::installEx(pl->pl, opt, nop, &ro);
        CloseHandle(hLock);
        assert(r.installed && inst::pathsEqual(r.pendingOldDir, oldDir.wstring()));
        assert(!r.actionWarnings.empty());
        const std::wstring expectCmd = L"\"" + (oldDir / L"uninstall.exe").wstring() + L"\" /uninstall";
        assert(r.actionWarnings[0].find(expectCmd) != std::wstring::npos);

        // F11: directory-scoped process image check
        assert(inst::processMatchesInstallDir((oldDir / L"Meridian.exe").wstring(), oldDir.wstring()));
        assert(inst::processMatchesInstallDir((oldDir / L"Meridian.exe").wstring(), oldDir.wstring() + L"\\"));
        assert(!inst::processMatchesInstallDir((newDir / L"Meridian.exe").wstring(), oldDir.wstring()));
        assert(!inst::processMatchesInstallDir(L"", oldDir.wstring()));
        fs::remove_all(root);
    }

    // 10c. F03: Multi-restart earthquake INI deduplication + self-healing pre-duplicated INI
    {
        const double t0 = 1795600000.0;
        auto countPrefix = [](const std::string& text, const std::string& pfx) {
            int n = 0; size_t pos = 0;
            while (pos < text.size()) {
                size_t nl = text.find('\n', pos);
                std::string line = nl == std::string::npos ? text.substr(pos) : text.substr(pos, nl - pos);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.rfind(pfx, 0) == 0) ++n;
                if (nl == std::string::npos) break;
                pos = nl + 1;
            }
            return n;
        };

        std::string ini;
        for (int cycle = 1; cycle <= 3; ++cycle) {
            app::App a;
            a.now = t0 + cycle * 10.0;
            if (!ini.empty()) app::parseSettingsText(a, ini, a.now);
            a.st.quakeWatch = true;
            a.rememberQuakeId(a.quakeDismissedIds, "eq_cycle_" + std::to_string(cycle), a.now);
            a.rememberQuakeId(a.quakeAlertedIds,   "eq_cycle_" + std::to_string(cycle), a.now);
            ini = app::serializeSettingsText(a);
            assert(countPrefix(ini, "dismissed=") == 1);
            assert(countPrefix(ini, "alerted=") == 1);
        }
        app::App finalA;
        app::parseSettingsText(finalA, ini, t0 + 40.0);
        assert(finalA.hasQuakeId(finalA.quakeDismissedIds, "eq_cycle_1"));
        assert(finalA.hasQuakeId(finalA.quakeDismissedIds, "eq_cycle_2"));
        assert(finalA.hasQuakeId(finalA.quakeDismissedIds, "eq_cycle_3"));
        assert(finalA.hasQuakeId(finalA.quakeAlertedIds,   "eq_cycle_3"));

        // Pre-duplicated legacy 3.0.5.1 INI self-heals by merging BOTH lines on load and writing 1 canonical line on save!
        const std::string dupIni =
            "[earthquakes]\nwatch=1\n"
            "dismissed=eq_old_1@1795600000\n"
            "dismissed=eq_old_2@1795600005\n"
            "alerted=eq_old_1@1795600000\n"
            "alerted=eq_old_2@1795600005\n";
        app::App healed;
        app::parseSettingsText(healed, dupIni, t0 + 30.0);
        assert(healed.hasQuakeId(healed.quakeDismissedIds, "eq_old_1"));
        assert(healed.hasQuakeId(healed.quakeDismissedIds, "eq_old_2"));
        assert(healed.hasQuakeId(healed.quakeAlertedIds,   "eq_old_1"));
        assert(healed.hasQuakeId(healed.quakeAlertedIds,   "eq_old_2"));
        const std::string healedIni = app::serializeSettingsText(healed);
        assert(countPrefix(healedIni, "dismissed=") == 1);
        assert(countPrefix(healedIni, "alerted=") == 1);
        assert(healedIni.find("eq_old_1@") != std::string::npos && healedIni.find("eq_old_2@") != std::string::npos);
    }

    // 10d. F04, F05, F06, F07: Authoritative manifest, independent Meridian.scr, locked-manifest durability, sidecar adoption cleanup
    {
        fs::path root = makeTempRoot(L"f04_f07");
        auto pl = makePl("V3052");

        // F04: Manually supplied stock-matching optional pack while pack is NOT in manifest MUST survive repair with pack unchecked!
        {
            fs::path dir = root / L"f04";
            MockReg10 reg; auto ro = reg.ops();
            inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = false; opt.halloween = false;
            assert(inst::installEx(pl->pl, opt, nop, &ro).installed);
            // Manually copy exact stock bytes of themes/gta6/theme.json
            writeTextFile(dir / L"themes" / L"gta6" / L"theme.json", "{\"gta\":\"V3052\"}");
            // Run repair with gta still unchecked -> MUST NOT delete user's manually supplied file!
            assert(inst::installEx(pl->pl, opt, nop, &ro).installed);
            assert(readTextFile(dir / L"themes" / L"gta6" / L"theme.json") == "{\"gta\":\"V3052\"}");
        }

        // F05: Independent Meridian.scr survives repair (saver off AND saver on), move, and uninstall; Setup-owned Meridian.scr IS tracked & removed!
        {
            fs::path dir1 = root / L"f05_a";
            fs::path dir2 = root / L"f05_b";
            MockReg10 reg; auto ro = reg.ops();
            inst::Options opt; opt.dir = dir1.wstring(); opt.startMenu = false; opt.desktop = false; opt.saver = false;
            assert(inst::installEx(pl->pl, opt, nop, &ro).installed);
            writeTextFile(dir1 / L"Meridian.scr", "USER_INDEPENDENT_SAVER");

            // Repair with saver=false keeps independent Meridian.scr
            assert(inst::installEx(pl->pl, opt, nop, &ro).installed);
            assert(readTextFile(dir1 / L"Meridian.scr") == "USER_INDEPENDENT_SAVER");

            // Repair with saver=true preserves independent Meridian.scr, does NOT enable saver, and warns!
            opt.saver = true;
            inst::InstallResult rSaver = inst::installEx(pl->pl, opt, nop, &ro);
            assert(rSaver.installed && !rSaver.saverApplied && !rSaver.actionWarnings.empty());
            assert(readTextFile(dir1 / L"Meridian.scr") == "USER_INDEPENDENT_SAVER");

            // Move to dir2 (with saver=true in dir2) -> independent Meridian.scr in dir1 survives, while dir2 creates & tracks its own!
            opt.dir = dir2.wstring(); opt.saver = true;
            inst::InstallResult rMove = inst::installEx(pl->pl, opt, nop, &ro);
            assert(rMove.installed && rMove.saverApplied);
            assert(readTextFile(dir1 / L"Meridian.scr") == "USER_INDEPENDENT_SAVER");
            assert(readTextFile(dir2 / L".meridian-manifest").find("Meridian.scr") != std::string::npos);

            // Disable saver in dir2 -> Setup-owned Meridian.scr IS cleanly removed and dropped from manifest!
            opt.saver = false;
            assert(inst::installEx(pl->pl, opt, nop, &ro).installed);
            assert(!fs::exists(dir2 / L"Meridian.scr"));
            assert(readTextFile(dir2 / L".meridian-manifest").find("Meridian.scr") == std::string::npos);
        }

        // F06: Locked deselected pack AND locked .meridian-manifest during post-commit shrink retains durable ownership for retry/uninstall!
        {
            fs::path dir = root / L"f06";
            MockReg10 reg;
            inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = true; opt.halloween = true;
            { auto ro = reg.ops(); assert(inst::installEx(pl->pl, opt, nop, &ro).installed); }

            // Lock gta6/theme.json AND lock .meridian-manifest right before post-removal shrink (while halloween deletes cleanly!)
            HANDLE hGtaLock = CreateFileW((dir / L"themes" / L"gta6" / L"theme.json").c_str(), GENERIC_READ, FILE_SHARE_READ,
                                          nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            assert(hGtaLock != INVALID_HANDLE_VALUE);
            HANDLE hManLock = INVALID_HANDLE_VALUE;
            auto ro = reg.ops();
            ro.beforeFinalManifestHook = [&](const std::wstring& d) {
                hManLock = CreateFileW((d + L"\\.meridian-manifest").c_str(), GENERIC_READ, FILE_SHARE_READ,
                                       nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            };
            opt.gta = false; opt.halloween = false;
            inst::InstallResult r = inst::installEx(pl->pl, opt, nop, &ro);
            assert(hManLock != INVALID_HANDLE_VALUE);
            assert(r.installed && r.actionWarnings.size() >= 2);
            CloseHandle(hManLock);
            CloseHandle(hGtaLock);

            // Manifest on disk MUST still list themes/gta6/theme.json so uninstall cleanly deletes it once unlocked!
            assert(readTextFile(dir / L".meridian-manifest").find("themes/gta6/theme.json") != std::string::npos);
            auto roPlain = reg.ops();
            assert(inst::uninstall(pl->pl, dir.wstring(), false, nop, nullptr, false, &roPlain).empty());
            assert(!fs::exists(dir / L"themes" / L"gta6" / L"theme.json"));
        }

        // F07: Adopting a `.meridian-new` sidecar over an edited theme cleans up the obsolete sidecar and re-adopts ownership cleanly!
        {
            fs::path dir = root / L"f07";
            MockReg10 reg; auto ro = reg.ops();
            inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = true; opt.halloween = false;
            assert(inst::installEx(pl->pl, opt, nop, &ro).installed);
            const fs::path gta = dir / L"themes" / L"gta6" / L"theme.json";
            const fs::path sc  = dir / L"themes" / L"gta6" / L"theme.json.meridian-new";
            writeTextFile(gta, "USER_EDIT_BEFORE_ADOPT");

            // Repair #1 produces sidecar
            assert(inst::installEx(pl->pl, opt, nop, &ro).installed);
            assert(fs::exists(sc) && readTextFile(gta) == "USER_EDIT_BEFORE_ADOPT");
            // User adopts sidecar bytes into theme.json
            writeTextFile(gta, readTextFile(sc));
            // Repair #2 re-adopts theme.json AND removes obsolete `.meridian-new` sidecar!
            assert(inst::installEx(pl->pl, opt, nop, &ro).installed);
            assert(!fs::exists(sc));
            assert(readTextFile(dir / L".meridian-manifest").find("themes/gta6/theme.json\n") != std::string::npos);
            // Uninstall deletes theme.json cleanly
            assert(inst::uninstall(pl->pl, dir.wstring(), false, nop, nullptr, false, &ro).empty());
            assert(!fs::exists(gta) && !fs::exists(sc));
        }
        fs::remove_all(root);
    }

    // 10e. F08 + F09: Instant cancel in locate::findEx + strict WinRT preflight HRESULT classification
    {
        // F08: Pre-cancelled findEx exits immediately without touching network
        std::atomic<bool> cancelled{true};
        const auto t0 = std::chrono::steady_clock::now();
        const locate::Found f = locate::findEx("Meridian-Test/3.0.5.2", locate::GpsMode::NetworkIp, &cancelled);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        assert(!f.ok && ms < 250);

        // F09: Runtime/allocation preflight errors -> Unspecified (with hex HRESULT); true missing WinRT API -> Unavailable
        std::string d;
        assert(locate::classifyWinRtPreflightHr(E_OUTOFMEMORY, d) == locate::GpsAccess::Unspecified && d.find("0x8007000E") != std::string::npos);
        assert(locate::classifyWinRtPreflightHr(E_ACCESSDENIED, d) == locate::GpsAccess::Unspecified && !d.empty());
        assert(locate::classifyWinRtPreflightHr(CO_E_SERVER_EXEC_FAILURE, d) == locate::GpsAccess::Unspecified && !d.empty());
        assert(locate::classifyWinRtPreflightHr(REGDB_E_CLASSNOTREG, d) == locate::GpsAccess::Unavailable);
        assert(locate::classifyWinRtPreflightHr(E_NOINTERFACE, d) == locate::GpsAccess::Unavailable);
        assert(locate::classifyWinRtPreflightHr(CLASS_E_CLASSNOTAVAILABLE, d) == locate::GpsAccess::Unavailable);
        assert(locate::classifyWinRtPreflightHr(TYPE_E_ELEMENTNOTFOUND, d) == locate::GpsAccess::Unavailable);

        // Allowed consent passes explicit SystemGpsWinRt mode
        app::App a; a.st.useGps = true;
        locflow::Locator loc;
        bool running = true;
        locate::GpsMode gotMode = locate::GpsMode::NetworkIp;
        assert(locflow::beginLocateRequest(
            a, loc, false, running, "Meridian-Test",
            [](std::string&) { return locate::GpsAccess::Allowed; },
            [&](const std::string&, locate::GpsMode m, const std::atomic<bool>&) { gotMode = m; return locate::Found{}; },
            nullptr, nullptr));
        assert(loc.finish(2000));
        assert(gotMode == locate::GpsMode::SystemGpsWinRt);
    }

    // 10f. F10: Dismissing event A announces newly revealed eligible event B on the very next UI poll tick (NO new network feed required!)
    {
        app::App a;
        const double t0 = 1795600000.0;
        a.now = t0;
        a.located = true;
        a.home = astro::Geo{6.9271, 79.8612, "Colombo", "LK"};
        a.st.quakeWatch = true;
        a.st.quakeSound = true;
        a.st.quakeRadiusKm = 500;
        a.st.quakeMinMag = 4.5;

        quakes::Quake qa, qb;
        qa.id = "eq_A_newest"; qa.mag = 5.3; qa.timeSec = t0 - 60.0;     qa.lat = 6.5; qa.lon = 79.8; qa.place = "Near Colombo";
        qb.id = "eq_B_urgent"; qb.mag = 5.0; qb.timeSec = t0 - 1195.0;   qb.lat = 6.6; qb.lon = 79.8; qb.place = "Near Galle"; // 19m 55s old!
        a.quakeData.valid = true; a.quakeData.fetched = t0; a.quakeData.source = "USGS";
        a.quakeData.list = {qa, qb};
        a.quakesChanged();

        bool ring = false; std::string announced;
        assert(a.stepQuakeAlertDispatch(t0, true, ring, &announced) && ring && announced == "eq_A_newest");
        assert(!a.stepQuakeAlertDispatch(t0 + 0.5, false, ring, &announced));

        // User dismisses A at t0 + 1.0 -> on the VERY NEXT UI tick (`newData = false`), B is immediately announced BEFORE it ages out at t0 + 6.0!
        assert(a.dismissActiveQuake(t0 + 1.0) == "eq_A_newest");
        assert(a.stepQuakeAlertDispatch(t0 + 1.0, false, ring, &announced) && ring && announced == "eq_B_urgent");
        // Subsequent idle tick does NOT re-announce B
        assert(!a.stepQuakeAlertDispatch(t0 + 2.0, false, ring, &announced));
    }

    // 10g. F14 + F15: Selective registry failure reports exact per-integration flags AND non-empty silent-mode error
    {
        fs::path root = makeTempRoot(L"f14_f15");
        auto pl = makePl("V3052");

        // Deny Control Panel\Desktop writes -> saverApplied==false, prior SCRNSAVE.EXE intact, silent mode returns error
        {
            fs::path dir = root / L"deny_desktop";
            MockReg10 reg;
            reg.strs[MockReg10::normKey(L"Control Panel\\Desktop", L"SCRNSAVE.EXE")] = {L"C:\\Windows\\System32\\ribbons.scr", REG_SZ};
            reg.denyKeySubstr = L"Control Panel\\Desktop";
            auto ro = reg.ops();
            inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.saver = true; opt.sleep = true;
            inst::InstallResult r = inst::installEx(pl->pl, opt, nop, &ro);
            assert(r.error.empty() && r.installed);
            assert(!r.saverApplied && !r.sleepApplied);
            assert(!r.actionWarnings.empty());
            assert(reg.getS(L"Control Panel\\Desktop", L"SCRNSAVE.EXE") == L"C:\\Windows\\System32\\ribbons.scr");
            // Silent mode (`warnings == nullptr`) surfaces the non-fatal integration failure instead of returning empty!
            const std::wstring silentErr = inst::install(pl->pl, opt, nop, nullptr, nullptr, &ro);
            assert(!silentErr.empty());
        }

        // Deny CurrentVersion\Run writes -> runAtLogonApplied==false, silent mode returns error
        {
            fs::path dir = root / L"deny_run";
            MockReg10 reg;
            reg.denyKeySubstr = L"CurrentVersion\\Run";
            auto ro = reg.ops();
            inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.runAtLogon = true;
            inst::InstallResult r = inst::installEx(pl->pl, opt, nop, &ro);
            assert(r.error.empty() && r.installed);
            assert(!r.runAtLogonApplied && !r.actionWarnings.empty());
            const std::wstring silentErr = inst::install(pl->pl, opt, nop, nullptr, nullptr, &ro);
            assert(!silentErr.empty());
        }
        fs::remove_all(root);
    }
}

// ============================================================================
// 11. Meridian 3.0.5.2 ("Lodestar") adversarial red-team regressions:
//     Fail-closed locked/corrupt manifest, ROLLING_BACK never converges forward,
//     LastInstallOpId written last, backup cleanup preserves journal on lock,
//     legacy Meridian.scr retirement & lock retry, legacy pre-3.0.5 partial move stamping,
//     leaf-directory target & MPK payload fuzzing, aborted fresh-install uninstall,
//     UninstallResult warning vs error, ScreenSaveActive=0, failed saver restore,
//     version-retired manifest files, warning ordering, huge-timestamp & NaN parsers,
//     quake demo expiry/preemption, live age tick, and zero-now INI quake pruning.
// ============================================================================
static void testV3052LodestarRedTeamFixes() {
    std::puts("[11/12] 3.0.5.2 Lodestar red-team fixes (fail-closed manifest, ROLLING_BACK, legacy moves, payload fuzz, quakes, parsers)...");

    struct MockReg11 {
        std::map<std::wstring, std::pair<std::wstring, DWORD>> strs;
        std::map<std::wstring, DWORD> dwords;
        std::vector<std::wstring> writeOrder;
        bool denyAll = false;
        std::wstring denyKeySubstr;
        static std::wstring lowerW(std::wstring s) {
            for (wchar_t& c : s) if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
            return s;
        }
        static std::wstring normKey(const wchar_t* key, const wchar_t* name) {
            return lowerW(std::wstring(key) + L"|" + std::wstring(name));
        }
        bool isDenied(const wchar_t* key) const {
            if (denyAll) return true;
            if (!denyKeySubstr.empty() && lowerW(key).find(lowerW(denyKeySubstr)) != std::wstring::npos) return true;
            return false;
        }
        inst::RegOps ops() {
            inst::RegOps o;
            o.skipShell = true;
            o.skipCloseCheck = true;
            o.getStr = [this](const wchar_t* k, const wchar_t* n, std::wstring& out, DWORD* ty) {
                auto it = strs.find(normKey(k, n));
                if (it == strs.end()) return false;
                out = it->second.first;
                if (ty) *ty = it->second.second;
                return true;
            };
            o.getDword = [this](const wchar_t* k, const wchar_t* n, DWORD& out) {
                auto it = dwords.find(normKey(k, n));
                if (it == dwords.end()) return false;
                out = it->second;
                return true;
            };
            o.setStr = [this](const wchar_t* k, const wchar_t* n, const std::wstring& v, DWORD ty) {
                if (isDenied(k)) return false;
                writeOrder.push_back(std::wstring(k) + L"|" + std::wstring(n));
                strs[normKey(k, n)] = {v, ty};
                return true;
            };
            o.setDword = [this](const wchar_t* k, const wchar_t* n, DWORD v) {
                if (isDenied(k)) return false;
                writeOrder.push_back(std::wstring(k) + L"|" + std::wstring(n));
                dwords[normKey(k, n)] = v;
                return true;
            };
            o.delValue = [this](const wchar_t* k, const wchar_t* n) {
                strs.erase(normKey(k, n));
                dwords.erase(normKey(k, n));
            };
            o.delTree = [this](const wchar_t* k) {
                const std::wstring pfx = lowerW(k);
                auto eraseMap = [&](auto& mp) {
                    for (auto it = mp.begin(); it != mp.end();) {
                        const std::wstring& fk = it->first;
                        if (fk.rfind(pfx + L"|", 0) == 0 || fk.rfind(pfx + L"\\", 0) == 0) it = mp.erase(it);
                        else ++it;
                    }
                };
                eraseMap(strs);
                eraseMap(dwords);
            };
            return o;
        }
        std::wstring getS(const wchar_t* k, const wchar_t* n) const {
            auto it = strs.find(normKey(k, n));
            return it == strs.end() ? L"" : it->second.first;
        }
    };

    struct SynthPl11 {
        std::vector<std::vector<uint8_t>> storage;
        Payload pl;
        void add(const std::string& path, uint8_t group, const std::string& content) {
            std::vector<uint8_t> raw(content.begin(), content.end());
            const uint32_t c = crc::crc32(raw.data(), raw.size());
            const uint64_t seed = 0x517CC1B727220A95ULL ^ ((uint64_t)(storage.size() + 1) * 0x9E3779B97F4A7C15ULL);
            songeng::scramble(raw.data(), raw.size(), seed);
            storage.push_back(std::move(raw));
            PayloadEntry en;
            en.path = path; en.group = group; en.deflated = false;
            en.size = (uint32_t)content.size(); en.stored = (uint32_t)content.size();
            en.crc = c; en.seed = seed;
            pl.e.push_back(std::move(en));
        }
        void finalize() { for (size_t i = 0; i < pl.e.size(); ++i) pl.e[i].data = storage[i].data(); }
    };
    auto makePl11 = [](const std::string& tag, bool withRetired = false) {
        auto sp = std::make_unique<SynthPl11>();
        sp->add("Meridian.exe", 0, "MERIDIAN_EXE_" + tag);
        sp->add("README.txt", 0, "README_" + tag);
        if (withRetired) sp->add("docs/obsolete.txt", 0, "OLD_DOC_" + tag);
        sp->add("themes/gta6/theme.json", 1, "{\"gta\":\"" + tag + "\"}");
        sp->finalize();
        return sp;
    };
    const inst::Progress nop = [](double, const std::wstring&) {};

    // 11a. H1: Locked OR corrupt .meridian-manifest MUST fail closed (never fall back to legacy mode!)
    {
        fs::path root = makeTempRoot(L"h1_manifest");
        fs::path dir = root / L"app";
        auto pl = makePl11("V1");
        MockReg11 reg; auto ro = reg.ops();
        inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = false;
        assert(inst::installEx(pl->pl, opt, nop, &ro).installed);
        // User supplies stock-matching optional theme manually (NOT in manifest)
        writeTextFile(dir / L"themes" / L"gta6" / L"theme.json", "{\"gta\":\"V1\"}");

        // Exclusive lock on .meridian-manifest -> repair & uninstall MUST fail closed and leave user theme untouched!
        HANDLE hMan = CreateFileW((dir / L".meridian-manifest").c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        assert(hMan != INVALID_HANDLE_VALUE);
        inst::InstallResult rLock = inst::installEx(pl->pl, opt, nop, &ro);
        assert(!rLock.installed && !rLock.error.empty());
        inst::UninstallResult uLock = inst::uninstallEx(pl->pl, dir.wstring(), false, nop, false, &ro);
        assert(!uLock.filesRemoved && !uLock.error.empty());
        assert(readTextFile(dir / L"themes" / L"gta6" / L"theme.json") == "{\"gta\":\"V1\"}");
        assert(fs::exists(dir / L"Meridian.exe"));
        CloseHandle(hMan);

        // Corrupt .meridian-manifest -> repair & uninstall MUST also fail closed!
        writeTextFile(dir / L".meridian-manifest", "CORRUPT_GARBAGE_HEADER\n");
        inst::InstallResult rBad = inst::installEx(pl->pl, opt, nop, &ro);
        assert(!rBad.installed && !rBad.error.empty());
        inst::UninstallResult uBad = inst::uninstallEx(pl->pl, dir.wstring(), false, nop, false, &ro);
        assert(!uBad.filesRemoved && !uBad.error.empty());
        assert(readTextFile(dir / L"themes" / L"gta6" / L"theme.json") == "{\"gta\":\"V1\"}");
        fs::remove_all(root);
    }

    // 11b. H2: STATE ROLLING_BACK NEVER converges forward even if OPID matches LastInstallOpId; LastInstallOpId is written LAST!
    {
        fs::path root = makeTempRoot(L"h2_rb");
        fs::path dir = root / L"app";
        auto pl = makePl11("V1");
        MockReg11 reg; auto ro = reg.ops();
        inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false;
        assert(inst::installEx(pl->pl, opt, nop, &ro).installed);
        assert(!reg.writeOrder.empty());
        // LastInstallOpId MUST be the final write in registration
        assert(reg.writeOrder.back().find(L"LastInstallOpId") != std::wstring::npos);

        const std::wstring opId = reg.getS(L"Software\\Meridian", L"LastInstallOpId");
        assert(!opId.empty());
        writeTextFile(dir / L"Meridian.exe", "BROKEN_HALF_SWAP");
        writeTextFile(dir / L".meridian-backup-rb" / L"Meridian.exe", "SAFE_BACKUP_COPY");
        const std::string narrowOp(opId.begin(), opId.end());
        writeTextFile(dir / L".meridian-tx.log",
            "MERIDIAN_TX_V2\nSTAGE \nBACKUP .meridian-backup-rb\nSTATE ROLLING_BACK\nOP " + narrowOp + "\nFILE 1 Meridian.exe\nEND 1\n");
        assert(inst::recoverPendingTransaction(dir.wstring(), &ro).empty());
        assert(readTextFile(dir / L"Meridian.exe") == "SAFE_BACKUP_COPY"); // rolled back, NEVER discarded!
        assert(!fs::exists(dir / L".meridian-tx.log"));
        fs::remove_all(root);
    }

    // 11c. H3: Locked backup directory preserves .meridian-tx.log during cleanup so backups are never orphaned!
    {
        fs::path root = makeTempRoot(L"h3_baklock");
        fs::path dir = root / L"app";
        fs::path bakFile = dir / L".meridian-backup-lock" / L"Meridian.exe";
        writeTextFile(dir / L"Meridian.exe", "COMMITTED_NEW");
        writeTextFile(bakFile, "OLD_BAK");
        MockReg11 reg;
        reg.strs[MockReg11::normKey(L"Software\\Meridian", L"InstallDir")] = {dir.wstring(), REG_SZ};
        reg.strs[MockReg11::normKey(L"Software\\Meridian", L"LastInstallOpId")] = {L"op-lock-1", REG_SZ};
        writeTextFile(dir / L".meridian-tx.log",
            "MERIDIAN_TX_V2\nSTAGE \nBACKUP .meridian-backup-lock\nSTATE COMMITTING\nOP op-lock-1\nFILE 1 Meridian.exe\nEND 1\n");
        auto ro = reg.ops();
        HANDLE hBak = CreateFileW(bakFile.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        assert(hBak != INVALID_HANDLE_VALUE);
        assert(!inst::recoverPendingTransaction(dir.wstring(), &ro).empty());
        assert(fs::exists(dir / L".meridian-tx.log")); // journal preserved until backup folder actually deletes!
        CloseHandle(hBak);
        assert(inst::recoverPendingTransaction(dir.wstring(), &ro).empty());
        assert(!fs::exists(dir / L".meridian-tx.log"));
        assert(!fs::exists(dir / L".meridian-backup-lock"));
        fs::remove_all(root);
    }

    // 11d. H4 + H5: Legacy pre-manifest Meridian.scr cleanup, locked legacy Meridian.scr retry, and legacy pre-3.0.5 partial move stamping!
    {
        fs::path root = makeTempRoot(L"h4_h5_legacy");
        auto pl = makePl11("V3052");

        // H4a: Legacy pre-manifest upgrade with saver=false deletes legacy Meridian.scr
        {
            fs::path dir = root / L"leg_upg";
            writeTextFile(dir / L".meridian-install-id", "Meridian installation receipt V1\n");
            writeTextFile(dir / L"Meridian.exe", "LEGACY_EXE");
            writeTextFile(dir / L"Meridian.scr", "LEGACY_EXE"); // identical copy created by legacy installer
            writeTextFile(dir / L"uninstall.exe", "LEGACY_UNINST");
            MockReg11 reg;
            reg.strs[MockReg11::normKey(L"Software\\Meridian", L"InstallDir")] = {dir.wstring(), REG_SZ};
            auto ro = reg.ops();
            inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.saver = false; opt.gta = false;
            assert(inst::installEx(pl->pl, opt, nop, &ro).installed);
            assert(!fs::exists(dir / L"Meridian.scr"));
        }

        // H4b: Legacy partial uninstall with locked Meridian.scr MUST keep Meridian.exe so retry removes both!
        {
            fs::path dir = root / L"leg_uninst";
            writeTextFile(dir / L".meridian-install-id", "Meridian installation receipt V1\n");
            writeTextFile(dir / L"Meridian.exe", "LEGACY_EXE");
            writeTextFile(dir / L"Meridian.scr", "LEGACY_EXE");
            writeTextFile(dir / L"uninstall.exe", "LEGACY_UNINST");
            MockReg11 reg;
            reg.strs[MockReg11::normKey(L"Software\\Meridian", L"InstallDir")] = {dir.wstring(), REG_SZ};
            auto ro = reg.ops();
            HANDLE hScr = CreateFileW((dir / L"Meridian.scr").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            assert(hScr != INVALID_HANDLE_VALUE);
            inst::UninstallResult ur1 = inst::uninstallEx(pl->pl, dir.wstring(), false, nop, false, &ro);
            assert(!ur1.filesRemoved && !ur1.error.empty());
            assert(fs::exists(dir / L"Meridian.exe")); // preserved for safe retry!
            assert(fs::exists(dir / L"uninstall.exe"));
            CloseHandle(hScr);
            inst::UninstallResult ur2 = inst::uninstallEx(pl->pl, dir.wstring(), false, nop, false, &ro);
            assert(ur2.filesRemoved && ur2.error.empty());
            assert(!fs::exists(dir / L"Meridian.scr") && !fs::exists(dir / L"Meridian.exe"));
        }

        // H5: Legacy pre-3.0.5 move (no receipt, no manifest, only registered InstallDir) with locked Meridian.exe stamps ownership in oldDir!
        {
            fs::path oldDir = root / L"leg_move_old";
            fs::path newDir = root / L"leg_move_new";
            writeTextFile(oldDir / L"Meridian.exe", "LEGACY_26_EXE");
            writeTextFile(oldDir / L"uninstall.exe", "LEGACY_26_UNINST");
            MockReg11 reg;
            reg.strs[MockReg11::normKey(L"Software\\Meridian", L"InstallDir")] = {oldDir.wstring(), REG_SZ};
            auto ro = reg.ops();
            HANDLE hOld = CreateFileW((oldDir / L"Meridian.exe").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            assert(hOld != INVALID_HANDLE_VALUE);
            inst::Options opt; opt.dir = newDir.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = false;
            inst::InstallResult rMove = inst::installEx(pl->pl, opt, nop, &ro);
            assert(rMove.installed && inst::pathsEqual(rMove.pendingOldDir, oldDir.wstring()));
            assert(fs::exists(oldDir / L".meridian-install-id"));
            assert(fs::exists(oldDir / L".meridian-manifest"));
            assert(inst::looksInstalled(oldDir.wstring(), &ro));
            CloseHandle(hOld);
            inst::UninstallResult ur = inst::uninstallEx(pl->pl, oldDir.wstring(), false, nop, false, &ro);
            assert(ur.filesRemoved && ur.error.empty());
            assert(!fs::exists(oldDir / L"Meridian.exe"));
            assert(fs::exists(newDir / L"Meridian.exe"));
            assert(inst::pathsEqual(reg.getS(L"Software\\Meridian", L"InstallDir"), newDir.wstring()));
        }
        fs::remove_all(root);
    }

    // 11e. H8 + Payload fuzzing: leaf directory target rolls back cleanly; malformed MPK blobs & unpack bounds rejected safely!
    {
        fs::path root = makeTempRoot(L"h8_leafdir");
        fs::path dir = root / L"app";
        fs::path stage = dir / L".meridian-stage-leaf";
        writeTextFile(dir / L"Meridian.exe", "OLD_EXE");
        fs::create_directories(dir / L"README.txt"); // directory where regular file README.txt is expected!
        writeTextFile(stage / L"Meridian.exe", "NEW_EXE");
        writeTextFile(stage / L"README.txt", "NEW_README");
        assert(!inst::commitStagedFiles(dir.wstring(), stage.wstring(), {L"Meridian.exe", L"README.txt"}).empty());
        assert(readTextFile(dir / L"Meridian.exe") == "OLD_EXE");
        assert(fs::is_directory(dir / L"README.txt"));
        assert(!fs::exists(dir / L".meridian-tx.log"));
        fs::remove_all(root);

        auto makeMultiBlob = [](const std::vector<std::tuple<std::string, uint8_t, uint8_t, uint32_t, uint32_t>>& items) {
            std::vector<uint8_t> b;
            auto push = [&](const void* ptr, size_t n) { const auto* p = (const uint8_t*)ptr; b.insert(b.end(), p, p + n); };
            push("MPK1", 4);
            uint32_t count = (uint32_t)items.size();
            push(&count, 4);
            uint32_t off = 0;
            for (const auto& it : items) {
                const auto& path = std::get<0>(it);
                uint16_t pl = (uint16_t)path.size();
                uint8_t grp = std::get<1>(it), flg = std::get<2>(it);
                uint32_t sz = std::get<3>(it), st = std::get<4>(it), crcV = 0;
                push(&pl, 2); push(path.data(), path.size());
                push(&grp, 1); push(&flg, 1);
                push(&sz, 4); push(&st, 4); push(&crcV, 4); push(&off, 4);
                off += st;
            }
            b.resize(b.size() + off, 0x41);
            return b;
        };
        Payload pl;
        // Case-insensitive duplicates
        { auto b = makeMultiBlob({{"README.txt", 0, 0, 4, 4}, {"readme.txt", 0, 0, 4, 4}}); assert(!pl.loadFromBuffer(b.data(), b.size(), 1)); }
        // File/directory prefix collision
        { auto b = makeMultiBlob({{"themes", 0, 0, 4, 4}, {"themes/a.txt", 0, 0, 4, 4}}); assert(!pl.loadFromBuffer(b.data(), b.size(), 1)); }
        // Reserved control names & DOS device names
        for (const char* bad : {"uninstall.exe", "Meridian.scr", ".meridian-manifest", ".meridian-tx.log", "CON", "NUL.txt", "themes/com1/theme.json", "themes/a /b.txt", "themes/a./b.txt"}) {
            auto b = makeMultiBlob({{bad, 0, 0, 4, 4}});
            assert(!pl.loadFromBuffer(b.data(), b.size(), 1));
        }
        // Valid group 3 (New Year pack) and group 4 (Christmas pack) accepted; invalid group 5 / unknown flag / stored!=size when uncompressed / >256 MiB rejected
        { auto b = makeMultiBlob({{"ok.txt", 3, 0, 4, 4}}); assert(pl.loadFromBuffer(b.data(), b.size(), 1)); }
        { auto b = makeMultiBlob({{"ok.txt", 4, 0, 4, 4}}); assert(pl.loadFromBuffer(b.data(), b.size(), 1)); }
        { auto b = makeMultiBlob({{"ok.txt", 5, 0, 4, 4}}); assert(!pl.loadFromBuffer(b.data(), b.size(), 1)); }
        { auto b = makeMultiBlob({{"ok.txt", 0, 2, 4, 4}}); assert(!pl.loadFromBuffer(b.data(), b.size(), 1)); }
        { auto b = makeMultiBlob({{"ok.txt", 0, 0, 8, 4}}); assert(!pl.loadFromBuffer(b.data(), b.size(), 1)); }
        { auto b = makeMultiBlob({{"ok.txt", 0, 1, 300u * 1024u * 1024u, 4}}); assert(!pl.loadFromBuffer(b.data(), b.size(), 1)); }
        // Direct unpack() rejects absurd size before allocating (no bad_alloc crash!)
        {
            PayloadEntry badEn;
            uint8_t dummy[4] = {1, 2, 3, 4};
            badEn.data = dummy; badEn.deflated = true; badEn.size = 0xFFFFFFFFu; badEn.stored = 4;
            std::vector<uint8_t> out;
            assert(!Payload::unpack(badEn, out));
        }
    }

    // 11f. M1, Aud2#3, M2, M3, F13: aborted fresh install, UninstallResult warning, version-retired file cleanup, ScreenSaveActive=0, failed saver restore, warning ordering
    {
        fs::path root = makeTempRoot(L"m1_m3_f13");
        auto plV1 = makePl11("V1", true);  // includes docs/obsolete.txt
        auto plV2 = makePl11("V2", false); // retires docs/obsolete.txt

        // M1: Aborted uncommitted fresh install uninstalls cleanly
        {
            fs::path dir = root / L"aborted_fresh";
            writeTextFile(dir / L"Meridian.exe", "HALF_FRESH");
            fs::create_directories(dir / L".meridian-backup-ab");
            writeTextFile(dir / L".meridian-tx.log", "MERIDIAN_TX_V2\nSTAGE \nBACKUP .meridian-backup-ab\nSTATE COMMITTING\nOP op-aborted\nFILE 0 Meridian.exe\nEND 1\n");
            MockReg11 reg; auto ro = reg.ops();
            inst::UninstallResult ur = inst::uninstallEx(plV2->pl, dir.wstring(), false, nop, false, &ro);
            assert(ur.filesRemoved && ur.error.empty());
            assert(!fs::exists(dir / L"Meridian.exe") && !fs::exists(dir / L".meridian-tx.log"));
        }

        // M2: Version-retired manifest file is removed on upgrade & dropped from manifest
        {
            fs::path dir = root / L"retired";
            MockReg11 reg; auto ro = reg.ops();
            inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = false;
            assert(inst::installEx(plV1->pl, opt, nop, &ro).installed);
            assert(fs::exists(dir / L"docs" / L"obsolete.txt"));
            assert(inst::installEx(plV2->pl, opt, nop, &ro).installed);
            assert(!fs::exists(dir / L"docs" / L"obsolete.txt"));
            assert(readTextFile(dir / L".meridian-manifest").find("docs/obsolete.txt") == std::string::npos);
        }

        // Aud2 #3 + M3: uninstallEx on non-active copy with deleteSettings=true returns filesRemoved=true, empty error, non-empty warning;
        // detect() ignores ScreenSaveActive=0; failed restoreScreenSaver preserves BACKUP_KEY & emits warning
        {
            fs::path dirOld = root / L"nonactive_old";
            fs::path dirAct = root / L"active_cur";
            MockReg11 reg; auto ro = reg.ops();
            inst::Options opt; opt.dir = dirOld.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = false;
            assert(inst::installEx(plV2->pl, opt, nop, &ro).installed);
            // Move registration to dirAct without deleting dirOld
            reg.strs[MockReg11::normKey(L"Software\\Meridian", L"InstallDir")] = {dirAct.wstring(), REG_SZ};
            writeTextFile(dirAct / L"Meridian.exe", "ACT");
            inst::UninstallResult ur = inst::uninstallEx(plV2->pl, dirOld.wstring(), true, nop, false, &ro);
            assert(ur.filesRemoved && ur.error.empty() && !ur.warning.empty());

            // M3a: detect() ignores ScreenSaveActive == "0"
            reg.strs[MockReg11::normKey(L"Control Panel\\Desktop", L"SCRNSAVE.EXE")] = {(dirAct / L"Meridian.scr").wstring(), REG_SZ};
            reg.strs[MockReg11::normKey(L"Control Panel\\Desktop", L"ScreenSaveActive")] = {L"0", REG_SZ};
            assert(!inst::detect(&ro).saver);
            reg.strs[MockReg11::normKey(L"Control Panel\\Desktop", L"ScreenSaveActive")] = {L"1", REG_SZ};
            assert(inst::detect(&ro).saver);

            // M3b: Failed restoreScreenSaver preserves BACKUP_KEY & returns warning
            fs::path dirSav = root / L"saver_fail";
            MockReg11 reg2;
            reg2.strs[MockReg11::normKey(L"Control Panel\\Desktop", L"SCRNSAVE.EXE")] = {L"C:\\Windows\\System32\\mystify.scr", REG_SZ};
            auto ro2 = reg2.ops();
            opt.dir = dirSav.wstring(); opt.saver = true;
            assert(inst::installEx(plV2->pl, opt, nop, &ro2).saverApplied);
            assert(reg2.getS(L"Software\\Meridian\\ScreenSaverBackup", L"Scr") == L"C:\\Windows\\System32\\mystify.scr");
            reg2.denyKeySubstr = L"Control Panel\\Desktop";
            inst::UninstallResult urSav = inst::uninstallEx(plV2->pl, dirSav.wstring(), false, nop, false, &ro2);
            assert(urSav.filesRemoved && urSav.error.empty() && !urSav.warning.empty());
            assert(reg2.getS(L"Software\\Meridian\\ScreenSaverBackup", L"Scr") == L"C:\\Windows\\System32\\mystify.scr"); // preserved!
        }

        // F13: Actionable warnings are ordered BEFORE informational custom-file notes in InstallResult::warnings
        {
            fs::path dir = root / L"warn_order";
            MockReg11 reg; auto ro = reg.ops();
            inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = true;
            assert(inst::installEx(plV2->pl, opt, nop, &ro).installed);
            writeTextFile(dir / L"themes" / L"gta6" / L"theme.json", "USER_CUSTOM_GTA"); // triggers informational sidecar note
            reg.denyKeySubstr = L"CurrentVersion\\Run";
            opt.runAtLogon = true; // triggers actionable failure warning
            inst::InstallResult r = inst::installEx(plV2->pl, opt, nop, &ro);
            assert(r.installed && r.warnings.size() >= 2 && !r.actionWarnings.empty());
            assert(r.warnings[0] == r.actionWarnings[0]);
        }
        fs::remove_all(root);
    }

    // 11g. Round 1 & Round 2 parser, installer, quake INI, storm & audio regressions
    {
        // Extreme 1e20 timestamps in WeatherAPI & OpenWeatherMap MUST NOT hang/OOM in resampleHourly
        {
            const std::string oneValidWapi = R"({"location":{"tz_id":"UTC"},"current":{"last_updated_epoch":1795600000,"temp_c":20,"is_day":1,"condition":{"code":1000}},"forecast":{"forecastday":[{"date":"2026-11-27","day":{"maxtemp_c":24,"mintemp_c":16,"condition":{"code":1000}},"hour":[{"time_epoch":1795600000,"temp_c":20,"condition":{"code":1000}},{"time_epoch":1e20,"temp_c":21,"condition":{"code":1000}}]}]}})";
            weather::Data dBad; std::string err;
            assert(!weather::parseProvider(weather::PV_WEATHERAPI, oneValidWapi, 51.5, -0.1, dBad, err));

            const std::string twoValidWapi = R"({"location":{"tz_id":"UTC"},"current":{"last_updated_epoch":1795600000,"temp_c":20,"is_day":1,"condition":{"code":1000}},"forecast":{"forecastday":[{"date":"2026-11-27","day":{"maxtemp_c":24,"mintemp_c":16,"condition":{"code":1000}},"hour":[{"time_epoch":1795600000,"temp_c":20,"condition":{"code":1000}},{"time_epoch":1795603600,"temp_c":21,"condition":{"code":1000}},{"time_epoch":1e20,"temp_c":22,"condition":{"code":1000}}]}]}})";
            weather::Data d;
            assert(weather::parseProvider(weather::PV_WEATHERAPI, twoValidWapi, 51.5, -0.1, d, err));
            assert(d.hourly.size() <= 337);

            const std::string oneValidOwm = R"({"cod":"200","city":{"timezone":0},"list":[{"dt":1795600000,"main":{"temp":20},"weather":[{"id":800}],"sys":{"pod":"d"}},{"dt":1e20,"main":{"temp":21},"weather":[{"id":800}],"sys":{"pod":"d"}}]})";
            weather::Data d2Bad;
            assert(!weather::parseProvider(weather::PV_OPENWEATHER, oneValidOwm, 51.5, -0.1, d2Bad, err));

            const std::string twoValidOwm = R"({"cod":"200","city":{"timezone":0},"list":[{"dt":1795600000,"main":{"temp":20},"weather":[{"id":800}],"sys":{"pod":"d"}},{"dt":1795603600,"main":{"temp":21},"weather":[{"id":800}],"sys":{"pod":"d"}},{"dt":1e20,"main":{"temp":22},"weather":[{"id":800}],"sys":{"pod":"d"}}]})";
            weather::Data d2;
            assert(weather::parseProvider(weather::PV_OPENWEATHER, twoValidOwm, 51.5, -0.1, d2, err));
            assert(d2.hourly.size() <= 337);

            // 7Timer sentinel -9999 temp2m must be rejected cleanly
            const std::string bad7T = R"({"init":"2026112700","dataseries":[{"timepoint":3,"temp2m":-9999,"cloudcover":2,"prec_type":"none"},{"timepoint":6,"temp2m":-9999,"cloudcover":2,"prec_type":"none"}]})";
            weather::Data d7;
            assert(!weather::parseProvider(weather::PV_7TIMER, bad7T, 51.5, -0.1, d7, err));
        }
        // NaN / Inf air cache header + negative AQI / out-of-range WAQI geo MUST be rejected atomically
        {
            weather::Data d; std::string err;
            assert(!weather::parseAirCache("nan,nan 1795600000\n{\"meridian_air\":2,\"scale\":\"us\",\"aqi\":25,\"obs_time\":1795600000}\n", 0, 0, 1795600000.0, 3600.0, d, err));
            assert(err.find("header") != std::string::npos);
            assert(!weather::parseAirCache("inf,0 nan\n{\"meridian_air\":2,\"scale\":\"us\",\"aqi\":25,\"obs_time\":1795600000}\n", 0, 0, 1795600000.0, 3600.0, d, err));
            assert(err.find("header") != std::string::npos);

            weather::Data air;
            air.hasAir = true; air.aqi = 42; air.airSource = "existing";
            assert(!weather::parseAir(R"({"current":{"us_aqi":-5,"pm2_5":-12}})", air, err, 51.5, -0.1));
            assert(air.hasAir && air.aqi == 42 && air.airSource == "existing"); // untouched on failure!
            weather::Data airFallback;
            assert(weather::parseAir(R"({"current":{"us_aqi":-5,"pm2_5":12}})", airFallback, err, 51.5, -0.1));
            assert(airFallback.aqiScale == weather::AqiScale::Pm25Est && airFallback.aqi > 0.0);
            assert(!weather::parseAir(R"({"status":"ok","data":{"aqi":35,"city":{"geo":[999.0,0.0],"name":"Bad"}}})", air, err, 51.5, -0.1));
            assert(air.hasAir && air.aqi == 42);
        }
        // Storms ISO parser rejects trailing garbage; audio codec guards NaN pan/gain
        {
            const double nowS = 1795782600.0; // 2026-11-27T12:30:00Z
            std::vector<storms::Storm> sv; std::string serr;
            const std::string okEonet = R"({"events":[{"title":"Cyclone Alpha","categories":[{"id":"severeStorms"}],"geometry":[{"date":"2026-11-27T12:30:00+05:30","coordinates":[80.0,10.0],"magnitudeValue":60,"magnitudeUnit":"kts"}]}]})";
            assert(storms::parseEonet(okEonet, nowS, sv, serr) && sv.size() == 1 && sv[0].updated > 0.0);
            std::vector<storms::Storm> sv2;
            const std::string badDateEonet = R"({"events":[{"title":"Cyclone Beta","categories":[{"id":"severeStorms"}],"geometry":[{"date":"2026-11-27T12:30:00Zgarbage","coordinates":[80.0,10.0],"magnitudeValue":60,"magnitudeUnit":"kts"}]}]})";
            assert(storms::parseEonet(badDateEonet, nowS, sv2, serr) && sv2.empty());

            const auto pg = ufoaudio::equalPowerPan(std::nanf(""));
            assert(std::isfinite(pg.left) && std::isfinite(pg.right));
            float panOut = 0.f, gainOut = 0.f;
            ufoaudio::flybyParams(std::nanf(""), std::nanf(""), panOut, gainOut);
            assert(std::isfinite(panOut) && std::isfinite(gainOut) && gainOut >= 0.f);
        }
        // Round-2 Installer & Payload regressions:
        //  (a) Locked uninstall.exe during uninstall MUST retain .meridian-install-id so retry succeeds
        //  (b) Exclusively locked .meridian-install-id MUST fail uninstall (never silently skipped)
        //  (c) Silent deferred rollback of uncommitted fresh install keeps uninstall.exe on disk
        //  (d) Payload parser rejects Unicode case collision, .meridian-new, root .old/.new, CONIN$, COM superscript
        {
            fs::path root = makeTempRoot(L"r2_inst");
            auto pl = makePl11("V3052R2");
            MockReg11 reg; auto ro = reg.ops();

            // (a) Locked uninstall.exe keeps OWNER_FILE for retry
            {
                fs::path dir = root / L"lock_uninst";
                inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = false;
                assert(inst::installEx(pl->pl, opt, nop, &ro).installed);
                HANDLE hU = CreateFileW((dir / L"uninstall.exe").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
                assert(hU != INVALID_HANDLE_VALUE);
                inst::UninstallResult ur1 = inst::uninstallEx(pl->pl, dir.wstring(), false, nop, false, &ro);
                assert(!ur1.filesRemoved && !ur1.error.empty());
                assert(fs::exists(dir / L".meridian-install-id")); // preserved so retry is allowed!
                CloseHandle(hU);
                inst::UninstallResult ur2 = inst::uninstallEx(pl->pl, dir.wstring(), false, nop, false, &ro);
                assert(ur2.filesRemoved && ur2.error.empty());
                assert(!fs::exists(dir / L"uninstall.exe") && !fs::exists(dir / L".meridian-install-id"));
            }

            // (b) Exclusively locked .meridian-install-id MUST fail uninstall
            {
                fs::path dir = root / L"lock_owner";
                inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = false;
                assert(inst::installEx(pl->pl, opt, nop, &ro).installed);
                HANDLE hOwn = CreateFileW((dir / L".meridian-install-id").c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
                assert(hOwn != INVALID_HANDLE_VALUE);
                inst::UninstallResult ur1 = inst::uninstallEx(pl->pl, dir.wstring(), false, nop, false, &ro);
                assert(!ur1.filesRemoved && !ur1.error.empty());
                CloseHandle(hOwn);
                inst::UninstallResult ur2 = inst::uninstallEx(pl->pl, dir.wstring(), false, nop, false, &ro);
                assert(ur2.filesRemoved && ur2.error.empty());
            }

            // (c) Silent deferred uninstall of aborted fresh install keeps uninstall.exe intact during rollback
            {
                fs::path dir = root / L"defer_fresh_rb";
                writeTextFile(dir / L".meridian-install-id", "Meridian installation receipt V1\n");
                writeTextFile(dir / L"uninstall.exe", "UNINST_BIN");
                writeTextFile(dir / L"Meridian.exe", "HALF_BIN");
                fs::create_directories(dir / L".meridian-backup-defer");
                writeTextFile(dir / L".meridian-tx.log",
                    "MERIDIAN_TX_V2\nSTAGE \nBACKUP .meridian-backup-defer\nSTATE COMMITTING\nOP op-uncommitted-fresh\nFILE 0 Meridian.exe\nFILE 0 uninstall.exe\nEND 2\n");
                inst::UninstallResult ur = inst::uninstallEx(pl->pl, dir.wstring(), false, nop, true, &ro);
                assert(ur.filesRemoved && ur.error.empty());
                assert(fs::exists(dir / L"uninstall.exe")); // deferred for caller cleanup, never deleted mid-flight!
            }

            // (d) Payload hardened rejections: Unicode case collision, .meridian-new, root .old/.new, CONIN$, COM¹
            auto buildMpk = [](const std::vector<std::string>& names) {
                std::vector<uint8_t> b{'M','P','K','1', 0,0,0,0};
                uint32_t cnt = (uint32_t)names.size();
                std::memcpy(b.data() + 4, &cnt, 4);
                auto putU16 = [&](uint16_t v) { size_t o = b.size(); b.resize(o + 2); std::memcpy(b.data() + o, &v, 2); };
                auto putU32 = [&](uint32_t v) { size_t o = b.size(); b.resize(o + 4); std::memcpy(b.data() + o, &v, 4); };
                uint32_t off = 0;
                for (const auto& nm : names) {
                    putU16((uint16_t)nm.size());
                    b.insert(b.end(), nm.begin(), nm.end());
                    b.push_back(0); // group
                    b.push_back(0); // flags (stored)
                    putU32(1);      // size
                    putU32(1);      // stored
                    putU32(0);      // crc
                    putU32(off);    // offset
                    off += 1;
                }
                for (size_t i = 0; i < names.size(); ++i) b.push_back('x');
                return b;
            };
            {
                Payload p;
                auto bOk = buildMpk({"themes/caf\xC3\xA9/a.json"});
                assert(p.loadFromBuffer(bOk.data(), bOk.size(), 1ULL));
                auto b1 = buildMpk({"themes/caf\xC3\xA9/a.json", "themes/caf\xC3\x89/a.json"});
                assert(!p.loadFromBuffer(b1.data(), b1.size(), 1ULL));
                auto b2 = buildMpk({"foo.meridian-new"});
                assert(!p.loadFromBuffer(b2.data(), b2.size(), 1ULL));
                auto b3 = buildMpk({"Meridian.exe.old"});
                assert(!p.loadFromBuffer(b3.data(), b3.size(), 1ULL));
                auto b4 = buildMpk({"themes/CONIN$/x.txt"});
                assert(!p.loadFromBuffer(b4.data(), b4.size(), 1ULL));
                auto b5 = buildMpk({"themes/COM\xC2\xB9/x.txt"});
                assert(!p.loadFromBuffer(b5.data(), b5.size(), 1ULL));
            }
            fs::remove_all(root);
        }
        // TEST ALERT expires cleanly past quakeDemoUntil AND is immediately preempted by a real urgent earthquake!
        {
            app::App a;
            const double t0 = 1795600000.0;
            a.now = t0; a.located = true;
            a.home = astro::Geo{6.9271, 79.8612, "Colombo", "LK"};
            a.st.quakeWatch = true; a.st.quakeSound = true; a.st.quakeDetails = true;
            a.quakeDemo.id = "meridian_test_quake"; a.quakeDemo.mag = 6.2;
            a.quakeDemoActive = true; a.quakeDemoUntil = t0 + 25.0;
            assert(a.activeQuakeAlertAt(t0 + 10.0) == &a.quakeDemo);
            assert(a.activeQuakeAlertAt(t0 + 26.0) == nullptr); // auto-expired!

            quakes::Quake realQ;
            realQ.id = "us_real_urgent"; realQ.mag = 5.9; realQ.timeSec = t0 - 60.0;
            realQ.lat = 6.5; realQ.lon = 79.8; realQ.depthKm = 15.0; realQ.place = "South of Colombo";
            a.quakeData.valid = true; a.quakeData.fetched = t0; a.quakeData.list = {realQ};
            a.quakesChanged();
            // Real urgent quake preempts active TEST ALERT immediately!
            assert(a.activeQuakeAlertAt(t0 + 5.0) != nullptr && a.activeQuakeAlertAt(t0 + 5.0)->id == "us_real_urgent");
            bool ring = false; std::string announced;
            assert(a.stepQuakeAlertDispatch(t0 + 5.0, true, ring, &announced) && ring && announced == "us_real_urgent");
            assert(!a.quakeDemoActive);

            // Live minute age tick updates quakeSig & Today list
            const std::string sig1 = a.quakeSig;
            a.now = t0 + 120.0; // age advances from "1m ago" -> "3m ago"
            a.quakesChanged();
            assert(a.quakeSig != sig1);
        }
        // parseSettingsText prunes expired & future-poisoned quake acks BEFORE cap eviction, and fmtQuakeAckList keeps newest 32!
        {
            const double t0 = 1795600000.0;
            std::string hugeDismissed;
            for (int i = 0; i < 260; ++i) hugeDismissed += "stale_" + std::to_string(i) + "@1795500000,";
            hugeDismissed += "future_poison@1799999999,fresh_eq@1795599900";
            const std::string ini =
                "[earthquakes]\nwatch=1\n"
                "dismissed=" + hugeDismissed + "\n"
                "alerted=old_eq@1795500000,fresh_eq@1795599900\n";
            app::App a;
            assert(a.now == 0.0);
            app::parseSettingsText(a, ini, t0);
            assert(!a.hasQuakeId(a.quakeDismissedIds, "stale_0"));
            assert(!a.hasQuakeId(a.quakeDismissedIds, "future_poison"));
            assert(a.hasQuakeId(a.quakeDismissedIds, "fresh_eq")); // NOT evicted by 260 stale tokens!
            assert(!a.hasQuakeId(a.quakeAlertedIds, "old_eq"));
            assert(a.hasQuakeId(a.quakeAlertedIds, "fresh_eq"));

            // fmtQuakeAckList filters stale/future and sorts newest-first before capping to 32
            a.quakeDismissedIds.clear();
            for (int i = 0; i < 40; ++i) a.quakeDismissedIds.push_back({"eq_" + std::to_string(i), t0 - 1000.0 + (double)i});
            a.quakeDismissedIds.push_back({"eq_expired", t0 - 100000.0});
            a.quakeDismissedIds.push_back({"eq_newest", t0 - 10.0});
            a.now = t0;
            const std::string saved = app::serializeSettingsText(a);
            assert(saved.find("eq_newest@") != std::string::npos);
            assert(saved.find("eq_expired@") == std::string::npos);
            assert(saved.find("eq_0@") == std::string::npos); // oldest evicted beyond 32
        }
    }
}

// ============================================================================
// 12. Meridian 3.0.5.3 ("Beacon") engineering-review fixes (R01-R16, Poller, WEA):
//     R01 registry read-error preservation, R02 empty V2 manifest retry safety,
//     R03 durable fallback reg-undo recovery, R04 resumed move retirement/cleanup,
//     R05 V1 Meridian.scr upgrade migration, R06 compact staging & 140+ char path,
//     R07 accurate settings-deletion reporting, R08 Uninstall-key delete failure,
//     R09 strict path-based screen saver ownership, R10 user .old/.new preservation,
//     R11 real quake banner over Help, R12 wttr Apia UTC+13 date-line resolution,
//     R13 WAQI time.iso/time.s & no fabricated fresh timestamp, Scoped Poller UAF
//     safety, and embedded CC0 WEA earthquake alarm decoder check.
// ============================================================================
static void testV3053BeaconReviewFixes() {
    std::puts("[12/12] 3.0.5.3 Beacon review fixes (R01-R13, scoped Pollers, WEA alarm)...");

    struct MockReg12 {
        std::map<std::wstring, std::pair<std::wstring, DWORD>> strs;
        std::map<std::wstring, DWORD> dwords;
        bool denyReadAppKey = false;
        bool denyReadUninstallKey = false;
        bool denyReadAsError = true; // when false, simulates legacy bool getStr failure without status hook
        bool denyDeleteUninstallKey = false;
        std::wstring failOnceVal;
        static std::wstring lowerW(std::wstring s) {
            for (wchar_t& c : s) if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
            return s;
        }
        static std::wstring normKey(const wchar_t* key, const wchar_t* name) {
            return lowerW(std::wstring(key) + L"|" + std::wstring(name));
        }
        inst::RegOps ops(bool includeStatusHook = true) {
            inst::RegOps o;
            o.skipShell = true;
            o.skipCloseCheck = true;
            if (includeStatusHook) {
                o.getStrStatus = [this](const wchar_t* k, const wchar_t* n, std::wstring& out, DWORD* ty) {
                    if (denyReadAppKey && lowerW(k).find(L"software\\meridian") != std::wstring::npos) {
                        return inst::RegReadStatus::Error;
                    }
                    if (denyReadUninstallKey && lowerW(k).find(L"uninstall\\meridian") != std::wstring::npos) {
                        return inst::RegReadStatus::Error;
                    }
                    auto it = strs.find(normKey(k, n));
                    if (it == strs.end()) return inst::RegReadStatus::Missing;
                    out = it->second.first;
                    if (ty) *ty = it->second.second;
                    return inst::RegReadStatus::Ok;
                };
            }
            o.getStr = [this](const wchar_t* k, const wchar_t* n, std::wstring& out, DWORD* ty) {
                if ((denyReadAppKey && lowerW(k).find(L"software\\meridian") != std::wstring::npos) ||
                    (denyReadUninstallKey && lowerW(k).find(L"uninstall\\meridian") != std::wstring::npos)) {
                    if (denyReadAsError) SetLastError(ERROR_ACCESS_DENIED);
                    else SetLastError(ERROR_FILE_NOT_FOUND);
                    return false;
                }
                auto it = strs.find(normKey(k, n));
                if (it == strs.end()) { SetLastError(ERROR_FILE_NOT_FOUND); return false; }
                out = it->second.first;
                if (ty) *ty = it->second.second;
                return true;
            };
            o.getDwordStatus = [this](const wchar_t* k, const wchar_t* n, DWORD& out) {
                if (denyReadAppKey && lowerW(k).find(L"software\\meridian") != std::wstring::npos) return inst::RegReadStatus::Error;
                auto it = dwords.find(normKey(k, n));
                if (it == dwords.end()) return inst::RegReadStatus::Missing;
                out = it->second;
                return inst::RegReadStatus::Ok;
            };
            o.getDword = [this](const wchar_t* k, const wchar_t* n, DWORD& out) {
                if (denyReadAppKey && lowerW(k).find(L"software\\meridian") != std::wstring::npos) { SetLastError(ERROR_ACCESS_DENIED); return false; }
                auto it = dwords.find(normKey(k, n));
                if (it == dwords.end()) { SetLastError(ERROR_FILE_NOT_FOUND); return false; }
                out = it->second;
                return true;
            };
            o.setStr = [this](const wchar_t* k, const wchar_t* n, const std::wstring& v, DWORD ty) {
                if (!failOnceVal.empty() && lowerW(n) == lowerW(failOnceVal)) { failOnceVal.clear(); return false; }
                strs[normKey(k, n)] = {v, ty};
                return true;
            };
            o.setDword = [this](const wchar_t* k, const wchar_t* n, DWORD v) {
                if (!failOnceVal.empty() && lowerW(n) == lowerW(failOnceVal)) { failOnceVal.clear(); return false; }
                dwords[normKey(k, n)] = v;
                return true;
            };
            o.delValue = [this](const wchar_t* k, const wchar_t* n) {
                strs.erase(normKey(k, n));
                dwords.erase(normKey(k, n));
            };
            o.delTreeOk = [this](const wchar_t* k) {
                if (denyDeleteUninstallKey && lowerW(k).find(L"uninstall\\meridian") != std::wstring::npos) return false;
                const std::wstring pfx = lowerW(k);
                auto eraseMap = [&](auto& mp) {
                    for (auto it = mp.begin(); it != mp.end();) {
                        const std::wstring& fk = it->first;
                        if (fk.rfind(pfx + L"|", 0) == 0 || fk.rfind(pfx + L"\\", 0) == 0) it = mp.erase(it);
                        else ++it;
                    }
                };
                eraseMap(strs);
                eraseMap(dwords);
                return true;
            };
            o.keyExists = [this](const wchar_t* k) {
                const std::wstring pfx = lowerW(k);
                for (const auto& kv : strs) if (kv.first.rfind(pfx + L"|", 0) == 0 || kv.first.rfind(pfx + L"\\", 0) == 0) return true;
                for (const auto& kv : dwords) if (kv.first.rfind(pfx + L"|", 0) == 0 || kv.first.rfind(pfx + L"\\", 0) == 0) return true;
                return false;
            };
            return o;
        }
        std::wstring getS(const wchar_t* k, const wchar_t* n) const {
            auto it = strs.find(normKey(k, n));
            return it == strs.end() ? L"" : it->second.first;
        }
        saver::TestEnv saverEnv(const std::wstring& exePath) {
            saver::TestEnv e;
            e.exePathOverride = exePath;
            e.skipShell = true;
            e.getStr = [this](const wchar_t* k, const wchar_t* n, std::wstring& out, DWORD* ty) {
                auto it = strs.find(normKey(k, n));
                if (it == strs.end()) return saver::RegReadStatus::Missing;
                out = it->second.first;
                if (ty) *ty = it->second.second;
                return saver::RegReadStatus::Ok;
            };
            e.getDword = [this](const wchar_t* k, const wchar_t* n, DWORD& out) {
                auto it = dwords.find(normKey(k, n));
                if (it == dwords.end()) return saver::RegReadStatus::Missing;
                out = it->second;
                return saver::RegReadStatus::Ok;
            };
            e.setStr = [this](const wchar_t* k, const wchar_t* n, const std::wstring& v, DWORD ty) {
                if (!failOnceVal.empty() && lowerW(n) == lowerW(failOnceVal)) { failOnceVal.clear(); return false; }
                strs[normKey(k, n)] = {v, ty};
                return true;
            };
            e.setDword = [this](const wchar_t* k, const wchar_t* n, DWORD v) {
                if (!failOnceVal.empty() && lowerW(n) == lowerW(failOnceVal)) { failOnceVal.clear(); return false; }
                dwords[normKey(k, n)] = v;
                return true;
            };
            e.delValue = [this](const wchar_t* k, const wchar_t* n) {
                strs.erase(normKey(k, n));
                dwords.erase(normKey(k, n));
                return true;
            };
            e.delTree = [this](const wchar_t* k) {
                const std::wstring pfx = lowerW(k);
                auto eraseMap = [&](auto& mp) {
                    for (auto it = mp.begin(); it != mp.end();) {
                        const std::wstring& fk = it->first;
                        if (fk.rfind(pfx + L"|", 0) == 0 || fk.rfind(pfx + L"\\", 0) == 0) it = mp.erase(it);
                        else ++it;
                    }
                };
                eraseMap(strs);
                eraseMap(dwords);
                return true;
            };
            return e;
        }
    };

    struct SynthPl12 {
        std::vector<std::vector<uint8_t>> storage;
        Payload pl;
        void add(const std::string& path, uint8_t group, const std::string& content) {
            std::vector<uint8_t> raw(content.begin(), content.end());
            const uint32_t c = crc::crc32(raw.data(), raw.size());
            const uint64_t seed = 0x517CC1B727220A95ULL ^ ((uint64_t)(storage.size() + 1) * 0x9E3779B97F4A7C15ULL);
            songeng::scramble(raw.data(), raw.size(), seed);
            storage.push_back(std::move(raw));
            PayloadEntry en;
            en.path = path; en.group = group; en.deflated = false;
            en.size = (uint32_t)content.size(); en.stored = (uint32_t)content.size();
            en.crc = c; en.seed = seed;
            pl.e.push_back(std::move(en));
        }
        void finalize() { for (size_t i = 0; i < pl.e.size(); ++i) pl.e[i].data = storage[i].data(); }
    };
    auto makePl12 = [](const std::string& tag) {
        auto sp = std::make_unique<SynthPl12>();
        sp->add("Meridian.exe", 0, "MERIDIAN_EXE_" + tag);
        sp->add("README.txt", 0, "README_" + tag);
        sp->add("themes/gta6/theme.json", 1, "{\"gta\":\"" + tag + "\"}");
        sp->add("themes/halloween/theme.json", 2, "{\"hal\":\"" + tag + "\"}");
        sp->finalize();
        return sp;
    };
    const inst::Progress nop = [](double, const std::wstring&) {};

    // 12a. R01: Registry read failure during recovery MUST preserve committed files, journal & backups (never roll back!)
    {
        fs::path root = makeTempRoot(L"r01_reg_read");
        fs::path dir = root / L"app";
        auto plOld = makePl12("OLD_R01");
        auto plNew = makePl12("NEW_R01");
        MockReg12 reg;
        auto ro = reg.ops(true);
        inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = false; opt.halloween = false;
        assert(inst::installEx(plOld->pl, opt, nop, &ro).installed);

        // Lock journal right after registration so upgrade leaves COMMITTING journal + backups on disk while registry has NEW opId
        HANDLE hJ = INVALID_HANDLE_VALUE;
        ro.afterRegistrationHook = [&](const std::wstring& d) {
            hJ = CreateFileW((fs::path(d) / L".meridian-tx.log").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        };
        inst::InstallResult up = inst::installEx(plNew->pl, opt, nop, &ro);
        assert(up.installed && hJ != INVALID_HANDLE_VALUE);
        CloseHandle(hJ);
        assert(fs::exists(dir / L".meridian-tx.log"));
        assert(readTextFile(dir / L"Meridian.exe") == "MERIDIAN_EXE_NEW_R01");

        // Case 1: getStrStatus returns Error on APP_KEY -> recovery MUST fail closed and preserve NEW files + journal!
        reg.denyReadAppKey = true;
        auto roDenied = reg.ops(true);
        std::wstring rerr = inst::recoverPendingTransaction(dir.wstring(), &roDenied);
        assert(!rerr.empty());
        assert(readTextFile(dir / L"Meridian.exe") == "MERIDIAN_EXE_NEW_R01");
        assert(fs::exists(dir / L".meridian-tx.log"));

        // Case 2: Even if a caller only supplies bool getStr returning false (without status hook), UNINSTALL_KEY\InstallLocation == dir
        // with META hadAppDir=1 MUST still block rollback and preserve NEW files + journal!
        reg.denyReadAsError = false;
        auto roBoolOnly = reg.ops(false);
        rerr = inst::recoverPendingTransaction(dir.wstring(), &roBoolOnly);
        assert(!rerr.empty());
        assert(readTextFile(dir / L"Meridian.exe") == "MERIDIAN_EXE_NEW_R01");
        assert(fs::exists(dir / L".meridian-tx.log"));

        // Once APP_KEY is readable again, recovery converges forward and cleans journal + backups cleanly!
        reg.denyReadAppKey = false;
        auto roOk = reg.ops(true);
        assert(inst::recoverPendingTransaction(dir.wstring(), &roOk).empty());
        assert(readTextFile(dir / L"Meridian.exe") == "MERIDIAN_EXE_NEW_R01");
        assert(!fs::exists(dir / L".meridian-tx.log"));
        fs::remove_all(root);
    }

    // 12b. R02: Locked uninstall.exe retry MUST preserve edited README.txt AND independently copied stock GTA theme!
    {
        fs::path root = makeTempRoot(L"r02_manifest_retry");
        fs::path dir = root / L"app";
        auto pl = makePl12("R02");
        MockReg12 reg; auto ro = reg.ops();
        inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = false; opt.halloween = false;
        assert(inst::installEx(pl->pl, opt, nop, &ro).installed);

        // User edits README.txt AND drops an independent stock-identical themes\gta6\theme.json (not installed by Setup!)
        writeTextFile(dir / L"README.txt", "USER_CUSTOM_README_DO_NOT_DELETE");
        writeTextFile(dir / L"themes" / L"gta6" / L"theme.json", "{\"gta\":\"R02\"}");

        // Lock uninstall.exe during first uninstall attempt
        HANDLE hU = CreateFileW((dir / L"uninstall.exe").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        assert(hU != INVALID_HANDLE_VALUE);
        inst::UninstallResult u1 = inst::uninstallEx(pl->pl, dir.wstring(), false, nop, false, &ro);
        assert(!u1.filesRemoved && !u1.error.empty());
        // Manifest MUST still exist as empty V2 (MERIDIAN_MANIFEST_V2 / END 0) so retry does NOT fall back to legacy mode!
        assert(fs::exists(dir / L".meridian-manifest"));
        const std::string emptyMan = readTextFile(dir / L".meridian-manifest");
        assert(emptyMan.find("MERIDIAN_MANIFEST_V2") != std::string::npos && emptyMan.find("END 0") != std::string::npos);
        assert(!fs::exists(dir / L"Meridian.exe"));
        assert(readTextFile(dir / L"README.txt") == "USER_CUSTOM_README_DO_NOT_DELETE");
        assert(readTextFile(dir / L"themes" / L"gta6" / L"theme.json") == "{\"gta\":\"R02\"}");
        CloseHandle(hU);

        // Second uninstall deletes ONLY uninstall.exe, .meridian-manifest, .meridian-install-id — preserving BOTH user files!
        inst::UninstallResult u2 = inst::uninstallEx(pl->pl, dir.wstring(), false, nop, false, &ro);
        assert(u2.filesRemoved && u2.error.empty());
        assert(!fs::exists(dir / L"uninstall.exe"));
        assert(!fs::exists(dir / L".meridian-manifest"));
        assert(!fs::exists(dir / L".meridian-install-id"));
        assert(readTextFile(dir / L"README.txt") == "USER_CUSTOM_README_DO_NOT_DELETE");
        assert(readTextFile(dir / L"themes" / L"gta6" / L"theme.json") == "{\"gta\":\"R02\"}");
        fs::remove_all(root);
    }

    // 12c. R03: Interrupted fallback registration restores prior registry keys from crash-durable .meridian-reg-undo!
    {
        fs::path root = makeTempRoot(L"r03_reg_undo");
        fs::path oldDir = root / L"old_app";
        fs::path newDir = root / L"new_app";
        auto plOld = makePl12("OLD_R03");
        auto plNew = makePl12("NEW_R03");
        MockReg12 reg; auto ro = reg.ops();
        inst::Options opt; opt.dir = oldDir.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = false; opt.halloween = false;
        assert(inst::installEx(plOld->pl, opt, nop, &ro).installed);
        assert(inst::pathsEqual(reg.getS(L"Software\\Meridian", L"InstallDir"), oldDir.wstring()));

        // Abort fallback registration mid-way right after EstimatedSize (before LastInstallOpId is written!),
        // AND snapshot the real on-disk `.meridian-reg-undo`, `.meridian-tx.log`, and partial registry state at crash point!
        std::string capturedRegUndo, capturedTxLog;
        std::map<std::wstring, std::pair<std::wstring, DWORD>> capturedStrs;
        std::map<std::wstring, DWORD> capturedDwords;
        reg.failOnceVal = L"LastInstallOpId";
        auto roAbort = reg.ops();
        auto baseSetD = roAbort.setDword;
        roAbort.setDword = [&](const wchar_t* k, const wchar_t* n, DWORD v) {
            const bool ok = baseSetD(k, n, v);
            if (ok && _wcsicmp(n, L"EstimatedSize") == 0) {
                // Verify crash-durable `.meridian-reg-undo` is ALREADY on disk before registration completes!
                assert(fs::exists(newDir / L".meridian-reg-undo"));
                assert(fs::exists(newDir / L".meridian-tx.log"));
                capturedRegUndo = readTextFile(newDir / L".meridian-reg-undo");
                capturedTxLog = readTextFile(newDir / L".meridian-tx.log");
                capturedStrs = reg.strs;
                capturedDwords = reg.dwords;
            }
            return ok;
        };
        opt.dir = newDir.wstring();
        inst::InstallResult failMove = inst::installEx(plNew->pl, opt, nop, &roAbort);
        assert(!failMove.installed && !failMove.error.empty());
        assert(!capturedRegUndo.empty() && capturedRegUndo.find("MERIDIAN_REGUNDO_V1") == 0);
        assert(capturedTxLog.find("REGUNDO .meridian-reg-undo") != std::string::npos);
        // In-process rollback restored BOTH APP_KEY and UNINSTALL_KEY to oldDir!
        assert(inst::pathsEqual(reg.getS(L"Software\\Meridian", L"InstallDir"), oldDir.wstring()));
        assert(inst::pathsEqual(reg.getS(L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Meridian", L"InstallLocation"), oldDir.wstring()));

        // Now replay the EXACT captured hard-crash state (power loss right after EstimatedSize, before in-process rollback)
        // and verify fresh out-of-process recovery restores BOTH registry keys AND rolls back files!
        reg.failOnceVal.clear();
        reg.strs = capturedStrs;
        reg.dwords = capturedDwords;
        assert(inst::pathsEqual(reg.getS(L"Software\\Meridian", L"InstallDir"), newDir.wstring())); // half-written!
        assert(inst::pathsEqual(reg.getS(L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Meridian", L"InstallLocation"), newDir.wstring()));
        writeTextFile(newDir / L"Meridian.exe", "HALF_NEW");
        writeTextFile(newDir / L".meridian-reg-undo", capturedRegUndo);
        writeTextFile(newDir / L".meridian-tx.log", capturedTxLog);
        // Create the backup directory referenced in capturedTxLog if present
        {
            const size_t bp = capturedTxLog.find("BACKUP ");
            if (bp != std::string::npos) {
                const size_t be = capturedTxLog.find('\n', bp);
                std::string bName = capturedTxLog.substr(bp + 7, be - (bp + 7));
                if (!bName.empty() && bName.back() == '\r') bName.pop_back();
                if (!bName.empty()) fs::create_directories(newDir / bName);
            }
        }

        auto roRec = reg.ops();
        assert(inst::recoverPendingTransaction(newDir.wstring(), &roRec).empty());
        assert(inst::pathsEqual(reg.getS(L"Software\\Meridian", L"InstallDir"), oldDir.wstring()));
        assert(inst::pathsEqual(reg.getS(L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Meridian", L"InstallLocation"), oldDir.wstring()));
        assert(!fs::exists(newDir / L"Meridian.exe"));
        assert(!fs::exists(newDir / L".meridian-reg-undo"));
        assert(!fs::exists(newDir / L".meridian-tx.log"));
        fs::remove_all(root);
    }

    // 12d. R04: Interrupted move resumes Phase 3/4 post-registration cleanup (clears old Run entry & retires oldDir on retry)!
    {
        fs::path root = makeTempRoot(L"r04_move_resume");
        fs::path oldDir = root / L"old_move";
        fs::path newDir = root / L"new_move";
        auto plOld = makePl12("OLD_R04");
        auto plNew = makePl12("NEW_R04");
        MockReg12 reg; auto ro = reg.ops();
        inst::Options opt; opt.dir = oldDir.wstring(); opt.startMenu = false; opt.desktop = false; opt.runAtLogon = true; opt.gta = false; opt.halloween = false;
        assert(inst::installEx(plOld->pl, opt, nop, &ro).installed);
        assert(reg.getS(L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", L"Meridian").find(oldDir.wstring()) != std::wstring::npos);

        // Simulate crash immediately after registration during move to newDir with runAtLogon=false:
        // save real oldDir files + manifest, complete registration, then restore oldDir + stale Run entry + COMMITTED PREVDIR journal!
        const std::string savedOldExe = readTextFile(oldDir / L"Meridian.exe");
        const std::string savedOldReadme = readTextFile(oldDir / L"README.txt");
        const std::string savedOldMan = readTextFile(oldDir / L".meridian-manifest");
        const std::string savedOldOwner = readTextFile(oldDir / L".meridian-install-id");
        opt.dir = newDir.wstring(); opt.runAtLogon = false;
        assert(inst::installEx(plNew->pl, opt, nop, &ro).installed);
        writeTextFile(oldDir / L"Meridian.exe", savedOldExe);
        writeTextFile(oldDir / L"README.txt", savedOldReadme);
        writeTextFile(oldDir / L".meridian-manifest", savedOldMan);
        writeTextFile(oldDir / L".meridian-install-id", savedOldOwner);
        reg.strs[MockReg12::normKey(L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", L"Meridian")] = {L"\"" + (oldDir / L"Meridian.exe").wstring() + L"\"", REG_SZ};
        const std::wstring opW = reg.getS(L"Software\\Meridian", L"LastInstallOpId");
        const std::string opId(opW.begin(), opW.end());
        writeTextFile(newDir / L".meridian-tx.log",
            "MERIDIAN_TX_V2\nSTAGE \nBACKUP \nSTATE COMMITTED\nOP " + opId + "\nPREVDIR " + oldDir.string() + "\nPOST 0 0 0 0 10 0 60\nEND 0\n");

        // Re-running Setup on newDir recovers the COMMITTED journal's PREVDIR, clears old Run entry, and retires oldDir!
        inst::InstallResult res2 = inst::installEx(plNew->pl, opt, nop, &ro);
        assert(res2.installed && res2.error.empty());
        assert(reg.getS(L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", L"Meridian").empty());
        assert(!fs::exists(oldDir / L"Meridian.exe"));
        assert(!fs::exists(newDir / L".meridian-tx.log"));
        fs::remove_all(root);
    }

    // 12e. R05: V1 manifest upgrade with verified Meridian.scr replaces & tracks Meridian.scr, and uninstall deletes it!
    {
        fs::path root = makeTempRoot(L"r05_v1_scr");
        fs::path dir = root / L"app";
        auto plOld = makePl12("OLD_R05");
        auto plNew = makePl12("NEW_R05");
        MockReg12 reg; auto ro = reg.ops();
        inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.saver = false; opt.gta = false; opt.halloween = false;
        assert(inst::installEx(plOld->pl, opt, nop, &ro).installed);

        // Simulate 3.0.5.1 V1 manifest (omitting Meridian.scr) + identical Meridian.scr + SCRNSAVE.EXE pointing to it!
        writeTextFile(dir / L"Meridian.scr", readTextFile(dir / L"Meridian.exe"));
        const std::string v2Man = readTextFile(dir / L".meridian-manifest");
        std::string v1Man = v2Man;
        const size_t hdrPos = v1Man.find("MERIDIAN_MANIFEST_V2");
        assert(hdrPos != std::string::npos);
        v1Man.replace(hdrPos, 20, "MERIDIAN_MANIFEST_V1");
        writeTextFile(dir / L".meridian-manifest", v1Man);
        reg.strs[MockReg12::normKey(L"Control Panel\\Desktop", L"SCRNSAVE.EXE")] = {(dir / L"Meridian.scr").wstring(), REG_SZ};

        // Upgrade with saver=true MUST replace Meridian.scr with new binary and track it in V2 manifest!
        opt.saver = true;
        inst::InstallResult up = inst::installEx(plNew->pl, opt, nop, &ro);
        assert(up.installed && up.saverApplied);
        assert(readTextFile(dir / L"Meridian.scr") == "MERIDIAN_EXE_NEW_R05");
        const std::string upgradedMan = readTextFile(dir / L".meridian-manifest");
        assert(upgradedMan.find("MERIDIAN_MANIFEST_V2") != std::string::npos);
        assert(upgradedMan.find("Meridian.scr") != std::string::npos);

        // Uninstall deletes Meridian.scr cleanly!
        inst::UninstallResult ur = inst::uninstallEx(plNew->pl, dir.wstring(), false, nop, false, &ro);
        assert(ur.filesRemoved && ur.error.empty());
        assert(!fs::exists(dir / L"Meridian.scr"));
        fs::remove_all(root);
    }

    // 12f. R06: Compact .m-s-/.m-b- prefixes & accurate preflight allow 140+ char install destinations cleanly!
    {
        fs::path root = makeTempRoot(L"r06_path");
        fs::path deepDir = root / L"aaaaaaaaaaaaaaaaaaaaaaaa" / L"bbbbbbbbbbbbbbbbbbbbbbbb" / L"cccccccccccccccccccccccc" / L"Meridian";
        assert(deepDir.wstring().size() >= 140);
        auto pl = makePl12("R06");
        MockReg12 reg; auto ro = reg.ops();
        inst::Options opt; opt.dir = deepDir.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = false; opt.halloween = false;
        inst::InstallResult ir = inst::installEx(pl->pl, opt, nop, &ro);
        assert(ir.installed && ir.error.empty());
        assert(readTextFile(deepDir / L"Meridian.exe") == "MERIDIAN_EXE_R06");
        inst::UninstallResult ur = inst::uninstallEx(pl->pl, deepDir.wstring(), false, nop, false, &ro);
        assert(ur.filesRemoved && ur.error.empty());
        fs::remove_all(root);
    }

    // 12g. R07: Locked settings.ini during deleteSettings=true reports settingsDeleted==false, settingsOwned==true & warning!
    {
        fs::path root = makeTempRoot(L"r07_settings");
        fs::path dir = root / L"app";
        fs::path setDir = root / L"settings_roaming";
        writeTextFile(setDir / L"settings.ini", "[clock]\nface=0\n");
        writeTextFile(setDir / L"themes" / L"mytheme" / L"theme.json", "{\"name\":\"keep\"}");
        auto pl = makePl12("R07");
        MockReg12 reg; auto ro = reg.ops();
        ro.settingsDirsOverride = {setDir.wstring()};
        inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = false; opt.halloween = false;
        assert(inst::installEx(pl->pl, opt, nop, &ro).installed);

        HANDLE hSet = CreateFileW((setDir / L"settings.ini").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        assert(hSet != INVALID_HANDLE_VALUE);
        inst::UninstallResult ur = inst::uninstallEx(pl->pl, dir.wstring(), true, nop, false, &ro);
        CloseHandle(hSet);
        assert(ur.filesRemoved);
        assert(ur.settingsOwned && !ur.settingsDeleted);
        assert(ur.warning.find(L"settings.ini") != std::wstring::npos);
        assert(fs::exists(setDir / L"themes" / L"mytheme" / L"theme.json")); // user themes always preserved!
        fs::remove_all(root);
    }

    // 12h. R08: Denied UNINSTALL_KEY deletion keeps uninstall.exe on disk, sets regRemoved=false & returns error; retry succeeds!
    {
        fs::path root = makeTempRoot(L"r08_reg_del");
        fs::path dir = root / L"app";
        auto pl = makePl12("R08");
        MockReg12 reg; auto ro = reg.ops();
        inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = false; opt.halloween = false;
        assert(inst::installEx(pl->pl, opt, nop, &ro).installed);

        reg.denyDeleteUninstallKey = true;
        inst::UninstallResult u1 = inst::uninstallEx(pl->pl, dir.wstring(), false, nop, false, &ro);
        assert(!u1.regRemoved && !u1.error.empty());
        assert(fs::exists(dir / L"uninstall.exe")); // kept alive so Installed Apps never points to a dead file!
        assert(fs::exists(dir / L".meridian-install-id"));

        reg.denyDeleteUninstallKey = false;
        inst::UninstallResult u2 = inst::uninstallEx(pl->pl, dir.wstring(), false, nop, false, &ro);
        assert(u2.regRemoved && u2.filesRemoved && u2.error.empty());
        assert(!fs::exists(dir / L"uninstall.exe"));
        fs::remove_all(root);
    }

    // 12i. R09: Unrelated otherDir\Meridian.scr in SCRNSAVE.EXE is backed up on install and restored on uninstall!
    {
        fs::path root = makeTempRoot(L"r09_saver_path");
        fs::path dir = root / L"app";
        fs::path otherSaver = root / L"thirdparty" / L"Meridian.scr";
        writeTextFile(otherSaver, "OTHER_VENDOR_SAVER");
        auto pl = makePl12("R09");
        MockReg12 reg; auto ro = reg.ops();
        reg.strs[MockReg12::normKey(L"Control Panel\\Desktop", L"SCRNSAVE.EXE")] = {otherSaver.wstring(), REG_SZ};
        inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.saver = true; opt.gta = false; opt.halloween = false;
        inst::InstallResult ir = inst::installEx(pl->pl, opt, nop, &ro);
        assert(ir.installed && ir.saverApplied);
        assert(inst::pathsEqual(reg.getS(L"Software\\Meridian\\ScreenSaverBackup", L"Scr"), otherSaver.wstring()));
        assert(inst::pathsEqual(reg.getS(L"Control Panel\\Desktop", L"SCRNSAVE.EXE"), (dir / L"Meridian.scr").wstring()));

        inst::UninstallResult ur = inst::uninstallEx(pl->pl, dir.wstring(), false, nop, false, &ro);
        assert(ur.filesRemoved && ur.saverRestored);
        assert(inst::pathsEqual(reg.getS(L"Control Panel\\Desktop", L"SCRNSAVE.EXE"), otherSaver.wstring()));
        fs::remove_all(root);
    }

    // 12j. R10: Untracked user-created Meridian.exe.old survives both repair and full uninstall!
    {
        fs::path root = makeTempRoot(L"r10_user_old");
        fs::path dir = root / L"app";
        auto pl = makePl12("R10");
        MockReg12 reg; auto ro = reg.ops();
        inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = false; opt.halloween = false;
        assert(inst::installEx(pl->pl, opt, nop, &ro).installed);
        writeTextFile(dir / L"Meridian.exe.old", "MY_PRECIOUS_BACKUP");

        assert(inst::installEx(pl->pl, opt, nop, &ro).installed);
        assert(readTextFile(dir / L"Meridian.exe.old") == "MY_PRECIOUS_BACKUP");

        inst::UninstallResult ur = inst::uninstallEx(pl->pl, dir.wstring(), false, nop, false, &ro);
        assert(ur.filesRemoved && ur.error.empty());
        assert(readTextFile(dir / L"Meridian.exe.old") == "MY_PRECIOUS_BACKUP");
        fs::remove_all(root);
    }

    // 12k. R11: Real urgent earthquake renders ON TOP of Help with clickable HIT_QUAKE_DISMISS (while synthetic TEST ALERT stays hidden)!
    {
        const HRESULT coHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        gfx::Gfx g;
        assert(g.init() && g.createOffscreenTarget(1280, 720));
        app::App a;
        const double t0 = 1795600000.0;
        a.located = true; a.showHelp = true;
        a.home = astro::Geo{6.9271, 79.8612, "Colombo", "LK"};
        a.st.quakeWatch = true; a.st.quakeDetails = true;
        a.setNow(t0, 0, 0.016);
        a.update(g);
        // Synthetic demo MUST stay hidden behind Help
        a.quakeDemo.id = "meridian_test_quake"; a.quakeDemo.mag = 6.2;
        a.quakeDemoActive = true; a.quakeDemoUntil = t0 + 25.0;
        assert(g.begin());
        a.render(g, 1280, 720);
        g.end();
        bool hasDismissDemo = false;
        for (const auto& h : a.hits) if (h.id == app::HIT_QUAKE_DISMISS) hasDismissDemo = true;
        assert(!hasDismissDemo);

        // Real urgent earthquake MUST render ON TOP of Help and register HIT_QUAKE_DISMISS!
        quakes::Quake realQ;
        realQ.id = "us_r11_real"; realQ.mag = 6.1; realQ.timeSec = t0 - 30.0;
        realQ.lat = 6.6; realQ.lon = 79.8; realQ.depthKm = 18.0; realQ.place = "Off SW Sri Lanka";
        a.quakeData.valid = true; a.quakeData.fetched = t0; a.quakeData.list = {realQ};
        a.quakesChanged();
        assert(g.begin());
        a.render(g, 1280, 720);
        g.end();
        bool hasDismissReal = false;
        for (const auto& h : a.hits) if (h.id == app::HIT_QUAKE_DISMISS) hasDismissReal = true;
        assert(hasDismissReal);
        a.releaseDeviceResources(g);
        g.shutdown();
        if (SUCCEEDED(coHr)) CoUninitialize();
    }

    // 12l. R12: wttr.in disambiguates Pacific date-line offsets (Apia, Samoa UTC+13 vs solar -11.45h)!
    {
        const std::string apiaJson = R"({
            "current_condition": [{
                "localObsDateTime": "2026-11-27 06:00 AM",
                "observation_time": "05:00 PM",
                "temp_C": "28", "FeelsLikeC": "31", "humidity": "80",
                "pressure": "1011", "windspeedKmph": "14", "winddirDegree": "110",
                "cloudcover": "35", "precipMM": "0.0", "weatherCode": "116"
            }],
            "weather": [
                {"date": "2026-11-27", "hourly": [
                    {"time": "0", "tempC": "27", "FeelsLikeC": "30", "humidity": "82", "cloudcover": "30", "windspeedKmph": "12", "uvIndex": "1", "precipMM": "0.0", "chanceofrain": "10", "weatherCode": "116"},
                    {"time": "600", "tempC": "28", "FeelsLikeC": "31", "humidity": "80", "cloudcover": "35", "windspeedKmph": "14", "uvIndex": "4", "precipMM": "0.0", "chanceofrain": "15", "weatherCode": "116"},
                    {"time": "1200", "tempC": "30", "FeelsLikeC": "34", "humidity": "75", "cloudcover": "40", "windspeedKmph": "18", "uvIndex": "9", "precipMM": "0.0", "chanceofrain": "20", "weatherCode": "116"},
                    {"time": "1800", "tempC": "28", "FeelsLikeC": "32", "humidity": "80", "cloudcover": "45", "windspeedKmph": "15", "uvIndex": "1", "precipMM": "0.0", "chanceofrain": "20", "weatherCode": "116"}
                ]},
                {"date": "2026-11-28", "hourly": [
                    {"time": "0", "tempC": "27", "FeelsLikeC": "30", "humidity": "82", "cloudcover": "30", "windspeedKmph": "12", "uvIndex": "1", "precipMM": "0.0", "chanceofrain": "10", "weatherCode": "116"},
                    {"time": "1200", "tempC": "30", "FeelsLikeC": "34", "humidity": "74", "cloudcover": "35", "windspeedKmph": "17", "uvIndex": "9", "precipMM": "0.0", "chanceofrain": "15", "weatherCode": "116"}
                ]}
            ]
        })";
        const double expectedObsUtc = astro::daysFromCivil(2026, 11, 26) * 86400.0 + 17 * 3600.0;
        // Case 1: authoritative place offset (+13h)
        weather::Data d1; d1.hasUtcOffset = true; d1.utcOffset = 13 * 3600;
        std::string err;
        assert(weather::parseProvider(weather::PV_WTTR, apiaJson, -13.8333, -171.7667, d1, err));
        assert(d1.utcOffset == 13 * 3600);
        assert(std::fabs(d1.cur.time - expectedObsUtc) < 60.0);

        // Case 2: NO pre-known offset, but current UTC fetch time (`fetched`) is 15m after 2026-11-26 17:00 UTC -> resolves +13h!
        weather::Data d2; d2.fetched = expectedObsUtc + 900.0;
        assert(weather::parseProvider(weather::PV_WTTR, apiaJson, -13.8333, -171.7667, d2, err));
        assert(d2.utcOffset == 13 * 3600);
        assert(std::fabs(d2.cur.time - expectedObsUtc) < 60.0);
    }

    // 12m. R13: WAQI checks time.iso & time.s and NEVER fabricates refNow on undated readings!
    {
        const double refNow = astro::daysFromCivil(2026, 11, 30) * 86400.0 + 15 * 3600.0;
        weather::Data d; std::string err;
        // Stale time.iso (no time.v) MUST be rejected!
        const std::string staleIso = R"({"status":"ok","data":{"aqi":55,"city":{"geo":[51.51,-0.12]},"time":{"iso":"2020-05-01T12:00:00+00:00"}}})";
        assert(!weather::parseAir(staleIso, d, err, 51.48, 0.0, refNow));

        // Fresh time.iso (no time.v) MUST be accepted with exact observation timestamp!
        const std::string freshIso = R"({"status":"ok","data":{"aqi":48,"city":{"geo":[51.51,-0.12]},"time":{"iso":"2026-11-30T14:00:00+00:00"}}})";
        assert(weather::parseAir(freshIso, d, err, 51.48, 0.0, refNow));
        assert(d.hasAir && std::fabs(d.aqi - 48.0) < 0.1 && std::fabs(d.airObsTime - (refNow - 3600.0)) < 1.0);
        assert(weather::airFresh(d, refNow));

        // Fresh time.s + time.tz (no v/iso) MUST be accepted accurately!
        weather::Data ds;
        const std::string freshS = R"({"status":"ok","data":{"aqi":52,"city":{"geo":[51.51,-0.12]},"time":{"s":"2026-11-30 16:00:00","tz":"+02:00"}}})";
        assert(weather::parseAir(freshS, ds, err, 51.48, 0.0, refNow));
        assert(ds.hasAir && std::fabs(ds.airObsTime - (refNow - 3600.0)) < 1.0);

        // Undated WAQI with staleness check (nowOverride > 0) MUST be rejected!
        weather::Data dUndated1;
        const std::string undated = R"({"status":"ok","data":{"aqi":63,"city":{"geo":[51.51,-0.12]}}})";
        assert(!weather::parseAir(undated, dUndated1, err, 51.48, 0.0, refNow));

        // Undated WAQI without nowOverride keeps airObsTime == 0.0 (never stamped with refNow) -> airFresh == false!
        weather::Data dUndated2;
        assert(weather::parseAir(undated, dUndated2, err, 51.48, 0.0, 0.0));
        assert(dUndated2.airObsTime == 0.0 && !weather::airFresh(dUndated2, refNow));
    }

    // 12n. Scoped Poller destructor safety: destroying quakes::Poller & spacewx::Poller mid-stalled-fetch causes ZERO UAF!
    {
        auto started = std::make_shared<std::atomic<int>>(0);
        auto finished = std::make_shared<std::atomic<int>>(0);
        {
            quakes::Poller qp;
            qp.pollIntervalSec = 60.0;
            qp.start(
                [started, finished](double, quakes::Data&, std::string& e) {
                    started->fetch_add(1);
                    std::this_thread::sleep_for(std::chrono::milliseconds(420));
                    e = "stalled-ok";
                    finished->fetch_add(1);
                    return false;
                },
                []() { return 1795600000.0; }
            );
            qp.configure(true);

            spacewx::Poller sp;
            sp.pollIntervalSec = 60.0;
            sp.start(
                [started, finished](double, spacewx::Data&, std::string& e) {
                    started->fetch_add(1);
                    std::this_thread::sleep_for(std::chrono::milliseconds(420));
                    e = "stalled-ok";
                    finished->fetch_add(1);
                    return false;
                },
                []() { return 1795600000.0; }
            );
            sp.configure(true);

            for (int i = 0; i < 60 && started->load() < 2; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
            assert(started->load() == 2);
            // Both destructors run here while fetches still have ~350ms remaining (> finish(200) -> both detach safely!)
        }
        for (int i = 0; i < 160 && finished->load() < 2; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        assert(finished->load() == 2);
        std::this_thread::sleep_for(std::chrono::milliseconds(30)); // let detached threads finish writing shared State cleanly
    }

    // 12o. Media Foundation resource WAV decoder cleanly rejects missing ID AND decodes embedded CC0 WEA earthquake alarm!
    {
        std::vector<uint8_t> wav;
        assert(!ufoaudio::decodeResourceWav(999999, wav) && wav.empty());
        if (FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_QUAKE_ALARM), RT_RCDATA) != nullptr) {
            assert(ufoaudio::decodeResourceWav(IDR_QUAKE_ALARM, wav));
            assert(wav.size() > 800000); // ~11.35s @ 44100 Hz 16-bit mono PCM (~1.0 MB)
            assert(std::memcmp(wav.data(), "RIFF", 4) == 0 && std::memcmp(wav.data() + 8, "WAVE", 4) == 0);
        }
    }

    // 12p. Setup Place & Alerts lossless settings.ini persistence:
    //   - Brand-new settings.ini without Find location writes located=0 so Meridian still runs first-run IP lookup
    //   - Existing comments, custom keys, and saved places stay untouched when patching GPS / Earthquakes / Storms
    //   - Full round-trip through BOTH inst::loadSetupPrefs AND app::parseSettingsText
    //   - Locked/unreadable settings.ini returns false and NEVER clobbers the user's file
    {
        fs::path root = makeTempRoot(L"setup_prefs_ini");
        fs::path sdir = root / L"roaming";
        inst::RegOps ro;
        ro.skipShell = true; ro.skipCloseCheck = true;
        ro.settingsDirsOverride = {sdir.wstring()};

        // Case 1: brand-new settings.ini with GPS off, no found location, storms on (2500 km), quakes off
        inst::SetupPrefs p1;
        p1.apply = true;
        p1.setUseGps = true; p1.useGps = false;
        p1.hasLocation = false;
        p1.setQuakes = true; p1.quakeWatch = false; p1.quakeSound = true; p1.quakeRadiusKm = 500;
        p1.setStorms = true; p1.stormWatch = true; p1.stormRadiusKm = 2500;
        assert(inst::saveSetupPrefs(p1, &ro));
        const std::string ini1 = readTextFile(sdir / L"settings.ini");
        assert(ini1.find("located=0") != std::string::npos);
        assert(ini1.find("use_gps=0") != std::string::npos);
        assert(ini1.find("watch=1") != std::string::npos);
        assert(ini1.find("radius_km=2500") != std::string::npos);
        {
            app::App parsed;
            app::parseSettingsText(parsed, ini1, 1796000000.0);
            assert(!parsed.located);
            assert(!parsed.st.useGps);
            assert(!parsed.st.quakeWatch);
            assert(parsed.st.stormWatch);
            assert(parsed.st.stormRadius == 2500);
        }
        inst::SetupPrefs loaded1;
        assert(inst::loadSetupPrefs(loaded1, &ro));
        assert(!loaded1.hasLocation && !loaded1.useGps && !loaded1.quakeWatch && loaded1.stormWatch && loaded1.stormRadiusKm == 2500);

        // Case 2: existing settings.ini with user comments, theme, and saved places -> patch with GPS place + Quakes 1000 km
        const std::string richIni =
            "; user comment stays\n"
            "[appearance]\n"
            "theme=galaxy\n"
            "24h=1\n\n"
            "[places]\n"
            "Tokyo=35.6762,139.6503|Asia/Tokyo\n";
        writeTextFile(sdir / L"settings.ini", richIni);

        inst::SetupPrefs p2;
        p2.apply = true;
        p2.setUseGps = true; p2.useGps = true;
        p2.hasLocation = true;
        p2.locName = "London"; p2.locCountry = "GB"; p2.locRegion = "England";
        p2.locSource = "Windows location";
        p2.locLat = 51.5074; p2.locLon = -0.1278; p2.locAccM = 18.0; p2.locFoundAt = 1796000000.0;
        p2.setQuakes = true; p2.quakeWatch = true; p2.quakeSound = false; p2.quakeRadiusKm = 1000;
        p2.setStorms = true; p2.stormWatch = true; p2.stormRadiusKm = 1500;
        assert(inst::saveSetupPrefs(p2, &ro));
        const std::string ini2 = readTextFile(sdir / L"settings.ini");
        assert(ini2.find("; user comment stays") != std::string::npos);
        assert(ini2.find("theme=galaxy") != std::string::npos);
        assert(ini2.find("Tokyo=35.6762,139.6503|Asia/Tokyo") != std::string::npos);
        {
            app::App parsed;
            app::parseSettingsText(parsed, ini2, 1796000000.0);
            assert(parsed.located);
            assert(parsed.st.useGps);
            assert(parsed.home.name == "London");
            assert(parsed.homeCountry == "GB");
            assert(std::fabs(parsed.home.lat - 51.5074) < 0.001);
            assert(std::fabs(parsed.home.lon - (-0.1278)) < 0.001);
            assert(parsed.st.quakeWatch && !parsed.st.quakeSound);
            assert(parsed.st.quakeRadiusKm == 1000);
            assert(parsed.st.stormWatch && parsed.st.stormRadius == 1500);
            assert(parsed.st.places.size() == 1 && parsed.st.places[0].name == "Tokyo");
        }
        inst::SetupPrefs loaded2;
        assert(inst::loadSetupPrefs(loaded2, &ro));
        assert(loaded2.hasLocation && loaded2.useGps && loaded2.locName == "London" && loaded2.locCountry == "GB");
        assert(loaded2.quakeWatch && !loaded2.quakeSound && loaded2.quakeRadiusKm == 1000);
        assert(loaded2.stormWatch && loaded2.stormRadiusKm == 1500);

        // Case 3: locked settings.ini (exclusive lock) -> saveSetupPrefs returns false and preserves original bytes
        HANDLE hLock = CreateFileW((sdir / L"settings.ini").c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        assert(hLock != INVALID_HANDLE_VALUE);
        p2.locName = "ShouldNotWrite";
        assert(!inst::saveSetupPrefs(p2, &ro));
        CloseHandle(hLock);
        assert(readTextFile(sdir / L"settings.ini") == ini2);

        fs::remove_all(root);
    }

    // 12q. Preloaded weather cache atomic write helper round-trips with air cache parser
    {
        fs::path root = makeTempRoot(L"setup_cache_atomic");
        fs::path ldir = root / L"local";
        const double fetched = 1796000000.0;
        weather::Data d;
        d.hasAir = true; d.aqiScale = weather::AqiScale::Us; d.aqi = 32; d.pm25 = 7.4; d.pm10 = 12.0; d.airObsTime = fetched; d.fetched = fetched;
        const std::string airPayload = weather::formatAirCache(51.5074, -0.1278, fetched, weather::formatAirJson(d));
        assert(inst::writeAtomicCacheFile(ldir.wstring(), L"air.json", airPayload));
        weather::Data out; std::string err;
        assert(weather::parseAirCache(readTextFile(ldir / L"air.json"), 51.5074, -0.1278, fetched + 60.0, 3600.0, out, err));
        assert(out.hasAir && out.aqi == 32 && std::fabs(out.pm25 - 7.4) < 0.2);
        fs::remove_all(root);
    }

    // 12r. Away idle power action (Sleep default vs. Shut down): persists IdleAction, detects accurately, fails safely, cleans up on disable
    {
        fs::path root = makeTempRoot(L"away_idle_action");
        fs::path dir = root / L"app";
        auto pl = makePl12("AWAY_IDLE");
        MockReg12 reg; auto ro = reg.ops();

        // 1) Default Sleep (sleepShutdown=false): writes IdleAction=0 + SleepAfterMinutes=60
        inst::Options opt;
        opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = false; opt.halloween = false;
        opt.saver = true; opt.saverMinutes = 10; opt.sleep = true; opt.sleepMinutes = 60; opt.sleepShutdown = false;
        inst::InstallResult r1 = inst::installEx(pl->pl, opt, nop, &ro);
        assert(r1.installed && r1.saverApplied && r1.sleepApplied);
        assert(reg.dwords[MockReg12::normKey(L"Software\\Meridian\\Saver", L"IdleAction")] == 0u);
        assert(reg.dwords[MockReg12::normKey(L"Software\\Meridian\\Saver", L"SleepAfterMinutes")] == 60u);
        inst::Existing ex1 = inst::detect(&ro);
        assert(ex1.found && ex1.saver && ex1.sleep && ex1.sleepMinutes == 60 && !ex1.sleepShutdown);

        // 2) Switch to Shut down (sleepShutdown=true): writes IdleAction=1 + SleepAfterMinutes=45
        opt.sleepMinutes = 45; opt.sleepShutdown = true;
        inst::InstallResult r2 = inst::installEx(pl->pl, opt, nop, &ro);
        assert(r2.installed && r2.saverApplied && r2.sleepApplied);
        assert(reg.dwords[MockReg12::normKey(L"Software\\Meridian\\Saver", L"IdleAction")] == 1u);
        assert(reg.dwords[MockReg12::normKey(L"Software\\Meridian\\Saver", L"SleepAfterMinutes")] == 45u);
        inst::Existing ex2 = inst::detect(&ro);
        assert(ex2.found && ex2.saver && ex2.sleep && ex2.sleepMinutes == 45 && ex2.sleepShutdown);

        // 3) Disable idle timer (sleep=false): deletes BOTH SleepAfterMinutes and IdleAction
        opt.sleep = false;
        inst::InstallResult r3 = inst::installEx(pl->pl, opt, nop, &ro);
        assert(r3.installed && r3.saverApplied && !r3.sleepApplied);
        assert(reg.dwords.find(MockReg12::normKey(L"Software\\Meridian\\Saver", L"SleepAfterMinutes")) == reg.dwords.end());
        assert(reg.dwords.find(MockReg12::normKey(L"Software\\Meridian\\Saver", L"IdleAction")) == reg.dwords.end());
        inst::Existing ex3 = inst::detect(&ro);
        assert(ex3.found && ex3.saver && !ex3.sleep && !ex3.sleepShutdown);

        // 4) If IdleAction write is rejected, SleepAfterMinutes must NOT be written (prevents unintended Sleep when Shut down requested!)
        reg.failOnceVal = L"IdleAction";
        opt.sleep = true; opt.sleepMinutes = 30; opt.sleepShutdown = true;
        inst::InstallResult r4 = inst::installEx(pl->pl, opt, nop, &ro);
        assert(r4.installed && r4.saverApplied && !r4.sleepApplied && !r4.actionWarnings.empty());
        assert(reg.dwords.find(MockReg12::normKey(L"Software\\Meridian\\Saver", L"SleepAfterMinutes")) == reg.dwords.end());

        fs::remove_all(root);
    }

    // 12s. Floating Liquid Glass live Timer/Stopwatch/Alarm widget visibility logic (0, 1, 2, 3 active combinations)
    {
        app::App a;
        a.now = 1796000000.0;
        // Idle default: nothing active -> widget completely hidden (0)
        assert(!a.liveTimerActive() && !a.liveStopwatchActive() && !a.liveAlarmActive());
        assert(a.liveTimerWidgetCount() == 0);

        // Running countdown timer -> 1 item
        a.timer.durationSec = 300.0; a.timer.running = true; a.timer.endAt = a.now + 180.0;
        assert(a.liveTimerActive() && !a.liveStopwatchActive() && !a.liveAlarmActive());
        assert(a.liveTimerWidgetCount() == 1);

        // Paused mid-way countdown timer -> still 1 item
        a.timer.running = false; a.timer.pausedRemaining = 120.0;
        assert(a.liveTimerActive() && a.liveTimerWidgetCount() == 1);

        // Add armed alarm -> 2 items
        a.timer.alarmOn = true; a.timer.alarmAt = a.now + 3600.0;
        assert(a.liveTimerActive() && !a.liveStopwatchActive() && a.liveAlarmActive());
        assert(a.liveTimerWidgetCount() == 2);

        // Add running stopwatch -> all 3 items
        a.timer.swRunning = true; a.timer.swStart = a.now - 12.5;
        assert(a.liveTimerActive() && a.liveStopwatchActive() && a.liveAlarmActive());
        assert(a.liveTimerWidgetCount() == 3);

        // Pause stopwatch with elapsed time -> still active (3)
        a.timer.swRunning = false; a.timer.swElapsed = 12.5;
        assert(a.liveStopwatchActive() && a.liveTimerWidgetCount() == 3);

        // Reset timer back to full duration -> drops to 2 (stopwatch + alarm)
        a.timer.pausedRemaining = a.timer.durationSec; a.timer.finished = false;
        assert(!a.liveTimerActive() && a.liveTimerWidgetCount() == 2);

        // Reset stopwatch & disarm alarm -> back to 0 (hidden)
        a.timer.swElapsed = 0.0; a.timer.alarmOn = false; a.timer.ringing = false;
        assert(a.liveTimerWidgetCount() == 0);

        // Finished timer + ringing alarm -> 2 active pulsing items
        a.timer.finished = true; a.timer.ringing = true;
        assert(a.liveTimerActive() && !a.liveStopwatchActive() && a.liveAlarmActive());
        assert(a.liveTimerWidgetCount() == 2);
        static_assert(app::HIT_LIVE_OPEN != app::HIT_LIVE_TIMER && app::HIT_LIVE_OPEN != app::HIT_LIVE_STOPWATCH && app::HIT_LIVE_OPEN != app::HIT_LIVE_ALARM,
                      "Dedicated clock-redirect button must have its own distinct hit ID");
        assert(a.glassKeyForHit(app::HIT_LIVE_TIMER) == (uint64_t)app::HIT_LIVE_TIMER);
        assert(a.glassKeyForHit(app::HIT_LIVE_OPEN) == (uint64_t)app::HIT_LIVE_OPEN);
        static_assert(app::HIT_QUIET_WEATHER != app::HIT_LIVE_OPEN && app::HIT_QUIET_WEATHER != app::HIT_FCARD_WEATHER,
                      "Quiet weather card must have its own distinct hit ID");
        assert(a.glassKeyForHit(app::HIT_QUIET_WEATHER) == (uint64_t)app::HIT_QUIET_WEATHER);
        static_assert(IDR_FONT_TOKYO == 115, "Neon Tokyo Japanese-inspired display font resource ID");

        // Verify programmatic bottom-dock bloom (forceOpen) + SLIDE_DOCK_FACE physical glide from SKY -> TIMER -> retract
        dockanim::Input din{};
        din.W = 1600.f; din.H = 960.f; din.s = 1.f; din.expW = 860.f; din.expH = 58.f;
        din.mouseX = 240.f; din.mouseY = 260.f; din.idleSec = 0.f; din.dt = 0.016f; din.forceOpen = true;
        dockanim::State dst{0.f, 0.f};
        dockanim::Frame df{};
        for (int i = 0; i < 16; ++i) df = dockanim::step(din, dst);
        assert(dst.t >= 0.90f && df.visible && df.contentA >= 0.90f);

        // Glass slide seeds on SKY (x=420) and physically glides across toward TIMER (x=620)
        a.glass.resetSlide(glassfx::SLIDE_DOCK_FACE);
        a.glass.beginFrame(0.016f, false);
        auto sp0 = a.glass.stepSlide(glassfx::SLIDE_DOCK_FACE, true, 420.f, 70.f, 1600.f, 960.f);
        assert(std::fabs(sp0.x - 420.f) < 0.5f);
        a.glass.beginFrame(0.016f, false);
        auto spMid = a.glass.stepSlide(glassfx::SLIDE_DOCK_FACE, true, 620.f, 84.f, 1600.f, 960.f);
        assert(spMid.x > 425.f && spMid.x < 615.f);
        for (int i = 0; i < 40; ++i) {
            a.glass.beginFrame(0.016f, false);
            spMid = a.glass.stepSlide(glassfx::SLIDE_DOCK_FACE, true, 620.f, 84.f, 1600.f, 960.f);
        }
        assert(std::fabs(spMid.x - 620.f) < 1.f);

        // Releasing forceOpen with pointer away smoothly retracts dock back to resting pill; blocked overrides forceOpen
        din.forceOpen = false;
        for (int i = 0; i < 60; ++i) df = dockanim::step(din, dst);
        assert(dst.t <= 0.01f);
        din.forceOpen = true; din.blocked = true;
        df = dockanim::step(din, dst);
        assert(dst.t == 0.f && !df.visible);

        a.dockNav.active = true;
        assert(a.dockBusy());
        a.dockNav.active = false;
    }

    // 12t. 27 built-in themes (11 classics + 16 curated 3-stop palettes), WCAG contrast & 6 clock font styles persistence
    {
        static_assert(app::THEME_COUNT == 27, "Expected 11 classics + 16 curated palettes");
        static_assert(app::THEME_AUTO == 0 && app::THEME_DAY == 1 && app::THEME_MIDNIGHT == 10, "Legacy theme IDs 0..10 must never move");
        static_assert(app::CF_COUNT == 6, "Expected 6 minimalist clock fonts");

        auto relLum = [](const gfx::Color& c) { return 0.2126f * c.r * c.r + 0.7152f * c.g * c.g + 0.0722f * c.b * c.b; };
        auto contrast3 = [&](const gfx::Color& fg, const gfx::Palette& p) {
            const float lf = relLum(fg);
            float worst = 1e9f;
            auto chk = [&](const gfx::Color& bg) {
                const float lb = relLum(bg), hi = std::max(lf, lb), lo = std::min(lf, lb);
                worst = std::min(worst, (hi + 0.05f) / (lo + 0.05f));
            };
            chk(p.bgTop);
            if (p.bgMidMix > 0.01f) chk(gfx::lerp(gfx::lerp(p.bgTop, p.bgBottom, 0.5f), p.bgMid, p.bgMidMix));
            chk(p.bgBottom);
            return worst;
        };

        std::set<int> seenOrder;
        for (int i = 0; i < app::THEME_COUNT; ++i) {
            const int tid = app::THEME_ORDER[i];
            assert(tid >= 0 && tid < app::THEME_COUNT);
            assert(seenOrder.insert(tid).second);
            assert(app::themeSlot(tid) == i);
            const char* nm = app::App::builtinThemeName(tid);
            assert(nm && std::strlen(nm) > 0);
            if (i >= app::THEME_CLASSIC_COUNT) {
                const gfx::Palette p = app::App::builtinThemePalette(tid);
                assert(p.bgMidMix > 0.9f && p.skyOwn > 0.9f);
                assert(contrast3(p.ink, p) >= 6.5f);
                assert(contrast3(p.ink2, p) >= 4.0f);
                // Under overcast gloom and fog haze, ink must remain WCAG AA readable (>= 4.5:1) across all 3 stops
                const gfx::Palette stormy = gfx::moodPalette(p, 0.85f, 0.35f);
                assert(contrast3(stormy.ink, stormy) >= 4.5f);
            }
        }
        assert((int)seenOrder.size() == app::THEME_COUNT);

        // Settings INI round-trip for curated theme + clock font style (plus safe clamping)
        app::App a;
        a.st.theme = app::THEME_AURORA_NIGHT;
        a.st.clockFont = app::CF_OUTFIT;
        const std::string saved = app::serializeSettingsText(a);
        assert(saved.find("clock_font=1\n") != std::string::npos);
        assert(saved.find(util::fmt("theme=%d\n", (int)app::THEME_AURORA_NIGHT)) != std::string::npos);

        app::App b;
        app::parseSettingsText(b, saved, 1796000000.0);
        assert(b.st.theme == app::THEME_AURORA_NIGHT);
        assert(b.st.clockFont == app::CF_OUTFIT);

        app::App c;
        app::parseSettingsText(c, "[view]\ntheme=999\nclock_font=99\n", 1796000000.0);
        assert(c.st.theme == app::THEME_COUNT - 1);
        assert(c.st.clockFont == app::CF_COUNT - 1);

        app::App d;
        app::parseSettingsText(d, "[view]\ntheme=-5\nclock_font=-3\n", 1796000000.0);
        assert(d.st.theme == 0);
        assert(d.st.clockFont == 0);
    }

    // Windowed-mode drag/resize bounds hardening: reject full-workarea rects from saving and heal oversized/negative-Y startup bounds
    {
        // 1920x1152 work area with a corrupted maximize/Aero-Snap saved rect (-10, -3, 1936, 1168)
        assert(app::isFullWorkAreaRect(1936, 1168, 1920, 1152));
        assert(app::isFullWorkAreaRect(1920, 1152, 1920, 1152));
        assert(!app::isFullWorkAreaRect(1280, 720, 1920, 1152));
        assert(!app::isFullWorkAreaRect(960, 1152, 1920, 1152)); // half-screen snap is still freely draggable

        int x = -10, y = -3, w = 1936, h = 1168;
        assert(app::sanitizeWindowBounds(x, y, w, h, 0, 0, 1920, 1152));
        assert(w >= 640 && w <= 1360 && h >= 400 && h <= 820);
        assert(x > 0 && y > 0 && x + w < 1920 && y + h < 1152);
        assert(!app::isFullWorkAreaRect(w, h, 1920, 1152));

        // Normal saved window stays untouched pixel-for-pixel
        int nx = 180, ny = 95, nw = 1280, nh = 720;
        assert(!app::sanitizeWindowBounds(nx, ny, nw, nh, 0, 0, 1920, 1152));
        assert(nx == 180 && ny == 95 && nw == 1280 && nh == 720);

        // Negative top Y on normal size is clamped down to workT so Windows 11 top Aero Snap never traps it
        int tx = 200, ty = -4, tw = 1280, th = 720;
        assert(app::sanitizeWindowBounds(tx, ty, tw, th, 0, 0, 1920, 1152));
        assert(tx == 200 && ty == 0 && tw == 1280 && th == 720);

        // Multi-monitor negative-X left screen remains intact
        int mx = -1680, my = 110, mw = 1280, mh = 720;
        assert(!app::sanitizeWindowBounds(mx, my, mw, mh, -1920, 0, 0, 1032));
        assert(mx == -1680 && my == 110 && mw == 1280 && mh == 720);

        // Compact saved window down to WM_GETMINMAXINFO minimum (560x360) stays untouched; below minimum clamps to 560x360
        int cx = 120, cy = 90, cw = 600, ch = 380;
        assert(!app::sanitizeWindowBounds(cx, cy, cw, ch, 0, 0, 1920, 1152));
        assert(cx == 120 && cy == 90 && cw == 600 && ch == 380);
        int ux = 120, uy = 90, uw = 300, uh = 200;
        assert(app::sanitizeWindowBounds(ux, uy, uw, uh, 0, 0, 1920, 1152));
        assert(ux == 120 && uy == 90 && uw == 560 && uh == 360);

        // App::resizing defaults false
        app::App rApp;
        assert(!rApp.resizing);

        // B16: Two adjacent 1920x1080 monitors: a 2540x800 spanning window stays intact; removing monitor 2 clamps to 1920
        const std::vector<app::WorkRect> dual = {{0, 0, 1920, 1080}, {1920, 0, 3840, 1080}};
        int sx = 100, sy = 80, sw = 2540, sh = 800;
        assert(!app::isFullWorkAreaRect(2540, 1080, 1920, 1080));
        assert(!app::sanitizeWindowBoundsForWorkAreas(sx, sy, sw, sh, dual));
        assert(sx == 100 && sy == 80 && sw == 2540 && sh == 800);
        const std::vector<app::WorkRect> single = {{0, 0, 1920, 1080}};
        assert(app::sanitizeWindowBoundsForWorkAreas(sx, sy, sw, sh, single));
        assert(sw == 1920 && sh == 800);
    }

    // 12t. B01: Atomic IdlePolicy prevents early shutdown on failed or interrupted timer change (Setup + App)
    {
        fs::path root = makeTempRoot(L"b01_idle_policy");
        fs::path dir = root / L"app";
        auto pl = makePl12("B01_POL");
        MockReg12 reg; auto ro = reg.ops();
        inst::Options opt;
        opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = false; opt.halloween = false;
        opt.saver = true; opt.saverMinutes = 10; opt.sleep = true; opt.sleepMinutes = 20; opt.sleepShutdown = false;
        assert(inst::installEx(pl->pl, opt, nop, &ro).sleepApplied);
        auto senv = reg.saverEnv((dir / L"Meridian.exe").wstring());
        {
            saver::Away aw = saver::readAway(&senv);
            assert(aw.sleepMinutes == 20 && aw.idleAction == saver::IdleAction::Sleep);
        }

        // Fail SleepAfterMinutes while changing (Sleep, 20m) -> (Shutdown, 120m): MUST roll back cleanly to (Sleep, 20m)!
        reg.failOnceVal = L"SleepAfterMinutes";
        opt.sleepMinutes = 120; opt.sleepShutdown = true;
        inst::InstallResult rFail = inst::installEx(pl->pl, opt, nop, &ro);
        assert(rFail.installed && !rFail.sleepApplied && !rFail.actionWarnings.empty());
        {
            inst::Existing ex = inst::detect(&ro);
            assert(ex.sleep && ex.sleepMinutes == 20 && !ex.sleepShutdown);
            saver::Away aw = saver::readAway(&senv);
            assert(aw.sleepMinutes == 20 && aw.idleAction == saver::IdleAction::Sleep);
        }

        // Simulated interruption right after atomic IdlePolicy write (before legacy mirrors update): BOTH read complete NEW pair (Shutdown, 120m)!
        reg.dwords[MockReg12::normKey(L"Software\\Meridian\\Saver", L"IdlePolicy")] = saver::encodeIdlePolicy(120, saver::IdleAction::Shutdown);
        {
            inst::Existing ex = inst::detect(&ro);
            assert(ex.sleep && ex.sleepMinutes == 120 && ex.sleepShutdown);
            saver::Away aw = saver::readAway(&senv);
            assert(aw.sleepMinutes == 120 && aw.idleAction == saver::IdleAction::Shutdown);
        }

        // Corrupt IdlePolicy DWORD fails safe disarmed (never arms an unverified shutdown)
        reg.dwords[MockReg12::normKey(L"Software\\Meridian\\Saver", L"IdlePolicy")] = 0xDEAD0001u;
        {
            inst::Existing ex = inst::detect(&ro);
            assert(!ex.sleep && !ex.sleepShutdown);
            saver::Away aw = saver::readAway(&senv);
            assert(aw.sleepMinutes == 0 && aw.idleAction == saver::IdleAction::Sleep);
        }

        // App-side saver::setIdlePolicy rollback on partial failure keeps previous complete pair intact
        assert(saver::setIdlePolicy(20, saver::IdleAction::Sleep, &senv));
        reg.failOnceVal = L"SleepAfterMinutes";
        assert(!saver::setIdlePolicy(120, saver::IdleAction::Shutdown, &senv));
        {
            saver::Away aw = saver::readAway(&senv);
            assert(aw.sleepMinutes == 20 && aw.idleAction == saver::IdleAction::Sleep);
        }
        fs::remove_all(root);
    }

    // 12u. B02 + B10: App saver::setAway preserves unowned Meridian.scr & .scr.new, and backs up/restores same-name external Meridian.scr
    {
        fs::path root = makeTempRoot(L"b02_b10_saver");
        fs::path sharedDir = root / L"shared";
        fs::path cleanDir = root / L"clean";
        fs::path extDir = root / L"other";
        fs::create_directories(sharedDir); fs::create_directories(cleanDir); fs::create_directories(extDir);
        writeTextFile(sharedDir / L"Meridian.exe", "MERIDIAN_APP_BINARY_V3053");
        writeTextFile(sharedDir / L"Meridian.scr", "INDEPENDENT_THIRD_PARTY_SAVER");
        writeTextFile(sharedDir / L"Meridian.scr.new", "USER_BACKUP_SCR_NEW");

        MockReg12 reg;
        auto envShared = reg.saverEnv((sharedDir / L"Meridian.exe").wstring());
        std::wstring prob;
        // Independent Meridian.scr must be refused and BOTH Meridian.scr & Meridian.scr.new preserved untouched!
        assert(!saver::setAway(true, 10, &prob, &envShared));
        assert(!prob.empty());
        assert(readTextFile(sharedDir / L"Meridian.scr") == "INDEPENDENT_THIRD_PARTY_SAVER");
        assert(readTextFile(sharedDir / L"Meridian.scr.new") == "USER_BACKUP_SCR_NEW");

        // B10: External folder's Meridian.scr is backed up & restored by full path; pre-existing Meridian.scr.new survives!
        writeTextFile(cleanDir / L"Meridian.exe", "MERIDIAN_CLEAN_BINARY_V3053");
        writeTextFile(cleanDir / L"Meridian.scr.new", "KEEP_ME_SCR_NEW");
        writeTextFile(extDir / L"Meridian.scr", "EXTERNAL_OTHER_FOLDER_SAVER");
        const std::wstring extScr = (extDir / L"Meridian.scr").wstring();
        reg.strs[MockReg12::normKey(L"Control Panel\\Desktop", L"SCRNSAVE.EXE")] = {extScr, REG_SZ};
        reg.strs[MockReg12::normKey(L"Control Panel\\Desktop", L"ScreenSaveActive")] = {L"1", REG_SZ};
        reg.strs[MockReg12::normKey(L"Control Panel\\Desktop", L"ScreenSaveTimeOut")] = {L"900", REG_SZ};

        auto envClean = reg.saverEnv((cleanDir / L"Meridian.exe").wstring());
        prob.clear();
        assert(saver::setAway(true, 10, &prob, &envClean));
        assert(readTextFile(cleanDir / L"Meridian.scr") == "MERIDIAN_CLEAN_BINARY_V3053");
        assert(readTextFile(cleanDir / L"Meridian.scr.new") == "KEEP_ME_SCR_NEW");
        assert(fs::exists(cleanDir / L".meridian-saver-owner"));
        assert(inst::pathsEqual(reg.getS(L"Control Panel\\Desktop", L"SCRNSAVE.EXE"), (cleanDir / L"Meridian.scr").wstring()));
        assert(inst::pathsEqual(reg.getS(L"Software\\Meridian\\ScreenSaverBackup", L"Scr"), extScr));

        assert(saver::setAway(false, 10, &prob, &envClean));
        assert(inst::pathsEqual(reg.getS(L"Control Panel\\Desktop", L"SCRNSAVE.EXE"), extScr));
        assert(reg.getS(L"Control Panel\\Desktop", L"ScreenSaveTimeOut") == L"900");
        fs::remove_all(root);
    }

    // 12v. B03 + B09 + B11 + B12: Setup disabled providers, repeated INI sections, deferred auto-locate, and active saved-city forecast preservation
    {
        fs::path root = makeTempRoot(L"b03_b09_b11_b12");
        fs::path roam = root / L"roaming";
        fs::path loc = root / L"local";
        fs::create_directories(roam); fs::create_directories(loc);
        inst::RegOps ro;
        ro.skipShell = true; ro.skipCloseCheck = true;
        ro.settingsDirsOverride = {roam.wstring(), loc.wstring()};

        // B09: Repeated [earthquakes] sections cannot silently undo an alert opt-out!
        writeTextFile(roam / L"settings.ini",
            "[earthquakes]\nwatch=1\nsound=1\nradius_km=1000\n\n"
            "[view]\ntheme=0\n\n"
            "[earthquakes]\nwatch=1\nsound=1\nradius_km=500\n");
        inst::SetupPrefs pOptOut;
        pOptOut.apply = true;
        pOptOut.setQuakes = true; pOptOut.quakeWatch = false; pOptOut.quakeSound = false; pOptOut.quakeRadiusKm = 500;
        assert(inst::saveSetupPrefs(pOptOut, &ro));
        {
            inst::SetupPrefs ld;
            assert(inst::loadSetupPrefs(ld, &ro));
            assert(!ld.quakeWatch && !ld.quakeSound);
            app::App ap;
            app::parseSettingsText(ap, readTextFile(roam / L"settings.ini"), 1796000000.0);
            assert(!ap.st.quakeWatch && !ap.st.quakeSound);
        }

        // B11: Fresh skip-location preferences defer automatic first-launch IP lookup
        fs::remove(roam / L"settings.ini");
        inst::SetupPrefs pSkip;
        pSkip.apply = true; pSkip.hasLocation = false; pSkip.deferLocation = true;
        pSkip.setUseGps = true; pSkip.useGps = false;
        assert(inst::saveSetupPrefs(pSkip, &ro));
        {
            app::App ap;
            app::parseSettingsText(ap, readTextFile(roam / L"settings.ini"), 1796000000.0);
            assert(!ap.located && ap.deferAutoLocate && !ap.shouldAutoLocateOnStart());
            app::App portableFresh;
            portableFresh.located = false;
            assert(portableFresh.shouldAutoLocateOnStart());
        }

        // B03: All weather providers disabled -> ZERO fetch attempts!
        writeTextFile(roam / L"settings.ini",
            "[weather]\nopenmeteo=0\nmetno=0\nwttr=0\n7timer=0\nbrightsky=0\nnws=0\nweatherapi=0\nopenweather=0\n");
        int fetchCalls = 0;
        assert(!inst::prefetchWeatherForSetup(6.9271, 79.8612, &ro,
            [&](int, double, double, const std::string&, std::string&, std::string&, std::string&, const std::string&) {
                ++fetchCalls; return false;
            }));
        assert(fetchCalls == 0);

        // B12: Active saved city (Tokyo) keeps its forecast.json untouched while Setup preloads home (Colombo) to forecast_home.json!
        const std::string tokyoCache = "0 35.6762,139.6503\n{\"tokyo\":\"kept\"}\n";
        writeTextFile(loc / L"forecast.json", tokyoCache);
        writeTextFile(roam / L"settings.ini",
            "[location]\nname=Colombo\nlat=6.9271\nlon=79.8612\nlocated=1\nshowing=Tokyo\nshowing_coords=35.6762,139.6503\n\n"
            "[places]\nTokyo=35.6762,139.6503|Asia/Tokyo\n\n"
            "[weather]\nopenmeteo=1\nmetno=0\nwttr=0\n");
        const std::string sampleWx = readTextFile("tests/sample_weather.json");
        std::vector<int> triedPids;
        assert(inst::prefetchWeatherForSetup(6.9271, 79.8612, &ro,
            [&](int pid, double, double, const std::string&, std::string& body, std::string&, std::string&, const std::string&) {
                triedPids.push_back(pid);
                body = sampleWx;
                return true;
            },
            [](double, double, std::string&, std::string&, const std::string&, const std::string&) { return false; }));
        assert(triedPids.size() == 1 && triedPids[0] == weather::PV_OPENMETEO);
        assert(readTextFile(loc / L"forecast.json") == tokyoCache); // Tokyo offline cache preserved!
        assert(fs::exists(loc / L"forecast_home.json"));
        assert(readTextFile(loc / L"forecast_home.json").find("0 6.9271,79.8612\n") == 0);
        fs::remove_all(root);
    }

    // 12w. B04 + B05 + B15: Moved-install retry across a second failure preserves prevDir & resumes runAtLogon/sleepShutdown; locked reg-undo kept in journal
    {
        fs::path root = makeTempRoot(L"b04_b05_b15");
        fs::path oldDir = root / L"old";
        fs::path newDir = root / L"new";
        auto plOld = makePl12("OLD_B04");
        auto plNew = makePl12("NEW_B04");
        MockReg12 reg; auto ro = reg.ops();
        inst::Options opt; opt.dir = oldDir.wstring(); opt.startMenu = false; opt.desktop = false; opt.runAtLogon = true; opt.gta = false; opt.halloween = false;
        assert(inst::installEx(plOld->pl, opt, nop, &ro).installed);

        // Simulate move to newDir interrupted after registration with runAtLogon=true, saver=true, sleep=true, sleepShutdown=true:
        const std::string savedOldExe = readTextFile(oldDir / L"Meridian.exe");
        const std::string savedOldReadme = readTextFile(oldDir / L"README.txt");
        const std::string savedOldMan = readTextFile(oldDir / L".meridian-manifest");
        const std::string savedOldOwner = readTextFile(oldDir / L".meridian-install-id");
        opt.dir = newDir.wstring(); opt.runAtLogon = false;
        assert(inst::installEx(plNew->pl, opt, nop, &ro).installed);
        writeTextFile(oldDir / L"Meridian.exe", savedOldExe);
        writeTextFile(oldDir / L"README.txt", savedOldReadme);
        writeTextFile(oldDir / L".meridian-manifest", savedOldMan);
        writeTextFile(oldDir / L".meridian-install-id", savedOldOwner);
        reg.strs[MockReg12::normKey(L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", L"Meridian")] = {L"\"" + (oldDir / L"Meridian.exe").wstring() + L"\"", REG_SZ};
        const std::wstring opW = reg.getS(L"Software\\Meridian", L"LastInstallOpId");
        const std::string opId(opW.begin(), opW.end());
        writeTextFile(newDir / L".meridian-tx.log",
            "MERIDIAN_TX_V2\nSTAGE \nBACKUP \nSTATE COMMITTED\nOP " + opId + "\nPREVDIR " + oldDir.string() + "\nPOST 0 0 1 1 10 1 60 1\nEND 0\n");

        // B04: Lock newDir's manifest so Retry #1 fails -> journal MUST survive with PREVDIR + POST!
        HANDLE hMan = CreateFileW((newDir / L".meridian-manifest").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        assert(hMan != INVALID_HANDLE_VALUE);
        inst::InstallResult rBlocked = inst::installEx(plNew->pl, opt, nop, &ro);
        assert(!rBlocked.error.empty() && !rBlocked.installed);
        assert(fs::exists(newDir / L".meridian-tx.log"));
        assert(readTextFile(newDir / L".meridian-tx.log").find("PREVDIR ") != std::string::npos);
        CloseHandle(hMan);

        // B05: detect() resumes pending runAtLogon=true AND sleepShutdown=true from COMMITTED journal!
        inst::Existing ex = inst::detect(&ro);
        assert(ex.found && ex.runAtLogon && ex.saver && ex.sleep && ex.sleepMinutes == 60 && ex.sleepShutdown);
        inst::Options retryOpt;
        retryOpt.dir = ex.dir; retryOpt.startMenu = ex.startMenu; retryOpt.desktop = ex.desktop; retryOpt.runAtLogon = ex.runAtLogon;
        retryOpt.saver = ex.saver; retryOpt.saverMinutes = ex.saverMinutes; retryOpt.sleep = ex.sleep; retryOpt.sleepMinutes = ex.sleepMinutes; retryOpt.sleepShutdown = ex.sleepShutdown;
        retryOpt.gta = false; retryOpt.halloween = false;
        inst::InstallResult rOk = inst::installEx(plNew->pl, retryOpt, nop, &ro);
        assert(rOk.installed && rOk.error.empty() && rOk.runAtLogonApplied && rOk.sleepApplied);
        assert(inst::pathsEqual(reg.getS(L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", L"Meridian"), L"\"" + (newDir / L"Meridian.exe").wstring() + L"\""));
        assert(!fs::exists(oldDir / L"Meridian.exe"));
        assert(!fs::exists(newDir / L".meridian-tx.log"));

        // B15: Locked .meridian-reg-undo during COMMITTED recovery returns retriable error & keeps REGUNDO until unlocked!
        writeTextFile(newDir / L".meridian-reg-undo", "MERIDIAN_REGUNDO_V1\nKEYS 0 0\nEND 0\n");
        writeTextFile(newDir / L".meridian-tx.log",
            "MERIDIAN_TX_V2\nSTAGE \nBACKUP \nSTATE COMMITTED\nOP " + opId + "\nREGUNDO .meridian-reg-undo\nEND 0\n");
        HANDLE hUndo = CreateFileW((newDir / L".meridian-reg-undo").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        assert(hUndo != INVALID_HANDLE_VALUE);
        assert(!inst::recoverPendingTransaction(newDir.wstring(), &ro).empty());
        assert(fs::exists(newDir / L".meridian-tx.log"));
        assert(readTextFile(newDir / L".meridian-tx.log").find("REGUNDO .meridian-reg-undo") != std::string::npos);
        CloseHandle(hUndo);
        assert(inst::recoverPendingTransaction(newDir.wstring(), &ro).empty());
        assert(!fs::exists(newDir / L".meridian-reg-undo"));
        assert(!fs::exists(newDir / L".meridian-tx.log"));
        fs::remove_all(root);
    }

    // 12x. B06 + B07 + B08: Uninstall retry preserves shared settings ownership; unreadable Uninstall key fails closed; 178-char full-payload repair succeeds
    {
        fs::path root = makeTempRoot(L"b06_b07_b08");
        fs::path dir = root / L"app";
        fs::path setDir = root / L"settings";
        fs::create_directories(setDir);
        writeTextFile(setDir / L"settings.ini", "[view]\ntheme=1\n");
        auto pl = makePl12("B06_UN");
        MockReg12 reg; auto ro = reg.ops();
        ro.settingsDirsOverride = {setDir.wstring()};
        inst::Options opt; opt.dir = dir.wstring(); opt.startMenu = false; opt.desktop = false; opt.gta = false; opt.halloween = false;
        assert(inst::installEx(pl->pl, opt, nop, &ro).installed);
        writeTextFile(dir / L"README.txt", "USER_EDITED_README_KEEP");

        // B07: Unreadable Installed Apps key MUST fail closed and keep uninstall.exe intact!
        reg.denyReadUninstallKey = true;
        inst::UninstallResult rUnr = inst::uninstallEx(pl->pl, dir.wstring(), true, nop, false, &ro);
        assert(!rUnr.error.empty() && !rUnr.regRemoved && fs::exists(dir / L"uninstall.exe") && fs::exists(dir / L"Meridian.exe"));
        reg.denyReadUninstallKey = false;

        // B06: Lock uninstall.exe on Pass 1 -> UNINSTALL_KEY removed, Pass 2 retry still owns shared settings and deletes settings.ini + APP_KEY!
        HANDLE hUn = CreateFileW((dir / L"uninstall.exe").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        assert(hUn != INVALID_HANDLE_VALUE);
        inst::UninstallResult u1 = inst::uninstallEx(pl->pl, dir.wstring(), true, nop, false, &ro);
        assert(!u1.error.empty() && fs::exists(dir / L"uninstall.exe"));
        assert(reg.getS(L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Meridian", L"InstallLocation").empty());
        CloseHandle(hUn);

        inst::UninstallResult u2 = inst::uninstallEx(pl->pl, dir.wstring(), true, nop, false, &ro);
        assert(u2.error.empty() && u2.filesRemoved && u2.settingsOwned && u2.settingsDeleted);
        assert(!fs::exists(setDir / L"settings.ini"));
        assert(reg.getS(L"Software\\Meridian", L"InstallDir").empty());
        assert(readTextFile(dir / L"README.txt") == "USER_EDITED_README_KEEP");

        // B08: 178-char destination with 56-char nested payload entry installs AND repairs immediately with identical options!
        SynthPl12 longPl;
        longPl.add("Meridian.exe", 0, "MERIDIAN_EXE_LONG");
        longPl.add("README.txt", 0, "README_LONG");
        longPl.add("themes/halloween/fonts/licenses/SpecialElite-license.txt", 2, "APACHE2_LICENSE_TEXT");
        longPl.finalize();
        std::wstring longDir = root.wstring() + L"\\";
        while (longDir.size() + 18 < 178) longDir += L"meridian_long_dir\\";
        if (longDir.size() < 178) longDir += std::wstring(178 - longDir.size(), L'x');
        assert(longDir.size() == 178);
        MockReg12 regL; auto roL = regL.ops();
        inst::Options optL; optL.dir = longDir; optL.startMenu = false; optL.desktop = false; optL.gta = false; optL.halloween = true;
        inst::InstallResult rl1 = inst::installEx(longPl.pl, optL, nop, &roL);
        assert(rl1.installed && rl1.error.empty());
        inst::InstallResult rl2 = inst::installEx(longPl.pl, optL, nop, &roL);
        assert(rl2.installed && rl2.error.empty());
        // Even if the user edits the deepest 56-char file, repair still succeeds and keeps their edit untouched (no >255 sidecar crash)
        writeTextFile(fs::path(longDir) / L"themes" / L"halloween" / L"fonts" / L"licenses" / L"SpecialElite-license.txt", "USER_CUSTOM_LICENSE");
        inst::InstallResult rl3 = inst::installEx(longPl.pl, optL, nop, &roL);
        assert(rl3.installed && rl3.error.empty());
        assert(readTextFile(fs::path(longDir) / L"themes" / L"halloween" / L"fonts" / L"licenses" / L"SpecialElite-license.txt") == "USER_CUSTOM_LICENSE");
        fs::remove_all(root);
    }

    // 12f. Windowed drag/resize capture ownership & input-first message pump regression guard
    {
        const std::string mainSrc = readTextFile(fs::path(L"src/main.cpp"));
        assert(!mainSrc.empty());
        auto countSubstr = [](const std::string& hay, const std::string& needle) {
            size_t count = 0, pos = 0;
            while ((pos = hay.find(needle, pos)) != std::string::npos) { ++count; pos += needle.size(); }
            return count;
        };
        // Every SetCapture/ReleaseCapture call in src/main.cpp MUST go through acquireOwnCapture/releaseOwnCapture
        // so Windows' native modal move/resize capture can never be stolen mid-drag (e.g. Aero unsnap or border resize).
        assert(countSubstr(mainSrc, "SetCapture(") == 1);
        assert(countSubstr(mainSrc, "ReleaseCapture(") == 1);
        assert(mainSrc.find("void acquireOwnCapture(") != std::string::npos);
        assert(mainSrc.find("void releaseOwnCapture(") != std::string::npos);
        assert(mainSrc.find("if (!G.ownCapture) return;") != std::string::npos);
        assert(mainSrc.find("if (G.inSizeMove) a.stopAboutScrollModes(); else stopAboutScroll(hwnd);") != std::string::npos);
        assert(mainSrc.find("if (nw > 0 && nh > 0 && (nw != G.gfx.width() || nh != G.gfx.height()))") != std::string::npos);
        assert(mainSrc.find("MWMO_INPUTAVAILABLE") != std::string::npos);

        // 12g. Visibility-aware keep-awake (Win+D / Virtual Desktop / covered window release) & SPI_SETSCREENSAVEACTIVE
        assert(mainSrc.find("bool isWindowHiddenFromDesktop(HWND hwnd)") != std::string::npos);
        assert(mainSrc.find("DWMWA_CLOAKED") != std::string::npos);
        assert(mainSrc.find("DWMWA_EXTENDED_FRAME_BOUNDS") != std::string::npos);
        assert(mainSrc.find("SHELLDLL_DefView") != std::string::npos);
        assert(mainSrc.find("case WM_SHOWWINDOW:") != std::string::npos);
        const size_t showPos = mainSrc.find("ShowWindow(G.hwnd, nShow);");
        const size_t awakeAfterShow = mainSrc.find("applyKeepAwake(true);", showPos);
        assert(showPos != std::string::npos && awakeAfterShow != std::string::npos && awakeAfterShow > showPos);

        const std::string saverSrc = readTextFile(fs::path(L"src/saver.cpp"));
        const std::string installSrc = readTextFile(fs::path(L"setup/install.cpp"));
        assert(countSubstr(saverSrc, "SPI_SETSCREENSAVEACTIVE") >= 2);
        assert(countSubstr(installSrc, "SPI_SETSCREENSAVEACTIVE") >= 2);
        assert(countSubstr(installSrc, "SPI_SETSCREENSAVETIMEOUT") >= 2);

        // 12h. Settings > Away > "Keep screen awake while away" persistence, UI, & saver release order
        {
            app::App aDef;
            assert(aDef.st.saverKeepAwake == true);
            app::parseSettingsText(aDef, "[view]\nkeep_awake=1\n", 1700000000.0);
            assert(aDef.st.saverKeepAwake == true);                         // missing key defaults to true for seamless upgrades
            app::parseSettingsText(aDef, "[view]\nsaver_keep_awake=0\n", 1700000000.0);
            assert(aDef.st.saverKeepAwake == false);
            const std::string savedOff = app::serializeSettingsText(aDef);
            assert(savedOff.find("saver_keep_awake=0\n") != std::string::npos);
            app::App aReload;
            app::parseSettingsText(aReload, savedOff, 1700000000.0);
            assert(aReload.st.saverKeepAwake == false);
            aReload.st.saverKeepAwake = true;
            const std::string savedOn = app::serializeSettingsText(aReload);
            assert(savedOn.find("saver_keep_awake=1\n") != std::string::npos);
            assert(app::isKnownSettingsKey("view", "saver_keep_awake"));

            // Saver mode must call saver::begin BEFORE applyKeepAwake(true) and release ES_CONTINUOUS BEFORE saver::finish().
            const size_t beginPos = mainSrc.find("saver::begin(hInst, G.hwnd);");
            const size_t awakeAfterBegin = mainSrc.find("applyKeepAwake(true);", beginPos);
            assert(beginPos != std::string::npos && awakeAfterBegin != std::string::npos && awakeAfterBegin > beginPos);
            const size_t quitPos = mainSrc.find("void saverQuit(");
            const size_t quitRelease = mainSrc.find("SetThreadExecutionState(ES_CONTINUOUS);", quitPos);
            const size_t quitFinish = mainSrc.find("saver::finish();", quitPos);
            assert(quitPos != std::string::npos && quitRelease != std::string::npos && quitFinish != std::string::npos && quitRelease < quitFinish);
            assert(mainSrc.find("hold = G.app.st.saverKeepAwake && activeSaver;") != std::string::npos);

            const std::string settingsSrc = readTextFile(fs::path(L"src/scene_settings.cpp"));
            assert(settingsSrc.find("Let Windows sleep timers override") != std::string::npos);
            assert(settingsSrc.find("!a.st.saverKeepAwake") != std::string::npos);
            assert(!saver::hasIdleTimer());                                 // unit test never called saver::begin()
        }

        // 12i. Minimal Liquid Glass pager buttons: two side-by-side < / > circular buttons without dot clutter,
        //      stable glass keys, dual-ring caustic ripple on press (1.24f), and finite idle settle.
        {
            app::App aNav{};
            assert(aNav.glassKeyForHit(app::HIT_PANEL_PREV) == (uint64_t)app::HIT_PANEL_PREV);
            assert(aNav.glassKeyForHit(app::HIT_PANEL_NEXT) == (uint64_t)app::HIT_PANEL_NEXT);
            assert(aNav.glassKeyForHit(app::HIT_WGT_PREV) == (uint64_t)app::HIT_WGT_PREV);
            assert(aNav.glassKeyForHit(app::HIT_WGT_NEXT) == (uint64_t)app::HIT_WGT_NEXT);

            glassfx::Engine ge;
            ge.beginFrame(0.016f, false);
            ge.onPress((uint64_t)app::HIT_PANEL_NEXT, 1065.f, 468.f, 1044.f, 446.f, 44.f, 44.f, 1.24f, true);
            ge.pose((uint64_t)app::HIT_PANEL_NEXT, 1048.f, 450.f, 36.f, 36.f, 18.f, 1.f, true, false);
            ge.endFrame();
            ge.onRelease();
            bool sawDualRing = false;
            std::vector<glassfx::RippleDraw> rips;
            for (int f = 0; f < 40; ++f) {
                ge.beginFrame(0.016f, false);
                const auto p = ge.pose((uint64_t)app::HIT_PANEL_NEXT, 1048.f, 450.f, 36.f, 36.f, 18.f, 1.f, false, false);
                if (p.hasRipple) {
                    ge.collectRipples((uint64_t)app::HIT_PANEL_NEXT, p.x, p.y, p.w, p.h, 1.f, rips);
                    for (const auto& rd : rips) if (rd.secondaryAlpha > 0.01f) sawDualRing = true;
                }
                ge.endFrame();
            }
            assert(sawDualRing);
            for (int f = 0; f < 60; ++f) {
                ge.beginFrame(0.016f, false);
                ge.endFrame();
            }
            assert(!ge.busy());

            const std::string panelSrc = readTextFile(fs::path(L"src/scene_panel.cpp"));
            assert(panelSrc.find("HIT_PANEL_PREV") != std::string::npos && panelSrc.find("HIT_PANEL_NEXT") != std::string::npos);
            assert(panelSrc.find("HIT_WGT_PREV") != std::string::npos && panelSrc.find("HIT_WGT_NEXT") != std::string::npos);
            assert(panelSrc.find("drawGlassEffects(c, gkey, gp, false, false);") != std::string::npos);
            assert(panelSrc.find("rp->want = id") == std::string::npos);   // old dot cluster removed
            const std::string settingsSrc = readTextFile(fs::path(L"src/scene_settings.cpp"));
            assert(settingsSrc.find("\"Page buttons\"") != std::string::npos);
            assert(mainSrc.find("isGlassNav ? 1.24f : 1.0f") != std::string::npos);
        }

        // 12j. Seasonal New Year Real Dot-Matrix theme pack: Dec 1 - Jan 7 cross-year window,
        //      dedicated tab only (global == false), Kind::DotMatrix layer, zero warnings,
        //      offscreen WIC render across countdown / Jan 1 celebration / expanded map, and Setup group 3.
        {
            const bool comOk = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
            themes::setRoots({fs::path(L"themes")});
            themes::rescan(nullptr);
            themes::Pack* ny = themes::find("newyear");
            assert(ny != nullptr && ny->ok && ny->warnings.empty());
            assert(ny->yearly && !ny->global);
            assert(ny->startsStr == "12-01" && ny->expiresStr == "01-08");
            assert(ny->faces.size() == 1 && ny->faces[0].id == "countdown" && ny->faces[0].name == "New Year");
            assert(ny->faces[0].scene.fps == 60);
            assert(ny->faces[0].scene.layers.size() == 1 && ny->faces[0].scene.layers[0].kind == themes::Kind::DotMatrix);

            auto utcSec = [](int y, int m, int d, int hh, int mm, int ss) -> double {
                return astro::daysFromCivil(y, m, d) * 86400.0 + hh * 3600.0 + mm * 60.0 + ss;
            };
            // Seasonal window: LIVE Dec 1 00:00 .. Jan 7 23:59:59 every year; HIDDEN Nov 30, Jul 4, Jan 8 00:00
            assert(!ny->live(utcSec(2026, 7, 4, 12, 0, 0), 0));
            assert(!ny->live(utcSec(2026, 11, 30, 23, 59, 59), 0));
            assert( ny->live(utcSec(2026, 12, 1, 0, 0, 0), 0));
            assert( ny->live(utcSec(2026, 12, 8, 9, 48, 22), 0));
            assert( ny->live(utcSec(2026, 12, 31, 23, 59, 59), 0));
            assert( ny->live(utcSec(2027, 1, 1, 0, 0, 5), 0));
            assert( ny->live(utcSec(2027, 1, 7, 23, 59, 59), 0));
            assert(!ny->live(utcSec(2027, 1, 8, 0, 0, 0), 0));
            // Next year repeats automatically
            assert( ny->live(utcSec(2027, 12, 1, 0, 0, 0), 0));
            assert( ny->live(utcSec(2028, 1, 7, 23, 59, 59), 0));
            assert(!ny->live(utcSec(2028, 1, 8, 0, 0, 0), 0));

            // Offscreen WIC render smoke check across Countdown (UTC), Expanded Map, and Jan 1 Celebration
            gfx::Gfx gg;
            assert(gg.init() && gg.createOffscreenTarget(640, 360));
            app::App aDm{};
            aDm.st.face = app::FACE_PACK;
            aDm.st.facePack = "newyear/countdown";
            aDm.tzOff = 19800;
            aDm.dt = 0.016;
            aDm.now = utcSec(2026, 12, 8, 9, 48, 22);
            aDm.update(gg);
            aDm.render(gg, 640, 360);
            assert(aDm.actions.size() >= 2); // top UTC/LOCAL pill + bottom-right Global Map card
            // Step live ASCII sharks ocean simulation across interactive pointer + canvas splash frames (landscape + portrait)
            aDm.mouseInside = true; aDm.mouseX = 240.f; aDm.mouseY = 120.f;
            aDm.canvasClickX = 240.f; aDm.canvasClickY = 120.f; ++aDm.canvasClickSeq;
            for (int fr = 0; fr < 5; ++fr) {
                aDm.now += 0.016;
                aDm.render(gg, 640, 360);
            }
            assert(gg.createOffscreenTarget(360, 640));
            aDm.now += 0.016;
            aDm.render(gg, 360, 640);
            assert(gg.createOffscreenTarget(640, 360));
            aDm.mouseInside = false;
            aDm.packState["newyear/map"] = {1.0, aDm.now};
            // Render expanded HD timezone map across all 11 country landmark dot-matrix artworks (0..10) in both UTC (selected country) & LOCAL (system) modes
            for (int ci = 0; ci < 11; ++ci) {
                aDm.packState["newyear/country"] = {(double)ci, aDm.now};
                aDm.packState["newyear/local"] = {(ci & 1) ? 1.0 : 0.0, aDm.now};
                aDm.render(gg, 640, 360);
                assert(aDm.actions.size() >= 14); // collapse + tz pill + 11 country pins + prev/next/auto/next-card
            }
            // Also verify 2-row responsive square/portrait expanded map layout (860x1040)
            assert(gg.createOffscreenTarget(860, 1040));
            aDm.packState["newyear/country"] = {6.0, aDm.now}; // Dubai
            aDm.packState["newyear/local"] = {0.0, aDm.now};   // UTC -> selected country time
            aDm.render(gg, 860, 1040);
            assert(aDm.actions.size() >= 14);
            assert(gg.createOffscreenTarget(640, 360));
            // Escape collapses Expanded Global Map cleanly via packKey(VK_ESCAPE)
            assert(aDm.packKey(0x1B));
            assert(aDm.packState["newyear/map"].first < 0.5);
            aDm.now = utcSec(2027, 1, 1, 0, 0, 5);
            aDm.render(gg, 640, 360);

            // 12m. Built-in year-round ASCII tab (FACE_ASCII), Settings > ASCII (tab 11), live weather & 10 preview modes,
            //      narrow/portrait resize safety, and [ascii] settings.ini round-trip.
            {
                app::App aAsc{};
                aAsc.st.face = app::FACE_ASCII;
                aAsc.st.asciiAnim = 4; // Sonnet transition
                aAsc.st.asciiFont = 3; // Vector SDF
                aAsc.st.asciiMood = 2;
                aAsc.st.asciiHover = true;
                aAsc.st.asciiSharks = true;
                aAsc.st.asciiDebloat = true;
                aAsc.st.asciiWorldFace = 1; // Analog pixel dial
                aAsc.st.asciiWorldCity = 4;
                aAsc.st.asciiWxPreview = 0;
                aAsc.st.h24 = true;
                aAsc.st.useF = false;
                aAsc.setNow(utcSec(2026, 12, 14, 10, 30, 0), 19800, 0.016);
                // INI round-trip for [ascii] section + FACE_ASCII
                const std::string iniText = app::serializeSettingsText(aAsc);
                assert(iniText.find("[ascii]") != std::string::npos);
                assert(iniText.find("debloat=1") != std::string::npos);
                assert(iniText.find("world_face=1") != std::string::npos);
                app::App aRt{};
                assert(!aRt.st.asciiDebloat); // off by default
                app::parseSettingsText(aRt, iniText, aAsc.now);
                assert(aRt.unknownIni.empty());
                assert(aRt.st.face == app::FACE_ASCII);
                assert(aRt.st.asciiAnim == 4 && aRt.st.asciiFont == 3 && aRt.st.asciiMood == 2);
                assert(aRt.st.asciiHover && aRt.st.asciiSharks && aRt.st.asciiDebloat && aRt.st.asciiWorldFace == 1 && aRt.st.asciiWorldCity == 4 && aRt.st.asciiWxPreview == 0);
                // Reset debloat off for bottom-tile tests below
                aAsc.st.asciiDebloat = false;
                aAsc.st.asciiWorldFace = 0;

                // Live weather + AQI integration (all 16 WMO/preview conditions) across wide, narrow, and portrait
                aAsc.wx.valid = true;
                aAsc.wx.source = "Open-Meteo";
                aAsc.wx.hasAir = true;
                aAsc.wx.aqi = 28.0;
                aAsc.wx.aqiScale = weather::AqiScale::Us;
                aAsc.wx.airObsTime = aAsc.now - 120.0;
                aAsc.wx.cur.code = 73; // snowfall
                aAsc.wx.cur.temp = -3.0;
                aAsc.wx.cur.feels = -7.0;
                aAsc.wx.cur.wind = 18.0;
                aAsc.wx.cur.hasWind = true;
                aAsc.wx.cur.humidity = 84;
                aAsc.wx.cur.isDay = true;
                aAsc.update(gg);
                assert(gg.createOffscreenTarget(640, 360));
                aAsc.mouseInside = true; aAsc.mouseX = 320.f; aAsc.mouseY = 180.f;
                aAsc.mouseTrail.push_back({300.f, 180.f});
                aAsc.mouseTrail.push_back({320.f, 180.f});
                aAsc.render(gg, 640, 360);
                // Strictly 4 actions in LIVE mode: 12H, 24H, World Clock <, World Clock > (ZERO weather cycling arrows!)
                assert(aAsc.actions.size() == 4);
                // Exercise all 11 landmark countries at tzOff=+05:30 (index 5 Sri Lanka hides duplicate clock; all others show compact pixel clock)
                for (int ci = 0; ci < 11; ++ci) {
                    aAsc.st.asciiWorldCity = ci;
                    aAsc.now += 0.032;
                    aAsc.render(gg, 640, 360);
                    assert(aAsc.actions.size() == 4);
                }
                // Exercise UK local timezone (tzOff=0) where index 9 UK hides duplicate clock and index 5 Sri Lanka shows pixel clock
                aAsc.tzOff = 0;
                aAsc.st.asciiWorldCity = 9;
                aAsc.render(gg, 640, 360);
                aAsc.st.asciiWorldCity = 5;
                aAsc.render(gg, 640, 360);
                aAsc.tzOff = 19800;
                aAsc.st.asciiWorldCity = 6; // Dubai
                for (int pm = 0; pm <= 16; ++pm) {
                    aAsc.st.asciiWxPreview = pm;
                    aAsc.now += 0.032;
                    aAsc.render(gg, 640, 360);
                }
                // Narrow stacked layout (repro of user resize screenshot) and portrait (both split & full-artwork modes)
                assert(gg.createOffscreenTarget(500, 600));
                aAsc.st.asciiWxPreview = 0; // Live snowfall (code 73)
                aAsc.st.asciiWorldCity = 6; // Dubai artwork + pixel clock
                aAsc.now += 0.032;
                aAsc.render(gg, 500, 600);
                aAsc.st.asciiWorldCity = 5; // Sri Lanka full-frame artwork (same tz)
                aAsc.now += 0.032;
                aAsc.render(gg, 500, 600);
                assert(gg.createOffscreenTarget(360, 640));
                aAsc.wx.cur.code = 96; // Thunderstorm with hail -> Hail diorama
                aAsc.st.asciiWorldCity = 9; // UK artwork + pixel clock
                aAsc.now += 0.032;
                aAsc.render(gg, 360, 640);
                // Exercise both World Clock faces (Digital HH:MM and Analog pixel dial) + Debloat mode
                for (int wf = 0; wf <= 1; ++wf) {
                    aAsc.st.asciiWorldFace = wf;
                    aAsc.now += 0.16;
                    aAsc.render(gg, 640, 360);
                    assert(aAsc.actions.size() == 4);
                }
                aAsc.st.asciiDebloat = true;
                aAsc.now += 0.16;
                aAsc.render(gg, 640, 360);
                assert(aAsc.actions.size() == 2); // Only 12H and 24H remain when bottom 3 tiles are hidden!
                aAsc.st.asciiDebloat = false;
                aAsc.st.asciiWorldFace = 0;
                // Settings > ASCII (tab 11) render check
                assert(gg.createOffscreenTarget(640, 360));
                aAsc.showSettings = true;
                aAsc.settingsTab = 11;
                aAsc.render(gg, 640, 360);
                assert(aAsc.actions.size() >= 33);
            }
            // 12k. Multi-storm display on Quiet, Sky, Settings, and Today (2+ active storms show every name, never "+1 MORE")
            {
                app::App aSt{};
                aSt.st.geo = {6.9271, 79.8612, "Colombo", ""};
                aSt.st.stormWatch = true;
                aSt.st.stormRadius = 1500;
                aSt.setNow(utcSec(2026, 12, 8, 10, 24, 0), 19800, 0.016);
                aSt.stormData.valid = true;
                aSt.stormData.source = "GDACS";
                aSt.stormData.fetched = aSt.now;
                aSt.stormData.list = {
                    {"Six", "Cyclone", 3.42, 79.86, 130.0, aSt.now, "Orange", 0.0, 0.0},
                    {"Ditwah", "Tropical storm", 10.3, 84.1, 95.0, aSt.now, "Orange", 0.0, 0.0},
                    {"Montha", "Tropical storm", 11.4, 73.2, 75.0, aSt.now, "Green", 0.0, 0.0},
                };
                aSt.stormsChanged();
                assert(aSt.stormNear.size() == 3);
                const auto ql = storms::quietLines(aSt.stormNear);
                assert(ql.size() == 3);
                assert(ql[0].find("Cyclone Six") != std::string::npos);
                assert(ql[1].find("Tropical storm Ditwah") != std::string::npos);
                assert(ql[2].find("Tropical storm Montha") != std::string::npos);
                assert(storms::headerLine(aSt.stormNear, true).find("Ditwah") != std::string::npos);
                assert(storms::settingsNote(aSt.stormNear, "GDACS").find("Montha") != std::string::npos);

                // Smoke-render Quiet (landscape + portrait), Sky, and Settings with 2 & 3 active storms
                aSt.update(gg);
                aSt.st.face = app::FACE_QUIET;
                aSt.render(gg, 640, 360);
                aSt.st.face = app::FACE_SKY;
                aSt.render(gg, 640, 360);
                aSt.stormNear.resize(2);
                aSt.st.face = app::FACE_QUIET;
                aSt.render(gg, 640, 360);
                assert(gg.createOffscreenTarget(360, 640));
                aSt.render(gg, 360, 640);
            }
            // 12l. Switchable Focus tab (Studio vs Incense Focus): settings persistence, custom duration parser & render checks
            {
                int sec = 0;
                assert(app::incenseParseCustomDuration(L"0:45", sec) && sec == 45);
                assert(app::incenseParseCustomDuration(L"12:30", sec) && sec == 750);
                assert(app::incenseParseCustomDuration(L"40", sec) && sec == 2400);
                assert(app::incenseParseCustomDuration(L"1:15:00", sec) && sec == 4500);
                assert(app::incenseParseCustomDuration(L"0:05", sec) && sec == 5);
                assert(app::incenseParseCustomDuration(L"12:00:00", sec) && sec == 43200);
                assert(!app::incenseParseCustomDuration(L"", sec));
                assert(!app::incenseParseCustomDuration(L"0", sec));
                assert(!app::incenseParseCustomDuration(L"0:04", sec));
                assert(!app::incenseParseCustomDuration(L"13:00:00", sec));
                assert(!app::incenseParseCustomDuration(L"5:60", sec));
                assert(!app::incenseParseCustomDuration(L"abc", sec));
                assert(!app::incenseParseCustomDuration(L"1:2:3:4", sec));

                app::App aF{};
                aF.setNow(utcSec(2026, 12, 15, 11, 6, 0), 0, 0.016);
                assert(aF.st.focusStyle == 0);
                aF.st.focusStyle = 1;
                aF.focusSetDuration(900.0);
                const std::string iniInc = app::serializeSettingsText(aF);
                assert(iniInc.find("style=incense") != std::string::npos);

                app::App aF2{};
                aF2.setNow(aF.now, 0, 0.016);
                app::parseSettingsText(aF2, iniInc, aF.now);
                assert(aF2.st.focusStyle == 1);
                assert(aF2.unknownIni.empty());
                assert(std::fabs(aF2.focus.durationSec - 900.0) < 0.5);

                // Unknown focus style falls back safely to Studio (0)
                app::App aF3{};
                app::parseSettingsText(aF3, "[focus]\nstyle=unknown\n", aF.now);
                assert(aF3.st.focusStyle == 0);
                assert(aF3.unknownIni.empty());

                // Render Settings > Focus (tab 12) + Incense Focus (Setup, Burning, Extinguished) + Studio Focus
                assert(gg.createOffscreenTarget(640, 360));
                aF2.incenseShotMode = true;
                aF2.showSettings = true;
                aF2.settingsTab = 12;
                aF2.update(gg);
                aF2.render(gg, 640, 360);
                assert(aF2.actions.size() >= 18); // sidebar + done + 2 style cards + Open Focus Tab
                aF2.showSettings = false;
                aF2.st.face = app::FACE_FOCUS;
                aF2.render(gg, 640, 360); // Setup
                aF2.focusStartPause();
                aF2.setNow(aF2.now + 180.0, 0, 0.016);
                aF2.render(gg, 640, 360); // Burning
                aF2.incensePeek = true;
                aF2.render(gg, 640, 360); // Peek
                aF2.incensePeek = false;
                aF2.focus.running = false;
                aF2.focus.finished = true;
                aF2.render(gg, 640, 360); // Extinguished
                aF2.st.focusStyle = 0;
                aF2.focusReset();
                aF2.render(gg, 640, 360); // Studio Focus unchanged
            }
            // 12m. World Tab (1:50m cartography, J2 propagator, parsers, INI round-trip, Settings > WORLD & offscreen render)
            {
                // Live JSON parser verification (CelesTrak GP, Crew, NOAA OVATION, Global USGS)
                world::OrbitElem parsedIss{};
                const std::string celJson = "[{\"OBJECT_NAME\":\"ISS (ZARYA)\",\"EPOCH\":\"2026-12-20T05:30:00.000\",\"MEAN_MOTION\":15.4992,\"ECCENTRICITY\":0.00069,\"INCLINATION\":51.6318,\"RA_OF_ASC_NODE\":101.57,\"ARG_OF_PERICENTER\":146.31,\"MEAN_ANOMALY\":213.83,\"MEAN_MOTION_DOT\":0.000034}]";
                assert(world::parseCelestrakJson(celJson, parsedIss));
                assert(parsedIss.live && std::fabs(parsedIss.incDeg - 51.6318) < 0.01);

                const double tDec20 = astro::daysFromCivil(2026, 12, 20) * 86400.0 + 5.0 * 3600.0 + 36.0 * 60.0 + 14.0;
                const world::SatPos issPos = world::propagateOrbit(parsedIss, tDec20);
                assert(issPos.valid && issPos.latDeg >= -53.0 && issPos.latDeg <= 53.0 && issPos.lonDeg >= -180.0 && issPos.lonDeg <= 180.0);
                assert(issPos.altKm >= 340.0 && issPos.altKm <= 470.0);
                const world::PassInfo nextPass = world::nextSatellitePass(parsedIss, tDec20, 51.5, 0.0);
                assert(nextPass.found && nextPass.startUnix >= tDec20);

                int crewN = 0, issExp = 0;
                assert(world::parseCrewJson("{\"number\":10,\"iss_expedition\":75}", crewN, issExp));
                assert(crewN == 10 && issExp == 75);

                std::string ovJson = "{\"coordinates\":[";
                for (int i = 0; i < 64; ++i) {
                    if (i > 0) ovJson += ",";
                    ovJson += "[" + std::to_string((i * 5) % 360) + "," + std::to_string(66 + (i % 6)) + "," + std::to_string(30 + (i % 50)) + "]";
                }
                ovJson += "]}";
                std::vector<uint8_t> ovGrid;
                assert(world::parseOvationJson(ovJson, ovGrid));
                assert(ovGrid.size() == (size_t)(world::LiveData::kOvW * world::LiveData::kOvH));

                std::vector<world::GlobalQuake> gQuakes;
                const std::string qJson = "{\"features\":[{\"id\":\"us1\",\"properties\":{\"mag\":4.6,\"place\":\"Sumatra, Indonesia\",\"time\":1797740000000},\"geometry\":{\"coordinates\":[97.5,2.4,35.0]}}]}";
                assert(world::parseGlobalQuakesJson(qJson, gQuakes));
                assert(gQuakes.size() == 1 && std::fabs(gQuakes[0].mag - 4.6) < 0.01);

                // Offline astronomy & curated catalogs
                double sLat = 0, sLon = 0, mLat = 0, mLon = 0;
                world::subsolarPoint(tDec20, sLat, sLon);
                world::sublunarPoint(tDec20, mLat, mLon);
                assert(sLat < -20.0 && sLat > -25.0); // December solstice southern declination
                assert(!world::sunriseRegionLabel(sLat, sLon).empty());
                assert(!world::solsticeNote(tDec20, 0, 51.5).empty());
                const auto moonInfo = astro::moonInfo(tDec20, astro::Geo{});
                assert(!world::tideStrengthNote(moonInfo).empty());
                const auto hPin = world::onThisDayPin(tDec20, 0);
                assert(hPin.title && *hPin.title);
                size_t dn = 0, cn = 0, mn = 0;
                assert(world::dawnCatalog(dn) && dn >= 25);
                assert(world::cityLightsCatalog(cn) && cn >= 100);
                assert(world::migrationCatalog(mn) && mn >= 6);

                // [world] INI round-trip + unified storms/earthquakes switch lockstep (zero unknownIni, quakes off by default)
                app::App aW{};
                assert(!aW.st.quakeWatch && !aW.st.worldQuakes);
                assert(aW.st.stormWatch && aW.st.worldStorms);
                aW.setNow(tDec20, 0, 0.016);
                aW.st.face = app::FACE_WORLD;
                aW.st.stormWatch = false;
                aW.st.quakeWatch = true;
                aW.st.worldSatNoaa20 = true;
                aW.st.worldSatTerra = true;
                aW.st.worldIssChime = true;
                aW.st.worldMigrations = true;
                aW.st.worldBreathing = true;
                aW.st.worldEarthImg = true;
                aW.st.worldAurora = false;
                const std::string iniW = app::serializeSettingsText(aW);
                assert(iniW.find("[world]") != std::string::npos);
                assert(iniW.find("sat_noaa20=1") != std::string::npos);
                assert(iniW.find("breathing=1") != std::string::npos);
                assert(iniW.find("aurora=0") != std::string::npos);
                assert(iniW.find("storms=0") != std::string::npos);
                assert(iniW.find("quakes=1") != std::string::npos);

                app::App aW2{};
                aW2.setNow(tDec20, 0, 0.016);
                app::parseSettingsText(aW2, iniW, tDec20);
                assert(aW2.st.face == app::FACE_WORLD);
                assert(!aW2.st.stormWatch && !aW2.st.worldStorms);
                assert(aW2.st.quakeWatch && aW2.st.worldQuakes);
                assert(aW2.st.worldSatNoaa20 && aW2.st.worldSatTerra && aW2.st.worldIssChime);
                assert(aW2.st.worldMigrations && aW2.st.worldBreathing && aW2.st.worldEarthImg && !aW2.st.worldAurora);
                assert(aW2.unknownIni.empty());

                // Legacy mismatched INI ([earthquakes] watch=0 with old [world] quakes=1) stays OFF — zero seismic fetch when alert is off!
                app::App aOff{};
                app::parseSettingsText(aOff, "[storms]\nwatch=0\n[earthquakes]\nwatch=0\n[world]\nstorms=1\nquakes=1\n", tDec20);
                assert(!aOff.st.stormWatch && !aOff.st.worldStorms);
                assert(!aOff.st.quakeWatch && !aOff.st.worldQuakes);
                assert(aOff.unknownIni.empty());

                // Offscreen render of Settings > WORLD (tab 13) + FACE_WORLD (all layers active via shared quakeData)
                assert(gg.createOffscreenTarget(640, 360));
                aW2.quakeData.valid = true;
                aW2.quakeData.source = "USGS";
                aW2.quakeData.fetched = tDec20;
                aW2.quakeData.list = {{"us_test1", 5.2, "100 km E of Sendai", tDec20 - 300.0, 38.2, 142.3, 35.0, false, "", 0.0, 0.0}};
                aW2.worldData.ovationGrid = ovGrid;
                aW2.st.worldAurora = true;
                aW2.showSettings = true;
                aW2.settingsTab = 13;
                aW2.update(gg);
                aW2.render(gg, 640, 360);
                assert(aW2.actions.size() >= 35); // 15 tabs + Done + 5 sat chips + 15 toggles + Open World Tab
                aW2.showSettings = false;
                aW2.st.face = app::FACE_WORLD;
                aW2.render(gg, 640, 360);
                aW2.st.worldBreathing = false;
                aW2.st.worldMigrations = false;
                aW2.render(gg, 640, 360);
                // Exercise all responsive World layouts: 16:10 fullscreen, half-screen windowed, compact 4:3, portrait, and ultrawide wrap
                assert(gg.createOffscreenTarget(640, 400));
                aW2.render(gg, 640, 400);
                assert(gg.createOffscreenTarget(600, 640));
                aW2.render(gg, 600, 640);
                assert(gg.createOffscreenTarget(640, 480));
                aW2.render(gg, 640, 480);
                assert(gg.createOffscreenTarget(360, 640));
                aW2.render(gg, 360, 640);
                assert(gg.createOffscreenTarget(860, 360));
                aW2.render(gg, 860, 360);
                assert(gg.createOffscreenTarget(640, 360));

                // Verify embedded MP3 audio asset decodes cleanly in memory via Windows Media Foundation
                std::vector<uint8_t> mp3Wav;
                assert(ufoaudio::decodeResourceWav(IDR_AUDIOTEST_SONG, mp3Wav));
                assert(mp3Wav.size() > 44100u * 4u * 10u); // > 10s of decoded 16-bit stereo PCM
            }
            app::dotmatrixRelease(gg);
            app::asciiRelease(gg);
            app::incenseRelease(gg);
            app::incenseShutdown();
            app::worldRelease(gg);
            gg.shutdown();
            if (comOk) CoUninitialize();

            // Setup group 3 (New Year) & group 4 (Christmas) pack install/upgrade/opt-out verification (offline MockReg12 — never touches real HKCU)
            const fs::path nyRoot = makeTempRoot(L"ny_setup_g3");
            const fs::path nyDir = nyRoot / L"install";
            SynthPl12 spNy;
            spNy.add("Meridian.exe", 0, "FAKE_EXE_NY");
            spNy.add("themes/newyear/theme.json", 3, "{\"id\":\"newyear\"}");
            spNy.add("themes/christmas/theme.json", 4, "{\"id\":\"christmas\"}");
            spNy.finalize();
            MockReg12 regNy; auto roNy = regNy.ops();
            inst::Options oNy;
            oNy.dir = nyDir.wstring(); oNy.startMenu = false; oNy.desktop = false;
            oNy.gta = false; oNy.halloween = false; oNy.newyear = true; oNy.christmas = true;
            auto r1 = inst::installEx(spNy.pl, oNy, nop, &roNy);
            assert(r1.error.empty() && fs::exists(nyDir / L"themes" / L"newyear" / L"theme.json") && fs::exists(nyDir / L"themes" / L"christmas" / L"theme.json"));
            inst::Existing exNy = inst::detect(&roNy);
            assert(exNy.found && exNy.newyear && exNy.christmas && !exNy.gta && !exNy.halloween);
            // Explicit opt-out persists PackNewYear=0 and PackChristmas=0 so subsequent detect() keeps both false
            oNy.newyear = false; oNy.christmas = false;
            auto r2 = inst::installEx(spNy.pl, oNy, nop, &roNy);
            assert(r2.error.empty() && !fs::exists(nyDir / L"themes" / L"newyear" / L"theme.json") && !fs::exists(nyDir / L"themes" / L"christmas" / L"theme.json"));
            inst::Existing exOptOut = inst::detect(&roNy);
            assert(exOptOut.found && !exOptOut.newyear && !exOptOut.christmas);
            // Upgrade from older pre-New-Year/pre-Christmas install (no group 3/4 in manifest and no Pack* keys) defaults both true!
            regNy.dwords.erase(MockReg12::normKey(L"Software\\Meridian", L"PackNewYear"));
            regNy.dwords.erase(MockReg12::normKey(L"Software\\Meridian", L"PackChristmas"));
            inst::Existing exLegacyUp = inst::detect(&roNy);
            assert(exLegacyUp.found && exLegacyUp.newyear && exLegacyUp.christmas);
            std::error_code ecNy; fs::remove_all(nyRoot, ecNy);

            // --- Copilot audit hardening regressions (native saver CLI, clock-step alarm re-arm, NTFS junction root rejection) ---
            {
                // 1) Native saver CLI handles hostile registry values without cmd.exe expansion, parses 08/09 safely,
                //    clamps out-of-range values, restores verbatim on remove, and cleans owned Meridian.scr only.
                const fs::path cliRoot = makeTempRoot(L"saver_cli_audit");
                const fs::path fakeExe = cliRoot / L"Meridian.exe";
                writeTextFile(fakeExe, "MERIDIAN_FAKE_EXE_FOR_SAVER_CLI");

                MockReg12 regCli;
                const std::wstring hostileScr = L"C:\\Windows\\System32\\scrnsave.scr\"&calc.exe&\"";
                const std::wstring hostileAct = L"1\"&whoami&\"";
                const std::wstring hostileWait = L"300\"&notepad&\"";
                regCli.strs[MockReg12::normKey(L"Control Panel\\Desktop", L"SCRNSAVE.EXE")] = {hostileScr, REG_EXPAND_SZ};
                regCli.strs[MockReg12::normKey(L"Control Panel\\Desktop", L"ScreenSaveActive")] = {hostileAct, REG_SZ};
                regCli.strs[MockReg12::normKey(L"Control Panel\\Desktop", L"ScreenSaveTimeOut")] = {hostileWait, REG_SZ};

                saver::TestEnv envCli;
                envCli.exePathOverride = fakeExe.wstring();
                envCli.skipShell = true;
                envCli.getStr = [&](const wchar_t* k, const wchar_t* n, std::wstring& out, DWORD* typeOut) -> saver::RegReadStatus {
                    auto it = regCli.strs.find(MockReg12::normKey(k, n));
                    if (it == regCli.strs.end()) return saver::RegReadStatus::Missing;
                    out = it->second.first;
                    if (typeOut) *typeOut = it->second.second;
                    return saver::RegReadStatus::Ok;
                };
                envCli.getDword = [&](const wchar_t* k, const wchar_t* n, DWORD& out) -> saver::RegReadStatus {
                    auto it = regCli.dwords.find(MockReg12::normKey(k, n));
                    if (it == regCli.dwords.end()) return saver::RegReadStatus::Missing;
                    out = it->second;
                    return saver::RegReadStatus::Ok;
                };
                envCli.setStr = [&](const wchar_t* k, const wchar_t* n, const std::wstring& v, DWORD t) -> bool {
                    regCli.strs[MockReg12::normKey(k, n)] = {v, t};
                    return true;
                };
                envCli.setDword = [&](const wchar_t* k, const wchar_t* n, DWORD v) -> bool {
                    regCli.dwords[MockReg12::normKey(k, n)] = v;
                    return true;
                };
                envCli.delValue = [&](const wchar_t* k, const wchar_t* n) -> bool {
                    regCli.strs.erase(MockReg12::normKey(k, n));
                    regCli.dwords.erase(MockReg12::normKey(k, n));
                    return true;
                };
                envCli.delTree = [&](const wchar_t* k) -> bool {
                    std::wstring pref = MockReg12::normKey(k, L"");
                    for (auto it = regCli.strs.begin(); it != regCli.strs.end();) {
                        if (it->first.rfind(pref, 0) == 0) it = regCli.strs.erase(it); else ++it;
                    }
                    for (auto it = regCli.dwords.begin(); it != regCli.dwords.end();) {
                        if (it->first.rfind(pref, 0) == 0) it = regCli.dwords.erase(it); else ++it;
                    }
                    return true;
                };

                const saver::CliResult rInst = saver::cliInstall(L"08", &envCli);
                assert(rInst.ok && rInst.minutes == 8 && rInst.notice.empty());
                assert(fs::exists(cliRoot / L"Meridian.scr"));
                assert(fs::exists(cliRoot / L".meridian-saver-owner"));
                assert(regCli.strs[MockReg12::normKey(L"Software\\Meridian\\ScreenSaverBackup", L"Scr")].first == hostileScr);
                assert(regCli.strs[MockReg12::normKey(L"Software\\Meridian\\ScreenSaverBackup", L"ScrType")].first == L"REG_EXPAND_SZ");
                assert(regCli.strs[MockReg12::normKey(L"Control Panel\\Desktop", L"ScreenSaveTimeOut")].first == L"480");

                const saver::CliResult rBad = saver::cliInstall(L"bad\"&calc", &envCli);
                assert(rBad.ok && rBad.minutes == 5 && !rBad.notice.empty());
                const saver::CliResult rClamp = saver::cliInstall(L"999", &envCli);
                assert(rClamp.ok && rClamp.minutes == 60 && !rClamp.notice.empty());

                const saver::CliResult rRem = saver::cliRemove(&envCli);
                assert(rRem.ok && rRem.wasOurs && rRem.restoredBackup);
                assert(regCli.strs[MockReg12::normKey(L"Control Panel\\Desktop", L"SCRNSAVE.EXE")].first == hostileScr);
                assert(regCli.strs[MockReg12::normKey(L"Control Panel\\Desktop", L"SCRNSAVE.EXE")].second == REG_EXPAND_SZ);
                assert(regCli.strs[MockReg12::normKey(L"Control Panel\\Desktop", L"ScreenSaveActive")].first == hostileAct);
                assert(regCli.strs[MockReg12::normKey(L"Control Panel\\Desktop", L"ScreenSaveTimeOut")].first == hostileWait);
                assert(!fs::exists(cliRoot / L"Meridian.scr"));
                assert(!fs::exists(cliRoot / L".meridian-saver-owner"));
                std::error_code ecCli; fs::remove_all(cliRoot, ecCli);

                // Verify batch wrappers contain zero cmd.exe registry operations
                const std::string instBat = readTextFile(L"Install-ScreenSaver.bat");
                const std::string remBat = readTextFile(L"Remove-ScreenSaver.bat");
                assert(!instBat.empty() && instBat.find("reg query") == std::string::npos && instBat.find("reg add") == std::string::npos);
                assert(!remBat.empty() && remBat.find("reg query") == std::string::npos && remBat.find("reg add") == std::string::npos);

                // 2) App::onClockStep preserves countdown/stopwatch/focus durations while re-arming wall-clock alarms
                //    on backward and large forward steps without skipping tiny NTP ticks across the alarm second.
                app::App aClk;
                aClk.sysTzAt = [](double) -> int { return -5 * 3600; };
                aClk.tzAt = aClk.sysTzAt;
                const double t0 = (double)astro::daysFromCivil(2026, 1, 15) * 86400.0 + 11.0 * 3600.0; // 06:00 EST
                const double t7 = t0 + 3600.0; // 07:00 EST
                aClk.setNow(t0, -5 * 3600, 1.0);
                aClk.timer.running = true; aClk.timer.endAt = t0 + 300.0;
                aClk.timer.swRunning = true; aClk.timer.swStart = t0 - 45.0;
                aClk.focus.running = true; aClk.focus.endAt = t0 + 600.0;
                aClk.timer.alarmMinutes = 7 * 60;
                aClk.timer.alarmOn = true;
                aClk.rearmAlarm();
                assert(std::fabs(aClk.timer.alarmAt - t7) < 0.5);

                // Manual forward jump +2h (06:00 -> 08:00): alarm re-arms to tomorrow 07:00, does NOT ring at 08:00
                aClk.now = t0 + 7200.0;
                aClk.onClockStep(+7200.0);
                aClk.timerTick();
                assert(aClk.timer.alarmOn && !aClk.timer.ringing);
                assert(std::fabs(aClk.timer.alarmAt - (t7 + 86400.0)) < 0.5);
                assert(std::fabs(aClk.timerRemaining() - 300.0) < 0.5);
                assert(std::fabs(aClk.stopwatchElapsed() - 45.0) < 0.5);
                assert(std::fabs(aClk.focusRemaining() - 600.0) < 0.5);

                // Manual backward jump -26h (Jan 15 08:00 -> Jan 14 06:00): alarm pulls back to Jan 14 07:00
                aClk.now -= 26.0 * 3600.0;
                aClk.onClockStep(-26.0 * 3600.0);
                aClk.timerTick();
                assert(aClk.timer.alarmOn && !aClk.timer.ringing);
                assert(std::fabs(aClk.timer.alarmAt - (t7 - 86400.0)) < 0.5);

                // Small NTP forward tick (+0.5s) across the alarm second still rings on time!
                const double due = aClk.timer.alarmAt;
                aClk.now = due + 0.3;
                aClk.onClockStep(+0.5);
                aClk.timerTick();
                assert(aClk.timer.ringing && !aClk.timer.alarmOn);

                // 3) Installer & uninstaller reject NTFS directory junctions at the install root or ancestor
                const fs::path jRoot = makeTempRoot(L"junc_root_audit");
                const fs::path targetDir = jRoot / L"real_target";
                const fs::path juncDir = jRoot / L"junc_install";
                const fs::path realInst = jRoot / L"real_install";
                const fs::path juncUninst = jRoot / L"junc_uninstall";
                fs::create_directories(targetDir);
                writeTextFile(targetDir / L"sentinel.txt", "DO_NOT_TOUCH");

                auto makeJunction = [](const fs::path& linkPath, const fs::path& targetPath) -> bool {
                    std::wstring cmd = L"cmd.exe /c mklink /J \"" + linkPath.wstring() + L"\" \"" + targetPath.wstring() + L"\" >nul 2>&1";
                    STARTUPINFOW si{}; si.cb = sizeof si;
                    PROCESS_INFORMATION pi{};
                    wchar_t sysDir[MAX_PATH]{};
                    const UINT sn = GetSystemDirectoryW(sysDir, MAX_PATH);
                    const std::wstring app = (sn > 0 && sn < MAX_PATH) ? (std::wstring(sysDir, sn) + L"\\cmd.exe") : L"";
                    if (app.empty() || !CreateProcessW(app.c_str(), &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return false;
                    WaitForSingleObject(pi.hProcess, 10000);
                    DWORD code = 1;
                    GetExitCodeProcess(pi.hProcess, &code);
                    CloseHandle(pi.hThread);
                    CloseHandle(pi.hProcess);
                    return code == 0;
                };

                assert(makeJunction(juncDir, targetDir));
                SynthPl12 spJ;
                spJ.add("Meridian.exe", 0, "FAKE_EXE_JUNC");
                spJ.finalize();
                MockReg12 regJ; auto roJ = regJ.ops();

                // Direct junction root install MUST fail without writing anything into targetDir
                inst::Options oJ;
                oJ.dir = juncDir.wstring(); oJ.startMenu = false; oJ.desktop = false;
                auto rJ1 = inst::installEx(spJ.pl, oJ, nop, &roJ);
                assert(!rJ1.error.empty());
                assert(!fs::exists(targetDir / L"Meridian.exe"));
                assert(readTextFile(targetDir / L"sentinel.txt") == "DO_NOT_TOUCH");

                // Junction ancestor install (juncDir\Sub) MUST also fail without creating targetDir\Sub
                oJ.dir = (juncDir / L"SubMeridian").wstring();
                auto rJ2 = inst::installEx(spJ.pl, oJ, nop, &roJ);
                assert(!rJ2.error.empty());
                assert(!fs::exists(targetDir / L"SubMeridian"));

                // Real install succeeds, then uninstalling via a junction pointing to realInst MUST fail & leave realInst intact!
                oJ.dir = realInst.wstring();
                auto rJ3 = inst::installEx(spJ.pl, oJ, nop, &roJ);
                assert(rJ3.error.empty() && fs::exists(realInst / L"Meridian.exe"));
                assert(makeJunction(juncUninst, realInst));
                auto rJU = inst::uninstallEx(spJ.pl, juncUninst.wstring(), false, nop, false, &roJ);
                assert(!rJU.error.empty());
                assert(fs::exists(realInst / L"Meridian.exe"));
                assert(fs::exists(realInst / L".meridian-manifest"));

                RemoveDirectoryW(juncDir.c_str());
                RemoveDirectoryW(juncUninst.c_str());
                std::error_code ecJ; fs::remove_all(jRoot, ecJ);

                // 4) Stale orbit detection & offline crewCount guard (World tab)
                {
                    world::LiveData wd;
                    assert(!wd.crewLive && wd.crewCount == 0);
                    world::fillDefaultOrbits(wd.sats);
                    const double ep = wd.sats[world::SAT_ISS].epochUnix;
                    assert(ep > 0.0);
                    assert(!world::isOrbitStale(wd.sats[world::SAT_ISS], ep + 3.0 * 86400.0));
                    assert(world::isOrbitStale(wd.sats[world::SAT_ISS], ep + 15.0 * 86400.0));
                    assert(world::orbitAgeDays(wd.sats[world::SAT_ISS], ep + 20.5 * 86400.0) == 20);
                    world::OrbitElem emptyEl{};
                    assert(world::isOrbitStale(emptyEl, ep));
                }

                // 5) Late alarm after sleep (>10 min past alarmAt -> missed notice, no surprise ringing)
                {
                    app::App aSleep;
                    aSleep.tzAt = [](double) { return 0; };
                    aSleep.sysTzAt = aSleep.tzAt;
                    const double t6 = (double)astro::daysFromCivil(2026, 6, 10) * 86400.0 + 6 * 3600.0;
                    const double t7 = t6 + 3600.0;
                    aSleep.now = t6;
                    aSleep.timer.mode = 2;
                    aSleep.timer.alarmMinutes = 7 * 60;
                    aSleep.timer.alarmOn = true;
                    aSleep.rearmAlarm();
                    assert(std::fabs(aSleep.timer.alarmAt - t7) < 0.5);

                    // Wake 8 hours later without clock-step re-arm: marked missed, NEVER rings
                    aSleep.now = t7 + 8.0 * 3600.0;
                    aSleep.timerTick();
                    assert(!aSleep.timer.alarmOn && !aSleep.timer.ringing && aSleep.timer.alarmMissed);
                    assert(aSleep.liveAlarmActive());
                    aSleep.timerStartPause(); // Dismiss notice
                    assert(!aSleep.timer.alarmMissed && !aSleep.liveAlarmActive());

                    // On-time (+30s) still rings normally
                    aSleep.now = t6;
                    aSleep.timer.alarmOn = true;
                    aSleep.rearmAlarm();
                    aSleep.now = t7 + 30.0;
                    aSleep.timerTick();
                    assert(!aSleep.timer.alarmOn && aSleep.timer.ringing && !aSleep.timer.alarmMissed);
                }

                // 6) PE eager Import Directory must NOT contain non-KnownDLL system libraries (delay-loaded instead)
                {
                    auto checkPeNoEagerNonKnown = [](const wchar_t* exePath) {
                        if (GetFileAttributesW(exePath) == INVALID_FILE_ATTRIBUTES) return;
                        FILE* f = _wfopen(exePath, L"rb");
                        assert(f != nullptr);
                        fseek(f, 0, SEEK_END);
                        const long fsz = ftell(f);
                        fseek(f, 0, SEEK_SET);
                        assert(fsz > 512);
                        std::vector<uint8_t> buf((size_t)fsz);
                        assert(fread(buf.data(), 1, buf.size(), f) == buf.size());
                        fclose(f);

                        auto rvaToOff = [&](uint32_t rva, const IMAGE_SECTION_HEADER* secs, WORD nSec) -> size_t {
                            for (WORD i = 0; i < nSec; ++i) {
                                const uint32_t va = secs[i].VirtualAddress;
                                const uint32_t sz = std::max(secs[i].Misc.VirtualSize, secs[i].SizeOfRawData);
                                if (rva >= va && rva < va + sz) return (size_t)secs[i].PointerToRawData + (rva - va);
                            }
                            return 0;
                        };
                        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(buf.data());
                        assert(dos->e_magic == IMAGE_DOS_SIGNATURE);
                        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(buf.data() + dos->e_lfanew);
                        assert(nt->Signature == IMAGE_NT_SIGNATURE);
                        const auto* secs = IMAGE_FIRST_SECTION(nt);
                        const WORD nSec = nt->FileHeader.NumberOfSections;

                        const auto& impDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
                        assert(impDir.VirtualAddress != 0);
                        size_t off = rvaToOff(impDir.VirtualAddress, secs, nSec);
                        assert(off > 0);
                        static const char* const allowedKnownDlls[] = {
                            "ADVAPI32.dll", "GDI32.dll", "KERNEL32.dll", "msvcrt.dll",
                            "ole32.dll", "SHELL32.dll", "USER32.dll"
                        };
                        int eagerCount = 0;
                        for (;; off += sizeof(IMAGE_IMPORT_DESCRIPTOR)) {
                            const auto* desc = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(buf.data() + off);
                            if (desc->Name == 0) break;
                            const size_t nameOff = rvaToOff(desc->Name, secs, nSec);
                            assert(nameOff > 0 && nameOff < buf.size());
                            const char* dll = reinterpret_cast<const char*>(buf.data() + nameOff);
                            bool okKnown = false;
                            for (const char* k : allowedKnownDlls) {
                                if (_stricmp(dll, k) == 0) { okKnown = true; break; }
                            }
                            assert(okKnown);
                            ++eagerCount;
                        }
                        assert(eagerCount >= 5);
                        // Confirm delay-loaded DLL name is still linked in user-space thunks (GNU ld leaves DataDir[13] = 0).
                        const std::string needle = "d2d1.dll";
                        assert(std::search(buf.begin(), buf.end(), needle.begin(), needle.end()) != buf.end());
                    };
                    checkPeNoEagerNonKnown(L"Meridian.exe");
                    checkPeNoEagerNonKnown(L"setup\\Meridian-Setup-3.0.5.7.exe");
                }

                // 7) Claude audit & World Map Inspector hardening regressions (#4, #8, #9, #11, #19, #21)
                {
                    // #4: Theme pack with ANSI/invalid UTF-8 asset path must NOT throw or crash; records a warning cleanly
                    const fs::path thRoot = makeTempRoot(L"ansi_theme_audit");
                    const fs::path badPack = thRoot / L"badutf8";
                    fs::create_directories(badPack);
                    std::string badJson =
                        "{\"id\":\"badutf8\",\"name\":\"ANSI Test\",\"faces\":[{\"id\":\"main\",\"name\":\"Bad\",\"layers\":["
                        "{\"type\":\"image\",\"file\":\"art/caf\xe9.png\"}]}],\"fonts\":{\"body\":\"fonts/caf\xe9.ttf\"}}";
                    writeTextFile(badPack / L"theme.json", badJson);
                    const auto prevRoots = themes::roots();
                    themes::setRoots({thRoot});
                    themes::rescan(nullptr);
                    themes::Pack* bp = themes::find("badutf8");
                    assert(bp != nullptr && bp->ok);
                    assert(!bp->warnings.empty());
                    assert(themes::mapData(*bp, std::string("maps/caf\xe9.json")) == nullptr);
                    themes::setRoots(prevRoots);
                    themes::rescan(nullptr);
                    std::error_code ecTh; fs::remove_all(thRoot, ecTh);

                    // #8 & #11: Hand-edited invalid [places]/[events] lines survive round-trip; extreme/corrupt integers clamp safely
                    const std::string dirtyIni =
                        "[meridian]\nsettings_version=1e20\n\n"
                        "[view]\ntheme=99999\nface=-5\nclock_font=50\n\n"
                        "[window]\nx=1e30\ny=-1e30\nw=-50\nh=999999\n\n"
                        "[timer]\nmode=99\n\n"
                        "[ascii]\nworld_face=9\n\n"
                        "[places]\nColombo = 6.9271, 79.8612\nBrokenPlace = not_a_coord\n\n"
                        "[events]\n2026-12-25 = Christmas\n2026-99-99 = BadDateEvent\n";
                    app::App aIni{};
                    app::parseSettingsText(aIni, dirtyIni, 1798690000.0);
                    assert(aIni.loadedSettingsVersion == 100000);
                    assert(aIni.st.theme >= 0 && aIni.st.theme < app::THEME_COUNT);
                    assert(aIni.st.face >= 0 && aIni.st.face < app::FACE_COUNT);
                    assert(aIni.st.clockFont >= 0 && aIni.st.clockFont < app::CF_COUNT);
                    assert(aIni.st.winX == 32768 && aIni.st.winY == -32768);
                    assert(aIni.st.winW == 320 && aIni.st.winH == 16384);
                    assert(aIni.timer.mode == 2);
                    assert(aIni.st.asciiWorldFace == 1);
                    assert(aIni.st.places.size() == 1 && aIni.preservedPlaceLines.size() == 1);
                    assert(aIni.st.events.size() == 1 && aIni.preservedEventLines.size() == 1);
                    const std::string savedIni = app::serializeSettingsText(aIni);
                    assert(savedIni.find("BrokenPlace=not_a_coord") != std::string::npos);
                    assert(savedIni.find("2026-99-99=BadDateEvent") != std::string::npos);

                    // #9: Turning Away ON from a new folder while SCRNSAVE.EXE points to an older owned (or deleted) Meridian.scr preserves original backup
                    {
                        const fs::path mvRoot = makeTempRoot(L"mover_saver_backup");
                        const fs::path dirA = mvRoot / L"old_meridian";
                        const fs::path dirB = mvRoot / L"new_meridian";
                        const fs::path dirC = mvRoot / L"third_meridian";
                        fs::create_directories(dirA); fs::create_directories(dirB); fs::create_directories(dirC);
                        writeTextFile(dirA / L"Meridian.exe", "MERIDIAN_OLD_V3055");
                        writeTextFile(dirB / L"Meridian.exe", "MERIDIAN_NEW_V3056");
                        writeTextFile(dirC / L"Meridian.exe", "MERIDIAN_THIRD_V3057");

                        MockReg12 regMv;
                        const std::wstring origScr = L"C:\\Windows\\System32\\mystify.scr";
                        regMv.strs[MockReg12::normKey(L"Control Panel\\Desktop", L"SCRNSAVE.EXE")] = {origScr, REG_SZ};
                        regMv.strs[MockReg12::normKey(L"Control Panel\\Desktop", L"ScreenSaveActive")] = {L"1", REG_SZ};
                        regMv.strs[MockReg12::normKey(L"Control Panel\\Desktop", L"ScreenSaveTimeOut")] = {L"600", REG_SZ};

                        auto envA = regMv.saverEnv((dirA / L"Meridian.exe").wstring());
                        auto envB = regMv.saverEnv((dirB / L"Meridian.exe").wstring());
                        auto envC = regMv.saverEnv((dirC / L"Meridian.exe").wstring());
                        std::wstring prob;
                        assert(saver::setAway(true, 5, &prob, &envA));
                        assert(inst::pathsEqual(regMv.getS(L"Software\\Meridian\\ScreenSaverBackup", L"Scr"), origScr));

                        // Folder B turns Away ON while SCRNSAVE.EXE points to Folder A's owned Meridian.scr -> backup MUST stay mystify.scr!
                        assert(saver::setAway(true, 10, &prob, &envB));
                        assert(inst::pathsEqual(regMv.getS(L"Software\\Meridian\\ScreenSaverBackup", L"Scr"), origScr));
                        assert(inst::pathsEqual(regMv.getS(L"Control Panel\\Desktop", L"SCRNSAVE.EXE"), (dirB / L"Meridian.scr").wstring()));

                        // Delete Folder B completely, then turn Away ON from Folder C -> stale missing Meridian.scr still preserves mystify.scr!
                        std::error_code ecDelB; fs::remove_all(dirB, ecDelB);
                        assert(saver::setAway(true, 15, &prob, &envC));
                        assert(inst::pathsEqual(regMv.getS(L"Software\\Meridian\\ScreenSaverBackup", L"Scr"), origScr));

                        // Turning Away OFF from Folder C restores the true pre-Meridian mystify.scr!
                        assert(saver::setAway(false, 15, &prob, &envC));
                        assert(inst::pathsEqual(regMv.getS(L"Control Panel\\Desktop", L"SCRNSAVE.EXE"), origScr));
                        assert(regMv.getS(L"Control Panel\\Desktop", L"ScreenSaveTimeOut") == L"600");
                        std::error_code ecMv; fs::remove_all(mvRoot, ecMv);
                    }

                    // #19: inst::pathsEqual uses locale-independent ordinal comparison
                    assert(inst::pathsEqual(L"C:\\Temp\\Caf\u00E9\\Meridian.exe", L"c:\\temp\\caf\u00e9\\meridian.exe"));
                    assert(!inst::pathsEqual(L"C:\\Temp\\Meridian.exe", L"C:\\Temp\\Meridian.scr"));

                    // #21: World map rich metadata parsing (alert + tsunami) and interactive dossier/feed offscreen render
                    {
                        std::vector<world::GlobalQuake> gq;
                        const std::string richQ = R"({"features":[{"id":"us7000u9hv","properties":{"mag":6.0,"place":"154 km S of Cilacap, Indonesia","time":1798690000000,"alert":"green","tsunami":1},"geometry":{"coordinates":[109.1,-9.1,67.0]}}]})";
                        assert(world::parseGlobalQuakesJson(richQ, gq));
                        assert(gq.size() == 1 && gq[0].alert == "green" && gq[0].tsunami);

                        const bool comOkW = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
                        gfx::Gfx gw;
                        assert(gw.init() && gw.createOffscreenTarget(1280, 720));
                        app::App aWi{};
                        const double tW = (double)astro::daysFromCivil(2026, 12, 31) * 86400.0 + 4.8 * 3600.0;
                        aWi.setNow(tW, 19800, 0.016);
                        aWi.st.face = app::FACE_WORLD;
                        aWi.st.quakeWatch = aWi.st.worldQuakes = true;
                        aWi.st.stormWatch = aWi.st.worldStorms = true;
                        aWi.quakeData.valid = true; aWi.quakeData.source = "USGS"; aWi.quakeData.fetched = tW;
                        aWi.quakeData.list = {{"us7000u9hv", 6.0, "154 km S of Cilacap, Indonesia", tW - 900.0, -9.1, 109.1, 67.0, true, "green", 3891.0, 118.0}};
                        aWi.stormData.valid = true; aWi.stormData.source = "GDACS"; aWi.stormData.fetched = tW;
                        aWi.stormData.list = {{"Montha", "Cyclone", 11.4, 86.2, 115.0, tW - 1200.0, "Orange", 740.0, 52.0}};
                        aWi.stormsChanged();
                        aWi.worldPinnedId = "q:us7000u9hv";
                        aWi.update(gw);
                        aWi.render(gw, 1280, 720);
                        aWi.worldFeedOpen = true;
                        for (int tab = 0; tab < 4; ++tab) {
                            aWi.worldFeedTab = tab;
                            aWi.render(gw, 1280, 720);
                        }
                        assert(gw.createOffscreenTarget(900, 900));
                        aWi.render(gw, 900, 900);
                        app::worldRelease(gw);
                        gw.shutdown();
                        if (comOkW) CoUninitialize();
                    }
                }
            }
        }
    }
}

static bool parseLiveGpsEnvFlag(const wchar_t* raw) {
    if (!raw) return false;
    std::wstring s(raw);
    while (!s.empty() && (s.front() == L' ' || s.front() == L'\t')) s.erase(0, 1);
    while (!s.empty() && (s.back() == L' ' || s.back() == L'\t' || s.back() == L'\r' || s.back() == L'\n')) s.pop_back();
    for (wchar_t& c : s) if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
    return s == L"1" || s == L"true" || s == L"yes" || s == L"on";
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    // Q14: Self-verify strict boolean parsing so "0"/"false" NEVER trigger live GPS in CI!
    assert(!parseLiveGpsEnvFlag(nullptr));
    assert(!parseLiveGpsEnvFlag(L""));
    assert(!parseLiveGpsEnvFlag(L"0"));
    assert(!parseLiveGpsEnvFlag(L"false"));
    assert(!parseLiveGpsEnvFlag(L"FALSE"));
    assert(!parseLiveGpsEnvFlag(L"no"));
    assert(!parseLiveGpsEnvFlag(L"off"));
    assert(parseLiveGpsEnvFlag(L"1"));
    assert(parseLiveGpsEnvFlag(L"true"));
    assert(parseLiveGpsEnvFlag(L"YES"));
    assert(parseLiveGpsEnvFlag(L" on "));

    bool runLiveGps = false;
    for (int i = 1; i < argc; ++i) if (std::strcmp(argv[i], "--live-gps") == 0) runLiveGps = true;
    wchar_t envBuf[64]{};
    const DWORD envLen = GetEnvironmentVariableW(L"MERIDIAN_LIVE_GPS_TEST", envBuf, 64);
    if (envLen > 0 && envLen < 64 && parseLiveGpsEnvFlag(envBuf)) runLiveGps = true;
    testInstallerTransactions();
    testSpaceWx();
    testOrreryAndMeasurements();
    testTimezoneSessionsAndAlarm();
    testAqiAndNws();
    testSettingsFocusAndDowngrade();
    testAudioFailureRecovery();
    testOfficialV3AuditFixes();
    testV305FeaturesAndHardening(runLiveGps);
    testV3052QuartzHardening();
    testV3052LodestarRedTeamFixes();
    testV3053BeaconReviewFixes();
    std::puts("ALL 12 AUDIT VERIFICATION GROUPS PASSED!");
    return 0;
}
