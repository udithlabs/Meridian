// g++ -std=c++17 -I src tests/alarm_test.cpp src/astro.cpp -o alarm_test && ./alarm_test
// Checks util::nextLocalClockTime against a fake place that follows US daylight-saving rules (UTC-5 standard, UTC-4 summer;
// 2026: clocks go ahead on 8 March at 02:00 local, back on 1 November at 02:00 local) and one with no daylight saving.
#include "util.h"
#include <cstdio>
static int fails = 0;
static double utc(int y, int m, int d, int hh, int mm) { return (double)astro::daysFromCivil(y, m, d) * 86400.0 + hh * 3600.0 + mm * 60.0; }
// US Eastern 2026
static int eastern(double t) {
    const double start = utc(2026, 3, 8, 7, 0);      // 02:00 EST = 07:00 UTC
    const double end   = utc(2026, 11, 1, 6, 0);     // 02:00 EDT = 06:00 UTC
    return (t >= start && t < end) ? -4 * 3600 : -5 * 3600;
}
static int colombo(double) { return 5 * 3600 + 1800; }
static int kathmandu(double) { return 5 * 3600 + 2700; }
template <class F> static void check(const char* what, double now, int minutes, F off, double want) {
    double got = util::nextLocalClockTime(now, minutes, off);
    if (std::fabs(got - want) > 0.5) {
        util::LocalTime g = util::toLocal(got, off(got)), w = util::toLocal(want, off(want));
        printf("FAIL %s: got %04d-%02d-%02d %02d:%02d local (unix %.0f), wanted %04d-%02d-%02d %02d:%02d (unix %.0f)\n", what, g.y, g.m, g.d, g.hh, g.mm, got, w.y, w.m, w.d, w.hh, w.mm, want);
        ++fails;
    }
}
int main() {
    // plain day, no daylight saving
    check("colombo later today", utc(2026, 11, 7, 3, 0), 7 * 60 + 0, colombo, utc(2026, 11, 7, 1, 30) + 86400.0);   // 03:00Z = 08:30 local -> next 07:00 is tomorrow
    check("colombo this morning", utc(2026, 11, 6, 22, 0), 7 * 60, colombo, utc(2026, 11, 7, 1, 30));               // 03:30 local now -> 07:00 local today
    check("kathmandu", utc(2026, 11, 7, 0, 0), 6 * 60 + 30, kathmandu, utc(2026, 11, 7, 0, 45));                   // 05:45 local now, 06:30 local = 00:45Z
    check("exactly now moves to tomorrow", utc(2026, 11, 7, 1, 30), 7 * 60, colombo, utc(2026, 11, 7, 1, 30) + 86400.0);

    // the night the clocks go ahead (8 March 2026): the old code (midnight + 7 h + 86400) was an hour late or early
    // alarm 07:00, armed at 22:00 EST on 7 March. 07:00 EDT on the 8th = 11:00 UTC (EST would have been 12:00 UTC)
    check("spring forward, 07:00", utc(2026, 3, 8, 3, 0), 7 * 60, eastern, utc(2026, 3, 8, 11, 0));
    // armed at 00:30 EST on the 8th, before the change: still 07:00 EDT
    check("spring forward, armed after midnight", utc(2026, 3, 8, 5, 30), 7 * 60, eastern, utc(2026, 3, 8, 11, 0));
    // 02:30 on 8 March never happens: it rings when the old clock would have shown it (07:30 UTC = 03:30 EDT)
    check("spring forward, skipped 02:30", utc(2026, 3, 8, 3, 0), 2 * 60 + 30, eastern, utc(2026, 3, 8, 7, 30));
    // the day after the change is plain again
    check("after spring forward", utc(2026, 3, 8, 12, 0), 7 * 60, eastern, utc(2026, 3, 9, 11, 0));
    // the time that is right on the edge: 03:00 EDT exists, 02:00 does not
    check("spring forward, 03:00", utc(2026, 3, 8, 3, 0), 3 * 60, eastern, utc(2026, 3, 8, 7, 0));
    check("spring forward, 02:00 (the first skipped minute)", utc(2026, 3, 8, 3, 0), 2 * 60, eastern, utc(2026, 3, 8, 7, 0));

    // the night the clocks go back (1 November 2026)
    // 07:00 EST on the 1st = 12:00 UTC (EDT would have been 11:00 UTC)
    check("fall back, 07:00", utc(2026, 11, 1, 3, 0), 7 * 60, eastern, utc(2026, 11, 1, 12, 0));
    // 01:30 happens twice on the 1st: first at 05:30 UTC (EDT), then at 06:30 UTC (EST). Armed before it -> the first one
    check("fall back, 01:30 first time", utc(2026, 11, 1, 3, 0), 1 * 60 + 30, eastern, utc(2026, 11, 1, 5, 30));
    // armed between the two -> the second one
    check("fall back, 01:30 second time", utc(2026, 11, 1, 6, 0), 1 * 60 + 30, eastern, utc(2026, 11, 1, 6, 30));
    // armed after both -> tomorrow (01:30 EST on the 2nd = 06:30 UTC)
    check("fall back, 01:30 after both", utc(2026, 11, 1, 7, 0), 1 * 60 + 30, eastern, utc(2026, 11, 2, 6, 30));
    // the evening before: 23:00 on 31 October is still EDT = 03:00 UTC on the 1st
    check("fall back, evening before", utc(2026, 10, 31, 20, 0), 23 * 60, eastern, utc(2026, 11, 1, 3, 0));

    // sweep: every minute of the day, armed at a spread of moments over a whole year, the answer is always in the future, within
    // 25 hours, and (when that wall-clock minute exists) the clock really shows it
    int bad = 0;
    for (int m = 0; m < 1440; m += 7)
        for (double now = utc(2026, 1, 1, 0, 0); now < utc(2027, 1, 1, 0, 0); now += 3 * 3600.0 + 1234.0) {
            double got = util::nextLocalClockTime(now, m, eastern);
            if (got <= now || got - now > 25 * 3600.0 + 1) { ++bad; continue; }
            util::LocalTime L = util::toLocal(got, eastern(got));
            const bool gapMinute = (got >= utc(2026, 3, 8, 7, 0) && got < utc(2026, 3, 8, 8, 0));   // the hour right after the skipped one
            if (L.hh * 60 + L.mm != m && !gapMinute) ++bad;
        }
    if (bad) { printf("FAIL sweep: %d bad answers\n", bad); ++fails; }

    // Manual wall-clock adjustments vs small NTP boundary ticks (adjustAlarmForClockStep)
    {
        // Alarm for 07:00 EST on 2026-01-15 (= 12:00 UTC), armed at 06:00 EST (= 11:00 UTC)
        const double t6 = utc(2026, 1, 15, 11, 0);
        const double t7 = utc(2026, 1, 15, 12, 0);
        double at = util::nextLocalClockTime(t6, 7 * 60, eastern);
        int tz = eastern(t6);
        if (std::fabs(at - t7) > 0.5) { printf("FAIL clockstep setup\n"); ++fails; }

        // Forward manual jump +2h (06:00 -> 08:00): re-arms to tomorrow 07:00 instead of ringing immediately at 08:00
        double atFwd = at; int tzFwd = tz;
        const bool rearmedFwd = util::adjustAlarmForClockStep(t6 + 7200.0, +7200.0, 7 * 60, atFwd, tzFwd, eastern);
        if (!rearmedFwd || std::fabs(atFwd - (t7 + 86400.0)) > 0.5) {
            printf("FAIL clockstep forward +2h: rearmed=%d at=%.0f\n", (int)rearmedFwd, atFwd); ++fails;
        }

        // Backward manual jump -24h (Jan 15 06:00 -> Jan 14 06:00): pulls alarm back to Jan 14 07:00 (not 25h late)
        double atBack = at; int tzBack = tz;
        const bool rearmedBack = util::adjustAlarmForClockStep(t6 - 86400.0, -86400.0, 7 * 60, atBack, tzBack, eastern);
        if (!rearmedBack || std::fabs(atBack - (t7 - 86400.0)) > 0.5) {
            printf("FAIL clockstep backward -24h: rearmed=%d at=%.0f\n", (int)rearmedBack, atBack); ++fails;
        }

        // Backward jump within same morning (06:00 -> 05:00): stays Jan 15 07:00
        double atBack1h = at; int tzBack1h = tz;
        util::adjustAlarmForClockStep(t6 - 3600.0, -3600.0, 7 * 60, atBack1h, tzBack1h, eastern);
        if (std::fabs(atBack1h - t7) > 0.5) {
            printf("FAIL clockstep backward -1h: at=%.0f\n", atBack1h); ++fails;
        }

        // Small forward NTP tick (+0.5s) right across 07:00:00 (06:59:59.8 -> 07:00:00.3): must NOT skip today's alarm!
        double atNtp = at; int tzNtp = tz;
        const bool rearmedNtp = util::adjustAlarmForClockStep(t7 + 0.3, +0.5, 7 * 60, atNtp, tzNtp, eastern);
        if (rearmedNtp || std::fabs(atNtp - t7) > 0.5) {
            printf("FAIL clockstep NTP +0.5s skipped alarm: rearmed=%d at=%.0f\n", (int)rearmedNtp, atNtp); ++fails;
        }
    }

    // Missed alarm threshold after sleep (>10 min past alarmAt -> notice, never late siren)
    {
        const double t7 = utc(2026, 1, 15, 12, 0);
        if (util::isAlarmMissed(t7, t7)) { printf("FAIL missed at +0s\n"); ++fails; }
        if (util::isAlarmMissed(t7 + 599.0, t7)) { printf("FAIL missed at +599s\n"); ++fails; }
        if (!util::isAlarmMissed(t7 + 601.0, t7)) { printf("FAIL not missed at +601s\n"); ++fails; }
        if (!util::isAlarmMissed(t7 + 8 * 3600.0, t7)) { printf("FAIL not missed at +8h\n"); ++fails; }
        if (util::isAlarmMissed(t7 + 3600.0, 0.0)) { printf("FAIL missed with alarmAt=0\n"); ++fails; }
    }

    // util::phase precision at large Unix timestamps (~1.8e9s): 60fps animation must step smoothly every frame
    {
        const double baseNow = 1800000000.0;
        float prev = -1.f;
        int distinct = 0;
        for (int f = 0; f < 600; ++f) {
            const double t = baseNow + f / 60.0;
            const float p = util::phase(t, 3.0);
            if (!(p >= 0.f && p < 6.283186f)) { printf("FAIL phase range %.6f\n", p); ++fails; break; }
            if (p != prev) ++distinct;
            prev = p;
        }
        if (distinct < 595) { printf("FAIL phase froze at 1.8e9: only %d/600 distinct\n", distinct); ++fails; }
        // Scrolling period & negative offset stay inside [0, period)
        const float sc = util::phase(baseNow + 0.125, 22.0, -50.0, 50.0);
        if (!(sc >= 0.f && sc < 50.f)) { printf("FAIL phase scroll range %.6f\n", sc); ++fails; }
        if (util::phase(baseNow, 1.0, 0.0, 0.0) != 0.f) { printf("FAIL phase zero period\n"); ++fails; }
    }

    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
