// Meridian shared typographic ASCII clock, interactive hover shader, astronomical Day/Night map,
// pixel-art micro-dial, and 10-condition reactive ASCII weather diorama engine.
// Used by both the year-round ASCII tab (scene_ascii.cpp) and the seasonal New Year tab (scene_dotmatrix.cpp).
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "scene.h"
#include "scene_dotmatrix_ocean.h"

namespace app {
namespace ascii_fx {

using namespace gfx;
using app::dm_ocean::clampf;
using app::dm_ocean::clampi;

constexpr float PI_F = 3.14159265358979323846f;
inline uint8_t toU8(float v) { return (uint8_t)std::lround(clampf(v, 0.f, 1.f) * 255.f); }

inline uint32_t hashU(unsigned x, unsigned y, unsigned s) {
    uint32_t v = x * 374761393u ^ y * 668265263u ^ s * 1442695041u;
    v = (v ^ (v >> 13)) * 1274126177u;
    return v ^ (v >> 16);
}
inline float hashF(unsigned x, unsigned y, unsigned s) {
    return (float)(hashU(x, y, s) & 0xFFFFu) * (1.f / 65535.f);
}
inline float easeOutQuint(float t) { float u = 1.f - clampf(t, 0.f, 1.f); return 1.f - u * u * u * u * u; }
inline float easeInOutQuart(float t) {
    t = clampf(t, 0.f, 1.f);
    return t < 0.5f ? 8.f * t * t * t * t : 1.f - std::pow(-2.f * t + 2.f, 4.f) * 0.5f;
}
inline float easeInOutCubic(float t) {
    t = clampf(t, 0.f, 1.f);
    return t < 0.5f ? 4.f * t * t * t : 1.f - std::pow(-2.f * t + 2.f, 3.f) * 0.5f;
}
inline float mixf(float a, float b, float t) { return a + (b - a) * t; }
inline float smooth01(float x) { x = clampf(x, 0.f, 1.f); return x * x * (3.f - 2.f * x); }

// Uses gfx::emberize directly so ASCII & New Year tabs honor Meridian's bedtime Ember palette seamlessly.

inline std::string fmtTzOffset(int tzSec) {
    char sign = tzSec < 0 ? '-' : '+';
    int a = std::abs(tzSec);
    return util::fmt("UTC%c%02d:%02d", sign, a / 3600, (a % 3600) / 60);
}

// ---------------------------------------------------------------- Curated World Clock Cities (with live DST!)
struct WorldCityDef {
    const char* city;
    const char* country;
    const char* winTz;
    int fallbackTzSec;
};

static constexpr int WORLD_CITY_COUNT = 12;
static const WorldCityDef WORLD_CITIES[WORLD_CITY_COUNT] = {
    { "TOKYO",     "JAPAN",          "Tokyo Standard Time",            9 * 3600 },
    { "LONDON",    "UNITED KINGDOM", "GMT Standard Time",              0        },
    { "NEW YORK",  "UNITED STATES",  "Eastern Standard Time",         -5 * 3600 },
    { "DUBAI",     "UAE",            "Arabian Standard Time",          4 * 3600 },
    { "SYDNEY",    "AUSTRALIA",      "AUS Eastern Standard Time",     10 * 3600 },
    { "PARIS",     "FRANCE",         "Romance Standard Time",          1 * 3600 },
    { "SINGAPORE", "SINGAPORE",      "Singapore Standard Time",        8 * 3600 },
    { "ZURICH",    "SWITZERLAND",    "W. Europe Standard Time",        1 * 3600 },
    { "LOS ANGELES","UNITED STATES", "Pacific Standard Time",         -8 * 3600 },
    { "SEOUL",     "SOUTH KOREA",    "Korea Standard Time",            9 * 3600 },
    { "AUCKLAND",  "NEW ZEALAND",    "New Zealand Standard Time",     12 * 3600 },
    { "BERLIN",    "GERMANY",        "W. Europe Standard Time",        1 * 3600 },
};

inline int worldCityOffsetSec(int idx, double unixSec) {
    const auto& c = WORLD_CITIES[clampi(idx, 0, WORLD_CITY_COUNT - 1)];
    int off = c.fallbackTzSec;
    if (lookupWinTzOffset(c.winTz, unixSec, off)) return off;
    return c.fallbackTzSec;
}

// ---------------------------------------------------------------- Mood Palettes & Style Enums
enum class ColorMood : int { AbyssalPearl = 0, ChampagneAmber = 1, AuroraMint = 2, Count = 3 };
inline const char* moodName(int i) {
    static const char* const k[3] = {"Abyssal Pearl", "Champagne Amber", "Aurora Mint"};
    return k[clampi(i, 0, 2)];
}

enum class AnimMode : int { VerticalRoll = 0, LiquidWave = 1, BlurDissolve = 2, CleanCipher = 3, Sonnet = 4, Count = 5 };
inline const char* animName(int i) {
    static const char* const k[5] = {"Vertical Roll", "Liquid Wave", "Blur Dissolve", "Clean Cipher", "Sonnet"};
    return k[clampi(i, 0, 4)];
}

enum class AsciiFontStyle : int { DmMono = 0, SoraMedium = 1, SoraLight = 2, VectorSdf = 3, Count = 4 };
inline const char* asciiFontName(int i) {
    static const char* const k[4] = {"DM Mono", "Sora Medium", "Sora Light", "Vector"};
    return k[clampi(i, 0, 3)];
}

enum class WorldFaceStyle : int { Digital = 0, Analog = 1, Count = 2 };
inline const char* worldFaceName(int i) {
    static const char* const k[2] = {"Digital", "Analog"};
    return k[clampi(i, 0, 1)];
}

struct MoodPalette {
    Color edgeGlyph;
    Color midGlyph;
    Color coreGlyph;
    Color glintAccent;
    Color bloomTint;
    Color colonColor;
    Color primaryAccent;
    Color primaryCore;
    Color secondaryAccent;
    Color secondaryBright;
    Color unitLabel;
    Color unitRule;
    Color waveFlashA;
    Color waveFlashB;
    Color darkInk;
};

inline MoodPalette getMoodPalette(int moodIdx, float emb = 0.f) {
    MoodPalette p{};
    const int m = clampi(moodIdx, 0, 2);
    if (m == 0) {
        p.edgeGlyph       = rgb(0x2E79A8);
        p.midGlyph        = rgb(0x74DCFF);
        p.coreGlyph       = rgb(0xF0FAFF);
        p.glintAccent     = rgb(0xFFE2A8);
        p.bloomTint       = rgb(0x46BEFA);
        p.colonColor      = rgb(0x88E2FF);
        p.primaryAccent   = rgb(0xF2A638);
        p.primaryCore     = rgb(0xFFF0C6);
        p.secondaryAccent = rgb(0x46C4F4);
        p.secondaryBright = rgb(0xBCEEFF);
        p.unitLabel       = rgb(0x8AD6F5);
        p.unitRule        = rgb(0x46C4F4);
        p.waveFlashA      = rgb(0xFFB347);
        p.waveFlashB      = rgb(0xFFF3D4);
        p.darkInk         = rgb(0x09131F);
    } else if (m == 1) {
        p.edgeGlyph       = rgb(0xA6521C);
        p.midGlyph        = rgb(0xF6AE4E);
        p.coreGlyph       = rgb(0xFFF6DF);
        p.glintAccent     = rgb(0x8EE4FF);
        p.bloomTint       = rgb(0xF29E38);
        p.colonColor      = rgb(0xFFCA74);
        p.primaryAccent   = rgb(0xF2A638);
        p.primaryCore     = rgb(0xFFF0C6);
        p.secondaryAccent = rgb(0x46C4F4);
        p.secondaryBright = rgb(0xBCEEFF);
        p.unitLabel       = rgb(0xF5BE74);
        p.unitRule        = rgb(0xF2A638);
        p.waveFlashA      = rgb(0x5EE0FF);
        p.waveFlashB      = rgb(0xE8FCFF);
        p.darkInk         = rgb(0x180C04);
    } else {
        p.edgeGlyph       = rgb(0x1D7A6E);
        p.midGlyph        = rgb(0x52E6C8);
        p.coreGlyph       = rgb(0xECFFF9);
        p.glintAccent     = rgb(0xFFD996);
        p.bloomTint       = rgb(0x3CD9BC);
        p.colonColor      = rgb(0x88F5DE);
        p.primaryAccent   = rgb(0xF2A638);
        p.primaryCore     = rgb(0xFFF0C6);
        p.secondaryAccent = rgb(0x46DFC4);
        p.secondaryBright = rgb(0xC2FFF3);
        p.unitLabel       = rgb(0x88EBD8);
        p.unitRule        = rgb(0x46DFC4);
        p.waveFlashA      = rgb(0xFFB84D);
        p.waveFlashB      = rgb(0xFFF4D4);
        p.darkInk         = rgb(0x061916);
    }
    if (emb > 0.005f) {
        p.edgeGlyph       = emberize(p.edgeGlyph, emb);
        p.midGlyph        = emberize(p.midGlyph, emb);
        p.coreGlyph       = emberize(p.coreGlyph, emb);
        p.glintAccent     = emberize(p.glintAccent, emb);
        p.bloomTint       = emberize(p.bloomTint, emb);
        p.colonColor      = emberize(p.colonColor, emb);
        p.primaryAccent   = emberize(p.primaryAccent, emb);
        p.primaryCore     = emberize(p.primaryCore, emb);
        p.secondaryAccent = emberize(p.secondaryAccent, emb);
        p.secondaryBright = emberize(p.secondaryBright, emb);
        p.unitLabel       = emberize(p.unitLabel, emb);
        p.unitRule        = emberize(p.unitRule, emb);
        p.waveFlashA      = emberize(p.waveFlashA, emb);
        p.waveFlashB      = emberize(p.waveFlashB, emb);
        p.darkInk         = emberize(p.darkInk, emb);
    }
    return p;
}

struct HudTokens {
    Color cardFill    = rgb(0x060A14, 0.88f);
    Color cardFillHov = rgb(0x0B1324, 0.94f);
    Color cardBorder  = rgb(0x284366, 0.56f);
    Color cardTopSpec = rgb(0x7CC8FF, 0.14f);
    Color goldAccent  = rgb(0xF5A538);
    Color goldCore    = rgb(0xFFF0C8);
    Color goldDim     = rgb(0x9E7B48);
    Color iceAccent   = rgb(0x46C4F4);
    Color iceBright   = rgb(0xC2F1FF);
    Color pearlInk    = rgb(0xF5F7FA);
    Color slateInk    = rgb(0x758CA6);
    Color graphInk    = rgb(0x41546A);

    static HudTokens make(float emb) {
        HudTokens t;
        if (emb > 0.005f) {
            t.cardFill    = emberize(t.cardFill, emb);
            t.cardFillHov = emberize(t.cardFillHov, emb);
            t.cardBorder  = emberize(t.cardBorder, emb);
            t.cardTopSpec = emberize(t.cardTopSpec, emb);
            t.goldAccent  = emberize(t.goldAccent, emb);
            t.goldCore    = emberize(t.goldCore, emb);
            t.goldDim     = emberize(t.goldDim, emb);
            t.iceAccent   = emberize(t.iceAccent, emb);
            t.iceBright   = emberize(t.iceBright, emb);
            t.pearlInk    = emberize(t.pearlInk, emb);
            t.slateInk    = emberize(t.slateInk, emb);
            t.graphInk    = emberize(t.graphInk, emb);
        }
        return t;
    }
};

// ---------------------------------------------------------------- Hard-Edged Architectural Card & Pixel Analog Dial
inline void drawHardCard(Gfx& g, float x, float y, float w, float h, const HudTokens& T,
                         bool goldRim = false, bool hov = false, float op = 1.f) {
    g.fillRect(x, y + 4.f, w, h, Color{0, 0, 0, 0.54f * op});
    g.fillRect(x, y, w, h, mulA(hov ? T.cardFillHov : T.cardFill, op));
    Color rim = goldRim ? withA(T.goldAccent, (hov ? 0.85f : 0.50f) * op)
                        : (hov ? withA(T.iceAccent, 0.72f * op) : mulA(T.cardBorder, op));
    g.strokeRoundRect(x + 0.5f, y + 0.5f, std::max(1.f, w - 1.f), std::max(1.f, h - 1.f), 0.f, rim, 1.1f);
    Color spec = mulA(goldRim ? withA(T.goldCore, 0.28f) : T.cardTopSpec, op);
    g.line(x + 1.f, y + 1.f, x + w - 1.f, y + 1.f, spec, 1.f, false);
    float tk = std::min(5.f, std::min(w, h) * 0.22f);
    Color ck = mulA(goldRim ? withA(T.goldCore, 0.78f) : (hov ? withA(T.iceBright, 0.85f) : withA(T.slateInk, 0.55f)), op);
    g.line(x, y + 0.5f, x + tk, y + 0.5f, ck, 1.2f, false);
    g.line(x + 0.5f, y, x + 0.5f, y + tk, ck, 1.2f, false);
    g.line(x + w - tk, y + 0.5f, x + w, y + 0.5f, ck, 1.2f, false);
    g.line(x + w - 0.5f, y, x + w - 0.5f, y + tk, ck, 1.2f, false);
    g.line(x, y + h - 0.5f, x + tk, y + h - 0.5f, ck, 1.2f, false);
    g.line(x + 0.5f, y + h - tk, x + 0.5f, y + h, ck, 1.2f, false);
    g.line(x + w - tk, y + h - 0.5f, x + w, y + h - 0.5f, ck, 1.2f, false);
    g.line(x + w - 0.5f, y + h - tk, x + w - 0.5f, y + h, ck, 1.2f, false);
}

inline void drawHardLedSquare(Gfx& g, float cx, float cy, float r, const Color& body, const Color& core,
                              bool glowOn, float gMul = 1.f, float op = 1.f) {
    if (glowOn) g.glow(cx, cy, r * 3.0f, body, 0.24f * gMul * body.a * op);
    g.fillRect(cx - r, cy - r, r * 2.f, r * 2.f, mulA(body, op));
    if (core.a > 0.02f) {
        float cr = r * 0.52f;
        g.fillRect(cx - cr, cy - cr, cr * 2.f, cr * 2.f, mulA(core, op));
    }
}

// Crisp pixel-art horological analog clock face (23x23 high-craft watch face when no second hand & box >= 44px; 19x19 compact otherwise)
inline void drawPixelAnalogClock(Gfx& g, float cx, float cy, float radius, const util::LocalTime& WT,
                                 const HudTokens& T, const MoodPalette& MP, float op = 1.f, bool showSeconds = true) {
    const float boxSz = std::max(28.f, std::floor(radius * 2.f + 6.f));
    const float bx0 = std::floor(cx - boxSz * 0.5f), by0 = std::floor(cy - boxSz * 0.5f);
    g.vGradientRect(bx0, by0, boxSz, boxSz, mulA(rgb(0x060C18, 0.97f), op), mulA(rgb(0x02050B, 0.99f), op));
    g.strokeRoundRect(bx0 + 0.5f, by0 + 0.5f, boxSz - 1.f, boxSz - 1.f, 0.f, withA(T.graphInk, 0.62f * op), 1.f);
    g.line(bx0 + 1.f, by0 + 1.f, bx0 + boxSz - 1.f, by0 + 1.f, withA(T.cardTopSpec, 0.42f * op), 1.f, false);
    // Subtle gold architectural corner ticks on the watch bezel
    const float ck = std::min(4.f, boxSz * 0.10f);
    const Color tc = withA(T.goldAccent, 0.62f * op);
    g.line(bx0, by0 + 0.5f, bx0 + ck, by0 + 0.5f, tc, 1.f, false);
    g.line(bx0 + 0.5f, by0, bx0 + 0.5f, by0 + ck, tc, 1.f, false);
    g.line(bx0 + boxSz - ck, by0 + 0.5f, bx0 + boxSz, by0 + 0.5f, tc, 1.f, false);
    g.line(bx0 + boxSz - 0.5f, by0, bx0 + boxSz - 0.5f, by0 + ck, tc, 1.f, false);
    g.line(bx0, by0 + boxSz - 0.5f, bx0 + ck, by0 + boxSz - 0.5f, tc, 1.f, false);
    g.line(bx0 + 0.5f, by0 + boxSz - ck, bx0 + 0.5f, by0 + boxSz, tc, 1.f, false);
    g.line(bx0 + boxSz - ck, by0 + boxSz - 0.5f, bx0 + boxSz, by0 + boxSz - 0.5f, tc, 1.f, false);
    g.line(bx0 + boxSz - 0.5f, by0 + boxSz - ck, bx0 + boxSz - 0.5f, by0 + boxSz, tc, 1.f, false);

    const bool hiRes = (!showSeconds && boxSz >= 44.f);
    const int G = hiRes ? 23 : 19;
    const int C = G / 2;
    const float pad = hiRes ? 4.f : 3.f;
    const float pitch = (boxSz - pad * 2.f) / (float)G;
    const float ox = bx0 + pad, oy = by0 + pad;
    const float pxSz = std::max(1.15f, pitch * 0.84f);

    auto putPx = [&](int gx, int gy, const Color& col, float glowA = 0.f) {
        if (gx < 0 || gx >= G || gy < 0 || gy >= G) return;
        float rx = ox + gx * pitch + (pitch - pxSz) * 0.5f;
        float ry = oy + gy * pitch + (pitch - pxSz) * 0.5f;
        if (glowA > 0.01f) g.glow(rx + pxSz * 0.5f, ry + pxSz * 0.5f, pitch * 2.6f, col, glowA * op);
        g.fillRect(rx, ry, pxSz, pxSz, mulA(col, op));
    };

    const float ringIn  = hiRes ? 9.65f : 7.80f;
    const float ringOut = hiRes ? 10.75f : 8.85f;
    const float idxR    = hiRes ? 9.85f : 8.00f;
    for (int gy = 0; gy < G; ++gy) {
        for (int gx = 0; gx < G; ++gx) {
            float d = std::hypot((float)(gx - C), (float)(gy - C));
            if (d >= ringIn && d <= ringOut)             putPx(gx, gy, rgb(0x233E5E, 0.90f));
            else if (d < ringIn && ((gx + gy) & 1) == 0) putPx(gx, gy, rgb(0x0B1524, 0.58f));
        }
    }
    for (int hi = 0; hi < 12; ++hi) {
        float ang = (hi * 30.f - 90.f) * PI_F / 180.f;
        int gx = C + (int)std::lround(std::cos(ang) * idxR);
        int gy = C + (int)std::lround(std::sin(ang) * idxR);
        bool card = (hi % 3 == 0);
        putPx(gx, gy, card ? (hi == 0 ? T.goldCore : T.goldAccent) : withA(T.slateInk, 0.72f),
              card ? (hi == 0 ? 0.26f : 0.16f) : 0.f);
        if (hiRes && card) {
            // Subtle inner cardinal baton tick (double-pixel crown at 12, crisp batons at 3/6/9)
            int ix = C + (int)std::lround(std::cos(ang) * (idxR - 1.15f));
            int iy = C + (int)std::lround(std::sin(ang) * (idxR - 1.15f));
            putPx(ix, iy, hi == 0 ? T.goldAccent : withA(T.goldAccent, 0.72f), hi == 0 ? 0.16f : 0.f);
        }
    }

    auto drawPxHand = [&](float deg, float len, const Color& col, float glowA) {
        float rad = (deg - 90.f) * PI_F / 180.f;
        int x0 = C, y0 = C;
        int x1 = C + (int)std::lround(std::cos(rad) * len);
        int y1 = C + (int)std::lround(std::sin(rad) * len);
        int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
        int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
        int err = dx + dy;
        while (true) {
            putPx(x0, y0, col, glowA);
            if (x0 == x1 && y0 == y1) break;
            int e2 = 2 * err;
            if (e2 >= dy) { err += dy; x0 += sx; }
            if (e2 <= dx) { err += dx; y0 += sy; }
        }
    };
    const float hrLen  = hiRes ? 5.6f : (showSeconds ? 4.6f : 4.9f);
    const float minLen = hiRes ? 8.2f : (showSeconds ? 6.6f : 6.9f);
    drawPxHand(((WT.hh % 12) + WT.mm / 60.f) * 30.f, hrLen, T.pearlInk, 0.13f);
    drawPxHand((WT.mm + (showSeconds ? WT.ss / 60.f : 0.f)) * 6.f, minLen, MP.secondaryBright, 0.15f);
    if (showSeconds) drawPxHand((WT.ss + (float)WT.fracSec) * 6.f, 7.2f, T.goldAccent, 0.14f);
    putPx(C, C, T.goldCore, 0.36f);
}

// ---------------------------------------------------------------- Astronomical Day/Night & Current Midnight Helpers
struct GlobalSolarInfo {
    double lonMid = 0.0;          // daily 00:00 solar midnight longitude (-180..+180)
    double sunLatRad = 0.0;
    double sunLonRad = 0.0;
    bool isRollout = false, allReached = false;
    int waveYear = 2027;
    double waveLonDeg = 180.0;    // Jan 1 00:00 New Year wave frontier (+180 -> -180 during rollout)
    double hoursToUtcJan1 = 0.0;  // positive before Jan 1 00:00 UTC, negative after
    int waveZones = 0;            // strictly monotonic 0..24 zones already in waveYear
    std::string midLabel;
    std::string waveLabel;
};

inline GlobalSolarInfo computeGlobalSolar(double now, int targetYear = 2027) {
    GlobalSolarInfo info;
    info.waveYear = targetYear;
    const astro::SunInfo si = astro::sunInfo(now, astro::Geo{0.0, 0.0});
    info.sunLatRad = astro::rad(si.eq.dec);
    info.sunLonRad = astro::rad(astro::norm180(si.eq.ra - astro::gmstDeg(now)));

    double utcDayStart = std::floor(now / 86400.0) * 86400.0;
    double utcHour = (now - utcDayStart) / 3600.0;
    double lonMid = astro::norm180(15.0 * (24.0 - utcHour));
    info.lonMid = lonMid;

    int midTzH = (int)std::lround(lonMid / 15.0);
    if (midTzH == -12) midTzH = 12;
    info.midLabel = (midTzH == 0) ? "00:00 UTC+0"
                  : util::fmt("00:00 UTC%c%d", midTzH > 0 ? '+' : '-', std::abs(midTzH));

    const double jan1Utc = astro::daysFromCivil(targetYear, 1, 1) * 86400.0;
    const double hoursToUtcJan1 = (jan1Utc - now) / 3600.0;
    info.hoursToUtcJan1 = hoursToUtcJan1;
    if (hoursToUtcJan1 <= 14.0 && hoursToUtcJan1 > -12.0) {
        info.isRollout = true;
        const double elapsedH = 14.0 - hoursToUtcJan1; // 0..26h across UTC+14 -> UTC-12
        info.waveZones = std::max(1, std::min(24, (int)std::floor(elapsedH * 24.0 / 26.0) + 1));
        if (hoursToUtcJan1 > 12.0) {
            info.waveLonDeg = 180.0;
            const int leadH = (hoursToUtcJan1 <= 13.0) ? 13 : 14;
            info.waveLabel = util::fmt("%04d \xC2\xB7 UTC+%d", targetYear, leadH);
        } else {
            info.waveLonDeg = std::max(-180.0, std::min(180.0, hoursToUtcJan1 * 15.0));
            const int wTzH = (int)std::lround(hoursToUtcJan1);
            info.waveLabel = (wTzH == 0)
                ? util::fmt("%04d \xC2\xB7 UTC+0", targetYear)
                : util::fmt("%04d \xC2\xB7 UTC%c%d", targetYear, wTzH > 0 ? '+' : '-', std::abs(wTzH));
        }
    } else {
        util::LocalTime U = util::toLocal(now, 0);
        if (hoursToUtcJan1 <= -12.0 || (U.m == 1 && U.d <= 7)) {
            info.allReached = true;
            info.waveYear = (U.m == 1 && U.d <= 7) ? U.y : targetYear;
            info.waveLonDeg = -180.0;
            info.waveZones = 24;
            info.waveLabel = util::fmt("ALL IN %04d", info.waveYear);
        } else {
            info.waveLonDeg = 180.0;
            info.waveZones = 0;
            info.waveLabel = util::fmt("0/24 IN %04d", targetYear);
        }
    }
    return info;
}

// Returns whether a map coordinate (latDeg, lonDeg) has already crossed into waveYear during/after the New Year rollout.
inline bool pointInNewYearWave(double latDeg, double lonDeg, const GlobalSolarInfo& w) {
    if (w.allReached) return true;
    if (!w.isRollout) return false;
    // New Zealand observes NZDT (UTC+13) on Dec 31 -> lights up right at 11:00 UTC along with Samoa/Tonga.
    if (w.hoursToUtcJan1 <= 13.0 && lonDeg >= 165.0 && latDeg <= -30.0) return true;
    return lonDeg >= w.waveLonDeg;
}

inline float solarElevationSin(double latDeg, double lonDeg, const GlobalSolarInfo& w) {
    double latR = astro::rad(latDeg);
    double lonR = astro::rad(lonDeg);
    return (float)(std::sin(latR) * std::sin(w.sunLatRad)
                 + std::cos(latR) * std::cos(w.sunLatRad) * std::cos(lonR - w.sunLonRad));
}

// ---------------------------------------------------------------- Vector-Stroke SDF Numeral Font (Cascade Roll / Vector Typeface)
namespace numfont {
constexpr int   BIG_W  = 13, BIG_H = 23;
constexpr float NUM_HW = 1.55f;
constexpr int   PAD    = 3;
constexpr int   FW     = BIG_W + 2 * PAD, FH = BIG_H + 2 * PAD;
struct Seg { float x0, y0, x1, y1; };
using Path = std::vector<Seg>;

inline float& cellD(int d, int j, int i) {
    static float g_d[10][FH][FW]{};
    return g_d[d][j][i];
}
inline bool& builtFlag() { static bool b = false; return b; }

inline void line(Path& p, float x0, float y0, float x1, float y1) { p.push_back({x0, y0, x1, y1}); }
inline void arc(Path& p, float cx, float cy, float rx, float ry, float a0, float a1) {
    const int n = std::max(3, (int)std::ceil(std::fabs(a1 - a0) / 5.f));
    float px = 0.f, py = 0.f;
    for (int i = 0; i <= n; ++i) {
        const float a = (a0 + (a1 - a0) * (float)i / (float)n) * (PI_F / 180.f);
        const float x = cx + rx * std::cos(a), y = cy + ry * std::sin(a);
        if (i > 0) line(p, px, py, x, y);
        px = x; py = y;
    }
}
inline Path makePath(int d) {
    Path p;
    const float XL = 2.1f, XR = 10.9f, CX = 6.5f, YT = 2.0f, YB = 21.0f, R = 4.4f;
    const float YA = YT + R, YZ = YB - R;
    switch (d) {
    case 0:
        arc(p, CX, YA, R, R, 180.f, 360.f); line(p, XR, YA, XR, YZ);
        arc(p, CX, YZ, R, R, 0.f, 180.f);   line(p, XL, YZ, XL, YA);
        break;
    case 1:
        line(p, 7.2f, YT, 7.2f, YB);
        line(p, 7.2f, YT, 3.4f, 5.8f);
        line(p, 3.0f, YB, 11.0f, YB);
        break;
    case 2:
        arc(p, CX, YA, R, R, 180.f, 395.f);
        line(p, CX + R * std::cos(35.f * PI_F / 180.f), YA + R * std::sin(35.f * PI_F / 180.f), XL, YB);
        line(p, XL, YB, XR, YB);
        break;
    case 3:
        arc(p, 6.3f, 6.4f, 4.4f, 4.4f, 205.f, 450.f);
        arc(p, 6.2f, 16.2f, 4.8f, 4.8f, 270.f, 515.f);
        line(p, 4.4f, 11.2f, 6.3f, 11.2f);
        break;
    case 4:
        line(p, 8.6f, YT, 8.6f, YB);
        line(p, 8.6f, YT, 2.2f, 14.8f);
        line(p, 2.2f, 14.8f, 11.0f, 14.8f);
        break;
    case 5:
        line(p, 10.6f, YT, 3.6f, YT);
        line(p, 3.6f, YT, 3.2f, 11.8f);
        arc(p, 6.4f, 15.6f, 4.5f, 5.4f, 225.f, 510.f);
        break;
    case 6: case 9:
        arc(p, 6.5f, 15.4f, 4.4f, 5.6f, 0.f, 360.f);
        line(p, XL, 15.4f, XL, YA);
        arc(p, CX, YA, R, R, 180.f, 300.f);
        break;
    case 7:
        line(p, XL, YT, XR, YT);
        line(p, XR, YT, 4.8f, YB);
        break;
    case 8:
        arc(p, 6.5f, 6.2f, 3.9f, 4.2f, 0.f, 360.f);
        arc(p, 6.5f, 15.8f, 4.4f, 5.2f, 0.f, 360.f);
        break;
    default: break;
    }
    if (d == 9) {
        for (auto& s : p) {
            s.x0 = (float)BIG_W - s.x0; s.y0 = (float)BIG_H - s.y0;
            s.x1 = (float)BIG_W - s.x1; s.y1 = (float)BIG_H - s.y1;
        }
    }
    return p;
}
inline float segDist2(const Seg& s, float px, float py) {
    const float vx = s.x1 - s.x0, vy = s.y1 - s.y0;
    const float wx = px - s.x0, wy = py - s.y0;
    const float l2 = vx * vx + vy * vy;
    float t = l2 > 1e-8f ? (wx * vx + wy * vy) / l2 : 0.f;
    t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
    const float dx = wx - vx * t, dy = wy - vy * t;
    return dx * dx + dy * dy;
}
inline void ensureBuilt() {
    if (builtFlag()) return;
    builtFlag() = true;
    for (int d = 0; d < 10; ++d) {
        const Path p = makePath(d);
        for (int j = 0; j < FH; ++j) {
            for (int i = 0; i < FW; ++i) {
                const float px = (float)(i - PAD) + 0.5f, py = (float)(j - PAD) + 0.5f;
                float best = 1e9f;
                for (const Seg& s : p) best = std::min(best, segDist2(s, px, py));
                cellD(d, j, i) = std::sqrt(best) - NUM_HW;
            }
        }
    }
}
inline float sampleD(int dig, float x, float y) {
    const float u = x - 0.5f + (float)PAD, v = y - 0.5f + (float)PAD;
    const float fi = std::floor(u), fj = std::floor(v);
    const int i0 = (int)fi, j0 = (int)fj;
    const float fu = u - fi, fv = v - fj;
    auto at = [&](int i, int j) { return cellD(dig, clampi(j, 0, FH - 1), clampi(i, 0, FW - 1)); };
    const float a = at(i0, j0), b = at(i0 + 1, j0), c = at(i0, j0 + 1), e = at(i0 + 1, j0 + 1);
    return (a + (b - a) * fu) * (1.f - fv) + (c + (e - c) * fu) * fv;
}
struct Shade { float cov = 0.f, light = 0.f, nx = 0.f, ny = 0.f, depth = 0.f; };
inline float tubeLight(float nx, float ny, float depth, float halfW) {
    const float tilt = 1.f - clampf(depth / halfW, 0.f, 1.f);
    const float vx = nx * tilt * 0.9f, vy = ny * tilt * 0.9f, vz = 0.5f;
    const float inv = 1.f / std::sqrt(vx * vx + vy * vy + vz * vz);
    return clampf((vx * -0.476f + vy * -0.667f + vz * 0.571f) * inv, 0.f, 1.f);
}
inline Shade shadeAt(int dig, float x, float y) {
    Shade s;
    const float d = sampleD(dig, x, y);
    s.cov = clampf(0.5f - d, 0.f, 1.f);
    if (s.cov <= 0.f) return s;
    const float e = 0.6f;
    const float gx = sampleD(dig, x + e, y) - sampleD(dig, x - e, y);
    const float gy = sampleD(dig, x, y + e) - sampleD(dig, x, y - e);
    const float gl = std::sqrt(gx * gx + gy * gy);
    if (gl > 1e-4f) { s.nx = gx / gl; s.ny = gy / gl; }
    s.depth = std::max(0.f, -d);
    s.light = tubeLight(s.nx, s.ny, s.depth, NUM_HW);
    return s;
}
inline float covAt(int dig, float x, float y) { return clampf(0.5f - sampleD(dig, x, y), 0.f, 1.f); }
inline float blurCov(int dig, float x, float y, float blur) {
    if (blur < 0.2f) return covAt(dig, x, y);
    const int K = 5;
    float acc = 0.f;
    for (int i = 0; i < K; ++i) acc += covAt(dig, x, y + blur * ((float)i / (float)(K - 1) - 0.5f));
    return acc * (1.f / (float)K);
}
} // namespace numfont

static constexpr float CASCADE_DUR       = 0.56f;
static constexpr float CASCADE_STAG      = 0.16f;
static constexpr float CASCADE_SLOT_STAG = 0.035f;
static constexpr uint32_t CASCADE_GLINTS[7] = {
    0xFF6B8A, 0xFFB347, 0x5AD8FF, 0xA78BFA, 0x3EE6C4, 0xFFF2D4, 0x7CEBFF
};
inline float cascadeRollEase(float u) {
    u = clampf(u, 0.f, 1.f);
    const float w = 0.55f * u + 0.45f * (u * u * (3.f - 2.f * u));
    const float v = 1.f - w;
    return 1.f - v * v * v;
}
inline float cascadeRollSlope(float u) {
    const float a = std::max(0.f, u - 0.01f), b = std::min(1.f, u + 0.01f);
    return (cascadeRollEase(b) - cascadeRollEase(a)) / (b - a);
}
inline float cascadeSheenAt(int gx, int gy, double now) {
    const float c = (float)std::fmod(now * 34.0, 520.0) - 40.f;
    const float q = (float)gx + 1.6f * (float)gy - c;
    return std::exp(-(q * q) * (1.f / (2.f * 15.f * 15.f)));
}

// ---------------------------------------------------------------- Shared Typographic ASCII Numeral & Hover Engine
static constexpr int RAMP_N = 10;
static constexpr char RAMP_CHARS[RAMP_N] = { '.', ':', '-', '=', '+', '*', 'x', '%', '#', '@' };
static constexpr int CIPHER_N = 8;
static constexpr char CIPHER_CHARS[CIPHER_N] = { '/', '\\', ':', '+', '=', '0', '1', '*' };
static constexpr int HOVER_N = 9;
static constexpr uint32_t HOVER_CP[HOVER_N] = { 0x00B7u, ':', ';', '+', '*', '|', '#', '%', '@' };
static constexpr int CASCADE_N = 13;
static constexpr char CASCADE_CHARS[CASCADE_N] = { 'o', '&', '|', '0', '1', '2', '3', '4', '5', '6', '7', '8', '9' };
static constexpr int ATLAS_N = RAMP_N + CIPHER_N + HOVER_N + CASCADE_N; // 40 glyphs
static constexpr int IDX_DOT   = 0;
static constexpr int IDX_COLON = 1;
static constexpr int IDX_DASH  = 2;
static constexpr int IDX_EQ    = 3;
static constexpr int IDX_O     = RAMP_N + CIPHER_N + HOVER_N + 0;
static constexpr int IDX_AMP   = RAMP_N + CIPHER_N + HOVER_N + 1;
static constexpr int IDX_PIPE  = RAMP_N + CIPHER_N + HOVER_N + 2;
static constexpr int IDX_D0    = RAMP_N + CIPHER_N + HOVER_N + 3;
static constexpr int CASCADE_RAMP_N = 11;
static constexpr int CASCADE_RAMP[CASCADE_RAMP_N] = { 0, 1, 2, 4, 3, 5, IDX_O, 7, IDX_AMP, 8, 9 };

struct DigitSlot {
    int cur = -1;
    int prev = -1;
    float animT = 1.f;
    uint32_t flipSeq = 0;
};

struct AsciiFirework {
    float x, y, vx, vy, life, maxLife;
    Color col;
};

struct TypoAsciiEngine {
    int cols = 0, rows = 0, cw = 0, ch = 0, bw = 0, bh = 0;
    int digCols = 18, digRows = 19;
    int colCols = 4;
    static constexpr int SS = 4;
    int hiW = 0, hiH = 0;
    int cachedFont = -1;
    bool cachedCountdown = false;

    std::array<std::vector<uint8_t>, ATLAS_N> charMasks;
    std::array<std::vector<float>, 10> digitFields;
    std::vector<float> colonField;
    std::array<std::vector<float>, 26> upperFields;

    Bitmap asciiBmp;
    Bitmap bloomBmp;
    std::vector<uint8_t> asciiPx;
    std::vector<uint8_t> bloomPx;
    std::vector<float> br, bg, bb, tmpR, tmpG, tmpB;
    std::vector<uint8_t> dirtyMark;
    std::vector<int> dirtyCells;

    std::vector<float> cellHeat;
    std::vector<int8_t> cellHotGlyph;
    float scrambleAccum = 0.f;
    float prevMouseX = -1000.f, prevMouseY = -1000.f;
    bool prevMouseInside = false;

    DigitSlot slots[9];
    std::vector<AsciiFirework> sparks;
    double nextFwAt = -1e9;
    uint32_t rng = 20270101u;

    float rand01() { rng = rng * 1664525u + 1013904223u; return (float)((rng >> 8) & 0xFFFFFFu) * (1.f / 16777216.f); }

    void release(Gfx& g) {
        g.freeBitmap(asciiBmp);
        g.freeBitmap(bloomBmp);
        cols = rows = cw = ch = bw = bh = 0;
        cachedFont = -1;
        dirtyCells.clear();
        dirtyMark.clear();
        cellHeat.clear();
        cellHotGlyph.clear();
        prevMouseInside = false;
    }

    static FontId toFontId(int fs) {
        if (fs == 0) return F_MONO_M;
        if (fs == 1) return F_MEDIUM;
        return F_LIGHT;
    }

    static void buildGlyphField(Gfx& g, FontId fid, uint32_t cp, int w, int h, float fontScale, std::vector<float>& out) {
        std::vector<uint8_t> a;
        out.assign((size_t)w * h, 0.f);
        if (!g.rasterizeGlyphMask(fid, (float)h * fontScale, cp, w, h, a) || a.size() < (size_t)w * h) return;
        for (int i = 0; i < w * h; ++i) out[i] = (float)a[i] * (1.f / 255.f);
    }

    void ensureReady(Gfx& g, int viewW, int viewH, bool portrait, int fontStyle, bool countdownMode, bool needUpperBanner = false, float openZoneH = 0.f) {
        const float s = clampf(std::min((float)viewW / 1920.f, (float)viewH / 1080.f), 0.42f, 1.50f);
        int ncw = std::max(portrait ? 6 : 5, (int)std::lround((portrait ? 11.0f : 9.5f) * s));
        int nch = std::max(8, (int)std::lround((float)ncw * 1.42f));
        int nc = std::max(44, (int)std::ceil((double)viewW / ncw));
        int nr = std::max(30, (int)std::ceil((double)viewH / nch));
        int nbw = nc * ncw, nbh = nr * nch;

        int wantDigC = countdownMode ? (portrait ? 17 : 18) : (portrait ? 20 : 22);
        int wantDigR = countdownMode ? (portrait ? 18 : 19) : (portrait ? 22 : 23);
        int wantColC = countdownMode ? 4 : 5;

        // Resize guard: ensure single-row AND stacked 2-row clocks + labels always fit cleanly inside openZoneH!
        if (openZoneH > 40.f) {
            const int pairGap = portrait ? 1 : 2;
            const int sepW = (portrait ? 1 : 2) * 2 + wantColC;
            const int rowPairs = countdownMode ? 4 : 3;
            const int singleW = rowPairs * (2 * wantDigC + pairGap) + (rowPairs - 1) * sepW;
            const bool willStack = portrait || (singleW > nc - 6);
            const float needRows = willStack ? (wantDigR * 2.34f + 6.5f) : (wantDigR + 5.5f);
            const float maxRows = openZoneH / std::max(1.f, (float)nch);
            if (needRows > maxRows) {
                float shrink = clampf(maxRows / needRows, 0.48f, 1.f);
                wantDigC = std::max(9, (int)std::floor(wantDigC * shrink));
                wantDigR = std::max(10, (int)std::floor(wantDigR * shrink));
            }
            if (willStack) {
                const int stackCols = 2 * (2 * wantDigC + pairGap) + sepW;
                if (stackCols > nc - 4) {
                    float wShrink = clampf((float)(nc - 4) / (float)stackCols, 0.50f, 1.f);
                    wantDigC = std::max(9, (int)std::floor(wantDigC * wShrink));
                    wantDigR = std::max(10, (int)std::floor(wantDigR * wShrink));
                }
            }
        } else if (nr < 54 && !portrait) {
            float shrink = clampf((float)nr / 54.f, 0.62f, 1.f);
            wantDigC = std::max(10, (int)std::lround(wantDigC * shrink));
            wantDigR = std::max(11, (int)std::lround(wantDigR * shrink));
        }

        const bool sizeChanged = (cols != nc || rows != nr || cw != ncw || ch != nch ||
                                  digCols != wantDigC || digRows != wantDigR || colCols != wantColC ||
                                  cachedCountdown != countdownMode || !asciiBmp.bmp);
        const bool fontChanged = (cachedFont != fontStyle);
        if (!sizeChanged && !fontChanged && (!needUpperBanner || !upperFields[0].empty())) return;

        if (sizeChanged) {
            release(g);
            cols = nc; rows = nr; cw = ncw; ch = nch; bw = nbw; bh = nbh;
            digCols = wantDigC; digRows = wantDigR; colCols = wantColC;
            cachedCountdown = countdownMode;
            hiW = digCols * SS;
            hiH = digRows * SS;

            asciiPx.assign((size_t)bw * bh * 4u, 0);
            bloomPx.assign((size_t)cols * rows * 4u, 0);
            br.assign((size_t)cols * rows, 0.f);
            bg.assign((size_t)cols * rows, 0.f);
            bb.assign((size_t)cols * rows, 0.f);
            tmpR.assign((size_t)cols * rows, 0.f);
            tmpG.assign((size_t)cols * rows, 0.f);
            tmpB.assign((size_t)cols * rows, 0.f);
            dirtyMark.assign((size_t)cols * rows, 0);
            dirtyCells.reserve((size_t)cols * rows / 4u);
            cellHeat.assign((size_t)cols * rows, 0.f);
            cellHotGlyph.assign((size_t)cols * rows, (int8_t)-1);

            float cFontSz = std::max(6.5f, (float)ch * 0.88f);
            for (int i = 0; i < RAMP_N; ++i)
                g.rasterizeGlyphMask(F_MONO_M, cFontSz, (uint32_t)(unsigned char)RAMP_CHARS[i], cw, ch, charMasks[i]);
            for (int i = 0; i < CIPHER_N; ++i)
                g.rasterizeGlyphMask(F_MONO_M, cFontSz, (uint32_t)(unsigned char)CIPHER_CHARS[i], cw, ch, charMasks[RAMP_N + i]);
            for (int i = 0; i < HOVER_N; ++i)
                g.rasterizeGlyphMask(F_MONO_M, cFontSz, HOVER_CP[i], cw, ch, charMasks[RAMP_N + CIPHER_N + i]);
            for (int i = 0; i < CASCADE_N; ++i)
                g.rasterizeGlyphMask(F_MONO_M, cFontSz, (uint32_t)(unsigned char)CASCADE_CHARS[i], cw, ch, charMasks[RAMP_N + CIPHER_N + HOVER_N + i]);

            asciiBmp = g.makeBitmap(asciiPx.data(), bw, bh);
            bloomBmp = g.makeBitmap(bloomPx.data(), cols, rows);
        }

        if (sizeChanged || fontChanged) {
            cachedFont = fontStyle;
            if (fontStyle == 3) {
                // Vector-Stroke SDF typeface baked with uniform aspect fit into hiW x hiH
                numfont::ensureBuilt();
                const float scaleFit = std::min((float)digCols / (float)numfont::BIG_W, (float)digRows / (float)numfont::BIG_H);
                const float ox = ((float)digCols - (float)numfont::BIG_W * scaleFit) * 0.5f;
                const float oy = ((float)digRows - (float)numfont::BIG_H * scaleFit) * 0.5f;
                for (int d = 0; d < 10; ++d) {
                    auto& out = digitFields[d];
                    out.assign((size_t)hiW * hiH, 0.f);
                    for (int py = 0; py < hiH; ++py) {
                        const float fy = (((float)py + 0.5f) / (float)SS - oy) / scaleFit;
                        for (int px = 0; px < hiW; ++px) {
                            const float fx = (((float)px + 0.5f) / (float)SS - ox) / scaleFit;
                            out[(size_t)py * hiW + px] = numfont::covAt(d, fx, fy);
                        }
                    }
                }
                // Matching twin round SDF colon dots
                const int cHiW = colCols * SS;
                colonField.assign((size_t)cHiW * hiH, 0.f);
                const float ccx = (float)colCols * 0.5f;
                const float rad = std::min((float)colCols * 0.36f, 1.85f * scaleFit);
                const float cys[2] = { oy + 6.8f * scaleFit, oy + 16.2f * scaleFit };
                for (int py = 0; py < hiH; ++py) {
                    const float cy0 = ((float)py + 0.5f) / (float)SS;
                    for (int px = 0; px < cHiW; ++px) {
                        const float cx0 = ((float)px + 0.5f) / (float)SS;
                        float bestC = 0.f;
                        for (float ccy : cys) {
                            float r = std::hypot(cx0 - ccx, cy0 - ccy);
                            bestC = std::max(bestC, clampf(0.5f - (r - rad), 0.f, 1.f));
                        }
                        colonField[(size_t)py * cHiW + px] = bestC;
                    }
                }
            } else {
                FontId fid = toFontId(fontStyle);
                float fScale = (fontStyle == 0) ? 1.00f : 1.06f;
                for (int d = 0; d < 10; ++d)
                    buildGlyphField(g, fid, (uint32_t)('0' + d), hiW, hiH, fScale, digitFields[d]);
                buildGlyphField(g, fid, (uint32_t)':', colCols * SS, hiH, fScale * 0.84f, colonField);
            }
        }
        if (needUpperBanner && upperFields[0].empty()) {
            for (int c = 0; c < 26; ++c)
                buildGlyphField(g, F_MONO_M, (uint32_t)('A' + c), 8 * SS, 9 * SS, 0.95f, upperFields[c]);
        }
    }

    inline void markDirty(int gx, int gy) {
        if (gx < 0 || gx >= cols || gy < 0 || gy >= rows) return;
        const int idx = gy * cols + gx;
        if (!dirtyMark[idx]) { dirtyMark[idx] = 1; dirtyCells.push_back(idx); }
    }

    void beginFrame() {
        for (int idx : dirtyCells) {
            int gx = idx % cols, gy = idx / cols;
            dirtyMark[idx] = 0;
            br[idx] = bg[idx] = bb[idx] = 0.f;
            for (int py = 0; py < ch; ++py)
                std::memset(&asciiPx[((size_t)(gy * ch + py) * bw + gx * cw) * 4u], 0, (size_t)cw * 4u);
        }
        dirtyCells.clear();
    }

    static inline float distToSegment(float px, float py, float ax, float ay, float bx, float by) {
        float vx = bx - ax, vy = by - ay;
        float len2 = vx * vx + vy * vy;
        if (len2 < 1e-4f) return std::hypot(px - ax, py - ay);
        float t = clampf(((px - ax) * vx + (py - ay) * vy) / len2, 0.f, 1.f);
        return std::hypot(px - (ax + vx * t), py - (ay + vy * t));
    }

    void stepHoverField(float dt, const std::vector<App::MouseSample>& trail, float mx, float my, bool inside, bool hoverEnabled, float uiScale) {
        if (cols <= 0 || rows <= 0 || cellHeat.empty()) return;

        const float cool = 2.10f * dt;
        const int total = cols * rows;
        bool anyHot = false;
        for (int i = 0; i < total; ++i) {
            if (cellHeat[i] > 0.f) {
                cellHeat[i] -= cool;
                if (cellHeat[i] <= 0.001f) { cellHeat[i] = 0.f; cellHotGlyph[i] = -1; }
                else anyHot = true;
            }
        }

        const float R = 185.f * uiScale;
        auto injectSegment = [&](float ax, float ay, float bx, float by) {
            float minX = std::min(ax, bx) - R, maxX = std::max(ax, bx) + R;
            float minY = std::min(ay, by) - R, maxY = std::max(ay, by) + R;
            int gx0 = std::max(0, (int)std::floor(minX / cw));
            int gx1 = std::min(cols - 1, (int)std::ceil(maxX / cw));
            int gy0 = std::max(0, (int)std::floor(minY / ch));
            int gy1 = std::min(rows - 1, (int)std::ceil(maxY / ch));
            const float invR = 1.f / std::max(1.f, R);
            for (int gy = gy0; gy <= gy1; ++gy) {
                float cy = (gy + 0.5f) * ch;
                int rb = gy * cols;
                for (int gx = gx0; gx <= gx1; ++gx) {
                    float cx = (gx + 0.5f) * cw;
                    float d = distToSegment(cx, cy, ax, ay, bx, by);
                    if (d < R) {
                        float h = 1.f - d * invR;
                        int idx = rb + gx;
                        if (h > cellHeat[idx]) {
                            if (cellHotGlyph[idx] < 0)
                                cellHotGlyph[idx] = (int8_t)((int)(rand01() * HOVER_N) % HOVER_N);
                            cellHeat[idx] = h;
                            anyHot = true;
                        }
                    }
                }
            }
        };

        if (hoverEnabled && inside) {
            if (!trail.empty()) {
                float lx = prevMouseInside ? prevMouseX : trail[0].x;
                float ly = prevMouseInside ? prevMouseY : trail[0].y;
                for (const auto& pt : trail) { injectSegment(lx, ly, pt.x, pt.y); lx = pt.x; ly = pt.y; }
                injectSegment(lx, ly, mx, my);
            } else {
                float lx = prevMouseInside ? prevMouseX : mx;
                float ly = prevMouseInside ? prevMouseY : my;
                injectSegment(lx, ly, mx, my);
            }
            prevMouseX = mx; prevMouseY = my; prevMouseInside = true;
        } else {
            prevMouseInside = false;
        }

        if (anyHot) {
            scrambleAccum += dt;
            if (scrambleAccum >= 0.050f) {
                scrambleAccum = std::fmod(scrambleAccum, 0.050f);
                for (int i = 0; i < total; ++i)
                    if (cellHeat[i] > 0.02f)
                        cellHotGlyph[i] = (int8_t)((int)(rand01() * HOVER_N) % HOVER_N);
            }
        } else {
            scrambleAccum = 0.f;
        }
    }

    void stampAsciiGlyphSubpixel(int gx, int gy, int atlasIdx, const Color& col, float alpha,
                                 float dxPx, float bloomBoost = 1.f, bool additive = false) {
        if (gx < 0 || gx >= cols || gy < 0 || gy >= rows || alpha <= 0.015f) return;
        const int idx = gy * cols + gx;
        markDirty(gx, gy);
        if (dxPx < -0.01f) markDirty(gx - 1, gy);
        if (dxPx >  0.01f) markDirty(gx + 1, gy);

        const float a = clampf(alpha, 0.f, 1.f);
        if (bloomBoost > 0.f) {
            const float em = a * bloomBoost;
            if (col.r * em > br[idx]) br[idx] = col.r * em;
            if (col.g * em > bg[idx]) bg[idx] = col.g * em;
            if (col.b * em > bb[idx]) bb[idx] = col.b * em;
        }

        const auto& m = charMasks[clampi(atlasIdx, 0, ATLAS_N - 1)];
        if (m.empty()) return;

        const int iShift = (int)std::floor(dxPx);
        const float frac = dxPx - (float)iShift;
        const float w0 = 1.f - frac, w1 = frac;
        const int baseX = gx * cw + iShift;
        const int span = (frac > 0.005f) ? (cw + 1) : cw;

        for (int py = 0; py < ch; ++py) {
            uint8_t* rowDst = &asciiPx[(size_t)(gy * ch + py) * bw * 4u];
            const uint8_t* src = &m[(size_t)py * cw];
            for (int px = 0; px < span; ++px) {
                int ox = baseX + px;
                if (ox < 0 || ox >= bw) continue;
                float s0 = (px < cw) ? (float)src[px] : 0.f;
                float s1 = (px > 0)  ? (float)src[px - 1] : 0.f;
                float ma = (s0 * w0 + s1 * w1) * (1.f / 255.f) * a;
                if (ma <= 0.005f) continue;

                uint8_t* p = &rowDst[(size_t)ox * 4u];
                float db = (float)p[0] * (1.f / 255.f);
                float dg = (float)p[1] * (1.f / 255.f);
                float dr = (float)p[2] * (1.f / 255.f);
                float da = (float)p[3] * (1.f / 255.f);
                if (additive) {
                    p[0] = toU8(clampf(db + col.b * ma, 0.f, 1.f));
                    p[1] = toU8(clampf(dg + col.g * ma, 0.f, 1.f));
                    p[2] = toU8(clampf(dr + col.r * ma, 0.f, 1.f));
                    p[3] = toU8(clampf(da + ma * (1.f - da), 0.f, 1.f));
                } else {
                    float outA = ma + da * (1.f - ma);
                    if (outA > 0.001f) {
                        p[0] = toU8(col.b * ma + db * (1.f - ma));
                        p[1] = toU8(col.g * ma + dg * (1.f - ma));
                        p[2] = toU8(col.r * ma + dr * (1.f - ma));
                        p[3] = toU8(outA);
                    }
                }
            }
        }
    }

    void stampAsciiGlyph(int gx, int gy, int atlasIdx, const Color& col, float alpha, float bloomBoost = 1.f) {
        stampAsciiGlyphSubpixel(gx, gy, atlasIdx, col, alpha, 0.f, bloomBoost, false);
    }

    float sampleDigitCell(int dig, float cellX, float cellY, float blurRad = 0.f) const {
        if (dig < 0 || dig > 9) return 0.f;
        const auto& fld = digitFields[dig];
        if (fld.empty()) return 0.f;

        auto samplePt = [&](float fx, float fy) -> float {
            if (fx < 0.f || fy < 0.f || fx >= (float)(hiW - 1) || fy >= (float)(hiH - 1)) return 0.f;
            int x0 = (int)fx, y0 = (int)fy;
            float tx = fx - x0, ty = fy - y0;
            float a = fld[y0 * hiW + x0], b = fld[y0 * hiW + x0 + 1];
            float c = fld[(y0 + 1) * hiW + x0], d = fld[(y0 + 1) * hiW + x0 + 1];
            return (a * (1.f - tx) + b * tx) * (1.f - ty) + (c * (1.f - tx) + d * tx) * ty;
        };

        float cx = (cellX + 0.5f) * SS;
        float cy = (cellY + 0.5f) * SS;
        float sum = 0.f;
        if (blurRad <= 0.05f) {
            sum += samplePt(cx - 1.0f, cy - 1.0f);
            sum += samplePt(cx + 1.0f, cy - 1.0f);
            sum += samplePt(cx - 1.0f, cy + 1.0f);
            sum += samplePt(cx + 1.0f, cy + 1.0f);
            return sum * 0.25f;
        }
        float r = blurRad * SS;
        sum += samplePt(cx, cy) * 0.24f;
        sum += (samplePt(cx - r, cy) + samplePt(cx + r, cy) + samplePt(cx, cy - r) + samplePt(cx, cy + r)) * 0.12f;
        sum += (samplePt(cx - r*0.7f, cy - r*0.7f) + samplePt(cx + r*0.7f, cy - r*0.7f) +
                samplePt(cx - r*0.7f, cy + r*0.7f) + samplePt(cx + r*0.7f, cy + r*0.7f)) * 0.07f;
        return sum;
    }

    void emitCoverageCell(int gx, int gy, int dy, float cov, float glint, double now,
                          const MoodPalette& P, float emb, float boost = 1.f, int forcedAtlas = -1) {
        if (cov < 0.07f || gx < 0 || gx >= cols || gy < 0 || gy >= rows) return;
        float vLight = 1.06f - 0.16f * ((float)dy / (float)std::max(1, digRows - 1));
        float shaped = clampf(std::pow(cov, 0.80f) * vLight, 0.f, 1.f);

        int glyphIdx = forcedAtlas;
        if (glyphIdx < 0) {
            int ri = clampi((int)std::floor(shaped * (float)(RAMP_N - 0.01f)), 0, RAMP_N - 1);
            if (ri >= 2 && ri <= 7) {
                uint32_t h = hashU((unsigned)gx, (unsigned)gy, (unsigned)std::floor(now * 2.2));
                if ((h & 63u) == 0u) ri = clampi(ri + ((h & 64u) ? 1 : -1), 1, RAMP_N - 1);
            }
            glyphIdx = ri;
        }

        Color col = (shaped < 0.50f)
            ? lerp(P.edgeGlyph, P.midGlyph, shaped * 2.f)
            : lerp(P.midGlyph, P.coreGlyph, (shaped - 0.50f) * 2.f);
        if (glint > 0.01f) col = lerp(col, P.glintAccent, clampf(glint, 0.f, 0.85f));

        const int idx = gy * cols + gx;
        const float heat = (!cellHeat.empty()) ? cellHeat[idx] : 0.f;
        if (heat > 0.015f) {
            int hotIdx = glyphIdx;
            int8_t hg = cellHotGlyph[idx];
            if (heat > 0.14f && hg >= 0) {
                int poolIdx = (cov < 0.24f) ? (hg % 5) : (int)hg;
                hotIdx = RAMP_N + CIPHER_N + poolIdx;
            }
            const float cellScale = std::max(0.75f, (float)cw / 10.f);
            const float splitPx = 2.80f * heat * cellScale;
            const float shapeGain = clampf(0.45f + shaped * 0.55f, 0.f, 1.f);
            const float ghostA = clampf(0.62f * heat * shapeGain, 0.f, 0.72f) * boost;

            stampAsciiGlyphSubpixel(gx, gy, hotIdx, emberize(rgb(0xE63946), emb), ghostA, -splitPx, 0.42f * heat * boost, true);
            stampAsciiGlyphSubpixel(gx, gy, hotIdx, emberize(rgb(0x00B2EE), emb), ghostA, +splitPx, 0.42f * heat * boost, true);

            Color hotCol = lerp(col, emberize(rgb(0xF8FBFF), emb), clampf(heat * 0.88f, 0.f, 0.88f));
            float hotAlpha = clampf(0.34f + shaped * 0.66f + 0.45f * heat, 0.f, 1.f) * boost;
            float hotBloom = (0.38f + shaped * 0.85f + heat * 0.78f) * boost;
            stampAsciiGlyphSubpixel(gx, gy, hotIdx, hotCol, hotAlpha, 0.f, hotBloom, false);
            return;
        }

        float alpha = clampf(0.32f + shaped * 0.68f, 0.f, 1.f) * boost;
        float bBoost = (0.35f + shaped * 0.85f + glint * 0.40f) * boost;
        stampAsciiGlyph(gx, gy, glyphIdx, col, alpha, bBoost);
    }

    // Steps digit slots with right-to-left carry ripple when Cascade Roll is active
    void stepClockSlots(int count, const int* newDigs, float dtF, bool snapReset, int animMode) {
        const float dur = (animMode == 4) ? CASCADE_DUR
                        : ((animMode == 0) ? 0.36f : ((animMode == 1) ? 0.44f : 0.42f));
        const int n = clampi(count, 0, 9);
        int carryRank = 0;
        for (int i = n - 1; i >= 0; --i) {
            auto& sl = slots[i];
            const int d = clampi(newDigs[i], 0, 9);
            if (sl.cur < 0 || snapReset) {
                sl.cur = sl.prev = d;
                sl.animT = 1.f;
            } else if (sl.cur != d) {
                sl.prev = sl.cur;
                sl.cur = d;
                sl.animT = (animMode == 4) ? -((float)carryRank * CASCADE_SLOT_STAG) / CASCADE_DUR : 0.f;
                sl.flipSeq++;
                ++carryRank;
            } else if (sl.animT < 1.f) {
                sl.animT = std::min(1.f, sl.animT + dtF / dur);
            }
        }
    }

    // Maps a digit cell coordinate (cx, cy) into Vector SDF coordinates when cachedFont == 3
    inline void mapToNumFont(float cx, float cy, float& outX, float& outY) const {
        const float scaleFit = std::min((float)digCols / (float)numfont::BIG_W, (float)digRows / (float)numfont::BIG_H);
        const float ox = ((float)digCols - (float)numfont::BIG_W * scaleFit) * 0.5f;
        const float oy = ((float)digRows - (float)numfont::BIG_H * scaleFit) * 0.5f;
        outX = (cx - ox) / scaleFit;
        outY = (cy - oy) / scaleFit;
    }

    inline float sampleDigitBlurV(int dig, float cellX, float cellY, float blurCells) const {
        if (blurCells < 0.2f) return sampleDigitCell(dig, cellX, cellY);
        const int K = 5;
        float acc = 0.f;
        for (int i = 0; i < K; ++i)
            acc += sampleDigitCell(dig, cellX, cellY + blurCells * ((float)i / (float)(K - 1) - 0.5f));
        return acc * (1.f / (float)K);
    }

    // Embossed Cascade / Vector SDF cell writer with hover chromatic wake compatibility
    void emitCascadeCell(int gx, int gy, float cov, float light, const MoodPalette& P, double now,
                         float emb, float boost, float fade, float hot, float streak, int forcedGlyph) {
        if (cov < 0.09f || fade <= 0.01f || gx < 0 || gx >= cols || gy < 0 || gy >= rows) return;
        const float sh = cascadeSheenAt(gx, gy, now);
        float v = cov * clampf(0.20f + 0.92f * light, 0.f, 1.f);
        v = clampf(v + sh * 0.22f * cov, 0.f, 1.f);

        int glyphIdx = forcedGlyph;
        if (glyphIdx < 0) {
            if (streak > 0.45f && v < 0.75f)
                glyphIdx = v > 0.45f ? IDX_PIPE : (v > 0.25f ? IDX_COLON : IDX_DOT);
            else
                glyphIdx = CASCADE_RAMP[clampi((int)std::floor(clampf(v, 0.f, 1.f) * ((float)CASCADE_RAMP_N - 0.001f)), 0, CASCADE_RAMP_N - 1)];
        }

        Color ink = (v < 0.55f)
            ? lerp(P.edgeGlyph, P.midGlyph, v / 0.55f)
            : lerp(P.midGlyph, P.coreGlyph, (v - 0.55f) / 0.45f);
        if (hot > 0.01f) ink = lerp(ink, lerp(P.waveFlashA, P.waveFlashB, 0.12f + 0.48f * hot), clampf(hot * 0.92f, 0.f, 1.f));
        else if (sh > 0.3f) ink = lerp(ink, P.waveFlashB, (sh - 0.3f) * 0.25f);

        const uint32_t key = hashU((unsigned)gx, (unsigned)gy, 71u);
        const int tick = (int)std::floor(now * 3.2 + (double)(key % 97u) * 0.11);
        if (v > 0.6f && hashF((unsigned)gx, (unsigned)gy, (unsigned)tick) < 0.012f)
            ink = emberize(rgb(CASCADE_GLINTS[key % 7u]), emb);

        const int idx = gy * cols + gx;
        const float heat = (!cellHeat.empty()) ? cellHeat[idx] : 0.f;
        if (heat > 0.015f) {
            int hotIdx = glyphIdx;
            int8_t hg = cellHotGlyph[idx];
            if (heat > 0.14f && hg >= 0) {
                int poolIdx = (cov < 0.24f) ? (hg % 5) : (int)hg;
                hotIdx = RAMP_N + CIPHER_N + poolIdx;
            }
            const float cellScale = std::max(0.75f, (float)cw / 10.f);
            const float splitPx = 2.80f * heat * cellScale;
            const float shapeGain = clampf(0.45f + v * 0.55f, 0.f, 1.f);
            const float ghostA = clampf(0.62f * heat * shapeGain, 0.f, 0.72f) * fade * boost;

            stampAsciiGlyphSubpixel(gx, gy, hotIdx, emberize(rgb(0xE63946), emb), ghostA, -splitPx, 0.42f * heat * boost, true);
            stampAsciiGlyphSubpixel(gx, gy, hotIdx, emberize(rgb(0x00B2EE), emb), ghostA, +splitPx, 0.42f * heat * boost, true);

            Color hotCol = lerp(ink, emberize(rgb(0xF8FBFF), emb), clampf(heat * 0.88f, 0.f, 0.88f));
            float hotAlpha = clampf((0.34f + 0.80f * v + 0.40f * heat) * fade * boost, 0.f, 1.f);
            float hotBloom = (0.38f + 0.90f * v + 0.85f * hot + heat * 0.78f) * fade * boost;
            stampAsciiGlyphSubpixel(gx, gy, hotIdx, hotCol, hotAlpha, 0.f, hotBloom, false);
            return;
        }

        const float a = clampf((0.34f + 0.80f * v) * fade * boost, 0.f, 1.f);
        const float bloomE = (0.26f + 0.95f * v + 0.90f * hot) * fade * boost;
        stampAsciiGlyph(gx, gy, glyphIdx, ink, a, bloomE);
    }

    void plotSteadyVectorDigit(int dig, int x0, int y0, double now, const MoodPalette& P, float emb, float boost) {
        numfont::ensureBuilt();
        for (int dy = 0; dy < digRows; ++dy) {
            for (int dx = 0; dx < digCols; ++dx) {
                float nx = 0.f, ny = 0.f;
                mapToNumFont((float)dx + 0.5f, (float)dy + 0.5f, nx, ny);
                const numfont::Shade s = numfont::shadeAt(dig, nx, ny);
                emitCascadeCell(x0 + dx, y0 + dy, s.cov, s.light, P, now, emb, boost, 1.f, 0.f, 0.f, -1);
            }
        }
    }

    void plotAnimatedDigit(const DigitSlot& slot, int x0, int y0, double now,
                           int animMode, const MoodPalette& P, float emb, float boost = 1.f) {
        const int cur = clampi(slot.cur, 0, 9);
        const int prev = clampi(slot.prev >= 0 ? slot.prev : slot.cur, 0, 9);
        const bool isVectorFont = (cachedFont == 3);

        // Cascade Roll waiting its turn in the right-to-left carry ripple (animT <= 0)
        if (animMode == 4 && prev != cur && slot.animT <= 0.f) {
            if (isVectorFont) { plotSteadyVectorDigit(prev, x0, y0, now, P, emb, boost); return; }
            for (int dy = 0; dy < digRows; ++dy)
                for (int dx = 0; dx < digCols; ++dx)
                    emitCoverageCell(x0 + dx, y0 + dy, dy, sampleDigitCell(prev, (float)dx, (float)dy), 0.f, now, P, emb, boost);
            return;
        }

        const float t = clampf(slot.animT, 0.f, 1.f);
        const bool animating = (t < 0.999f) && (prev != cur);

        if (!animating) {
            if (isVectorFont) { plotSteadyVectorDigit(cur, x0, y0, now, P, emb, boost); return; }
            for (int dy = 0; dy < digRows; ++dy)
                for (int dx = 0; dx < digCols; ++dx)
                    emitCoverageCell(x0 + dx, y0 + dy, dy, sampleDigitCell(cur, (float)dx, (float)dy), 0.f, now, P, emb, boost);
            return;
        }

        if (animMode == 4) {
            // Cascade Roll: staggered column drop, velocity motion blur streaks, burning leading edge,
            // flickering numerals in the seam, and glowing =/- scan line riding the gap.
            const float rollGap = (float)digRows * (5.f / 23.f);
            const float rollTravel = (float)digRows + rollGap;
            const float leadBand = std::max(2.5f, (float)digRows * (4.5f / 23.f));
            const float edgeBand = std::max(2.0f, (float)digRows * (3.5f / 23.f));
            const float scaleFit = std::min((float)digCols / (float)numfont::BIG_W, (float)digRows / (float)numfont::BIG_H);
            const float maxBlur = 3.4f * ((float)digRows / 23.f);
            const uint32_t tick = (uint32_t)std::floor(now * 24.0) + slot.flipSeq * 13u;
            if (isVectorFont) numfont::ensureBuilt();

            for (int dx = 0; dx < digCols; ++dx) {
                const float delay = CASCADE_STAG * (float)dx / (float)std::max(1, digCols - 1);
                const float u = clampf((t - delay) / (1.f - CASCADE_STAG), 0.f, 1.f);
                const float p = cascadeRollEase(u);
                const float scroll = p * rollTravel;
                const float env = std::sin(u * PI_F);
                const float blur = clampf(cascadeRollSlope(u) * rollTravel * 0.05f, 0.f, maxBlur) * smooth01(u / 0.08f);
                const float streak = (maxBlur > 0.01f) ? (blur / maxBlur) : 0.f;
                const float land = std::sin(clampf((p - 0.55f) / 0.45f, 0.f, 1.f) * PI_F) * 0.45f;

                for (int dy = 0; dy < digRows; ++dy) {
                    const float yc = (float)dy + 0.5f;
                    const float yO = yc - scroll;
                    const float yN = yc - scroll + rollTravel;

                    float cO = 0.f, cN = 0.f, light = 0.85f;
                    if (isVectorFont) {
                        float fx = 0.f, fyO = 0.f, fyN = 0.f;
                        mapToNumFont((float)dx + 0.5f, yO, fx, fyO);
                        mapToNumFont((float)dx + 0.5f, yN, fx, fyN);
                        const float blurNf = blur / std::max(0.25f, scaleFit);
                        cO = numfont::blurCov(prev, fx, fyO, blurNf);
                        cN = numfont::blurCov(cur,  fx, fyN, blurNf);
                        if (cO < 0.09f && cN < 0.09f) continue;
                        const bool isNew = cN >= cO;
                        numfont::Shade sh0 = numfont::shadeAt(isNew ? cur : prev, fx, isNew ? fyN : fyO);
                        light = sh0.light;
                    } else {
                        cO = sampleDigitBlurV(prev, (float)dx, yO - 0.5f, blur);
                        cN = sampleDigitBlurV(cur,  (float)dx, yN - 0.5f, blur);
                        if (cO < 0.09f && cN < 0.09f) continue;
                        // Subtle top-left directional relief light for typographic fonts too
                        const bool isNew = cN >= cO;
                        const float sampleY = (isNew ? yN : yO) - 0.5f;
                        const float gX = sampleDigitCell(isNew ? cur : prev, (float)dx + 0.7f, sampleY)
                                       - sampleDigitCell(isNew ? cur : prev, (float)dx - 0.7f, sampleY);
                        const float gY = sampleDigitCell(isNew ? cur : prev, (float)dx, sampleY + 0.7f)
                                       - sampleDigitCell(isNew ? cur : prev, (float)dx, sampleY - 0.7f);
                        light = clampf(0.76f + 0.24f * (gX * 0.6f + gY * 0.8f) - 0.14f * ((float)dy / (float)std::max(1, digRows - 1)), 0.28f, 1.f);
                    }

                    const bool isNew = cN >= cO;
                    const float cov = isNew ? cN : cO;
                    const float edge = 0.3f + 0.7f * smooth01(std::min(yc, (float)digRows - yc) / edgeBand);
                    float fade = mixf(1.f, edge, env);
                    float hot = 0.f;
                    if (isNew) {
                        const float lead = clampf(1.f - ((float)digRows - yN) / leadBand, 0.f, 1.f);
                        hot = clampf(std::max(lead * env * 1.1f, land), 0.f, 1.f);
                    } else {
                        fade *= 1.f - 0.55f * p;
                    }

                    int glyph = -1;
                    const int gx = x0 + dx, gy = y0 + dy;
                    if (env > 0.2f && cov < 0.9f) {
                        const uint32_t h = hashU((unsigned)gx, (unsigned)gy, tick);
                        if ((h & 1023u) < (uint32_t)(130.f * env)) {
                            glyph = IDX_D0 + (int)((h >> 10) % 10u);
                            hot = std::max(hot, 0.75f);
                        }
                    }
                    emitCascadeCell(gx, gy, cov, light, P, now, emb, boost, fade, hot, streak, glyph);
                }

                // Glowing gold/pearl scan line riding the gap between outgoing and incoming numerals
                if (env > 0.05f) {
                    const int row = (int)std::floor(scroll - rollGap * 0.5f);
                    for (int k = -1; k <= 1; ++k) {
                        const int r = row + k;
                        if (r >= 0 && r < digRows) {
                            emitCascadeCell(x0 + dx, y0 + r, 1.f, 1.f, P, now, emb, boost,
                                            (k == 0 ? 0.85f : 0.34f) * env, 1.f, 0.f, k == 0 ? IDX_EQ : IDX_DASH);
                        }
                    }
                }
            }
            return;
        }

        if (animMode == 0) {
            const float e = easeInOutQuart(t);
            const float travel = (float)digRows * 0.72f;
            const float oldShiftY = -e * travel;
            const float newShiftY = (1.f - e) * travel;
            const float oldFade = clampf(1.f - e * 1.12f, 0.f, 1.f);
            const float newFade = clampf(e * 1.12f, 0.f, 1.f);
            for (int dy = 0; dy < digRows; ++dy) {
                float edgeMask = 1.f;
                if (dy == 0 || dy == digRows - 1) edgeMask = 0.42f;
                else if (dy == 1 || dy == digRows - 2) edgeMask = 0.78f;
                for (int dx = 0; dx < digCols; ++dx) {
                    float cOld = sampleDigitCell(prev, (float)dx, (float)dy - oldShiftY) * oldFade * edgeMask;
                    float cNew = sampleDigitCell(cur,  (float)dx, (float)dy - newShiftY) * newFade * edgeMask;
                    float cov = clampf(std::max(cOld, cNew) + std::min(cOld, cNew) * 0.25f, 0.f, 1.f);
                    float motionGlint = std::sin(e * PI_F) * (cNew > cOld ? 0.35f : 0.12f);
                    emitCoverageCell(x0 + dx, y0 + dy, dy, cov, motionGlint, now, P, emb, boost);
                }
            }
        } else if (animMode == 1) {
            const float e = easeInOutCubic(t);
            const float env = std::sin(t * PI_F);
            const float amp = env * 2.20f;
            for (int dy = 0; dy < digRows; ++dy) {
                float waveX = std::sin((float)dy * 0.48f - t * 10.5f) * amp;
                float waveY = std::cos((float)dy * 0.32f + t * 7.0f) * (env * 0.70f);
                for (int dx = 0; dx < digCols; ++dx) {
                    float cOld = sampleDigitCell(prev, (float)dx - waveX, (float)dy - waveY, env * 0.45f) * (1.f - e);
                    float cNew = sampleDigitCell(cur,  (float)dx + waveX * 0.75f, (float)dy + waveY * 0.6f, env * 0.35f) * e;
                    float cov = clampf(cOld + cNew, 0.f, 1.f);
                    float glint = env * 0.48f * clampf(cov * 1.4f, 0.f, 1.f);
                    emitCoverageCell(x0 + dx, y0 + dy, dy, cov, glint, now, P, emb, boost);
                }
            }
        } else if (animMode == 2) {
            const float e = easeInOutCubic(t);
            const float env = std::sin(t * PI_F);
            const float blurR = env * 1.38f;
            for (int dy = 0; dy < digRows; ++dy) {
                for (int dx = 0; dx < digCols; ++dx) {
                    float cOld = sampleDigitCell(prev, (float)dx, (float)dy, blurR) * (1.f - e);
                    float cNew = sampleDigitCell(cur,  (float)dx, (float)dy, blurR) * e;
                    float cov = clampf((cOld + cNew) * (1.f + env * 0.22f), 0.f, 1.f);
                    emitCoverageCell(x0 + dx, y0 + dy, dy, cov, env * 0.32f, now, P, emb, boost);
                }
            }
        } else {
            const float sweep = easeOutQuint(t) * ((float)digRows + 5.0f) - 1.5f;
            const int calmTick = (int)std::floor(now * 14.0);
            for (int dy = 0; dy < digRows; ++dy) {
                for (int dx = 0; dx < digCols; ++dx) {
                    float dist = (float)dy - (sweep - (float)dx * 0.14f);
                    float cOld = sampleDigitCell(prev, (float)dx, (float)dy);
                    float cNew = sampleDigitCell(cur,  (float)dx, (float)dy);
                    if (dist < -1.8f) {
                        float settle = clampf(1.f - (-dist - 1.8f) / 4.f, 0.f, 1.f);
                        emitCoverageCell(x0 + dx, y0 + dy, dy, cNew, settle * 0.35f, now, P, emb, boost);
                    } else if (dist <= 1.8f) {
                        float band = 1.f - std::fabs(dist) / 1.9f;
                        float cov = std::max(cOld, cNew);
                        if (cov > 0.14f) {
                            bool changed = std::fabs(cNew - cOld) > 0.22f;
                            int forced = -1;
                            if (changed) {
                                uint32_t h = hashU((unsigned)(dx + x0), (unsigned)(dy + y0), (unsigned)(calmTick + slot.flipSeq * 13u));
                                forced = RAMP_N + (int)(h % (unsigned)CIPHER_N);
                            }
                            emitCoverageCell(x0 + dx, y0 + dy, dy, cov, band * (changed ? 0.65f : 0.25f), now, P, emb, boost, forced);
                        }
                    } else {
                        emitCoverageCell(x0 + dx, y0 + dy, dy, cOld * 0.92f, 0.f, now, P, emb, boost);
                    }
                }
            }
        }
    }

    void plotAsciiColon(int x0, int y0, float pulse, const MoodPalette& P) {
        if (colonField.empty()) return;
        int cHiW = colCols * SS;
        for (int dy = 0; dy < digRows; ++dy) {
            for (int dx = 0; dx < colCols; ++dx) {
                float sum = 0.f;
                for (int sy = 0; sy < SS; ++sy)
                    for (int sx = 0; sx < SS; ++sx)
                        sum += colonField[(dy * SS + sy) * cHiW + (dx * SS + sx)];
                float cov = (sum / (float)(SS * SS)) * (0.45f + 0.55f * pulse);
                if (cov >= 0.08f) {
                    int ri = clampi((int)std::floor(cov * (RAMP_N - 0.01f)), 0, RAMP_N - 1);
                    Color col = lerp(P.edgeGlyph, P.colonColor, clampf(cov * 1.25f, 0.f, 1.f));
                    stampAsciiGlyph(x0 + dx, y0 + dy, ri, col, clampf(0.35f + cov * 0.65f, 0.f, 1.f), 0.75f * pulse);
                }
            }
        }
    }

    void plotAsciiBanner(const char* text, int centerCol, int y0, double now, const MoodPalette& P) {
        int len = (int)std::strlen(text);
        int step = 8, totalW = len * step, sx = centerCol - totalW / 2, lw = 8 * SS;
        for (int ci = 0; ci < len; ++ci) {
            char ch0 = text[ci];
            if (ch0 < 'A' || ch0 > 'Z') continue;
            const auto& fld = upperFields[ch0 - 'A'];
            if (fld.empty()) continue;
            float wave = 0.80f + 0.20f * std::sin(util::phase(now, 3.4, -(double)ci * 0.42));
            for (int dy = 0; dy < 9; ++dy) {
                for (int dx = 0; dx < 8; ++dx) {
                    float sum = 0.f;
                    for (int sy = 0; sy < SS; ++sy)
                        for (int sx0 = 0; sx0 < SS; ++sx0)
                            sum += fld[(dy * SS + sy) * lw + (dx * SS + sx0)];
                    float cov = sum / (float)(SS * SS);
                    if (cov >= 0.12f) {
                        int ri = clampi((int)std::floor(cov * (RAMP_N - 0.01f)), 0, RAMP_N - 1);
                        Color c = lerp(P.secondaryAccent, P.coreGlyph, cov * 0.75f);
                        stampAsciiGlyph(sx + ci * step + dx, y0 + dy, ri, c, cov * wave, 0.90f * wave);
                    }
                }
            }
        }
    }

    void stepAndPlotFireworks(float dt, double now, bool snapReset, const MoodPalette& P, float emb) {
        if (snapReset) {
            sparks.clear();
            struct Seed { float fx, fy; Color col; };
            Seed seeds[3] = {{0.20f, 0.24f, P.primaryAccent}, {0.80f, 0.22f, P.secondaryAccent}, {0.50f, 0.16f, emberize(rgb(0xFF6B9D), emb)}};
            for (int bi = 0; bi < 3; ++bi) {
                float bx = cols * seeds[bi].fx, by = rows * seeds[bi].fy;
                for (int k = 0; k < 26; ++k) {
                    float ang = (k / 26.f) * 2.f * PI_F + bi * 0.3f;
                    float spd = 5.f + 8.f * hashF((unsigned)bi, (unsigned)k, 99u);
                    sparks.push_back({bx + std::cos(ang)*spd*1.1f, by + std::sin(ang)*spd*0.85f,
                                      std::cos(ang)*spd, std::sin(ang)*spd*0.75f, 0.72f, 1.25f, seeds[bi].col});
                }
            }
            nextFwAt = now + 0.55;
        }
        if (now >= nextFwAt) {
            nextFwAt = now + 0.48 + 0.50 * rand01();
            float bx = cols * (0.14f + 0.72f * rand01()), by = rows * (0.14f + 0.25f * rand01());
            int st = (int)(rand01() * 3.f);
            Color col = (st == 0) ? P.primaryAccent : ((st == 1) ? P.secondaryAccent : emberize(rgb(0xFF6B9D), emb));
            for (int k = 0; k < 28; ++k) {
                float ang = (k / 28.f) * 2.f * PI_F + rand01() * 0.15f;
                float spd = 7.f + 12.f * rand01(), ml = 0.85f + 0.55f * rand01();
                sparks.push_back({bx, by, std::cos(ang)*spd, std::sin(ang)*spd*0.75f, ml, ml, col});
            }
        }
        for (size_t i = 0; i < sparks.size(); ) {
            auto& sp = sparks[i];
            if (!snapReset) {
                sp.x += sp.vx * dt; sp.y += sp.vy * dt;
                sp.vx *= std::exp(-dt * 1.35f); sp.vy = sp.vy * std::exp(-dt * 1.35f) + 4.8f * dt;
                sp.life -= dt;
            }
            if (sp.life <= 0.f) { sparks[i] = sparks.back(); sparks.pop_back(); continue; }
            float f = clampf(sp.life / sp.maxLife, 0.f, 1.f);
            int gl = (f > 0.65f) ? 5 : ((f > 0.35f) ? 4 : ((f > 0.18f) ? 1 : 0));
            stampAsciiGlyph((int)std::lround(sp.x), (int)std::lround(sp.y), gl, lerp(sp.col, emberize(rgb(0xFFFFFF), emb), f * 0.5f), f, 1.1f * f);
            ++i;
        }
    }

    void composite(Gfx& g, float op) {
        static const float K[3] = {0.40f, 0.21f, 0.09f};
        for (int y = 0; y < rows; ++y) {
            int rb = y * cols;
            for (int x = 0; x < cols; ++x) {
                float sr = br[rb+x]*K[0], sg = bg[rb+x]*K[0], sb = bb[rb+x]*K[0];
                for (int k = 1; k <= 2; ++k) {
                    int xl = std::max(0, x-k), xr = std::min(cols-1, x+k);
                    sr += (br[rb+xl]+br[rb+xr])*K[k]; sg += (bg[rb+xl]+bg[rb+xr])*K[k]; sb += (bb[rb+xl]+bb[rb+xr])*K[k];
                }
                tmpR[rb+x]=sr; tmpG[rb+x]=sg; tmpB[rb+x]=sb;
            }
        }
        for (int y = 0; y < rows; ++y) {
            int rb = y * cols;
            for (int x = 0; x < cols; ++x) {
                float sr = tmpR[rb+x]*K[0], sg = tmpG[rb+x]*K[0], sb = tmpB[rb+x]*K[0];
                for (int k = 1; k <= 2; ++k) {
                    int yu = std::max(0, y-k)*cols, yd = std::min(rows-1, y+k)*cols;
                    sr += (tmpR[yu+x]+tmpR[yd+x])*K[k]; sg += (tmpG[yu+x]+tmpG[yd+x])*K[k]; sb += (tmpB[yu+x]+tmpB[yd+x])*K[k];
                }
                float r0 = clampf(sr * 0.42f, 0.f, 1.f), g0 = clampf(sg * 0.42f, 0.f, 1.f), b0 = clampf(sb * 0.42f, 0.f, 1.f);
                float a = clampf(std::max({r0, g0, b0}) * 0.65f, 0.f, 0.62f);
                size_t bi = (size_t)(rb + x) * 4u;
                bloomPx[bi+0]=toU8(b0*a); bloomPx[bi+1]=toU8(g0*a); bloomPx[bi+2]=toU8(r0*a); bloomPx[bi+3]=toU8(a);
            }
        }
        if (g.updateBitmap(bloomBmp, bloomPx.data(), cols, rows))
            g.drawBitmapRect(bloomBmp, 0.f, 0.f, (float)bw, (float)bh, op);
        if (g.updateBitmap(asciiBmp, asciiPx.data(), bw, bh))
            g.drawBitmapRect(asciiBmp, 0.f, 0.f, (float)bw, (float)bh, op);
    }
};

// ---------------------------------------------------------------- Non-Reactive Mini ASCII Clock (Resize-Safe)
struct MiniAsciiClock {
    Bitmap bmp;
    int cw = 0, ch = 0, bw = 0, bh = 0;
    std::array<std::vector<uint8_t>, RAMP_N> charMasks;
    std::vector<uint8_t> px;
    std::string lastStr;
    int lastFont = -1, lastMood = -1, lastPulseQ = -1;
    float lastEmb = -1.f;

    void release(Gfx& g) {
        g.freeBitmap(bmp);
        cw = ch = bw = bh = 0;
        lastStr.clear();
    }

    void draw(Gfx& g, const TypoAsciiEngine& eng, float x, float y, float w, float h,
              const std::string& clk, float fracSec, int fontStyle, int moodIdx, const MoodPalette& MP, float emb, float op = 1.f) {
        if (w < 24.f || h < 12.f || eng.hiW <= 0 || eng.hiH <= 0) return;
        constexpr int dC = 6, dR = 8, cC = 2, gap = 1;
        constexpr int totalC = 6 * dC + 2 * cC + 7 * gap; // 47 cols
        int ncw = std::max(3, std::min(10, (int)std::floor(w / (float)totalC)));
        int nch = std::max(5, std::min(14, (int)std::floor(h / (float)dR)));
        if (nch > (int)std::lround(ncw * 1.46f)) nch = std::max(5, (int)std::lround(ncw * 1.38f));
        if (ncw * totalC > (int)w) ncw = std::max(3, (int)std::floor(w / (float)totalC));
        int nbw = totalC * ncw, nbh = dR * nch;

        if (!bmp.bmp || cw != ncw || ch != nch || bw != nbw || bh != nbh) {
            release(g);
            cw = ncw; ch = nch; bw = nbw; bh = nbh;
            px.assign((size_t)bw * bh * 4u, 0);
            float fSz = std::max(6.2f, (float)ch * 0.98f);
            for (int i = 0; i < RAMP_N; ++i)
                g.rasterizeGlyphMask(F_MONO_M, fSz, (uint32_t)(unsigned char)RAMP_CHARS[i], cw, ch, charMasks[i]);
            bmp = g.makeBitmap(px.data(), bw, bh);
            lastStr.clear();
        }

        float cpulse = 0.58f + 0.42f * std::cos(fracSec * 2.f * PI_F);
        int pulseQ = (int)std::lround(cpulse * 12.f);
        bool dirty = (clk != lastStr || fontStyle != lastFont || moodIdx != lastMood || pulseQ != lastPulseQ || std::fabs(emb - lastEmb) > 0.02f);
        if (dirty) {
            lastStr = clk; lastFont = fontStyle; lastMood = moodIdx; lastPulseQ = pulseQ; lastEmb = emb;
            std::memset(px.data(), 0, px.size());

            auto stampMini = [&](int gx, int gy, int ri, const Color& col, float alpha) {
                if (gx < 0 || gx >= totalC || gy < 0 || gy >= dR || alpha <= 0.02f) return;
                const auto& m = charMasks[clampi(ri, 0, RAMP_N - 1)];
                if (m.empty()) return;
                for (int py = 0; py < ch; ++py) {
                    uint8_t* dst = &px[((size_t)(gy * ch + py) * bw + gx * cw) * 4u];
                    const uint8_t* src = &m[(size_t)py * cw];
                    for (int px0 = 0; px0 < cw; ++px0) {
                        float ma = clampf((float)src[px0] * (1.f / 255.f) * 1.18f, 0.f, 1.f) * alpha;
                        if (ma <= 0.01f) continue;
                        dst[px0 * 4 + 0] = toU8(col.b * ma);
                        dst[px0 * 4 + 1] = toU8(col.g * ma);
                        dst[px0 * 4 + 2] = toU8(col.r * ma);
                        dst[px0 * 4 + 3] = toU8(ma);
                    }
                }
            };

            int curCol = 0;
            for (char ch0 : clk) {
                if (ch0 == ':') {
                    const auto& cf = eng.colonField;
                    int cHiW = eng.colCols * TypoAsciiEngine::SS, cHiH = eng.hiH;
                    if (!cf.empty() && cHiW > 0 && cHiH > 0) {
                        for (int ry = 0; ry < dR; ++ry) {
                            for (int rx = 0; rx < cC; ++rx) {
                                int sx0 = (rx * cHiW) / cC, sx1 = std::max(sx0 + 1, ((rx + 1) * cHiW) / cC);
                                int sy0 = (ry * cHiH) / dR, sy1 = std::max(sy0 + 1, ((ry + 1) * cHiH) / dR);
                                float sum = 0.f; int cnt = 0;
                                for (int sy = sy0; sy < sy1; ++sy)
                                    for (int sx = sx0; sx < sx1; ++sx) { sum += cf[sy * cHiW + sx]; ++cnt; }
                                float cov = (cnt > 0 ? sum / (float)cnt : 0.f) * (0.50f + 0.50f * cpulse);
                                if (cov >= 0.08f) {
                                    float shaped = clampf(std::pow(cov, 0.62f) * 1.15f, 0.f, 1.f);
                                    int ri = clampi((int)std::floor(shaped * (RAMP_N - 0.01f)), 1, RAMP_N - 1);
                                    stampMini(curCol + rx, ry, ri, lerp(MP.midGlyph, MP.colonColor, shaped), clampf(0.55f + shaped * 0.45f, 0.f, 1.f));
                                }
                            }
                        }
                    }
                    curCol += cC + gap;
                } else if (ch0 >= '0' && ch0 <= '9') {
                    const auto& df = eng.digitFields[ch0 - '0'];
                    int dHiW = eng.hiW, dHiH = eng.hiH;
                    if (!df.empty() && dHiW > 0 && dHiH > 0) {
                        for (int ry = 0; ry < dR; ++ry) {
                            float vLight = 1.08f - 0.14f * ((float)ry / (float)(dR - 1));
                            for (int rx = 0; rx < dC; ++rx) {
                                int sx0 = (rx * dHiW) / dC, sx1 = std::max(sx0 + 1, ((rx + 1) * dHiW) / dC);
                                int sy0 = (ry * dHiH) / dR, sy1 = std::max(sy0 + 1, ((ry + 1) * dHiH) / dR);
                                float sum = 0.f; int cnt = 0;
                                for (int sy = sy0; sy < sy1; ++sy)
                                    for (int sx = sx0; sx < sx1; ++sx) { sum += df[sy * dHiW + sx]; ++cnt; }
                                float cov = cnt > 0 ? sum / (float)cnt : 0.f;
                                if (cov >= 0.09f) {
                                    float shaped = clampf(std::pow(cov, 0.58f) * vLight, 0.f, 1.f);
                                    int ri = clampi((int)std::floor(shaped * (RAMP_N - 0.01f)), 1, RAMP_N - 1);
                                    Color col = (shaped < 0.42f)
                                        ? lerp(MP.edgeGlyph, MP.midGlyph, shaped / 0.42f)
                                        : lerp(MP.midGlyph, MP.coreGlyph, (shaped - 0.42f) / 0.58f);
                                    stampMini(curCol + rx, ry, ri, col, clampf(0.54f + shaped * 0.46f, 0.f, 1.f));
                                }
                            }
                        }
                    }
                    curCol += dC + gap;
                }
            }
            g.updateBitmap(bmp, px.data(), bw, bh);
        }

        // Aspect-safe scale so mini clock NEVER overflows its box on ultra-narrow windows!
        float fit = std::min(1.f, std::min(w / (float)bw, h / (float)bh));
        float dw = bw * fit, dh = bh * fit;
        float dx = std::floor(x + (w - dw) * 0.5f);
        float dy = std::floor(y + (h - dh) * 0.5f);
        g.drawBitmapRect(bmp, dx, dy, dw, dh, op);
    }
};

// ---------------------------------------------------------------- Compact 5x9 Horological LED Pixel-Matrix Clock (HH:MM — No Seconds!)
// Renders crisp square micro-LED pixels across a 25x9 matrix for the polished ASCII tab World Clock bay.
inline void drawCompactPixelClock(Gfx& g, float x, float y, float w, float h,
                                  int hh, int mm, float fracSec,
                                  const HudTokens& T, const MoodPalette& MP, float emb, float op = 1.f) {
    if (w < 26.f || h < 9.f) return;
    static const uint8_t GLYPH_5X9[10][9] = {
        {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, // 0
        {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}, // 1
        {0x0E, 0x11, 0x01, 0x01, 0x06, 0x08, 0x10, 0x10, 0x1F}, // 2
        {0x0E, 0x11, 0x01, 0x01, 0x06, 0x01, 0x01, 0x11, 0x0E}, // 3
        {0x02, 0x06, 0x0A, 0x12, 0x12, 0x1F, 0x02, 0x02, 0x02}, // 4
        {0x1F, 0x10, 0x10, 0x1E, 0x01, 0x01, 0x01, 0x11, 0x0E}, // 5
        {0x0E, 0x11, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x11, 0x0E}, // 6
        {0x1F, 0x01, 0x01, 0x02, 0x04, 0x04, 0x08, 0x08, 0x08}, // 7
        {0x0E, 0x11, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x11, 0x0E}, // 8
        {0x0E, 0x11, 0x11, 0x11, 0x0F, 0x01, 0x01, 0x11, 0x0E}, // 9
    };

    constexpr int TOTAL_C = 25;
    constexpr int TOTAL_R = 9;
    const float rawStep = std::min(w / (float)TOTAL_C, h / (float)TOTAL_R);
    float step = (rawStep >= 2.f) ? std::floor(rawStep) : std::max(1.2f, rawStep);
    const float lit = (step >= 4.f) ? (step - 1.f) : ((step >= 3.f) ? 2.20f : std::max(1.f, step * 0.74f));
    const float off = (step - lit) * 0.5f;
    const float gridW = step * (float)TOTAL_C;
    const float gridH = step * (float)TOTAL_R;
    const float dx0 = std::floor(x + (w - gridW) * 0.5f);
    const float dy0 = std::floor(y + (h - gridH) * 0.5f);

    g.glowEllipse(dx0 + gridW * 0.5f, dy0 + gridH * 0.5f, gridW * 0.56f, gridH * 0.96f,
                  emberize(MP.bloomTint, emb), 0.13f * op);

    const Color unlitC = withA(T.graphInk, 0.14f * op);
    const float colonPulse = 0.58f + 0.42f * std::cos(fracSec * 2.f * PI_F);
    const Color colonC = withA(MP.colonColor, (0.42f + 0.58f * colonPulse) * op);

    const int digs[4] = {
        clampi(hh / 10, 0, 9), clampi(hh % 10, 0, 9),
        clampi(mm / 10, 0, 9), clampi(mm % 10, 0, 9)
    };
    static const int DIG_X[4] = { 0, 6, 14, 20 };
    constexpr int COL_X = 12;

    for (int d = 0; d < 4; ++d) {
        const uint8_t* rows = GLYPH_5X9[digs[d]];
        const int gxBase = DIG_X[d];
        for (int r = 0; r < TOTAL_R; ++r) {
            const float vt = (float)r / (float)(TOTAL_R - 1);
            const Color litC = withA(lerp(MP.coreGlyph, MP.midGlyph, vt * 0.65f), 0.98f * op);
            const Color hotCore = withA(MP.coreGlyph, 0.42f * op);
            const float py = dy0 + r * step + off;
            const uint8_t mask = rows[r];
            for (int c = 0; c < 5; ++c) {
                const bool on = ((mask >> (4 - c)) & 1u) != 0u;
                const float px = dx0 + (gxBase + c) * step + off;
                g.fillRect(px, py, lit, lit, on ? litC : unlitC);
                if (on && step >= 4.f) {
                    const float cSz = std::max(1.f, lit * 0.44f);
                    g.fillRect(px + (lit - cSz) * 0.5f, py + (lit - cSz) * 0.5f, cSz, cSz, hotCore);
                }
            }
        }
    }
    const float cpx = dx0 + COL_X * step + off;
    for (int r : {2, 3, 5, 6}) {
        g.fillRect(cpx, dy0 + r * step + off, lit, lit, colonC);
    }
}

// Compact 5x9 Horological LED Pixel-Matrix Clock (HH:MM:SS — 39x9 matrix for Expanded Global Map Live Clock)
inline void drawCompactPixelClockHms(Gfx& g, float x, float y, float w, float h,
                                     int hh, int mm, int ss, float fracSec,
                                     const HudTokens& T, const MoodPalette& MP, float emb, float op = 1.f) {
    if (w < 42.f || h < 9.f) return;
    static const uint8_t GLYPH_5X9[10][9] = {
        {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E},
        {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E},
        {0x0E, 0x11, 0x01, 0x01, 0x06, 0x08, 0x10, 0x10, 0x1F},
        {0x0E, 0x11, 0x01, 0x01, 0x06, 0x01, 0x01, 0x11, 0x0E},
        {0x02, 0x06, 0x0A, 0x12, 0x12, 0x1F, 0x02, 0x02, 0x02},
        {0x1F, 0x10, 0x10, 0x1E, 0x01, 0x01, 0x01, 0x11, 0x0E},
        {0x0E, 0x11, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x11, 0x0E},
        {0x1F, 0x01, 0x01, 0x02, 0x04, 0x04, 0x08, 0x08, 0x08},
        {0x0E, 0x11, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x11, 0x0E},
        {0x0E, 0x11, 0x11, 0x11, 0x0F, 0x01, 0x01, 0x11, 0x0E},
    };
    constexpr int TOTAL_C = 39, TOTAL_R = 9;
    const float rawStep = std::min(w / (float)TOTAL_C, h / (float)TOTAL_R);
    const float step = (rawStep >= 2.f) ? std::floor(rawStep) : std::max(1.2f, rawStep);
    const float lit  = (step >= 4.f) ? (step - 1.f) : ((step >= 3.f) ? 2.20f : std::max(1.f, step * 0.74f));
    const float off  = (step - lit) * 0.5f;
    const float gridW = step * (float)TOTAL_C, gridH = step * (float)TOTAL_R;
    const float dx0 = std::floor(x + (w - gridW) * 0.5f);
    const float dy0 = std::floor(y + (h - gridH) * 0.5f);

    g.glowEllipse(dx0 + gridW * 0.5f, dy0 + gridH * 0.5f, gridW * 0.52f, gridH * 0.94f,
                  emberize(MP.bloomTint, emb), 0.12f * op);
    const Color unlitC = withA(T.graphInk, 0.14f * op);
    const float colonPulse = 0.58f + 0.42f * std::cos(fracSec * 2.f * PI_F);
    const Color colonC = withA(MP.colonColor, (0.42f + 0.58f * colonPulse) * op);

    const int digs[6] = {
        clampi(hh / 10, 0, 9), clampi(hh % 10, 0, 9),
        clampi(mm / 10, 0, 9), clampi(mm % 10, 0, 9),
        clampi(ss / 10, 0, 9), clampi(ss % 10, 0, 9)
    };
    static const int DIG_X[6] = { 0, 6, 14, 20, 28, 34 };
    static const int COL_X[2] = { 12, 26 };
    for (int d = 0; d < 6; ++d) {
        const uint8_t* rows = GLYPH_5X9[digs[d]];
        const int gxBase = DIG_X[d];
        for (int r = 0; r < TOTAL_R; ++r) {
            const float vt = (float)r / (float)(TOTAL_R - 1);
            const Color litC = withA(lerp(MP.coreGlyph, MP.midGlyph, vt * 0.65f), 0.98f * op);
            const Color hotCore = withA(MP.coreGlyph, 0.40f * op);
            const float py = dy0 + r * step + off;
            const uint8_t mask = rows[r];
            for (int c = 0; c < 5; ++c) {
                const bool on = ((mask >> (4 - c)) & 1u) != 0u;
                const float px = dx0 + (gxBase + c) * step + off;
                g.fillRect(px, py, lit, lit, on ? litC : unlitC);
                if (on && step >= 4.f) {
                    const float cSz = std::max(1.f, lit * 0.44f);
                    g.fillRect(px + (lit - cSz) * 0.5f, py + (lit - cSz) * 0.5f, cSz, cSz, hotCore);
                }
            }
        }
    }
    for (int k = 0; k < 2; ++k) {
        const float cpx = dx0 + COL_X[k] * step + off;
        for (int r : {2, 3, 5, 6}) g.fillRect(cpx, dy0 + r * step + off, lit, lit, colonC);
    }
}

// ---------------------------------------------------------------- 16-Mode Reactive ASCII Weather Diorama Engine
enum class WxKind : int {
    SunnyDay = 0,
    ClearNight = 1,
    PartlyCloudy = 2,
    PartlyNight = 3,
    Overcast = 4,
    FogMist = 5,
    LightDrizzle = 6,
    RainShowers = 7,
    HeavyRain = 8,
    Sleet = 9,
    Hail = 10,
    Snowfall = 11,
    Blizzard = 12,
    Thunderstorm = 13,
    WindyGales = 14,
    AuroraBorealis = 15,
    Count = 16
};
static constexpr int WX_KIND_COUNT = 16;

struct WxKindMeta {
    const char* name;
    const char* shortName;
    double demoTempC;
    double demoFeelsC;
    const char* demoWind;
    const char* demoHum;
    const char* hint;
    uint32_t accentHex;
};

static const WxKindMeta WX_KIND_META[WX_KIND_COUNT] = {
    { "SUNNY DAY",       "SUNNY",    31.0, 33.0, "14 KM/H", "52%", "HOVER TO FLARE SOLAR RAYS",   0xFF9F2E },
    { "CLEAR NIGHT",     "NIGHT",    24.0, 24.0, "11 KM/H", "68%", "HOVER FOR SHOOTING STARS",    0xC6E6FF },
    { "PARTLY CLOUDY",   "P.CLOUDY", 26.0, 27.0, "16 KM/H", "72%", "HOVER TO PART CLOUDS",        0xF5B951 },
    { "PARTLY NIGHT",    "P.NIGHT",  21.0, 21.0, "12 KM/H", "75%", "HOVER TO PART NIGHT CLOUDS",  0x8CB8E8 },
    { "OVERCAST",        "OVERCAST", 18.0, 17.0, "19 KM/H", "82%", "HOVER FOR SKY BREAK",         0x94ACC4 },
    { "FOG / MIST",      "FOG",      16.0, 16.0,  "6 KM/H", "97%", "HOVER TO DISPERSE FOG",       0x9AB8D4 },
    { "LIGHT DRIZZLE",   "DRIZZLE",  21.0, 21.0, "12 KM/H", "86%", "HOVER TO STIR MIST DRIZZLE",  0x7AD8FA },
    { "RAIN SHOWERS",    "SHOWERS",  23.0, 23.0, "18 KM/H", "84%", "HOVER TO PART SHOWERS",       0x5CCCF8 },
    { "HEAVY RAIN",      "RAIN",     22.0, 21.0, "26 KM/H", "91%", "HOVER TO PART RAINFALL",      0x46C4F4 },
    { "SLEET / FREEZING","SLEET",     1.0, -3.0, "24 KM/H", "89%", "HOVER TO DEFLECT SLEET",      0x8EDAF8 },
    { "HAILSTORM",       "HAIL",      4.0,  0.0, "34 KM/H", "88%", "HOVER TO DEFLECT HAIL",       0xB8F0FF },
    { "SNOWFALL",        "SNOW",     -3.0, -7.0, "18 KM/H", "84%", "HOVER TO SWIRL SNOWFLAKES",   0xBCEEFF },
    { "BLIZZARD",        "BLIZZARD", -11.0,-21.0,"54 KM/H", "92%", "HOVER TO SPIN SNOW VORTEX",   0xE0F6FF },
    { "THUNDERSTORM",    "STORM",    20.0, 19.0, "42 KM/H", "94%", "HOVER TO TRIGGER LIGHTNING",  0xFFCC4D },
    { "WINDY / GALES",   "WIND",     19.0, 15.0, "58 KM/H", "64%", "HOVER TO BEND WIND STREAMS",  0x64E2D4 },
    { "AURORA BOREALIS", "AURORA",   -5.0, -9.0, "10 KM/H", "74%", "HOVER TO RIPPLE AURORA",      0x52F0C8 },
};

inline const char* wxPreviewLabel(int idx) {
    if (idx <= 0) return "LIVE";
    return WX_KIND_META[clampi(idx - 1, 0, WX_KIND_COUNT - 1)].shortName;
}

struct ResolvedAsciiWeather {
    WxKind kind = WxKind::ClearNight;
    bool isLive = true;
    bool hasLiveData = false;
    bool hasAqi = false;
    std::string tempText;
    std::string condText;
    std::string subLine;
    std::string windText;
    std::string humText;
    std::string feelsText;
    std::string placeTag;
    std::string aqiText;
    std::string sourceTag;
    Color accent = rgb(0x46C4F4);
    Color aqiColor = rgb(0x52E6A8);
};

inline Color aqiBandColor(double aqi, weather::AqiScale scale, float emb) {
    const bool eu = (scale == weather::AqiScale::Eu);
    uint32_t hex = 0x52E6A8;
    if (eu) {
        if (aqi <= 20.0) hex = 0x52E6A8;
        else if (aqi <= 40.0) hex = 0x9EE86C;
        else if (aqi <= 60.0) hex = 0xF5C249;
        else if (aqi <= 80.0) hex = 0xFF8C3B;
        else hex = 0xF25C66;
    } else {
        if (aqi <= 50.0) hex = 0x52E6A8;
        else if (aqi <= 100.0) hex = 0xF5C249;
        else if (aqi <= 150.0) hex = 0xFF8C3B;
        else if (aqi <= 200.0) hex = 0xF25C66;
        else hex = 0xC678FF;
    }
    return emberize(rgb(hex), emb);
}

inline ResolvedAsciiWeather resolveAsciiWeather(const App& a, float emb) {
    ResolvedAsciiWeather out;
    const bool useF = a.st.useF;
    auto fmtTemp = [&](double c) {
        return util::fmt("%.0f\xC2\xB0%s", weather::toUnit(c, useF), useF ? "F" : "C");
    };
    out.placeTag = a.st.geo.name.empty() ? std::string() : util::upper(a.st.geo.name);

    if (a.st.asciiWxPreview > 0 && a.st.asciiWxPreview <= WX_KIND_COUNT) {
        const int idx = a.st.asciiWxPreview - 1;
        const auto& m = WX_KIND_META[idx];
        out.kind = (WxKind)idx;
        out.isLive = false;
        out.hasLiveData = true;
        out.tempText = fmtTemp(m.demoTempC);
        out.condText = m.name;
        out.subLine = m.hint;
        out.windText = m.demoWind;
        out.humText = m.demoHum;
        out.feelsText = fmtTemp(m.demoFeelsC);
        out.accent = emberize(rgb(m.accentHex), emb);
        return out;
    }

    // LIVE MODE — connected directly to Meridian's real multi-source weather, AQI, wind gusts & NOAA Kp aurora!
    out.isLive = true;
    if (a.wx.valid) {
        out.hasLiveData = true;
        const weather::Current& cur = a.wx.cur;
        const weather::Kind kd = weather::describe(cur.code, cur.isDay);
        const bool windySnow = (cur.hasWind && cur.wind >= 32.0) || (cur.hasGust && cur.gust >= 48.0);
        const bool galeWind  = (cur.hasWind && cur.wind >= 36.0) || (cur.hasGust && cur.gust >= 50.0);

        WxKind wk = cur.isDay ? WxKind::SunnyDay : WxKind::ClearNight;
        switch (cur.code) {
            case 0: case 1:   wk = cur.isDay ? WxKind::SunnyDay : WxKind::ClearNight; break;
            case 2:           wk = cur.isDay ? WxKind::PartlyCloudy : WxKind::PartlyNight; break;
            case 3:           wk = WxKind::Overcast; break;
            case 45: case 48: wk = WxKind::FogMist; break;
            case 51: case 53: case 55: wk = WxKind::LightDrizzle; break;
            case 56: case 57: case 66: case 67: wk = WxKind::Sleet; break;
            case 61: case 80: case 81: wk = WxKind::RainShowers; break;
            case 63: case 65: case 82: wk = WxKind::HeavyRain; break;
            case 71: case 73: case 77: case 85: wk = windySnow ? WxKind::Blizzard : WxKind::Snowfall; break;
            case 75: case 86: wk = WxKind::Blizzard; break;
            case 95:          wk = WxKind::Thunderstorm; break;
            case 96: case 99: wk = WxKind::Hail; break;
            default: {
                switch (kd.icon) {
                    case weather::Icon::Thunder:     wk = WxKind::Thunderstorm; break;
                    case weather::Icon::Rain:        wk = WxKind::HeavyRain; break;
                    case weather::Icon::Showers:     wk = WxKind::RainShowers; break;
                    case weather::Icon::Drizzle:     wk = WxKind::LightDrizzle; break;
                    case weather::Icon::Snow:        wk = windySnow ? WxKind::Blizzard : WxKind::Snowfall; break;
                    case weather::Icon::Fog:         wk = WxKind::FogMist; break;
                    case weather::Icon::Cloudy:      wk = WxKind::Overcast; break;
                    case weather::Icon::PartlyDay:   wk = WxKind::PartlyCloudy; break;
                    case weather::Icon::PartlyNight: wk = WxKind::PartlyNight; break;
                    case weather::Icon::ClearDay:    wk = WxKind::SunnyDay; break;
                    case weather::Icon::ClearNight:  wk = WxKind::ClearNight; break;
                }
            } break;
        }
        // Promote clear/cloudy skies to Gales during strong wind/gusts, or Aurora during real NOAA geomagnetic storms!
        if ((wk == WxKind::SunnyDay || wk == WxKind::ClearNight || wk == WxKind::PartlyCloudy ||
             wk == WxKind::PartlyNight || wk == WxKind::Overcast) && galeWind) {
            wk = WxKind::WindyGales;
        }
        if (a.st.auroraAuto && spacewx::isLive(a.spaceWx, a.now) && a.spaceWx.kp >= 4.0 && !cur.isDay &&
            (wk == WxKind::ClearNight || wk == WxKind::PartlyNight)) {
            wk = WxKind::AuroraBorealis;
        }
        const auto& m = WX_KIND_META[(int)wk];
        out.kind = wk;
        out.tempText = fmtTemp(cur.temp);
        out.condText = util::upper(kd.text);
        out.subLine = m.hint;
        out.windText = cur.hasWind ? util::fmt("%.0f KM/H", cur.wind) : "--";
        out.humText  = cur.hasHumidity ? util::fmt("%.0f%%", cur.humidity) : "--";
        out.feelsText = fmtTemp(cur.feels);
        out.accent = emberize(rgb(m.accentHex), emb);
        out.sourceTag = a.wx.source.empty() ? "LIVE" : util::upper(a.wx.source);
        if (a.wx.hasAir && weather::airFresh(a.wx, a.now)) {
            out.hasAqi = true;
            out.aqiText = util::fmt("AQI %.0f \xC2\xB7 %s", a.wx.aqi, util::upper(weather::aqiLabel(a.wx.aqi, a.wx.aqiScale)).c_str());
            out.aqiColor = aqiBandColor(a.wx.aqi, a.wx.aqiScale, emb);
        }
    } else {
        out.hasLiveData = false;
        const bool dayNow = a.sun.hor.alt > -2.0;
        out.kind = dayNow ? WxKind::SunnyDay : WxKind::ClearNight;
        const auto& m = WX_KIND_META[(int)out.kind];
        out.tempText = "--\xC2\xB0";
        out.condText = a.wxOffline ? "OFFLINE" : "SYNCING WEATHER";
        out.subLine = a.wxOffline ? "PRESS W TO RETRY" : m.hint;
        out.windText = "--";
        out.humText = "--";
        out.feelsText = "--";
        out.sourceTag = a.wxOffline ? "OFFLINE" : "SYNCING";
        out.accent = emberize(rgb(m.accentHex), emb);
    }
    return out;
}

static constexpr int WX_GLYPH_N = 32;
static constexpr uint32_t WX_GLYPH_CP[WX_GLYPH_N] = {
    ' ', '.', ':', '-', '=', '+', '*', 'x', '%', '#', '@',
    '/', '\\', '|', '~', '_', ',', '\'', '`', '(', ')', 'o', 'O', 'v', 'V', 'Z', ';', '^', '!', '>', 0x00B7u, 0x00B0u
};

inline int wxGlyphIdx(uint32_t cp) {
    for (int i = 0; i < WX_GLYPH_N; ++i) if (WX_GLYPH_CP[i] == cp) return i;
    return 0;
}

struct WxParticle {
    float x, y, vx, vy, phase, life;
    int depth;
    uint32_t ch;
};
struct WxRipple { float x, age, maxAge; };
struct WxBoltSeg { int x, y; uint32_t ch; bool mainTrunk; };

struct AsciiWeatherWidget {
    static constexpr int WCOLS = 36;
    static constexpr int WROWS = 12;

    Bitmap bmp;
    int cw = 0, ch = 0, bw = 0, bh = 0;
    std::array<std::vector<uint8_t>, WX_GLYPH_N> masks;
    std::vector<uint8_t> px;

    float heat[WCOLS * WROWS]{};
    int8_t hotIdx[WCOLS * WROWS]{};
    float scrambleAcc = 0.f;

    float boltEnergy = 0.f, boltPhase = 0.f, boltTargetX = 18.f, nextAutoBolt = 1.4f;
    std::vector<WxBoltSeg> boltSegs;

    float cloudPart = 0.f, sunFlare = 0.f, fogClear = 0.f, nextAutoMeteor = 2.0f;
    std::vector<WxParticle> drops;
    std::vector<WxParticle> shooters;
    std::vector<WxRipple> ripples;
    WxKind lastMode = WxKind::Count;
    uint32_t rng = 987654321u;

    float rand01() { rng = rng * 1664525u + 1013904223u; return (float)((rng >> 8) & 0xFFFFFFu) * (1.f / 16777216.f); }

    void release(Gfx& g) {
        g.freeBitmap(bmp);
        cw = ch = bw = bh = 0;
    }

    void buildLightningBolt(float startX, float targetX, int startY) {
        boltSegs.clear();
        float x = startX;
        for (int y = startY; y < WROWS; ++y) {
            float pull = (targetX - x) * 0.34f;
            float jitter = (rand01() - 0.5f) * 2.4f;
            float nx = clampf(x + pull + jitter, 2.f, (float)WCOLS - 3.f);
            float dx = nx - x;
            uint32_t ch0 = (dx < -0.45f) ? (uint32_t)'/' : ((dx > 0.45f) ? (uint32_t)'\\' : (uint32_t)'|');
            int ix = (int)std::lround(nx);
            boltSegs.push_back({ix, y, ch0, true});
            if ((y == startY + 2 || y == startY + 4) && rand01() < 0.78f) {
                int dir = (rand01() < 0.5f) ? -1 : 1;
                int bx = ix;
                for (int by = y + 1; by <= std::min(WROWS - 2, y + 3); ++by) {
                    bx = clampi(bx + dir, 1, WCOLS - 2);
                    boltSegs.push_back({bx, by, dir < 0 ? (uint32_t)'/' : (uint32_t)'\\', false});
                }
            }
            x = nx;
        }
    }

    void resetParticles(WxKind mode) {
        drops.clear(); shooters.clear(); ripples.clear(); boltSegs.clear();
        if (mode == WxKind::HeavyRain || mode == WxKind::Thunderstorm || mode == WxKind::RainShowers) {
            int n = (mode == WxKind::HeavyRain) ? 42 : ((mode == WxKind::Thunderstorm) ? 34 : 26);
            for (int i = 0; i < n; ++i) {
                int depth = i % 3;
                float spd = (depth == 0) ? 7.5f : ((depth == 1) ? 12.5f : 18.0f);
                if (mode == WxKind::RainShowers) spd *= 0.84f;
                float vx = (mode == WxKind::Thunderstorm ? -4.2f : (mode == WxKind::RainShowers ? -1.8f : -2.6f)) * (0.65f + depth * 0.25f);
                uint32_t ch0 = (depth == 0) ? (uint32_t)0x00B7u : ((depth == 1) ? (uint32_t)'\'' : (uint32_t)'/');
                drops.push_back({rand01() * WCOLS, 3.0f + rand01() * (WROWS - 3.5f), vx, spd, rand01() * 6.28f, 1.f, depth, ch0});
            }
        } else if (mode == WxKind::LightDrizzle) {
            for (int i = 0; i < 24; ++i) {
                int depth = i % 3;
                float spd = (depth == 0) ? 4.2f : ((depth == 1) ? 6.5f : 9.0f);
                uint32_t ch0 = (depth == 0) ? (uint32_t)0x00B7u : ((depth == 1) ? (uint32_t)':' : (uint32_t)'\'');
                drops.push_back({rand01() * WCOLS, 3.0f + rand01() * (WROWS - 3.5f), -1.4f, spd, rand01() * 6.28f, 1.f, depth, ch0});
            }
        } else if (mode == WxKind::Sleet) {
            for (int i = 0; i < 36; ++i) {
                int depth = i % 3;
                bool pellet = (i & 1) != 0;
                float spd = pellet ? (7.5f + depth * 2.8f) : (10.5f + depth * 3.5f);
                uint32_t ch0 = pellet ? ((depth == 2) ? (uint32_t)'o' : (uint32_t)'*') : ((depth == 2) ? (uint32_t)'/' : (uint32_t)'\'');
                drops.push_back({rand01() * WCOLS, 2.8f + rand01() * (WROWS - 3.5f), -3.2f - depth * 0.8f, spd, rand01() * 6.28f, pellet ? 1.f : 0.f, depth, ch0});
            }
        } else if (mode == WxKind::Hail) {
            for (int i = 0; i < 26; ++i) {
                int depth = i % 3;
                float spd = 11.5f + depth * 4.2f;
                uint32_t ch0 = (depth == 2) ? (uint32_t)'O' : ((depth == 1) ? (uint32_t)'o' : (uint32_t)0x00B0u);
                // life == 0 means falling; life > 0 means bouncing (vy upward, parabolic arc!)
                drops.push_back({rand01() * WCOLS, 2.8f + rand01() * (WROWS - 3.8f), -2.2f - depth * 0.6f, spd, 0.f, 0.f, depth, ch0});
            }
        } else if (mode == WxKind::Snowfall) {
            static const uint32_t FAR_F[2] = {0x00B7u, '.'}, MID_F[2] = {'+', 0x00B0u}, NEAR_F[2] = {'*', 'x'};
            for (int i = 0; i < 42; ++i) {
                int depth = i % 3;
                float spd = (depth == 0) ? 1.5f : ((depth == 1) ? 2.6f : 3.9f);
                uint32_t ch0 = (depth == 0) ? FAR_F[i & 1] : ((depth == 1) ? MID_F[i & 1] : NEAR_F[i & 1]);
                drops.push_back({rand01() * WCOLS, 2.2f + rand01() * (WROWS - 3.f), 0.f, spd, rand01() * 6.28f, 1.f, depth, ch0});
            }
        } else if (mode == WxKind::Blizzard) {
            static const uint32_t B_CH[4] = {'*', '+', '=', '/'};
            for (int i = 0; i < 58; ++i) {
                int depth = i % 3;
                float vx = -(11.5f + depth * 6.5f + rand01() * 4.f);
                float vy = 3.2f + depth * 2.2f + rand01() * 1.6f;
                uint32_t ch0 = (depth == 0) ? (uint32_t)0x00B7u : B_CH[i & 3];
                drops.push_back({rand01() * WCOLS, 1.0f + rand01() * (WROWS - 2.f), vx, vy, rand01() * 6.28f, 1.f, depth, ch0});
            }
        } else if (mode == WxKind::WindyGales) {
            static const uint32_t MOTES[4] = {',', '\'', '*', '~'};
            for (int i = 0; i < 24; ++i) {
                int depth = i % 3;
                float vx = 14.f + depth * 9.f + rand01() * 6.f;
                drops.push_back({rand01() * WCOLS, 1.f + rand01() * (WROWS - 2.f), vx, 0.f, rand01() * 6.28f, 1.f, depth, MOTES[i & 3]});
            }
        }
    }

    void ensureReady(Gfx& g, float w, float h) {
        // Resize-safe cell size: ALWAYS fits strictly inside w x h with zero overflow!
        int ncw = std::max(4, std::min(10, (int)std::floor(w / (float)WCOLS)));
        int nch = std::max(5, std::min(13, (int)std::floor(h / (float)WROWS)));
        if (nch > (int)std::lround(ncw * 1.48f)) nch = std::max(5, (int)std::lround(ncw * 1.38f));
        int nbw = WCOLS * ncw, nbh = WROWS * nch;
        if (bmp.bmp && cw == ncw && ch == nch && bw == nbw && bh == nbh) return;
        release(g);
        cw = ncw; ch = nch; bw = nbw; bh = nbh;
        px.assign((size_t)bw * bh * 4u, 0);
        float fSz = std::max(5.8f, (float)ch * 0.96f);
        for (int i = 0; i < WX_GLYPH_N; ++i)
            g.rasterizeGlyphMask(F_MONO_M, fSz, WX_GLYPH_CP[i], cw, ch, masks[i]);
        bmp = g.makeBitmap(px.data(), bw, bh);
    }

    void stampSub(int gx, int gy, int gi, const Color& col, float alpha, float dxPx, bool additive) {
        if (gx < 0 || gx >= WCOLS || gy < 0 || gy >= WROWS || gi <= 0 || alpha <= 0.015f) return;
        const auto& m = masks[clampi(gi, 0, WX_GLYPH_N - 1)];
        if (m.empty()) return;
        const float a = clampf(alpha, 0.f, 1.f);
        const int iShift = (int)std::floor(dxPx);
        const float frac = dxPx - (float)iShift;
        const float w0 = 1.f - frac, w1 = frac;
        const int baseX = gx * cw + iShift;
        const int span = (frac > 0.005f) ? (cw + 1) : cw;
        for (int py = 0; py < ch; ++py) {
            uint8_t* rowDst = &px[(size_t)(gy * ch + py) * bw * 4u];
            const uint8_t* src = &m[(size_t)py * cw];
            for (int px0 = 0; px0 < span; ++px0) {
                int ox = baseX + px0;
                if (ox < 0 || ox >= bw) continue;
                float s0 = (px0 < cw) ? (float)src[px0] : 0.f;
                float s1 = (px0 > 0)  ? (float)src[px0 - 1] : 0.f;
                float ma = (s0 * w0 + s1 * w1) * (1.f / 255.f) * a;
                if (ma <= 0.006f) continue;
                uint8_t* p = &rowDst[(size_t)ox * 4u];
                float db = (float)p[0] * (1.f / 255.f);
                float dg = (float)p[1] * (1.f / 255.f);
                float dr = (float)p[2] * (1.f / 255.f);
                float da = (float)p[3] * (1.f / 255.f);
                if (additive) {
                    p[0] = toU8(clampf(db + col.b * ma, 0.f, 1.f));
                    p[1] = toU8(clampf(dg + col.g * ma, 0.f, 1.f));
                    p[2] = toU8(clampf(dr + col.r * ma, 0.f, 1.f));
                    p[3] = toU8(clampf(da + ma * (1.f - da), 0.f, 1.f));
                } else {
                    float outA = ma + da * (1.f - ma);
                    if (outA > 0.001f) {
                        p[0] = toU8(col.b * ma + db * (1.f - ma));
                        p[1] = toU8(col.g * ma + dg * (1.f - ma));
                        p[2] = toU8(col.r * ma + dr * (1.f - ma));
                        p[3] = toU8(outA);
                    }
                }
            }
        }
    }

    void plotCell(int gx, int gy, uint32_t cp, const Color& col, float alpha, float emb, bool allowScramble = true) {
        if (gx < 0 || gx >= WCOLS || gy < 0 || gy >= WROWS || alpha <= 0.02f) return;
        int idx = gy * WCOLS + gx;
        int gi = wxGlyphIdx(cp);
        Color ec = emberize(col, emb);
        float h = heat[idx];
        if (h > 0.02f) {
            int rgi = gi;
            if (allowScramble && h > 0.28f && hotIdx[idx] >= 0) {
                static const uint32_t SPARK_POOL[7] = {'*', '+', ':', ';', '#', '%', 0x00B7u};
                rgi = wxGlyphIdx(SPARK_POOL[hotIdx[idx] % 7]);
            }
            float split = 1.80f * h;
            stampSub(gx, gy, rgi, emberize(rgb(0xE63946), emb), 0.56f * h * alpha, -split, true);
            stampSub(gx, gy, rgi, emberize(rgb(0x00B2EE), emb), 0.56f * h * alpha, +split, true);
            Color hotC = lerp(ec, emberize(rgb(0xFAFDFF), emb), clampf(h * 0.78f, 0.f, 0.78f));
            stampSub(gx, gy, rgi, hotC, clampf(alpha + 0.35f * h, 0.f, 1.f), 0.f, false);
        } else {
            stampSub(gx, gy, gi, ec, alpha, 0.f, false);
        }
    }

    void drawSculptedCloud(float x0f, float y0f, bool big, const Color& hiCol, const Color& midCol, const Color& baseCol,
                           float alpha, float emb, float flash = 0.f) {
        static const char* const BIG_CLOUD[4] = {
            "      .---.   .--.     ",
            "   .-(#####).-(%%%).   ",
            " .(@########@######%). ",
            "(___==___===___==_____)"
        };
        static const char* const SM_CLOUD[3] = {
            "    .---.   ",
            " .-(####%). ",
            "(___===____)"
        };
        const int nRows = big ? 4 : 3;
        const int ix0 = (int)std::lround(x0f), iy0 = (int)std::lround(y0f);
        for (int r = 0; r < nRows; ++r) {
            const char* row = big ? BIG_CLOUD[r] : SM_CLOUD[r];
            float shade = (float)r / (float)std::max(1, nRows - 1);
            for (int c = 0; row[c] != '\0'; ++c) {
                char ch0 = row[c];
                if (ch0 == ' ') continue;
                bool rim = (ch0 == '.' || ch0 == '-' || ch0 == '(' || ch0 == ')' || ch0 == '_');
                Color col = rim ? lerp(hiCol, baseCol, shade * 0.85f)
                                : lerp(hiCol, midCol, 0.30f + shade * 0.55f);
                if (flash > 0.01f) col = lerp(col, rgb(0xFFF6DC), clampf(flash * (0.35f + 0.65f * shade), 0.f, 0.95f));
                plotCell(ix0 + c, iy0 + r, (uint32_t)(unsigned char)ch0, col, alpha * (rim ? 0.95f : 0.86f), emb, !rim);
            }
        }
    }

    void render(Gfx& g, float x, float y, float w, float h, WxKind mode, float dt, double now,
                float mouseX, float mouseY, bool mouseInside, bool hoverEnabled, float emb, float op = 1.f) {
        if (w < 40.f || h < 24.f) return;
        ensureReady(g, w, h);
        if (mode != lastMode) {
            lastMode = mode;
            resetParticles(mode);
            boltEnergy = (mode == WxKind::Thunderstorm) ? 0.92f : 0.f;
            boltPhase = 0.f; boltTargetX = 18.f;
            if (mode == WxKind::Thunderstorm) buildLightningBolt(17.f, 18.f, 4);
        }

        // Strict clip rect guarantees NOTHING ever leaks outside the weather box at any window size!
        g.pushClip(x, y, w, h);

        float fit = std::min(1.f, std::min(w / (float)bw, h / (float)bh));
        float dw = bw * fit, dh = bh * fit;
        float dx0 = std::floor(x + (w - dw) * 0.5f);
        float dy0 = std::floor(y + (h - dh) * 0.5f);

        bool hov = (hoverEnabled && mouseInside && mouseX >= x && mouseX < x + w && mouseY >= y && mouseY < y + h);
        float lx = hov ? ((mouseX - dx0) / std::max(1.f, dw) * (float)WCOLS) : -100.f;
        float ly = hov ? ((mouseY - dy0) / std::max(1.f, dh) * (float)WROWS) : -100.f;

        bool anyHot = false;
        for (int i = 0; i < WCOLS * WROWS; ++i) {
            if (heat[i] > 0.f) {
                heat[i] = std::max(0.f, heat[i] - 2.4f * dt);
                if (heat[i] <= 0.005f) { heat[i] = 0.f; hotIdx[i] = -1; }
                else anyHot = true;
            }
        }
        if (hov) {
            const float R = 6.5f;
            for (int gy = 0; gy < WROWS; ++gy) {
                for (int gx = 0; gx < WCOLS; ++gx) {
                    float d = std::hypot((gx + 0.5f) - lx, (gy + 0.5f) - ly);
                    if (d < R) {
                        float nh = 1.f - d / R;
                        int idx = gy * WCOLS + gx;
                        if (nh > heat[idx]) {
                            if (hotIdx[idx] < 0) hotIdx[idx] = (int8_t)(rand01() * 7.f);
                            heat[idx] = nh; anyHot = true;
                        }
                    }
                }
            }
        }
        if (anyHot) {
            scrambleAcc += dt;
            if (scrambleAcc >= 0.050f) {
                scrambleAcc = std::fmod(scrambleAcc, 0.050f);
                for (int i = 0; i < WCOLS * WROWS; ++i)
                    if (heat[i] > 0.02f) hotIdx[i] = (int8_t)(rand01() * 7.f);
            }
        } else {
            scrambleAcc = 0.f;
        }

        std::memset(px.data(), 0, px.size());

        // Atmospheric optical glow & lightning sky-flash behind the ASCII diorama
        float skyFlash = 0.f;
        if (mode == WxKind::Thunderstorm) {
            nextAutoBolt -= dt;
            if (hov) {
                float aimX = clampf(lx, 6.f, (float)WCOLS - 7.f);
                if (std::fabs(aimX - boltTargetX) > 2.2f || boltEnergy < 0.25f) {
                    boltTargetX = aimX; boltEnergy = 1.f; boltPhase = 0.f;
                    buildLightningBolt(clampf(aimX + (rand01() - 0.5f) * 3.f, 8.f, 27.f), aimX, 4);
                }
            } else if (nextAutoBolt <= 0.f) {
                boltTargetX = 9.f + rand01() * 18.f; boltEnergy = 1.f; boltPhase = 0.f;
                buildLightningBolt(clampf(boltTargetX + (rand01() - 0.5f) * 4.f, 8.f, 27.f), boltTargetX, 4);
                nextAutoBolt = 1.5f + rand01() * 2.1f;
            }
            boltPhase += dt;
            boltEnergy = std::max(0.f, boltEnergy - dt * (hov ? 1.6f : 2.3f));
            float dbl = (boltPhase < 0.07f) ? 1.0f : ((boltPhase < 0.13f) ? 0.32f : ((boltPhase < 0.22f) ? 0.94f : 1.0f));
            skyFlash = boltEnergy * dbl;
            if (skyFlash > 0.05f) {
                g.fillRect(x, y, w, h, withA(emberize(rgb(0x88D4FF), emb), skyFlash * 0.16f * op));
                g.glowEllipse(dx0 + (boltTargetX / (float)WCOLS) * dw, y + h * 0.45f, w * 0.42f, h * 0.58f, emberize(rgb(0xFFE696), emb), skyFlash * 0.26f * op);
            }
        } else if (mode == WxKind::SunnyDay) {
            g.glowEllipse(x + w * 0.50f, y + h * 0.44f, w * (0.34f + sunFlare * 0.14f), h * (0.48f + sunFlare * 0.16f), emberize(rgb(0xFFA62E), emb), (0.18f + sunFlare * 0.14f) * op);
        } else if (mode == WxKind::ClearNight || mode == WxKind::PartlyNight) {
            g.glowEllipse(x + w * 0.50f, y + h * 0.38f, w * (0.28f + cloudPart * 0.12f), h * 0.44f, emberize(rgb(0x94C6FF), emb), (0.12f + cloudPart * 0.10f) * op);
        } else if (mode == WxKind::PartlyCloudy) {
            g.glowEllipse(x + w * 0.50f, y + h * 0.32f, w * (0.28f + cloudPart * 0.16f), h * 0.42f, emberize(rgb(0xFFAA38), emb), (0.14f + cloudPart * 0.14f) * op);
        } else if (mode == WxKind::Overcast) {
            g.glowEllipse(x + w * 0.50f, y + h * 0.36f, w * (0.44f + cloudPart * 0.12f), h * 0.38f, emberize(rgb(0x7A96B4), emb), (0.11f + cloudPart * 0.12f) * op);
        } else if (mode == WxKind::HeavyRain || mode == WxKind::LightDrizzle || mode == WxKind::RainShowers) {
            g.glowEllipse(x + w * 0.50f, y + h * 0.85f, w * 0.45f, h * 0.25f, emberize(rgb(0x30A6E8), emb), 0.10f * op);
        } else if (mode == WxKind::Snowfall || mode == WxKind::Blizzard || mode == WxKind::Sleet || mode == WxKind::Hail) {
            g.glowEllipse(x + w * 0.50f, y + h * 0.82f, w * 0.48f, h * 0.32f, emberize(rgb(0x9CE0FF), emb), (mode == WxKind::Blizzard ? 0.16f : 0.11f) * op);
        } else if (mode == WxKind::FogMist) {
            g.glowEllipse(x + w * 0.50f, y + h * 0.45f, w * 0.48f, h * 0.42f, emberize(rgb(0x8AB4D8), emb), 0.12f * op);
        } else if (mode == WxKind::WindyGales) {
            g.glowEllipse(x + w * 0.50f, y + h * 0.50f, w * 0.46f, h * 0.34f, emberize(rgb(0x46DFC4), emb), 0.10f * op);
        } else if (mode == WxKind::AuroraBorealis) {
            g.glowEllipse(x + w * 0.42f, y + h * 0.35f, w * 0.42f, h * 0.46f, emberize(rgb(0x30E8B8), emb), 0.16f * op);
            g.glowEllipse(x + w * 0.68f, y + h * 0.30f, w * 0.34f, h * 0.42f, emberize(rgb(0x9A5CFF), emb), 0.13f * op);
        }

        sunFlare  += ((hov && (mode == WxKind::SunnyDay || mode == WxKind::PartlyCloudy || mode == WxKind::RainShowers) ? 1.f : 0.f) - sunFlare) * std::min(1.f, dt * 8.f);
        cloudPart += ((hov && (mode == WxKind::PartlyCloudy || mode == WxKind::PartlyNight || mode == WxKind::Overcast) ? 1.f : 0.f) - cloudPart) * std::min(1.f, dt * 7.f);
        fogClear  += ((hov && mode == WxKind::FogMist ? 1.f : 0.f) - fogClear) * std::min(1.f, dt * 6.f);

        for (size_t i = 0; i < ripples.size(); ) {
            ripples[i].age += dt;
            if (ripples[i].age >= ripples[i].maxAge) { ripples[i] = ripples.back(); ripples.pop_back(); continue; }
            ++i;
        }

        if (mode == WxKind::Thunderstorm) {
            for (auto& p : drops) {
                p.x += p.vx * dt; p.y += p.vy * dt;
                if (hov) {
                    float d = std::hypot(p.x - lx, p.y - ly);
                    if (d < 5.2f && d > 0.1f) p.x += ((p.x - lx) / d) * 18.f * dt;
                }
                if (p.y >= WROWS - 0.8f || p.x < 0.f || p.x >= WCOLS) {
                    if (p.depth == 2 && p.y >= WROWS - 0.8f && ripples.size() < 12)
                        ripples.push_back({clampf(p.x, 1.f, (float)WCOLS - 2.f), 0.f, 0.34f});
                    p.x = 3.f + rand01() * (WCOLS - 5.f); p.y = 3.2f + rand01() * 1.2f;
                }
                int gx = (int)std::floor(p.x), gy = (int)std::floor(p.y);
                if (gy >= 3 && gy < WROWS - 1) {
                    float a = (p.depth == 0) ? 0.34f : ((p.depth == 1) ? 0.62f : 0.90f);
                    Color rc = lerp((p.depth == 2) ? rgb(0x5CD4FF) : rgb(0x3B8CC4), rgb(0xFFFFFF), skyFlash * 0.65f);
                    plotCell(gx, gy, p.ch, rc, a, emb, false);
                }
            }
            for (int gx = 0; gx < WCOLS; ++gx)
                plotCell(gx, WROWS - 1, (gx % 4 == 0) ? (uint32_t)'~' : (uint32_t)'_', lerp(rgb(0x284B70), rgb(0xB8E4FF), skyFlash * 0.55f), 0.55f, emb, false);
            for (const auto& rp : ripples) {
                float u = rp.age / rp.maxAge; int ix = (int)std::lround(rp.x);
                Color rc = lerp(rgb(0x88E2FF), rgb(0xFFFFFF), skyFlash * 0.5f);
                if (u < 0.35f)      plotCell(ix, WROWS - 1, 'v', rc, 0.90f, emb, false);
                else if (u < 0.70f) plotCell(ix, WROWS - 1, 'o', rc, 0.82f, emb, false);
                else { plotCell(ix - 1, WROWS - 1, '(', rc, 0.55f, emb, false); plotCell(ix + 1, WROWS - 1, ')', rc, 0.55f, emb, false); }
            }
            float drift = std::sin(util::phase(now, 0.65)) * 1.4f;
            drawSculptedCloud(3.f - drift * 0.5f, 0.f, false, rgb(0x4D6788), rgb(0x2B405A), rgb(0x1E2F46), 0.75f, emb, skyFlash * 0.6f);
            drawSculptedCloud(21.f + drift * 0.5f, 0.f, false, rgb(0x4D6788), rgb(0x2B405A), rgb(0x1E2F46), 0.75f, emb, skyFlash * 0.6f);
            drawSculptedCloud(6.5f + drift, 0.2f, true, rgb(0x9AB4D2), rgb(0x526D90), rgb(0x324B6B), 0.96f, emb, skyFlash);
            if (skyFlash > 0.08f) {
                for (const auto& seg : boltSegs) {
                    Color core = seg.mainTrunk ? lerp(rgb(0xFFBE38), rgb(0xFFFFFF), skyFlash) : lerp(rgb(0xFFA628), rgb(0xFFF2BC), skyFlash * 0.85f);
                    plotCell(seg.x, seg.y, seg.ch, core, clampf(skyFlash * (seg.mainTrunk ? 1.25f : 0.85f), 0.f, 1.f), emb, false);
                    if (seg.mainTrunk && skyFlash > 0.55f) {
                        plotCell(seg.x - 1, seg.y, 0x00B7u, rgb(0xFFE498), skyFlash * 0.55f, emb, false);
                        plotCell(seg.x + 1, seg.y, 0x00B7u, rgb(0x88E2FF), skyFlash * 0.45f, emb, false);
                    }
                }
                if (!boltSegs.empty()) {
                    int gx = boltSegs.back().x;
                    plotCell(gx, WROWS - 1, '*', rgb(0xFFFFFF), skyFlash, emb, false);
                    plotCell(gx - 1, WROWS - 1, '~', rgb(0xFFE082), skyFlash * 0.85f, emb, false);
                    plotCell(gx + 1, WROWS - 1, '~', rgb(0xFFE082), skyFlash * 0.85f, emb, false);
                }
            }
        } else if (mode == WxKind::SunnyDay) {
            const float cx = 17.5f, cy = 5.0f, rot = util::phase(now, 0.55);
            const float pulse = 0.5f + 0.5f * std::sin(util::phase(now, 3.0)), outerR = 5.6f + sunFlare * 3.4f;
            for (int i = 0; i < 12; ++i) {
                float mx = util::phase(now, 0.4 + (i % 3) * 0.25, (double)(hashU((unsigned)i, 7u, 1u) % WCOLS), (double)WCOLS);
                int my = 1 + (int)(hashU((unsigned)i, 19u, 2u) % (WROWS - 3));
                plotCell((int)mx, my, 0x00B7u, rgb(0xFFCA72), 0.30f + 0.35f * std::sin(util::phase(now, 2.2, i * 1.4)), emb, true);
            }
            for (int gy = 0; gy < WROWS - 1; ++gy) {
                for (int gx = 0; gx < WCOLS; ++gx) {
                    float dx = (gx - cx) * 0.66f, dy = (gy - cy), dist = std::hypot(dx, dy);
                    if (dist < 2.45f) {
                        float k = 1.f - dist / 2.45f;
                        uint32_t ch0 = (k > 0.66f) ? '@' : ((k > 0.36f) ? '#' : ((k > 0.16f) ? '%' : '*'));
                        plotCell(gx, gy, ch0, lerp(rgb(0xFF8C1A), rgb(0xFFF9D8), k), 0.98f, emb, true);
                    } else if (dist < outerR) {
                        float ang = std::atan2(dy, dx);
                        int rayIdx = (int)std::floor((ang + PI_F) / (PI_F / 6.f));
                        float rayWave = std::cos((ang - rot) * 6.f);
                        float altPulse = (rayIdx & 1) ? pulse : (1.f - pulse);
                        float reach = 4.4f + altPulse * 1.3f + sunFlare * 3.0f, toward = 0.f;
                        if (hov) {
                            float pAng = std::atan2(ly - cy, (lx - cx) * 0.66f);
                            toward = std::max(0.f, std::cos(ang - pAng)) * sunFlare * 0.45f;
                            reach += toward * 4.5f;
                        }
                        if (dist < reach && (rayWave + toward) > 0.56f) {
                            float fade = clampf(1.f - (dist - 2.45f) / std::max(1.f, reach - 2.45f), 0.f, 1.f);
                            float aDeg = std::fmod(std::fabs(ang * 180.f / PI_F), 180.f);
                            uint32_t rch = (aDeg < 20.f || aDeg > 160.f) ? '-' : ((aDeg > 70.f && aDeg < 110.f) ? '|' : ((dx * dy > 0.f) ? '\\' : '/'));
                            if (fade < 0.30f) rch = (fade < 0.14f) ? 0x00B7u : ':';
                            else if (sunFlare > 0.4f && fade > 0.72f) rch = '*';
                            plotCell(gx, gy, rch, lerp(rgb(0xE87A14), rgb(0xFFEC9E), fade), clampf(0.32f + fade * 0.68f, 0.f, 1.f), emb, true);
                        }
                    }
                }
            }
            const float sunShimPh = util::phase(now, 3.6);
            for (int gx = 4; gx < WCOLS - 4; ++gx) {
                float gl = clampf(1.f - std::fabs((float)gx - cx) / 13.f, 0.f, 1.f);
                float sh = 0.5f + 0.5f * std::sin(sunShimPh + gx * 0.7f);
                uint32_t wch = (gl * sh > 0.65f) ? '=' : ((gl * sh > 0.32f) ? '~' : '-');
                plotCell(gx, WROWS - 1, wch, lerp(rgb(0x704820), rgb(0xFFD270), gl * sh), 0.35f + gl * 0.55f, emb, true);
            }
        } else if (mode == WxKind::HeavyRain || mode == WxKind::LightDrizzle || mode == WxKind::RainShowers) {
            const bool drizzle = (mode == WxKind::LightDrizzle);
            const bool showers = (mode == WxKind::RainShowers);
            if (showers) {
                // Warm golden sunbreak peeking from the upper-right sky behind broken shower clouds!
                const float sx = 28.f, sy = 2.0f, sRot = util::phase(now, 0.6);
                for (int gy = 0; gy < 6; ++gy) {
                    for (int gx = 20; gx < WCOLS; ++gx) {
                        float d = std::hypot((gx - sx) * 0.68f, (gy - sy));
                        if (d < 2.0f) plotCell(gx, gy, d < 1.0f ? '@' : '#', rgb(0xFFE088), 0.86f, emb, true);
                        else if (d < 4.0f + sunFlare * 1.8f && std::cos((std::atan2((float)gy - sy, (gx - sx) * 0.68f) - sRot) * 6.f) > 0.55f)
                            plotCell(gx, gy, 0x00B7u, rgb(0xFFC45C), 0.55f, emb, true);
                    }
                }
            }
            for (auto& p : drops) {
                p.x += p.vx * dt; p.y += p.vy * dt;
                if (hov) {
                    float dx = p.x - lx, dy = p.y - ly, d = std::hypot(dx, dy);
                    if (d < 6.0f && d > 0.1f) {
                        float push = (1.f - d / 6.0f) * (drizzle ? 18.f : 28.f);
                        p.x += (dx / d) * push * dt; p.y += (dy / d) * push * 0.40f * dt;
                    }
                }
                if (p.y >= WROWS - 0.8f || p.x < 0.f || p.x >= WCOLS) {
                    if (p.depth >= 1 && p.y >= WROWS - 0.8f && ripples.size() < 16)
                        ripples.push_back({clampf(p.x, 1.f, (float)WCOLS - 2.f), 0.f, drizzle ? 0.44f : 0.36f});
                    p.x = 2.f + rand01() * (WCOLS - 3.f); p.y = 3.0f + rand01() * 1.2f;
                }
                int gx = (int)std::floor(p.x), gy = (int)std::floor(p.y);
                if (gy >= 3 && gy < WROWS - 1) {
                    bool nearCur = (hov && std::hypot(p.x - lx, p.y - ly) < 6.2f);
                    uint32_t rch = nearCur ? (uint32_t)(drizzle ? '+' : '*') : p.ch;
                    float a = (p.depth == 0) ? 0.36f : ((p.depth == 1) ? 0.64f : (drizzle ? 0.82f : 0.94f));
                    Color rc = nearCur ? rgb(0xC6F2FF) : ((p.depth == 2) ? rgb(drizzle ? 0x7ED8FA : (showers ? 0x6AD8FF : 0x52D0FF)) : rgb(0x368CC8));
                    plotCell(gx, gy, rch, rc, a, emb, false);
                }
            }
            for (int gx = 0; gx < WCOLS; ++gx)
                plotCell(gx, WROWS - 1, (gx % 3 == 0) ? (uint32_t)'~' : (uint32_t)'_', rgb(0x28547A), 0.56f, emb, false);
            for (const auto& rp : ripples) {
                float u = rp.age / rp.maxAge; int ix = (int)std::lround(rp.x);
                Color rc = rgb(0x88E4FF);
                if (u < 0.32f)      plotCell(ix, WROWS - 1, drizzle ? 0x00B7u : 'v', rc, 0.88f, emb, false);
                else if (u < 0.68f) plotCell(ix, WROWS - 1, 'o', rc, 0.78f, emb, false);
                else { plotCell(ix - 1, WROWS - 1, '(', rc, 0.52f, emb, false); plotCell(ix + 1, WROWS - 1, ')', rc, 0.52f, emb, false); }
            }
            float drift = std::sin(util::phase(now, 0.55)) * 1.8f;
            if (!drizzle && !showers) {
                drawSculptedCloud(2.f - drift * 0.4f, 0.f, false, rgb(0x7DA2C6), rgb(0x426182), rgb(0x2C4562), 0.72f, emb);
                drawSculptedCloud(22.f + drift * 0.4f, 0.f, false, rgb(0x7DA2C6), rgb(0x426182), rgb(0x2C4562), 0.72f, emb);
            }
            drawSculptedCloud(showers ? (3.5f + drift) : (6.5f + drift), 0.f, true,
                              drizzle ? rgb(0xD4E8FA) : (showers ? rgb(0xD8ECFF) : rgb(0xCBE2F8)),
                              rgb(0x6D94BA), rgb(0x45678A), 0.94f, emb);
        } else if (mode == WxKind::Sleet) {
            // Freezing mix: slanted translucent rain streaks + bright tumbling ice pellets
            for (auto& p : drops) {
                const bool pellet = (p.life > 0.5f);
                p.x += p.vx * dt; p.y += p.vy * dt;
                if (hov) {
                    float dx = p.x - lx, dy = p.y - ly, d = std::hypot(dx, dy);
                    if (d < 6.2f && d > 0.1f) {
                        float push = (1.f - d / 6.2f) * 26.f;
                        p.x += (dx / d) * push * dt; p.y += (dy / d) * push * 0.45f * dt;
                    }
                }
                if (p.y >= WROWS - 0.8f || p.x < 0.f || p.x >= WCOLS) {
                    if (p.y >= WROWS - 0.8f && ripples.size() < 14)
                        ripples.push_back({clampf(p.x, 1.f, (float)WCOLS - 2.f), 0.f, 0.30f});
                    p.x = 2.f + rand01() * (WCOLS - 3.f); p.y = 3.0f + rand01() * 1.0f;
                }
                int gx = (int)std::floor(p.x), gy = (int)std::floor(p.y);
                if (gy >= 3 && gy < WROWS - 1) {
                    Color c = pellet ? rgb(0xE8FAFF) : rgb(0x62C8F8);
                    float a = (p.depth == 0) ? 0.44f : ((p.depth == 1) ? 0.72f : 0.95f);
                    plotCell(gx, gy, p.ch, c, a, emb, false);
                }
            }
            for (int gx = 0; gx < WCOLS; ++gx)
                plotCell(gx, WROWS - 1, (gx % 5 == 0) ? (uint32_t)'*' : ((gx % 2 == 0) ? (uint32_t)'_' : (uint32_t)'~'), rgb(0x6BA4C8), 0.62f, emb, false);
            for (const auto& rp : ripples) {
                float u = rp.age / rp.maxAge; int ix = (int)std::lround(rp.x);
                plotCell(ix, WROWS - 1, u < 0.5f ? '*' : '+', rgb(0xD8F8FF), (1.f - u) * 0.92f, emb, false);
            }
            float drift = std::sin(util::phase(now, 0.65)) * 1.6f;
            drawSculptedCloud(6.0f + drift, 0.f, true, rgb(0xD2EAFA), rgb(0x769EC2), rgb(0x4A6D90), 0.95f, emb);
        } else if (mode == WxKind::Hail) {
            // Glacier-bright faceted hailstones with real parabolic ground bounces and ice shard sparks!
            for (auto& p : drops) {
                if (p.life > 0.f) {
                    // Bouncing phase (gravity pulls stone back down after hopping up!)
                    p.x += p.vx * dt;
                    p.vy += 32.f * dt;
                    p.y += p.vy * dt;
                    p.life -= dt;
                    if (p.y >= WROWS - 0.8f || p.life <= 0.f) {
                        p.life = 0.f;
                        p.x = 3.f + rand01() * (WCOLS - 5.f);
                        p.y = 2.8f + rand01() * 1.0f;
                        p.vx = -2.2f - p.depth * 0.6f;
                        p.vy = 11.5f + p.depth * 4.2f;
                    }
                } else {
                    p.x += p.vx * dt;
                    p.y += p.vy * dt;
                    if (hov) {
                        float dx = p.x - lx, dy = p.y - ly, d = std::hypot(dx, dy);
                        if (d < 6.4f && d > 0.1f) {
                            float f = (1.f - d / 6.4f) * 34.f;
                            p.x += (dx / d) * f * dt; p.y += (dy / d) * f * 0.45f * dt;
                        }
                    }
                    if (p.y >= WROWS - 1.0f) {
                        p.y = WROWS - 1.1f;
                        p.vy = -(7.5f + rand01() * 4.5f);
                        p.vx = (rand01() - 0.5f) * 11.f;
                        p.life = 0.48f;
                        if (ripples.size() < 16) ripples.push_back({clampf(p.x, 1.f, (float)WCOLS - 2.f), 0.f, 0.28f});
                    } else if (p.x < 0.f || p.x >= WCOLS) {
                        p.x = 3.f + rand01() * (WCOLS - 5.f); p.y = 2.8f;
                    }
                }
                int gx = (int)std::floor(p.x), gy = clampi((int)std::floor(p.y), 0, WROWS - 1);
                if (gy >= 3 && gy < WROWS - 1) {
                    Color hc = (p.life > 0.f) ? rgb(0xFFFFFF) : ((p.depth == 2) ? rgb(0xDDF8FF) : rgb(0x88D4F6));
                    plotCell(gx, gy, (p.life > 0.f) ? (uint32_t)'*' : p.ch, hc, (p.depth == 0) ? 0.55f : 0.96f, emb, false);
                }
            }
            for (int gx = 0; gx < WCOLS; ++gx)
                plotCell(gx, WROWS - 1, (gx % 3 == 0) ? (uint32_t)'-' : (uint32_t)'_', rgb(0x467092), 0.60f, emb, false);
            for (const auto& rp : ripples) {
                float u = rp.age / rp.maxAge; int ix = (int)std::lround(rp.x);
                plotCell(ix, WROWS - 1, '*', rgb(0xFFFFFF), (1.f - u), emb, false);
                if (u > 0.25f) {
                    plotCell(ix - 1, WROWS - 2, 0x00B7u, rgb(0xB8F0FF), (1.f - u) * 0.85f, emb, false);
                    plotCell(ix + 1, WROWS - 2, 0x00B7u, rgb(0xB8F0FF), (1.f - u) * 0.85f, emb, false);
                }
            }
            float drift = std::sin(util::phase(now, 0.7)) * 1.4f;
            drawSculptedCloud(2.5f - drift * 0.4f, 0.f, false, rgb(0x7498BA), rgb(0x3B5978), rgb(0x253B54), 0.78f, emb);
            drawSculptedCloud(21.5f + drift * 0.4f, 0.f, false, rgb(0x7498BA), rgb(0x3B5978), rgb(0x253B54), 0.78f, emb);
            drawSculptedCloud(6.5f + drift, 0.f, true, rgb(0xB8D8F4), rgb(0x5A7EA0), rgb(0x365270), 0.96f, emb);
        } else if (mode == WxKind::Blizzard) {
            // Driving whiteout horizontal-diagonal snowstorm + curling spindrift ground gusts + hover cyclone!
            for (int ribbon = 0; ribbon < 3; ++ribbon) {
                float ry = 2.5f + ribbon * 3.2f;
                float headX = (float)WCOLS - util::phase(now, 22.0 + ribbon * 5.0, ribbon * 13.0, (double)(WCOLS + 14)) + 4.f;
                const float ribPh = util::phase(now, 6.0, (double)ribbon);
                for (int k = 0; k < 12; ++k) {
                    float px0 = headX + k;
                    if (px0 < 0.f || px0 >= WCOLS) continue;
                    float py0 = ry + std::sin(px0 * 0.30f + ribPh) * 0.75f;
                    float f = 1.f - (float)k / 12.f;
                    plotCell((int)std::lround(px0), clampi((int)std::lround(py0), 0, WROWS - 2),
                             (f > 0.55f) ? '=' : '~', rgb(0xD8F2FF), f * 0.52f, emb, false);
                }
            }
            for (auto& p : drops) {
                p.phase += dt * 5.5f;
                p.x += p.vx * dt;
                p.y += (p.vy + std::sin(p.phase) * 1.8f) * dt;
                if (hov) {
                    float dx = p.x - lx, dy = p.y - ly, d = std::hypot(dx, dy);
                    if (d < 7.2f && d > 0.1f) {
                        float f = (1.f - d / 7.2f) * 30.f;
                        p.x += ((-dy / d) * 0.85f + (dx / d) * 0.35f) * f * dt;
                        p.y += (( dx / d) * 0.85f + (dy / d) * 0.35f) * f * dt;
                    }
                }
                if (p.x < 0.f) { p.x += WCOLS; p.y = 0.8f + rand01() * (WROWS - 2.2f); }
                if (p.y >= WROWS - 0.8f) { p.y = 0.8f + rand01() * 2.0f; p.x = rand01() * WCOLS; }
                int gx = clampi((int)std::floor(p.x), 0, WCOLS - 1), gy = clampi((int)std::floor(p.y), 0, WROWS - 2);
                float a = (p.depth == 0) ? 0.45f : ((p.depth == 1) ? 0.78f : 0.98f);
                plotCell(gx, gy, p.ch, (p.depth == 2) ? rgb(0xFFFFFF) : rgb(0xBCE8FF), a, emb, false);
            }
            const float blizPh = util::phase(now, 7.5);
            for (int gx = 0; gx < WCOLS; ++gx) {
                float driftW = std::sin(gx * 0.38f + blizPh);
                plotCell(gx, WROWS - 1, driftW > 0.3f ? '~' : ((gx % 3 == 0) ? '*' : '='), rgb(0xCFEFFF), 0.78f, emb, true);
            }
        } else if (mode == WxKind::PartlyNight) {
            // Crescent moon + twinkling spectral stars peeking behind drifting nocturnal clouds (hover sweeps clouds aside!)
            for (int i = 0; i < 24; ++i) {
                int sx = (int)(hashU((unsigned)i, 17u, 5u) % (unsigned)WCOLS);
                int sy = (int)(hashU((unsigned)i, 31u, 9u) % (unsigned)(WROWS - 2));
                float tw = 0.30f + 0.70f * std::sin(util::phase(now, 1.4 + (i % 4) * 0.6, i * 1.7));
                uint32_t sch = (tw > 0.82f) ? '*' : ((tw > 0.56f) ? '+' : 0x00B7u);
                plotCell(sx, sy, sch, (i % 3 == 0) ? rgb(0xFFE6A8) : rgb(0x98CEFF), tw * (0.65f + cloudPart * 0.35f), emb, true);
            }
            const float mx0 = 18.0f, my0 = 3.8f;
            for (int gy = 0; gy < WROWS - 1; ++gy) {
                for (int gx = 0; gx < WCOLS; ++gx) {
                    float dOuter = std::hypot((gx - mx0) * 0.68f, (gy - my0));
                    float dCut   = std::hypot((gx - (mx0 + 2.0f)) * 0.68f, (gy - (my0 - 0.50f)));
                    if (dOuter < 3.1f && dCut > 2.3f) {
                        float edge = clampf((3.1f - dOuter) * 0.72f, 0.f, 1.f);
                        uint32_t mch = (edge > 0.62f) ? '@' : ((edge > 0.32f) ? '#' : '(');
                        plotCell(gx, gy, mch, lerp(rgb(0xD8A24A), rgb(0xFFF6D6), edge), 0.96f, emb, true);
                    }
                }
            }
            float drift = std::sin(util::phase(now, 0.62)) * 1.2f, spread = cloudPart * 6.5f;
            drawSculptedCloud(3.5f - spread + drift, 5.4f, true, rgb(0x8EB2D8), rgb(0x476588), rgb(0x2B415C), 0.95f, emb);
            drawSculptedCloud(19.0f + spread - drift * 0.7f, 6.4f, false, rgb(0x7B9EC4), rgb(0x3D5878), rgb(0x253850), 0.92f, emb);
        } else if (mode == WxKind::Overcast) {
            // Brooding multi-tier overcast stratus deck — hovering parts a silvery sky break!
            if (cloudPart > 0.04f) {
                for (int gy = 3; gy < WROWS; ++gy) {
                    float halfW = 2.2f + cloudPart * 5.0f;
                    for (int gx = 0; gx < WCOLS; ++gx) {
                        float d = std::fabs((float)gx - 18.f);
                        if (d < halfW) {
                            float k = (1.f - d / halfW) * cloudPart;
                            plotCell(gx, gy, (k > 0.55f) ? '|' : ((k > 0.28f) ? ':' : 0x00B7u), rgb(0xB8D8F6), k * 0.62f, emb, true);
                        }
                    }
                }
            }
            float d1 = std::sin(util::phase(now, 0.42)) * 2.2f;
            float d2 = std::cos(util::phase(now, 0.35)) * 1.8f;
            float spread = cloudPart * 5.2f;
            drawSculptedCloud(0.5f - spread + d2, 0.2f, true, rgb(0x7C96B2), rgb(0x475E78), rgb(0x2D3F54), 0.88f, emb);
            drawSculptedCloud(13.5f + spread - d2 * 0.8f, 0.5f, true, rgb(0x86A0BC), rgb(0x4E6680), rgb(0x32465C), 0.88f, emb);
            drawSculptedCloud(5.5f - spread * 0.6f + d1, 4.2f, true, rgb(0xA6BED6), rgb(0x647E9A), rgb(0x3E556E), 0.96f, emb);
            drawSculptedCloud(20.5f + spread * 0.7f - d1 * 0.6f, 5.2f, false, rgb(0x9AB4CE), rgb(0x5B7490), rgb(0x384E66), 0.92f, emb);
            for (int gx = 0; gx < WCOLS; ++gx)
                plotCell(gx, WROWS - 1, (gx % 4 == 0) ? (uint32_t)'~' : (uint32_t)'-', rgb(0x354B62), 0.48f, emb, false);
        } else if (mode == WxKind::ClearNight) {
            for (int i = 0; i < 34; ++i) {
                int sx = (int)(hashU((unsigned)i, 11u, 3u) % (unsigned)WCOLS);
                int sy = (int)(hashU((unsigned)i, 29u, 7u) % (unsigned)(WROWS - 1));
                float tw = 0.35f + 0.65f * std::sin(util::phase(now, 1.5 + (i % 5) * 0.55, i * 1.9));
                uint32_t sch = (tw > 0.86f) ? '*' : ((tw > 0.64f) ? '+' : ((tw > 0.44f) ? 0x00B0u : 0x00B7u));
                plotCell(sx, sy, sch, (i % 4 == 0) ? rgb(0xFFE6A8) : rgb(0x98D2FF), tw * 0.88f, emb, true);
            }
            nextAutoMeteor -= dt;
            if (nextAutoMeteor <= 0.f && shooters.size() < 16) {
                shooters.push_back({4.f + rand01() * 14.f, 0.5f + rand01() * 3.f, 16.f + rand01() * 8.f, 5.f + rand01() * 4.f, 0.f, 0.65f, 2, '*'});
                nextAutoMeteor = 2.2f + rand01() * 2.5f;
            }
            if (hov && shooters.size() < 18 && rand01() < dt * 16.f)
                shooters.push_back({lx, ly, (rand01() - 0.3f) * 16.f + 6.f, 3.f + rand01() * 5.f, 0.f, 0.60f, 2, '*'});
            for (size_t i = 0; i < shooters.size(); ) {
                auto& s0 = shooters[i];
                s0.x += s0.vx * dt; s0.y += s0.vy * dt; s0.life -= dt;
                if (s0.life <= 0.f) { shooters[i] = shooters.back(); shooters.pop_back(); continue; }
                float f = clampf(s0.life / 0.60f, 0.f, 1.f);
                plotCell((int)std::lround(s0.x), (int)std::lround(s0.y), '*', rgb(0xFFF8DC), f, emb, false);
                plotCell((int)std::lround(s0.x - s0.vx * 0.045f), (int)std::lround(s0.y - s0.vy * 0.045f), ':', rgb(0x88E2FF), f * 0.78f, emb, false);
                plotCell((int)std::lround(s0.x - s0.vx * 0.090f), (int)std::lround(s0.y - s0.vy * 0.090f), 0x00B7u, rgb(0x5298C8), f * 0.45f, emb, false);
                ++i;
            }
            const float mx0 = 17.5f, my0 = 4.8f;
            for (int gy = 0; gy < WROWS - 1; ++gy) {
                for (int gx = 0; gx < WCOLS; ++gx) {
                    float dOuter = std::hypot((gx - mx0) * 0.66f, (gy - my0));
                    float dCut   = std::hypot((gx - (mx0 + 2.2f)) * 0.66f, (gy - (my0 - 0.55f)));
                    if (dOuter < 3.45f && dCut > 2.55f) {
                        float edge = clampf((3.45f - dOuter) * 0.68f, 0.f, 1.f);
                        uint32_t mch = (edge > 0.65f) ? '@' : ((edge > 0.35f) ? '#' : ((gx < mx0) ? '(' : '+'));
                        plotCell(gx, gy, mch, lerp(rgb(0xE89E38), rgb(0xFFF8DC), edge), 0.97f, emb, true);
                    }
                }
            }
            const float nightShimPh = util::phase(now, 2.4);
            for (int gx = 6; gx < WCOLS - 6; ++gx) {
                float gl = clampf(1.f - std::fabs((float)gx - mx0) / 11.f, 0.f, 1.f);
                float sh = 0.5f + 0.5f * std::sin(nightShimPh + gx * 0.6f);
                uint32_t wch = (gl * sh > 0.62f) ? '=' : ((gl * sh > 0.30f) ? '~' : '-');
                plotCell(gx, WROWS - 1, wch, lerp(rgb(0x28486A), rgb(0xFFE4A4), gl * sh), 0.32f + gl * 0.56f, emb, true);
            }
        } else if (mode == WxKind::Snowfall) {
            for (auto& p : drops) {
                p.phase += dt * (1.8f + p.depth * 0.6f);
                p.x += (std::sin(p.phase) * (1.4f + p.depth * 0.7f) + 0.8f) * dt;
                p.y += p.vy * dt;
                if (hov) {
                    float dx = p.x - lx, dy = p.y - ly, d = std::hypot(dx, dy);
                    if (d < 6.8f && d > 0.1f) {
                        float f = (1.f - d / 6.8f) * 22.f;
                        p.x += ((-dy / d) * 0.75f + (dx / d) * 0.55f) * f * dt;
                        p.y += (( dx / d) * 0.55f + (dy / d) * 0.35f) * f * dt;
                    }
                }
                if (p.y >= WROWS - 1.0f) { p.y = 2.4f + rand01() * 0.8f; p.x = rand01() * WCOLS; }
                if (p.x < 0.f) p.x += WCOLS;
                if (p.x >= WCOLS) p.x -= WCOLS;
                int gx = (int)std::floor(p.x), gy = (int)std::floor(p.y);
                if (gy >= 2 && gy < WROWS - 1) {
                    float a = (p.depth == 0) ? 0.44f : ((p.depth == 1) ? 0.74f : 0.96f);
                    plotCell(gx, gy, p.ch, (p.depth == 2) ? rgb(0xF0FAFF) : rgb(0x9ED8F8), a, emb, false);
                }
            }
            const long long glintTick = (long long)std::floor(now * 3.0);
            for (int gx = 0; gx < WCOLS; ++gx) {
                float bank = 0.5f + 0.5f * std::sin(gx * 0.28f);
                if (bank > 0.58f) plotCell(gx, WROWS - 2, (gx % 5 == 0) ? (uint32_t)'*' : (uint32_t)'~', rgb(0xB8E2FA), 0.55f, emb, true);
                bool glint = ((((glintTick + gx * 7LL) % 13LL) + 13LL) % 13LL) == 0;
                plotCell(gx, WROWS - 1, glint ? (uint32_t)'*' : ((gx % 2 == 0) ? (uint32_t)'_' : (uint32_t)'~'),
                         glint ? rgb(0xFFFFFF) : rgb(0x88C8EE), glint ? 0.92f : 0.68f, emb, true);
            }
            float drift = std::sin(util::phase(now, 0.5)) * 1.5f;
            drawSculptedCloud(6.5f + drift, 0.f, true, rgb(0xE8F6FF), rgb(0x9AC4E2), rgb(0x6B95B8), 0.94f, emb);
        } else if (mode == WxKind::PartlyCloudy) {
            const float sx = 18.0f, sy = 3.8f, rot = util::phase(now, 0.55), rayR = 4.5f + cloudPart * 2.8f;
            const float beamPh = util::phase(now, 3.0);
            for (int gy = 5; gy < WROWS; ++gy) {
                float beamCenter = sx - (gy - sy) * 0.55f, halfW = 1.8f + cloudPart * 3.8f;
                for (int gx = 0; gx < WCOLS; ++gx) {
                    float d = std::fabs((float)gx - beamCenter);
                    if (d < halfW) {
                        float intensity = (1.f - d / halfW) * (0.35f + cloudPart * 0.55f);
                        float sh = 0.7f + 0.3f * std::sin(beamPh - gy * 0.6f + gx * 0.4f);
                        uint32_t bch = (intensity > 0.58f) ? '/' : ((intensity > 0.30f) ? ':' : 0x00B7u);
                        plotCell(gx, gy, bch, rgb(0xFFD678), intensity * sh * 0.78f, emb, true);
                    }
                }
            }
            for (int gy = 0; gy < WROWS - 1; ++gy) {
                for (int gx = 0; gx < WCOLS; ++gx) {
                    float dx = (gx - sx) * 0.68f, dy = (gy - sy), dist = std::hypot(dx, dy);
                    if (dist < 2.2f) plotCell(gx, gy, dist < 1.15f ? '@' : '#', lerp(rgb(0xFF9624), rgb(0xFFF6C8), 1.f - dist / 2.2f), 0.98f, emb, true);
                    else if (dist < rayR && std::cos((std::atan2(dy, dx) - rot) * 8.f) > 0.52f)
                        plotCell(gx, gy, '*', rgb(0xFFCC64), clampf(1.f - (dist - 2.2f) / (rayR - 2.2f), 0.28f, 0.92f), emb, true);
                }
            }
            float drift = std::sin(util::phase(now, 0.7)) * 1.1f, spread = cloudPart * 6.0f;
            drawSculptedCloud(3.5f - spread + drift, 5.2f, true, rgb(0xE2F0FF), rgb(0x88ACC8), rgb(0x527396), 0.96f, emb);
            drawSculptedCloud(19.5f + spread - drift * 0.7f, 6.2f, false, rgb(0xCEE2F6), rgb(0x7496B8), rgb(0x456384), 0.92f, emb);
        } else if (mode == WxKind::FogMist) {
            // Layered undulating translucent fog banks — hovering gently disperses a clear window through the mist!
            for (int i = 0; i < 18; ++i) {
                int sx = (int)(hashU((unsigned)i, 5u, 9u) % (unsigned)WCOLS);
                int sy = (int)(hashU((unsigned)i, 13u, 2u) % (unsigned)WROWS);
                float d = hov ? std::hypot((float)sx - lx, (float)sy - ly) : 99.f;
                if (d < 7.5f) plotCell(sx, sy, (i & 1) ? '*' : '+', rgb(0xFFE6A8), (1.f - d / 7.5f) * 0.92f, emb, false);
            }
            for (int gy = 1; gy < WROWS; ++gy) {
                double speed = (gy % 3 == 0) ? 1.8 : ((gy % 3 == 1) ? -1.2 : 0.9);
                const float rowPh = util::phase(now, speed, gy * 1.15);
                for (int gx = 0; gx < WCOLS; ++gx) {
                    float wave = 0.5f + 0.5f * std::sin((float)gx * 0.28f + rowPh);
                    float dCur = hov ? std::hypot((float)gx - lx, (float)gy - ly) : 99.f;
                    float clearFactor = (dCur < 7.0f) ? clampf(dCur / 7.0f, 0.12f, 1.f) : 1.f;
                    float dens = wave * clearFactor * (0.45f + 0.55f * ((float)gy / (float)WROWS));
                    if (dens < 0.24f) continue;
                    uint32_t fch = (dens > 0.72f) ? '=' : ((dens > 0.50f) ? '~' : ((dens > 0.34f) ? '-' : 0x00B7u));
                    Color fc = lerp(rgb(0x4E6E8E), rgb(0xBDD6EC), dens);
                    plotCell(gx, gy, fch, fc, clampf(dens * 0.90f, 0.f, 0.90f), emb, true);
                }
            }
        } else if (mode == WxKind::WindyGales) {
            // Sweeping aerodynamic ASCII wind ribbons + tumbling motes bending smoothly around hovered cursor!
            for (int stream = 0; stream < 5; ++stream) {
                float baseY = 1.6f + stream * 2.15f;
                double spd = 16.0 + (stream % 3) * 7.0;
                float headX = util::phase(now, spd, stream * 9.5, (double)(WCOLS + 16)) - 8.f;
                const float windPh = util::phase(now, -4.5, (double)stream);
                for (int k = 0; k < 14; ++k) {
                    float px0 = headX - k;
                    if (px0 < 0.f || px0 >= WCOLS) continue;
                    float py0 = baseY + std::sin(px0 * 0.26f + windPh) * 0.85f;
                    if (hov) {
                        float dx = px0 - lx, dy = py0 - ly, d = std::hypot(dx, dy);
                        if (d < 6.5f) py0 += ((dy >= 0.f ? 1.f : -1.f) * (1.f - d / 6.5f) * 2.4f);
                    }
                    int gx = (int)std::lround(px0), gy = clampi((int)std::lround(py0), 0, WROWS - 1);
                    float f = 1.f - (float)k / 14.f;
                    uint32_t wch = (k == 0) ? '>' : ((f > 0.65f) ? '=' : ((f > 0.32f) ? '~' : '-'));
                    Color wc = lerp(rgb(0x308CA8), rgb(0xA6FFF2), f);
                    plotCell(gx, gy, wch, wc, f * 0.92f, emb, false);
                }
            }
            for (auto& p : drops) {
                p.phase += dt * 4.2f;
                p.x += p.vx * dt;
                p.y += std::sin(p.phase) * 2.6f * dt;
                if (hov) {
                    float dx = p.x - lx, dy = p.y - ly, d = std::hypot(dx, dy);
                    if (d < 6.0f && d > 0.1f) p.y += ((dy >= 0.f ? 1.f : -1.f) * (1.f - d / 6.0f) * 16.f * dt);
                }
                if (p.x >= WCOLS) { p.x = -1.f; p.y = 1.f + rand01() * (WROWS - 2.f); }
                int gx = (int)std::floor(p.x), gy = clampi((int)std::floor(p.y), 0, WROWS - 1);
                plotCell(gx, gy, p.ch, (p.depth == 2) ? rgb(0xFFE6A8) : rgb(0x74E8DA), 0.50f + p.depth * 0.22f, emb, false);
            }
        } else {
            // AURORA BOREALIS — shimmering vertical emerald/cyan/violet ASCII curtains above a starry polar ridge!
            for (int i = 0; i < 20; ++i) {
                int sx = (int)(hashU((unsigned)i, 41u, 3u) % (unsigned)WCOLS);
                int sy = (int)(hashU((unsigned)i, 17u, 5u) % (unsigned)(WROWS - 2));
                float tw = 0.30f + 0.55f * std::sin(util::phase(now, 2.0, i * 2.1));
                plotCell(sx, sy, 0x00B7u, rgb(0x98C8F0), tw * 0.65f, emb, false);
            }
            const float aurPh1 = util::phase(now, -1.4);
            const float aurPh2 = util::phase(now, 0.9);
            const float aurShimPh = util::phase(now, 3.8);
            for (int gx = 0; gx < WCOLS; ++gx) {
                float u = (float)gx / (float)WCOLS;
                float curtain = std::sin(u * 9.5f + aurPh1) * 0.55f + std::sin(u * 17.f + aurPh2) * 0.45f;
                float hoverBoost = hov ? clampf(1.f - std::fabs((float)gx - lx) / 7.5f, 0.f, 1.f) : 0.f;
                int topY = clampi((int)std::lround(1.5f + curtain * 1.6f - hoverBoost * 1.2f), 0, 5);
                int botY = clampi((int)std::lround(7.5f + curtain * 1.8f + hoverBoost * 1.2f), 4, WROWS - 2);
                for (int gy = topY; gy <= botY; ++gy) {
                    float vf = (float)(gy - topY) / (float)std::max(1, botY - topY);
                    float env = std::sin(vf * PI_F);
                    float shimmer = 0.55f + 0.45f * std::sin(aurShimPh + gx * 0.55f - gy * 0.45f);
                    float a = clampf(env * shimmer * (0.72f + hoverBoost * 0.42f), 0.f, 1.f);
                    Color ac = (vf < 0.35f)
                        ? lerp(rgb(0xA45BFF), rgb(0x46D4FF), vf / 0.35f)
                        : lerp(rgb(0x46D4FF), rgb(0x42F5B4), (vf - 0.35f) / 0.65f);
                    uint32_t ach = (a > 0.78f) ? '|' : ((a > 0.54f) ? '!' : ((a > 0.32f) ? ':' : 0x00B7u));
                    plotCell(gx, gy, ach, ac, a, emb, true);
                }
                // Dark starry polar ridge silhouette on bottom row
                float ridge = 0.5f + 0.5f * std::sin(gx * 0.35f + 1.2f);
                plotCell(gx, WROWS - 1, ridge > 0.55f ? '^' : '_', rgb(0x1E3A54), 0.85f, emb, false);
            }
        }

        if (g.updateBitmap(bmp, px.data(), bw, bh))
            g.drawBitmapRect(bmp, dx0, dy0, dw, dh, op);
        g.popClip();
    }
};

} // namespace ascii_fx
} // namespace app
