// Portable unit tests for Meridian opt-in Earthquake Alerts (quakes.h / quakes.cpp).
#include "quakes.h"
#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <thread>

int main() {
    // 1. Haversine distance & bearing sanity (Colombo -> Galle ~107 km SSE; Greenwich -> Paris ~344 km SE)
    {
        const double d1 = quakes::distanceKm(6.9271, 79.8612, 6.0535, 80.2210);
        assert(d1 > 100.0 && d1 < 115.0);
        const double b1 = quakes::bearingDeg(6.9271, 79.8612, 6.0535, 80.2210);
        assert(b1 > 145.0 && b1 < 175.0);
        assert(std::string(quakes::compass(b1)) == "S" || std::string(quakes::compass(b1)) == "SE");

        const double d2 = quakes::distanceKm(51.4769, 0.0, 48.8566, 2.3522);
        assert(d2 > 330.0 && d2 < 355.0);
        assert(std::string(quakes::compass(quakes::bearingDeg(51.4769, 0.0, 48.8566, 2.3522))) == "SE");
        assert(quakes::distanceKm(0.0, 0.0, 0.0, 0.0) == 0.0);
    }

    // 2. USGS GeoJSON parsing: valid earthquakes, quarry blast rejection, null mag rejection, future timestamp rejection
    {
        const double now = 1795500000.0; // seconds
        const std::string json =
            R"({"type":"FeatureCollection","features":[)"
            R"({"type":"Feature","id":"us7000good1","properties":{"mag":5.4,"place":"95 km SW of Galle, Sri Lanka","time":1795499700000,"tsunami":0,"alert":"yellow","type":"earthquake"},"geometry":{"type":"Point","coordinates":[79.60,5.40,18.5]}},)"
            R"({"type":"Feature","id":"us7000tsun","properties":{"mag":7.2,"place":"Indian Ocean Ridge","time":1795499400000,"tsunami":1,"alert":"red","type":"earthquake"},"geometry":{"type":"Point","coordinates":[81.50,3.80,10.0]}},)"
            R"({"type":"Feature","id":"us7000quarry","properties":{"mag":4.8,"place":"Quarry Blast","time":1795499800000,"tsunami":0,"type":"quarry blast"},"geometry":{"type":"Point","coordinates":[79.90,6.90,0.0]}},)"
            R"({"type":"Feature","id":"us7000nullmag","properties":{"mag":null,"place":"Null mag","time":1795499800000,"type":"earthquake"},"geometry":{"type":"Point","coordinates":[79.90,6.90,5.0]}},)"
            R"({"type":"Feature","id":"us7000future","properties":{"mag":6.1,"place":"Corrupt future","time":1795600000000,"type":"earthquake"},"geometry":{"type":"Point","coordinates":[79.90,6.90,10.0]}},)"
            R"({"type":"Feature","id":"us7000far","properties":{"mag":6.8,"place":"Near coast of Chile","time":1795499900000,"tsunami":0,"type":"earthquake"},"geometry":{"type":"Point","coordinates":[-71.50,-33.00,35.0]}},)"
            R"({"type":"Feature","id":"us7000old","properties":{"mag":5.8,"place":"Old tremor","time":1795300000000,"tsunami":0,"type":"earthquake"},"geometry":{"type":"Point","coordinates":[79.85,6.92,12.0]}})"
            R"(]})";

        quakes::Data data;
        std::string err;
        assert(quakes::parseUsgsGeoJson(json, now, data, err));
        assert(data.valid);
        assert(data.source == "USGS");
        // quarry, nullmag, future rejected -> 4 valid events remain
        assert(data.list.size() == 4);

        // Local filtering around Colombo (6.9271, 79.8612) within 500 km, minMag 4.5, maxAge 24h
        const auto near = quakes::filterNear(data.list, 6.9271, 79.8612, 500.0, 4.5, now, 24.0 * 3600.0);
        // far (Chile) & old (>24h) excluded; good1 (~172 km) and tsun (~392 km) remain, sorted newest first!
        assert(near.size() == 2);
        assert(near[0].id == "us7000good1");
        assert(near[1].id == "us7000tsun");
        assert(near[1].tsunami);
        assert(near[0].distKm > 150.0 && near[0].distKm < 200.0);
        assert(near[1].distKm > 350.0 && near[1].distKm < 450.0);

        // Tighter minMag 6.0 keeps only the M7.2 tsunami event
        const auto strong = quakes::filterNear(data.list, 6.9271, 79.8612, 500.0, 6.0, now, 24.0 * 3600.0);
        assert(strong.size() == 1 && strong[0].id == "us7000tsun");

        // Tighter radius 250 km excludes Indian Ocean Ridge (~392 km)
        const auto close = quakes::filterNear(data.list, 6.9271, 79.8612, 250.0, 4.5, now, 24.0 * 3600.0);
        assert(close.size() == 1 && close[0].id == "us7000good1");

        // Formatting helpers (R01 & Q13: USGS/Earthquakes Canada magnitude scale; tsunami flag never makes a tsunami alert/advisory)
        assert(!quakes::where(near[0]).empty());
        assert(quakes::ageText(now - 30.0, now) == "just now");
        assert(quakes::ageText(now - 300.0, now) == "5m ago");
        assert(quakes::ageText(now - 7200.0, now) == "2h ago");
        assert(std::string(quakes::severityLabel(8.1, true))  == "GREAT EARTHQUAKE");
        assert(std::string(quakes::severityLabel(8.0, false)) == "GREAT EARTHQUAKE");
        assert(std::string(quakes::severityLabel(7.9, false)) == "MAJOR EARTHQUAKE");
        assert(std::string(quakes::severityLabel(7.2, true))  == "MAJOR EARTHQUAKE");
        assert(std::string(quakes::severityLabel(7.0, false)) == "MAJOR EARTHQUAKE");
        assert(std::string(quakes::severityLabel(6.9, false)) == "STRONG EARTHQUAKE");
        assert(std::string(quakes::severityLabel(6.6, false)) == "STRONG EARTHQUAKE");
        assert(std::string(quakes::severityLabel(6.0, false)) == "STRONG EARTHQUAKE");
        assert(std::string(quakes::severityLabel(5.9, false)) == "MODERATE EARTHQUAKE");
        assert(std::string(quakes::severityLabel(5.3, false)) == "MODERATE EARTHQUAKE");
        assert(std::string(quakes::severityLabel(5.0, false)) == "MODERATE EARTHQUAKE");
        assert(std::string(quakes::severityLabel(4.9, false)) == "LIGHT EARTHQUAKE");
        assert(std::string(quakes::severityLabel(4.0, false)) == "LIGHT EARTHQUAKE");
        assert(std::string(quakes::severityLabel(3.9, false)) == "MINOR EARTHQUAKE");
        assert(std::string(quakes::severityLabel(3.5, true))  == "MINOR EARTHQUAKE");
    }

    // 2b. R08: Strict weak ordering — all 6 permutations of 3 events 45s apart MUST produce identical sorted order
    {
        const double now = 1795500000.0;
        quakes::Quake a, b, c;
        a.id = "eq_a"; a.mag = 5.5; a.timeSec = now - 90.0; a.lat = 6.9; a.lon = 79.8;
        b.id = "eq_b"; b.mag = 5.0; b.timeSec = now - 45.0; b.lat = 6.9; b.lon = 79.8;
        c.id = "eq_c"; c.mag = 4.6; c.timeSec = now - 0.0;  c.lat = 6.9; c.lon = 79.8;
        const std::vector<std::vector<quakes::Quake>> perms = {
            {a, b, c}, {a, c, b}, {b, a, c}, {b, c, a}, {c, a, b}, {c, b, a}
        };
        for (const auto& perm : perms) {
            const auto sorted = quakes::filterNear(perm, 6.9, 79.8, 500.0, 4.5, now);
            assert(sorted.size() == 3);
            assert(sorted[0].id == "eq_c");
            assert(sorted[1].id == "eq_b");
            assert(sorted[2].id == "eq_a");
        }
    }

    // 3. Reject malformed JSON cleanly
    {
        quakes::Data d;
        std::string err;
        assert(!quakes::parseUsgsGeoJson("not json", 1795500000.0, d, err));
        assert(!quakes::parseUsgsGeoJson("{}", 1795500000.0, d, err));
        assert(!quakes::parseUsgsGeoJson("[]", 1795500000.0, d, err));
    }

    // 4. Privacy-first Poller lifecycle: starts OFF with ZERO fetches, fetches on opt-in, stops when disabled
    {
        std::atomic<int> calls{0};
        quakes::Poller poller;
        poller.pollIntervalSec = 60.0;
        poller.start(
            [&](double now, quakes::Data& out, std::string&) {
                calls.fetch_add(1);
                out.valid = true;
                out.fetched = now;
                out.source = "USGS";
                return true;
            },
            [] { return 1795500000.0; });

        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        assert(!poller.isEnabled());
        assert(calls.load() == 0); // ZERO network calls while opt-in toggle is OFF!

        // Enable opt-in -> immediately triggers fetch
        poller.configure(true);
        for (int i = 0; i < 100 && calls.load() < 1; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        assert(calls.load() == 1);
        assert(poller.isEnabled());

        // Turn OFF -> stays idle
        poller.configure(false);
        assert(!poller.isEnabled());
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        assert(calls.load() == 1);

        // Manual one-shot check still works if triggered
        poller.requestOneShot();
        for (int i = 0; i < 100 && calls.load() < 2; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        assert(calls.load() == 2);

        // Dynamic interval switch: calm 3h mode -> switching to fast interval wakes promptly without waiting 3h
        poller.configure(true, 10800.0);
        for (int i = 0; i < 100 && calls.load() < 3; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        assert(calls.load() == 3);
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        assert(calls.load() == 3); // calm 3h interval does not re-fetch
        poller.configure(true, 0.02); // switch to fast live interval -> elapsed (40ms) > 20ms -> wakes immediately!
        for (int i = 0; i < 100 && calls.load() < 4; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        assert(calls.load() >= 4);

        poller.stopAsync();
        assert(poller.finish(2000));
    }

    std::puts("quakes_test OK");
    return 0;
}
