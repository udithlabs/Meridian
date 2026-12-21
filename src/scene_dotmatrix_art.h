// Meridian: 144x64 original dot-matrix world map & 11 country high-resolution 192x60 LED landmark artworks.
// Included exclusively by scene_dotmatrix.cpp. Pre-baked 255-color RLE LED grids live in scene_dotmatrix_art_data.h;
// live star twinkle, animated water shimmer, and Jan 1 celebratory fireworks run procedurally on top.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "scene_dotmatrix_art_data.h"

namespace app {
namespace dm_art {

constexpr int WORLD_HD_W = 144;
constexpr int WORLD_HD_H = 64;

// Original 144x64 equirectangular world land bitmask (lon -180..+180, lat +78N..-58S).
static const char* const WORLD_MASK_HD[WORLD_HD_H] = {
    "..................................................##############................................................................................",
    "........................################.........################..........................................#########............................",
    ".......................###################.......###############....................................#########################...................",
    "........................####################.....##############..................................######################################.........",
    ".......######################################.....###########.................######........##################################################..",
    "......#############################.##########....########.....###...........##################################################################.",
    ".....##############################....######......######......###.........####################################################################.",
    "......#############################......#.........#####..................####################################################################..",
    "......#############################......#####.....###....................##################################################################....",
    "......####.......##################......######.......................#....#####..#################################################.....###.....",
    ".......#...........#################.....#######......................##.........###############################################........#.......",
    "....................##################...########...................####...#####################################################........#.......",
    ".....................#############################..................#.##########################################################................",
    "......................###########################......................#########################################################................",
    "......................##########################......................#########################################################.................",
    "......................#########################........................#############...#######################################...#..............",
    "......................######################.........................#####..##.#####....#####################################...##..............",
    "......................#####################.........................#####....##.############################################....................",
    ".......................###################..........................####........##.#########################################...##...............",
    ".......................###################...........................#######.......#####################################..##..##................",
    "........................#################............................########.........##################################.....##.................",
    ".........................###############............................############......###################################...#...................",
    "..........................##############............................#################.###################################.......................",
    "..........................##########...#...........................##################.######.############################.......................",
    "...........................######......#..........................##########################..##########################........................",
    "............................#####.................................####################.########....####################.#.......................",
    ".............................####......###........................#############################.....##################..........................",
    "..............................#######......#......................#####################.######.......#####....#####.............................",
    "................................#####............................############################........####......#####....#.......................",
    "..................................#####..........................#######################.###..........##.......#####....#.......................",
    "....................................###..........................#########################............##.......#####............................",
    ".....................................##...####....................##########################..........##.......##.#......##.....................",
    ".......................................#.#######...................#########################..........#.........##.......##.....................",
    "........................................#########...................########################............#.......##.......#......................",
    "........................................##########........................#################...................#.##...##.........................",
    "........................................###########.........................##############....................##.#..###.........................",
    "........................................#############.......................##############.....................#.#.####.##......................",
    "........................................###############.....................#############.......................#...#####....##.................",
    "........................................################....................#############........................#....###....####...............",
    "........................................##################...................###########.........................#............####..............",
    "........................................##################...................###########...........................#............###.............",
    ".........................................#################...................###########..........................................##............",
    ".........................................################....................###########....................................##...#..............",
    "..........................................###############....................###########...#..............................#####..#..............",
    "..........................................##############.....................##########...##.............................#########..............",
    "...........................................#############.....................##########...##............................###########.............",
    "...........................................#############.....................##########..##...........................##############............",
    "...........................................############.......................########...##..........................###############............",
    "...........................................###########........................########....#..........................################...........",
    "...........................................##########.........................#######................................################...........",
    "...........................................#########..........................#######................................################...........",
    "...........................................#########...........................#####..................................###############...........",
    "...........................................########............................###....................................####....#######...........",
    "...........................................#######..............................................................................####.........#..",
    "...........................................######................................................................................##..........##.",
    "..........................................######.............................................................................................##.",
    "..........................................####....................................................................................#.........##..",
    "..........................................####.............................................................................................##...",
    "..........................................####.............................................................................................#....",
    "..........................................####..................................................................................................",
    "...........................................##...................................................................................................",
    "...........................................##...................................................................................................",
    "............................................#...................................................................................................",
    "................................................................................................................................................",
};

inline bool worldLandHD(int col, int row) {
    if (col < 0 || col >= WORLD_HD_W || row < 0 || row >= WORLD_HD_H) return false;
    return WORLD_MASK_HD[row][col] == '#';
}

// Downsampled 72x32 lookup for the compact bottom-right mini-map card (preserves islands cleanly).
inline bool worldLandMini(int col72, int row32) {
    const int c0 = col72 * 2, r0 = row32 * 2;
    for (int dy = 0; dy < 2; ++dy)
        for (int dx = 0; dx < 2; ++dx)
            if (worldLandHD(c0 + dx, r0 + dy)) return true;
    return false;
}

// ---------------------------------------------------------------- 11 Global New Year Countries (East -> West order)
struct CountrySpec {
    const char* code3;        // 3-letter quick-select chip code, e.g. "JPN", "LKA", "SGP"
    const char* country;      // e.g. "JAPAN"
    const char* city;         // e.g. "TOKYO"
    const char* landmark;     // e.g. "MOUNT FUJI & TOKYO TOWER"
    const char* tzLabel;      // e.g. "UTC+09:00"
    const char* tzShort;      // compact chip offset, e.g. "+9", "+5:30"
    double lon;               // degrees east (-180..+180)
    double lat;               // degrees north (-58..+78)
    int tzSec;                // standard New Year UTC offset in seconds
};

constexpr int COUNTRY_COUNT = 11;
static const CountrySpec COUNTRIES[COUNTRY_COUNT] = {
    {"NZL", "NEW ZEALAND",    "AUCKLAND",   "SKY TOWER & HARBOUR",           "UTC+13:00", "+13",   174.76, -36.85,  13 * 3600},
    {"AUS", "AUSTRALIA",      "SYDNEY",     "SYDNEY OPERA HOUSE",            "UTC+11:00", "+11",   151.21, -33.87,  11 * 3600},
    {"JPN", "JAPAN",          "TOKYO",      "MOUNT FUJI & TOKYO TOWER",      "UTC+09:00", "+9",    139.69,  35.69,   9 * 3600},
    {"CHN", "CHINA",          "BEIJING",    "TEMPLE OF HEAVEN & GREAT WALL", "UTC+08:00", "+8",    116.40,  39.90,   8 * 3600},
    {"SGP", "SINGAPORE",      "SINGAPORE",  "MARINA BAY SANDS",              "UTC+08:00", "+8",    103.82,   1.35,   8 * 3600},
    {"LKA", "SRI LANKA",      "COLOMBO",    "LOTUS TOWER & SIGIRIYA",        "UTC+05:30", "+5:30",  79.86,   6.93,   5 * 3600 + 1800},
    {"UAE", "UAE",            "DUBAI",      "BURJ KHALIFA",                  "UTC+04:00", "+4",     55.27,  25.20,   4 * 3600},
    {"RUS", "RUSSIA",         "MOSCOW",     "SAINT BASIL'S CATHEDRAL",       "UTC+03:00", "+3",     37.62,  55.76,   3 * 3600},
    {"FRA", "FRANCE",         "PARIS",      "EIFFEL TOWER",                  "UTC+01:00", "+1",      2.35,  48.86,   1 * 3600},
    {"GBR", "UNITED KINGDOM", "LONDON",     "BIG BEN & LONDON EYE",          "UTC+00:00", "UTC",    -0.13,  51.51,   0},
    {"USA", "USA",            "NEW YORK",   "STATUE OF LIBERTY & SKYLINE",   "UTC-05:00", "-5",    -74.01,  40.71,  -5 * 3600},
};

// ---------------------------------------------------------------- High-Density Dynamic Aspect-Matched LED Landmark Grid
constexpr int ART_H     = ART_SRC_H; // 60 LED rows
constexpr int ART_W     = ART_SRC_W; // 192 LED columns (3.20:1 reference widescreen)
constexpr int ART_MAX_W = 300;
constexpr int ART_MAX_H = ART_SRC_H;
constexpr int ART_BUF_N = ART_MAX_W * ART_MAX_H;

struct ArtGrid {
    int w = ART_W;
    int h = ART_H;
    float r[ART_BUF_N]{};
    float g[ART_BUF_N]{};
    float b[ART_BUF_N]{};

    static inline uint32_t hashU(unsigned x, unsigned y, unsigned s) {
        uint32_t v = x * 374761393u ^ y * 668265263u ^ s * 1442695041u;
        v = (v ^ (v >> 13)) * 1274126177u;
        return v ^ (v >> 16);
    }

    void resizeAndClear(int newW, int newH) {
        w = std::max(96, std::min(ART_MAX_W, newW));
        h = std::max(44, std::min(ART_MAX_H, newH));
        const int n = w * h;
        for (int i = 0; i < n; ++i) r[i] = g[i] = b[i] = 0.f;
    }

    inline int px(float u) const { return (int)std::lround(u * (float)(w - 1)); }

    inline void set(int x, int y, float rr, float gg, float bb) {
        if (x < 0 || x >= w || y < 0 || y >= h) return;
        const int i = y * w + x;
        r[i] = rr; g[i] = gg; b[i] = bb;
    }
    inline void add(int x, int y, float rr, float gg, float bb) {
        if (x < 0 || x >= w || y < 0 || y >= h) return;
        const int i = y * w + x;
        r[i] += rr; g[i] += gg; b[i] += bb;
    }
    inline void white(int x, int y, float k = 1.f) {
        if (x < 0 || x >= w || y < 0 || y >= h) return;
        const int i = y * w + x;
        if (1.42f * k > r[i]) r[i] = 1.42f * k;
        if (1.34f * k > g[i]) g[i] = 1.34f * k;
        if (1.16f * k > b[i]) b[i] = 1.16f * k;
    }

    // Celebratory multi-color LED firework bursts in the night sky + water reflection sparkles on Jan 1
    void fireworks(int seed, double now, int waterY) {
        const float bx[3] = {(float)px(0.20f), (float)px(0.50f), (float)px(0.80f)};
        const float by[3] = {10.f, 8.f, 11.f};
        for (int bi = 0; bi < 3; ++bi) {
            const float cyc = (float)std::fmod(now * 0.72 + bi * 0.37 + (seed % 5) * 0.13, 1.0);
            const float rad = 1.6f + cyc * 9.5f;
            const float fade = (1.f - cyc) * (1.f - cyc);
            const int hue = (bi + seed) % 3;
            const float cr = (hue == 0) ? 1.42f : ((hue == 1) ? 0.24f : 1.40f);
            const float cg = (hue == 0) ? 0.88f : ((hue == 1) ? 1.15f : 0.34f);
            const float cb = (hue == 0) ? 0.20f : ((hue == 1) ? 1.44f : 0.96f);
            for (int k = 0; k < 14; ++k) {
                const float ang = (float)k * (6.2831853f / 14.f) + (float)bi * 0.27f;
                const int fx = (int)std::lround(bx[bi] + std::cos(ang) * rad);
                const int fy = (int)std::lround(by[bi] + std::sin(ang) * rad * 0.86f);
                if (fy < waterY - 2) {
                    add(fx, fy, cr * fade, cg * fade, cb * fade);
                    // Faint mirrored firework shimmer in the dark water below
                    const int wy = waterY + (int)std::lround((float)(waterY - fy) * 0.28f);
                    if (wy >= waterY && wy < h && ((k + bi) & 1) == 0) {
                        add(fx, wy, cr * fade * 0.32f, cg * fade * 0.32f, cb * fade * 0.32f);
                    }
                }
            }
            if (cyc < 0.22f) white((int)bx[bi], (int)by[bi], (1.f - cyc / 0.22f) * 1.18f);
        }
    }
};

// Decode one country's 192x60 RLE palette-indexed LED bitmap into outIdx[ART_SRC_W * ART_SRC_H]
inline void decodeCountryArt(int idx, uint8_t* outIdx) {
    constexpr int N = ART_SRC_W * ART_SRC_H;
    const int ci = (idx >= 0 && idx < COUNTRY_COUNT) ? idx : 0;
    const uint8_t* src = COUNTRY_ART_BLOBS[ci].rle;
    const uint32_t len = COUNTRY_ART_BLOBS[ci].len;
    int dst = 0;
    uint32_t p = 0;
    while (p < len && dst < N) {
        const uint8_t b = src[p++];
        if (b == ART_RLE_ESC) {
            if (p + 1 >= len) break;
            const uint8_t run = src[p++];
            const uint8_t val = src[p++];
            const int end = std::min(N, dst + (int)run);
            while (dst < end) outIdx[dst++] = val;
        } else {
            outIdx[dst++] = b;
        }
    }
    while (dst < N) outIdx[dst++] = 0;
}

// Render one of the 11 high-res panoramic country landmark artworks onto the aspect-matched LED matrix,
// preserving 1:1 circular LED aspect (center-framed when narrower than 192 cols) plus live water shimmer & stars.
inline void renderLandmarkDotMatrix(int idx, double now, ArtGrid& g, bool celebrate = false, int targetW = ART_W, int targetH = ART_H) {
    g.resizeAndClear(targetW, targetH);
    const int ci = (idx >= 0 && idx < COUNTRY_COUNT) ? idx : 0;
    uint8_t idxBuf[ART_SRC_W * ART_SRC_H];
    decodeCountryArt(ci, idxBuf);

    const uint8_t* pal = COUNTRY_PALS[ci];
    const int waterY = (int)COUNTRY_WATER_Y[ci];
    const int xOff = (g.w - ART_SRC_W) / 2; // <0 center-crops on portrait; >0 pads starry sky on ultrawide
    const int yOff = (g.h - ART_SRC_H) / 2;

    auto sampleSrcRgb = [&](int sx, int sy, float& rr, float& gg, float& bb) {
        if (sx < 0 || sx >= ART_SRC_W || sy < 0 || sy >= ART_SRC_H) { rr = gg = bb = 0.f; return; }
        const uint8_t pi = idxBuf[sy * ART_SRC_W + sx];
        if (pi == 0 || pi >= ART_PAL_N) { rr = gg = bb = 0.f; return; }
        const int base = (int)pi * 3;
        // Map 0..255 sRGB into luminous hardware LED drive (slight headroom >1.0 for hot white/gold cores)
        rr = (float)pal[base + 0] * (1.18f / 255.f);
        gg = (float)pal[base + 1] * (1.18f / 255.f);
        bb = (float)pal[base + 2] * (1.18f / 255.f);
    };

    for (int gy = 0; gy < g.h; ++gy) {
        const int sy = gy - yOff;
        const bool isWater = (sy >= waterY && sy < ART_SRC_H);
        const bool isSky   = (sy >= 0 && sy < waterY - 10);
        for (int gx = 0; gx < g.w; ++gx) {
            int sx = gx - xOff;
            if (sx < 0 || sx >= ART_SRC_W || sy < 0 || sy >= ART_SRC_H) {
                // Ultra-wide side padding (>192 cols): quiet starry night sky & dark navy water
                if (sy >= 2 && sy < waterY - 8) {
                    const uint32_t h = ArtGrid::hashU((unsigned)(gx + 73), (unsigned)gy, (unsigned)(ci + 19));
                    if ((h & 127u) == 0u) {
                        const float tw = 0.55f + 0.45f * std::sin((float)(now * (1.4 + (h & 7u) * 0.25) + (double)(h & 255u)));
                        g.set(gx, gy, 0.85f * tw, 0.90f * tw, 1.05f * tw);
                    }
                } else if (isWater) {
                    const float df = std::max(0.f, 1.f - (float)(sy - waterY) / (float)std::max(1, ART_SRC_H - waterY));
                    g.set(gx, gy, 0.01f * df, 0.03f * df, 0.09f * df);
                }
                continue;
            }

            float rr = 0.f, gg = 0.f, bb = 0.f;
            if (isWater) {
                // Live gently rippling water reflections below the shoreline
                const int wy = sy - waterY;
                const float wave = std::sin((float)(now * 2.15 + (double)wy * 0.95 + (double)sx * 0.14));
                const int shift = (wave > 0.62f) ? 1 : ((wave < -0.62f) ? -1 : 0);
                const int sxW = std::max(0, std::min(ART_SRC_W - 1, sx + shift));
                float r0, g0, b0, r1, g1, b1;
                sampleSrcRgb(sx, sy, r0, g0, b0);
                sampleSrcRgb(sxW, sy, r1, g1, b1);
                const float mix = 0.38f;
                const float shim = 0.91f + 0.13f * std::sin((float)(now * 2.8 + (double)sx * 0.27 - (double)wy * 0.72));
                rr = (r0 * (1.f - mix) + r1 * mix) * shim;
                gg = (g0 * (1.f - mix) + g1 * mix) * shim;
                bb = (b0 * (1.f - mix) + b1 * mix) * shim;
            } else {
                sampleSrcRgb(sx, sy, rr, gg, bb);
                // Live gentle star twinkle on isolated bright stars in the dark upper sky
                if (isSky && (rr + gg + bb) > 0.85f) {
                    const int sL = (sx > 0) ? idxBuf[sy * ART_SRC_W + sx - 1] : 0;
                    const int sR = (sx + 1 < ART_SRC_W) ? idxBuf[sy * ART_SRC_W + sx + 1] : 0;
                    const int sU = (sy > 0) ? idxBuf[(sy - 1) * ART_SRC_W + sx] : 0;
                    const int sD = (sy + 1 < ART_SRC_H) ? idxBuf[(sy + 1) * ART_SRC_W + sx] : 0;
                    auto isDark = [&](int pi) {
                        if (pi <= 0 || pi >= ART_PAL_N) return true;
                        const int b = pi * 3;
                        return ((int)pal[b] + (int)pal[b + 1] + (int)pal[b + 2]) < 130;
                    };
                    if (isDark(sL) && isDark(sR) && isDark(sU) && isDark(sD)) {
                        const uint32_t h = ArtGrid::hashU((unsigned)sx, (unsigned)sy, (unsigned)(ci + 7));
                        const float tw = 0.74f + 0.34f * std::sin((float)(now * (1.6 + (h & 7u) * 0.30) + (double)(h & 255u)));
                        rr *= tw; gg *= tw; bb *= tw;
                    }
                }
            }
            g.set(gx, gy, rr, gg, bb);
        }
    }

    if (celebrate) {
        g.fireworks(ci + 1, now, std::max(14, std::min(g.h - 4, waterY + yOff)));
    }
}

} // namespace dm_art
} // namespace app
