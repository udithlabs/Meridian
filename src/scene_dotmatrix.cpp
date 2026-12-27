// Meridian Seasonal New Year Tab (themes/newyear -> Kind::DotMatrix):
//   - Unified hard-edged architectural Obsidian & Gold design sharing scene_ascii_engine.h
//   - Typographic ASCII countdown numerals (DD : HH : MM : SS) + Jan 1 celebration & fireworks
//   - LegendaryTech-inspired interactive hover wake on countdown digits + ASCII sharks ocean backdrop
//   - Non-reactive ASCII Live Clock + 19x19 pixel-art analog dial + 48-segment vertical Year Progress meter
//   - Real astronomical Day (orange) & Night (blue) solar terminator + Current Midnight (00:00) meridian line
//   - Expanded Global Map with all 11 remade 192x60 255-color RLE LED landmark artworks & VK_ESCAPE collapse
#include "scene_ascii_engine.h"
#include "scene_dotmatrix_art.h"

namespace app {
namespace {

using namespace gfx;
using namespace ascii_fx;

static bool isLeapYear(int y) { return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0); }

static std::string fmtTMinus(double remSec) {
    long long secs = std::max(0LL, (long long)std::floor(remSec));
    long long d = secs / 86400, h = (secs % 86400) / 3600, m = (secs % 3600) / 60, sc = secs % 60;
    if (d > 0) return util::fmt("%lldD %02lld:%02lld:%02lld", d, h, m, sc);
    return util::fmt("%02lld:%02lld:%02lld", h, m, sc);
}

static std::string fmtTzShort(int tzSec) {
    char sg = tzSec < 0 ? '-' : '+';
    int ab = std::abs(tzSec);
    if (ab % 3600) return util::fmt("UTC%c%d:%02d", sg, ab / 3600, (ab % 3600) / 60);
    return util::fmt("UTC%c%d", sg, ab / 3600);
}

static int autoSpotlightCountry(double now, int targetYear, const GlobalSolarInfo& solar) {
    double jan1Utc = astro::daysFromCivil(targetYear, 1, 1) * 86400.0;
    if (solar.isRollout || solar.allReached) {
        int latest = 0;
        for (int i = 0; i < dm_art::COUNTRY_COUNT; ++i)
            if (now + landmarkCountryLiveTzSec(i, now) >= jan1Utc) latest = i;
        return latest;
    }
    int best = 5; double bestSince = 1e9;
    for (int i = 0; i < dm_art::COUNTRY_COUNT; ++i) {
        double lm = std::fmod(now + landmarkCountryLiveTzSec(i, now), 86400.0);
        if (lm < 0.0) lm += 86400.0;
        if (lm < bestSince) { bestSince = lm; best = i; }
    }
    return best;
}

// Reusable 192x60 high-resolution LED Landmark artwork sub-display cache (shared by New Year & ASCII tabs)
struct LandmarkBitmapCache {
    Bitmap artBmp;
    int artCols = 0, artRows = 0, artCp = 0, artW = 0, artH = 0;
    std::vector<uint8_t> artPx;
    std::vector<float> artDiodeA, artDiodeCore;
    dm_art::ArtGrid artGrid;
    float artBlurTmpR[dm_art::ART_BUF_N]{}, artBlurTmpG[dm_art::ART_BUF_N]{}, artBlurTmpB[dm_art::ART_BUF_N]{};
    float artBlurOutR[dm_art::ART_BUF_N]{}, artBlurOutG[dm_art::ART_BUF_N]{}, artBlurOutB[dm_art::ART_BUF_N]{};

    void release(Gfx& g) {
        g.freeBitmap(artBmp);
        artCols = artRows = artCp = artW = artH = 0;
    }

    void draw(Gfx& g, float x, float y, float w, float h, int countryIdx, double now, bool celebrate, float emb, float op) {
        const int AH = dm_art::ART_H;
        const int AW = std::max(96, std::min(dm_art::ART_MAX_W, (int)std::lround((double)AH * w / std::max(1.0f, h))));
        const int cp = std::max(4, std::min(8, (int)std::lround(std::max(4.0, (double)h / AH * 1.45))));
        const int bw = AW * cp, bh = AH * cp;
        if (artCols != AW || artRows != AH || artCp != cp) {
            g.freeBitmap(artBmp);
            artCols = AW; artRows = AH; artCp = cp; artW = bw; artH = bh;
            artPx.assign((size_t)bw * bh * 4u, 0);
            artDiodeA.assign((size_t)cp * cp, 0); artDiodeCore.assign((size_t)cp * cp, 0);
            float half = (cp - 1) * 0.5f, rOut = cp * 0.41f, rCore = cp * 0.22f;
            for (int py = 0; py < cp; ++py) for (int px = 0; px < cp; ++px) {
                float d = std::hypot(px - half, py - half);
                artDiodeA[(size_t)py * cp + px] = clampf((rOut + 0.55f - d) / 1.05f, 0.f, 1.f);
                float c0 = clampf((rCore + 0.45f - d) / (rCore + 0.45f), 0.f, 1.f);
                artDiodeCore[(size_t)py * cp + px] = c0 * c0;
            }
            artBmp = g.makeBitmap(artPx.data(), bw, bh);
        }
        dm_art::renderLandmarkDotMatrix(countryIdx, now, artGrid, celebrate, AW, AH);
        static const float K[3] = {0.46f, 0.20f, 0.07f};
        for (int gy = 0; gy < AH; ++gy) {
            int base = gy * AW;
            for (int gx = 0; gx < AW; ++gx) {
                float sr = artGrid.r[base + gx] * K[0], sg = artGrid.g[base + gx] * K[0], sb = artGrid.b[base + gx] * K[0];
                for (int k = 1; k <= 2; ++k) {
                    int xl = gx - k >= 0 ? gx - k : 0, xr = gx + k < AW ? gx + k : AW - 1;
                    sr += (artGrid.r[base + xl] + artGrid.r[base + xr]) * K[k];
                    sg += (artGrid.g[base + xl] + artGrid.g[base + xr]) * K[k];
                    sb += (artGrid.b[base + xl] + artGrid.b[base + xr]) * K[k];
                }
                artBlurTmpR[base + gx] = sr; artBlurTmpG[base + gx] = sg; artBlurTmpB[base + gx] = sb;
            }
        }
        for (int gy = 0; gy < AH; ++gy) {
            int base = gy * AW;
            for (int gx = 0; gx < AW; ++gx) {
                float sr = artBlurTmpR[base + gx] * K[0], sg = artBlurTmpG[base + gx] * K[0], sb = artBlurTmpB[base + gx] * K[0];
                for (int k = 1; k <= 2; ++k) {
                    int yu = (gy - k >= 0 ? gy - k : 0) * AW, yd = (gy + k < AH ? gy + k : AH - 1) * AW;
                    sr += (artBlurTmpR[yu + gx] + artBlurTmpR[yd + gx]) * K[k];
                    sg += (artBlurTmpG[yu + gx] + artBlurTmpG[yd + gx]) * K[k];
                    sb += (artBlurTmpB[yu + gx] + artBlurTmpB[yd + gx]) * K[k];
                }
                artBlurOutR[base + gx] = sr * 0.25f; artBlurOutG[base + gx] = sg * 0.25f; artBlurOutB[base + gx] = sb * 0.25f;
            }
        }
        for (int gy = 0; gy < AH; ++gy) {
            int rb = gy * AW;
            for (int gx = 0; gx < AW; ++gx) {
                int i = rb + gx;
                float lr = artGrid.r[i], lg = artGrid.g[i], lb = artGrid.b[i];
                float br0 = artBlurOutR[i], bg0 = artBlurOutG[i], bb0 = artBlurOutB[i];
                float peak = std::max({lr, lg, lb});
                float tr = clampf(lr / (0.84f + lr * 0.20f), 0.f, 1.f);
                float tg = clampf(lg / (0.84f + lg * 0.20f), 0.f, 1.f);
                float tb = clampf(lb / (0.84f + lb * 0.20f), 0.f, 1.f);
                float gain = clampf(peak * 1.40f, 0.f, 1.f);
                float hot = clampf((peak - 0.72f) * 0.36f, 0.f, 0.26f);
                for (int py = 0; py < cp; ++py) {
                    uint8_t* dst = &artPx[((size_t)(gy * cp + py) * bw + gx * cp) * 4u];
                    size_t mRow = (size_t)py * cp;
                    for (int px = 0; px < cp; ++px) {
                        float da = artDiodeA[mRow + px], dc = artDiodeCore[mRow + px] * hot;
                        float cr = 0.007f + (0.022f - 0.007f) * da + br0 * 0.52f;
                        float cg = 0.011f + (0.036f - 0.011f) * da + bg0 * 0.52f;
                        float cb = 0.020f + (0.064f - 0.020f) * da + bb0 * 0.52f;
                        if (gain > 0.01f && da > 0.01f) {
                            float a = da * gain;
                            cr = cr * (1 - a) + clampf(tr + (1 - tr) * dc, 0.f, 1.f) * a;
                            cg = cg * (1 - a) + clampf(tg + (1 - tg) * dc, 0.f, 1.f) * a;
                            cb = cb * (1 - a) + clampf(tb + (1 - tb) * dc, 0.f, 1.f) * a;
                        }
                        if (emb > 0.01f) {
                            Color ec = emberize(Color{cr, cg, cb, 1.f}, emb);
                            cr = ec.r; cg = ec.g; cb = ec.b;
                        }
                        dst[px * 4 + 0] = toU8(cb); dst[px * 4 + 1] = toU8(cg); dst[px * 4 + 2] = toU8(cr); dst[px * 4 + 3] = 255;
                    }
                }
            }
        }
        if (g.updateBitmap(artBmp, artPx.data(), bw, bh)) {
            float sc = std::max(w / bw, h / bh), dw = bw * sc, dh = bh * sc;
            g.drawBitmapRect(artBmp, x + (w - dw) * 0.5f, y + (h - dh) * 0.5f, dw, dh, op);
        }
    }
};

struct LandmarkTzInfo {
    const char* iso2;
    const char* chipName;
    const char* winTz;
    int fallbackStdSec;
};

static const LandmarkTzInfo LANDMARK_TZ[dm_art::COUNTRY_COUNT] = {
    {"NZ", "NEW ZEALAND", "New Zealand Standard Time", 12 * 3600},
    {"AU", "AUSTRALIA",   "AUS Eastern Standard Time", 10 * 3600},
    {"JP", "JAPAN",       "Tokyo Standard Time",        9 * 3600},
    {"CN", "CHINA",       "China Standard Time",        8 * 3600},
    {"SG", "SINGAPORE",   "Singapore Standard Time",    8 * 3600},
    {"LK", "SRI LANKA",   "Sri Lanka Standard Time",    5 * 3600 + 1800},
    {"AE", "UAE",         "Arabian Standard Time",      4 * 3600},
    {"RU", "RUSSIA",      "Russian Standard Time",      3 * 3600},
    {"FR", "FRANCE",      "Romance Standard Time",      1 * 3600},
    {"GB", "UK",          "GMT Standard Time",          0},
    {"US", "USA",         "Eastern Standard Time",     -5 * 3600},
};

static LandmarkBitmapCache g_asciiLandmarkCache;

struct NewYearState {
    dm_ocean::OceanBackdrop ocean;
    TypoAsciiEngine asciiDigits;
    MiniAsciiClock miniClock;

    // Expanded Global Map deep-obsidian discrete LED board cache
    Bitmap mapPcbBmp, mapBloomBmp, mapLitBmp;
    int mapCols = 0, mapRows = 0, mapCp = 0, mapBw = 0, mapBh = 0;
    float mapEmb = -1.f;
    std::vector<float> mapR, mapG, mapB, mTmpR, mTmpG, mTmpB;
    std::vector<uint8_t> mapBloomPx, mapLitPx;
    std::vector<float> mapDiodeA, mapDiodeCore;

    LandmarkBitmapCache artCache;

    double lastFrameNow = -1e9;
    bool lastMapExpanded = false;
    bool lastUseLocal = true;
    bool lastIsJan1 = false;
    uint32_t lastClickSeq = 0;

    void release(Gfx& g) {
        ocean.release(g);
        asciiDigits.release(g);
        miniClock.release(g);
        g.freeBitmap(mapPcbBmp);
        g.freeBitmap(mapBloomBmp);
        g.freeBitmap(mapLitBmp);
        artCache.release(g);
        mapCols = mapRows = 0;
        mapEmb = -1.f;
        lastFrameNow = -1e9;
    }

    void ensureMapBoard(Gfx& g, int vw, int vh, bool portrait, float emb) {
        int targetCols = portrait ? 114 : 192;
        int cp = std::max(5, std::min(16, (int)std::lround((double)vw / (double)targetCols)));
        int c = std::max(44, (int)std::ceil((double)vw / cp));
        int r = std::max(36, (int)std::ceil((double)vh / cp));
        int bw = c * cp, bh = r * cp;
        if (mapPcbBmp.bmp && mapCols == c && mapRows == r && mapCp == cp && std::fabs(mapEmb - emb) < 0.02f) return;
        g.freeBitmap(mapPcbBmp); g.freeBitmap(mapBloomBmp); g.freeBitmap(mapLitBmp);
        mapCols = c; mapRows = r; mapCp = cp; mapBw = bw; mapBh = bh; mapEmb = emb;
        size_t n = (size_t)c * r;
        mapR.assign(n, 0); mapG.assign(n, 0); mapB.assign(n, 0);
        mTmpR.assign(n, 0); mTmpG.assign(n, 0); mTmpB.assign(n, 0);
        mapBloomPx.assign(n * 4u, 0);
        mapLitPx.assign((size_t)bw * bh * 4u, 0);
        mapDiodeA.assign((size_t)cp * cp, 0); mapDiodeCore.assign((size_t)cp * cp, 0);

        float half = (cp - 1) * 0.5f, rOut = cp * 0.365f, rCore = cp * 0.215f;
        for (int py = 0; py < cp; ++py) for (int px = 0; px < cp; ++px) {
            float d = std::hypot(px - half, py - half);
            mapDiodeA[(size_t)py * cp + px] = clampf((rOut + 0.65f - d) / 1.15f, 0.f, 1.f);
            float c0 = clampf((rCore + 0.55f - d) / (rCore + 0.55f), 0.f, 1.f);
            mapDiodeCore[(size_t)py * cp + px] = c0 * c0;
        }
        std::vector<uint8_t> pcb((size_t)bw * bh * 4u, 0);
        std::vector<float> tr((size_t)cp * cp), tg((size_t)cp * cp), tb((size_t)cp * cp);
        float bezelR = cp * 0.42f, lensR = cp * 0.33f;
        for (int py = 0; py < cp; ++py) for (int px = 0; px < cp; ++px) {
            float d = std::hypot(px - half, py - half);
            float inB = clampf(bezelR + 0.5f - d, 0.f, 1.f);
            float inL = clampf(lensR + 0.5f - d, 0.f, 1.f);
            Color c0 = emberize(Color{
                0.014f * (1.f - inB * 0.3f) + (0.042f - 0.010f) * inL,
                0.022f * (1.f - inB * 0.3f) + (0.064f - 0.015f) * inL,
                0.038f * (1.f - inB * 0.3f) + (0.104f - 0.026f) * inL, 1.f}, emb);
            tr[(size_t)py * cp + px] = c0.r;
            tg[(size_t)py * cp + px] = c0.g;
            tb[(size_t)py * cp + px] = c0.b;
        }
        for (int gy = 0; gy < r; ++gy) {
            float ny = (gy - r * 0.5f) * (2.f / r);
            for (int gx = 0; gx < c; ++gx) {
                float nx = (gx - c * 0.5f) * (2.f / c);
                float vig = clampf(1.04f - 0.28f * (nx * nx * 0.65f + ny * ny * 0.85f), 0.60f, 1.f);
                for (int py = 0; py < cp; ++py) {
                    uint8_t* dst = &pcb[((size_t)(gy * cp + py) * bw + gx * cp) * 4u];
                    for (int px = 0; px < cp; ++px) {
                        size_t ti = (size_t)py * cp + px;
                        dst[px * 4 + 0] = toU8(tb[ti] * vig);
                        dst[px * 4 + 1] = toU8(tg[ti] * vig);
                        dst[px * 4 + 2] = toU8(tr[ti] * vig);
                        dst[px * 4 + 3] = 255;
                    }
                }
            }
        }
        mapPcbBmp = g.makeBitmap(pcb.data(), bw, bh);
        mapBloomBmp = g.makeBitmap(mapBloomPx.data(), c, r);
        mapLitBmp = g.makeBitmap(mapLitPx.data(), bw, bh);
    }

    void drawLandmarkPanel(Gfx& g, float x, float y, float w, float h, int countryIdx, double now, bool celebrate, float emb, float op) {
        artCache.draw(g, x, y, w, h, countryIdx, now, celebrate, emb, op);
    }
};

static NewYearState g_dm;

void drawSegmentedTzBar(Ctx& c, float y, float barH, const HudTokens& T, const MoodPalette& MP,
                        int targetYear, bool useLocal, bool uiActive, float emb, float op) {
    Gfx& g = c.g; App& a = c.a; const float W = c.W, s = c.s;
    const float fs = clampf(11.2f * s, 8.8f, 13.f);
    std::wstring leftTxt = Ws(util::fmt("01.01.%04d 00:00", targetYear));
    const float leftW = g.textWidth(F_MONO_M, fs, leftTxt, 0.06f);
    const float segW = clampf(104.f * s, 78.f, 118.f);
    const float padL = clampf(14.f * s, 9.f, 16.f);
    const float barW = padL + leftW + 12.f * s + segW + 6.f * s;
    const float barX = (W - barW) * 0.5f;
    auto hov = [&](float x0, float y0, float w0, float h0) {
        return uiActive && a.mouseInside && a.mouseX >= x0 && a.mouseX < x0 + w0 && a.mouseY >= y0 && a.mouseY < y0 + h0;
    };

    drawHardCard(g, barX, y, barW, barH, T, false, hov(barX, y, barW, barH), op);
    const float cy = y + barH * 0.5f;
    g.text(F_MONO_M, fs, barX + padL, cy + g.capHeight(F_MONO_M, fs) * 0.5f, leftTxt, withA(T.pearlInk, 0.92f * op), Align::Left, 0.06f);

    const float sx = barX + padL + leftW + 10.f * s;
    const float sy = y + 4.f * s, sh = barH - 8.f * s;
    g.fillRect(sx, sy, segW, sh, mulA(emberize(rgb(0x03060C, 0.96f), emb), op));
    g.strokeRoundRect(sx, sy, segW, sh, 0.f, withA(T.graphInk, 0.60f * op), 1.f);
    const float halfW = segW * 0.5f;
    const bool hovUtc = hov(sx, sy, halfW, sh), hovLoc = hov(sx + halfW, sy, halfW, sh);
    const float ax = useLocal ? (sx + halfW + 1.f) : (sx + 1.f);
    g.fillRect(ax, sy + 1.f, halfW - 2.f, sh - 2.f, withA(MP.secondaryAccent, 0.24f * op));
    g.strokeRoundRect(ax, sy + 1.f, halfW - 2.f, sh - 2.f, 0.f, withA(MP.secondaryAccent, 0.80f * op), 1.f);
    g.line(sx + halfW, sy + 2.f, sx + halfW, sy + sh - 2.f, withA(T.graphInk, 0.45f * op), 1.f, false);
    const float sfs = clampf(9.8f * s, 8.f, 11.2f);
    const float scap = g.capHeight(F_MONO_M, sfs);
    g.text(F_MONO_M, sfs, sx + halfW * 0.5f, cy + scap * 0.5f, L"UTC",
           withA((!useLocal || hovUtc) ? MP.secondaryBright : T.slateInk, 0.96f * op), Align::Center, 0.08f);
    g.text(F_MONO_M, sfs, sx + halfW * 1.5f, cy + scap * 0.5f, L"LOCAL",
           withA((useLocal || hovLoc) ? MP.secondaryBright : T.slateInk, 0.96f * op), Align::Center, 0.08f);

    if (uiActive) {
        App* ap = &a;
        a.addAction(barX, y, sx - barX, barH, [ap, useLocal] {
            ap->packState["newyear/local"] = {useLocal ? 0.0 : 1.0, ap->now};
        }, 0);
        a.addAction(sx, y, halfW, barH, [ap] {
            ap->packState["newyear/local"] = {0.0, ap->now};
        }, 0);
        a.addAction(sx + halfW, y, halfW + 6.f * s, barH, [ap] {
            ap->packState["newyear/local"] = {1.0, ap->now};
        }, 0);
    }
}

void renderExpandedGlobalMap(NewYearState& dm, Ctx& c, const GlobalSolarInfo& solar, const util::LocalTime& LT,
                             bool useLocal, int activeTzSec, int selIdx, bool pinned, int targetYear, double now, float emb, float op) {
    Gfx& g = c.g; App& a = c.a;
    const float W = c.W, H = c.H, s = c.s;
    const bool portrait = (W < H * 0.95f);
    const bool stackBottom = portrait || (W < 1140.f);
    const HudTokens T = HudTokens::make(emb);
    const MoodPalette MP = getMoodPalette(a.st.asciiMood, emb);
    const bool uiActive = !a.showSettings && !a.showHelp && !a.isSaver;
    auto hov = [&](float x0, float y0, float w0, float h0) {
        return uiActive && a.mouseInside && a.mouseX >= x0 && a.mouseX < x0 + w0 && a.mouseY >= y0 && a.mouseY < y0 + h0;
    };

    dm.ensureMapBoard(g, (int)std::ceil(W), (int)std::ceil(H), portrait, emb);
    std::fill(dm.mapR.begin(), dm.mapR.end(), 0.f);
    std::fill(dm.mapG.begin(), dm.mapG.end(), 0.f);
    std::fill(dm.mapB.begin(), dm.mapB.end(), 0.f);

    const bool isRolloutOrDone = solar.isRollout || solar.allReached;
    const auto itWave = a.packState.find("newyear/wave");
    const bool waveMode = (itWave == a.packState.end()) ? isRolloutOrDone : (itWave->second.first > 0.5);
    const auto itPrev = a.packState.find("newyear/waveprev");
    const bool wavePreview = waveMode && !isRolloutOrDone && (itPrev != a.packState.end() && itPrev->second.first > 0.5);
    const double jan1UtcAll = astro::daysFromCivil(targetYear, 1, 1) * 86400.0;
    double effNow = now;
    if (wavePreview) {
        // 26-second animated New Year's Eve sweep (1s = 1h from Dec 31 10:00 UTC -> Jan 1 12:00 UTC)
        const double elapsed = std::max(0.0, now - itPrev->second.second);
        const double phaseH = std::fmod(elapsed * 1.15, 26.0);
        effNow = (jan1UtcAll - 14.0 * 3600.0) + phaseH * 3600.0;
    }
    const GlobalSolarInfo effSolar = wavePreview ? computeGlobalSolar(effNow, targetYear) : solar;
    const int effSelIdx = (wavePreview && !pinned) ? autoSpotlightCountry(effNow, targetYear, effSolar) : selIdx;

    const int nextIdx = (effSelIdx + 1) % dm_art::COUNTRY_COUNT;
    const int afterIdx = (effSelIdx + 2) % dm_art::COUNTRY_COUNT;
    const auto& selC = dm_art::COUNTRIES[effSelIdx];
    const auto& nxtC = dm_art::COUNTRIES[nextIdx];
    const auto& aftC = dm_art::COUNTRIES[afterIdx];
    const int selTzSec = landmarkCountryLiveTzSec(effSelIdx, effNow);
    const int nxtTzSec = landmarkCountryLiveTzSec(nextIdx, effNow);
    const int aftTzSec = landmarkCountryLiveTzSec(afterIdx, effNow);
    const std::string selTzStr = fmtTzOffset(selTzSec);
    const std::string selTzShort = fmtTzShort(selTzSec);
    const std::string nxtTzStr = fmtTzOffset(nxtTzSec);
    const std::string aftTzStr = fmtTzOffset(aftTzSec);

    if (uiActive) {
        App* ap = &a;
        a.packKeys.push_back({0x1B, [ap] { ap->packState["newyear/map"] = {0.0, ap->now}; }});
        auto stepC = [ap, effSelIdx](int delta) {
            int n = (effSelIdx + delta + dm_art::COUNTRY_COUNT) % dm_art::COUNTRY_COUNT;
            ap->packState["newyear/country"] = {(double)n, ap->now};
        };
        a.packKeys.push_back({0x09, [stepC] { stepC(+1); }}); // Tab
        a.packKeys.push_back({0x26, [stepC] { stepC(-1); }}); // Up
        a.packKeys.push_back({0x28, [stepC] { stepC(+1); }}); // Down
        a.packKeys.push_back({'W', [ap, waveMode] {
            ap->packState["newyear/wave"] = {waveMode ? 0.0 : 1.0, ap->now};
            if (waveMode) ap->packState["newyear/waveprev"] = {0.0, ap->now};
        }});
        if (waveMode && !isRolloutOrDone) {
            a.packKeys.push_back({'V', [ap, wavePreview] {
                ap->packState["newyear/waveprev"] = {wavePreview ? 0.0 : 1.0, ap->now};
            }});
        }
    }

    // Compute exact top & bottom chrome bounds FIRST so the LED world map fits perfectly with zero voids or collisions!
    const float edgeX = clampf(26.f * s, 12.f, 34.f);
    const float topY  = clampf(14.f * s, 10.f, 20.f);
    const float barH  = clampf(32.f * s, 24.f, 36.f);
    const float tzBarY = portrait ? (topY + barH + 6.f * s) : topY;
    const float topZoneEnd = tzBarY + barH;

    const float botMargin = clampf(24.f * s, 14.f, 30.f);
    const float gap = clampf(14.f * s, 10.f, 18.f);
    const float fullW = W - edgeX * 2.f;

    float spotX = edgeX, spotY = 0.f, spotW = fullW, spotH = 0.f;
    float clkX  = edgeX, clkY  = 0.f, clkW  = 0.f,   clkH  = 0.f;
    float nxtX  = edgeX, nxtY  = 0.f, nxtW  = 0.f,   nxtH  = 0.f;
    float dockTopY = 0.f;
    if (!stackBottom) {
        const float cardH = clampf(std::min(H * 0.175f, 166.f * s), 124.f, 178.f);
        const float cardY = H - botMargin - cardH;
        const float sideW = clampf(fullW * 0.215f, 232.f, 396.f * s);
        const float midW  = std::max(360.f, fullW - sideW * 2.f - gap * 2.f);
        clkX  = edgeX; clkY = cardY; clkW = sideW; clkH = cardH;
        spotX = clkX + clkW + gap; spotY = cardY; spotW = midW; spotH = cardH;
        nxtX  = spotX + spotW + gap; nxtY = cardY; nxtW = sideW; nxtH = cardH;
        dockTopY = cardY;
    } else {
        // 2-row responsive dock on square/narrow/portrait windows: Full-width Spotlight + Art on top, Live Clock & Up Next below!
        const float subH = clampf(std::min(H * 0.130f, 128.f * s), 102.f, 134.f);
        const float sH   = clampf(std::min(H * 0.155f, 152.f * s), 122.f, 162.f);
        const float subY = H - botMargin - subH;
        const float sY   = subY - gap - sH;
        const float halfW = (fullW - gap) * 0.5f;
        spotX = edgeX; spotY = sY; spotW = fullW; spotH = sH;
        clkX  = edgeX; clkY = subY; clkW = halfW; clkH = subH;
        nxtX  = edgeX + halfW + gap; nxtY = subY; nxtW = halfW; nxtH = subH;
        dockTopY = sY;
    }

    const float cp = (float)dm.mapCp;
    const float mapAreaTop = topZoneEnd + clampf(34.f * s, 26.f, 44.f); // room for frontier badge above map
    const float mapAreaBot = dockTopY - clampf(54.f * s, 44.f, 64.f);   // room for UTC ruler + inline legend & mode switch
    const int availCols = std::max(44, (int)std::floor((W - edgeX * 2.f) / cp));
    const int availRows = std::max(18, (int)std::floor(std::max(100.f, mapAreaBot - mapAreaTop) / cp));
    int mw = std::min(availCols, (int)std::lround(availRows * 2.25f));
    int mh = std::max(18, (int)std::lround(mw / 2.25f));
    if (mh > availRows) { mh = availRows; mw = std::min(availCols, (int)std::lround(mh * 2.25f)); }
    int ox = std::max(1, (dm.mapCols - mw) / 2);
    int oyMin = std::max(1, (int)std::ceil(mapAreaTop / cp));
    int oyMax = std::max(oyMin, (int)std::floor((mapAreaBot - mh * cp) / cp));
    int oy = clampi((int)std::lround(((mapAreaTop + mapAreaBot) * 0.5f - mh * cp * 0.5f) / cp), oyMin, oyMax);
    float mapX0 = ox * cp, mapY0 = oy * cp, mapW = mw * cp, mapH = mh * cp;
    const bool showWaveFrontier = waveMode && effSolar.isRollout;
    const double lineLon = waveMode ? effSolar.waveLonDeg : solar.lonMid;
    const bool drawLineOnGrid = !waveMode || showWaveFrontier;
    int midCol = ox + (int)std::lround((lineLon + 180.0) / 360.0 * mw);

    for (int gy = 0; gy < mh; ++gy) {
        int srcR = std::min(dm_art::WORLD_HD_H - 1, (gy * dm_art::WORLD_HD_H) / mh);
        double cLat = 78.0 - ((gy + 0.5) / (double)mh) * 136.0;
        for (int gx = 0; gx < mw; ++gx) {
            int srcC = std::min(dm_art::WORLD_HD_W - 1, (gx * dm_art::WORLD_HD_W) / mw);
            if (!dm_art::worldLandHD(srcC, srcR)) continue;
            double cLon = -180.0 + ((gx + 0.5) / (double)mw) * 360.0;
            float r0 = 0.f, g0 = 0.f, b0 = 0.f;
            if (waveMode) {
                const bool reached = pointInNewYearWave(cLat, cLon, effSolar);
                if (reached) {
                    // Celebratory warm champagne-gold LEDs + subtle twinkling firework sparkles on continents already in targetYear
                    const float latGlow = 0.90f + 0.18f * std::cos((float)astro::rad(cLat));
                    r0 = 1.12f * latGlow;
                    g0 = 0.68f * latGlow;
                    b0 = 0.14f * latGlow;
                    const uint32_t h0 = (uint32_t)(gx * 73856093u ^ gy * 19349663u ^ 0x5A17u);
                    if ((h0 & 31u) == 0u) {
                        const float sp = std::max(0.f, std::sin(util::phase(now, 3.4, (double)(h0 >> 5) * 0.37)));
                        const float spark = sp * sp * sp * sp;
                        r0 += spark * 0.45f;
                        g0 += spark * 0.42f;
                        b0 += spark * 0.34f;
                    }
                    if (effSolar.isRollout) {
                        const double dLonW = std::max(0.0, cLon - effSolar.waveLonDeg);
                        const float crest = clampf(1.f - (float)dLonW / 10.0f, 0.f, 1.f);
                        r0 += crest * 0.38f;
                        g0 += crest * 0.34f;
                        b0 += crest * 0.24f;
                    }
                } else {
                    // Cool calm sapphire-blue LEDs for regions still counting down to New Year
                    const float latDepth = 0.86f + 0.16f * std::cos((float)astro::rad(cLat));
                    r0 = 0.08f * latDepth;
                    g0 = 0.46f * latDepth;
                    b0 = 1.06f * latDepth;
                    if (effSolar.isRollout) {
                        const double dLonW = std::max(0.0, effSolar.waveLonDeg - cLon);
                        const float pre = clampf(1.f - (float)dLonW / 6.0f, 0.f, 1.f);
                        r0 += pre * 0.14f;
                        g0 += pre * 0.22f;
                        b0 += pre * 0.28f;
                    }
                }
            } else {
                float sinAlt = solarElevationSin(cLat, cLon, solar);
                float dayT = clampf((sinAlt + 0.08f) / 0.16f, 0.f, 1.f);
                float sunBoost = clampf(sinAlt, 0.f, 1.f);
                float twilight = clampf(1.f - std::fabs(sinAlt) / 0.10f, 0.f, 1.f);
                float dR = 1.08f + 0.24f * sunBoost, dG = 0.54f + 0.28f * sunBoost, dB = 0.08f + 0.14f * sunBoost;
                float nR = 0.08f + 0.10f * twilight, nG = 0.58f + 0.16f * twilight, nB = 1.18f - 0.12f * twilight;
                r0 = nR + (dR - nR) * dayT + twilight * 0.18f;
                g0 = nG + (dG - nG) * dayT + twilight * 0.06f;
                b0 = nB + (dB - nB) * dayT;
                double dLonM = std::fabs(astro::norm180(cLon - solar.lonMid));
                float nearM = clampf(1.f - (float)dLonM / 7.5f, 0.f, 1.f);
                r0 += nearM * 0.45f;
                g0 += nearM * 0.40f;
                b0 += nearM * 0.35f;
            }
            int i = (oy + gy) * dm.mapCols + (ox + gx);
            if (i >= 0 && i < dm.mapCols * dm.mapRows) {
                dm.mapR[i] = r0;
                dm.mapG[i] = g0;
                dm.mapB[i] = b0;
            }
        }
    }
    if (drawLineOnGrid) {
        float p = 0.80f + 0.20f * std::sin(util::phase(now, 3.2));
        for (int gy = oy - 1; gy <= oy + mh - 1; ++gy) {
            if (gy >= 0 && gy < dm.mapRows && midCol >= 0 && midCol < dm.mapCols) {
                int i = gy * dm.mapCols + midCol;
                if (waveMode) {
                    dm.mapR[i] = std::max(dm.mapR[i], 1.45f * p);
                    dm.mapG[i] = std::max(dm.mapG[i], 1.24f * p);
                    dm.mapB[i] = std::max(dm.mapB[i], 0.86f * p);
                } else {
                    dm.mapR[i] = std::max(dm.mapR[i], 1.25f * p);
                    dm.mapG[i] = std::max(dm.mapG[i], 1.32f * p);
                    dm.mapB[i] = std::max(dm.mapB[i], 1.45f * p);
                }
            }
        }
    }
    g.drawBitmapRect(dm.mapPcbBmp, 0.f, 0.f, (float)dm.mapBw, (float)dm.mapBh, op);
    static const float K[3] = {0.36f, 0.23f, 0.09f};
    for (int y = 0; y < dm.mapRows; ++y) for (int x = 0; x < dm.mapCols; ++x) {
        float sr = dm.mapR[y * dm.mapCols + x] * K[0], sg = dm.mapG[y * dm.mapCols + x] * K[0], sb = dm.mapB[y * dm.mapCols + x] * K[0];
        for (int k = 1; k <= 2; ++k) {
            int xl = std::max(0, x - k), xr = std::min(dm.mapCols - 1, x + k);
            sr += (dm.mapR[y * dm.mapCols + xl] + dm.mapR[y * dm.mapCols + xr]) * K[k];
            sg += (dm.mapG[y * dm.mapCols + xl] + dm.mapG[y * dm.mapCols + xr]) * K[k];
            sb += (dm.mapB[y * dm.mapCols + xl] + dm.mapB[y * dm.mapCols + xr]) * K[k];
        }
        dm.mTmpR[y * dm.mapCols + x] = sr; dm.mTmpG[y * dm.mapCols + x] = sg; dm.mTmpB[y * dm.mapCols + x] = sb;
    }
    std::memset(dm.mapLitPx.data(), 0, dm.mapLitPx.size());
    for (int y = 0; y < dm.mapRows; ++y) for (int x = 0; x < dm.mapCols; ++x) {
        float sr = dm.mTmpR[y * dm.mapCols + x] * K[0], sg = dm.mTmpG[y * dm.mapCols + x] * K[0], sb = dm.mTmpB[y * dm.mapCols + x] * K[0];
        for (int k = 1; k <= 2; ++k) {
            int yu = std::max(0, y - k), yd = std::min(dm.mapRows - 1, y + k);
            sr += (dm.mTmpR[yu * dm.mapCols + x] + dm.mTmpR[yd * dm.mapCols + x]) * K[k];
            sg += (dm.mTmpG[yu * dm.mapCols + x] + dm.mTmpG[yd * dm.mapCols + x]) * K[k];
            sb += (dm.mTmpB[yu * dm.mapCols + x] + dm.mTmpB[yd * dm.mapCols + x]) * K[k];
        }
        Color bc = emberize(Color{clampf(sr * 0.50f, 0, 1), clampf(sg * 0.50f, 0, 1), clampf(sb * 0.50f, 0, 1), 1.f}, emb);
        float ba = clampf(std::max({bc.r, bc.g, bc.b}) * 0.88f, 0, 0.82f);
        size_t bi = (size_t)(y * dm.mapCols + x) * 4u;
        dm.mapBloomPx[bi + 0] = toU8(bc.b * ba); dm.mapBloomPx[bi + 1] = toU8(bc.g * ba); dm.mapBloomPx[bi + 2] = toU8(bc.r * ba); dm.mapBloomPx[bi + 3] = toU8(ba);

        int idx = y * dm.mapCols + x;
        float lr = dm.mapR[idx], lg = dm.mapG[idx], lb = dm.mapB[idx], pk = std::max({lr, lg, lb});
        if (pk < 0.01f) continue;
        Color lc = emberize(Color{clampf(lr / (0.85f + lr * 0.28f), 0, 1), clampf(lg / (0.85f + lg * 0.28f), 0, 1), clampf(lb / (0.85f + lb * 0.28f), 0, 1), 1.f}, emb);
        float gn = clampf(pk * 1.15f, 0, 1), ht = clampf((pk - 0.55f) * 0.52f, 0, 0.48f);
        for (int py = 0; py < dm.mapCp; ++py) {
            uint8_t* dst = &dm.mapLitPx[((size_t)(y * dm.mapCp + py) * dm.mapBw + x * dm.mapCp) * 4u];
            for (int px = 0; px < dm.mapCp; ++px) {
                float a0 = dm.mapDiodeA[(size_t)py * dm.mapCp + px] * gn;
                float dc = dm.mapDiodeCore[(size_t)py * dm.mapCp + px] * ht;
                dst[px * 4 + 0] = toU8(clampf(lc.b + (1 - lc.b) * dc, 0, 1) * a0);
                dst[px * 4 + 1] = toU8(clampf(lc.g + (1 - lc.g) * dc, 0, 1) * a0);
                dst[px * 4 + 2] = toU8(clampf(lc.r + (1 - lc.r) * dc, 0, 1) * a0);
                dst[px * 4 + 3] = toU8(a0);
            }
        }
    }
    if (g.updateBitmap(dm.mapBloomBmp, dm.mapBloomPx.data(), dm.mapCols, dm.mapRows))
        g.drawBitmapRect(dm.mapBloomBmp, 0.f, 0.f, (float)dm.mapBw, (float)dm.mapBh, op);
    if (g.updateBitmap(dm.mapLitBmp, dm.mapLitPx.data(), dm.mapBw, dm.mapBh))
        g.drawBitmapRect(dm.mapLitBmp, 0.f, 0.f, (float)dm.mapBw, (float)dm.mapBh, op);

    // Collision-guarded UTC Timezone Ruler beneath the LED map (active live country UTC pill always takes priority!)
    const float tickY = mapY0 + mapH + clampf(17.f * s, 13.f, 20.f);
    const float tkFs = clampf(9.8f * s, 7.6f, 11.2f);
    {
        struct TzTick { const char* lbl; double h; };
        static const TzTick TICKS[] = {
            {"UTC-11",-11},{"UTC-8",-8},{"UTC-5",-5},{"UTC-3",-3},{"UTC+0",0},
            {"UTC+2",2},{"UTC+4",4},{"UTC+5:30",5.5},{"UTC+8",8},{"UTC+9",9},{"UTC+11",11},{"UTC+13",13}
        };
        const double selUtcH = selTzSec / 3600.0;
        const float actU = clampf((float)((selUtcH * 15.0 + 180.0) / 360.0), 0.f, 1.f);
        const float actLx = mapX0 + actU * mapW;
        const std::wstring actLbl = Ws(selTzShort);
        const float actTw = g.textWidth(F_MONO_M, tkFs, actLbl, 0.05f);
        const float actBoxW = actTw + 14.f * s;
        const float actBoxX = clampf(actLx - actBoxW * 0.5f, edgeX, W - edgeX - actBoxW);
        const float actL = actBoxX - 8.f * s, actR = actBoxX + actBoxW + 8.f * s;

        // Draw faint longitude tick lines + non-overlapping inactive UTC labels
        float lastLabelR = -1e9f;
        for (const auto& tk : TICKS) {
            float u = (float)((tk.h * 15.0 + 180.0) / 360.0);
            if (u < 0.f || u > 1.f) continue;
            float lx = mapX0 + u * mapW;
            if (std::fabs(tk.h - selUtcH) < 0.35) continue;
            Color lc = withA(T.slateInk, 0.13f * op);
            for (float yy = mapY0; yy <= mapY0 + mapH + 2.f * s; yy += 8.f * s) g.fillRect(lx - 0.5f, yy, 1.f, 2.f * s, lc);
            const std::wstring wL = Ws(tk.lbl);
            const float tw = g.textWidth(F_MONO, tkFs, wL, 0.05f);
            const float l0 = lx - tw * 0.5f, r0 = lx + tw * 0.5f;
            if (r0 > actL && l0 < actR) continue;
            if (l0 < lastLabelR + 10.f * s) continue;
            g.text(F_MONO, tkFs, lx, tickY, wL, withA(T.slateInk, 0.68f * op), Align::Center, 0.05f);
            lastLabelR = r0;
        }
        // Draw active selected country meridian & gold UTC badge on top
        for (float yy = mapY0; yy <= mapY0 + mapH + 2.f * s; yy += 8.f * s)
            g.fillRect(actLx - 0.5f, yy, 1.f, 2.f * s, withA(T.goldAccent, 0.42f * op));
        const float actBoxH = clampf(17.f * s, 14.f, 19.f);
        const float actBoxY = tickY - actBoxH * 0.72f;
        g.fillRect(actBoxX, actBoxY, actBoxW, actBoxH, withA(T.goldAccent, 0.22f * op));
        g.strokeRoundRect(actBoxX, actBoxY, actBoxW, actBoxH, 0.f, withA(T.goldAccent, 0.78f * op), 1.f);
        g.text(F_MONO_M, tkFs, actBoxX + actBoxW * 0.5f, actBoxY + actBoxH * 0.5f + g.capHeight(F_MONO_M, tkFs) * 0.5f,
               actLbl, mulA(T.goldCore, op), Align::Center, 0.05f);
    }

    // Inline Map Legend + Mode Switch ([DAY/NIGHT | 2027 WAVE] + optional [PREVIEW]) centered cleanly beneath UTC ruler
    {
        const float barY = tickY + clampf(13.f * s, 10.f, 16.f);
        const float pillH = clampf(21.f * s, 17.f, 24.f);
        const float midY = barY + pillH * 0.5f;
        const float lfs = clampf(9.2f * s, 7.6f, 10.6f);
        const float capH = g.capHeight(F_MONO_M, lfs);

        const std::wstring leg1 = waveMode ? Ws(util::fmt("IN %04d", targetYear)) : L"DAYLIGHT";
        const std::wstring leg2 = waveMode ? L"WAITING" : L"NIGHT";
        const float wLeg1 = 10.f * s + g.textWidth(F_MONO_M, lfs, leg1, 0.06f);
        const float wLeg2 = 10.f * s + g.textWidth(F_MONO, lfs, leg2, 0.06f);
        const float legGap = 14.f * s;
        const float legTotW = wLeg1 + legGap + wLeg2;

        const std::wstring lblDn = L"DAY / NIGHT";
        const std::wstring lblWv = Ws(util::fmt("%04d WAVE", targetYear));
        const float bPad = clampf(9.f * s, 6.f, 12.f);
        const float wDn = g.textWidth(F_MONO_M, lfs, lblDn, 0.07f) + bPad * 2.f;
        const float wWv = g.textWidth(F_MONO_M, lfs, lblWv, 0.07f) + bPad * 2.f;
        const float segW = wDn + wWv;
        const bool showPreviewBtn = waveMode && !isRolloutOrDone;
        const std::wstring lblPrv = wavePreview ? L"STOP PREVIEW" : L"PREVIEW WAVE";
        const float wPrv = showPreviewBtn ? (g.textWidth(F_MONO_M, lfs, lblPrv, 0.07f) + bPad * 2.f) : 0.f;
        const float ctrlGap = 18.f * s;
        const float prvGap = showPreviewBtn ? 8.f * s : 0.f;
        const float totalBarW = legTotW + ctrlGap + segW + prvGap + wPrv;
        float bx = std::max(edgeX, (W - totalBarW) * 0.5f);

        // Legend swatches
        g.fillRect(bx, midY - 3.f * s, 6.f * s, 6.f * s, mulA(waveMode ? T.goldAccent : emberize(rgb(0xFF9424), emb), op));
        g.text(F_MONO_M, lfs, bx + 10.f * s, midY + capH * 0.5f, leg1, withA(T.goldAccent, 0.94f * op), Align::Left, 0.06f);
        bx += wLeg1 + legGap;
        g.fillRect(bx, midY - 3.f * s, 6.f * s, 6.f * s, mulA(emberize(rgb(0x2894E8), emb), op));
        g.text(F_MONO, lfs, bx + 10.f * s, midY + capH * 0.5f, leg2, mulA(emberize(rgb(0x62C8FF), emb), op), Align::Left, 0.06f);
        bx += wLeg2 + ctrlGap;

        // Segmented DAY / NIGHT | 2027 WAVE toggle
        const float segX = bx;
        const bool hDn = hov(segX, barY, wDn, pillH);
        const bool hWv = hov(segX + wDn, barY, wWv, pillH);
        g.fillRect(segX, barY, segW, pillH, mulA(emberize(rgb(0x04070E, 0.92f), emb), op));
        if (!waveMode) g.fillRect(segX, barY, wDn, pillH, withA(MP.secondaryAccent, 0.24f * op));
        else g.fillRect(segX + wDn, barY, wWv, pillH, withA(T.goldAccent, 0.24f * op));
        g.strokeRoundRect(segX, barY, segW, pillH, 0.f, withA(waveMode ? T.goldAccent : MP.secondaryAccent, 0.62f * op), 1.f);
        g.line(segX + wDn, barY + 2.f, segX + wDn, barY + pillH - 2.f, withA(T.graphInk, 0.55f * op), 1.f, false);
        g.text(F_MONO_M, lfs, segX + wDn * 0.5f, midY + capH * 0.5f, lblDn,
               mulA(!waveMode ? MP.secondaryBright : (hDn ? T.pearlInk : T.slateInk), op), Align::Center, 0.07f);
        g.text(F_MONO_M, lfs, segX + wDn + wWv * 0.5f, midY + capH * 0.5f, lblWv,
               mulA(waveMode ? T.goldCore : (hWv ? T.pearlInk : T.slateInk), op), Align::Center, 0.07f);
        if (uiActive) {
            App* ap = &a;
            a.addAction(segX, barY, wDn, pillH, [ap] {
                ap->packState["newyear/wave"] = {0.0, ap->now};
                ap->packState["newyear/waveprev"] = {0.0, ap->now};
            }, 0);
            a.addAction(segX + wDn, barY, wWv, pillH, [ap] {
                ap->packState["newyear/wave"] = {1.0, ap->now};
            }, 0);
        }

        // Optional PREVIEW WAVE toggle (only when in Wave mode before Dec 31 rollout)
        if (showPreviewBtn) {
            const float prvX = segX + segW + prvGap;
            const bool hPrv = hov(prvX, barY, wPrv, pillH);
            g.fillRect(prvX, barY, wPrv, pillH, withA(T.goldAccent, (wavePreview ? 0.28f : (hPrv ? 0.18f : 0.10f)) * op));
            g.strokeRoundRect(prvX, barY, wPrv, pillH, 0.f, withA(T.goldAccent, (wavePreview || hPrv ? 0.88f : 0.52f) * op), 1.f);
            g.text(F_MONO_M, lfs, prvX + wPrv * 0.5f, midY + capH * 0.5f, lblPrv,
                   mulA(wavePreview ? T.goldCore : (hPrv ? T.goldCore : T.goldAccent), op), Align::Center, 0.07f);
            if (uiActive) {
                App* ap = &a;
                a.addAction(prvX, barY, wPrv, pillH, [ap, wavePreview] {
                    ap->packState["newyear/waveprev"] = {wavePreview ? 0.0 : 1.0, ap->now};
                }, 0);
            }
        }
    }

    // Crisp Frontier Line (Midnight 00:00 in Day/Night mode; 2027 WAVE frontier in Wave mode) + pinned hard-edged badge
    {
        float mfs = clampf(9.4f * s, 7.6f, 11.f);
        float mh0 = 18.f * s;
        float mby = std::max(topZoneEnd + 4.f * s, mapY0 - mh0 - 6.f * s);
        if (waveMode) {
            if (effSolar.isRollout) {
                float wavePx = mapX0 + (float)((effSolar.waveLonDeg + 180.0) / 360.0) * mapW;
                g.glowEllipse(wavePx, mapY0 + mapH * 0.5f, 16.f * s, mapH * 0.50f, T.goldAccent, 0.24f * op);
                g.line(wavePx, mapY0 - 6.f * s, wavePx, mapY0 + mapH, withA(T.goldAccent, 0.62f * op), 3.0f * s, false);
                g.line(wavePx, mapY0 - 6.f * s, wavePx, mapY0 + mapH, withA(T.goldCore, 0.96f * op), 1.4f * s, false);
                std::wstring mTag = Ws(wavePreview
                    ? util::fmt("PREVIEW  \xC2\xB7  %s  \xC2\xB7  %d/24 ZONES", effSolar.waveLabel.c_str(), effSolar.waveZones)
                    : util::fmt("NEW YEAR WAVE  \xC2\xB7  %s  \xC2\xB7  %d/24 ZONES", effSolar.waveLabel.c_str(), effSolar.waveZones));
                float mw0 = g.textWidth(F_MONO_M, mfs, mTag, 0.06f) + 16.f * s;
                float mbx = clampf(wavePx - mw0 * 0.5f, edgeX, W - edgeX - mw0);
                g.fillRect(mbx, mby, mw0, mh0, mulA(emberize(rgb(0x0A0804, 0.92f), emb), op));
                g.strokeRoundRect(mbx, mby, mw0, mh0, 0.f, withA(T.goldAccent, 0.85f * op), 1.f);
                g.text(F_MONO_M, mfs, mbx + mw0 * 0.5f, mby + mh0 * 0.5f + g.capHeight(F_MONO_M, mfs) * 0.5f,
                       mTag, mulA(T.goldCore, op), Align::Center, 0.06f);
            } else {
                std::wstring mTag = Ws(effSolar.allReached
                    ? util::fmt("ALL 24 TIMEZONES IN %04d", effSolar.waveYear)
                    : util::fmt("0 / 24 IN %04d  \xC2\xB7  WAVE BEGINS DEC 31 10:00 UTC", targetYear));
                float mw0 = g.textWidth(F_MONO_M, mfs, mTag, 0.06f) + 18.f * s;
                float mbx = clampf((W - mw0) * 0.5f, edgeX, W - edgeX - mw0);
                g.fillRect(mbx, mby, mw0, mh0, mulA(emberize(rgb(0x04070E, 0.92f), emb), op));
                g.strokeRoundRect(mbx, mby, mw0, mh0, 0.f, withA(effSolar.allReached ? T.goldAccent : MP.secondaryAccent, 0.72f * op), 1.f);
                g.text(F_MONO_M, mfs, mbx + mw0 * 0.5f, mby + mh0 * 0.5f + g.capHeight(F_MONO_M, mfs) * 0.5f,
                       mTag, mulA(effSolar.allReached ? T.goldCore : T.pearlInk, op), Align::Center, 0.06f);
            }
        } else {
            float midPx = mapX0 + (float)((solar.lonMid + 180.0) / 360.0) * mapW;
            g.glowEllipse(midPx, mapY0 + mapH * 0.5f, 14.f * s, mapH * 0.50f, emberize(rgb(0xB8E8FF), emb), 0.18f * op);
            g.line(midPx, mapY0 - 6.f * s, midPx, mapY0 + mapH, withA(emberize(rgb(0x88DCFF), emb), 0.48f * op), 2.8f * s, false);
            g.line(midPx, mapY0 - 6.f * s, midPx, mapY0 + mapH, withA(emberize(rgb(0xF5FAFF), emb), 0.96f * op), 1.3f * s, false);
            std::wstring mTag = Ws(util::fmt("MIDNIGHT  \xC2\xB7  %s", solar.midLabel.c_str()));
            float mw0 = g.textWidth(F_MONO_M, mfs, mTag, 0.06f) + 14.f * s;
            float mbx = clampf(midPx - mw0 * 0.5f, edgeX, W - edgeX - mw0);
            g.fillRect(mbx, mby, mw0, mh0, mulA(emberize(rgb(0x04070E, 0.92f), emb), op));
            g.strokeRoundRect(mbx, mby, mw0, mh0, 0.f, withA(emberize(rgb(0xD8F2FF), emb), 0.72f * op), 1.f);
            g.text(F_MONO_M, mfs, mbx + mw0 * 0.5f, mby + mh0 * 0.5f + g.capHeight(F_MONO_M, mfs) * 0.5f,
                   mTag, mulA(emberize(rgb(0xF5FAFF), emb), op), Align::Center, 0.06f);
        }
    }

    // Precompute selected pin callout rect so non-selected 3-letter tags never draw through it, and draw selected pin LAST!
    const float selPx = mapX0 + (float)((selC.lon + 180.0) / 360.0) * mapW;
    const float selPy = mapY0 + (float)((78.0 - selC.lat) / 136.0) * mapH;
    const util::LocalTime cLoc = util::toLocal(effNow, selTzSec);
    const bool selInNewYear = (effNow + selTzSec >= jan1UtcAll);
    const int cDispH = a.st.h24 ? cLoc.hh : ((cLoc.hh % 12 == 0) ? 12 : (cLoc.hh % 12));
    const std::string selCallTop = util::fmt("%s  \xC2\xB7  %02d:%02d%s", selC.city, cDispH, cLoc.mm,
                                             a.st.h24 ? "" : (cLoc.hh < 12 ? " AM" : " PM"));
    const std::string selCallSub = selInNewYear ? util::fmt("IN %04d  \xC2\xB7  %s", targetYear, selTzStr.c_str()) : selTzStr;
    const float scfs = clampf(11.4f * s, 8.8f, 13.f), szfs = clampf(9.6f * s, 7.6f, 11.f);
    const float sCallLw = std::max(g.textWidth(F_MONO_M, scfs, Ws(selCallTop), 0.06f), g.textWidth(F_MONO, szfs, Ws(selCallSub), 0.05f));
    const float sCallW = sCallLw + 20.f * s, sCallH = clampf(38.f * s, 30.f, 42.f);
    const bool sFlipL = (selPx + 18.f * s + sCallW > W - edgeX);
    const float sCallX = clampf(sFlipL ? (selPx - 18.f * s - sCallW) : (selPx + 18.f * s), edgeX, W - edgeX - sCallW);
    const float sCallY = clampf(selPy - sCallH * 0.5f, mapY0, std::max(mapY0, mapY0 + mapH - sCallH));

    auto rectsOverlap = [](float ax, float ay, float aw, float ah, float bx, float by, float bw, float bh) {
        return ax < bx + bw && ax + aw > bx && ay < by + bh && ay + ah > by;
    };

    const double jan1Utc = jan1UtcAll;
    int hoveredNonSel = -1;
    for (int i = 0; i < dm_art::COUNTRY_COUNT; ++i) {
        const auto& ct = dm_art::COUNTRIES[i];
        float px0 = mapX0 + (float)((ct.lon + 180.0) / 360.0) * mapW;
        float py0 = mapY0 + (float)((78.0 - ct.lat) / 136.0) * mapH;
        float hitR = 16.f * s;
        if (uiActive) {
            App* ap = &a;
            a.addAction(px0 - hitR, py0 - hitR, hitR * 2.f, hitR * 2.f, [ap, i] {
                ap->packState["newyear/country"] = {(double)i, ap->now};
            }, 0);
        }
        if (i == effSelIdx) continue;
        bool isHov = uiActive && a.mouseInside && std::hypot(a.mouseX - px0, a.mouseY - py0) <= hitR;
        if (isHov) { hoveredNonSel = i; continue; }
        const int cTz = landmarkCountryLiveTzSec(i, effNow);
        const bool cInNy = (effNow + cTz >= jan1Utc);
        const Color pinCol = cInNy ? T.goldAccent : (waveMode ? MP.secondaryBright : T.pearlInk);
        const Color pinCore = cInNy ? T.goldCore : T.pearlInk;
        g.glow(px0, py0, (cInNy ? 16.f : 11.f) * s, pinCol, (cInNy ? 0.42f : 0.24f) * op);
        g.strokeCircle(px0, py0, (cInNy ? 6.2f : 5.f) * s, withA(pinCol, (cInNy ? 0.82f : 0.45f) * op), cInNy ? 1.2f : 1.f);
        g.fillCircle(px0, py0, (cInNy ? 3.2f : 2.7f) * s, mulA(pinCore, op));
        bool above = (std::strcmp(ct.code3, "GBR") == 0);
        float mfs = clampf(8.6f * s, 7.0f, 9.8f);
        float cw0 = g.textWidth(F_MONO_M, mfs, Ws(ct.code3), 0.08f);
        float tagW = cw0 + 8.f * s, tagH = 13.f * s;
        float tagX = px0 - tagW * 0.5f, tagY = above ? (py0 - 19.f * s) : (py0 + 7.f * s);
        if (!rectsOverlap(tagX, tagY, tagW, tagH, sCallX - 4.f, sCallY - 4.f, sCallW + 8.f, sCallH + 8.f)) {
            g.fillRect(tagX, tagY, tagW, tagH, mulA(emberize(cInNy ? rgb(0x140E05, 0.90f) : rgb(0x050912, 0.84f), emb), op));
            g.strokeRoundRect(tagX, tagY, tagW, tagH, 0.f, withA(cInNy ? T.goldAccent : T.graphInk, (cInNy ? 0.78f : 0.45f) * op), 0.85f);
            g.text(F_MONO_M, mfs, px0, tagY + tagH * 0.5f + g.capHeight(F_MONO_M, mfs) * 0.5f,
                   Ws(ct.code3), withA(cInNy ? T.goldCore : T.pearlInk, 0.90f * op), Align::Center, 0.08f);
        }
    }
    // Draw selected country pin + radar rings + gold callout cleanly on top
    {
        float rp = (float)std::fmod(now * 0.65, 1.0);
        g.glow(selPx, selPy, 60.f * s, T.goldAccent, 0.24f * op);
        g.strokeCircle(selPx, selPy, 28.f * s, withA(T.goldAccent, 0.68f * op), 1.4f);
        g.strokeCircle(selPx, selPy, 50.f * s, withA(T.goldAccent, 0.28f * op), 1.0f);
        g.strokeCircle(selPx, selPy, (14.f + rp * 48.f) * s, withA(T.pearlInk, (1.f - rp) * 0.36f * op), 1.f);
        g.strokeCircle(selPx, selPy, 7.f * s, mulA(T.pearlInk, op), 1.4f);
        g.line(selPx - 11.f * s, selPy, selPx + 11.f * s, selPy, withA(T.pearlInk, 0.85f * op), 1.1f, false);
        g.line(selPx, selPy - 11.f * s, selPx, selPy + 11.f * s, withA(T.pearlInk, 0.85f * op), 1.1f, false);
        g.fillRect(selPx - 2.5f * s, selPy - 2.5f * s, 5.f * s, 5.f * s, mulA(T.goldAccent, op));
        drawHardCard(g, sCallX, sCallY, sCallW, sCallH, T, true, false, op);
        g.text(F_MONO_M, scfs, sCallX + 10.f * s, sCallY + sCallH * 0.42f, Ws(selCallTop), mulA(T.pearlInk, op), Align::Left, 0.06f);
        g.text(F_MONO, szfs, sCallX + 10.f * s, sCallY + sCallH * 0.78f, Ws(selCallSub), mulA(selInNewYear ? T.goldCore : T.goldAccent, op), Align::Left, 0.05f);
    }
    // Draw hovered non-selected pin tooltip above everything
    if (hoveredNonSel >= 0) {
        const auto& ct = dm_art::COUNTRIES[hoveredNonSel];
        const int hTz = landmarkCountryLiveTzSec(hoveredNonSel, effNow);
        const bool hInNy = (effNow + hTz >= jan1Utc);
        const double hRem = (jan1Utc - hTz) - effNow;
        const float px0 = mapX0 + (float)((ct.lon + 180.0) / 360.0) * mapW;
        const float py0 = mapY0 + (float)((78.0 - ct.lat) / 136.0) * mapH;
        const Color hCol = hInNy ? T.goldAccent : MP.secondaryAccent;
        g.glow(px0, py0, 22.f * s, hCol, 0.48f * op);
        g.strokeCircle(px0, py0, 10.5f * s, withA(hInNy ? T.goldCore : MP.secondaryBright, 0.88f * op), 1.2f);
        g.fillCircle(px0, py0, 4.5f * s, mulA(hCol, op));
        g.fillCircle(px0, py0, 1.8f * s, mulA(T.pearlInk, op));
        util::LocalTime cl = util::toLocal(effNow, hTz);
        const int hhH = a.st.h24 ? cl.hh : ((cl.hh % 12 == 0) ? 12 : (cl.hh % 12));
        std::wstring tip = Ws(hInNy
            ? util::fmt("%s  \xC2\xB7  %02d:%02d%s  \xC2\xB7  IN %04d", ct.city, hhH, cl.mm, a.st.h24 ? "" : (cl.hh < 12 ? " AM" : " PM"), targetYear)
            : util::fmt("%s  \xC2\xB7  %02d:%02d%s  \xC2\xB7  T-%s", ct.city, hhH, cl.mm, a.st.h24 ? "" : (cl.hh < 12 ? " AM" : " PM"), fmtTMinus(hRem).c_str()));
        float tfs = clampf(10.0f * s, 8.2f, 11.4f), tw = g.textWidth(F_MONO_M, tfs, tip, 0.06f);
        float tipH = 22.f * s;
        float bx = clampf(px0 - tw * 0.5f - 10.f * s, edgeX, W - edgeX - tw - 20.f * s);
        float by = clampf(py0 - 34.f * s, topZoneEnd + 6.f * s, dockTopY - tipH - 6.f * s);
        drawHardCard(g, bx, by, tw + 20.f * s, tipH, T, hInNy, !hInNy, op);
        g.text(F_MONO_M, tfs, bx + 10.f * s, by + tipH * 0.5f + g.capHeight(F_MONO_M, tfs) * 0.5f, tip, mulA(hInNy ? T.goldCore : T.pearlInk, op), Align::Left, 0.06f);
    }

    // Top Instrument Strip
    g.vGradientRect(0, 0, W, 64.f * s, mulA(emberize(rgb(0x04070D, 0.90f), emb), op), mulA(emberize(rgb(0x04070D, 0.f), emb), op));
    const float topCy = topY + barH * 0.5f, tfs = clampf(12.f * s, 9.5f, 13.5f);
    drawHardLedSquare(g, edgeX + 5.f * s, topCy, 3.2f * s, T.goldAccent, T.goldCore, true, 0.75f, op);
    std::wstring wTitle = waveMode ? Ws(util::fmt("GLOBAL %04d WAVE", targetYear)) : L"GLOBAL DAY / NIGHT";
    g.text(F_MONO_M, tfs, edgeX + 18.f * s, topCy + g.capHeight(F_MONO_M, tfs) * 0.5f, wTitle, mulA(T.pearlInk, op), Align::Left, 0.12f);
    drawSegmentedTzBar(c, tzBarY, barH, T, MP, targetYear, useLocal, uiActive, emb, op);
    const float clsW = clampf(132.f * s, 96.f, 146.f), clsX = W - edgeX - clsW;
    const bool cHov = hov(clsX, topY, clsW, barH);
    drawHardCard(g, clsX, topY, clsW, barH, T, false, cHov, op);
    g.text(F_MONO, clampf(9.2f * s, 7.6f, 10.8f), clsX + 14.f * s, topCy + 3.5f * s, L"ESC", mulA(T.slateInk, op), Align::Left, 0.08f);
    g.text(F_MONO_M, clampf(10.8f * s, 8.6f, 12.2f), clsX + clsW - 14.f * s, topCy + 4.f * s, L"CLOSE  \x00D7",
           mulA(cHov ? T.goldCore : T.pearlInk, op), Align::Right, 0.08f);
    if (uiActive) {
        App* ap = &a;
        a.addAction(clsX, topY, clsW, barH, [ap] { ap->packState["newyear/map"] = {0.0, ap->now}; }, 0);
    }

    // In Wave mode (or during real rollout/Jan 1-7), show exact monotonic zones already in targetYear (0..24);
    // in Day/Night mode before rollout, show daily zones past today's 00:00 midnight.
    const int dailyZones = std::max(0, std::min(24, (int)std::floor((180.0 - solar.lonMid) / 15.0)));
    const bool showWaveZones = waveMode || effSolar.isRollout || effSolar.allReached;
    const int zonesReached = showWaveZones ? effSolar.waveZones : dailyZones;
    const float px = clampf(14.f * s, 10.f, 18.f), hfs = clampf(10.0f * s, 8.0f, 11.6f);
    const float rfs = clampf(9.4f * s, 7.6f, 11.0f), vfs = clampf(11.2f * s, 8.8f, 12.8f);

    // ---- CARD 1: LIVE CLOCK (LOCAL = system time; UTC = selected map country time!) + Zones Past Midnight
    {
        drawHardCard(g, clkX, clkY, clkW, clkH, T, false, false, op);
        const float hdrY = clkY + clampf(20.f * s, 16.f, 23.f);
        const std::string clkTitle = useLocal ? "LIVE CLOCK  \xC2\xB7  LOCAL" : util::fmt("LIVE CLOCK  \xC2\xB7  %s", selC.city);
        const std::wstring dateW = Ws(util::fmt("%s %02d, %04d", util::upper(util::MONTHS3[LT.m - 1]).c_str(), LT.d, LT.y));
        const float dateW0 = g.textWidth(F_MONO, hfs, dateW, 0.05f);
        g.text(F_MONO, hfs, clkX + clkW - px, hdrY, dateW, withA(T.pearlInk, 0.85f * op), Align::Right, 0.05f);
        g.text(F_MONO_M, hfs, clkX + px, hdrY,
               g.ellipsize(F_MONO_M, hfs, Ws(clkTitle), std::max(40.f, clkW - px * 2.f - dateW0 - 8.f * s), 0.10f),
               mulA(T.slateInk, op), Align::Left, 0.10f);

        const float footDivY = clkY + clkH - clampf(36.f * s, 30.f, 40.f);
        const float digBoxY = clkY + clampf(29.f * s, 24.f, 34.f);
        const float digBoxH = std::max(24.f, footDivY - digBoxY - clampf(6.f * s, 4.f, 8.f));
        const float tagFs = clampf(8.4f * s, 7.0f, 9.8f);
        const std::wstring modeBadgeW = Ws(a.st.h24 ? fmtTzShort(activeTzSec) : (LT.hh < 12 ? "AM" : "PM"));
        const float badgePadX = clampf(5.f * s, 3.5f, 6.5f);
        const float badgeW = g.textWidth(F_MONO_M, tagFs, modeBadgeW, 0.06f) + badgePadX * 2.f;
        const float badgeH = clampf(15.f * s, 12.f, 17.f);
        const float badgeX = clkX + clkW - px - badgeW;
        const float badgeY = std::floor(digBoxY + (digBoxH - badgeH) * 0.5f);
        g.fillRect(badgeX, badgeY, badgeW, badgeH, withA(MP.secondaryAccent, 0.14f * op));
        g.strokeRoundRect(badgeX + 0.5f, badgeY + 0.5f, std::max(1.f, badgeW - 1.f), std::max(1.f, badgeH - 1.f), 0.f, withA(MP.secondaryAccent, 0.48f * op), 0.9f);
        g.text(F_MONO_M, tagFs, badgeX + badgeW * 0.5f, badgeY + badgeH * 0.5f + g.capHeight(F_MONO_M, tagFs) * 0.5f,
               modeBadgeW, mulA(MP.secondaryBright, op), Align::Center, 0.06f);

        const int lh = a.st.h24 ? LT.hh : ((LT.hh % 12 == 0) ? 12 : (LT.hh % 12));
        const float digAvailW = std::max(46.f, (badgeX - clampf(8.f * s, 5.f, 12.f)) - (clkX + px));
        drawCompactPixelClockHms(g, clkX + px, digBoxY, digAvailW, digBoxH, lh, LT.mm, LT.ss, (float)LT.fracSec, T, MP, emb, op);

        g.line(clkX + px, footDivY, clkX + clkW - px, footDivY, withA(T.graphInk, 0.30f * op), 1.f, false);
        const float ffs = clampf(9.0f * s, 7.4f, 10.6f);
        const std::wstring zLbl = Ws(showWaveZones
            ? util::fmt("%d/24 ZONES IN %04d", zonesReached, targetYear)
            : util::fmt("%s  \xC2\xB7  %d/24 PAST 00:00", fmtTzShort(activeTzSec).c_str(), zonesReached));
        g.text(F_MONO, ffs, clkX + px, clkY + clkH - clampf(19.f * s, 16.f, 22.f),
               g.ellipsize(F_MONO, ffs, zLbl, std::max(40.f, clkW - px * 2.f - 44.f * s), 0.04f),
               mulA(T.slateInk, op), Align::Left, 0.04f);
        g.text(F_MONO_M, ffs, clkX + clkW - px, clkY + clkH - clampf(19.f * s, 16.f, 22.f),
               wavePreview ? L"PREVIEW" : (useLocal ? L"SYSTEM" : Ws(selC.code3)), mulA(T.goldAccent, op), Align::Right, 0.06f);
        const float barW0 = clkW - px * 2.f;
        const float barY0 = clkY + clkH - clampf(10.f * s, 8.f, 12.f);
        g.fillRect(clkX + px, barY0, barW0, 3.5f * s, mulA(emberize(rgb(0x101A28), emb), op));
        g.fillRect(clkX + px, barY0, barW0 * (zonesReached / 24.f), 3.5f * s, mulA(T.goldAccent, op));
    }

    // ---- CARD 2: COUNTRY SPOTLIGHT + PANORAMIC 192x60 LED LANDMARK ARTWORK (ZERO Header Overlap!)
    {
        g.glowEllipse(spotX + spotW * 0.5f, spotY + spotH * 0.5f, spotW * 0.50f, spotH * 0.62f, T.goldAccent, 0.11f * op);
        drawHardCard(g, spotX, spotY, spotW, spotH, T, true, false, op);
        const float splitRatio = stackBottom ? 0.44f : 0.435f;
        const float splitX = std::floor(spotX + spotW * splitRatio);
        g.line(splitX, spotY + 10.f * s, splitX, spotY + spotH - 10.f * s, withA(T.goldAccent, 0.28f * op), 1.f, false);

        const double cRem = (jan1Utc - selTzSec) - effNow;
        const bool cReached = cRem <= 0.0;
        const float lx0 = spotX + clampf(16.f * s, 11.f, 20.f);
        const float rxLim = splitX - clampf(12.f * s, 8.f, 14.f);

        // Compute top-right buttons (< | > and optional AUTO) FIRST so SPOTLIGHT text can NEVER overlap them!
        const float bH = clampf(20.f * s, 16.f, 23.f), bY = spotY + clampf(9.f * s, 7.f, 12.f);
        const float navW = clampf(44.f * s, 34.f, 50.f), navX = rxLim - navW;
        const bool hPv = hov(navX, bY, navW * 0.5f, bH), hNx = hov(navX + navW * 0.5f, bY, navW * 0.5f, bH);
        g.fillRect(navX, bY, navW, bH, mulA(emberize(rgb(0x04070E, 0.94f), emb), op));
        g.strokeRoundRect(navX, bY, navW, bH, 0.f, (hPv || hNx) ? withA(T.goldAccent, 0.78f * op) : mulA(T.cardBorder, op), 1.f);
        g.line(navX + navW * 0.5f, bY + 3.f, navX + navW * 0.5f, bY + bH - 3.f, withA(T.graphInk, 0.50f * op), 1.f, false);
        g.text(F_MONO_M, clampf(11.f * s, 9.f, 12.5f), navX + navW * 0.25f, bY + bH * 0.72f, L"\x2039", mulA(hPv ? T.goldAccent : T.pearlInk, op), Align::Center);
        g.text(F_MONO_M, clampf(11.f * s, 9.f, 12.5f), navX + navW * 0.75f, bY + bH * 0.72f, L"\x203A", mulA(hNx ? T.goldAccent : T.pearlInk, op), Align::Center);
        if (uiActive) {
            App* ap = &a;
            a.addAction(navX, bY, navW * 0.5f, bH, [ap, effSelIdx] {
                ap->packState["newyear/country"] = {(double)((effSelIdx + dm_art::COUNTRY_COUNT - 1) % dm_art::COUNTRY_COUNT), ap->now};
            }, 0);
            a.addAction(navX + navW * 0.5f, bY, navW * 0.5f, bH, [ap, effSelIdx] {
                ap->packState["newyear/country"] = {(double)((effSelIdx + 1) % dm_art::COUNTRY_COUNT), ap->now};
            }, 0);
        }
        float hdrRight = navX - 8.f * s;
        if (pinned) {
            const float auW = clampf(40.f * s, 32.f, 46.f), auX = navX - auW - 6.f * s;
            const bool hAu = hov(auX, bY, auW, bH);
            g.fillRect(auX, bY, auW, bH, withA(MP.secondaryAccent, (hAu ? 0.28f : 0.14f) * op));
            g.strokeRoundRect(auX, bY, auW, bH, 0.f, withA(MP.secondaryAccent, (hAu ? 0.85f : 0.55f) * op), 1.f);
            g.text(F_MONO_M, clampf(8.6f * s, 7.2f, 9.8f), auX + auW * 0.5f, bY + bH * 0.70f, L"AUTO", mulA(MP.secondaryBright, op), Align::Center, 0.08f);
            if (uiActive) {
                App* ap = &a;
                a.addAction(auX, bY, auW, bH, [ap] { ap->packState.erase("newyear/country"); }, 0);
            }
            hdrRight = auX - 8.f * s;
        }

        const float shFs = clampf(9.6f * s, 7.8f, 11.2f);
        const float leftHdrMaxW = std::max(24.f, hdrRight - lx0);
        std::wstring fullTag = Ws(cReached ? util::fmt("JUST HIT %04d", targetYear)
                                           : util::fmt("%02d / %02d  \xC2\xB7  SPOTLIGHT", effSelIdx + 1, dm_art::COUNTRY_COUNT));
        std::wstring shortTag = Ws(cReached ? util::fmt("%04d LIVE", targetYear)
                                            : util::fmt("%02d / %02d", effSelIdx + 1, dm_art::COUNTRY_COUNT));
        std::wstring drawTag = (g.textWidth(F_MONO_M, shFs, fullTag, 0.08f) <= leftHdrMaxW)
            ? fullTag
            : g.ellipsize(F_MONO_M, shFs, shortTag, leftHdrMaxW, 0.08f);
        g.text(F_MONO_M, shFs, lx0, bY + bH * 0.5f + g.capHeight(F_MONO_M, shFs) * 0.5f,
               drawTag, withA(T.goldAccent, 0.92f * op), Align::Left, 0.08f);

        // Adaptive vertical spacing inside Spotlight metadata column
        const bool compactSpot = (spotH < 142.f);
        const float cTitleFs = clampf((compactSpot ? 17.5f : 21.f) * s, 14.f, 24.f);
        const float titleY = spotY + spotH * 0.36f;
        g.text(F_MONO_M, cTitleFs, lx0, titleY,
               g.ellipsize(F_MONO_M, cTitleFs, Ws(selC.country), std::max(40.f, rxLim - lx0), 0.06f),
               mulA(T.pearlInk, op), Align::Left, 0.06f);
        const float cfs = clampf((compactSpot ? 10.0f : 11.f) * s, 8.4f, 12.6f);
        const float subY = titleY + clampf((compactSpot ? 15.f : 18.f) * s, 12.f, 20.f);
        const std::wstring cityW = Ws(selC.city);
        g.text(F_MONO_M, cfs, lx0, subY, cityW, mulA(T.goldAccent, op), Align::Left, 0.10f);
        const float colW0 = g.textWidth(F_MONO_M, cfs, cityW, 0.10f);
        g.text(F_MONO, cfs * 0.94f, lx0 + colW0 + 8.f * s, subY,
               g.ellipsize(F_MONO, cfs * 0.94f, Ws(util::fmt("\xC2\xB7  %s", selTzStr.c_str())), std::max(24.f, rxLim - (lx0 + colW0 + 8.f * s)), 0.05f),
               mulA(T.slateInk, op), Align::Left, 0.05f);

        const float divY = spotY + spotH * 0.59f;
        g.line(lx0, divY, rxLim, divY, withA(T.graphInk, 0.30f * op), 1.f, false);
        const float row1Y = divY + (spotY + spotH - divY) * 0.40f;
        const float row2Y = divY + (spotY + spotH - divY) * 0.78f;
        g.text(F_MONO, rfs, lx0, row1Y, L"CITY TIME", mulA(T.slateInk, op), Align::Left, 0.08f);
        const std::string cTimeStr = a.st.h24
            ? util::fmt("%02d:%02d:%02d  \xC2\xB7  %s %02d", cLoc.hh, cLoc.mm, cLoc.ss, util::upper(util::MONTHS3[cLoc.m - 1]).c_str(), cLoc.d)
            : util::fmt("%02d:%02d:%02d %s  \xC2\xB7  %s %02d", cDispH, cLoc.mm, cLoc.ss, cLoc.hh < 12 ? "AM" : "PM", util::upper(util::MONTHS3[cLoc.m - 1]).c_str(), cLoc.d);
        g.text(F_MONO_M, vfs, rxLim, row1Y, Ws(cTimeStr), mulA(T.pearlInk, op), Align::Right, 0.04f);
        g.text(F_MONO, rfs, lx0, row2Y, cReached ? L"STATUS" : L"COUNTDOWN", mulA(T.slateInk, op), Align::Left, 0.08f);
        g.text(F_MONO_M, vfs, rxLim, row2Y,
               Ws(cReached ? util::fmt("%04d ACTIVE", targetYear) : fmtTMinus(cRem)),
               mulA(cReached ? T.goldAccent : MP.secondaryBright, op), Align::Right, 0.05f);

        // Panoramic 192x60 LED Landmark Diorama on right half with subtle vitrine vignette & crisp label badge
        const float artX = splitX + 7.f * s, artY = spotY + 7.f * s;
        const float artW = std::max(30.f, (spotX + spotW - 7.f * s) - artX);
        const float artH = std::max(30.f, spotH - 14.f * s);
        g.pushClip(artX, artY, artW, artH);
        dm.drawLandmarkPanel(g, artX, artY, artW, artH, effSelIdx, now, cReached, emb, op);
        const float vigW = std::min(artW * 0.10f, 12.f * s), stripW = std::max(1.f, vigW * 0.25f);
        for (int vi = 0; vi < 4; ++vi) {
            float va = 0.44f * (1.f - (float)vi * 0.25f) * (1.f - (float)vi * 0.25f);
            g.fillRect(artX + vi * stripW, artY, stripW + 0.5f, artH, emberize(rgb(0x03060C, va * op), emb));
        }
        g.vGradientRect(artX, artY + artH - 22.f * s, artW, 22.f * s, Color{0.01f, 0.015f, 0.03f, 0}, Color{0.008f, 0.012f, 0.024f, 0.28f * op});
        const float cFs = clampf(9.6f * s, 7.6f, 11.2f);
        std::wstring wLand = g.ellipsize(F_MONO_M, cFs, Ws(selC.landmark), std::max(20.f, artW - 22.f * s), 0.08f);
        const float cW0 = g.textWidth(F_MONO_M, cFs, wLand, 0.08f) + 14.f * s;
        const float capH0 = clampf(17.f * s, 14.f, 19.f);
        g.fillRect(artX + 6.f * s, artY + artH - capH0 - 5.f * s, cW0, capH0, mulA(emberize(rgb(0x04070E, 0.86f), emb), op));
        g.strokeRoundRect(artX + 6.f * s, artY + artH - capH0 - 5.f * s, cW0, capH0, 0.f, withA(T.goldAccent, 0.44f * op), 0.9f);
        g.text(F_MONO_M, cFs, artX + 13.f * s, artY + artH - capH0 * 0.5f - 5.f * s + g.capHeight(F_MONO_M, cFs) * 0.5f,
               wLand, mulA(T.pearlInk, op), Align::Left, 0.08f);
        g.popClip();
        g.strokeRoundRect(artX + 0.5f, artY + 0.5f, std::max(1.f, artW - 1.f), std::max(1.f, artH - 1.f), 0.f, withA(T.graphInk, 0.45f * op), 1.f);
    }

    // ---- CARD 3: UP NEXT
    {
        const bool nHov = hov(nxtX, nxtY, nxtW, nxtH);
        drawHardCard(g, nxtX, nxtY, nxtW, nxtH, T, false, nHov, op);
        const double nRem = (jan1Utc - nxtTzSec) - effNow;
        const float hdrY = nxtY + clampf(20.f * s, 16.f, 23.f);
        g.text(F_MONO_M, hfs, nxtX + px, hdrY, L"UP NEXT", mulA(T.slateInk, op), Align::Left, 0.12f);
        g.text(F_MONO_M, hfs, nxtX + nxtW - px, hdrY, L"NEXT \x203A", mulA(nHov ? T.goldAccent : MP.secondaryAccent, op), Align::Right, 0.08f);
        const bool compactNxt = (nxtH < 130.f);
        const float ntFs = clampf((compactNxt ? 15.f : 17.5f) * s, 11.5f, 20.5f);
        const float ntY = nxtY + nxtH * 0.36f;
        g.text(F_MONO_M, ntFs, nxtX + px, ntY,
               g.ellipsize(F_MONO_M, ntFs, Ws(util::fmt("%s  \xC2\xB7  %s", nxtC.country, nxtC.city)), std::max(30.f, nxtW - px * 2.f), 0.04f),
               mulA(T.pearlInk, op), Align::Left, 0.04f);
        const float nsFs = clampf(9.4f * s, 7.6f, 11.0f);
        g.text(F_MONO, nsFs, nxtX + px, ntY + clampf((compactNxt ? 13.f : 17.f) * s, 11.f, 19.f),
               g.ellipsize(F_MONO, nsFs, Ws(util::fmt("%s  \xC2\xB7  %s", nxtC.landmark, nxtTzStr.c_str())), std::max(30.f, nxtW - px * 2.f), 0.04f),
               mulA(T.goldDim, op), Align::Left, 0.04f);
        const float nDivY = nxtY + nxtH * 0.59f;
        g.line(nxtX + px, nDivY, nxtX + nxtW - px, nDivY, withA(T.graphInk, 0.30f * op), 1.f, false);
        const float nr1Y = nDivY + (nxtY + nxtH - nDivY) * 0.40f;
        const float nr2Y = nDivY + (nxtY + nxtH - nDivY) * 0.78f;
        g.text(F_MONO, rfs, nxtX + px, nr1Y, nRem <= 0 ? L"STATUS" : L"COUNTDOWN", mulA(T.slateInk, op), Align::Left, 0.08f);
        g.text(F_MONO_M, vfs, nxtX + nxtW - px, nr1Y,
               Ws(nRem <= 0 ? util::fmt("REACHED %04d", targetYear) : fmtTMinus(nRem)),
               mulA(nRem <= 0 ? T.goldAccent : MP.secondaryBright, op), Align::Right, 0.04f);
        g.text(F_MONO, rfs, nxtX + px, nr2Y, L"FOLLOWED BY", mulA(T.slateInk, op), Align::Left, 0.08f);
        g.text(F_MONO, nsFs, nxtX + nxtW - px, nr2Y,
               g.ellipsize(F_MONO, nsFs, Ws(util::fmt("%s  \xC2\xB7  %s", aftC.city, aftTzStr.c_str())), std::max(30.f, nxtW - px * 2.f - 82.f * s), 0.04f),
               withA(T.pearlInk, 0.80f * op), Align::Right, 0.04f);
        if (uiActive) {
            App* ap = &a;
            a.addAction(nxtX, nxtY, nxtW, nxtH, [ap, nextIdx] {
                ap->packState["newyear/country"] = {(double)nextIdx, ap->now};
            }, 0);
        }
    }
}

} // namespace

// ---------------------------------------------------------------- Public Entry Points
void dotmatrixRelease(Gfx& g) { g_dm.release(g); }

void drawDotMatrixNewYear(Ctx& c, const themes::Pack& /*pk*/, float opacity) {
    Gfx& g = c.g;
    App& a = c.a;
    const float W = c.W, H = c.H, s = c.s;
    const float op = clamp01(opacity);
    if (op <= 0.003f || W < 64.f || H < 64.f) return;

    const bool portrait = (W < H * 0.95f);
    const bool compactW = (W < 860.f);
    const bool stackCards = portrait || compactW;
    const float emb = c.P.ember;
    const HudTokens T = HudTokens::make(emb);
    const MoodPalette MP = getMoodPalette(a.st.asciiMood, emb);
    const bool uiActive = !a.showSettings && !a.showHelp && !a.isSaver;

    // Interactive state: LOCAL = real device system time; UTC = selected map country's live time!
    const auto itLoc = a.packState.find("newyear/local");
    const bool useLocal = (itLoc == a.packState.end()) ? true : (itLoc->second.first > 0.5);
    const auto itMap = a.packState.find("newyear/map");
    const bool mapExpanded = (itMap != a.packState.end() && itMap->second.first > 0.5);

    const double now = a.now;
    const int sysTzSec = a.sysTzAt ? a.sysTzAt(now) : a.tzOff;
    const util::LocalTime sysLT = util::toLocal(now, sysTzSec);
    const int baseTargetYear = (sysLT.m == 1 && sysLT.d <= 7) ? sysLT.y : (sysLT.y + 1);
    const GlobalSolarInfo solar = computeGlobalSolar(now, baseTargetYear);

    const auto itC = a.packState.find("newyear/country");
    const bool pinned = (itC != a.packState.end() && itC->second.first >= 0.0 && itC->second.first < dm_art::COUNTRY_COUNT);
    const int selIdx = pinned ? (int)itC->second.first : autoSpotlightCountry(now, baseTargetYear, solar);
    const int selTzSec = landmarkCountryLiveTzSec(selIdx, now);

    const int activeTzSec = useLocal ? sysTzSec : selTzSec;
    const util::LocalTime LT = util::toLocal(now, activeTzSec);

    const bool isJan1 = (LT.m == 1 && LT.d == 1);
    const int targetYear = (LT.m == 1 && LT.d <= 7) ? LT.y : (LT.y + 1);
    const double targetInstant = astro::daysFromCivil(targetYear, 1, 1) * 86400.0 - activeTzSec;
    const double absSec = std::max(0.0, std::fabs(targetInstant - now));
    const long long totalWhole = (long long)std::floor(absSec);
    const long long dd = totalWhole / 86400;
    const long long hh = (totalWhole % 86400) / 3600;
    const long long mm = (totalWhole % 3600) / 60;
    const long long ss = totalWhole % 60;

    const float dtF = (float)std::max(0.0, std::min(0.1, a.dt));
    const bool modeSwitched = (mapExpanded != g_dm.lastMapExpanded) || (useLocal != g_dm.lastUseLocal) || (isJan1 != g_dm.lastIsJan1);
    const bool snapReset = modeSwitched || (g_dm.lastFrameNow < -1e8 || std::fabs(now - g_dm.lastFrameNow) > 1.5);
    g_dm.lastFrameNow = now;
    g_dm.lastMapExpanded = mapExpanded;
    g_dm.lastUseLocal = useLocal;
    g_dm.lastIsJan1 = isJan1;

    if (uiActive) {
        App* ap = &a;
        a.packKeys.push_back({0x20, [ap] {
            const auto it = ap->packState.find("newyear/map");
            const double cur = it == ap->packState.end() ? 0.0 : it->second.first;
            ap->packState["newyear/map"] = {cur > 0.5 ? 0.0 : 1.0, ap->now};
        }});
        a.packKeys.push_back({0x0D, [ap, useLocal] {
            ap->packState["newyear/local"] = {useLocal ? 0.0 : 1.0, ap->now};
        }});
    }

    if (mapExpanded) {
        renderExpandedGlobalMap(g_dm, c, solar, LT, useLocal, activeTzSec, selIdx, pinned, targetYear, now, emb, op);
        return;
    }

    // =========================================================================
    // MAIN COUNTDOWN / JAN 1 CELEBRATION — HARD ARCHITECTURAL TYPOCLOCK + SHARKS
    // =========================================================================
    g.fillRect(0.f, 0.f, W, H, mulA(emberize(rgb(0x05080F), emb), op));

    const float edgeX = clampf(26.f * s, 12.f, 34.f);
    const float topY  = clampf(14.f * s, 10.f, 20.f);
    const float barH  = clampf(32.f * s, 24.f, 36.f);
    const float botMargin = clampf(28.f * s, 16.f, 34.f);
    const float gap = clampf(16.f * s, 10.f, 20.f);
    const float cardH = stackCards
        ? clampf(std::min(H * 0.165f, 150.f * s), 104.f, 158.f)
        : clampf(std::min(H * 0.168f, 158.f * s), 112.f, 172.f);
    const float progStackH = stackCards ? clampf(std::min(H * 0.130f, 96.f * s), 78.f, 108.f) : 0.f;
    const float cardY = H - botMargin - cardH;
    const float modulesTopY = stackCards ? (cardY - gap - progStackH) : cardY;
    const float topZoneEnd = topY + barH + (portrait ? 24.f * s : 8.f * s);
    const float openTop = topZoneEnd + 6.f * s;
    const float openBot = std::max(openTop + 80.f, modulesTopY - 10.f * s);
    const float openMidY = (openTop + openBot) * 0.5f;

    g_dm.asciiDigits.ensureReady(g, (int)std::ceil(W), (int)std::ceil(H), portrait, a.st.asciiFont, true, isJan1, openBot - openTop);
    const int cols = g_dm.asciiDigits.cols, rows = g_dm.asciiDigits.rows;
    const int cw = g_dm.asciiDigits.cw, ch = g_dm.asciiDigits.ch;
    const int dW = g_dm.asciiDigits.digCols, dH = g_dm.asciiDigits.digRows, cW = g_dm.asciiDigits.colCols;

    const float cxG = (cols - 1) * 0.5f;
    const float cyG = clampf((openMidY - 10.f * s) / std::max(1.f, (float)ch), (float)(dH / 2 + 4), (float)(rows - dH / 2 - 4));
    const int dayDigits = dd >= 100 ? 3 : 2;
    const int pairGap = (dayDigits >= 3) ? 0 : 1, sepPad = 1, sepW = sepPad + cW + sepPad;
    const int wDay = dayDigits * dW + (dayDigits - 1) * pairGap;
    const int wPair = 2 * dW + pairGap;
    const int totalRowW = wDay + 3 * wPair + 3 * sepW;
    const bool stacked = portrait || (totalRowW > cols - 6);

    dm_ocean::MoatRect m1{}, m2{};
    if (isJan1) {
        int wYr = 4 * dW + 6, yYr = (int)std::lround(cyG - dH * 0.5f - 4.f);
        m1 = {true, (cxG - wYr * 0.5f - 6.f) * cw, (yYr - 3.f) * ch, (cxG + wYr * 0.5f + 6.f) * cw, (yYr + dH + 3.f) * ch};
        int tw = 14 * 8;
        m2 = {true, (cxG - tw * 0.5f - 4.f) * cw, (yYr + dH + 2.f) * ch, (cxG + tw * 0.5f + 4.f) * cw, (yYr + dH + 13.f) * ch};
    } else if (!stacked) {
        int sx = (cols - totalRowW) / 2, sy = (int)std::lround(cyG - dH * 0.5f);
        m1 = {true, (sx - 4.f) * cw, (sy - 3.f) * ch, (sx + totalRowW + 4.f) * cw, (sy + dH + 5.5f) * ch};
    } else {
        int mw = std::max(wDay + sepW + wPair, wPair + sepW + wPair);
        m1 = {true, (cxG - mw * 0.5f - 4.f) * cw, (cyG - dH - 4.f) * ch, (cxG + mw * 0.5f + 4.f) * cw, (cyG + dH + 7.f) * ch};
    }

    if (a.st.asciiSharks) {
        if (a.canvasClickSeq != g_dm.lastClickSeq) {
            g_dm.lastClickSeq = a.canvasClickSeq;
            if (uiActive && a.canvasClickX >= 0.f && a.canvasClickY >= 0.f)
                g_dm.ocean.splash(a.canvasClickX, a.canvasClickY);
        }
        float mCx = (m1.x0 + m1.x1) * 0.5f, mCy = (m1.y0 + m1.y1) * 0.5f;
        g_dm.ocean.setClearEllipse(mCx, mCy,
                                   std::max(W * 0.25f, (m1.x1 - m1.x0) * 0.55f),
                                   std::max(H * 0.14f, (m1.y1 - m1.y0) * 0.62f));
        g_dm.ocean.ensureReady(g, W, H, portrait, emb);
        g_dm.ocean.setPointer(a.mouseX, a.mouseY, uiActive && a.mouseInside);
        g_dm.ocean.stepAndRender(g, dtF, snapReset, emb, op, m1, m2);
    } else {
        g_dm.lastClickSeq = a.canvasClickSeq;
    }

    g_dm.asciiDigits.beginFrame();
    g_dm.asciiDigits.stepHoverField(dtF, a.mouseTrail, a.mouseX, a.mouseY, uiActive && a.mouseInside, a.st.asciiHover, s);
    a.mouseTrail.clear();

    float lblX[4]{}, lblY[4]{};
    const float colonPulse = 0.58f + 0.42f * std::cos((float)LT.fracSec * 2.f * PI_F);

    if (isJan1) {
        g_dm.asciiDigits.stepAndPlotFireworks(dtF, now, snapReset, MP, emb);
        int y0 = (int)std::lround(cyG - dH * 0.5f - 4.f);
        int yrGap = 2, yrW = 4 * dW + 3 * yrGap, x0 = (cols - yrW) / 2;
        int yds[4] = {(targetYear / 1000) % 10, (targetYear / 100) % 10, (targetYear / 10) % 10, targetYear % 10};
        g_dm.asciiDigits.stepClockSlots(4, yds, dtF, snapReset, a.st.asciiAnim);
        float pulse = 0.96f + 0.04f * std::sin(util::phase(now, 3.0));
        for (int i = 0; i < 4; ++i) {
            g_dm.asciiDigits.plotAnimatedDigit(g_dm.asciiDigits.slots[i], x0, y0, now, a.st.asciiAnim, MP, emb, pulse);
            x0 += dW + yrGap;
        }
        g_dm.asciiDigits.plotAsciiBanner("HAPPY NEW YEAR", cols / 2, y0 + dH + 3, now, MP);
    } else {
        int digs[9]{}; int nDig = 0;
        if (dayDigits == 3) digs[nDig++] = (int)((dd / 100) % 10);
        digs[nDig++] = (int)((dd / 10) % 10); digs[nDig++] = (int)(dd % 10);
        digs[nDig++] = (int)(hh / 10);        digs[nDig++] = (int)(hh % 10);
        digs[nDig++] = (int)(mm / 10);        digs[nDig++] = (int)(mm % 10);
        digs[nDig++] = (int)(ss / 10);        digs[nDig++] = (int)(ss % 10);
        g_dm.asciiDigits.stepClockSlots(nDig, digs, dtF, snapReset, a.st.asciiAnim);

        if (!stacked) {
            int x0 = (cols - totalRowW) / 2, y0 = (int)std::lround(cyG - dH * 0.5f), si = 0, xs = x0;
            for (int k = 0; k < dayDigits; ++k) {
                g_dm.asciiDigits.plotAnimatedDigit(g_dm.asciiDigits.slots[si], x0, y0, now, a.st.asciiAnim, MP, emb);
                x0 += dW + (k + 1 < dayDigits ? pairGap : 0); ++si;
            }
            lblX[0] = (xs + x0) * 0.5f * cw; lblY[0] = (y0 + dH + 2.0f) * ch;
            g_dm.asciiDigits.plotAsciiColon(x0 + sepPad, y0, colonPulse, MP); x0 += sepW;
            for (int pair = 1; pair <= 3; ++pair) {
                int ps = x0;
                for (int k = 0; k < 2; ++k) {
                    g_dm.asciiDigits.plotAnimatedDigit(g_dm.asciiDigits.slots[si], x0, y0, now, a.st.asciiAnim, MP, emb);
                    x0 += dW + (k == 0 ? pairGap : 0); ++si;
                }
                lblX[pair] = (ps + x0) * 0.5f * cw; lblY[pair] = (y0 + dH + 2.0f) * ch;
                if (pair < 3) { g_dm.asciiDigits.plotAsciiColon(x0 + sepPad, y0, colonPulse, MP); x0 += sepW; }
            }
        } else {
            const int topW = wDay + sepW + wPair, botW = wPair + sepW + wPair;
            const int rowGap = std::max(3, (int)std::lround(dH * 0.28f));
            const int yTop = clampi((int)std::lround((openMidY - (dH * 2 + rowGap) * 0.5f * ch) / std::max(1.f, (float)ch)),
                                    (int)std::ceil(openTop / std::max(1.f, (float)ch)), std::max(1, rows - dH * 2 - rowGap - 3));
            const int yBot = yTop + dH + rowGap;
            int x0 = (cols - topW) / 2, si = 0, xs = x0;
            for (int k = 0; k < dayDigits; ++k) {
                g_dm.asciiDigits.plotAnimatedDigit(g_dm.asciiDigits.slots[si], x0, yTop, now, a.st.asciiAnim, MP, emb);
                x0 += dW + (k + 1 < dayDigits ? pairGap : 0); ++si;
            }
            lblX[0] = (xs + x0) * 0.5f * cw; lblY[0] = (yTop + dH + 1.6f) * ch;
            g_dm.asciiDigits.plotAsciiColon(x0 + sepPad, yTop, colonPulse, MP); x0 += sepW;
            xs = x0;
            for (int k = 0; k < 2; ++k) {
                g_dm.asciiDigits.plotAnimatedDigit(g_dm.asciiDigits.slots[si], x0, yTop, now, a.st.asciiAnim, MP, emb);
                x0 += dW + (k == 0 ? pairGap : 0); ++si;
            }
            lblX[1] = (xs + x0) * 0.5f * cw; lblY[1] = (yTop + dH + 1.6f) * ch;

            x0 = (cols - botW) / 2; xs = x0;
            for (int k = 0; k < 2; ++k) {
                g_dm.asciiDigits.plotAnimatedDigit(g_dm.asciiDigits.slots[si], x0, yBot, now, a.st.asciiAnim, MP, emb);
                x0 += dW + (k == 0 ? pairGap : 0); ++si;
            }
            lblX[2] = (xs + x0) * 0.5f * cw; lblY[2] = (yBot + dH + 1.6f) * ch;
            g_dm.asciiDigits.plotAsciiColon(x0 + sepPad, yBot, colonPulse, MP); x0 += sepW;
            xs = x0;
            for (int k = 0; k < 2; ++k) {
                g_dm.asciiDigits.plotAnimatedDigit(g_dm.asciiDigits.slots[si], x0, yBot, now, a.st.asciiAnim, MP, emb);
                x0 += dW + (k == 0 ? pairGap : 0); ++si;
            }
            lblX[3] = (xs + x0) * 0.5f * cw; lblY[3] = (yBot + dH + 1.6f) * ch;
        }
    }

    g_dm.asciiDigits.composite(g, op);

    if (!isJan1) {
        static const wchar_t* const UNITS[4] = {L"DAYS", L"HOURS", L"MINUTES", L"SECONDS"};
        const float uFs = clampf((stacked ? 11.2f : 13.6f) * s, 8.8f, 15.5f);
        for (int i = 0; i < 4; ++i) {
            if (lblY[i] + 8.f * s > modulesTopY) continue;
            float tw = g.textWidth(F_MONO_M, uFs, UNITS[i], 0.24f);
            g.text(F_MONO_M, uFs, lblX[i], lblY[i], UNITS[i], withA(MP.unitLabel, 0.92f * op), Align::Center, 0.24f);
            g.line(lblX[i] - tw * 0.42f, lblY[i] + 5.5f * s, lblX[i] + tw * 0.42f, lblY[i] + 5.5f * s,
                   withA(MP.unitRule, 0.36f * op), 1.f, false);
        }
    }

    auto hov = [&](float x0, float y0, float w0, float h0) {
        return uiActive && a.mouseInside && a.mouseX >= x0 && a.mouseX < x0 + w0 && a.mouseY >= y0 && a.mouseY < y0 + h0;
    };

    // Bottom Cards (Live Clock | Year Progress | Global Day/Night -> Expand)
    auto drawClockCard = [&](float x, float y, float w0, float h0) {
        drawHardCard(g, x, y, w0, h0, T, false, false, op);
        const float px = clampf(14.f * s, 9.f, 18.f), hfs = clampf(10.2f * s, 8.f, 11.8f);
        g.text(F_MONO_M, hfs, x + px, y + clampf(21.f * s, 16.f, 24.f), L"LIVE CLOCK", mulA(T.slateInk, op), Align::Left, 0.12f);
        g.text(F_MONO, hfs, x + w0 - px, y + clampf(21.f * s, 16.f, 24.f),
               Ws(util::fmt("%s %02d, %04d", util::upper(util::MONTHS3[LT.m - 1]).c_str(), LT.d, LT.y)),
               withA(T.pearlInk, 0.85f * op), Align::Right, 0.05f);

        const float bodyTop = y + clampf(30.f * s, 24.f, 34.f);
        const float footLineY = y + h0 - clampf(28.f * s, 22.f, 32.f);
        const float bodyH = std::max(30.f, footLineY - bodyTop - 6.f * s);
        float digX = x + px;
        if (w0 >= 230.f) {
            float dialR = std::min(bodyH * 0.44f, w0 * 0.095f);
            float dialCx = x + px + dialR + 3.f, dialCy = bodyTop + bodyH * 0.5f;
            drawPixelAnalogClock(g, dialCx, dialCy, dialR, LT, T, MP, op);
            digX = dialCx + dialR + clampf(14.f * s, 8.f, 18.f);
        }
        const int hDisp = a.st.h24 ? LT.hh : ((LT.hh % 12 == 0) ? 12 : (LT.hh % 12));
        g_dm.miniClock.draw(g, g_dm.asciiDigits, digX, bodyTop + 2.f, std::max(40.f, x + w0 - px - digX), bodyH - 4.f,
                            util::fmt("%02d:%02d:%02d", hDisp, LT.mm, LT.ss), (float)LT.fracSec,
                            a.st.asciiFont, a.st.asciiMood, MP, emb, op);

        g.line(x + px, footLineY, x + w0 - px, footLineY, withA(T.graphInk, 0.32f * op), 1.f, false);
        const float ffs = clampf(9.4f * s, 7.6f, 10.8f), fy = y + h0 - clampf(11.5f * s, 8.5f, 13.5f);
        g.text(F_MONO, ffs, x + px, fy,
               Ws(util::fmt("%s  \xC2\xB7  %s", fmtTzOffset(activeTzSec).c_str(), useLocal ? "SYSTEM LOCAL" : dm_art::COUNTRIES[selIdx].city)),
               mulA(T.slateInk, op), Align::Left, 0.05f);
        g.text(F_MONO_M, ffs, x + w0 - px, fy, a.st.h24 ? L"24H" : (LT.hh < 12 ? L"AM" : L"PM"),
               withA(MP.secondaryAccent, 0.88f * op), Align::Right, 0.08f);
    };

    auto drawProgressCard = [&](float x, float y, float w0, float h0) {
        drawHardCard(g, x, y, w0, h0, T, false, false, op);
        int daysInYear = isLeapYear(LT.y) ? 366 : 365;
        double yrStart = astro::daysFromCivil(LT.y, 1, 1) * 86400.0 - activeTzSec;
        double yrEnd = astro::daysFromCivil(LT.y + 1, 1, 1) * 86400.0 - activeTzSec;
        double frac = clampf((float)((now - yrStart) / std::max(1.0, yrEnd - yrStart)), 0.f, 1.f);
        int dayOfYear = std::max(1, std::min(daysInYear, (int)std::floor((now - yrStart) / 86400.0) + 1));
        int remDays = std::max(0, daysInYear - dayOfYear);

        const float px = clampf(18.f * s, 10.f, 22.f), hfs = clampf(10.2f * s, 8.f, 11.8f), pfs = clampf(21.f * s, 14.f, 25.f);
        g.text(F_MONO_M, hfs, x + px, y + clampf(22.f * s, 16.f, 25.f), Ws(util::fmt("%04d YEAR PROGRESS", LT.y)), mulA(T.slateInk, op), Align::Left, 0.12f);
        g.text(F_MONO_M, pfs, x + w0 - px, y + clampf(29.f * s, 21.f, 33.f), Ws(util::fmt("%.2f%%", frac * 100.0)), mulA(T.goldAccent, op), Align::Right, 0.04f);

        const float trkX = x + px, trkW = std::max(40.f, w0 - px * 2.f), trkY = y + h0 * 0.38f, trkH = clampf(24.f * s, 16.f, 28.f);
        g.fillRect(trkX, trkY, trkW, trkH, mulA(emberize(rgb(0x03060C, 0.94f), emb), op));
        g.strokeRoundRect(trkX, trkY, trkW, trkH, 0.f, withA(T.graphInk, 0.45f * op), 1.f);
        const int nBars = 48;
        const float bPad = clampf(8.f * s, 4.f, 10.f), pitch = (trkW - bPad * 2.f) / nBars;
        const float barW0 = std::max(1.5f, pitch * 0.56f), barH0 = std::max(6.f, trkH - 8.f * s);
        const float barY0 = trkY + (trkH - barH0) * 0.5f;
        const int filledN = (int)std::floor(frac * nBars);
        const float pulse = 0.72f + 0.28f * std::sin(util::phase(now, 4.2));
        for (int i = 0; i < nBars; ++i) {
            float bx = trkX + bPad + (i + 0.5f) * pitch - barW0 * 0.5f;
            if (i < filledN - 1) {
                g.fillRect(bx, barY0, barW0, barH0, mulA(emberize(rgb(0xFF9424, 0.94f), emb), op));
                g.fillRect(bx, barY0, barW0, std::max(1.5f, barH0 * 0.22f), withA(T.goldCore, 0.55f * op));
            } else if (i <= filledN) {
                float a0 = ((i == filledN) ? (0.65f + 0.35f * pulse) : 1.f) * op;
                g.glow(bx + barW0 * 0.5f, barY0 + barH0 * 0.5f, barH0 * 0.85f, MP.secondaryAccent, 0.28f * a0);
                g.fillRect(bx, barY0, barW0, barH0, withA(MP.secondaryAccent, a0));
                g.fillRect(bx, barY0, barW0, std::max(1.5f, barH0 * 0.28f), withA(T.pearlInk, 0.72f * a0));
            } else {
                g.fillRect(bx, barY0 + 1.f, barW0, std::max(2.f, barH0 - 2.f), mulA(emberize(rgb(0x132032, 0.85f), emb), op));
            }
        }
        if (h0 >= 116.f * s) {
            static const wchar_t* const QLAB[4] = {L"Q1", L"Q2", L"Q3", L"Q4"};
            float qfs = clampf(8.8f * s, 7.2f, 10.2f);
            for (int q = 0; q < 4; ++q) {
                float qx = trkX + bPad + (q * 12 + 0.5f) * pitch;
                g.line(qx, trkY + trkH + 3.f * s, qx, trkY + trkH + 6.5f * s, withA(T.graphInk, 0.65f * op), 1.f, false);
                g.text(F_MONO, qfs, qx + 4.f * s, trkY + trkH + 14.f * s, QLAB[q], withA(T.slateInk, 0.72f * op), Align::Left, 0.08f);
            }
        }
        const float footLineY = y + h0 - clampf(28.f * s, 22.f, 32.f);
        g.line(x + px, footLineY, x + w0 - px, footLineY, withA(T.graphInk, 0.32f * op), 1.f, false);
        const float ffs = clampf(9.6f * s, 7.8f, 11.2f), fy = y + h0 - clampf(11.5f * s, 8.5f, 13.5f);
        g.text(F_MONO_M, ffs, x + px, fy, Ws(util::fmt("DAY %d OF %d", dayOfYear, daysInYear)), withA(T.pearlInk, 0.88f * op), Align::Left, 0.05f);
        g.text(F_MONO, ffs, x + w0 - px, fy,
               Ws(remDays > 0 ? util::fmt("%d DAYS TO %04d", remDays, LT.y + 1) : util::fmt("%04d COMPLETE", LT.y)),
               withA(MP.secondaryAccent, 0.88f * op), Align::Right, 0.05f);
    };

    auto drawMiniMapCard = [&](float x, float y, float w0, float h0) {
        const bool isHov = hov(x, y, w0, h0);
        drawHardCard(g, x, y, w0, h0, T, false, isHov, op);
        const auto itW = a.packState.find("newyear/wave");
        const bool miniWave = (itW == a.packState.end()) ? (solar.isRollout || solar.allReached) : (itW->second.first > 0.5);
        const float px = clampf(14.f * s, 9.f, 18.f), hfs = clampf(10.2f * s, 8.f, 11.8f);
        g.text(F_MONO_M, hfs, x + px, y + clampf(21.f * s, 16.f, 24.f),
               miniWave ? Ws(util::fmt("GLOBAL %04d WAVE", targetYear)) : L"GLOBAL DAY / NIGHT",
               mulA(T.slateInk, op), Align::Left, 0.12f);
        const float exW = clampf(72.f * s, 54.f, 80.f), exH = clampf(19.f * s, 15.f, 22.f);
        const float exX = x + w0 - px - exW, exY = y + clampf(9.f * s, 7.f, 12.f);
        g.fillRect(exX, exY, exW, exH, withA(isHov ? T.goldAccent : MP.secondaryAccent, (isHov ? 0.24f : 0.14f) * op));
        g.strokeRoundRect(exX, exY, exW, exH, 0.f, withA(isHov ? T.goldAccent : MP.secondaryAccent, (isHov ? 0.88f : 0.58f) * op), 1.f);
        const float efs = clampf(8.8f * s, 7.2f, 10.2f);
        g.text(F_MONO_M, efs, exX + exW * 0.5f, exY + exH * 0.5f + g.capHeight(F_MONO_M, efs) * 0.5f,
               L"EXPAND \x203A", mulA(isHov ? T.goldCore : MP.secondaryBright, op), Align::Center, 0.08f);

        const float mTop = y + clampf(31.f * s, 24.f, 36.f);
        const float footLineY = y + h0 - clampf(28.f * s, 22.f, 32.f);
        const float mBot = footLineY - 4.f * s;
        const float mp = std::min((w0 - px * 2.f) / 72.f, std::max(1.f, (mBot - mTop)) / 32.f);
        const float mgw = mp * 72.f, mgh = mp * 32.f;
        const float mx0 = x + (w0 - mgw) * 0.5f, my0 = mTop + ((mBot - mTop) - mgh) * 0.5f;
        const float dotSz = std::max(1.5f, mp * 0.72f);
        for (int r = 0; r < 32; ++r) {
            double cLat = 78.0 - ((r + 0.5) / 32.0) * 136.0;
            for (int c0 = 0; c0 < 72; ++c0) {
                float cx = mx0 + (c0 + 0.5f) * mp, cy = my0 + (r + 0.5f) * mp;
                if (!dm_art::worldLandMini(c0, r)) {
                    if ((c0 & 1) == 0 && (r & 1) == 0) g.fillRect(cx - 0.6f, cy - 0.6f, 1.2f, 1.2f, mulA(emberize(rgb(0x0F1A2A, 0.55f), emb), op));
                    continue;
                }
                double cLon = -180.0 + (c0 + 0.5) * (360.0 / 72.0);
                if (miniWave) {
                    const bool inNy = pointInNewYearWave(cLat, cLon, solar);
                    Color col = inNy ? emberize(rgb(0xFFAE34, 0.98f), emb) : emberize(rgb(0x2884DE, 0.90f), emb);
                    g.fillRect(cx - dotSz * 0.5f, cy - dotSz * 0.5f, dotSz, dotSz, mulA(col, op));
                } else {
                    float sinAlt = solarElevationSin(cLat, cLon, solar);
                    float dayT = clampf((sinAlt + 0.08f) / 0.16f, 0.f, 1.f);
                    float sunBoost = clampf(sinAlt, 0.f, 1.f);
                    Color nightCol = emberize(rgb(0x2894E8, 0.92f), emb);
                    Color dayCol   = emberize(lerp(rgb(0xFF8C1A, 0.96f), rgb(0xFFBE4F, 0.98f), sunBoost * 0.75f), emb);
                    g.fillRect(cx - dotSz * 0.5f, cy - dotSz * 0.5f, dotSz, dotSz, mulA(lerp(nightCol, dayCol, dayT), op));
                }
            }
        }
        if (!miniWave || solar.isRollout) {
            const double ln = miniWave ? solar.waveLonDeg : solar.lonMid;
            const float bx = mx0 + (float)((ln + 180.0) / 360.0) * mgw;
            g.glowEllipse(bx, my0 + mgh * 0.5f, 8.f * s, mgh * 0.52f, miniWave ? T.goldAccent : emberize(rgb(0xE8F6FF), emb), 0.24f * op);
            g.line(bx, my0 - 1.f, bx, my0 + mgh + 1.f, withA(miniWave ? T.goldCore : emberize(rgb(0xF5FAFF), emb), 0.96f * op), 1.3f, false);
        }

        g.line(x + px, footLineY, x + w0 - px, footLineY, withA(T.graphInk, 0.32f * op), 1.f, false);
        const float fy = y + h0 - clampf(11.5f * s, 8.5f, 13.5f), ffs = clampf(9.0f * s, 7.4f, 10.4f);
        if (miniWave) {
            const std::wstring wIn = Ws(util::fmt("IN %04d", targetYear));
            g.fillRect(x + px, fy - 6.f * s, 5.5f * s, 5.5f * s, mulA(T.goldAccent, op));
            g.text(F_MONO, ffs, x + px + 9.f * s, fy, wIn, withA(T.goldCore, 0.94f * op), Align::Left, 0.05f);
            const float nx0 = x + px + 14.f * s + g.textWidth(F_MONO, ffs, wIn, 0.05f);
            g.fillRect(nx0, fy - 6.f * s, 5.5f * s, 5.5f * s, mulA(emberize(rgb(0x2894E8), emb), op));
            g.text(F_MONO, ffs, nx0 + 9.f * s, fy, L"WAIT", withA(T.pearlInk, 0.82f * op), Align::Left, 0.05f);
            std::wstring wMid = Ws(util::fmt("%d/24 ZONES", solar.waveZones));
            g.text(F_MONO_M, ffs, x + w0 - px, fy, wMid, withA(T.goldCore, 0.94f * op), Align::Right, 0.04f);
        } else {
            g.fillRect(x + px, fy - 6.f * s, 5.5f * s, 5.5f * s, mulA(emberize(rgb(0xFF9424), emb), op));
            g.text(F_MONO, ffs, x + px + 9.f * s, fy, L"DAY", withA(T.pearlInk, 0.88f * op), Align::Left, 0.05f);
            const float nx0 = x + px + 40.f * s;
            g.fillRect(nx0, fy - 6.f * s, 5.5f * s, 5.5f * s, mulA(emberize(rgb(0x2894E8), emb), op));
            g.text(F_MONO, ffs, nx0 + 9.f * s, fy, L"NIGHT", withA(T.pearlInk, 0.82f * op), Align::Left, 0.05f);
            std::wstring wMid = Ws(solar.midLabel);
            float mw0 = g.textWidth(F_MONO_M, ffs, wMid, 0.04f);
            g.text(F_MONO_M, ffs, x + w0 - px, fy, wMid, withA(emberize(rgb(0xF5FAFF), emb), 0.92f * op), Align::Right, 0.04f);
            g.fillRect(x + w0 - px - mw0 - 7.f * s, fy - 7.f * s, 1.8f * s, 8.f * s, withA(emberize(rgb(0xF5FAFF), emb), 0.95f * op));
        }
        if (uiActive) {
            App* ap = &a;
            a.addAction(x, y, w0, h0, [ap] { ap->packState["newyear/map"] = {1.0, ap->now}; }, 0);
        }
    };

    const float fullW = W - edgeX * 2.f;
    if (!stackCards) {
        const float leftW = std::round(fullW * 0.285f), rightW = std::round(fullW * 0.305f);
        const float midW = fullW - leftW - rightW - gap * 2.f;
        drawClockCard(edgeX, cardY, leftW, cardH);
        drawProgressCard(edgeX + leftW + gap, cardY, midW, cardH);
        drawMiniMapCard(edgeX + leftW + gap + midW + gap, cardY, rightW, cardH);
    } else {
        const float halfW = (fullW - gap) * 0.5f;
        drawProgressCard(edgeX, cardY - gap - progStackH, fullW, progStackH);
        drawClockCard(edgeX, cardY, halfW, cardH);
        drawMiniMapCard(edgeX + halfW + gap, cardY, halfW, cardH);
    }

    // 3-Zone Top Instrument Strip
    g.vGradientRect(0, 0, W, 62.f * s, mulA(emberize(rgb(0x04070D, 0.86f), emb), op), mulA(emberize(rgb(0x04070D, 0.f), emb), op));
    const float topCy = topY + barH * 0.5f, tfs = clampf(12.f * s, 9.5f, 13.5f);
    const float tcap = g.capHeight(F_MONO_M, tfs);
    const float pulseL = 0.72f + 0.28f * std::sin(util::phase(now, 3.5));
    drawHardLedSquare(g, edgeX + 5.f * s, topCy, 3.2f * s, T.goldAccent, withA(T.goldCore, pulseL), true, 0.75f * pulseL, op);
    std::wstring wTitle = Ws(util::fmt("NEW YEAR %04d", targetYear));
    g.text(F_MONO_M, tfs, edgeX + 18.f * s, topCy + tcap * 0.5f, wTitle, mulA(T.pearlInk, op), Align::Left, 0.12f);
    if (W >= 780.f) {
        float nw = g.textWidth(F_MONO_M, tfs, wTitle, 0.12f);
        g.text(F_MONO, tfs * 0.92f, edgeX + 28.f * s + nw, topCy + tcap * 0.5f,
               isJan1 ? L"\x00B7  CELEBRATION" : L"\x00B7  COUNTDOWN", mulA(T.slateInk, op), Align::Left, 0.10f);
    }

    drawSegmentedTzBar(c, portrait ? topY + barH + 6.f * s : topY, barH, T, MP, targetYear, useLocal, uiActive, emb, op);

    if (!portrait && W >= 620.f) {
        const float mbW = clampf(144.f * s, 106.f, 156.f), mbX = W - edgeX - mbW;
        const bool mHov = hov(mbX, topY, mbW, barH);
        drawHardCard(g, mbX, topY, mbW, barH, T, false, mHov, op);
        const float mfs = clampf(10.8f * s, 8.6f, 12.2f);
        g.text(F_MONO_M, mfs, mbX + mbW * 0.5f - 6.f * s, topCy + g.capHeight(F_MONO_M, mfs) * 0.5f,
               L"GLOBAL MAP", mulA(mHov ? T.pearlInk : MP.secondaryBright, op), Align::Center, 0.10f);
        const float ax = mbX + mbW - 18.f * s, ay = topCy;
        const Color ac = mulA(mHov ? T.goldAccent : MP.secondaryAccent, op);
        g.line(ax - 3.5f * s, ay + 3.5f * s, ax + 3.5f * s, ay - 3.5f * s, ac, 1.3f, false);
        g.line(ax - 0.5f * s, ay - 3.5f * s, ax + 3.5f * s, ay - 3.5f * s, ac, 1.3f, false);
        g.line(ax + 3.5f * s, ay - 3.5f * s, ax + 3.5f * s, ay + 0.5f * s, ac, 1.3f, false);
        if (uiActive) {
            App* ap = &a;
            a.addAction(mbX, topY, mbW, barH, [ap] { ap->packState["newyear/map"] = {1.0, ap->now}; }, 0);
        }
    }
}

bool worldLandMini72x32(int col72, int row32) {
    return dm_art::worldLandMini(col72, row32);
}

int landmarkCountryCount() {
    return dm_art::COUNTRY_COUNT;
}

const char* landmarkCountryCode3(int idx) {
    return dm_art::COUNTRIES[clampi(idx, 0, dm_art::COUNTRY_COUNT - 1)].code3;
}

const char* landmarkCountryIso2(int idx) {
    return LANDMARK_TZ[clampi(idx, 0, dm_art::COUNTRY_COUNT - 1)].iso2;
}

const char* landmarkCountryName(int idx) {
    return dm_art::COUNTRIES[clampi(idx, 0, dm_art::COUNTRY_COUNT - 1)].country;
}

const char* landmarkCountryChipName(int idx) {
    return LANDMARK_TZ[clampi(idx, 0, dm_art::COUNTRY_COUNT - 1)].chipName;
}

const char* landmarkCityName(int idx) {
    return dm_art::COUNTRIES[clampi(idx, 0, dm_art::COUNTRY_COUNT - 1)].city;
}

int landmarkCountryLiveTzSec(int idx, double unixSec) {
    const auto& tz = LANDMARK_TZ[clampi(idx, 0, dm_art::COUNTRY_COUNT - 1)];
    int off = tz.fallbackStdSec;
    if (lookupWinTzOffset(tz.winTz, unixSec, off)) return off;
    return tz.fallbackStdSec;
}

void drawAsciiWorldLandmark(Gfx& g, float x, float y, float w, float h, int countryIdx, double now, float emb, float op) {
    g_asciiLandmarkCache.draw(g, x, y, w, h, countryIdx, now, false, emb, op);
}

void asciiWorldLandmarkRelease(Gfx& g) {
    g_asciiLandmarkCache.release(g);
}

} // namespace app
