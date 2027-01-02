// Regression tests for Meridian 2.9.5 ("Anchor") fixes: air-cache isolation, strict weather parsing, optional null vs zero.
#include "weather.h"
#include "storms.h"
#include <cstdio>
#include <cmath>
#include <string>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

int main() {
    // 1. Air quality cache must reject mismatched coordinates, stale entries and untagged legacy JSON
    {
        const std::string colomboAir = R"({"current":{"us_aqi":177,"pm2_5":68.2,"pm10":95.1}})";
        const double t0 = 1763700000.0;
        const std::string tagged = weather::formatAirCache(6.9271, 79.8612, t0, colomboAir);

        weather::Data london;
        std::string err;
        // Must NOT accept Colombo AQI for London
        CHECK(!weather::parseAirCache(tagged, 51.5072, -0.1276, t0 + 60.0, 6 * 3600.0, london, err));
        CHECK(!london.hasAir);

        // Must NOT accept stale Colombo AQI (> 6 hours old)
        weather::Data colStale;
        CHECK(!weather::parseAirCache(tagged, 6.9271, 79.8612, t0 + 7 * 3600.0, 6 * 3600.0, colStale, err));
        CHECK(!colStale.hasAir);

        // Must NOT accept untagged headerless JSON
        weather::Data untagged;
        CHECK(!weather::parseAirCache(colomboAir, 6.9271, 79.8612, t0 + 60.0, 6 * 3600.0, untagged, err));
        CHECK(!untagged.hasAir);

        // MUST accept fresh matching-city AQI
        weather::Data colOk;
        CHECK(weather::parseAirCache(tagged, 6.9271, 79.8612, t0 + 300.0, 6 * 3600.0, colOk, err));
        CHECK(colOk.hasAir && std::fabs(colOk.aqi - 177.0) < 0.01);
    }

    // 2. Open-Meteo response with null temperature_2m or null weather_code MUST be rejected (not accepted as 0C Clear sky)
    {
        const std::string nullBoth = R"({"utc_offset_seconds":0,"current":{"time":"2026-11-21T12:00","temperature_2m":null,"weather_code":null}})";
        const std::string nullCode = R"({"utc_offset_seconds":0,"current":{"time":"2026-11-21T12:00","temperature_2m":12.5,"weather_code":null}})";
        const std::string nullTemp = R"({"utc_offset_seconds":0,"current":{"time":"2026-11-21T12:00","temperature_2m":null,"weather_code":2}})";
        weather::Data d; std::string err;
        CHECK(!weather::parseForecast(nullBoth, d, err));
        CHECK(!weather::parseForecast(nullCode, d, err));
        CHECK(!weather::parseForecast(nullTemp, d, err));
    }

    // 3. Real zero readings must stay valid while absent/null optional fields are marked unavailable
    {
        const std::string realZero = R"({"utc_offset_seconds":0,"current":{"time":"2026-11-21T12:00","temperature_2m":0,"weather_code":0,"relative_humidity_2m":null,"wind_speed_10m":0,"cloud_cover":null,"is_day":1}})";
        weather::Data d; std::string err;
        CHECK(weather::parseForecast(realZero, d, err));
        CHECK(d.valid);
        CHECK(std::fabs(d.cur.temp - 0.0) < 1e-6);
        CHECK(d.cur.code == 0);
        CHECK(!d.cur.hasHumidity);
        CHECK(d.cur.hasWind && std::fabs(d.cur.wind - 0.0) < 1e-6);
        CHECK(!d.cur.hasCloud);
    }

    // 4. wttr.in missing temp_C must be rejected
    {
        const std::string badWttr = R"({"current_condition":[{"temp_C":"","weatherCode":"113"}],"weather":[{"date":"2026-11-21","hourly":[{"time":"0","tempC":"20"},{"time":"300","tempC":"21"}]}]})";
        weather::Data d; std::string err;
        CHECK(!weather::parseProvider(weather::PV_WTTR, badWttr, 51.5, -0.1, d, err));
    }

    // 5. NWS probability-aware nwsCode: low-pop "Slight Chance Showers And Thunderstorms" stays dry, high-pop scales rain
    {
        std::string nwsLow = R"({"properties":{"periods":[)";
        for (int h = 0; h < 20; ++h) {
            if (h) nwsLow += ",";
            char buf[384];
            std::snprintf(buf, sizeof(buf),
                R"({"startTime":"2026-11-21T%02d:00:00-05:00","temperature":70,"temperatureUnit":"F","windSpeed":"8 mph","windDirection":"SW","probabilityOfPrecipitation":{"unitCode":"wmoUnit:percent","value":10},"shortForecast":"Slight Chance Showers And Thunderstorms","isDaytime":true})",
                h);
            nwsLow += buf;
        }
        nwsLow += "]}}";
        weather::Data dl; dl.utcOffset = -18000; dl.hasUtcOffset = true;
        std::string err;
        CHECK(weather::parseProvider(weather::PV_NWS, nwsLow, 40.71, -74.01, dl, err));
        CHECK(dl.cur.code <= 3 && dl.cur.precip == 0.0);
        for (const auto& hr : dl.hourly) { CHECK(hr.code <= 3); CHECK(hr.precip == 0.0); }
        const std::string sumDry = weather::summarize(dl, dl.hourly.front().t, -18000, false, true);
        CHECK(sumDry.find("Rain") == std::string::npos && sumDry.find("rain") == std::string::npos);

        // Null PoP with "Slight Chance" qualifier also stays dry; high PoP "Thunderstorms" produces WMO 95 + scaled precip
        const std::string nwsMix = R"({"properties":{"periods":[
            {"startTime":"2026-11-21T10:00:00-05:00","temperature":72,"temperatureUnit":"F","windSpeed":"10 mph","windDirection":"S","probabilityOfPrecipitation":{"value":null},"shortForecast":"Slight Chance Thunderstorms","isDaytime":true},
            {"startTime":"2026-11-21T11:00:00-05:00","temperature":72,"temperatureUnit":"F","windSpeed":"10 mph","windDirection":"S","probabilityOfPrecipitation":{"value":40},"shortForecast":"Chance Showers","isDaytime":true},
            {"startTime":"2026-11-21T12:00:00-05:00","temperature":74,"temperatureUnit":"F","windSpeed":"15 mph","windDirection":"S","probabilityOfPrecipitation":{"value":75},"shortForecast":"Thunderstorms","isDaytime":true}
        ]}})";
        weather::Data dm; dm.utcOffset = -18000; dm.hasUtcOffset = true;
        CHECK(weather::parseProvider(weather::PV_NWS, nwsMix, 40.71, -74.01, dm, err));
        CHECK(dm.hourly.size() >= 3);
        CHECK(dm.hourly[0].code <= 3 && dm.hourly[0].precip == 0.0);
        CHECK(dm.hourly[1].code == 80 && std::fabs(dm.hourly[1].precip - 1.8 * 0.40) < 0.05);
        CHECK(dm.hourly[2].code == 95 && std::fabs(dm.hourly[2].precip - 3.0 * 0.75) < 0.05);
    }

    // 6. Bright Sky UTC (+00:00) timestamps bucket daily highs/lows by local timezone (+05:30), NOT UTC
    {
        std::string bs = R"({"weather":[)";
        const double startUtc = 1795200000.0; // 2026-11-21T00:00:00Z -> 05:30 local (+05:30)
        // Build 48 hourly UTC samples: local Nov 21 = 20 C, local Nov 22 early hours (19:00Z & 20:00Z = 00:30 & 01:30 local) = 38 C spike!
        for (int h = 0; h < 48; ++h) {
            if (h) bs += ",";
            const int day = 21 + (h / 24);
            const int hr = h % 24;
            const double temp = (h < 19) ? 20.0 : ((h == 19 || h == 20) ? 38.0 : 30.0);
            char buf[256];
            std::snprintf(buf, sizeof(buf),
                R"({"timestamp":"2026-11-%02dT%02d:00:00+00:00","temperature":%.1f,"relative_humidity":70,"cloud_cover":25,"wind_speed":10,"precipitation":0,"condition":"dry","icon":"partly-cloudy-day"})",
                day, hr, temp);
            bs += buf;
        }
        bs += "]}";
        weather::Data db; db.utcOffset = 19800; db.hasUtcOffset = true;
        std::string err;
        auto tzColombo = [](double) -> int { return 19800; };
        CHECK(weather::parseProvider(weather::PV_BRIGHTSKY, bs, 6.9271, 79.8612, db, err, tzColombo));
        CHECK(db.daily.size() >= 2);
        // Local Nov 21 must NOT absorb the 19:00Z (00:30 Nov 22 local) 38 C sample!
        CHECK(db.daily[0].tmax < 21.0);
        CHECK(db.daily[1].tmax > 37.5);
        (void)startUtc;

        // Explicit non-zero Bright Sky offset (+02:00) is honored directly
        const std::string bsOff = R"({"weather":[
            {"timestamp":"2026-11-21T10:00:00+02:00","temperature":12.0,"cloud_cover":10,"wind_speed":5,"precipitation":0,"condition":"dry","icon":"clear-day"},
            {"timestamp":"2026-11-21T11:00:00+02:00","temperature":14.0,"cloud_cover":10,"wind_speed":5,"precipitation":0,"condition":"dry","icon":"clear-day"}
        ]})";
        weather::Data db2;
        CHECK(weather::parseProvider(weather::PV_BRIGHTSKY, bsOff, 52.52, 13.40, db2, err));
        CHECK(db2.utcOffset == 7200 && db2.hasUtcOffset);
    }

    // 7. wttr.in reads max(chanceofrain, chanceofsnow) so snow probability is preserved
    {
        const std::string snowWttr =
            R"({"current_condition":[{"temp_C":"-3","FeelsLikeC":"-8","humidity":"85","pressure":"1008","windspeedKmph":"20","winddirDegree":"10","cloudcover":"90","precipMM":"1.2","weatherCode":"332","observation_time":"12:00 PM","localObsDateTime":"2026-11-21 12:00 PM"}],)"
            R"("weather":[{"date":"2026-11-21","maxtempC":"-1","mintempC":"-6","uvIndex":"1","hourly":[)"
            R"({"time":"900","tempC":"-4","FeelsLikeC":"-9","chanceofrain":"0","chanceofsnow":"85","precipMM":"1.5","windspeedKmph":"20","cloudcover":"90","humidity":"85","weatherCode":"332"},)"
            R"({"time":"1200","tempC":"-3","FeelsLikeC":"-8","chanceofrain":"0","chanceofsnow":"90","precipMM":"1.8","windspeedKmph":"22","cloudcover":"95","humidity":"86","weatherCode":"332"})"
            R"(]}]})";
        weather::Data ds; std::string err;
        CHECK(weather::parseProvider(weather::PV_WTTR, snowWttr, 51.5, 0.0, ds, err));
        CHECK(ds.valid && !ds.hourly.empty());
        bool sawSnowProb = false;
        for (const auto& hr : ds.hourly) if (hr.precipProb >= 85.0) sawSnowProb = true;
        CHECK(sawSnowProb);
    }

    // 8. storms::parseTime rejects oversized/corrupt numeric runs while accepting valid ISO-8601 timestamps
    {
        const double now = 1791612000.0; // 2026-10-10T06:00:00Z
        const std::string badTs =
            R"({"events":[{"title":"Tropical Storm BadYear","geometry":[{"date":"20260000000000000000-10-10T06:00:00Z","type":"Point","coordinates":[85.0,12.0]}]},)"
            R"({"title":"Tropical Storm BadHour","geometry":[{"date":"2026-10-10T123456:00:00Z","type":"Point","coordinates":[85.0,12.0]}]},)"
            R"({"title":"Tropical Storm Valid","geometry":[{"date":"2026-10-10T06:00:00+05:30","type":"Point","coordinates":[85.0,12.0]}]}]})";
        std::vector<storms::Storm> out; std::string err;
        CHECK(storms::parseEonet(badTs, now, out, err));
        CHECK(out.size() == 1 && out[0].name == "Valid");
    }

    if (failures) { std::printf("%d check(s) failed\n", failures); return 1; }
    std::printf("regression_295_test: all checks passed\n");
    return 0;
}
