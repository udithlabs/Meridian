// Meridian: C++17 native Direct2D/DirectWrite port of stackedlol/ascii-sharks
// for the seasonal New Year Dot-Matrix tab ocean background.
//
// Ported from https://github.com/stackedlol/ascii-sharks
// MIT License — Copyright (c) 2026 drewdi
//
// Features:
// - 5 schooling fish species (sardine bait balls, anchovy ribbons, silversides,
//   mackerel, goby) with Couzin/Reynolds boids, blind zones, alarm contagion,
//   fountain evasion around predators, cursor avoidance, and click splash ripples.
// - 9 anatomically distinct shark species on a 20-node follow-the-leader spine
//   with swimming wave undulation, turn banking, and supersampled cell rasterization.
// - Diffusing cyan bioluminescent wake field + feeding heat sparks + crisp cached
//   DirectWrite DM Mono ASCII glyph atlas composited in one bitmap upload per frame.
#pragma once
#include "gfx.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace app {
namespace dm_ocean {

constexpr float PI_F = 3.14159265358979323846f;
constexpr float TAU_F = PI_F * 2.0f;
constexpr int SHARK_NODES = 20;

enum class SharkKind : uint8_t {
    Classic = 0,
    Hammerhead,
    Tiger,
    Zebra,
    GreatHammer,
    Mako,
    Thresher,
    Nurse,
    Whale,
    Count
};

struct SharkSpec {
    SharkKind kind;
    float size;
};

struct MoatRect {
    bool active = false;
    float x0 = 0.f, y0 = 0.f, x1 = 0.f, y1 = 0.f;
};

struct Species {
    float cruise;
    float maxSpeed;
    float minSpeed;
    float weight;
    int schoolMin;
    int schoolMax;
    float spacingX;
    float spacingY;
    float align;
    float cohesion;
    float jitter;
    float mill;
    float verticalDrag;
};

static constexpr Species SPECIES[5] = {
    // sardine: rotating bait balls
    {36.f, 64.f, 18.f, 3.f, 18, 28, 1.8f, 1.1f, 1.6f, 1.6f,  40.f, 70.f, 0.5f},
    // anchovy: polarised ribbons
    {46.f, 78.f, 22.f, 3.f, 20, 32, 1.5f, 1.0f, 3.2f, 0.45f, 30.f,  0.f, 1.4f},
    // silverside
    {40.f, 70.f, 20.f, 3.f, 12, 20, 2.0f, 1.1f, 2.4f, 1.1f,  35.f,  0.f, 1.6f},
    // mackerel
    {32.f, 60.f, 16.f, 2.f,  5,  9, 2.6f, 1.3f, 2.0f, 0.9f,  25.f,  0.f, 2.0f},
    // goby: lively swarm
    {26.f, 56.f, 10.f, 1.f,  8, 12, 1.4f, 1.1f, 0.35f, 1.4f, 110.f, 0.f, 0.3f},
};
static constexpr float SPECIES_TOTAL_W = 12.0f;

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

inline float smooth(float e0, float e1, float x) {
    const float t = clampf((x - e0) / (e1 - e0), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

inline float angleDiff(float a, float b) {
    float d = std::fmod(b - a, TAU_F);
    if (d > PI_F) d -= TAU_F;
    if (d < -PI_F) d += TAU_F;
    return d;
}

// Deterministic integer hash -> [0, 1) (exact match to ascii-sharks math.ts)
inline float hash3(int x, int y, int z) {
    uint32_t h = ((uint32_t)x * 374761393u) ^ ((uint32_t)y * 668265263u) ^ ((uint32_t)z * 1442695041u);
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (float)h * (1.0f / 4294967296.0f);
}

inline uint32_t hash3u(int x, int y, int z) {
    uint32_t h = ((uint32_t)x * 374761393u) ^ ((uint32_t)y * 668265263u) ^ ((uint32_t)z * 1442695041u);
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return h;
}

// Divergence-free ocean current (curl of slowly drifting stream function)
inline void oceanCurrent(float x, float y, float t, float& ox, float& oy) {
    constexpr float K1 = 1.f / 260.f;
    constexpr float K2 = 1.f / 310.f;
    constexpr float K3 = 1.f / 190.f;
    constexpr float SCALE = 3400.f;
    const float a = x * K1 + t * 0.07f;
    const float b = y * K2 - t * 0.05f;
    const float c = (x + y) * K3 + t * 0.11f;
    ox = (-K2 * std::sin(a) * std::sin(b) + 0.5f * K3 * std::cos(c)) * SCALE;
    oy = (-K1 * std::cos(a) * std::cos(b) - 0.5f * K3 * std::cos(c)) * SCALE;
}

// ---------------------------------------------------------------- Shark Anatomy Definitions
struct Lobe { float tipS, tipR, lead, trail; };

inline bool inLobe(float s, float r, const Lobe& lobe) {
    if (r < 0.f || r > lobe.tipR) return false;
    const float k = r / lobe.tipR;
    const float lead = lobe.lead + (lobe.tipS - lobe.lead) * k;
    const float trail = lobe.trail + (lobe.tipS - lobe.trail) * k * k;
    return s >= lead && s <= trail;
}

inline bool inTriangle(float px, float py, float ax, float ay, float bx, float by, float cx, float cy) {
    const float d1 = (px - bx) * (ay - by) - (ax - bx) * (py - by);
    const float d2 = (px - cx) * (by - cy) - (bx - cx) * (py - cy);
    const float d3 = (px - ax) * (cy - ay) - (cx - ax) * (py - ay);
    const bool neg = (d1 < 0.f) || (d2 < 0.f) || (d3 < 0.f);
    const bool pos = (d1 > 0.f) || (d2 > 0.f) || (d3 > 0.f);
    return !(neg && pos);
}

inline float classicHalfWidth(float s) {
    if (s < 0.13f) return 0.09f * std::pow(std::sin(((s / 0.13f) * PI_F) * 0.5f), 0.95f);
    if (s < 0.30f) return 0.09f + 0.016f * smooth(0.13f, 0.30f, s);
    if (s < 0.84f) return 0.019f + 0.087f * std::pow(std::max(0.f, 1.f - (s - 0.30f) / 0.54f), 1.25f);
    const float k = (s - 0.84f) / 0.16f;
    return 0.019f * (1.f - k) + 0.012f * std::sin(k * PI_F);
}

inline float whaleHalfWidth(float s) {
    static constexpr float S[12] = {0.f, 0.025f, 0.06f, 0.12f, 0.22f, 0.35f, 0.50f, 0.62f, 0.74f, 0.82f, 0.88f, 1.f};
    static constexpr float W[12] = {0.074f, 0.100f, 0.115f, 0.125f, 0.128f, 0.118f, 0.096f, 0.074f, 0.050f, 0.032f, 0.024f, 0.012f};
    for (int i = 1; i < 12; ++i) {
        if (s > S[i]) continue;
        return W[i - 1] + (W[i] - W[i - 1]) * smooth(S[i - 1], S[i], s);
    }
    return W[11];
}

inline float speciesHalfWidth(SharkKind kind, float s) {
    switch (kind) {
        case SharkKind::Classic:
            return classicHalfWidth(s);
        case SharkKind::Hammerhead:
            if (s < 0.06f) return 0.045f;
            if (s < 0.30f) return 0.045f + 0.061f * smooth(0.06f, 0.30f, s);
            return classicHalfWidth(s) * 0.92f;
        case SharkKind::Tiger: {
            if (s < 0.13f) return 0.10f * std::pow(std::sin(((s / 0.13f) * PI_F) * 0.5f), 0.45f);
            if (s < 0.30f) return 0.10f + 0.014f * smooth(0.13f, 0.30f, s);
            if (s < 0.84f) return 0.019f + 0.095f * std::pow(std::max(0.f, 1.f - (s - 0.30f) / 0.54f), 1.2f);
            const float k = (s - 0.84f) / 0.16f;
            return 0.019f * (1.f - k) + 0.012f * std::sin(k * PI_F);
        }
        case SharkKind::Zebra: {
            if (s < 0.10f) return 0.075f * std::pow(std::sin(((s / 0.10f) * PI_F) * 0.5f), 0.7f);
            if (s < 0.28f) return 0.075f + 0.025f * smooth(0.10f, 0.28f, s);
            if (s < 0.55f) return 0.022f + 0.078f * std::pow(std::max(0.f, 1.f - (s - 0.28f) / 0.27f), 1.1f);
            const float k = (s - 0.55f) / 0.45f;
            return 0.022f * (1.f - k * k) + 0.012f * std::sin(k * PI_F);
        }
        case SharkKind::GreatHammer:
            if (s < 0.05f) return 0.04f;
            if (s < 0.30f) return 0.04f + 0.07f * smooth(0.05f, 0.30f, s);
            return classicHalfWidth(s) * 0.95f;
        case SharkKind::Mako: {
            if (s < 0.17f) return 0.088f * std::pow(std::sin(((s / 0.17f) * PI_F) * 0.5f), 1.5f);
            if (s < 0.32f) return 0.088f + 0.012f * smooth(0.17f, 0.32f, s);
            if (s < 0.86f) return 0.014f + 0.086f * std::pow(std::max(0.f, 1.f - (s - 0.32f) / 0.54f), 1.45f);
            const float k = (s - 0.86f) / 0.14f;
            return 0.014f * (1.f - k) + 0.01f * std::sin(k * PI_F);
        }
        case SharkKind::Thresher: {
            if (s < 0.08f) return 0.07f * std::pow(std::sin(((s / 0.08f) * PI_F) * 0.5f), 0.75f);
            if (s < 0.20f) return 0.07f + 0.02f * smooth(0.08f, 0.20f, s);
            if (s < 0.48f) return 0.012f + 0.078f * std::pow(std::max(0.f, 1.f - (s - 0.20f) / 0.28f), 1.3f);
            const float k = (s - 0.48f) / 0.52f;
            return 0.012f * (1.f - k) + 0.006f * std::sin(k * PI_F * 0.9f) + 0.002f;
        }
        case SharkKind::Nurse: {
            if (s < 0.08f) return 0.085f * std::pow(std::sin(((s / 0.08f) * PI_F) * 0.5f), 0.4f);
            if (s < 0.30f) return 0.085f + 0.02f * smooth(0.08f, 0.30f, s);
            if (s < 0.72f) return 0.022f + 0.083f * std::pow(std::max(0.f, 1.f - (s - 0.30f) / 0.42f), 1.1f);
            const float k = (s - 0.72f) / 0.28f;
            return 0.022f * (1.f - k * k) + 0.014f * std::sin(k * PI_F);
        }
        case SharkKind::Whale:
        default:
            return whaleHalfWidth(s);
    }
}

struct SharkShape {
    float pec[4];       // lead, trail, tipS, reach
    bool falcate;
    float pel[4];       // lead, trail, tipS, reach
    float caudal;
    float dorsal[2];
    float dorsalAcross;
    float secondDorsal[2];
    bool hasHead;
    float headSpan, headSweep, headDepth, headNotch;
    bool hasEye;
    float eye[2];
    float eyeAcross;
    float gills[2];
    float tint[3];
    bool flatHead;
    float mouth;
    bool hasLobes;
    Lobe upperLobe, lowerLobe;
    bool ridges;
    bool spots;
};

static constexpr SharkShape SHAPES[(int)SharkKind::Count] = {
    // Classic
    {{0.15f, 0.43f, 0.55f, 0.26f}, true,  {0.57f, 0.65f, 0.69f, 0.085f}, 0.085f, {0.33f, 0.47f}, 0.30f, {0.71f, 0.76f},
     false, 0,0,0,0, true,  {0.10f, 0.14f}, 0.60f, {0.19f, 0.29f}, {0.92f, 0.97f, 1.05f}, false, 0.f, false, {}, {}, false, false},
    // Hammerhead
    {{0.17f, 0.40f, 0.50f, 0.22f}, true,  {0.56f, 0.63f, 0.67f, 0.075f}, 0.110f, {0.28f, 0.44f}, 0.30f, {0.70f, 0.74f},
     true,  0.17f, 0.035f, 0.090f, 0.f,   false, {0,0}, 0.60f, {0.16f, 0.26f}, {0.80f, 0.90f, 1.16f}, false, 0.f, false, {}, {}, false, false},
    // Tiger
    {{0.15f, 0.42f, 0.53f, 0.25f}, true,  {0.57f, 0.65f, 0.69f, 0.085f}, 0.095f, {0.33f, 0.46f}, 0.30f, {0.71f, 0.75f},
     false, 0,0,0,0, true,  {0.08f, 0.12f}, 0.60f, {0.19f, 0.28f}, {1.02f, 0.95f, 0.84f}, false, 0.f, false, {}, {}, false, false},
    // Zebra
    {{0.12f, 0.30f, 0.36f, 0.19f}, false, {0.42f, 0.48f, 0.51f, 0.065f}, 0.000f, {0.36f, 0.44f}, 0.30f, {0.49f, 0.53f},
     false, 0,0,0,0, true,  {0.06f, 0.09f}, 0.60f, {0.13f, 0.20f}, {1.08f, 0.97f, 0.74f}, false, 0.f, false, {}, {}, false, false},
    // GreatHammer
    {{0.16f, 0.38f, 0.49f, 0.24f}, true,  {0.55f, 0.62f, 0.67f, 0.085f}, 0.130f, {0.24f, 0.45f}, 0.30f, {0.68f, 0.74f},
     true,  0.21f, 0.006f, 0.085f, 0.014f, false, {0,0}, 0.60f, {0.15f, 0.25f}, {0.86f, 0.93f, 1.02f}, false, 0.f, false, {}, {}, false, false},
    // Mako
    {{0.18f, 0.40f, 0.50f, 0.21f}, true,  {0.58f, 0.64f, 0.68f, 0.060f}, 0.130f, {0.34f, 0.45f}, 0.30f, {0.76f, 0.79f},
     false, 0,0,0,0, true,  {0.11f, 0.15f}, 0.60f, {0.20f, 0.30f}, {0.78f, 0.90f, 1.20f}, false, 0.f, false, {}, {}, false, false},
    // Thresher
    {{0.12f, 0.27f, 0.36f, 0.20f}, true,  {0.37f, 0.41f, 0.44f, 0.045f}, 0.000f, {0.24f, 0.32f}, 0.30f, {0.45f, 0.47f},
     false, 0,0,0,0, true,  {0.05f, 0.10f}, 0.60f, {0.11f, 0.18f}, {1.00f, 0.90f, 1.08f}, false, 0.f, false, {}, {}, false, false},
    // Nurse
    {{0.16f, 0.34f, 0.40f, 0.17f}, false, {0.45f, 0.52f, 0.55f, 0.075f}, 0.000f, {0.50f, 0.58f}, 0.30f, {0.63f, 0.69f},
     false, 0,0,0,0, true,  {0.05f, 0.075f}, 0.60f, {0.14f, 0.22f}, {1.10f, 0.96f, 0.76f}, false, 0.f, false, {}, {}, false, false},
    // Whale
    {{0.17f, 0.36f, 0.52f, 0.30f}, false, {0.60f, 0.68f, 0.74f, 0.070f}, 0.000f, {0.47f, 0.57f}, 0.16f, {0.74f, 0.77f},
     false, 0,0,0,0, true,  {0.035f, 0.062f}, 0.80f, {0.11f, 0.20f}, {0.80f, 0.92f, 1.12f}, true, 0.024f,
     true, {0.99f, 0.27f, 0.85f, 0.965f}, {0.985f, 0.17f, 0.865f, 0.96f}, true, true},
};

// ---------------------------------------------------------------- Entities
struct Fish {
    float x = 0, y = 0, vx = 0, vy = 0;
    int species = 0;
    float alarm = 0.f;
    bool alive = true;
    float respawnAt = 0.f;
    float phase = 0.f;
    float turn = 0.f;
    float depth = 0.8f;
    float millDir = 1.f;
};

struct Shark {
    int id = 1;
    SharkKind kind = SharkKind::Classic;
    float length = 240.f;
    float nodes[SHARK_NODES * 2]{};
    float heading = 0.f;
    float speed = 30.f;
    float phase = 0.f;
    float turn = 0.f;
    float hunger = 0.5f;
    float wander = 0.f;
    float orbitDir = 1.f;
    float orbitRadius = 200.f;
    int targetIdx = -1;
    float retargetAt = 0.f;
    float depth = 1.f;
};

struct WorldEvent {
    bool isEat = false;
    float x = 0.f, y = 0.f;
};

// ---------------------------------------------------------------- Combined Ocean Simulation & Direct2D ASCII Renderer
class OceanBackdrop {
public:
    // Fixed cell flags matching ascii-sharks renderer.ts
    static constexpr uint8_t FLAG_BODY  = 1;
    static constexpr uint8_t FLAG_EDGE  = 2;
    static constexpr uint8_t FLAG_FIN   = 3;
    static constexpr uint8_t FLAG_RIDGE = 4;
    static constexpr uint8_t FLAG_EYE   = 5;
    static constexpr uint8_t FLAG_MARK  = 6;
    static constexpr uint8_t FLAG_SPOT  = 7;
    static constexpr uint8_t FLAG_FLECK = 8;
    static constexpr uint8_t FLAG_MOUTH = 9;

    // 19 ASCII / Latin-1 glyphs used across fish, sharks, and eat heat
    static constexpr int GLYPH_COUNT = 19;
    static constexpr uint32_t GLYPH_CPS[GLYPH_COUNT] = {
        ':', ';', 't', '%', 'S', 'X', '8', '#', '@', // 0..8  SKIN_RAMP
        '.', '\'', ',', '`',                         // 9..12 EDGE_LIGHT
        'o',                                         // 13    EYE / SPOT
        0x00B0u,                                     // 14    ° (SPOT/FLECK)
        0x00B7u,                                     // 15    · (FLECK/HEAT_COOL)
        '=',                                         // 16    MOUTH
        '-',                                         // 17    FISH
        '*',                                         // 18    HEAT_HOT
    };

    void release(gfx::Gfx& g) {
        g.freeBitmap(bmp_);
        imgW_ = imgH_ = cols_ = rows_ = cw_ = ch_ = 0;
        viewW_ = viewH_ = 0.f;
        dirtyCells_.clear();
    }

    // Configures viewport, grid metrics, cached DirectWrite glyph atlas, and initial settled ecosystem.
    void ensureReady(gfx::Gfx& g, float W, float H, bool portrait, float ember) {
        const int newCw = clampi((int)std::lround((double)W / 124.0), 8, 13);
        const int newCh = std::max(12, (int)std::lround((double)newCw * 1.45));
        const int newCols = std::max(32, (int)std::ceil((double)W / (double)newCw));
        const int newRows = std::max(24, (int)std::ceil((double)H / (double)newCh));
        const int newImgW = newCols * newCw;
        const int newImgH = newRows * newCh;
        const bool eb = ember > 0.15f;

        const bool gridChanged = (newCols != cols_ || newRows != rows_ || newCw != cw_ || newCh != ch_ || !bmp_.bmp);
        const bool sizeChanged = (std::fabs(W - viewW_) > 1.f || std::fabs(H - viewH_) > 1.f || portrait != portrait_);
        const bool glyphsNeedRebuild = (newCw != atlasCw_ || newCh != atlasCh_);

        viewW_ = W;
        viewH_ = H;
        portrait_ = portrait;

        if (glyphsNeedRebuild) {
            atlasCw_ = newCw;
            atlasCh_ = newCh;
            const float fontSize = std::max(8.f, std::round((float)newCh * 0.74f));
            for (int k = 0; k < GLYPH_COUNT; ++k) {
                g.rasterizeGlyphMask(gfx::F_MONO_M, fontSize, GLYPH_CPS[k], newCw, newCh, glyphMasks_[k]);
            }
        }

        if (gridChanged || eb != emberBg_) {
            cols_ = newCols;
            rows_ = newRows;
            cw_ = newCw;
            ch_ = newCh;
            imgW_ = newImgW;
            imgH_ = newImgH;
            emberBg_ = eb;

            const size_t n = (size_t)cols_ * (size_t)rows_;
            if (gridChanged) {
                energy_.assign(n, 0.f);
                energyTmp_.assign(n, 0.f);
                heat_.assign(n, 0.f);
                sharkFlag_.assign(n, 0);
                sharkShade_.assign(n, 0.f);
                sharkKey_.assign(n, 0);
                sharkDepth_.assign(n, 0.f);
                sharkKind_.assign(n, 0);
                fishStamp_.assign(n, 0);
                fishLevel_.assign(n, 0);
                cellDirtyMark_.assign(n, 0);
                dirtyCells_.clear();
                dirtyCells_.reserve(n / 3u);
            }

            // Build cached clean obsidian-black stage + fine 1px cell grid (exact ascii-sharks dark aesthetic)
            bgPx_.assign((size_t)imgW_ * (size_t)imgH_ * 4u, 0);
            const uint8_t bgR = eb ? 9 : 3;
            const uint8_t bgG = eb ? 3 : 6;
            const uint8_t bgB = eb ? 3 : 12;
            // Subtle cool-tinted 1px grid lines (~5.5% alpha over obsidian)
            const uint8_t grR = eb ? 24 : 15;
            const uint8_t grG = eb ? 6  : 21;
            const uint8_t grB = eb ? 5  : 31;

            for (int y = 0; y < imgH_; ++y) {
                const bool isHLine = (y % ch_) == 0;
                uint8_t* rowPtr = &bgPx_[(size_t)y * (size_t)imgW_ * 4u];
                for (int x = 0; x < imgW_; ++x) {
                    const bool isLine = isHLine || ((x % cw_) == 0);
                    rowPtr[x * 4 + 0] = isLine ? grB : bgB;
                    rowPtr[x * 4 + 1] = isLine ? grG : bgG;
                    rowPtr[x * 4 + 2] = isLine ? grR : bgR;
                    rowPtr[x * 4 + 3] = 255;
                }
            }
            framePx_ = bgPx_;
            dirtyCells_.clear();
            g.updateBitmap(bmp_, framePx_.data(), imgW_, imgH_);
        }

        // Update physical species spacing in pixels
        for (int i = 0; i < 5; ++i) {
            sepX_[i] = SPECIES[i].spacingX * (float)cw_;
            sepY_[i] = SPECIES[i].spacingY * (float)ch_;
        }
        perception_ = std::max((float)ch_ * 3.f, (float)cw_ * 5.5f);
        foreignSep_ = (float)cw_ * 3.f;

        if (!seeded_ || sizeChanged) {
            seedAndWarmup();
        }
    }

    void setClearEllipse(float cx, float cy, float rx, float ry) {
        clearCx_ = cx;
        clearCy_ = cy;
        clearRx_ = std::max(40.f, rx);
        clearRy_ = std::max(30.f, ry);
    }

    void setPointer(float x, float y, bool active) {
        pointerX_ = x;
        pointerY_ = y;
        pointerActive_ = active;
    }

    void splash(float x, float y) {
        events_.push_back({false, x, y});
        constexpr float R = 240.f;
        for (Fish& f : fish_) {
            if (!f.alive) continue;
            const float dx = f.x - x;
            const float dy = f.y - y;
            const float d = std::hypot(dx, dy);
            if (d > R || d < 1e-3f) continue;
            const float k = (1.f - d / R) * 260.f;
            f.vx += (dx / d) * k;
            f.vy += (dy / d) * k;
            f.alarm = 1.f;
        }
    }

    void stepAndRender(gfx::Gfx& g, float dt, bool snapReset, float ember, float opacity,
                       const MoatRect& moat1, const MoatRect& moat2) {
        if (cols_ <= 0 || rows_ <= 0 || !bmp_.bmp) return;

        // Fixed-timestep simulation loop (identical to OceanEngine: 1/60s, max 4 substeps)
        constexpr float STEP = 1.0f / 60.0f;
        constexpr int MAX_STEPS = 4;
        if (!snapReset && dt > 0.f) {
            simAcc_ += std::min(0.1f, dt);
            int steps = 0;
            while (simAcc_ >= STEP && steps < MAX_STEPS) {
                stepWorld(STEP);
                consumeEvents();
                depositWake();
                diffuse(STEP);
                simAcc_ -= STEP;
                ++steps;
            }
            if (steps == MAX_STEPS) simAcc_ = 0.f;
        } else {
            // Single settled frame (--shot or first frame after mode switch)
            consumeEvents();
            depositWake();
            diffuse(STEP);
        }

        // Rasterize sharks & fish onto the discrete ASCII cell grid
        rasterizeSharks(time_);
        markFish();

        // Restore previously touched cells back to the clean grid background
        restoreDirtyCells();

        // Paint active cells (wake dots, eat heat, fish '-', shaded shark blocks + ASCII glyphs)
        paintCells(ember, moat1, moat2);

        g.updateBitmap(bmp_, framePx_.data(), imgW_, imgH_);
        g.drawBitmapRect(bmp_, 0.f, 0.f, (float)imgW_, (float)imgH_, opacity);
    }

private:
    // Deterministic fast PRNG (xorshift32)
    uint32_t rng_ = 0x2027CAFEu;
    float rand01() {
        uint32_t x = rng_;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        rng_ = x;
        return (float)(x >> 8) * (1.0f / 16777216.0f);
    }
    float randRange(float lo, float hi) { return lo + rand01() * (hi - lo); }
    int randInt(int lo, int hi) { return lo + (int)std::floor(rand01() * (float)(hi - lo + 1)); }

    int pickSpecies() {
        float r = rand01() * SPECIES_TOTAL_W;
        for (int i = 0; i < 5; ++i) {
            r -= SPECIES[i].weight;
            if (r <= 0.f) return i;
        }
        return 0;
    }

    static float insetFor(float length) { return length * 0.16f; }

    bool inClearZone(float x, float y) const {
        const float cxW = clearCx_ > 1.f ? clearCx_ : viewW_ * 0.5f;
        const float cyW = clearCy_ > 1.f ? clearCy_ : viewH_ * 0.5f;
        const float rxClear = clearRx_ > 1.f ? clearRx_ : viewW_ * 0.30f;
        const float ryClear = clearRy_ > 1.f ? clearRy_ : viewH_ * 0.16f;
        const float ex = (x - cxW) / rxClear;
        const float ey = (y - cyW) / ryClear;
        return (ex * ex + ey * ey) < 0.95f;
    }

    void fitInFrame(float* nodes, float inset) const {
        float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
        for (int k = 0; k < SHARK_NODES; ++k) {
            const float x = nodes[k * 2], y = nodes[k * 2 + 1];
            if (x < minX) minX = x;
            if (x > maxX) maxX = x;
            if (y < minY) minY = y;
            if (y > maxY) maxY = y;
        }
        const float sx = minX < inset ? inset - minX : (maxX > viewW_ - inset ? viewW_ - inset - maxX : 0.f);
        const float sy = minY < inset ? inset - minY : (maxY > viewH_ - inset ? viewH_ - inset - maxY : 0.f);
        if (sx == 0.f && sy == 0.f) return;
        for (int k = 0; k < SHARK_NODES; ++k) {
            nodes[k * 2] += sx;
            nodes[k * 2 + 1] += sy;
        }
    }

    void seedAndWarmup() {
        // Seed deterministically based on orientation so frame-1 renders look balanced and lush
        rng_ = portrait_ ? 0x2027B055u : 0x2027A5C1u;
        time_ = 0.f;
        simAcc_ = 0.f;
        lastSpawn_ = 0.f;
        events_.clear();
        std::fill(energy_.begin(), energy_.end(), 0.f);
        std::fill(energyTmp_.begin(), energyTmp_.end(), 0.f);
        std::fill(heat_.begin(), heat_.end(), 0.f);

        const float W = viewW_, H = viewH_;
        const float minSide = std::min(W, H);
        // Sleek, legible scale so all sharks cruise cleanly around the countdown & bottom hardware cards
        const float baseLength = clampf(minSide * (portrait_ ? 0.33f : 0.355f), 145.f, 355.f);

        static constexpr SharkSpec CAST_LANDSCAPE[5] = {
            {SharkKind::Whale,       1.00f},
            {SharkKind::GreatHammer, 0.90f},
            {SharkKind::Thresher,    0.86f},
            {SharkKind::Classic,     0.80f},
            {SharkKind::Tiger,       0.74f},
        };
        static constexpr SharkSpec CAST_PORTRAIT[4] = {
            {SharkKind::Whale,       0.94f},
            {SharkKind::GreatHammer, 0.85f},
            {SharkKind::Thresher,    0.80f},
            {SharkKind::Classic,     0.74f},
        };
        // Balanced open-water spawn anchors (fraction of viewport W, H + initial heading radians)
        struct Anchor { float fx, fy, heading, orbitDir; };
        static constexpr Anchor ANCHOR_LAND[5] = {
            {0.24f, 0.21f,  0.18f,  1.f}, // Whale: upper-left sweeping right
            {0.78f, 0.23f,  2.85f, -1.f}, // GreatHammer: upper-right sweeping left
            {0.54f, 0.16f, -0.10f,  1.f}, // Thresher: top-center cruising east
            {0.20f, 0.74f, -0.35f, -1.f}, // Classic: lower-left flank
            {0.76f, 0.72f,  2.75f,  1.f}, // Tiger: lower-right flank
        };
        static constexpr Anchor ANCHOR_PORT[4] = {
            {0.32f, 0.19f,  0.22f,  1.f}, // Whale: upper ocean sweeping right
            {0.72f, 0.27f,  2.95f, -1.f}, // GreatHammer: upper-right sweeping left
            {0.28f, 0.71f,  0.12f, -1.f}, // Thresher: lower ocean sweeping right
            {0.74f, 0.76f,  3.05f,  1.f}, // Classic: lower-right sweeping left
        };
        const SharkSpec* cast = portrait_ ? CAST_PORTRAIT : CAST_LANDSCAPE;
        const Anchor* anchors = portrait_ ? ANCHOR_PORT : ANCHOR_LAND;
        const int sharkCount = portrait_ ? 4 : 5;

        sharks_.clear();
        sharks_.reserve((size_t)sharkCount);
        for (int i = 0; i < sharkCount; ++i) {
            const float length = baseLength * cast[i].size;
            const float inset = insetFor(length);
            const float aspectW = W / std::max(1.f, minSide);
            const float maxRadY = std::max(minSide * 0.18f, H * 0.5f - inset - length * 0.05f);
            const float maxRadX = std::max(minSide * 0.18f, (W * 0.5f - inset) / std::max(0.5f, aspectW * 0.88f));
            const float orbitRadius = std::max(minSide * 0.26f, std::min({minSide * randRange(0.36f, 0.44f), maxRadY, maxRadX}));
            const float x = W * anchors[i].fx;
            const float y = H * anchors[i].fy;
            const float heading = anchors[i].heading;

            Shark sh{};
            sh.id = i + 1;
            sh.kind = cast[i].kind;
            sh.length = length;
            sh.heading = heading;
            sh.speed = 34.f;
            sh.phase = randRange(0.f, TAU_F);
            sh.hunger = randRange(0.22f, 0.65f);
            sh.orbitDir = anchors[i].orbitDir;
            sh.orbitRadius = orbitRadius;
            sh.depth = clampf(cast[i].size, 0.f, 1.f);
            const float seg = length / (float)(SHARK_NODES - 1);
            for (int n = 0; n < SHARK_NODES; ++n) {
                sh.nodes[n * 2]     = x - std::cos(heading) * seg * (float)n;
                sh.nodes[n * 2 + 1] = y - std::sin(heading) * seg * (float)n;
            }
            fitInFrame(sh.nodes, inset);
            sharks_.push_back(sh);
        }
        // Draw smaller (farther) sharks first so closer larger sharks glide cleanly above them
        std::sort(sharks_.begin(), sharks_.end(), [](const Shark& a, const Shark& b) { return a.length < b.length; });

        const int totalFish = clampi((int)std::lround((double)(W * H) / 3300.0), 110, 380);
        fish_.clear();
        fish_.reserve((size_t)totalFish);
        while ((int)fish_.size() < totalFish) {
            const int spIdx = pickSpecies();
            const Species& sp = SPECIES[spIdx];
            const int sz = std::min(randInt(sp.schoolMin, sp.schoolMax), totalFish - (int)fish_.size());
            const float millDir = rand01() < 0.5f ? 1.f : -1.f;
            // Bias initial fish schools slightly toward the open upper/flank/lower ocean channels
            float cx = randRange(W * 0.06f, W * 0.94f);
            float cy = randRange(H * 0.08f, H * 0.88f);
            for (int tries = 0; tries < 3 && inClearZone(cx, cy); ++tries) {
                cx = randRange(W * 0.06f, W * 0.94f);
                cy = randRange(H * 0.08f, H * 0.88f);
            }
            const float dir = (rand01() < 0.5f ? 0.f : PI_F) + randRange(-0.5f, 0.5f);
            const float spread = std::sqrt((float)std::max(1, sz));
            for (int k = 0; k < sz; ++k) {
                Fish f{};
                f.x = clampf(cx + randRange(-1.f, 1.f) * sepX_[spIdx] * spread, 12.f, W - 12.f);
                f.y = clampf(cy + randRange(-1.f, 1.f) * sepY_[spIdx] * spread * 0.6f, 12.f, H - 12.f);
                f.vx = std::cos(dir) * sp.cruise;
                f.vy = std::sin(dir) * sp.cruise;
                f.species = spIdx;
                f.phase = randRange(0.f, TAU_F);
                f.depth = randRange(0.55f, 1.f);
                f.millDir = millDir;
                fish_.push_back(f);
            }
        }
        bucketNext_.assign(fish_.size(), -1);
        seeded_ = true;

        // Warm up ecosystem (~2.6s) so schools organize, shark spines curve organically, and cyan wakes trail crisply on frame 1
        constexpr float STEP = 1.0f / 60.0f;
        for (int i = 0; i < 160; ++i) {
            stepWorld(STEP);
            if (i >= 115) {
                consumeEvents();
                depositWake();
                diffuse(STEP);
            } else {
                events_.clear();
            }
        }
    }

    // ---------------------------------------------------------------- Spatial Hash & Physics Step
    int bucketOf(float x, float y) const {
        const float sz = perception_;
        const int c = clampi((int)std::floor(x / sz) + 2, 0, bucketCols_ - 1);
        const int r = clampi((int)std::floor(y / sz) + 2, 0, bucketRows_ - 1);
        return r * bucketCols_ + c;
    }

    void rebuildHash() {
        const float sz = perception_;
        bucketCols_ = (int)std::ceil(viewW_ / sz) + 4;
        bucketRows_ = (int)std::ceil(viewH_ / sz) + 4;
        const size_t n = (size_t)bucketCols_ * (size_t)bucketRows_;
        bucketHead_.assign(n, -1);
        bucketCount_.assign(n, 0);
        if (bucketNext_.size() != fish_.size()) bucketNext_.resize(fish_.size(), -1);
        for (size_t i = 0; i < fish_.size(); ++i) {
            const Fish& f = fish_[i];
            if (!f.alive) continue;
            const int b = bucketOf(f.x, f.y);
            bucketNext_[i] = bucketHead_[b];
            bucketHead_[b] = (int)i;
            ++bucketCount_[b];
        }
    }

    void stepWorld(float dt) {
        time_ += dt;
        rebuildHash();
        stepFish(dt);
        stepSharks(dt);
        respawnFish();
    }

    void stepFish(float dt) {
        constexpr float FISH_SEPARATION_K = 420.f;
        constexpr float FISH_ALIGN_K = 1.4f;
        constexpr float FISH_COHESION_K = 1.0f;
        constexpr float FISH_FLEE_K = 1100.f;
        constexpr float BLIND_COS = -0.6f;

        const float W = viewW_, H = viewH_;
        const float R = perception_, R2 = R * R;
        const float calmDecay = std::exp(-dt * 0.7f);
        const float contagion = std::min(1.f, dt * 6.f);
        const int fishN = (int)fish_.size();

        for (int i = 0; i < fishN; ++i) {
            Fish& f = fish_[i];
            if (!f.alive) continue;
            const Species& sp = SPECIES[f.species];
            const float spread = 1.f + 1.8f * f.alarm;
            const float sepX = sepX_[f.species] * spread;
            const float sepY = sepY_[f.species] * spread;

            const float speed = std::max(1e-3f, std::hypot(f.vx, f.vy));
            const float hx = f.vx / speed;
            const float hy = f.vy / speed;

            float ax = 0.f, ay = 0.f;
            float sx = 0.f, sy = 0.f;
            float avx = 0.f, avy = 0.f;
            float cx = 0.f, cy = 0.f;
            int n = 0;
            float neighbourAlarm = 0.f;

            const int bc = clampi((int)std::floor(f.x / R) + 2, 0, bucketCols_ - 1);
            const int br = clampi((int)std::floor(f.y / R) + 2, 0, bucketRows_ - 1);
            const int r0 = std::max(0, br - 1), r1 = std::min(bucketRows_ - 1, br + 1);
            const int c0 = std::max(0, bc - 1), c1 = std::min(bucketCols_ - 1, bc + 1);

            for (int r = r0; r <= r1; ++r) {
                for (int c = c0; c <= c1; ++c) {
                    int j = bucketHead_[(size_t)(r * bucketCols_ + c)];
                    while (j != -1) {
                        if (j != i) {
                            const Fish& o = fish_[(size_t)j];
                            const float dx = o.x - f.x;
                            const float dy = o.y - f.y;
                            const float d2 = dx * dx + dy * dy;
                            if (d2 < R2 && d2 > 1e-6f) {
                                const float d = std::sqrt(d2);
                                if ((dx * hx + dy * hy) / d > BLIND_COS) {
                                    const float qx = dx / sepX;
                                    const float qy = dy / sepY;
                                    const float q2 = qx * qx + qy * qy;
                                    if (q2 < 1.f) {
                                        const float q = std::max(1e-3f, std::sqrt(q2));
                                        const float k = (1.f - q) / q;
                                        sx -= qx * k;
                                        sy -= qy * k;
                                    }
                                    if (o.species == f.species) {
                                        avx += o.vx; avy += o.vy;
                                        cx += dx; cy += dy;
                                        ++n;
                                    } else if (d < foreignSep_) {
                                        const float k = ((1.f - d / foreignSep_) / d) * 0.6f;
                                        sx -= dx * k;
                                        sy -= dy * k;
                                    }
                                    if (o.alarm > neighbourAlarm) neighbourAlarm = o.alarm;
                                }
                            }
                        }
                        j = bucketNext_[(size_t)j];
                    }
                }
            }

            ax += sx * FISH_SEPARATION_K;
            ay += sy * FISH_SEPARATION_K;
            if (n > 0) {
                const float invN = 1.f / (float)n;
                const float alignK = FISH_ALIGN_K * sp.align;
                const float cohesionK = FISH_COHESION_K * sp.cohesion * (1.f - 0.8f * f.alarm);
                ax += (avx * invN - f.vx) * alignK + (cx * invN) * cohesionK;
                ay += (avy * invN - f.vy) * alignK + (cy * invN) * cohesionK;
                if (sp.mill > 0.f) {
                    const float cl = std::max(1.f, std::hypot(cx, cy));
                    ax += (-cy / cl) * f.millDir * sp.mill * (1.f - f.alarm);
                    ay += ( cx / cl) * f.millDir * sp.mill * (1.f - f.alarm);
                }
            }

            // Predators: fountain evasion around sharks' front halves
            float fear = 0.f;
            for (const Shark& sh : sharks_) {
                const float fearR = sh.length * 0.6f + 60.f;
                float best = 1e18f, bx = 0.f, by = 0.f;
                for (int k = 0; k <= 12; k += 3) {
                    const float nx = sh.nodes[k * 2];
                    const float ny = sh.nodes[k * 2 + 1];
                    const float dx = f.x - nx, dy = f.y - ny;
                    const float d2 = dx * dx + dy * dy;
                    if (d2 < best) { best = d2; bx = nx; by = ny; }
                }
                const float d = std::sqrt(best);
                if (d >= fearR || d < 1e-3f) continue;
                float w = 1.f - d / fearR;
                w *= w;
                const float awayX = (f.x - bx) / d;
                const float awayY = (f.y - by) / d;
                const float shx = std::cos(sh.heading);
                const float shy = std::sin(sh.heading);
                const float side = (shx * (f.y - sh.nodes[1]) - shy * (f.x - sh.nodes[0])) >= 0.f ? 1.f : -1.f;
                ax += (awayX * 0.7f - shy * side * 0.9f) * FISH_FLEE_K * w;
                ay += (awayY * 0.7f + shx * side * 0.9f) * FISH_FLEE_K * w;
                fear = std::max(fear, std::sqrt(w));
            }

            if (pointerActive_) {
                constexpr float PR = 130.f;
                const float dx = f.x - pointerX_;
                const float dy = f.y - pointerY_;
                const float d = std::hypot(dx, dy);
                if (d < PR && d > 1e-3f) {
                    const float u = 1.f - d / PR;
                    const float w = u * u;
                    ax += (dx / d) * FISH_FLEE_K * w;
                    ay += (dy / d) * FISH_FLEE_K * w;
                    fear = std::max(fear, u * 0.8f);
                }
            }

            float alarm = std::max(f.alarm * calmDecay, fear);
            const float relayed = neighbourAlarm * 0.86f;
            if (relayed > alarm) alarm += (relayed - alarm) * contagion;
            f.alarm = alarm;

            constexpr float M = 36.f;
            if (f.x < M) ax += (M - f.x) * 7.f;
            else if (f.x > W - M) ax -= (f.x - (W - M)) * 7.f;
            if (f.y < M) ay += (M - f.y) * 7.f;
            else if (f.y > H - M) ay -= (f.y - (H - M)) * 7.f;

            float curX = 0.f, curY = 0.f;
            oceanCurrent(f.x, f.y, time_, curX, curY);
            ax += curX * 0.5f + (rand01() - 0.5f) * sp.jitter;
            ay += curY * 0.5f + (rand01() - 0.5f) * sp.jitter;
            ay -= f.vy * sp.verticalDrag * (1.f - 0.7f * f.alarm);

            const float preferred = sp.cruise * (1.f + 1.3f * f.alarm);
            ax += (preferred - speed) * hx * 1.6f;
            ay += (preferred - speed) * hy * 1.6f;

            const float before = std::atan2(f.vy, f.vx);
            f.vx += ax * dt;
            f.vy += ay * dt;
            const float maxSpd = sp.maxSpeed * (1.f + 1.8f * f.alarm);
            const float s = std::hypot(f.vx, f.vy);
            if (s > maxSpd) {
                f.vx *= maxSpd / s; f.vy *= maxSpd / s;
            } else if (s < sp.minSpeed && s > 1e-3f) {
                f.vx *= sp.minSpeed / s; f.vy *= sp.minSpeed / s;
            }
            f.turn += (angleDiff(before, std::atan2(f.vy, f.vx)) / dt - f.turn) * std::min(1.f, dt * 8.f);
            f.phase += dt * (7.f + std::hypot(f.vx, f.vy) * 0.12f);
            f.x = clampf(f.x + f.vx * dt, -60.f, W + 60.f);
            f.y = clampf(f.y + f.vy * dt, -60.f, H + 60.f);
        }
    }

    int findPrey(const Shark& sh) const {
        const float range = sh.length * 0.9f + 160.f;
        const float hx = sh.nodes[0], hy = sh.nodes[1];
        const float fx = std::cos(sh.heading), fy = std::sin(sh.heading);
        const float inset = insetFor(sh.length);
        int best = -1;
        float bestScore = 1e18f;
        float currentScore = 1e18f;

        for (int i = 0; i < (int)fish_.size(); ++i) {
            const Fish& f = fish_[(size_t)i];
            if (!f.alive) continue;
            if (f.x < inset || f.x > viewW_ - inset || f.y < inset || f.y > viewH_ - inset) continue;
            const float dx = f.x - hx, dy = f.y - hy;
            const float d = std::hypot(dx, dy);
            if (d > range || d < 1e-3f) continue;
            const float cs = (dx * fx + dy * fy) / d;
            if (cs < 0.2f) continue;
            const int crowd = (int)bucketCount_[(size_t)bucketOf(f.x, f.y)];
            float score = d * (1.f + (1.f - cs) * 0.8f) * (1.f + (float)crowd * 0.07f);
            // Strongly prefer prey swimming in the open ocean around the countdown rather than directly behind the digits
            if (inClearZone(f.x, f.y)) score *= 3.5f;
            if (score < bestScore) { bestScore = score; best = i; }
            if (i == sh.targetIdx) currentScore = score;
        }
        if (sh.targetIdx >= 0 && currentScore < bestScore * 1.3f) return sh.targetIdx;
        return best;
    }

    void stepSharks(float dt) {
        const float W = viewW_, H = viewH_;
        const float minSide = std::min(W, H);
        const float cxW = clearCx_ > 1.f ? clearCx_ : W * 0.5f;
        const float cyW = clearCy_ > 1.f ? clearCy_ : H * 0.5f;
        const float rxClear = clearRx_ > 1.f ? clearRx_ : W * 0.30f;
        const float ryClear = clearRy_ > 1.f ? clearRy_ : H * 0.16f;

        for (Shark& sh : sharks_) {
            const float L = sh.length;
            float* nodes = sh.nodes;
            const float hx = nodes[0], hy = nodes[1];

            sh.hunger = std::min(1.f, sh.hunger + dt * 0.03f);
            float dx = std::cos(sh.heading);
            float dy = std::sin(sh.heading);

            sh.wander = clampf(sh.wander + (rand01() - 0.5f) * dt * 3.2f, -1.1f, 1.1f);
            dx += std::cos(sh.heading + sh.wander) * 0.45f;
            dy += std::sin(sh.heading + sh.wander) * 0.45f;

            if (time_ >= sh.retargetAt) {
                sh.targetIdx = findPrey(sh);
                sh.retargetAt = time_ + 0.45f;
            }
            bool hunting = false;
            float closing = 0.f;
            if (sh.targetIdx >= 0 && sh.targetIdx < (int)fish_.size() && fish_[(size_t)sh.targetIdx].alive && sh.hunger > 0.3f) {
                const Fish& t = fish_[(size_t)sh.targetIdx];
                const float tx = t.x + t.vx * 0.35f - hx;
                const float ty = t.y + t.vy * 0.35f - hy;
                const float d = std::max(1.f, std::hypot(tx, ty));
                const float w = 1.4f + 2.6f * sh.hunger;
                dx += (tx / d) * w;
                dy += (ty / d) * w;
                hunting = true;
                closing = clampf(1.f - d / (L * 0.9f), 0.f, 1.f);
            } else {
                const float rx = (hx - cxW) / std::max(0.5f, W / std::max(1.f, minSide));
                const float ry = hy - cyW;
                const float r = std::max(1.f, std::hypot(rx, ry));
                const float radius = sh.orbitRadius * (1.f + 0.15f * std::sin(time_ * 0.05f + (float)sh.id));
                const float radial = clampf((radius - r) / std::max(1.f, radius), -1.f, 1.f);
                dx += ((-ry / r) * sh.orbitDir + (rx / r) * radial * 0.9f) * 0.55f;
                dy += (( rx / r) * sh.orbitDir + (ry / r) * radial * 0.9f) * 0.55f;
            }

            // Separation from other sharks
            for (const Shark& other : sharks_) {
                if (&other == &sh) continue;
                for (int k = 0; k < SHARK_NODES; k += 4) {
                    const float ox = hx - other.nodes[k * 2];
                    const float oy = hy - other.nodes[k * 2 + 1];
                    const float d = std::hypot(ox, oy);
                    const float range = (L + other.length) * 0.45f;
                    if (d < range && d > 1e-3f) {
                        const float w = (1.f - d / range) * 3.f;
                        dx += (ox / d) * w;
                        dy += (oy / d) * w;
                    }
                }
            }

            // Keep the giant countdown numerals cleanly framed in a clear pool so sharks patrol prominently around them
            const float ex = (hx - cxW) / rxClear;
            const float ey = (hy - cyW) / ryClear;
            const float e2 = ex * ex + ey * ey;
            if (e2 < 1.f) {
                const float e = std::max(1e-3f, std::sqrt(e2));
                const float w = (1.f - e) * (hunting ? 3.4f : 4.8f);
                dx += (ex / e) * w;
                dy += (ey / e) * w;
            }

            // Smooth full-frame containment so sharks stay gracefully inside the display without squeezing into center
            const float inset = insetFor(L);
            const float band = L * 0.48f;
            float minX = hx, maxX = hx, minY = hy, maxY = hy;
            for (int k = 1; k < SHARK_NODES; ++k) {
                const float x = nodes[k * 2], y = nodes[k * 2 + 1];
                if (x < minX) minX = x; else if (x > maxX) maxX = x;
                if (y < minY) minY = y; else if (y > maxY) maxY = y;
            }
            float px = 0.f, py = 0.f;
            if (minX - inset < band) px += 1.f - (minX - inset) / band;
            if (W - inset - maxX < band) px -= 1.f - (W - inset - maxX) / band;
            if (minY - inset < band) py += 1.f - (minY - inset) / band;
            if (H - inset - maxY < band) py -= 1.f - (H - inset - maxY) / band;
            const float m = std::hypot(px, py);
            if (m > 1e-3f) {
                const float w = std::sqrt(std::min(1.f, m)) * 8.f;
                dx += (px / m) * w;
                dy += (py / m) * w;
            }

            const float desired = std::atan2(dy, dx);
            const float agility = std::min(hunting ? (1.7f + closing) : 0.8f, sh.speed / std::max(1.f, L * 0.22f));
            const float maxTurn = agility * dt;
            const float turned = clampf(angleDiff(sh.heading, desired), -maxTurn, maxTurn);
            sh.heading += turned;
            sh.turn += (turned / dt - sh.turn) * std::min(1.f, dt * 3.f);

            const float cruise = 30.f + L * 0.04f;
            const float targetSpd = hunting ? cruise * (1.45f + closing * 1.5f) : cruise;
            sh.speed += (targetSpd - sh.speed) * std::min(1.f, dt * 1.1f);
            sh.phase += dt * (2.f + sh.speed / 24.f);

            nodes[0] = clampf(nodes[0] + std::cos(sh.heading) * sh.speed * dt, inset, W - inset);
            nodes[1] = clampf(nodes[1] + std::sin(sh.heading) * sh.speed * dt, inset, H - inset);

            const float seg = L / (float)(SHARK_NODES - 1);
            constexpr float MAX_BEND = 0.16f;
            float prevAngle = sh.heading + PI_F;
            for (int k = 1; k < SHARK_NODES; ++k) {
                const float ppx = nodes[(k - 1) * 2];
                const float ppy = nodes[(k - 1) * 2 + 1];
                float ang = std::atan2(nodes[k * 2 + 1] - ppy, nodes[k * 2] - ppx);
                ang = prevAngle + clampf(angleDiff(prevAngle, ang), -MAX_BEND, MAX_BEND);
                nodes[k * 2]     = ppx + std::cos(ang) * seg;
                nodes[k * 2 + 1] = ppy + std::sin(ang) * seg;
                prevAngle = ang;
            }
            fitInFrame(nodes, inset);

            if (sh.hunger > 0.15f) {
                const float mouthR = L * 0.05f + 8.f;
                const float mouthR2 = mouthR * mouthR;
                const float mx = nodes[0], my = nodes[1];
                for (Fish& f : fish_) {
                    if (!f.alive) continue;
                    const float fdx = f.x - mx, fdy = f.y - my;
                    if (fdx * fdx + fdy * fdy < mouthR2) {
                        f.alive = false;
                        f.respawnAt = time_ + randRange(3.f, 8.f);
                        sh.hunger = std::max(0.f, sh.hunger - 0.16f);
                        events_.push_back({true, f.x, f.y});
                    }
                }
            }
        }
    }

    void respawnFish() {
        std::vector<int> due;
        for (int i = 0; i < (int)fish_.size(); ++i) {
            if (!fish_[(size_t)i].alive && fish_[(size_t)i].respawnAt <= time_) due.push_back(i);
        }
        if (due.empty()) return;
        if (due.size() < 6 && time_ - lastSpawn_ < 9.f) return;
        lastSpawn_ = time_;

        const int side = randInt(0, 3);
        const float along = randRange(0.15f, 0.85f);
        const float x = (side == 0) ? -20.f : (side == 1 ? viewW_ + 20.f : along * viewW_);
        const float y = (side == 2) ? -20.f : (side == 3 ? viewH_ + 20.f : along * viewH_);
        const float inward = std::atan2(viewH_ * 0.5f - y, viewW_ * 0.5f - x) + randRange(-0.5f, 0.5f);
        const int spIdx = pickSpecies();
        const Species& sp = SPECIES[spIdx];
        const float millDir = rand01() < 0.5f ? 1.f : -1.f;
        const int count = std::min((int)due.size(), sp.schoolMax);
        for (int k = 0; k < count; ++k) {
            Fish& f = fish_[(size_t)due[(size_t)k]];
            f.alive = true;
            f.species = spIdx;
            f.alarm = 0.f;
            f.turn = 0.f;
            f.millDir = millDir;
            f.x = x + randRange(-1.f, 1.f) * perception_;
            f.y = y + randRange(-1.f, 1.f) * perception_;
            f.vx = std::cos(inward) * sp.cruise * 1.4f;
            f.vy = std::sin(inward) * sp.cruise * 1.4f;
        }
    }

    // ---------------------------------------------------------------- Wake & Heat Field
    int cellIndex(float x, float y) const {
        const int c = (int)std::floor(x / (float)cw_);
        const int r = (int)std::floor(y / (float)ch_);
        if (c < 0 || r < 0 || c >= cols_ || r >= rows_) return -1;
        return r * cols_ + c;
    }

    void stampField(std::vector<float>& field, float x, float y, int radius, float amount) {
        const int c0 = (int)std::floor(x / (float)cw_);
        const int r0 = (int)std::floor(y / (float)ch_);
        for (int r = r0 - radius; r <= r0 + radius; ++r) {
            if (r < 0 || r >= rows_) continue;
            for (int c = c0 - radius; c <= c0 + radius; ++c) {
                if (c < 0 || c >= cols_) continue;
                const float d = std::hypot((float)(c - c0), (float)(r - r0) * 1.4f);
                if (d > (float)radius + 0.5f) continue;
                const size_t i = (size_t)(r * cols_ + c);
                field[i] = std::min(1.6f, field[i] + amount * (1.f - d / (float)(radius + 1)));
            }
        }
    }

    void consumeEvents() {
        for (const WorldEvent& e : events_) {
            if (e.isEat) {
                stampField(heat_, e.x, e.y, 2, 1.0f);
                stampField(energy_, e.x, e.y, 3, 0.9f);
            } else {
                stampField(energy_, e.x, e.y, 6, 1.4f);
            }
        }
        events_.clear();
    }

    void depositWake() {
        for (const Fish& f : fish_) {
            if (!f.alive) continue;
            const int i = cellIndex(f.x, f.y);
            if (i >= 0) energy_[(size_t)i] = std::min(1.6f, energy_[(size_t)i] + 0.030f + f.alarm * 0.075f);
        }
        for (const Shark& sh : sharks_) {
            for (int k = SHARK_NODES - 7; k < SHARK_NODES; ++k) {
                const int i = cellIndex(sh.nodes[k * 2], sh.nodes[k * 2 + 1]);
                if (i >= 0) energy_[(size_t)i] = std::min(1.6f, energy_[(size_t)i] + 0.14f + sh.speed * 0.0022f);
            }
        }
        if (pointerActive_) {
            stampField(energy_, pointerX_, pointerY_, 1, 0.16f);
        }
    }

    void diffuse(float dt) {
        const float decay = std::exp(-dt * 1.5f);
        for (int r = 0; r < rows_; ++r) {
            const int base = r * cols_;
            const int up = (r > 0) ? (base - cols_) : base;
            const int dn = (r < rows_ - 1) ? (base + cols_) : base;
            for (int c = 0; c < cols_; ++c) {
                const int i = base + c;
                const float cur = energy_[(size_t)i];
                const float l  = (c > 0) ? energy_[(size_t)(i - 1)] : cur;
                const float rt = (c < cols_ - 1) ? energy_[(size_t)(i + 1)] : cur;
                const float u  = energy_[(size_t)(up + c)];
                const float d  = energy_[(size_t)(dn + c)];
                energyTmp_[(size_t)i] = (cur * 4.f + l + rt + u + d) * 0.125f * decay;
            }
        }
        energy_.swap(energyTmp_);
        const float heatDecay = std::exp(-dt * 2.2f);
        for (float& h : heat_) h *= heatDecay;
    }

    // ---------------------------------------------------------------- Shark Supersampled Rasterizer
    uint8_t spotted(float s, float v, float L) const {
        if (s < 0.03f || s > 0.84f) return 0;
        const bool head = s < 0.20f;
        const float pu = (float)cw_ * (head ? 1.5f : 1.9f);
        const float pv = (float)ch_ * (head ? 1.15f : 1.45f);
        const float gu = (s * L) / pu;
        const float gv = v / pv;
        const int cu = (int)std::floor(gu);
        const int cv = (int)std::floor(gv);
        if (hash3(cu, cv, 29) < 0.14f) return 0;
        const float du = (gu - (float)cu - 0.25f - 0.5f * hash3(cu, cv, 5)) * pu;
        const float dv = (gv - (float)cv - 0.25f - 0.5f * hash3(cu, cv, 17)) * pv;
        const float r = head ? 3.2f : 4.1f;
        if (du * du + dv * dv >= r * r) return 0;
        return head ? FLAG_FLECK : FLAG_SPOT;
    }

    bool marked(SharkKind kind, int sharkId, float s, float v, float L, float across) const {
        if (kind == SharkKind::Tiger) {
            if (s < 0.20f || s > 0.90f || across > 0.85f) return false;
            const float wobble = 0.35f * std::sin((v / L) * 25.f + s * 5.f);
            const float bar = std::sin(s * TAU_F * 9.f + wobble);
            return bar > (0.65f - 0.5f * smooth(0.20f, 0.42f, s) + 0.4f * smooth(0.80f, 0.90f, s));
        }
        if (kind == SharkKind::Zebra) {
            if (s < 0.07f) return false;
            const float gu = (s * L) / (L * 0.06f);
            const float gv = v / (L * 0.045f);
            const int cu = (int)std::floor(gu);
            const int cv = (int)std::floor(gv);
            const float jx = hash3(cu, cv, sharkId) * 0.5f + 0.25f;
            const float jy = hash3(cu, cv, sharkId + 11) * 0.5f + 0.25f;
            const float dx = gu - (float)cu - jx;
            const float dy = gv - (float)cv - jy;
            return dx * dx + dy * dy < 0.08f;
        }
        return false;
    }

    bool sampleShark(float px, float py, float L, SharkKind kind, int sharkId) {
        float best = 1e18f;
        float bestS = 0.f;
        float bestSign = 1.f;
        float bestNx = 0.f, bestNy = 0.f;
        bool ahead = false;

        for (int k = 0; k < SHARK_NODES - 1; ++k) {
            const SpineSeg& sg = spineSegs_[k];
            const float rx = px - sg.ax;
            const float ry = py - sg.ay;
            const float raw = (rx * sg.sx + ry * sg.sy) * sg.invLen2;
            const float u = clampf(raw, 0.f, 1.f);
            const float dx = rx - sg.sx * u;
            const float dy = ry - sg.sy * u;
            const float d2 = dx * dx + dy * dy;
            if (d2 < best) {
                best = d2;
                bestS = (arc_[k] + u * sg.len) * invArcTotal_;
                bestSign = (sg.sx * ry - sg.sy * rx) >= 0.f ? 1.f : -1.f;
                bestNx = -sg.sy * sg.invLen * bestSign;
                bestNy =  sg.sx * sg.invLen * bestSign;
                ahead = (k == 0 && raw < 0.f);
            }
        }

        const float a = std::sqrt(best);
        const float s = bestS;
        const float u = s * L;
        const SharkShape& shape = SHAPES[(int)kind];
        const float w = speciesHalfWidth(kind, s) * L;
        hitDist_ = a;
        hitS_ = s;
        hitV_ = a * bestSign;

        if (shape.flatHead && ahead) return false;

        if (shape.hasHead && u < L * (shape.headSweep + shape.headDepth + shape.headNotch)) {
            const float span = L * shape.headSpan;
            const float r = a / std::max(1e-3f, span);
            const float front = L * shape.headSweep * r * r + L * shape.headNotch * std::max(0.f, 1.f - r / 0.14f);
            const float depth = L * shape.headDepth * (1.f - 0.2f * r * r * r * r);
            if (r <= 1.f && u >= front && u <= front + depth) {
                hitFlag_ = (r > 0.84f) ? FLAG_EYE : FLAG_BODY;
                hitShade_ = (r > 0.84f) ? 0.f : (0.62f - 0.2f * r + (u < front + L * 0.012f ? 0.1f : 0.f));
                return true;
            }
        }

        if (a <= w) {
            const float across = a / std::max(1e-3f, w);
            const float facing = (bestNx * -0.6f + bestNy * -0.8f) * across;
            float shade = 0.58f - across * across * 0.42f + facing * 0.26f;
            uint8_t flag = FLAG_BODY;
            const uint8_t spot = shape.spots ? spotted(s, a * bestSign, L) : 0;

            if (shape.mouth > 0.f && s < shape.mouth && across < 0.86f) {
                flag = FLAG_MOUTH; shade = 0.f;
            } else if (s > shape.dorsal[0] && s < shape.dorsal[1] && across < shape.dorsalAcross) {
                flag = FLAG_RIDGE; shade = 1.f;
            } else if (s > shape.secondDorsal[0] && s < shape.secondDorsal[1] && across < 0.40f) {
                shade = std::max(shade, 0.82f);
            } else if (shape.hasEye && s > shape.eye[0] && s < shape.eye[1] && across > shape.eyeAcross) {
                flag = FLAG_EYE; shade = 0.f;
            } else if (s > shape.gills[0] && s < shape.gills[1] && across > 0.58f) {
                const int slit = (int)std::floor(((s - shape.gills[0]) / std::max(1e-4f, shape.gills[1] - shape.gills[0])) * 5.f);
                if ((slit & 1) == 0) shade *= 0.45f;
            } else if (spot) {
                flag = spot;
            } else if (!shape.flatHead && s < 0.05f) {
                shade = std::max(shade, 0.70f);
            } else if (kind == SharkKind::Zebra && s > 0.08f && s < 0.55f && (across < 0.10f || std::fabs(across - 0.60f) < 0.08f)) {
                shade = std::max(shade, 0.80f);
            } else if (shape.ridges && s > 0.20f && s < 0.80f && (across < 0.09f || std::fabs(across - 0.50f) < 0.07f)) {
                shade = std::min(1.f, shade + 0.14f);
            } else if (marked(kind, sharkId, s, a * bestSign, L, across)) {
                flag = FLAG_MARK;
            }
            hitFlag_ = flag;
            hitShade_ = shade;
            return true;
        }

        const float tip = (bestSign > 0.f) ? finTipRight_ : finTipLeft_;
        const float p0 = shape.pec[0], p1 = shape.pec[1], p2 = shape.pec[2];
        if (inTriangle(u, a, L * p0, 0.f, L * p1, 0.f, L * p2, tip) &&
            !(shape.falcate && inTriangle(u, a, L * p1, 0.f, L * (p1 + (p2 - p1) * 0.33f), tip * 0.55f, L * p2, tip))) {
            if (shape.spots) {
                const uint8_t sp = spotted(s, a * bestSign, L);
                hitFlag_ = sp ? sp : FLAG_FIN;
            } else {
                hitFlag_ = marked(kind, sharkId, s, a * bestSign, L, 0.f) ? FLAG_MARK : FLAG_FIN;
            }
            hitShade_ = 0.38f + 0.22f * (1.f - clampf(a / std::max(1e-3f, tip), 0.f, 1.f));
            return true;
        }

        const float v0 = shape.pel[0], v1 = shape.pel[1], v2 = shape.pel[2], vr = shape.pel[3];
        if (inTriangle(u, a, L * v0, 0.f, L * v1, 0.f, L * v2, L * vr) ||
            (shape.caudal > 0.f && inTriangle(u, a, L * 0.86f, 0.f, L * 0.95f, 0.f, L, L * shape.caudal))) {
            hitFlag_ = FLAG_FIN;
            hitShade_ = 0.36f;
            return true;
        }
        if (shape.hasLobes) {
            const Lobe& lobe = (bestSign > 0.f) ? shape.upperLobe : shape.lowerLobe;
            if (inLobe(s, a / L, lobe)) {
                hitFlag_ = FLAG_FIN;
                hitShade_ = 0.30f + 0.20f * (1.f - a / std::max(1e-3f, L * lobe.tipR));
                return true;
            }
        }
        return false;
    }

    void rasterizeSharks(float t) {
        std::fill(sharkFlag_.begin(), sharkFlag_.end(), 0);
        static constexpr float SUB[8] = {0.25f, 0.30f, 0.75f, 0.30f, 0.25f, 0.72f, 0.75f, 0.72f};
        const int flickerTick = (int)std::floor(t * 6.f);

        for (const Shark& sh : sharks_) {
            const float L = sh.length;
            const float swim = clampf(sh.speed / 60.f, 0.4f, 1.4f);
            const SharkShape& shape = SHAPES[(int)sh.kind];

            for (int k = 0; k < SHARK_NODES; ++k) {
                const float s = (float)k / (float)(SHARK_NODES - 1);
                const int ia = std::max(0, k - 1);
                const int ib = std::min(SHARK_NODES - 1, k + 1);
                float tx = sh.nodes[ia * 2] - sh.nodes[ib * 2];
                float ty = sh.nodes[ia * 2 + 1] - sh.nodes[ib * 2 + 1];
                const float tl = std::max(1e-4f, std::hypot(tx, ty));
                tx /= tl; ty /= tl;
                const float amp = L * 0.05f * (0.1f + 0.9f * std::pow(s, 1.8f)) * swim;
                const float off = amp * std::sin(sh.phase - s * 5.2f);
                spine_[k * 2]     = sh.nodes[k * 2]     - ty * off;
                spine_[k * 2 + 1] = sh.nodes[k * 2 + 1] + tx * off;
            }
            arc_[0] = 0.f;
            for (int k = 1; k < SHARK_NODES; ++k) {
                const float sx = spine_[k * 2] - spine_[(k - 1) * 2];
                const float sy = spine_[k * 2 + 1] - spine_[(k - 1) * 2 + 1];
                const float len2 = std::max(1e-6f, sx * sx + sy * sy);
                const float len = std::sqrt(len2);
                spineSegs_[k - 1] = {spine_[(k - 1) * 2], spine_[(k - 1) * 2 + 1], sx, sy, 1.f / len2, len, 1.f / len};
                arc_[k] = arc_[k - 1] + len;
            }
            arcTotal_ = std::max(1.f, arc_[SHARK_NODES - 1]);
            invArcTotal_ = 1.f / arcTotal_;

            const float bank = clampf(sh.turn * 0.45f, -0.35f, 0.35f);
            const float flex = 1.f + 0.06f * std::sin(sh.phase * 0.5f);
            const float reachFin = shape.pec[3];
            finTipRight_ = L * reachFin * flex * (1.f - bank);
            finTipLeft_  = L * reachFin * flex * (1.f + bank);

            float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
            for (int k = 0; k < SHARK_NODES; ++k) {
                const float sx = spine_[k * 2], sy = spine_[k * 2 + 1];
                if (sx < minX) minX = sx; if (sx > maxX) maxX = sx;
                if (sy < minY) minY = sy; if (sy > maxY) maxY = sy;
            }
            const float reach = L * std::max(0.22f, std::max(shape.pec[3] * 1.18f, shape.hasHead ? shape.headSpan * 1.15f : 0.f));
            const int c0 = std::max(0, (int)std::floor((minX - reach) / (float)cw_));
            const int c1 = std::min(cols_ - 1, (int)std::floor((maxX + reach) / (float)cw_));
            const int r0 = std::max(0, (int)std::floor((minY - reach) / (float)ch_));
            const int r1 = std::min(rows_ - 1, (int)std::floor((maxY + reach) / (float)ch_));
            if (c0 > c1 || r0 > r1) continue;

            const float cellDiag = std::hypot((float)cw_, (float)ch_);
            const float skipBeyond = reach + cellDiag;
            for (int r = r0; r <= r1; ++r) {
                for (int c = c0; c <= c1; ++c) {
                    const float x = (float)(c * cw_);
                    const float y = (float)(r * ch_);
                    const bool centerHit = sampleShark(x + cw_ * 0.5f, y + ch_ * 0.5f, L, sh.kind, sh.id);
                    if (!centerHit && hitDist_ > skipBeyond) continue;
                    // Fast reject when center missed and cell is clearly outside local body/fin envelope
                    if (!centerHit) {
                        const float localMax = std::max(speciesHalfWidth(sh.kind, hitS_) * L,
                            (hitS_ >= shape.pec[0] - 0.04f && hitS_ <= shape.pec[2] + 0.04f) ? std::max(finTipLeft_, finTipRight_) :
                            (shape.hasHead && hitS_ < 0.16f) ? L * shape.headSpan :
                            (shape.hasLobes && hitS_ > 0.80f) ? L * std::max(shape.upperLobe.tipR, shape.lowerLobe.tipR) :
                            (hitS_ >= shape.pel[0] - 0.03f && hitS_ <= shape.pel[2] + 0.03f) ? L * shape.pel[3] :
                            (hitS_ > 0.82f && shape.caudal > 0.f) ? L * shape.caudal : 0.f);
                        if (hitDist_ > localMax + cellDiag) continue;
                    }
                    const uint8_t flag = hitFlag_;
                    const float shade = hitShade_;
                    const float s = hitS_;
                    const float v = hitV_;

                    int hits = centerHit ? 1 : 0;
                    for (int k = 0; k < 8; k += 2) {
                        if (sampleShark(x + SUB[k] * (float)cw_, y + SUB[k + 1] * (float)ch_, L, sh.kind, sh.id)) ++hits;
                    }
                    if (hits == 0) continue;
                    const float coverage = (float)hits * 0.2f;

                    const size_t i = (size_t)(r * cols_ + c);
                    const uint32_t key = hash3u((int)std::lround(s * 52.f), (int)std::lround(v / std::max(1.f, cw_ * 0.9f)), sh.id);
                    sharkKey_[i] = key;
                    sharkDepth_[i] = sh.depth;
                    sharkKind_[i] = (uint8_t)sh.kind;

                    if (centerHit && coverage >= 0.6f) {
                        sharkFlag_[i] = flag;
                        const float flicker = (hash3(c, r, flickerTick) - 0.5f) * 0.06f;
                        sharkShade_[i] = clampf(shade + flicker, 0.f, 1.f);
                    } else {
                        sharkFlag_[i] = FLAG_EDGE;
                        sharkShade_[i] = coverage;
                    }
                }
            }
        }
    }

    void markFish() {
        const uint32_t frame = ++fishFrameId_;
        for (int pass = 0; pass < 2; ++pass) {
            for (const Fish& f : fish_) {
                if (!f.alive || ((f.depth > 0.78f ? 0 : 1) != pass)) continue;
                const int i = cellIndex(f.x, f.y);
                if (i < 0) continue;
                const size_t ui = (size_t)i;
                if (fishStamp_[ui] == frame || sharkFlag_[ui] != 0) continue;
                fishStamp_[ui] = frame;
                const float glint = clampf(std::fabs(f.turn) / 3.5f, 0.f, 1.f);
                const float v = 0.30f + (0.40f * (f.depth - 0.55f)) / 0.45f + 0.30f * std::max(glint, f.alarm);
                fishLevel_[ui] = (uint8_t)clampi((int)std::floor(v * 5.f), 0, 4);
            }
        }
    }

    // ---------------------------------------------------------------- Fast Pixel Blitter (BGRA premul)
    void restoreDirtyCells() {
        const size_t rowBytes = (size_t)cw_ * 4u;
        for (int idx : dirtyCells_) {
            const int c = idx % cols_;
            const int r = idx / cols_;
            const int x0 = c * cw_;
            const int y0 = r * ch_;
            for (int py = 0; py < ch_; ++py) {
                const size_t off = ((size_t)(y0 + py) * (size_t)imgW_ + (size_t)x0) * 4u;
                std::memcpy(&framePx_[off], &bgPx_[off], rowBytes);
            }
        }
        dirtyCells_.clear();
    }

    inline void markDirty(int idx) {
        if (cellDirtyMark_[(size_t)idx] != dirtyFrameId_) {
            cellDirtyMark_[(size_t)idx] = dirtyFrameId_;
            dirtyCells_.push_back(idx);
        }
    }

    static inline void applyEmber(float& r, float& g, float& b, float ember) {
        if (ember <= 0.01f) return;
        const float L = 0.299f * r + 0.587f * g + 0.114f * b;
        r += (std::min(255.f, L * 1.18f) - r) * ember;
        g += (L * 0.17f - g) * ember;
        b += (L * 0.05f - b) * ember;
    }

    static inline uint8_t u8c(float v) {
        const int x = (int)(v + 0.5f);
        return (uint8_t)(x < 0 ? 0 : (x > 255 ? 255 : x));
    }

    // Blend a rectangle inside cell (col, row) with alpha in [0..1]
    void fillSubRect(int x0, int y0, int w, int h, float r, float g, float b, float a) {
        if (a <= 0.004f || w <= 0 || h <= 0) return;
        const int xa = std::max(0, x0), xb = std::min(imgW_, x0 + w);
        const int ya = std::max(0, y0), yb = std::min(imgH_, y0 + h);
        if (a >= 0.995f) {
            const uint8_t cr = u8c(r), cg = u8c(g), cb = u8c(b);
            for (int y = ya; y < yb; ++y) {
                uint8_t* p = &framePx_[((size_t)y * (size_t)imgW_ + (size_t)xa) * 4u];
                for (int x = xa; x < xb; ++x) {
                    p[0] = cb; p[1] = cg; p[2] = cr; p[3] = 255;
                    p += 4;
                }
            }
        } else {
            const float ia = 1.f - a;
            for (int y = ya; y < yb; ++y) {
                uint8_t* p = &framePx_[((size_t)y * (size_t)imgW_ + (size_t)xa) * 4u];
                for (int x = xa; x < xb; ++x) {
                    p[0] = u8c(p[0] * ia + b * a);
                    p[1] = u8c(p[1] * ia + g * a);
                    p[2] = u8c(p[2] * ia + r * a);
                    p[3] = 255;
                    p += 4;
                }
            }
        }
    }

    // Stamp a pre-rasterized DirectWrite glyph mask into cell (col, row) using fast integer alpha blending
    void stampGlyph(int col, int row, int glyphIdx, float r, float g, float b, float alpha) {
        if (alpha <= 0.004f || glyphIdx < 0 || glyphIdx >= GLYPH_COUNT) return;
        const std::vector<uint8_t>& mask = glyphMasks_[glyphIdx];
        if (mask.empty()) return;
        const int x0 = col * cw_;
        const int y0 = row * ch_;
        const uint32_t cr = u8c(r), cg = u8c(g), cb = u8c(b);
        const uint32_t aScale = (uint32_t)std::lround(clampf(alpha, 0.f, 1.f) * 256.f);
        if (aScale == 0u) return;
        for (int py = 0; py < ch_; ++py) {
            const uint8_t* mRow = &mask[(size_t)py * (size_t)cw_];
            uint8_t* dst = &framePx_[((size_t)(y0 + py) * (size_t)imgW_ + (size_t)x0) * 4u];
            for (int px = 0; px < cw_; ++px) {
                const uint32_t ma = mRow[px];
                if (ma == 0u) continue;
                const uint32_t a = (ma * aScale + 128u) >> 8;
                if (a == 0u) continue;
                const uint32_t ia = 255u - a;
                uint8_t* p = dst + px * 4;
                p[0] = (uint8_t)((p[0] * ia + cb * a + 127u) / 255u);
                p[1] = (uint8_t)((p[1] * ia + cg * a + 127u) / 255u);
                p[2] = (uint8_t)((p[2] * ia + cr * a + 127u) / 255u);
                p[3] = 255;
            }
        }
    }

    static float moatFactorAt(float px, float py, const MoatRect& m1, const MoatRect& m2) {
        float vis = 1.f;
        auto applyMoat = [&](const MoatRect& m, float featherX, float featherY, float floorVis) {
            if (!m.active) return;
            if (px >= m.x0 && px <= m.x1 && py >= m.y0 && py <= m.y1) {
                const float dx = std::min(px - m.x0, m.x1 - px);
                const float dy = std::min(py - m.y0, m.y1 - py);
                const float mx = smooth(0.f, featherX, dx);
                const float my = smooth(0.f, featherY, dy);
                vis = std::min(vis, 1.f - (1.f - floorVis) * mx * my);
            }
        };
        applyMoat(m1, 56.f, 44.f, 0.24f);
        applyMoat(m2, 44.f, 34.f, 0.24f);
        return vis;
    }

    void paintCells(float ember, const MoatRect& moat1, const MoatRect& moat2) {
        ++dirtyFrameId_;

        static constexpr float FISH_ALPHAS[5] = {0.36f, 0.50f, 0.65f, 0.82f, 0.96f};
        static constexpr int FIN_GLYPHS[5]   = {3, 1, 2, 4, 0}; // %;tS:
        static constexpr int RIDGE_GLYPHS[3] = {8, 6, 3};       // @8%
        static constexpr int EDGE_HEAVY[2]   = {0, 1};          // :;
        static constexpr int EDGE_LIGHT[4]   = {9, 10, 11, 12}; // .',`
        static constexpr int MARK_GLYPHS[3]  = {7, 3, 8};       // #%@
        static constexpr int SPOT_GLYPHS[3]  = {13, 13, 14};    // oo°
        static constexpr int FLECK_GLYPHS[3] = {15, 14, 15};    // ·°·

        // Shimmering accents (exact ascii-sharks palette: amber, red, violet, cyan, emerald, cobalt, gold)
        static constexpr uint8_t ACCENTS[7][3] = {
            {224, 137,  44}, {224,  58,  50}, {180,  74, 224},
            { 51, 200, 204}, { 60, 181,  74}, { 49,  80, 232}, {217, 193,  74}
        };

        const int dotSize = std::max(2, (int)std::lround((double)cw_ * 0.19)) + 1;
        const int n = cols_ * rows_;

        for (int i = 0; i < n; ++i) {
            const uint8_t flag = sharkFlag_[(size_t)i];
            const bool hasFish = (fishStamp_[(size_t)i] == fishFrameId_);
            const float e = energy_[(size_t)i];
            const float h = heat_[(size_t)i];
            if (!flag && !hasFish && e <= 0.21f && h < 0.08f) continue;

            markDirty(i);
            const int col = i % cols_;
            const int row = i / cols_;
            const float cx = (col + 0.5f) * (float)cw_;
            const float cy = (row + 0.5f) * (float)ch_;
            const float vis = moatFactorAt(cx, cy, moat1, moat2);

            // 1. Bioluminescent cyan wake dots (drawn where neither shark nor fish sits)
            if (!flag && !hasFish && e > 0.21f) {
                const int lvl = clampi((int)std::floor((e - 0.21f) * 9.0f), 0, 5);
                const float wa = ((float)(lvl + 1) / 6.f) * vis;
                float wr = 110.f, wg = 230.f, wb = 255.f;
                applyEmber(wr, wg, wb, ember);
                const int dx = (int)std::lround(col * (float)cw_ + cw_ * 0.66f - dotSize * 0.5f);
                const int dy = (int)std::lround(row * (float)ch_ + ch_ * 0.64f - dotSize * 0.5f);
                fillSubRect(dx, dy, dotSize, dotSize, wr, wg, wb, wa);
            }

            // 2. Feeding heat sparks (* / ·)
            if (h >= 0.08f) {
                float hr = (h > 0.5f) ? 255.f : 220.f;
                float hg = (h > 0.5f) ? 120.f :  40.f;
                float hb = (h > 0.5f) ?  60.f :  40.f;
                applyEmber(hr, hg, hb, ember);
                const float ha = clampf(h > 0.5f ? h : h * 1.6f, 0.f, 1.f) * vis;
                stampGlyph(col, row, h > 0.6f ? 18 : 15, hr, hg, hb, ha);
            }

            // 3. Schooling fish dashes ('-')
            if (hasFish) {
                float fr = 230.f, fg = 238.f, fb = 255.f;
                applyEmber(fr, fg, fb, ember);
                const float fa = FISH_ALPHAS[fishLevel_[(size_t)i]] * vis;
                stampGlyph(col, row, 17, fr, fg, fb, fa);
            }

            // 4. Shaded ASCII sharks (cell-by-cell with 1px grid gap and crisp DM Mono texture)
            if (!flag) continue;

            const uint32_t key = sharkKey_[(size_t)i];
            const float shade = sharkShade_[(size_t)i];
            const float dim = (0.70f + 0.30f * sharkDepth_[(size_t)i]) * 0.96f;
            const SharkShape& shape = SHAPES[sharkKind_[(size_t)i]];
            const float tr = shape.tint[0], tg = shape.tint[1], tb = shape.tint[2];

            const int tick = (int)std::floor(time_ * 2.4f + (float)(key % 997u) / 97.f);
            const float roll = hash3((int)key, tick, 7);

            if (flag == FLAG_EDGE) {
                const int gl = (shade >= 0.5f)
                    ? EDGE_HEAVY[(key >> 8) % 2u]
                    : EDGE_LIGHT[(key >> 8) % 4u];
                float gr = 0.f, gg = 0.f, gb = 0.f;
                if (roll < 0.07f) {
                    const uint8_t* ac = ACCENTS[key % 7u];
                    gr = ac[0]; gg = ac[1]; gb = ac[2];
                } else {
                    const float lv = (70.f + shade * 80.f) * dim;
                    gr = std::min(255.f, lv * tr);
                    gg = std::min(255.f, lv * tg);
                    gb = std::min(255.f, lv * tb + 4.f);
                }
                applyEmber(gr, gg, gb, ember);
                stampGlyph(col, row, gl, gr, gg, gb, vis);
                continue;
            }

            float level = 0.f;
            int gl = 0;
            if (flag == FLAG_RIDGE) {
                level = 226.f;
                gl = RIDGE_GLYPHS[(key >> 8) % 3u];
            } else if (flag == FLAG_EYE) {
                level = 12.f;
                gl = 13; // 'o'
            } else if (flag == FLAG_MARK) {
                level = 24.f + shade * 22.f;
                gl = MARK_GLYPHS[(key >> 8) % 3u];
            } else if (flag == FLAG_SPOT || flag == FLAG_FLECK) {
                level = 40.f + shade * 130.f;
                gl = (flag == FLAG_SPOT) ? SPOT_GLYPHS[(key >> 8) % 3u] : FLECK_GLYPHS[(key >> 8) % 3u];
            } else if (flag == FLAG_MOUTH) {
                level = 72.f;
                gl = 16; // '='
            } else if (flag == FLAG_FIN) {
                level = 40.f + shade * 120.f;
                gl = FIN_GLYPHS[(key >> 8) % 5u];
            } else {
                level = 46.f + shade * 160.f;
                const int jitter = (int)((key >> 4) % 3u) - 1;
                gl = clampi((int)std::floor((1.f - shade) * 8.99f) + jitter, 0, 8);
            }
            level *= dim;

            // Fill shaded tile leaving the crisp 1px grid seam intact
            float br = std::min(255.f, level * tr);
            float bg = std::min(255.f, level * tg);
            float bb = std::min(255.f, level * tb + 4.f);
            applyEmber(br, bg, bb, ember);
            fillSubRect(col * cw_ + 1, row * ch_ + 1, cw_ - 1, ch_ - 1, br, bg, bb, vis);

            // Stamp crisp ASCII character over the tile
            float cr = 0.f, cg = 0.f, cb = 0.f;
            if (flag == FLAG_EYE) {
                cr = 154.f; cg = 160.f; cb = 173.f;
            } else if (flag == FLAG_MARK) {
                cr = std::min(255.f, 70.f * tr);
                cg = std::min(255.f, 70.f * tg);
                cb = std::min(255.f, 70.f * tb + 4.f);
            } else if (flag == FLAG_SPOT || flag == FLAG_FLECK) {
                cr = 242.f; cg = 246.f; cb = 255.f;
            } else if (flag == FLAG_MOUTH) {
                cr = 201.f; cg = 210.f; cb = 230.f;
            } else if (roll < 0.09f) {
                const uint8_t* ac = ACCENTS[key % 7u];
                cr = ac[0]; cg = ac[1]; cb = ac[2];
            } else if (roll < 0.13f) {
                cr = 255.f; cg = 255.f; cb = 255.f;
            } else if (shade > 0.55f) {
                cr = 14.f; cg = 15.f; cb = 19.f;
            } else {
                cr = 27.f; cg = 29.f; cb = 36.f;
            }
            applyEmber(cr, cg, cb, ember);
            stampGlyph(col, row, gl, cr, cg, cb, vis);
        }
    }

    // State
    gfx::Bitmap bmp_;
    int imgW_ = 0, imgH_ = 0;
    int cols_ = 0, rows_ = 0, cw_ = 0, ch_ = 0;
    int atlasCw_ = 0, atlasCh_ = 0;
    bool emberBg_ = false;
    bool portrait_ = false;
    bool seeded_ = false;
    float viewW_ = 0.f, viewH_ = 0.f;
    float clearCx_ = 0.f, clearCy_ = 0.f, clearRx_ = 0.f, clearRy_ = 0.f;
    float pointerX_ = -1000.f, pointerY_ = -1000.f;
    bool pointerActive_ = false;

    float time_ = 0.f;
    float simAcc_ = 0.f;
    float lastSpawn_ = 0.f;
    float perception_ = 60.f;
    float foreignSep_ = 40.f;
    float sepX_[5]{};
    float sepY_[5]{};

    std::vector<Fish> fish_;
    std::vector<Shark> sharks_;
    std::vector<WorldEvent> events_;

    int bucketCols_ = 0, bucketRows_ = 0;
    std::vector<int> bucketHead_;
    std::vector<uint16_t> bucketCount_;
    std::vector<int> bucketNext_;

    std::vector<float> energy_, energyTmp_, heat_;
    std::vector<uint8_t> sharkFlag_, sharkKind_;
    std::vector<float> sharkShade_, sharkDepth_;
    std::vector<uint32_t> sharkKey_;
    std::vector<uint32_t> fishStamp_;
    std::vector<uint8_t> fishLevel_;
    uint32_t fishFrameId_ = 0;

    std::vector<uint8_t> bgPx_, framePx_;
    std::vector<uint32_t> cellDirtyMark_;
    std::vector<int> dirtyCells_;
    uint32_t dirtyFrameId_ = 0;
    std::array<std::vector<uint8_t>, GLYPH_COUNT> glyphMasks_;

    // Scratch buffers for shark spine & sampling
    struct SpineSeg { float ax, ay, sx, sy, invLen2, len, invLen; };
    SpineSeg spineSegs_[SHARK_NODES - 1]{};
    float spine_[SHARK_NODES * 2]{};
    float arc_[SHARK_NODES]{};
    float arcTotal_ = 1.f;
    float invArcTotal_ = 1.f;
    float finTipLeft_ = 0.f, finTipRight_ = 0.f;
    uint8_t hitFlag_ = 0;
    float hitShade_ = 0.f, hitS_ = 0.f, hitV_ = 0.f, hitDist_ = 0.f;
};

} // namespace dm_ocean
} // namespace app
