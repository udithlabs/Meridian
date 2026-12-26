#include "today.h"
#include "holidays.h"
#include <algorithm>
#include <cmath>

using namespace astro;
using util::fmt;
using util::LocalTime;

namespace today {

namespace {

struct Observance { int m, d; const char* title; bool sl; };
const Observance OBS[] = {
    {1,1,"New Year's Day",false}, {1,4,"World Braille Day",false}, {1,24,"International Day of Education",false},
    {1,27,"International Holocaust Remembrance Day",false}, {2,2,"World Wetlands Day",false}, {2,4,"World Cancer Day",false},
    {2,4,"Independence Day",true}, {2,11,"International Day of Women and Girls in Science",false},
    {2,12,"Darwin Day",false},
    {2,13,"World Radio Day",false}, {2,14,"Valentine's Day",false}, {2,20,"World Day of Social Justice",false},
    {2,21,"International Mother Language Day",false}, {3,3,"World Wildlife Day",false},
    {3,8,"International Women's Day",false}, {3,14,"Pi Day",false}, {3,20,"International Day of Happiness",false},
    {3,21,"World Day for Glaciers",false}, {3,21,"World Poetry Day",false}, {3,22,"World Water Day",false}, {3,23,"World Meteorological Day",false},
    {3,24,"World Tuberculosis Day",false}, {4,1,"April Fools' Day",false}, {4,7,"World Health Day",false},
    {4,12,"Yuri's Night \xC2\xB7 International Day of Human Space Flight",false}, {4,13,"Sinhala and Tamil New Year's Eve",true},
    {4,14,"Sinhala and Tamil New Year",true}, {4,22,"Earth Day",false}, {4,23,"World Book Day",false},
    {5,1,"Labour Day",false}, {5,3,"World Press Freedom Day",false}, {5,4,"Star Wars Day",false},
    {5,12,"International Nurses Day",false}, {5,15,"International Day of Families",false}, {5,16,"International Day of Light",false},
    {5,17,"World Telecommunication and Information Society Day",false}, {5,20,"World Bee Day",false}, {5,22,"International Day for Biological Diversity",false},
    {5,31,"World No Tobacco Day",false}, {6,1,"Global Day of Parents",false}, {6,5,"World Environment Day",false},
    {6,8,"World Oceans Day",false}, {6,14,"World Blood Donor Day",false}, {6,17,"World Day to Combat Desertification and Drought",false}, {6,21,"International Day of Yoga",false},
    {6,30,"International Asteroid Day",false}, {7,11,"World Population Day",false},
    {7,18,"Nelson Mandela International Day",false}, {7,20,"International Moon Day",false}, {7,30,"International Day of Friendship",false},
    {8,12,"International Youth Day",false}, {8,19,"World Humanitarian Day",false}, {9,5,"International Day of Charity",false},
    {9,7,"International Day of Clean Air for Blue Skies",false}, {9,8,"International Literacy Day",false},
    {9,15,"International Day of Democracy",false}, {9,16,"International Day for the Preservation of the Ozone Layer",false},
    {9,21,"International Day of Peace",false}, {9,27,"World Tourism Day",false},
    {10,1,"International Day of Older Persons",false}, {10,2,"International Day of Non-Violence",false},
    {10,4,"World Animal Day",false}, {10,5,"World Teachers' Day",false}, {10,9,"World Post Day",false},
    {10,10,"World Mental Health Day",false}, {10,11,"International Day of the Girl Child",false},
    {10,13,"International Day for Disaster Risk Reduction",false}, {10,15,"Global Handwashing Day",false},
    {10,16,"World Food Day",false}, {10,17,"International Day for the Eradication of Poverty",false},
    {10,18,"World Menopause Day",false}, {10,24,"United Nations Day",false}, {10,31,"Halloween",false},
    {11,10,"World Science Day for Peace and Development",false},
    {11,14,"World Diabetes Day",false}, {11,16,"International Day for Tolerance",false}, {11,19,"International Men's Day",false},
    {11,20,"Universal Children's Day",false}, {11,25,"International Day for the Elimination of Violence against Women",false},
    {12,1,"World AIDS Day",false}, {12,3,"International Day of Persons with Disabilities",false},
    {12,5,"World Soil Day",false}, {12,5,"International Volunteer Day",false}, {12,10,"Human Rights Day",false},
    {12,11,"International Mountain Day",false}, {12,18,"International Migrants Day",false},
    {12,25,"Christmas Day",false}, {12,31,"New Year's Eve",false},
};

struct HistoryItem { int m, d, year; const char* text; };
const HistoryItem HIST[] = {
    {1,1,1801,"Giuseppe Piazzi discovers Ceres, the first known dwarf planet in the asteroid belt."},
    {1,3,2019,"China's Chang'e 4 makes the first soft landing on the far side of the Moon."},
    {1,4,1643,"Isaac Newton is born (Gregorian calendar)."},
    {1,7,1610,"Galileo first sees three of Jupiter's moons."},
    {1,14,2005,"The Huygens probe lands on Titan."},
    {1,15,2001,"Wikipedia goes online."},
    {1,24,1986,"Voyager 2 makes the first flyby of Uranus."},
    {1,28,1986,"Space Shuttle Challenger is lost 73 seconds after launch."},
    {2,4,1948,"Ceylon becomes independent from British rule."},
    {2,14,1990,"Voyager 1 takes the Pale Blue Dot photograph of Earth."},
    {2,18,1930,"Clyde Tombaugh discovers Pluto on photographic plates."},
    {2,18,2021,"NASA's Perseverance rover lands on Mars."},
    {3,13,1781,"William Herschel discovers Uranus."},
    {3,14,1879,"Albert Einstein is born in Ulm."},
    {3,14,2018,"Stephen Hawking dies at 76."},
    {4,10,2019,"The Event Horizon Telescope unveils the first image of a black hole (M87*)."},
    {4,12,1961,"Yuri Gagarin becomes the first human in space."},
    {4,12,1981,"Space Shuttle Columbia makes the first shuttle launch."},
    {4,24,1990,"Space Shuttle Discovery launches the Hubble Space Telescope."},
    {4,25,1953,"The double-helix structure of DNA is published in Nature."},
    {5,5,1961,"Alan Shepard becomes the first American in space."},
    {5,22,1972,"Ceylon becomes the Republic of Sri Lanka."},
    {5,25,1961,"Kennedy sets the goal of landing a person on the Moon."},
    {5,29,1919,"A solar eclipse confirms Einstein's prediction that gravity bends starlight."},
    {6,16,1963,"Valentina Tereshkova becomes the first woman in space."},
    {6,23,1912,"Alan Turing is born in London."},
    {7,4,1054,"Astronomers record the bright supernova that creates the Crab Nebula."},
    {7,12,2022,"The James Webb Space Telescope releases its first full-colour images."},
    {7,14,2015,"New Horizons flies past Pluto."},
    {7,16,1969,"Apollo 11 launches toward the Moon."},
    {7,20,1969,"Neil Armstrong and Buzz Aldrin land on the Moon."},
    {7,25,1978,"Louise Brown, the first baby born through IVF, is born."},
    {8,6,2012,"The Curiosity rover lands in Gale Crater on Mars."},
    {8,20,1977,"Voyager 2 launches."},
    {8,23,2023,"India's Chandrayaan-3 lands near the Moon's south pole."},
    {8,25,1989,"Voyager 2 flies past Neptune."},
    {9,5,1977,"Voyager 1 launches."},
    {9,8,2016,"NASA's OSIRIS-REx launches to the asteroid Bennu."},
    {9,12,1962,"Kennedy gives his \"We choose to go to the Moon\" speech."},
    {9,23,1846,"Johann Galle observes Neptune at Berlin Observatory from mathematical predictions."},
    {9,28,1928,"Alexander Fleming notices the mould that leads to penicillin."},
    {10,4,1957,"Sputnik 1, the first artificial satellite, is launched."},
    {10,6,1995,"The first exoplanet around a Sun-like star, 51 Pegasi b, is announced."},
    {10,13,1884,"Greenwich is adopted internationally as the Prime Meridian of the world."},
    {10,14,1947,"Chuck Yeager breaks the sound barrier."},
    {10,15,1997,"The Cassini-Huygens probe launches toward Saturn."},
    {10,18,1967,"Venera 4 becomes the first probe to send data from another planet's atmosphere."},
    {10,24,1946,"A V-2 rocket takes the first photographs of Earth from space."},
    {10,29,1969,"The first ARPANET message is sent."},
    {11,2,2000,"Expedition 1 arrives, beginning continuous human presence aboard the ISS."},
    {11,3,1957,"Laika becomes the first animal to orbit Earth."},
    {11,12,2014,"Rosetta's Philae lander touches down on a comet."},
    {11,16,1974,"The Arecibo message is beamed toward the star cluster M13."},
    {11,20,1998,"Zarya, the first International Space Station module, is launched."},
    {12,3,1992,"The first SMS text message is sent."},
    {12,7,1972,"Apollo 17 captures the iconic Blue Marble photograph of Earth."},
    {12,14,1972,"The last humans leave the Moon as Apollo 17 lifts off."},
    {12,16,1917,"Arthur C. Clarke, who later made Sri Lanka his home, is born in England."},
    {12,17,1903,"The Wright brothers make the first powered flights."},
    {12,21,1968,"Apollo 8 launches, the first crewed mission to leave Earth orbit."},
    {12,25,2021,"The James Webb Space Telescope launches."},
};

struct Shower { int m, d; const char* name; double radiantDec; };
const Shower SHOWERS[] = {
    {1,3,"Quadrantid",49}, {2,8,"Alpha Centaurid",-59}, {4,22,"Lyrid",34}, {5,6,"Eta Aquariid",-1},
    {7,30,"Southern Delta Aquariid",-16}, {8,12,"Perseid",58}, {10,8,"Draconid",54},
    {10,21,"Orionid",16}, {11,5,"Southern Taurid",13}, {11,12,"Northern Taurid",22},
    {11,17,"Leonid",22}, {12,7,"Puppid-Velid",-45}, {12,14,"Geminid",33}, {12,22,"Ursid",76},
};

// Golden-section search for finding exact solar/lunar distance extrema (apsides) offline.
template <class F> double findMin1D(F f, double a, double b, int iters = 36) {
    const double gr = 0.6180339887498949;
    double c = b - gr * (b - a), d = a + gr * (b - a), fc = f(c), fd = f(d);
    for (int i = 0; i < iters; ++i) {
        if (fc < fd) { b = d; d = c; fd = fc; c = b - gr * (b - a); fc = f(c); }
        else { a = c; c = d; fc = fd; d = a + gr * (b - a); fd = f(d); }
    }
    return 0.5 * (a + b);
}

// Earth's exact perihelion (aphelion = false, early Jan) or aphelion (aphelion = true, early Jul) for a calendar year.
double earthApsis(int year, bool aphelion, double& distKmOut) {
    static const Geo g0;
    const double tStart = daysFromCivil(year, aphelion ? 7 : 1, 1) * 86400.0;
    const double tEnd   = tStart + (aphelion ? 9.0 : 8.0) * 86400.0;
    double bestT = tStart, bestV = aphelion ? -1.0 : 99.0;
    for (double t = tStart; t <= tEnd; t += 6.0 * 3600.0) {
        double d = sunInfo(t, g0).distAU;
        if (aphelion ? (d > bestV) : (d < bestV)) { bestV = d; bestT = t; }
    }
    double lo = std::max(tStart, bestT - 8.0 * 3600.0), hi = std::min(tEnd, bestT + 8.0 * 3600.0);
    double tp = findMin1D([&](double x) { double d = sunInfo(x, g0).distAU; return aphelion ? -d : d; }, lo, hi, 36);
    distKmOut = sunInfo(tp, g0).distAU * 149597870.7;
    return tp;
}

std::string fmtKm(double km) {
    long long n = (long long)std::llround(km);
    if (n >= 1000) return fmt("%lld,%03lld km", n / 1000, n % 1000);
    return fmt("%lld km", n);
}

// Relative orbital closeness of the Moon at instant t (1.0 = nearest perigee, 0.0 = nearest apogee; Fred Espenak 90% rule).
double lunarPerigeeRatio(double t) {
    static const Geo g0;
    double dMin = 1e9, dMax = 0.0;
    for (double x = t - 15.0 * 86400.0; x <= t + 15.0 * 86400.0; x += 12.0 * 3600.0) {
        double dk = moonInfo(x, g0).distKm;
        if (dk < dMin) dMin = dk;
        if (dk > dMax) dMax = dk;
    }
    double dm = moonInfo(t, g0).distKm;
    return (dMax > dMin + 100.0) ? (dMax - dm) / (dMax - dMin) : 0.5;
}

// Traditional Northern-convention seasonal full moon names (Harvest Moon anchored to Sept equinox).
const char* traditionalFullMoonName(int year, int month, double fullT) {
    const double sepEq = seasonInstant(year, 2);
    const double prevF = prevPhaseTime(fullT - 3600.0, 2);
    const double nextF = nextPhaseTime(fullT + 3600.0, 2);
    if (std::fabs(fullT - sepEq) <= std::fabs(prevF - sepEq) && std::fabs(fullT - sepEq) <= std::fabs(nextF - sepEq))
        return "Harvest Moon";
    if (std::fabs(prevF - sepEq) <= std::fabs(fullT - sepEq) &&
        std::fabs(prevF - sepEq) <= std::fabs(prevPhaseTime(prevF - 3600.0, 2) - sepEq) &&
        std::fabs(fullT - sepEq) < 46.0 * 86400.0 && fullT > sepEq)
        return "Hunter's Moon";
    static const char* kMonthly[12] = {
        "Wolf Moon", "Snow Moon", "Worm Moon", "Pink Moon", "Flower Moon", "Strawberry Moon",
        "Buck Moon", "Sturgeon Moon", "Corn Moon", "Hunter's Moon", "Beaver Moon", "Cold Moon"
    };
    return kMonthly[(month - 1 + 12) % 12];
}

// True if fullT is the 3rd Full Moon in an astronomical season containing 4 Full Moons (Seasonal Blue Moon).
bool isSeasonalBlueMoon(int year, double fullT) {
    double prevS = seasonInstant(year - 1, 3), nextS = seasonInstant(year + 1, 0);
    for (int yr = year - 1; yr <= year + 1; ++yr) {
        for (int w = 0; w < 4; ++w) {
            double s = seasonInstant(yr, w);
            if (s <= fullT && s > prevS) prevS = s;
            if (s > fullT && s < nextS) nextS = s;
        }
    }
    int total = 0, idx = 0;
    for (double f = nextPhaseTime(prevS + 60.0, 2); f < nextS; f = nextPhaseTime(f + 5.0 * 86400.0, 2)) {
        ++total;
        if (std::fabs(f - fullT) < 12.0 * 3600.0) idx = total;
    }
    return total == 4 && idx == 3;
}

// Exact local civil midnight for calendar day `dayIdx` (handles 23h spring-forward and 25h fall-back DST days).
double civilMidnight(long long dayIdx, int fallbackOff, const std::function<int(double)>& tzOf) {
    const double approx = (double)dayIdx * 86400.0 - (double)fallbackOff;
    const int o1 = tzOf(approx);
    const double m1 = (double)dayIdx * 86400.0 - (double)o1;
    const int o2 = tzOf(m1);
    return (double)dayIdx * 86400.0 - (double)o2;
}

// Saturday closest to targetUnix (within +-3 days) as local civil date.
void closestSaturday(double targetUnix, int tzOff, int& sy, int& sm, int& sd) {
    LocalTime tl = util::toLocal(targetUnix, tzOff);
    int wd = dayOfWeek(tl.y, tl.m, tl.d); // 0=Sun..6=Sat
    int delta = 6 - wd;
    if (delta > 3) delta -= 7;
    long long z = (long long)std::llround(daysFromCivil(tl.y, tl.m, tl.d)) + delta;
    civilFromDays(z, sy, sm, sd);
}

} // namespace

bool inSriLanka(const Geo& g) { return g.lat >= 5.7 && g.lat <= 10.0 && g.lon >= 79.4 && g.lon <= 82.2; }

std::string poyaName(int month) {
    static const char* n[12] = {"Duruthu", "Navam", "Medin", "Bak", "Vesak", "Poson", "Esala", "Nikini", "Binara", "Vap", "Il", "Unduvap"};
    return n[(month - 1 + 12) % 12];
}

YearInfo yearInfo(const util::LocalTime& L) {
    YearInfo y{};
    y.doy = dayOfYear(L.y, L.m, L.d);
    y.daysInYear = isLeap(L.y) ? 366 : 365;
    y.daysLeft = y.daysInYear - y.doy;
    y.week = isoWeek(L.y, L.m, L.d, &y.isoYear);
    y.progress = (y.doy - 1 + (L.hh * 3600 + L.mm * 60 + L.ss) / 86400.0) / y.daysInYear;
    return y;
}

static std::string dayLengthTextFrom(const DayEvents& a, const DayEvents& b) {
    if (a.dayLengthSec <= 0) return "Sun stays below the horizon today";
    if (a.dayLengthSec >= 86400.0) return "Sun stays above the horizon all day";
    double diff = a.dayLengthSec - b.dayLengthSec;
    std::string s = util::fmtDuration(a.dayLengthSec) + " of daylight";
    if (std::fabs(diff) >= 1.0) s += " \xC2\xB7 " + util::fmtDeltaMinSec(diff) + (diff > 0 ? " longer" : " shorter") + " than yesterday";
    return s;
}

std::string dayLengthText(const Input& in) {
    auto tzOf = [&](double t) { return in.tzAt ? in.tzAt(t) : in.tzOff; };
    const util::LocalTime L = util::toLocal(in.now, tzOf(in.now));
    const double d0 = civilMidnight(L.dayIndex, in.tzOff, tzOf);
    const double dPrev = civilMidnight(L.dayIndex - 1, in.tzOff, tzOf);
    return dayLengthTextFrom(dayEvents(d0, in.geo), dayEvents(dPrev, in.geo));
}

std::vector<TodayItem> buildToday(const Input& in) {
    std::vector<TodayItem> out;
    for (size_t i = 0; i < in.storms.size() && i < 3; ++i) out.push_back({"STORM", in.storms[i].title, in.storms[i].detail, 99});
    auto tzOf = [&](double t) { return in.tzAt ? in.tzAt(t) : in.tzOff; };
    auto localAt = [&](double t) { return util::toLocal(t, tzOf(t)); };
    auto dayMid = [&](long long dayIdx) { return civilMidnight(dayIdx, in.tzOff, tzOf); };
    util::LocalTime L = localAt(in.now);
    const double dPrev = dayMid(L.dayIndex - 1);
    const double d0 = dayMid(L.dayIndex);
    const double d1 = dayMid(L.dayIndex + 1);
    const double d2 = dayMid(L.dayIndex + 2);
    auto clock = [&](double t) { return util::fmtClock(t, tzOf(t), in.h24); };
    // Holidays are those of the countries switched on in Settings (see holidays.h), whichever place is on show. Poya naming only where Sri Lanka's list is on.
    const int hc = holiday::countries();
    const bool hol = in.poya && hc != 0;
    const bool lk = hol && (hc & holiday::C_LK) != 0;
    const bool multi = hol && (hc & (hc - 1)) != 0;         // more than one country: say which country each holiday is from

    // custom events
    for (const auto& e : in.custom) {
        if (e.on(L.y, L.m, L.d)) out.push_back({"YOURS", e.title, "", 100});
    }

    // Public holidays of the countries that are on (official list, or an estimate for years without one). A holiday is a whole
    // calendar day: it starts at 12:00 AM local time, whatever time the Moon happens to be full. The same holiday in two countries is one row.
    int poyaItem = -1;
    std::string poyaNote;                                    // the full-moon time, folded into the Poya line
    if (hol) {
        for (const auto& m : holiday::merge(holiday::onDate(L.y, L.m, L.d))) {          // the same holiday in two countries is one row
            const holiday::Holiday& h = m.lead();
            std::string kind = std::string("From ") + clock(d0) + " \xC2\xB7 " + holiday::kindLine(h);
            if (h.estimated) kind += " \xC2\xB7 date estimated";
            if (h.poya() && poyaItem < 0) poyaItem = (int)out.size();
            std::string title = (h.poya() || h.id >= holiday::H_LK_COUNT) ? holiday::shortName(h) : holiday::name(h);
            if (multi) title += " (" + holiday::label(m) + ")";
            out.push_back({h.poya() ? "POYA" : "HOLIDAY", title, kind, 96});
        }
    }
    std::string poyaYesterday;                               // "Vap Poya was yesterday", for the full-moon line the day after
    if (lk) {
        long long z = (long long)std::llround(astro::daysFromCivil(L.y, L.m, L.d)) - 1;
        int yy, mm, dd; astro::civilFromDays(z, yy, mm, dd);
        for (const auto& h : holiday::onDate(yy, mm, dd)) if (h.poya()) { poyaYesterday = holiday::shortName(h) + " was yesterday"; break; }
    }

    // lunar phases that happen today, or soon (Supermoon, Micromoon, Blue Moon, Black Moon, King Tide, Harvest Moon)
    const std::string placeStr = in.geo.name.empty() ? std::string("your area") : in.geo.name;
    const char* phaseTitles[4] = {"New Moon", "First Quarter", "Full Moon", "Last Quarter"};
    for (int w = 0; w < 4; ++w) {
        double t = nextPhaseTime(d0 - 1.0, w);
        if (t >= d0 && t < d1) {
            MoonInfo m = moonInfo(t, in.geo);
            LocalTime pl = localAt(t);
            const double pRatio = (w == 0 || w == 2) ? lunarPerigeeRatio(t) : 0.5;
            const bool isSuper = (m.distKm <= 360000.0 || pRatio >= 0.90);
            const bool isMicro = (!isSuper && (m.distKm >= 404500.0 || pRatio <= 0.10));
            if (w == 2) {
                std::string title = isSuper ? "Super Full Moon" : isMicro ? "Micro Full Moon" : "Full Moon";
                std::string detail = "at " + clock(t);
                if (isSuper) {
                    detail += " \xC2\xB7 supermoon, " + fmtKm(m.distKm) + " away";
                    if (m.distKm <= 358500.0) detail += " \xC2\xB7 king tide";
                } else if (isMicro) {
                    detail += " \xC2\xB7 micromoon, " + fmtKm(m.distKm) + " away";
                } else {
                    detail += " \xC2\xB7 fully lit";
                }
                double pt = prevPhaseTime(t - 3600.0, 2);
                LocalTime pp = localAt(pt);
                const bool calBlue = (pp.m == pl.m && pp.y == pl.y);
                const bool seaBlue = !calBlue && isSeasonalBlueMoon(pl.y, t);
                const bool isBlue = calBlue || seaBlue;
                if (calBlue) title += " \xC2\xB7 Blue Moon";
                else if (seaBlue) title += " \xC2\xB7 Seasonal Blue Moon";
                if (!lk) {
                    const char* trad = traditionalFullMoonName(pl.y, pl.m, t);
                    if (trad) detail += std::string(" \xC2\xB7 ") + trad;
                }
                if (poyaItem >= 0 && !isSuper && !isMicro && !isBlue) {
                    poyaNote = "Full Moon at " + clock(t);
                } else {
                    if (!poyaYesterday.empty()) detail += " \xC2\xB7 " + poyaYesterday;
                    out.push_back({"MOON", title, detail, (isSuper || isMicro || isBlue) ? 88 : (lk ? 70 : 92)});
                }
            } else if (w == 0) {
                std::string title = "New Moon";
                double pt = prevPhaseTime(t - 3600.0, 0);
                LocalTime pp = localAt(pt);
                if (pp.m == pl.m && pp.y == pl.y) title += " \xC2\xB7 Black Moon";
                std::string detail = "at " + clock(t) + " \xC2\xB7 dark skies for faint stars";
                if (isSuper) detail += " \xC2\xB7 perigean spring tide";
                out.push_back({"MOON", title, detail, 85});
            } else {
                static const char* phaseNote[4] = {"", "half lit and waxing", "", "half lit and waning"};
                out.push_back({"MOON", std::string(phaseTitles[w]) + " Moon", fmt("at %s \xC2\xB7 %s", clock(t).c_str(), phaseNote[w]), 85});
            }
        } else if (t >= d1 && t < d2) {
            LocalTime pl = localAt(t);
            if (w == 2) {
                MoonInfo m = moonInfo(t, in.geo);
                const double pr = lunarPerigeeRatio(t);
                const bool isSuper = (m.distKm <= 360000.0 || pr >= 0.90);
                const bool isMicro = (!isSuper && (m.distKm >= 404500.0 || pr <= 0.10));
                double pt = prevPhaseTime(t - 3600.0, 2);
                LocalTime pp = localAt(pt);
                const bool isBlue = (pp.m == pl.m && pp.y == pl.y) || isSeasonalBlueMoon(pl.y, t);
                if (isSuper || isMicro || isBlue) {
                    std::string soonTitle = (isSuper && isBlue) ? "Super Blue Moon tomorrow"
                                          : isSuper ? "Supermoon tomorrow"
                                          : (isMicro && isBlue) ? "Micro Blue Moon tomorrow"
                                          : isMicro ? "Micromoon tomorrow" : "Blue Moon tomorrow";
                    std::string detail = "at " + clock(t) + " \xC2\xB7 " + fmtKm(m.distKm);
                    if (isSuper && m.distKm <= 358500.0) detail += " \xC2\xB7 king tide";
                    if (!lk) {
                        const char* trad = traditionalFullMoonName(pl.y, pl.m, t);
                        if (trad) detail += std::string(" \xC2\xB7 ") + trad;
                    }
                    out.push_back({"MOON", soonTitle, detail, 68});
                } else if (poyaItem >= 0) {
                    poyaNote = "Full Moon tomorrow at " + clock(t);
                } else {
                    out.push_back({"SOON", "Full Moon tomorrow", "at " + clock(t), 40});
                }
            } else if (w == 0) {
                double pt = prevPhaseTime(t - 3600.0, 0);
                LocalTime pp = localAt(pt);
                const bool isBlack = (pp.m == pl.m && pp.y == pl.y);
                out.push_back({isBlack ? "MOON" : "SOON", isBlack ? "Black Moon tomorrow" : "New Moon tomorrow",
                               isBlack ? ("at " + clock(t) + " \xC2\xB7 second New Moon this month") : ("at " + clock(t)),
                               isBlack ? 64 : 40});
            } else {
                out.push_back({"SOON", std::string(phaseTitles[w]) + " tomorrow", "at " + clock(t), 40});
            }
        }
    }
    if (poyaItem >= 0 && !poyaNote.empty()) out[poyaItem].detail += " \xC2\xB7 " + poyaNote;
    // upcoming holidays within a week (up to 2 so back-to-back holidays like Poya + Christmas both show)
    if (hol) {
        std::vector<holiday::Day> nx = holiday::upcoming(L.y, L.m, L.d, 8, 4);
        int holShown = 0;
        for (const auto& dy : nx) {
            long long dd = (long long)std::llround(astro::daysFromCivil(dy.y, dy.m, dy.d) - astro::daysFromCivil(L.y, L.m, L.d));
            if (dd < 1) continue;
            std::string title = holiday::dayTitle(dy, multi) + (dd == 1 ? " tomorrow" : fmt(" in %lld days", dd));
            out.push_back({"SOON", title, fmt("%s %d %s \xC2\xB7 from %s \xC2\xB7 %s", util::WEEKDAYS3[astro::dayOfWeek(dy.y, dy.m, dy.d)], dy.d, util::MONTHS3[dy.m - 1], clock(d0).c_str(), holiday::categories(dy.items[0]).c_str()), dd == 1 ? 50 : (32 - holShown)});
            if (++holShown >= 2) break;
        }
    }
    // upcoming Full Moon (Supermoon / Blue Moon / Micromoon / Full Moon) in 2..8 days — never suppressed by nearby holidays
    {
        const double t = nextPhaseTime(d2 - 1.0, 2);
        const LocalTime pl = localAt(t);
        const int dd = (int)(pl.dayIndex - L.dayIndex);
        if (dd >= 2 && dd <= 8) {
            const MoonInfo m = moonInfo(t, in.geo);
            const double pr = lunarPerigeeRatio(t);
            const bool isSuper = (m.distKm <= 360000.0 || pr >= 0.90);
            const bool isMicro = (!isSuper && (m.distKm >= 404500.0 || pr <= 0.10));
            const double pt = prevPhaseTime(t - 3600.0, 2);
            const LocalTime pp = localAt(pt);
            const bool isBlue = (pp.m == pl.m && pp.y == pl.y) || isSeasonalBlueMoon(pl.y, t);
            if (isSuper || isMicro || isBlue) {
                const char* kindName = (isSuper && isBlue) ? "Super Blue Moon"
                                     : isSuper ? "Supermoon"
                                     : (isMicro && isBlue) ? "Micro Blue Moon"
                                     : isMicro ? "Micromoon" : "Blue Moon";
                std::string detail = fmt("%s %d %s \xC2\xB7 %s \xC2\xB7 %s",
                    util::WEEKDAYS3[astro::dayOfWeek(pl.y, pl.m, pl.d)], pl.d, util::MONTHS3[pl.m - 1],
                    clock(t).c_str(), fmtKm(m.distKm).c_str());
                if (isSuper && m.distKm <= 358500.0) detail += " \xC2\xB7 king tide";
                if (!lk) {
                    const char* trad = traditionalFullMoonName(pl.y, pl.m, t);
                    if (trad) detail += std::string(" \xC2\xB7 ") + trad;
                }
                out.push_back({"MOON", fmt("%s in %d days", kindName, dd), detail, dd <= 5 ? 66 : 54});
            } else {
                out.push_back({"SOON", fmt("Full Moon in %d days", dd), fmt("%s %d \xC2\xB7 %s", util::MONTHS3[pl.m - 1], pl.d, clock(t).c_str()), 30});
            }
        }
    }
    // upcoming Calendar Black Moon in 2..5 days
    {
        const double t = nextPhaseTime(d2 - 1.0, 0);
        const LocalTime pl = localAt(t);
        const int dd = (int)(pl.dayIndex - L.dayIndex);
        if (dd >= 2 && dd <= 5) {
            const LocalTime pp = localAt(prevPhaseTime(t - 3600.0, 0));
            if (pp.m == pl.m && pp.y == pl.y) {
                out.push_back({"MOON", fmt("Black Moon in %d days", dd),
                    fmt("%s %d %s \xC2\xB7 %s \xC2\xB7 second New Moon this month",
                        util::WEEKDAYS3[astro::dayOfWeek(pl.y, pl.m, pl.d)], pl.d, util::MONTHS3[pl.m - 1], clock(t).c_str()), 60});
            }
        }
    }

    // Compute today's solar events once and reuse across seasons, local solar extremes, zenith, golden hour, and daylight fill.
    const DayEvents todayEv = dayEvents(d0, in.geo);
    const bool northHem = in.geo.lat >= 3.0;
    const bool southHem = in.geo.lat <= -3.0;

    // equinoxes & solstices (hemisphere-aware + 1-day advance heads-up)
    for (int w = 0; w < 4; ++w) {
        double t = seasonInstant(L.y, w);
        const bool isToday = (t >= d0 && t < d1);
        const bool isTom   = (t >= d1 && t < d2);
        if (!isToday && !isTom) continue;
        static const char* names[4] = {"March equinox", "June solstice", "September equinox", "December solstice"};
        std::string title, detail;
        if (w == 3) {
            if (northHem) {
                title  = isToday ? "December solstice" : "Shortest day and longest night tomorrow";
                detail = isToday
                    ? fmt("%s \xC2\xB7 Shortest day and longest night in %s (%s)", clock(t).c_str(), placeStr.c_str(), util::fmtDuration(todayEv.dayLengthSec).c_str())
                    : fmt("December solstice at %s \xC2\xB7 %s", clock(t).c_str(), placeStr.c_str());
            } else if (southHem) {
                title  = isToday ? "December solstice" : "Longest day and shortest night tomorrow";
                detail = isToday
                    ? fmt("%s \xC2\xB7 Longest day and shortest night in %s (%s)", clock(t).c_str(), placeStr.c_str(), util::fmtDuration(todayEv.dayLengthSec).c_str())
                    : fmt("December solstice at %s \xC2\xB7 %s", clock(t).c_str(), placeStr.c_str());
            } else {
                title  = isToday ? "December solstice" : "December solstice tomorrow";
                detail = fmt("%s \xC2\xB7 The Sun reaches its southernmost point, 23.4\xC2\xB0 S", clock(t).c_str());
            }
        } else if (w == 1) {
            if (northHem) {
                title  = isToday ? "June solstice" : "Longest day and shortest night tomorrow";
                detail = isToday
                    ? fmt("%s \xC2\xB7 Longest day and shortest night in %s (%s)", clock(t).c_str(), placeStr.c_str(), util::fmtDuration(todayEv.dayLengthSec).c_str())
                    : fmt("June solstice at %s \xC2\xB7 %s", clock(t).c_str(), placeStr.c_str());
            } else if (southHem) {
                title  = isToday ? "June solstice" : "Shortest day and longest night tomorrow";
                detail = isToday
                    ? fmt("%s \xC2\xB7 Shortest day and longest night in %s (%s)", clock(t).c_str(), placeStr.c_str(), util::fmtDuration(todayEv.dayLengthSec).c_str())
                    : fmt("June solstice at %s \xC2\xB7 %s", clock(t).c_str(), placeStr.c_str());
            } else {
                title  = isToday ? "June solstice" : "June solstice tomorrow";
                detail = fmt("%s \xC2\xB7 The Sun reaches its northernmost point, 23.4\xC2\xB0 N", clock(t).c_str());
            }
        } else {
            const bool isSpring = (w == 0) ? northHem : southHem;
            const char* seasonBegin = (northHem || southHem) ? (isSpring ? "Spring begins" : "Autumn begins") : "Sun crosses the celestial equator";
            title  = isToday ? std::string(names[w]) : std::string(names[w]) + " tomorrow";
            detail = fmt("%s \xC2\xB7 %s \xC2\xB7 nearly equal day and night", clock(t).c_str(), seasonBegin);
        }
        out.push_back({"SEASON", title, detail, isToday ? 88 : 78});
    }

    // Earth's orbital extremes: Perihelion (early Jan) and Aphelion (early Jul), today or tomorrow
    if ((L.m == 1 && L.d <= 8) || (L.m == 12 && L.d == 31)) {
        const int yr = (L.m == 12) ? (L.y + 1) : L.y;
        double km = 0.0;
        const double tp = earthApsis(yr, false, km);
        if (tp >= d0 && tp < d1)
            out.push_back({"ORBIT", "Earth at perihelion", fmt("Closest to the Sun this year \xC2\xB7 %.1fM km at %s", km / 1e6, clock(tp).c_str()), 82});
        else if (tp >= d1 && tp < d2)
            out.push_back({"ORBIT", "Earth reaches perihelion tomorrow", fmt("Closest to the Sun this year (%.1fM km) at %s", km / 1e6, clock(tp).c_str()), 64});
    } else if ((L.m == 7 && L.d <= 9) || (L.m == 6 && L.d == 30)) {
        double km = 0.0;
        const double ta = earthApsis(L.y, true, km);
        if (ta >= d0 && ta < d1)
            out.push_back({"ORBIT", "Earth at aphelion", fmt("Farthest from the Sun this year \xC2\xB7 %.1fM km at %s", km / 1e6, clock(ta).c_str()), 82});
        else if (ta >= d1 && ta < d2)
            out.push_back({"ORBIT", "Earth reaches aphelion tomorrow", fmt("Farthest from the Sun this year (%.1fM km) at %s", km / 1e6, clock(ta).c_str()), 64});
    }

    // Location-based Equilux (true 12h daylight / 12h night day; never occurs right on the equator due to refraction)
    if (std::fabs(in.geo.lat) >= 4.0 && (L.m == 3 || L.m == 9 || L.m == 10) && todayEv.sun.hasRise && todayEv.sun.hasSet) {
        const double e0 = std::fabs(todayEv.dayLengthSec - 43200.0);
        if (e0 < 240.0) {
            const DayEvents yEv = dayEvents(dPrev, in.geo);
            const DayEvents tEv = dayEvents(d1, in.geo);
            if (yEv.sun.hasRise && yEv.sun.hasSet && tEv.sun.hasRise && tEv.sun.hasSet) {
                const double em = std::fabs(yEv.dayLengthSec - 43200.0);
                const double ep = std::fabs(tEv.dayLengthSec - 43200.0);
                if (e0 <= em && e0 < ep) {
                    const bool isSpring = (L.m == 3) == (in.geo.lat >= 0.0);
                    out.push_back({"SOLAR", isSpring ? "Spring equilux" : "Autumn equilux",
                        fmt("Closest day to 12h daylight & 12h night in %s (%s)", placeStr.c_str(), util::fmtDuration(todayEv.dayLengthSec).c_str()), 74});
                }
            }
        }
    }

    // Location-based Earliest Sunset / Latest Sunrise & Earliest Sunrise / Latest Sunset (non-polar, near solstices)
    if (std::fabs(in.geo.lat) >= 5.0 && std::fabs(in.geo.lat) < 65.0 && std::fabs(sunDeclination(d0 + 43200.0)) > 19.5) {
        DayEvents win[5];
        win[2] = todayEv;
        win[0] = dayEvents(d0 - 2 * 86400.0, in.geo);
        win[1] = dayEvents(d0 - 86400.0, in.geo);
        win[3] = dayEvents(d0 + 86400.0, in.geo);
        win[4] = dayEvents(d0 + 2 * 86400.0, in.geo);
        bool allOk = true;
        double ro[5], so[5];
        for (int k = 0; k < 5; ++k) {
            if (!win[k].sun.hasRise || !win[k].sun.hasSet) { allOk = false; break; }
            const double dayStart = d0 + (k - 2) * 86400.0;
            ro[k] = win[k].sun.rise - dayStart;
            so[k] = win[k].sun.set  - dayStart;
        }
        if (allOk) {
            const bool winterHalf = (in.geo.lat >= 0.0) ? (L.m == 11 || L.m == 12 || L.m == 1) : (L.m == 5 || L.m == 6 || L.m == 7);
            if (winterHalf) {
                if (so[2] <= so[1] && so[2] < so[3] && so[2] < so[0] && so[2] < so[4])
                    out.push_back({"SOLAR", "Earliest sunset of the year",
                        fmt("Sun sets at %s in %s \xC2\xB7 evenings brighten from tomorrow", clock(todayEv.sun.set).c_str(), placeStr.c_str()), 70});
                if (ro[2] >= ro[1] && ro[2] > ro[3] && ro[2] > ro[0] && ro[2] > ro[4])
                    out.push_back({"SOLAR", "Latest sunrise of the year",
                        fmt("Sun rises at %s in %s \xC2\xB7 mornings brighten from tomorrow", clock(todayEv.sun.rise).c_str(), placeStr.c_str()), 70});
            } else {
                if (ro[2] <= ro[1] && ro[2] < ro[3] && ro[2] < ro[0] && ro[2] < ro[4])
                    out.push_back({"SOLAR", "Earliest sunrise of the year",
                        fmt("Sun rises at %s in %s", clock(todayEv.sun.rise).c_str(), placeStr.c_str()), 70});
                if (so[2] >= so[1] && so[2] > so[3] && so[2] > so[0] && so[2] > so[4])
                    out.push_back({"SOLAR", "Latest sunset of the year",
                        fmt("Sun sets at %s in %s", clock(todayEv.sun.set).c_str(), placeStr.c_str()), 70});
            }
        }
    }

    // Location-based Polar Day (Midnight Sun) & Polar Night transitions (|lat| >= 65 deg)
    if (std::fabs(in.geo.lat) >= 65.0) {
        const DayEvents yEv = dayEvents(d0 - 86400.0, in.geo);
        const DayEvents tEv = dayEvents(d0 + 86400.0, in.geo);
        if (todayEv.dayLengthSec >= 86399.0 && yEv.dayLengthSec < 86399.0)
            out.push_back({"SOLAR", "Midnight Sun begins", fmt("The Sun stays above the horizon all night in %s", placeStr.c_str()), 86});
        else if (todayEv.dayLengthSec >= 86399.0 && tEv.dayLengthSec < 86399.0)
            out.push_back({"SOLAR", "Last day of Midnight Sun", fmt("The Sun sets again tomorrow in %s", placeStr.c_str()), 86});
        else if (todayEv.dayLengthSec <= 1.0 && yEv.dayLengthSec > 1.0)
            out.push_back({"SOLAR", "Polar Night begins", fmt("The Sun stays below the horizon all day in %s", placeStr.c_str()), 86});
        else if (todayEv.dayLengthSec > 1.0 && yEv.dayLengthSec <= 1.0)
            out.push_back({"SOLAR", "The Sun returns", fmt("Polar Night ends today in %s \xC2\xB7 sunrise at %s", placeStr.c_str(), clock(todayEv.sun.rise).c_str()), 86});
    }

    // Cross-quarter days (exact astronomical midpoints between equinox and solstice: solar lon 315, 45, 135, 225)
    {
        const double lon0 = sunInfo(d0, in.geo).eclLon;
        const double lon1 = sunInfo(d1, in.geo).eclLon;
        static const double kCqLon[4] = {315.0, 45.0, 135.0, 225.0};
        for (int q = 0; q < 4; ++q) {
            if (norm180(lon0 - kCqLon[q]) <= 0.0 && norm180(lon1 - kCqLon[q]) > 0.0) {
                const int idx = southHem ? ((q + 2) & 3) : q;
                static const char* kCqName[4] = {"Mid-winter cross-quarter day", "Mid-spring cross-quarter day", "Mid-summer cross-quarter day", "Mid-autumn cross-quarter day"};
                out.push_back({"SEASON", (northHem || southHem) ? kCqName[idx] : "Astronomical cross-quarter day",
                    "Halfway between solstice and equinox", 52});
                break;
            }
        }
    }

    // Equation of Time extremes (fastest solar noon ~Nov 3, slowest ~Feb 11)
    if (L.m == 2 || L.m == 11) {
        const double e0 = equationOfTimeMinutes(d0 + 43200.0);
        const double em = equationOfTimeMinutes(d0 - 43200.0);
        const double ep = equationOfTimeMinutes(d0 + 129600.0);
        if (L.m == 11 && e0 > 16.0 && e0 >= em && e0 > ep)
            out.push_back({"SOLAR", "Fastest solar noon of the year", fmt("Sundials run +%.0f min ahead of clock time", e0), 48});
        else if (L.m == 2 && e0 < -14.0 && e0 <= em && e0 < ep)
            out.push_back({"SOLAR", "Slowest solar noon of the year", fmt("Sundials run %.0f min behind clock time", std::fabs(e0)), 48});
    }

    // Russell-McPherron equinox aurora season (location-based: only mid/high latitudes |lat| >= 42 deg)
    if (std::fabs(in.geo.lat) >= 42.0 && (L.m == 3 || L.m == 9)) {
        const double eqT = seasonInstant(L.y, L.m == 3 ? 0 : 2);
        const double dEq = std::fabs((d0 + 43200.0) - eqT) / 86400.0;
        if (dEq > 1.2 && dEq <= 5.5)
            out.push_back({"SKY", "Equinox aurora season", "Earth's tilt aligns with the solar wind \xC2\xB7 stronger aurora odds", 42});
    }

    // Dynamic-date global sky & Earth events (computed offline every year)
    {
        const int wd = dayOfWeek(L.y, L.m, L.d);
        if (L.m == 3 && wd == 6 && L.d > 24)
            out.push_back({"WORLD", "Earth Hour", "8:30 PM local time \xC2\xB7 switch off non-essential lights for an hour", 61});
        if (L.m == 4) {
            const double apr1 = dayMid((long long)std::llround(daysFromCivil(L.y, 4, 1)));
            const double nm = nextPhaseTime(apr1, 0);
            const LocalTime nml = localAt(nm);
            if (nml.m == 4) {
                const int nmWd = dayOfWeek(nml.y, nml.m, nml.d); // 0=Sun..6=Sat
                const int offsetToMon = (nmWd == 0) ? -6 : (1 - nmWd);
                const long long monDay = (long long)std::llround(daysFromCivil(nml.y, nml.m, nml.d)) + offsetToMon;
                const long long curDay = (long long)std::llround(daysFromCivil(L.y, L.m, L.d));
                if (curDay >= monDay && curDay <= monDay + 6)
                    out.push_back({"WORLD", "International Dark Sky Week", "April New Moon week \xC2\xB7 protect natural night skies", 59});
            }
        }
        if (L.m == 4 || L.m == 5) {
            const double fq = nextPhaseTime(dayMid((long long)std::llround(daysFromCivil(L.y, 4, 15))), 1);
            const LocalTime fql = localAt(fq);
            if ((fql.m == 4 && fql.d >= 15) || (fql.m == 5 && fql.d <= 15)) {
                int sy, sm, sd; closestSaturday(fq, tzOf(fq), sy, sm, sd);
                if (L.y == sy && L.m == sm && L.d == sd)
                    out.push_back({"SKY", "Spring Astronomy Day", "First Quarter Moon \xC2\xB7 global stargazing & telescope outreach", 61});
            }
        }
        if (L.m == 9 || L.m == 10) {
            const double fq = nextPhaseTime(dayMid((long long)std::llround(daysFromCivil(L.y, 9, 15))), 1);
            const LocalTime fql = localAt(fq);
            if ((fql.m == 9 && fql.d >= 15) || (fql.m == 10 && fql.d <= 15)) {
                int sy, sm, sd; closestSaturday(fq, tzOf(fq), sy, sm, sd);
                if (L.y == sy && L.m == sm && L.d == sd)
                    out.push_back({"SKY", "International Observe the Moon Night", "First Quarter Moon \xC2\xB7 crisp shadows along lunar craters", 63});
            }
        }
        if ((L.m == 5 || L.m == 10) && wd == 6 && L.d >= 8 && L.d <= 14)
            out.push_back({"WORLD", "World Migratory Bird Day", "Celebrating seasonal bird journeys across flyways", 59});
    }

    // observances (up to three)
    int shown = 0;
    std::vector<std::string> holNames;                       // a world observance with the name of a holiday already listed (Christmas Day) is left out
    if (hol) for (const auto& h : holiday::onDate(L.y, L.m, L.d)) { holNames.push_back(holiday::name(h)); holNames.push_back(holiday::shortName(h)); }
    for (const auto& o : OBS) {
        if (o.m == L.m && o.d == L.d && shown < 3 && !o.sl && std::find(holNames.begin(), holNames.end(), std::string(o.title)) == holNames.end()) {
            out.push_back({"WORLD", o.title, "", 60 - shown * 2});
            ++shown;
        }
    }
    if (L.m == 10 && L.d >= 4 && L.d <= 10) out.push_back({"WORLD", "World Space Week", "October 4\xE2\x80\x93" "10", 58});

    // meteor showers (location-filtered: only show showers whose radiant climbs >= 10 deg above your horizon & when nights get dark)
    if (todayEv.dayLengthSec < 86399.0) {
        for (const auto& s : SHOWERS) {
            int dd = (int)std::llround(daysFromCivil(L.y, L.m, L.d) - daysFromCivil(L.y, s.m, s.d));
            if (std::abs(dd) <= 1) {
                double bestAlt = 90.0 - std::fabs(in.geo.lat - s.radiantDec);
                if (bestAlt < 10.0) continue; // not visible from observer's latitude (e.g. skip southern-only showers in UK/US)
                double tNight = d1 + 2 * 3600.0;   // 2 AM tonight/tomorrow morning
                MoonInfo m = moonInfo(tNight, in.geo);
                std::string sky;
                if (m.hor.alt < -2.0) sky = "the Moon is down at 2 AM";
                else if (m.illum < 0.3) sky = fmt("Moon only %d%% lit", (int)std::round(m.illum * 100));
                else sky = fmt("Moon %d%% lit will wash out fainter meteors", (int)std::round(m.illum * 100));
                std::string vis = bestAlt < 30.0
                    ? fmt(" \xC2\xB7 low from %s", placeStr.c_str())
                    : fmt(" \xC2\xB7 visible from %s", placeStr.c_str());
                std::string when = dd == 0 ? "peaks tonight" : (dd < 0 ? "peaks tomorrow" : "peaked yesterday");
                out.push_back({"SKY", std::string(s.name) + " meteor shower " + when, sky + vis, 72});
            }
        }
    }

    // Daylight Saving Time notice (ONLY in timezones whose UTC offset actually shifts within 48 hours; never shown in Sri Lanka / non-DST zones)
    if (in.tzAt) {
        const int off0 = in.tzAt(in.now);
        double foundHi = -1.0; int offHi = off0;
        for (int h = 1; h <= 48; ++h) {
            const double th = in.now + (double)h * 3600.0;
            const int oh = in.tzAt(th);
            if (oh != off0) { foundHi = th; offHi = oh; break; }
        }
        if (foundHi > 0.0) {
            double lo = foundHi - 3600.0, hi = foundHi;
            for (int k = 0; k < 12; ++k) {
                const double mid = 0.5 * (lo + hi);
                if (in.tzAt(mid) == off0) lo = mid; else hi = mid;
            }
            const int deltaMin = (offHi - off0) / 60;
            const bool fwd = deltaMin > 0;
            const LocalTime ltBefore = util::toLocal(hi - 1.0, off0);
            const std::string beforeStr = util::fmtClock(hi, off0, in.h24);
            const std::string afterStr = util::fmtClock(hi, offHi, in.h24);
            const int hrs = std::abs(deltaMin) / 60;
            const std::string amt = (std::abs(deltaMin) % 60 == 0) ? fmt("%d hour%s", hrs, hrs == 1 ? "" : "s") : fmt("%d min", std::abs(deltaMin));
            out.push_back({"CLOCKS",
                fwd ? fmt("Clocks spring forward %s", amt.c_str()) : fmt("Clocks fall back %s", amt.c_str()),
                fmt("%s %d %s \xC2\xB7 %s to %s", util::WEEKDAYS3[ltBefore.wday], ltBefore.d, util::MONTHS3[ltBefore.m - 1], beforeStr.c_str(), afterStr.c_str()),
                86});
        }
    }

    // Location-based Zero Shadow Day (Lahaina Noon, strictly tropical |lat| <= 23.5 deg) & high overhead Sun
    if (std::fabs(in.geo.lat) <= 23.5) {
        if (todayEv.noonAlt >= 89.3) {
            out.push_back({"SKY", "Zero Shadow Day (L\xC4\x81hain\xC4\x81 Noon)",
                fmt("%.1f\xC2\xB0 directly overhead at %s in %s \xC2\xB7 shadows vanish", todayEv.noonAlt, clock(todayEv.noon).c_str(), placeStr.c_str()), 82});
        } else {
            const DayEvents tomEv = dayEvents(d0 + 86400.0, in.geo);
            if (tomEv.noonAlt >= 89.3) {
                out.push_back({"SKY", "Zero Shadow Day tomorrow",
                    fmt("Sun passes directly overhead at %s in %s", clock(tomEv.noon).c_str(), placeStr.c_str()), 68});
            } else if (todayEv.noonAlt >= 89.0) {
                out.push_back({"SKY", "The Sun is almost directly overhead at noon",
                    fmt("%.1f\xC2\xB0 high at %s \xC2\xB7 shadows nearly vanish", todayEv.noonAlt, clock(todayEv.noon).c_str()), 80});
            } else if (todayEv.noonAlt >= 86.0) {
                out.push_back({"SKY", "The Sun passes close to overhead this week",
                    fmt("%.1f\xC2\xB0 high at %s", todayEv.noonAlt, clock(todayEv.noon).c_str()), 55});
            }
        }
    }

    // Golden hour cue (active right now, or beginning within 45 minutes)
    {
        auto checkGolden = [&](double startT, double endT, const char* which) -> bool {
            if (startT <= 0.0 || endT <= startT) return false;
            if (in.now >= startT && in.now < endT) {
                out.push_back({"LIGHT", fmt("%s golden hour right now", which), fmt("Warm low sun until %s", clock(endT).c_str()), 36});
                return true;
            }
            if (startT > in.now && startT - in.now <= 45.0 * 60.0) {
                const int mins = std::max(1, (int)std::lround((startT - in.now) / 60.0));
                out.push_back({"LIGHT", fmt("%s golden hour in %d min", which, mins), fmt("%s \xE2\x80\x93 %s", clock(startT).c_str(), clock(endT).c_str()), 34});
                return true;
            }
            return false;
        };
        bool added = false;
        if (todayEv.sun.hasRise && todayEv.golden.hasRise) added = checkGolden(todayEv.sun.rise, todayEv.golden.rise, "Morning");
        if (!added && todayEv.golden.hasSet && todayEv.sun.hasSet) checkGolden(todayEv.golden.set, todayEv.sun.set, "Evening");
    }

    // Moon close to a planet this evening
    {
        double best = 99; int bestP = -1; double bestT = 0;
        for (double t = d0 + 18 * 3600.0; t <= d0 + 30 * 3600.0; t += 1800.0) {
            MoonInfo m = moonInfo(t, in.geo);
            if (m.hor.alt < 5.0) continue;
            for (int p = 0; p < PLANET_COUNT; ++p) {
                PlanetInfo pi = planetInfo(p, t, in.geo);
                if (pi.hor.alt < 5.0 || pi.elongation < 15.0) continue;
                double sep = angularSeparation(m.eq, pi.eq);
                if (sep < best) { best = sep; bestP = p; bestT = t; }
            }
        }
        if (bestP >= 0 && best < 3.0)
            out.push_back({"SKY", fmt("The Moon passes %s", planetName(bestP)), fmt("%.1f\xC2\xB0 apart around %s", best, clock(bestT).c_str()), 66});
    }

    // history (on dates with multiple entries, alternate by year so every entry is reachable)
    {
        std::vector<const HistoryItem*> matches;
        for (const auto& h : HIST) if (h.m == L.m && h.d == L.d) matches.push_back(&h);
        if (!matches.empty()) {
            const HistoryItem* h = matches[(size_t)(std::abs(L.y) % (int)matches.size())];
            out.push_back({"ON THIS DAY", fmt("%d", h->year), h->text, 45});
        }
    }

    // ---- Every day has something to say. On a day with few special occasions the list would be empty ("A quiet day."), so
    // when there are fewer than three items, add what is true every day: the Moon, the next special day, the evening sky,
    // the length of the day and how far through the year it is. They sit below every real occasion (priority 10-30).
    // To add another kind, push one more TodayItem into 'fill' below. Only as many as are needed to reach three are shown.
    if (out.size() < 3) {
        std::vector<TodayItem> fill;
        const auto days = [&](double t) { return (int)(localAt(t).dayIndex - L.dayIndex); };
        const auto inDays = [](int n) { return n <= 0 ? std::string("today") : n == 1 ? std::string("tomorrow") : fmt("in %d days", n); };
        {   // the Moon, unless a lunar phase is already listed
            bool haveMoon = false;
            for (const auto& it : out) if (it.tag == "MOON" || it.tag == "POYA" || (it.tag == "SOON" && it.title.find("Moon") != std::string::npos)) haveMoon = true;
            if (!haveMoon && !in.omitMoonFill) {
                const MoonInfo m = moonInfo(in.now, in.geo);
                const double nf = nextPhaseTime(in.now, 2), nn = nextPhaseTime(in.now, 0);
                const bool full = nf < nn; const double t = full ? nf : nn;
                fill.push_back({"MOON", fmt("%s \xC2\xB7 %d%% lit", phaseName(m.elongation), (int)std::lround(m.illum * 100.0)),
                                fmt("Day %.0f of the cycle \xC2\xB7 %s %s at %s", std::floor(m.ageDays) + 1, full ? "Full Moon" : "New Moon", inDays(days(t)).c_str(), clock(t).c_str()), 28});
            }
        }
        if (hol) {   // the next public holiday, when it is further away than the week the list above already covers
            bool haveSoon = false;
            for (const auto& it : out) if (it.tag == "SOON") haveSoon = true;
            if (!haveSoon) {
                for (const auto& dy : holiday::upcoming(L.y, L.m, L.d, 70, 3)) {
                    const long long dd = (long long)std::llround(astro::daysFromCivil(dy.y, dy.m, dy.d) - astro::daysFromCivil(L.y, L.m, L.d));
                    if (dd < 1) continue;
                    fill.push_back({"NEXT", holiday::dayTitle(dy, multi) + " " + inDays((int)dd),
                                    fmt("%s %d %s \xC2\xB7 %s", util::WEEKDAYS3[astro::dayOfWeek(dy.y, dy.m, dy.d)], dy.d, util::MONTHS3[dy.m - 1], holiday::categories(dy.items[0]).c_str()), 26});
                    break;
                }
            }
        }
        {   // the best planet this evening (8 PM local)
            const double t8 = d0 + 20 * 3600.0; int best = -1; double bestAlt = 12.0;
            for (int p = 0; p < PLANET_COUNT; ++p) {
                const PlanetInfo pi = planetInfo(p, t8, in.geo);
                if (pi.elongation < 20.0) continue;
                if (pi.hor.alt > bestAlt) { bestAlt = pi.hor.alt; best = p; }
            }
            if (best >= 0) {
                const PlanetInfo pi = planetInfo(best, t8, in.geo);
                fill.push_back({"TONIGHT", fmt("%s is up this evening", planetName(best)), fmt("%.0f\xC2\xB0 high in the %s at %s \xC2\xB7 magnitude %+.1f", pi.hor.alt, util::compass16(pi.hor.az).c_str(), clock(t8).c_str(), pi.mag), 22});
            }
        }
        {   // the day itself
            const std::string dl = dayLengthTextFrom(todayEv, dayEvents(dPrev, in.geo));
            const size_t p = dl.find(" of daylight");
            if (p != std::string::npos) {
                const std::string sep = " \xC2\xB7 ";
                const size_t q = dl.find(sep, p);
                fill.push_back({"DAYLIGHT", dl.substr(0, p) + " of daylight", q != std::string::npos ? dl.substr(q + sep.size()) : std::string(), 18});
            }
        }
        {
            const YearInfo y = yearInfo(L);
            fill.push_back({"YEAR", fmt("Day %d of %d", y.doy, y.daysInYear), fmt("Week %d \xC2\xB7 %d days left in %d", y.week, y.daysLeft, L.y), 12});
        }
        std::stable_sort(fill.begin(), fill.end(), [](const TodayItem& a, const TodayItem& b) { return a.priority > b.priority; });
        for (const auto& f : fill) { if (out.size() >= 3) break; out.push_back(f); }
    }

    std::stable_sort(out.begin(), out.end(), [](const TodayItem& a, const TodayItem& b) { return a.priority > b.priority; });
    return out;
}

} // namespace today
