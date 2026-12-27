// Purpose: High-detail cartographic World tab renderer (50m Natural Earth vectors, bathymetry, Rayleigh twilight, aurora, satellites, storms, quakes, dawn greetings, and responsive editorial observatory layout).
// Owns: RCDATA WMAP loader/cache, native-resolution cached Direct2D vector base map, 360x180 atmospheric shader bitmap, responsive aspect-locked projection, orbital ground tracks, and windowed telemetry deck.
// Depends on: scene.h, world_data.h, resource.h, ../setup/inflate.h.
// Do not put here: WinHTTP network fetches (see world_data.h), settings.ini persistence, or Settings UI.
#pragma once
#include "scene.h"
#include "resource.h"
#include "../setup/inflate.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace app {

namespace world_gfx {

using namespace gfx;
using util::fmt;

// True aspect-locked equirectangular framing (Greenland/Svalbard to Antarctic coast — never squashed!)
constexpr double kLatMax    =  80.5;
constexpr double kLatMin    = -69.5;
constexpr double kLatSpan   = kLatMax - kLatMin; // 150 deg
constexpr float  kMapAspect = 1.90f;

struct PolyRec {
    uint16_t flags = 0;
    std::vector<Pt> deg; // x = lonDeg (-180..+180), y = latDeg (-85..+85)
};

struct VectorMap {
    bool loaded = false;
    bool attempted = false;
    std::vector<PolyRec> lands;
    std::vector<PolyRec> lakes;
    std::vector<PolyRec> borders;
    std::vector<PolyRec> contours;
};

struct WorldCache {
    VectorMap vec;
    Bitmap baseBmp;
    int baseW = 0, baseH = 0;
    double baseLatMax = 0.0, baseLatMin = 0.0;

    // 360x180 premultiplied BGRA atmospheric shader bitmap (Twilight + Rayleigh Dawn/Dusk + Polar Caps + Live Aurora)
    static constexpr int kAtmoW = 360;
    static constexpr int kAtmoH = 180;
    Bitmap atmoBmp;
    std::vector<uint8_t> atmoPx;
    double atmoUpdatedAt = -1e9;
    double atmoSubLat = 1e9, atmoSubLon = 1e9, atmoKp = -1.0;
    double atmoLatMax = 0.0, atmoLatMin = 0.0;
    size_t atmoOvSize = (size_t)-1;
    uint32_t atmoCfgHash = 0;

    Bitmap earthBmp;
    uint32_t earthGen = 0;
    std::wstring earthLoadedPath;

    // Cached next ISS pass (recomputed every 15 seconds or when location/orbit changes)
    double passCalcAt = -1e9;
    double passLat = 1e9, passLon = 1e9;
    double passEpoch = 0.0;
    world::PassInfo issPass{};
};

inline WorldCache& cache() {
    static WorldCache c;
    return c;
}

inline uint32_t readU32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
inline uint16_t readU16(const uint8_t* p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}
inline int16_t readI16(const uint8_t* p) {
    return (int16_t)readU16(p);
}

inline bool loadVectorMapOnce(VectorMap& vm) {
    if (vm.attempted) return vm.loaded;
    vm.attempted = true;
#ifdef _WIN32
    HMODULE hm = GetModuleHandleW(nullptr);
    HRSRC hr = FindResourceW(hm, MAKEINTRESOURCEW(IDR_WORLD_MAP), RT_RCDATA);
    if (!hr) return false;
    const DWORD csz = SizeofResource(hm, hr);
    HGLOBAL hg = LoadResource(hm, hr);
    const uint8_t* raw = hg ? (const uint8_t*)LockResource(hg) : nullptr;
    if (!raw || csz < 12 || std::memcmp(raw, "WMPZ", 4) != 0) return false;
    const uint32_t uncompLen = readU32(raw + 4);
    if (uncompLen < 20 || uncompLen > 16u * 1024u * 1024u) return false;
    std::vector<uint8_t> buf(uncompLen);
    if (!inflate::raw(raw + 8, (size_t)(csz - 8), buf.data(), buf.size())) return false;
    if (std::memcmp(buf.data(), "WMAP", 4) != 0) return false;
    const uint32_t layerCount = readU32(buf.data() + 4);
    if (layerCount < 4) return false;

    size_t off = 16;
    std::vector<PolyRec>* dsts[4] = {&vm.lands, &vm.lakes, &vm.borders, &vm.contours};
    for (uint32_t li = 0; li < 4; ++li) {
        if (off + 4 > buf.size()) return false;
        const uint32_t pc = readU32(buf.data() + off); off += 4;
        dsts[li]->reserve(pc);
        for (uint32_t pi = 0; pi < pc; ++pi) {
            if (off + 4 > buf.size()) return false;
            const uint16_t npts = readU16(buf.data() + off); off += 2;
            const uint16_t flags = readU16(buf.data() + off); off += 2;
            if (off + (size_t)npts * 4u > buf.size()) return false;
            PolyRec rec;
            rec.flags = flags;
            rec.deg.resize(npts);
            for (uint16_t k = 0; k < npts; ++k) {
                const int16_t qlon = readI16(buf.data() + off); off += 2;
                const int16_t qlat = readI16(buf.data() + off); off += 2;
                rec.deg[k] = {(float)qlon / 180.f, (float)qlat / 360.f};
            }
            dsts[li]->push_back(std::move(rec));
        }
    }
    vm.loaded = true;
    return true;
#else
    return false;
#endif
}

// ---------------------------------------------------------------- Responsive Aspect-Locked Observatory Layout
enum LayoutMode { LM_WIDE = 0, LM_WINDOWED = 1, LM_PORTRAIT = 2 };

struct MapLayout {
    LayoutMode mode = LM_WIDE;
    float W = 1280.f, H = 720.f;
    float mapSc = 1.f;            // proportional scale for cartographic markers/labels inside the map
    float uiSc  = 1.f;            // proportional scale for chrome/header/deck typography
    float padX  = 0.f;            // outer frame margin in windowed/portrait modes
    float headH = 0.f;            // dedicated header band above the map (windowed/portrait)
    float mapX = 0.f, mapY = 0.f, mapW = 1280.f, mapH = 660.f; // single -180..+180 projection frame
    float clipX = 0.f, clipY = 0.f, clipW = 1280.f, clipH = 660.f; // visible map viewport
    float rulerY = 660.f, rulerH = 20.f;
    float deckY = 0.f, deckH = 0.f;
    float footY = 0.f, footH = 36.f;
    bool  framed       = false;   // draw crisp architectural plate frame + corner registration ticks
    bool  clkOverMap   = true;    // wide mode floats clock over Pacific; windowed/portrait places it cleanly above map
    bool  clkCentered  = false;
    bool  hasDeck      = false;   // 3-card architectural instrument deck (spacious windowed/square)
    bool  hasList      = false;   // stacked calm telemetry panel (portrait)
    bool  hasBottomBar = true;    // flanked telemetry bar around open bottom-center puller harbor
    int   tileLo = 0, tileHi = 0; // horizontal wrap copies for ultrawide monitors
    float clkX = 80.f, clkBaseY = 240.f, clkEm = 100.f;
    double latMax = kLatMax, latMin = kLatMin, latSpan = kLatSpan;

    float x(double lonDeg, int tile = 0) const {
        return mapX + (float)((lonDeg + 180.0) / 360.0) * mapW + (float)tile * mapW;
    }
    float y(double latDeg) const {
        return mapY + (float)((latMax - latDeg) / latSpan) * mapH;
    }
};

inline MapLayout computeLayout(int w, int h, bool breathingOn) {
    MapLayout L;
    L.W = (float)std::max(320, w);
    L.H = (float)std::max(280, h);
    const float aspect = L.W / L.H;

    if (aspect >= 1.44f) {
        // ---- WIDE / FULLSCREEN / ULTRA-WIDE (16:9, 16:10, 21:9, 32:9) ----
        L.mode = LM_WIDE;
        L.uiSc = std::max(0.58f, std::min(1.40f, std::min(L.W / 1440.f, L.H / 810.f)));
        L.footH = std::round(36.f * L.uiSc);
        L.rulerH = std::round(20.f * L.uiSc);
        L.footY = L.H - L.footH;
        const float usableH = std::max(120.f, L.footY - L.rulerH);
        const float usableAspect = L.W / usableH;

        if (usableAspect >= kMapAspect + 0.08f) {
            // Ultrawide: preserve exact 1.90:1 aspect and seamlessly tile east & west with zero black bars!
            L.mapH = usableH;
            L.mapW = L.mapH * kMapAspect;
            L.mapX = (L.W - L.mapW) * 0.5f;
            L.mapY = 0.f;
            L.clipX = 0.f; L.clipY = 0.f; L.clipW = L.W; L.clipH = usableH;
            L.tileLo = -(int)std::ceil(L.mapX / std::max(1.f, L.mapW));
            L.tileHi =  (int)std::ceil((L.W - (L.mapX + L.mapW)) / std::max(1.f, L.mapW));
            L.framed = false;
        } else {
            // Fullscreen 16:9, 16:10 (1920x1200), & 3:2: fill 100% edge-to-edge with ZERO top/bottom black strips!
            // On taller wide screens (16:10, 3:2), reveal more Arctic/Antarctic latitude proportionally so continents stay unstretched!
            L.mapW = L.W;
            L.mapH = usableH;
            L.mapX = 0.f;
            L.mapY = 0.f;
            L.clipX = 0.f; L.clipY = 0.f; L.clipW = L.W; L.clipH = usableH;
            L.framed = false;
            if (usableAspect < kMapAspect - 0.02f) {
                const double targetSpan = std::max(kLatSpan, std::min(172.0, kLatSpan * (double)(kMapAspect / std::max(1.30f, usableAspect))));
                const double extra = targetSpan - kLatSpan;
                L.latMax = std::min(86.0, kLatMax + extra * 0.35);
                L.latMin = std::max(-86.0, L.latMax - targetSpan);
                L.latSpan = L.latMax - L.latMin;
            }
        }
        L.rulerY = L.clipY + L.clipH;
        L.mapSc = std::max(0.60f, std::min(1.40f, L.mapW / 1440.f));
        L.clkOverMap = true;
        L.clkCentered = false;
        L.hasDeck = false;
        L.hasList = false;
        L.hasBottomBar = true;
        L.clkEm = std::max(54.f, std::min(118.f, L.mapH * 0.116f));
        L.clkX = std::max(34.f * L.uiSc, L.mapX + L.mapW * 0.064f);
        L.clkBaseY = L.mapY + L.mapH * 0.352f;
    } else if (aspect >= 0.78f) {
        // ---- WINDOWED / HALF-SCREEN SNAP / SQUARE / 4:3 (960x1040, 900x900, 1024x768, 800x600) ----
        L.mode = LM_WINDOWED;
        L.uiSc = std::max(0.62f, std::min(1.16f, L.W / 960.f));
        L.padX = std::round(std::max(16.f, 26.f * L.uiSc));
        L.rulerH = std::round(24.f * L.uiSc);
        L.mapW = std::max(240.f, L.W - 2.f * L.padX);
        L.mapH = std::round(L.mapW / kMapAspect);
        const float spare = L.H - L.mapH - L.rulerH;

        L.framed = true;
        L.clkOverMap = false;
        L.clkCentered = false;
        L.hasList = false;

        if (spare >= 325.f * L.uiSc) {
            // Spacious half-screen / square (e.g., 960x1040, 900x900): Editorial Header + Framed Atlas + 3-Card Instrument Deck
            L.hasDeck = true;
            L.hasBottomBar = false;
            const float breathExtra = breathingOn ? (22.f * L.uiSc) : 0.f;
            L.headH = std::round(std::max(150.f * L.uiSc, std::min(196.f * L.uiSc, spare * 0.35f)) + breathExtra);
            const float pullerClear = std::round(48.f * L.uiSc);
            L.mapX = L.padX;
            L.mapY = L.headH;
            // Ensure map doesn't crowd deck if breathing halo expanded header
            const float maxMapH = std::max(140.f, L.H - L.headH - L.rulerH - pullerClear - 156.f * L.uiSc);
            if (L.mapH > maxMapH) {
                L.mapH = std::round(maxMapH);
                L.mapW = std::round(L.mapH * kMapAspect);
                L.mapX = std::round((L.W - L.mapW) * 0.5f);
            }
            L.clipX = L.mapX; L.clipY = L.mapY; L.clipW = L.mapW; L.clipH = L.mapH;
            L.rulerY = L.mapY + L.mapH;
            const float availDeck = std::max(120.f, (L.H - pullerClear) - (L.rulerY + L.rulerH));
            L.deckH = std::round(std::max(134.f * L.uiSc, std::min(166.f * L.uiSc, availDeck - 34.f * L.uiSc)));
            L.deckY = std::round(L.rulerY + L.rulerH + std::max(16.f * L.uiSc, (availDeck - L.deckH) * 0.42f));
            L.footH = pullerClear;
            L.footY = L.H - L.footH;
            L.clkEm = std::max(54.f, std::min(88.f, 78.f * L.uiSc));
            L.clkX = L.padX + (breathingOn ? std::round(22.f * L.uiSc) : 0.f);
            L.clkBaseY = L.headH * 0.50f + L.clkEm * 0.30f;
        } else {
            // Compact 4:3 window (e.g., 1024x768, 800x600): Compact Editorial Header + Framed Atlas + Flanked Bottom Bar
            L.hasDeck = false;
            L.hasBottomBar = true;
            L.footH = std::round(34.f * L.uiSc);
            L.footY = L.H - L.footH;
            const float minHead = std::round((breathingOn ? 124.f : 104.f) * L.uiSc);
            const float maxMapH = std::max(120.f, L.footY - minHead - L.rulerH - 12.f * L.uiSc);
            if (L.mapH > maxMapH) {
                L.mapH = std::round(maxMapH);
                L.mapW = std::round(L.mapH * kMapAspect);
                L.mapX = std::round((L.W - L.mapW) * 0.5f);
            } else {
                L.mapX = L.padX;
            }
            const float rem = std::max(minHead, L.footY - L.mapH - L.rulerH);
            L.headH = std::round(std::min(rem * 0.86f, 152.f * L.uiSc));
            L.mapY = std::round(L.headH + std::max(0.f, (rem - L.headH) * 0.45f));
            L.clipX = L.mapX; L.clipY = L.mapY; L.clipW = L.mapW; L.clipH = L.mapH;
            L.rulerY = L.mapY + L.mapH;
            L.clkEm = std::max(44.f, std::min(72.f, L.headH * 0.48f));
            L.clkX = L.mapX + (breathingOn ? std::round(20.f * L.uiSc) : 0.f);
            L.clkBaseY = L.headH * 0.52f + L.clkEm * 0.28f;
        }
        L.mapSc = std::max(0.54f, std::min(1.12f, L.mapW / 1280.f));
    } else {
        // ---- PORTRAIT / TALL NARROW (< 0.78 aspect, e.g. 540x960) ----
        L.mode = LM_PORTRAIT;
        L.uiSc = std::max(0.64f, std::min(1.15f, L.W / 540.f));
        L.padX = std::round(std::max(14.f, 20.f * L.uiSc));
        L.rulerH = std::round(22.f * L.uiSc);
        const float pullerClear = std::round(48.f * L.uiSc);
        L.footH = pullerClear;
        L.footY = L.H - L.footH;
        L.headH = std::round(std::max(146.f * L.uiSc, std::min(198.f * L.uiSc, L.H * 0.21f)) + (breathingOn ? 18.f * L.uiSc : 0.f));
        L.mapW = std::max(220.f, L.W - 2.f * L.padX);
        L.mapH = std::round(L.mapW / kMapAspect);
        const float maxMapH = std::max(110.f, (L.footY - L.headH - L.rulerH) * 0.46f);
        if (L.mapH > maxMapH) {
            L.mapH = std::round(maxMapH);
            L.mapW = std::round(L.mapH * kMapAspect);
        }
        L.mapX = std::round((L.W - L.mapW) * 0.5f);
        L.mapY = L.headH;
        L.clipX = L.mapX; L.clipY = L.mapY; L.clipW = L.mapW; L.clipH = L.mapH;
        L.rulerY = L.mapY + L.mapH;
        const float availList = std::max(0.f, L.footY - (L.rulerY + L.rulerH));
        L.hasList = (availList >= 165.f * L.uiSc);
        L.hasDeck = false;
        L.hasBottomBar = !L.hasList;
        L.deckH = std::round(std::min(258.f * L.uiSc, std::max(140.f * L.uiSc, availList - 36.f * L.uiSc)));
        L.deckY = std::round(L.rulerY + L.rulerH + std::max(16.f * L.uiSc, (availList - L.deckH) * 0.40f));
        L.framed = true;
        L.clkOverMap = false;
        L.clkCentered = true;
        L.clkEm = std::max(46.f, std::min(78.f, std::min(L.W * 0.145f, L.headH * 0.42f)));
        L.clkX = L.W * 0.5f;
        L.clkBaseY = L.headH * 0.54f + L.clkEm * 0.24f;
        L.mapSc = std::max(0.46f, std::min(0.88f, L.mapW / 960.f));
    }
    return L;
}

// ---------------------------------------------------------------- Cached Museum-Grade 1:50m Vector Base Map
inline void ensureBaseMapSprite(Gfx& g, WorldCache& wc, int targetW, int targetH, double latMax, double latMin) {
    targetW = std::max(256, std::min(3840, targetW));
    targetH = std::max(128, std::min(2160, targetH));
    if (wc.baseBmp.bmp && std::abs(wc.baseW - targetW) <= 2 && std::abs(wc.baseH - targetH) <= 2 &&
        std::fabs(wc.baseLatMax - latMax) < 0.05 && std::fabs(wc.baseLatMin - latMin) < 0.05) return;
    g.freeBitmap(wc.baseBmp);
    wc.baseW = wc.baseH = 0;
    loadVectorMapOnce(wc.vec);
    if (!g.beginSprite(targetW, targetH)) return;

    const float W = (float)targetW, H = (float)targetH;
    const float sc = std::max(0.55f, std::min(1.48f, W / 1440.f));
    const double latSpan = std::max(10.0, latMax - latMin);
    auto px = [&](double lon) -> float { return (float)((lon + 180.0) / 360.0) * W; };
    auto py = [&](double lat) -> float { return (float)((latMax - lat) / latSpan) * H; };

    // 1. Deep slate-obsidian bathymetric ocean gradient
    g.vGradient3Rect(0.f, 0.f, W, H, rgb(0x050A11), rgb(0x0A1420), rgb(0x050910), 0.52f);

    // 2. Precision architectural graticule, 30x30 micro-crosshairs, dashed Tropics & Polar Circles
    const Color gridMinor{0.48f, 0.68f, 0.84f, 0.046f};
    const Color eqCol    {0.56f, 0.76f, 0.90f, 0.088f};
    const Color gridCross{0.60f, 0.80f, 0.94f, 0.14f};
    for (int lon = -150; lon <= 150; lon += 30) {
        const float gx = std::round(px((double)lon)) + 0.5f;
        g.line(gx, 0.f, gx, H, lon == 0 ? eqCol : gridMinor, 1.f, false);
    }
    for (int lat = -60; lat <= 60; lat += 30) {
        const float gy = std::round(py((double)lat)) + 0.5f;
        g.line(0.f, gy, W, gy, lat == 0 ? eqCol : gridMinor, 1.f, false);
    }
    const float arm = std::max(2.2f, 3.3f * sc);
    for (int lon = -150; lon <= 150; lon += 30) {
        const float gx = px((double)lon);
        for (int lat = -60; lat <= 60; lat += 30) {
            const float gy = py((double)lat);
            g.line(gx - arm, gy, gx + arm, gy, gridCross, 0.9f, false);
            g.line(gx, gy - arm, gx, gy + arm, gridCross, 0.9f, false);
        }
    }
    auto drawDashedLat = [&](double latDeg, const Color& col) {
        const float gy = py(latDeg);
        const float dash = std::max(3.5f, 5.5f * sc), gap = std::max(5.f, 7.5f * sc);
        for (float x = 0.f; x < W; x += dash + gap) {
            g.line(x, gy, std::min(W, x + dash), gy, col, 0.85f, false);
        }
    };
    drawDashedLat( 23.44, Color{0.84f, 0.72f, 0.50f, 0.072f});
    drawDashedLat(-23.44, Color{0.84f, 0.72f, 0.50f, 0.072f});
    drawDashedLat( 66.56, Color{0.52f, 0.74f, 0.90f, 0.090f});
    drawDashedLat(-66.56, Color{0.86f, 0.76f, 0.54f, 0.090f});

    // 3. 1:50m Natural Earth vector layers with 3-tier coastal bathymetry & 6-tier highlands
    if (wc.vec.loaded) {
        auto drawLines = [&](const std::vector<PolyRec>& list, bool closed, const Color& col, float sw) {
            std::vector<Pt> seg;
            seg.reserve(2048);
            for (const auto& r : list) {
                if (r.deg.size() < 2) continue;
                seg.clear();
                float prevLon = 1e9f;
                for (const auto& pt : r.deg) {
                    if (prevLon < 1e8f && std::fabs(pt.x - prevLon) > 180.f) {
                        if (seg.size() >= 2) g.polyline(seg, false, col, sw, true);
                        seg.clear();
                    }
                    seg.push_back({px(pt.x), py(pt.y)});
                    prevLon = pt.x;
                }
                if (seg.size() >= 2) g.polyline(seg, closed && seg.size() == r.deg.size(), col, sw, true);
            }
        };

        // 3a. 3-Tier Coastal Bathymetry Shelf Halo (soft hydrographic shallow-water echo behind landmasses!)
        drawLines(wc.vec.lands, true, Color{0.10f, 0.25f, 0.38f, 0.13f}, std::max(7.0f, 13.5f * sc));
        drawLines(wc.vec.lands, true, Color{0.16f, 0.34f, 0.48f, 0.17f}, std::max(3.2f,  5.8f * sc));
        drawLines(wc.vec.lands, true, Color{0.23f, 0.44f, 0.60f, 0.22f}, std::max(1.4f,  2.2f * sc));

        // 3b. Sculpted velvet steel-slate landmasses with vertical gradient depth
        std::vector<Pt> tmp;
        tmp.reserve(2048);
        const Color landTop = rgb(0x152535), landBot = rgb(0x0E1A27);
        for (const auto& r : wc.vec.lands) {
            if (r.deg.size() < 4) continue;
            tmp.clear();
            bool wrap = false;
            float prevLon = 1e9f;
            for (const auto& pt : r.deg) {
                if (prevLon < 1e8f && std::fabs(pt.x - prevLon) > 180.f) { wrap = true; break; }
                tmp.push_back({px(pt.x), py(pt.y)});
                prevLon = pt.x;
            }
            if (!wrap && tmp.size() >= 3) g.fillPolyVGradient(tmp, 0.f, H, landTop, landBot);
        }

        // 3c. Nested 6-tier interior topographic elevation contours (progressively brighter highland sheen!)
        for (const auto& r : wc.vec.contours) {
            if (r.deg.size() < 3) continue;
            const float tier = clamp01((float)(r.flags & 0x7u) / 5.f);
            const Color tc{0.21f + 0.14f * tier, 0.37f + 0.18f * tier, 0.50f + 0.20f * tier, 0.22f + 0.25f * tier};
            const float tw = std::max(0.50f, (0.58f + 0.26f * tier) * sc);
            tmp.clear();
            float prevLon = 1e9f;
            for (const auto& pt : r.deg) {
                if (prevLon < 1e8f && std::fabs(pt.x - prevLon) > 180.f) {
                    if (tmp.size() >= 2) g.polyline(tmp, false, tc, tw, true);
                    tmp.clear();
                }
                tmp.push_back({px(pt.x), py(pt.y)});
                prevLon = pt.x;
            }
            if (tmp.size() >= 2) g.polyline(tmp, false, tc, tw, true);
        }

        // 3d. Crisp interior country borders
        drawLines(wc.vec.borders, false, Color{0.24f, 0.41f, 0.55f, 0.50f}, std::max(0.55f, 0.74f * sc));

        // 3e. Major lakes & inland seas cut back cleanly to marine slate
        const Color lakeFill = rgb(0x071019);
        for (const auto& r : wc.vec.lakes) {
            if (r.deg.size() < 4) continue;
            tmp.clear();
            for (const auto& pt : r.deg) tmp.push_back({px(pt.x), py(pt.y)});
            g.fillPolygon(tmp, lakeFill);
        }
        drawLines(wc.vec.lakes, true, Color{0.25f, 0.44f, 0.58f, 0.56f}, std::max(0.55f, 0.70f * sc));

        // 3f. Razor-sharp architectural slate-blue coastlines
        drawLines(wc.vec.lands, true, Color{0.36f, 0.58f, 0.74f, 0.84f}, std::max(0.75f, 0.96f * sc));
    }

    wc.baseBmp = g.endSprite();
    if (wc.baseBmp.bmp) { wc.baseW = targetW; wc.baseH = targetH; wc.baseLatMax = latMax; wc.baseLatMin = latMin; }
}

// ---------------------------------------------------------------- Silky 360x180 Premultiplied BGRA Atmospheric Layer
// Smooth twilight shadow + seamless Rayleigh golden dawn / rose dusk glow (ZERO apex break & ZERO harsh wire!)
// + Polar Midnight Sun / Polar Night caps + flowing live NOAA OVATION / geomagnetic aurora curtains.
inline void updateAtmoBitmap(Gfx& g, WorldCache& wc, bool showTerm, bool showPolar, bool showAurora,
                             const world::LiveData& wd, double subLatDeg, double subLonDeg, double kp, double animSec,
                             double latMax, double latMin) {
    const uint32_t cfgHash = ((uint32_t)showTerm) | ((uint32_t)showPolar << 1) |
                             ((uint32_t)showAurora << 2) | ((uint32_t)(!wd.ovationGrid.empty()) << 3);
    const double minInterval = showAurora ? 0.10 : 2.5;
    const bool sunMoved = (std::fabs(subLonDeg - wc.atmoSubLon) > 0.05 || std::fabs(subLatDeg - wc.atmoSubLat) > 0.05);
    const bool latChanged = (std::fabs(latMax - wc.atmoLatMax) > 0.05 || std::fabs(latMin - wc.atmoLatMin) > 0.05);
    const bool dataChanged = (cfgHash != wc.atmoCfgHash || std::fabs(kp - wc.atmoKp) > 0.05 || wd.ovationGrid.size() != wc.atmoOvSize);
    if (wc.atmoBmp.bmp && !sunMoved && !latChanged && !dataChanged && std::fabs(animSec - wc.atmoUpdatedAt) < minInterval) return;

    const int W = WorldCache::kAtmoW, H = WorldCache::kAtmoH;
    if (wc.atmoPx.size() != (size_t)(W * H * 4)) wc.atmoPx.assign((size_t)(W * H * 4), 0);

    const double sinS = std::sin(astro::rad(subLatDeg));
    const double cosS = std::cos(astro::rad(subLatDeg));
    const double capLat = 90.0 - std::fabs(subLatDeg);
    const bool southSun = (subLatDeg < 0.0);

    float cosDL[WorldCache::kAtmoW], sinDL[WorldCache::kAtmoW];
    float lonDegArr[WorldCache::kAtmoW], cosLon[WorldCache::kAtmoW], sinLon[WorldCache::kAtmoW];
    for (int x = 0; x < W; ++x) {
        const double lon = -180.0 + ((double)x + 0.5) * (360.0 / (double)W);
        lonDegArr[x] = (float)lon;
        const double dl = astro::rad(lon - subLonDeg);
        cosDL[x] = (float)std::cos(dl);
        sinDL[x] = (float)std::sin(dl);
        const double lr = astro::rad(lon);
        cosLon[x] = (float)std::cos(lr);
        sinLon[x] = (float)std::sin(lr);
    }

    const double npLat = astro::rad(80.7), npLon = astro::rad(-72.7);
    const double spLat = astro::rad(-80.7), spLon = astro::rad(107.3);
    const float npX = (float)(std::cos(npLat) * std::cos(npLon)), npY = (float)(std::cos(npLat) * std::sin(npLon)), npZ = (float)std::sin(npLat);
    const float spX = (float)(std::cos(spLat) * std::cos(spLon)), spY = (float)(std::cos(spLat) * std::sin(spLon)), spZ = (float)std::sin(spLat);
    const float kpNorm = clamp01((float)((kp - 1.0) / 7.0));
    const float ovalRadDeg = 20.5f + 8.5f * kpNorm;
    const float aurBase = 0.22f + 0.48f * kpNorm;
    const bool haveOv = (wd.ovationGrid.size() == (size_t)(world::LiveData::kOvW * world::LiveData::kOvH));

    const double latSpan = std::max(10.0, latMax - latMin);
    for (int y = 0; y < H; ++y) {
        const double lat = latMax - ((double)y + 0.5) * (latSpan / (double)H);
        const float sinL = (float)std::sin(astro::rad(lat));
        const float cosL = (float)std::cos(astro::rad(lat));

        float sunCapA = 0.f, nightCapA = 0.f;
        if (showPolar && std::fabs(subLatDeg) > 1.0) {
            const float northW = smoothstep((float)capLat - 3.0f, (float)capLat + 3.5f, (float)lat);
            const float southW = smoothstep((float)capLat - 3.0f, (float)capLat + 3.5f, (float)-lat);
            if (southSun) { nightCapA = northW * 0.24f; sunCapA = southW * 0.14f; }
            else          { sunCapA = northW * 0.14f;   nightCapA = southW * 0.24f; }
        }
        const int ovY = std::max(0, std::min(world::LiveData::kOvH - 1, (int)((lat + 90.0) * 0.5)));

        for (int x = 0; x < W; ++x) {
            float r = 0.f, gr = 0.f, b = 0.f, a = 0.f;
            auto blendOver = [&](float sr, float sg, float sb, float sa) {
                if (sa <= 0.0005f) return;
                const float inv = 1.f - sa;
                r  = sr * sa + r  * inv;
                gr = sg * sa + gr * inv;
                b  = sb * sa + b  * inv;
                a  = sa      + a  * inv;
            };

            if (nightCapA > 0.001f) blendOver(0.06f, 0.12f, 0.26f, nightCapA);
            if (sunCapA   > 0.001f) blendOver(0.95f, 0.78f, 0.44f, sunCapA);

            if (showTerm) {
                const float sinAlt = sinL * (float)sinS + cosL * (float)cosS * cosDL[x];
                const float altDeg = (float)astro::deg(std::asin(std::max(-1.f, std::min(1.f, sinAlt))));
                // Crisp sunlit daylight lift + deep velvety night contrast (clearly visible at a glance while staying silky smooth!)
                const float dayK = smoothstep(-2.0f, 15.0f, altDeg);
                if (dayK > 0.001f) blendOver(0.22f, 0.44f, 0.62f, dayK * 0.19f);
                const float nightK = smoothstep(3.5f, -9.5f, altDeg);
                if (nightK > 0.001f) blendOver(0.004f, 0.009f, 0.022f, nightK * 0.74f);

                // Silky Rayleigh dawn/dusk horizon glow seamlessly vanishing at solar noon/midnight apexes (ZERO seam!)
                const float dAlt = (altDeg + 0.5f) / 3.4f;
                const float twi = std::exp(-dAlt * dAlt);
                if (twi > 0.01f) {
                    const float dawnW = smoothstep(0.0f, 0.40f, -sinDL[x]);
                    const float duskW = smoothstep(0.0f, 0.40f,  sinDL[x]);
                    if (dawnW > 0.001f) blendOver(0.98f, 0.78f, 0.42f, twi * dawnW * 0.18f);
                    if (duskW > 0.001f) blendOver(0.88f, 0.50f, 0.36f, twi * duskW * 0.11f);
                }
            }

            if (showAurora && std::fabs(lat) > 42.0) {
                const float vx = cosL * cosLon[x], vy = cosL * sinLon[x], vz = sinL;
                const bool isNorth = (lat > 0.0);
                const float dotP = isNorth ? (vx * npX + vy * npY + vz * npZ) : (vx * spX + vy * spY + vz * spZ);
                const float angDeg = (float)astro::deg(std::acos(std::max(-1.f, std::min(1.f, dotP))));
                const float delta = (angDeg - ovalRadDeg);
                const float curtain = std::exp(-(delta * delta) / (2.f * 3.1f * 3.1f));
                const float az = std::atan2(vy, vx);
                const float wave = 0.56f + 0.26f * std::sin(az * 5.0f + (float)animSec * 0.48f)
                                         + 0.18f * std::sin(az * 11.0f - (float)animSec * 0.78f + (isNorth ? 0.f : 1.7f));
                float ovBoost = 0.f;
                if (haveOv) {
                    int ovLon = (int)std::floor(lonDegArr[x]);
                    if (ovLon < 0) ovLon += 360;
                    const int ovX = (ovLon / 2) % world::LiveData::kOvW;
                    ovBoost = (float)wd.ovationGrid[(size_t)ovY * (size_t)world::LiveData::kOvW + (size_t)ovX] / 100.f;
                }
                const float aurI = clamp01(curtain * wave * aurBase + ovBoost * 0.58f * wave);
                if (aurI > 0.01f) {
                    const float violetMix = smoothstep(2.5f, -4.5f, delta);
                    const float ar = 0.16f * (1.f - violetMix) + 0.52f * violetMix;
                    const float ag = 0.90f * (1.f - violetMix) + 0.34f * violetMix;
                    const float ab = 0.62f * (1.f - violetMix) + 0.96f * violetMix;
                    blendOver(ar, ag, ab, aurI * 0.44f);
                }
            }

            const size_t idx = ((size_t)y * (size_t)W + (size_t)x) * 4u;
            wc.atmoPx[idx + 0] = (uint8_t)std::round(clamp01(b)  * 255.f);
            wc.atmoPx[idx + 1] = (uint8_t)std::round(clamp01(gr) * 255.f);
            wc.atmoPx[idx + 2] = (uint8_t)std::round(clamp01(r)  * 255.f);
            wc.atmoPx[idx + 3] = (uint8_t)std::round(clamp01(a)  * 255.f);
        }
    }

    if (!wc.atmoBmp.bmp) wc.atmoBmp = g.makeBitmap(wc.atmoPx.data(), W, H);
    else g.updateBitmap(wc.atmoBmp, wc.atmoPx.data(), W, H);
    wc.atmoUpdatedAt = animSec;
    wc.atmoSubLat = subLatDeg;
    wc.atmoSubLon = subLonDeg;
    wc.atmoKp = kp;
    wc.atmoLatMax = latMax;
    wc.atmoLatMin = latMin;
    wc.atmoOvSize = wd.ovationGrid.size();
    wc.atmoCfgHash = cfgHash;
}

// ---------------------------------------------------------------- +XVV ISS Spacecraft Icon
inline void drawIssIcon(Gfx& g, float cx, float cy, float angleRad, float sc) {
    const float a = angleRad + 1.57079632679f; // truss perpendicular to orbit, habitat core along velocity vector
    const float c = std::cos(a), s = std::sin(a);
    auto rot = [&](float lx, float ly) -> Pt { return {cx + lx * c - ly * s, cy + lx * s + ly * c}; };
    g.glow(cx, cy, 20.f * sc, rgb(0xF5D28B), 0.44f);
    g.glow(cx, cy, 8.5f * sc, rgb(0xFFF3D4), 0.72f);
    const Color truss{0.98f, 0.91f, 0.76f, 0.96f};
    const Color panel{0.94f, 0.80f, 0.54f, 0.94f};
    const Pt t0 = rot(-9.5f * sc, 0.f), t1 = rot(9.5f * sc, 0.f);
    g.line(t0.x, t0.y, t1.x, t1.y, truss, std::max(1.1f, 1.4f * sc), true);
    const Pt h0 = rot(0.f, -3.6f * sc), h1 = rot(0.f, 3.6f * sc);
    g.line(h0.x, h0.y, h1.x, h1.y, truss, std::max(1.7f, 2.15f * sc), true);
    const float xs[4] = {-7.5f, -4.4f, 4.4f, 7.5f};
    for (float ox : xs) {
        const Pt p1 = rot(ox * sc, -5.8f * sc), p2 = rot(ox * sc, -1.6f * sc);
        const Pt p3 = rot(ox * sc,  1.6f * sc), p4 = rot(ox * sc,  5.8f * sc);
        g.line(p1.x, p1.y, p2.x, p2.y, panel, std::max(1.4f, 1.85f * sc), false);
        g.line(p3.x, p3.y, p4.x, p4.y, panel, std::max(1.4f, 1.85f * sc), false);
    }
    g.fillCircle(cx, cy, 2.3f * sc, rgb(0xFFFBF0));
}

// ---------------------------------------------------------------- Continuous Unbroken Edge-to-Edge Orbital Track
struct TrackSample { double lon, lat, dtSec; };

inline void drawOrbitTrack(Gfx& g, const world::OrbitElem& el, double now, const MapLayout& L,
                           const Color& coreCol, const Color& glowCol, float strokeW, bool isHero,
                           world::SatPos& curOut, float& headingRadOut) {
    curOut = world::propagateOrbit(el, now);
    if (!curOut.valid) return;
    const world::SatPos ahead = world::propagateOrbit(el, now + 15.0);
    double dLon0 = ahead.lonDeg - curOut.lonDeg;
    if (dLon0 > 180.0) dLon0 -= 360.0;
    if (dLon0 < -180.0) dLon0 += 360.0;
    const float vx = (float)(dLon0 / 360.0) * L.mapW;
    const float vy = (float)(-(ahead.latDeg - curOut.latDeg) / L.latSpan) * L.mapH;
    headingRadOut = std::atan2(vy, vx);

    const double extraLonLeft  = std::max(0.0, (double)(L.mapX - L.clipX) / std::max(1.0, (double)L.mapW) * 360.0);
    const double extraLonRight = std::max(0.0, (double)((L.clipX + L.clipW) - (L.mapX + L.mapW)) / std::max(1.0, (double)L.mapW) * 360.0);
    const double minScreenLon  = -180.0 - extraLonLeft;
    const double maxScreenLon  =  180.0 + extraLonRight;

    const double periodSec = 86400.0 / std::max(1.0, el.meanMotionRevDay);
    const bool prograde = (el.incDeg < 89.5);
    const double stepSec = 18.0;

    if (isHero && prograde) {
        // Walk strictly monotonically in unwrapped longitude until hitting BOTH visible map borders — ZERO gaps, ZERO overlap!
        const double maxBackSec = periodSec * (1.20 + extraLonLeft  / 360.0 * 1.15);
        const double maxFwdSec  = periodSec * (1.20 + extraLonRight / 360.0 * 1.15);

        auto buildArm = [&](double dir, double limitSec) {
            std::vector<TrackSample> pts;
            pts.reserve(320);
            double uLon = curOut.lonDeg;
            pts.push_back({uLon, curOut.latDeg, 0.0});
            double prevRawLon = curOut.lonDeg, prevULon = uLon, prevLat = curOut.latDeg, prevDt = 0.0;
            const int maxSteps = (int)std::ceil(limitSec / stepSec);
            for (int i = 1; i <= maxSteps; ++i) {
                const double dt = dir * std::min(limitSec, (double)i * stepSec);
                const world::SatPos sp = world::propagateOrbit(el, now + dt);
                if (!sp.valid) break;
                double dl = sp.lonDeg - prevRawLon;
                if (dl > 180.0) dl -= 360.0;
                if (dl < -180.0) dl += 360.0;
                uLon += dl;
                if (uLon <= minScreenLon || uLon >= maxScreenLon) {
                    const double edge = (uLon <= minScreenLon) ? minScreenLon : maxScreenLon;
                    const double denom = uLon - prevULon;
                    const double fr = (std::fabs(denom) > 1e-6) ? ((edge - prevULon) / denom) : 1.0;
                    pts.push_back({edge, prevLat + (sp.latDeg - prevLat) * fr, prevDt + (dt - prevDt) * fr});
                    break;
                }
                pts.push_back({uLon, sp.latDeg, dt});
                prevRawLon = sp.lonDeg; prevULon = uLon; prevLat = sp.latDeg; prevDt = dt;
            }
            return pts;
        };

        auto drawUnwrapped = [&](const std::vector<TrackSample>& arm, bool isForward) {
            if (arm.size() < 2) return;
            std::vector<Pt> seg;
            seg.reserve(arm.size());
            for (const auto& s : arm) seg.push_back({L.x(s.lon, 0), L.y(s.lat)});
            const float aMul = isForward ? 0.92f : 0.46f;
            g.polyline(seg, false, mulA(glowCol, aMul * 0.14f), strokeW * 4.4f, true);
            g.polyline(seg, false, mulA(glowCol, aMul * 0.28f), strokeW * 2.1f, true);
            g.polyline(seg, false, mulA(coreCol, aMul), strokeW, true);
        };
        drawUnwrapped(buildArm(-1.0, maxBackSec), false);
        drawUnwrapped(buildArm(+1.0, maxFwdSec),  true);
    } else {
        // Secondary satellites: delicate comet-feathered arcs cleanly wrapped across visible tiles
        const double backLimit = periodSec * 0.28;
        const double fwdLimit  = periodSec * 0.34;
        auto drawFeathered = [&](double dir, double limitSec, float peakAlpha) {
            const int maxSteps = (int)std::ceil(limitSec / stepSec);
            for (int tile = L.tileLo; tile <= L.tileHi; ++tile) {
                double prevLon = curOut.lonDeg, prevLat = curOut.latDeg;
                for (int i = 1; i <= maxSteps; ++i) {
                    const double dt = dir * std::min(limitSec, (double)i * stepSec);
                    const world::SatPos sp = world::propagateOrbit(el, now + dt);
                    if (!sp.valid) break;
                    const float u = clamp01((float)(std::fabs(dt) / std::max(60.0, limitSec)));
                    const float fade = (1.f - u) * (1.f - u * 0.45f);
                    if (std::fabs(sp.lonDeg - prevLon) <= 180.0) {
                        const float x0 = L.x(prevLon, tile), y0 = L.y(prevLat);
                        const float x1 = L.x(sp.lonDeg, tile), y1 = L.y(sp.latDeg);
                        if (std::max(x0, x1) >= L.clipX - 8.f && std::min(x0, x1) <= L.clipX + L.clipW + 8.f) {
                            g.line(x0, y0, x1, y1, mulA(coreCol, peakAlpha * fade), strokeW, true);
                        }
                    }
                    prevLon = sp.lonDeg;
                    prevLat = sp.latDeg;
                }
            }
        };
        drawFeathered(-1.0, backLimit, 0.22f);
        drawFeathered(+1.0, fwdLimit,  0.38f);
    }
}

// ---------------------------------------------------------------- Clean Micro-Backed Aerospace Map Callout
inline void drawMapCallout(Gfx& g, float x, float baseY, float fs, float tracking, Align al,
                           const std::wstring& txt, const Color& fg, const Color& rimCol, float sc, bool withDot = false,
                           Color dotCol = {}) {
    const float tw = g.textWidth(F_MONO_M, fs, txt, tracking);
    const float ch = g.capHeight(F_MONO_M, fs);
    const float dotW = withDot ? (8.5f * sc) : 0.f;
    const float padX = 5.5f * sc, padY = 3.2f * sc;
    const float bw = tw + dotW + padX * 2.f;
    const float bh = ch + padY * 2.f;
    const float bx = (al == Align::Right) ? (x - bw) : (al == Align::Center ? (x - bw * 0.5f) : x);
    const float by = baseY - ch - padY;
    g.fillRoundRect(bx, by, bw, bh, 2.5f * sc, Color{0.020f, 0.036f, 0.062f, 0.78f});
    g.strokeRoundRect(bx, by, bw, bh, 2.5f * sc, rimCol, 1.f);
    float tx = bx + padX;
    if (withDot) {
        g.fillCircle(tx + 2.2f * sc, by + bh * 0.5f, 1.9f * sc, dotCol);
        tx += dotW;
    }
    g.text(F_MONO_M, fs, tx, baseY, txt, fg, Align::Left, tracking);
}

// ---------------------------------------------------------------- Helper: Strip prefix for crisp Instrument Card labels
inline std::string stripPrefix(const std::string& s, const char* pfx) {
    const size_t n = std::strlen(pfx);
    if (s.size() >= n && s.compare(0, n, pfx) == 0) return s.substr(n);
    return s;
}

inline std::string fmtCoordLatLon(double lat, double lon) {
    return fmt("%.1f\xC2\xB0%c  %.1f\xC2\xB0%c", std::fabs(lat), lat >= 0.0 ? 'N' : 'S',
               std::fabs(lon), lon >= 0.0 ? 'E' : 'W');
}

// ---------------------------------------------------------------- Helper: Clean Flat Hairline Observatory Card
inline void drawObservatoryCard(Gfx& g, float x, float y, float w, float h, float sc, float alpha,
                                const Color& accent, const std::wstring& kicker, const std::wstring& hero,
                                const std::vector<std::pair<std::wstring, std::wstring>>& rows) {
    if (alpha <= 0.02f || w < 40.f || h < 40.f) return;
    const float r = std::round(4.f * sc);
    // Flat architectural obsidian-slate surface + razor-crisp hairline rim + signature 1.5px top accent rule
    g.fillRoundRect(x, y, w, h, r, Color{0.036f, 0.062f, 0.096f, 0.68f * alpha});
    g.strokeRoundRect(x, y, w, h, r, Color{0.44f, 0.64f, 0.80f, 0.16f * alpha}, 1.f);
    g.line(x + r, y + 0.75f, x + w - r, y + 0.75f, mulA(accent, 0.58f * alpha), 1.5f, false);

    const float px = std::round(15.f * sc);
    const float innerW = std::max(40.f, w - 2.f * px);
    const float kfs = std::max(8.5f, 9.2f * sc);
    const float kBaseY = y + std::round(22.f * sc);
    g.fillCircle(x + px + 2.5f * sc, kBaseY - g.capHeight(F_MONO_M, kfs) * 0.45f, 2.0f * sc, mulA(accent, 0.92f * alpha));
    g.text(F_MONO_M, kfs, x + px + 10.f * sc, kBaseY,
           g.ellipsize(F_MONO_M, kfs, kicker, innerW - 10.f * sc, 0.14f),
           Color{0.68f, 0.80f, 0.90f, 0.84f * alpha}, Align::Left, 0.14f);

    // Primary bold luminous readout
    const float hfs = std::max(14.f, 18.5f * sc);
    const float hBaseY = kBaseY + std::round(28.f * sc);
    g.text(F_MEDIUM, hfs, x + px, hBaseY,
           g.ellipsize(F_MEDIUM, hfs, hero, innerW, 0.01f),
           Color{0.97f, 0.98f, 1.00f, 0.98f * alpha}, Align::Left, 0.01f);

    // Subtle hairline separator beneath hero stat
    const float divY = hBaseY + std::round(14.f * sc);
    g.line(x + px, divY, x + w - px, divY, Color{0.65f, 0.80f, 0.92f, 0.12f * alpha}, 1.f, false);

    // Structured key-value telemetry rows (bold medium monospace for instant legibility)
    const float rfs = std::max(8.5f, 9.8f * sc);
    const float availH = (y + h - 12.f * sc) - (divY + 10.f * sc);
    const int maxRows = (availH >= 66.f * sc) ? 3 : ((availH >= 40.f * sc) ? 2 : 1);
    const int nRows = std::min((int)rows.size(), maxRows);
    const float rowStep = (nRows > 0) ? std::min(25.f * sc, availH / (float)nRows) : 22.f * sc;
    for (int i = 0; i < nRows; ++i) {
        const float ry = divY + 16.f * sc + (float)i * rowStep;
        const std::wstring& k = rows[(size_t)i].first;
        const std::wstring& v = rows[(size_t)i].second;
        const float kw = g.textWidth(F_MONO_M, rfs, k, 0.08f);
        const float valMax = std::max(40.f, innerW - kw - 10.f * sc);
        g.text(F_MONO_M, rfs, x + px, ry, k, Color{0.58f, 0.70f, 0.80f, 0.80f * alpha}, Align::Left, 0.08f);
        g.text(F_MONO_M, rfs, x + w - px, ry, g.ellipsize(F_MONO_M, rfs, v, valMax, 0.05f),
               Color{0.92f, 0.95f, 0.99f, 0.96f * alpha}, Align::Right, 0.05f);
    }
}

} // namespace world_gfx

void worldRelease(gfx::Gfx& g) {
    auto& wc = world_gfx::cache();
    g.freeBitmap(wc.baseBmp);
    g.freeBitmap(wc.atmoBmp);
    g.freeBitmap(wc.earthBmp);
    wc.baseW = wc.baseH = 0;
    wc.baseLatMax = wc.baseLatMin = 0.0;
    wc.atmoUpdatedAt = -1e9;
    wc.atmoSubLat = wc.atmoSubLon = 1e9;
    wc.atmoLatMax = wc.atmoLatMin = 0.0;
    wc.atmoKp = -1.0;
    wc.atmoOvSize = (size_t)-1;
    wc.atmoCfgHash = 0;
    wc.earthGen = 0;
    wc.earthLoadedPath.clear();
}

void App::renderWorld(gfx::Gfx& g, int w, int h) {
    using namespace gfx;
    using namespace world_gfx;
    using util::fmt;

    const MapLayout L = computeLayout(w, h, st.worldBreathing);
    const float W = L.W, H = L.H;
    const float msc = L.mapSc;
    const float usc = L.uiSc;
    WorldCache& wc = cache();

    // 1. Deep gallery obsidian-slate architectural backdrop (safe under burn-in pixelShift)
    g.fillRect(-32.f, -32.f, W + 64.f, H + 64.f, rgb(0x05090F));
    g.vGradient3Rect(0.f, 0.f, W, H, rgb(0x060C14), rgb(0x070E18), rgb(0x04070C), 0.46f);
    if (L.framed) {
        // Subtle ambient hydrographic aura behind the framed World Atlas plate
        g.glowEllipse(L.clipX + L.clipW * 0.5f, L.clipY + L.clipH * 0.5f,
                      L.clipW * 0.62f, L.clipH * 0.68f, rgb(0x1E4668), 0.10f);
    }

    // 2. Exact astronomical positions, cached ISS pass, and Kp
    double subLat = 0.0, subLon = 0.0, moonLat = 0.0, moonLon = 0.0;
    world::subsolarPoint(now, subLat, subLon);
    world::sublunarPoint(now, moonLat, moonLon);
    const float kp = (spaceWx.valid && spaceWx.kp > 0.1) ? (float)spaceWx.kp : 2.6f;
    const world::HistoryPin otd = world::onThisDayPin(now, tzOff);

    const auto& issElem = worldData.sats[world::SAT_ISS];
    const bool issStale = world::isOrbitStale(issElem, now);
    const int issAgeDays = world::orbitAgeDays(issElem, now);
    if (st.worldCrew || st.worldSatIss || st.worldIssChime) {
        if (issStale) {
            // Never present drifted pass predictions or trigger a flyover chime from stale orbit elements.
            wc.issPass = world::PassInfo{};
            worldIssChimed = false;
        } else {
            if (std::fabs(now - wc.passCalcAt) > 15.0 || std::fabs(st.geo.lat - wc.passLat) > 0.01 ||
                std::fabs(st.geo.lon - wc.passLon) > 0.01 || issElem.epochUnix != wc.passEpoch) {
                wc.issPass = world::nextSatellitePass(issElem, now, st.geo.lat, st.geo.lon);
                wc.passCalcAt = now;
                wc.passLat = st.geo.lat; wc.passLon = st.geo.lon;
                wc.passEpoch = issElem.epochUnix;
            }
            if (st.worldIssChime && !isSaver && !incenseShotMode) {
                if (wc.issPass.overheadNow) {
                    if (!worldIssChimed) { worldIssChimed = true; world::playIssFlyoverChime(); }
                } else {
                    worldIssChimed = false;
                }
            }
        }
    }

    // Active global M4.5+ quake list sourced strictly from Meridian's shared USGS poller (quakeData) when st.quakeWatch is ON
    std::vector<world::GlobalQuake> qList;
    if (st.quakeWatch && quakeData.valid) {
        for (const auto& q : quakeData.list) {
            if (q.mag >= 4.5) qList.push_back({q.id, q.place, q.lat, q.lon, q.mag, q.depthKm, q.timeSec});
        }
        std::sort(qList.begin(), qList.end(), [](const world::GlobalQuake& a, const world::GlobalQuake& b) {
            if (std::fabs(a.mag - b.mag) > 0.35) return a.mag > b.mag;
            return a.timeSec > b.timeSec;
        });
        if (qList.size() > 14) qList.resize(14);
    }

    // Precompute ISS current coordinates for header / telemetry cards even before drawing
    const world::SatPos issCur = world::propagateOrbit(worldData.sats[world::SAT_ISS], now);

    // 3. Cached 1:50m Vector Base Map + Silky 360x180 Atmospheric Shader (rendered strictly inside map viewport!)
    ensureBaseMapSprite(g, wc, (int)std::round(L.mapW), (int)std::round(L.mapH), L.latMax, L.latMin);
    updateAtmoBitmap(g, wc, st.worldTerminator, st.worldPolarCaps, st.worldAurora, worldData, subLat, subLon, (double)kp, now, L.latMax, L.latMin);

    g.pushClip(L.clipX, L.clipY, L.clipW, L.clipH);

    // 3a. Blit cached vector atlas across visible tiles (1 tile normally, seamless east/west wrap on ultrawide!)
    if (wc.baseBmp.bmp) {
        for (int tile = L.tileLo; tile <= L.tileHi; ++tile) {
            g.drawBitmapRect(wc.baseBmp, L.mapX + (float)tile * L.mapW, L.mapY, L.mapW, L.mapH, 1.f);
        }
    }

    // 3b. Opt-in NASA GIBS VIIRS Black Marble night-lights backdrop (when enabled & cached)
    if (st.worldEarthImg && !worldData.earthImgPath.empty()) {
        if (!wc.earthBmp.bmp || wc.earthGen != worldData.earthImgGen || wc.earthLoadedPath != worldData.earthImgPath) {
            g.freeBitmap(wc.earthBmp);
            wc.earthBmp = g.loadImage(worldData.earthImgPath, 16u * 1024u * 1024u);
            wc.earthGen = worldData.earthImgGen;
            wc.earthLoadedPath = worldData.earthImgPath;
        }
        if (wc.earthBmp.bmp && wc.earthBmp.w > 0 && wc.earthBmp.h > 0) {
            const float sy = (float)((90.0 - L.latMax) / 180.0 * (double)wc.earthBmp.h);
            const float sh = (float)(L.latSpan / 180.0 * (double)wc.earthBmp.h);
            for (int tile = L.tileLo; tile <= L.tileHi; ++tile) {
                g.drawBitmapSubScaled(wc.earthBmp, L.mapX + (float)tile * L.mapW, L.mapY, L.mapW, L.mapH,
                                      0.f, sy, (float)wc.earthBmp.w, sh, 0.42f, false);
            }
        }
    }

    // 3c. Blit silky premultiplied BGRA atmospheric layer (sunlit Day + velvety Night + Rayleigh twilight + polar caps + aurora!)
    if (wc.atmoBmp.bmp && (st.worldTerminator || st.worldPolarCaps || st.worldAurora)) {
        for (int tile = L.tileLo; tile <= L.tileHi; ++tile) {
            g.drawBitmapRect(wc.atmoBmp, L.mapX + (float)tile * L.mapW, L.mapY, L.mapW, L.mapH, 1.f);
        }
    }

    // 3c-2. Cartographic Continent & Ocean Labels (adaptive Day/Night luminance so night-side regions stay effortlessly legible!)
    {
        struct GeoLabel { double lon, lat; const wchar_t* text; bool isOcean; };
        const double antLat = (L.latMin < -74.0) ? -75.5 : -67.2;
        const GeoLabel kLabels[] = {
            // Continents
            { -101.0,  50.0, L"NORTH AMERICA",  false },
            {  -58.5, -13.5, L"SOUTH AMERICA",  false },
            {   16.5,  51.5, L"EUROPE",         false },
            {   21.5,   4.5, L"AFRICA",         false },
            {   90.0,  47.5, L"ASIA",           false },
            {  134.0, -25.0, L"AUSTRALIA",      false },
            {   14.0, antLat, L"ANTARCTICA",    false },
            // Oceans & Regions
            { -150.0,   6.0, L"NORTH PACIFIC",  true  },
            { -130.0, -28.0, L"SOUTH PACIFIC",  true  },
            {  -40.0,  31.5, L"NORTH ATLANTIC", true  },
            {  -18.0, -26.0, L"SOUTH ATLANTIC", true  },
            {   78.0, -23.0, L"INDIAN OCEAN",   true  },
            {  147.0,  13.5, L"ASIA-PACIFIC",   true  },
            {   26.0,  74.8, L"ARCTIC OCEAN",   true  },
            {  -84.0, -59.5, L"SOUTHERN OCEAN", true  },
            {  104.0, -59.5, L"SOUTHERN OCEAN", true  },
        };
        const float contFs  = std::max(8.2f, 11.0f * msc);
        const float oceanFs = std::max(7.2f,  9.4f * msc);
        const double sinS = std::sin(astro::rad(subLat)), cosS = std::cos(astro::rad(subLat));
        for (const auto& lb : kLabels) {
            const double latR = astro::rad(lb.lat);
            const double sinAlt = std::sin(latR) * sinS + std::cos(latR) * cosS * std::cos(astro::rad(lb.lon - subLon));
            const float sunK = st.worldTerminator ? smoothstep(-0.15f, 0.18f, (float)sinAlt) : 1.0f;
            const float fs = lb.isOcean ? oceanFs : contFs;
            const float tr = lb.isOcean ? 0.25f : 0.23f;
            const float tw = g.textWidth(F_MONO_M, fs, lb.text, tr);
            const float ch = g.capHeight(F_MONO_M, fs);
            const Color col = lb.isOcean
                ? Color{0.52f + 0.08f * sunK, 0.74f + 0.08f * sunK, 0.90f + 0.06f * sunK, 0.36f + 0.20f * sunK}
                : Color{0.78f + 0.10f * sunK, 0.88f + 0.07f * sunK, 0.96f + 0.04f * sunK, 0.44f + 0.26f * sunK};
            const float ly = L.y(lb.lat);
            for (int tile = L.tileLo; tile <= L.tileHi; ++tile) {
                const float lx = L.x(lb.lon, tile);
                if (lx + tw * 0.5f < L.clipX + 4.f || lx - tw * 0.5f > L.clipX + L.clipW - 4.f) continue;
                if (!lb.isOcean) {
                    g.glowEllipse(lx, ly - ch * 0.25f, tw * 0.62f + 10.f * msc, ch * 1.15f + 4.f * msc, rgb(0x04080E), 0.50f);
                }
                g.text(F_MONO_M, fs, lx, ly + ch * 0.35f, lb.text, col, Align::Center, tr);
            }
        }
    }

    // 3d. Subtle polar-cap index captions (only on wide / medium-wide maps where polar zones are tall enough)
    if (st.worldPolarCaps && std::fabs(subLat) > 1.0 && L.mapH >= 340.f) {
        const double capLat = 90.0 - std::fabs(subLat);
        const bool southSun = (subLat < 0.0);
        const float yNorth = L.y(capLat);
        const float ySouth = L.y(-capLat);
        const float pfs = std::max(8.f, 9.2f * msc);
        const float rightX = L.clipX + L.clipW - 14.f * msc;
        if (yNorth - L.clipY > 18.f * msc) {
            g.text(F_MONO_M, pfs, rightX, std::max(L.clipY + 13.f * msc, yNorth - 6.f * msc),
                   southSun ? L"POLAR NIGHT  \xB7  ARCTIC" : L"MIDNIGHT SUN  \xB7  ARCTIC",
                   southSun ? Color{0.64f, 0.78f, 0.94f, 0.68f} : Color{0.97f, 0.84f, 0.58f, 0.70f}, Align::Right, 0.12f);
        }
        if ((L.clipY + L.clipH) - ySouth > 18.f * msc) {
            g.text(F_MONO_M, pfs, rightX, std::min(L.clipY + L.clipH - 7.f * msc, ySouth + 13.f * msc),
                   southSun ? L"MIDNIGHT SUN  \xB7  ANTARCTIC" : L"POLAR NIGHT  \xB7  ANTARCTIC",
                   southSun ? Color{0.97f, 0.84f, 0.58f, 0.70f} : Color{0.64f, 0.78f, 0.94f, 0.68f}, Align::Right, 0.12f);
        }
    }

    // 3e. Gentle warm scatter of city lights glowing strictly on the night hemisphere
    if (st.worldTerminator) {
        size_t nCities = 0;
        const world::CityLight* cities = world::cityLightsCatalog(nCities);
        const double sinS = std::sin(astro::rad(subLat)), cosS = std::cos(astro::rad(subLat));
        for (size_t i = 0; i < nCities; ++i) {
            if (cities[i].lat > L.latMax || cities[i].lat < L.latMin) continue;
            const double latR = astro::rad(cities[i].lat);
            const double sinAlt = std::sin(latR) * sinS + std::cos(latR) * cosS * std::cos(astro::rad(cities[i].lon - subLon));
            if (sinAlt > -0.025) continue;
            const float darkK = clamp01((float)((-sinAlt - 0.025) / 0.14));
            const float wt = cities[i].weight * darkK;
            for (int tile = L.tileLo; tile <= L.tileHi; ++tile) {
                const float cx = L.x(cities[i].lon, tile);
                if (cx < L.clipX - 8.f || cx > L.clipX + L.clipW + 8.f) continue;
                const float cy = L.y(cities[i].lat);
                g.glow(cx, cy, (4.8f + 3.6f * wt) * msc, rgb(0xFFC872), 0.22f * wt);
                g.fillCircle(cx, cy, (0.85f + 0.62f * wt) * msc, Color{1.0f, 0.91f, 0.70f, 0.82f * wt});
            }
        }
    }

    // 4. 2D Label Collision Registry (only reserves clock zone when clock floats over map in Wide mode!)
    struct LabelBox { float x0, y0, x1, y1; };
    std::vector<LabelBox> usedLabels;
    const float clkCapH = g.capHeight(F_MEDIUM, L.clkEm);
    if (L.clkOverMap) {
        const float clkPadTop = st.worldBreathing ? 42.f * usc : 26.f * usc;
        const float clkPadBot = st.worldBreathing ? 86.f * usc : 66.f * usc;
        usedLabels.push_back({L.clkX - 24.f * usc, L.clkBaseY - clkCapH - clkPadTop,
                              L.clkX + 435.f * usc, L.clkBaseY + clkPadBot});
    }
    auto hitsClockZone = [&](float px, float py) {
        if (!L.clkOverMap || usedLabels.empty()) return false;
        const auto& cb = usedLabels[0];
        return px >= cb.x0 && px <= cb.x1 && py >= cb.y0 && py <= cb.y1;
    };
    const float edgePadX = std::max(14.f, 20.f * msc);
    const float edgePadY = std::max(12.f, 16.f * msc);
    auto placeLabel = [&](float ax, float ay, float gapX, float gapY, float tw, float th,
                          float& outX, float& outBaseY, Align& outAl) -> bool {
        struct CandPos { float bx, by; float tx; Align al; };
        const float pad = 4.5f * msc;
        const CandPos cands[6] = {
            { ax + gapX,             ay - th * 0.5f,    ax + gapX,             Align::Left  },
            { ax - gapX - tw,        ay - th * 0.5f,    ax - gapX,             Align::Right },
            { ax + gapX * 0.7f,      ay + gapY,         ax + gapX * 0.7f,      Align::Left  },
            { ax + gapX * 0.7f,      ay - gapY - th,    ax + gapX * 0.7f,      Align::Left  },
            { ax - gapX * 0.7f - tw, ay + gapY,         ax - gapX * 0.7f,      Align::Right },
            { ax - gapX * 0.7f - tw, ay - gapY - th,    ax - gapX * 0.7f,      Align::Right },
        };
        for (const auto& c : cands) {
            const float x0 = c.bx - pad, y0 = c.by - pad, x1 = c.bx + tw + pad, y1 = c.by + th + pad;
            if (x0 < L.clipX + edgePadX || x1 > L.clipX + L.clipW - edgePadX ||
                y0 < L.clipY + edgePadY || y1 > L.clipY + L.clipH - edgePadY) continue;
            bool clash = false;
            for (const auto& b : usedLabels) {
                if (x0 < b.x1 && x1 > b.x0 && y0 < b.y1 && y1 > b.y0) { clash = true; break; }
            }
            if (!clash) {
                usedLabels.push_back({x0, y0, x1, y1});
                outX = c.tx;
                outBaseY = c.by + th * 0.80f;
                outAl = c.al;
                return true;
            }
        }
        return false;
    };

    // 5. Inner-Left Latitude Registration Ticks (+60, +30, 0, -30, -60) — crisp, never colliding with Antarctica!
    {
        const float gfs = std::max(8.f, 9.5f * msc);
        const Color notchCol{0.56f, 0.74f, 0.88f, 0.28f};
        const int lats3[3] = {30, 0, -30};
        const int lats5[5] = {60, 30, 0, -30, -60};
        const int* latList = (L.mapH >= 420.f) ? lats5 : lats3;
        const int latCount = (L.mapH >= 420.f) ? 5 : 3;
        for (int i = 0; i < latCount; ++i) {
            const int lat = latList[i];
            const float gy = L.y((double)lat);
            if (gy < L.clipY + 14.f || gy > L.clipY + L.clipH - 12.f) continue;
            g.line(L.clipX, gy, L.clipX + 5.f * msc, gy, notchCol, 1.f, false);
            const std::wstring lb = lat > 0 ? Ws(fmt("+%d\xC2\xB0", lat)) : (lat < 0 ? Ws(fmt("%d\xC2\xB0", lat)) : L"0\u00B0");
            g.text(F_MONO_M, gfs, L.clipX + 9.f * msc, gy - 3.5f * msc, lb, Color{0.58f, 0.70f, 0.80f, 0.68f}, Align::Left, 0.06f);
        }
    }

    // 6. Seasonal Migration Trails [baked, offline, toggleable]
    if (st.worldMigrations) {
        size_t nMig = 0;
        const world::MigrationRoute* routes = world::migrationCatalog(nMig);
        const util::LocalTime lt = util::toLocal(now, tzOff);
        for (size_t ri = 0; ri < nMig; ++ri) {
            const auto& r = routes[ri];
            const bool goingForward = (lt.m >= r.northMonthsStart && lt.m <= r.northMonthsEnd);
            for (int tile = L.tileLo; tile <= L.tileHi; ++tile) {
                std::vector<Pt> seg;
                double prevLon = 1e9;
                for (int k = 0; k < r.count; ++k) {
                    if (prevLon < 1e8 && std::fabs((double)r.lon[k] - prevLon) > 120.0) {
                        if (seg.size() >= 2) g.polyline(seg, false, Color{0.50f, 0.82f, 0.76f, 0.28f}, std::max(0.9f, 1.15f * msc), true);
                        seg.clear();
                    }
                    seg.push_back({L.x(r.lon[k], tile), L.y(r.lat[k])});
                    prevLon = r.lon[k];
                }
                if (seg.size() >= 2) g.polyline(seg, false, Color{0.50f, 0.82f, 0.76f, 0.28f}, std::max(0.9f, 1.15f * msc), true);
            }
            const float uRaw = util::phase(now, 0.045, (double)ri * 0.27, 1.0);
            const float u = goingForward ? uRaw : (1.0f - uRaw);
            const float fIdx = u * (float)(r.count - 1);
            const int i0 = std::max(0, std::min(r.count - 2, (int)fIdx));
            const float frac = fIdx - (float)i0;
            if (std::fabs(r.lon[i0 + 1] - r.lon[i0]) < 120.f) {
                const float mx = L.x(r.lon[i0] + (r.lon[i0 + 1] - r.lon[i0]) * frac, 0);
                const float my = L.y(r.lat[i0] + (r.lat[i0 + 1] - r.lat[i0]) * frac);
                g.glow(mx, my, 8.f * msc, rgb(0x7CE0C8), 0.36f);
                g.fillCircle(mx, my, 1.9f * msc, Color{0.72f, 0.94f, 0.88f, 0.88f});
                if (!hitsClockZone(mx, my) && L.mode != LM_PORTRAIT) {
                    const std::wstring mlbl = Ws(r.name);
                    const float mfs = std::max(8.f, 8.6f * msc);
                    float lx = 0, ly = 0; Align la = Align::Left;
                    if (placeLabel(mx, my, 7.f * msc, 8.f * msc, g.textWidth(F_MONO_M, mfs, mlbl, 0.08f) + 10.f * msc, 14.f * msc, lx, ly, la)) {
                        drawMapCallout(g, lx, ly, mfs, 0.08f, la, mlbl, Color{0.68f, 0.88f, 0.82f, 0.80f},
                                       Color{0.46f, 0.78f, 0.72f, 0.22f}, msc);
                    }
                }
            }
        }
    }

    // 8. Faint Shooting Stars on the Night Hemisphere [offline]
    if (st.worldMeteors) {
        bool showerActive = false;
        for (const auto& ev : events) if (ev.kind == skyev::METEOR && ev.active(now)) { showerActive = true; break; }
        const int slots = showerActive ? 5 : 2;
        const double period = showerActive ? 4.5 : 11.0;
        const double sinS = std::sin(astro::rad(subLat)), cosS = std::cos(astro::rad(subLat));
        for (int k = 0; k < slots; ++k) {
            const double tShift = now + (double)k * (period / (double)slots);
            const long long cycle = (long long)std::floor(tShift / period);
            const double age = tShift - (double)cycle * period;
            if (age > 0.75) continue;
            uint32_t hv = (uint32_t)(cycle * 2654435761ULL ^ (uint64_t)(k * 1013904223ULL));
            hv ^= hv >> 16; hv *= 0x7feb352du; hv ^= hv >> 15;
            const double lon = -170.0 + (double)(hv & 0xFFFFu) / 65535.0 * 340.0;
            hv *= 0x846ca68bu; hv ^= hv >> 16;
            const double lat = -55.0 + (double)(hv & 0xFFFFu) / 65535.0 * 115.0;
            const double sinAlt = std::sin(astro::rad(lat)) * sinS + std::cos(astro::rad(lat)) * cosS * std::cos(astro::rad(lon - subLon));
            if (sinAlt > -0.14) continue;
            const float u = (float)(age / 0.75);
            const float fade = std::sin(u * 3.1415926f);
            const float x0 = L.x(lon, 0), y0 = L.y(lat);
            const float len = (24.f + 20.f * (float)((hv >> 16) & 0xFF) / 255.f) * msc;
            const float ang = 0.42f + 0.35f * (float)((hv >> 24) & 0xFF) / 255.f;
            const float hx = x0 + std::cos(ang) * len * u, hy = y0 + std::sin(ang) * len * u;
            const float tx = hx - std::cos(ang) * len * 0.42f, ty = hy - std::sin(ang) * len * 0.42f;
            g.line(tx, ty, hx, hy, Color{0.85f, 0.92f, 1.0f, 0.46f * fade}, std::max(0.8f, 1.0f * msc), true);
            g.fillCircle(hx, hy, 1.2f * msc, Color{0.96f, 0.98f, 1.0f, 0.76f * fade});
        }
    }

    // 9. Subsolar Marker (Solstice) & Sublunar Tide Ring [offline]
    if (st.worldSolstice) {
        const float sx = L.x(subLon, 0), sy = L.y(subLat);
        if (!hitsClockZone(sx, sy)) {
            g.glow(sx, sy, 13.f * msc, rgb(0xF6C86E), 0.24f);
            g.strokeCircle(sx, sy, 4.5f * msc, Color{0.96f, 0.80f, 0.48f, 0.56f}, std::max(0.85f, 1.0f * msc));
            g.fillCircle(sx, sy, 1.7f * msc, Color{1.0f, 0.92f, 0.72f, 0.86f});
        }
    }
    if (st.worldTides) {
        const float mx = L.x(moonLon, 0), my = L.y(moonLat);
        if (!hitsClockZone(mx, my)) {
            double ph = std::fmod(moon.elongation, 360.0) / 360.0;
            if (ph < 0.0) ph += 1.0;
            const float distQuarter = std::min(std::fabs((float)ph - 0.25f), std::fabs((float)ph - 0.75f));
            const float tideR = (9.5f + 8.5f * clamp01(distQuarter * 4.0f)) * msc;
            g.strokeCircle(mx, my, tideR, Color{0.68f, 0.78f, 0.90f, 0.25f}, std::max(0.75f, 0.9f * msc));
            g.strokeCircle(mx, my, tideR * 1.45f, Color{0.68f, 0.78f, 0.90f, 0.12f}, std::max(0.75f, 0.9f * msc));
            g.fillCircle(mx, my, 2.5f * msc, Color{0.84f, 0.89f, 0.96f, 0.80f});
        }
    }

    // 10. Real Solar Eclipse Shadow Disk [offline]
    if (st.worldEclipse) {
        const double dRa = astro::rad(moon.eq.ra - sun.eq.ra);
        const double sep = astro::deg(std::acos(std::max(-1.0, std::min(1.0,
            std::sin(astro::rad(sun.eq.dec)) * std::sin(astro::rad(moon.eq.dec)) +
            std::cos(astro::rad(sun.eq.dec)) * std::cos(astro::rad(moon.eq.dec)) * std::cos(dRa)))));
        if (sep < 1.35) {
            const float ex = L.x(subLon, 0), ey = L.y(subLat);
            const float penR = 50.f * msc, umbR = 11.f * msc;
            g.radialEllipse(ex, ey, penR, penR * 0.85f, 0.f, 0.f,
                            {{0.f, Color{0.01f, 0.01f, 0.02f, 0.85f}}, {0.4f, Color{0.02f, 0.03f, 0.05f, 0.45f}}, {1.f, Color{0.f, 0.f, 0.f, 0.f}}});
            g.fillCircle(ex, ey, umbR, Color{0.01f, 0.01f, 0.02f, 0.92f});
            g.strokeCircle(ex, ey, umbR + 2.f * msc, Color{0.96f, 0.78f, 0.44f, 0.65f}, 1.15f * msc);
            g.text(F_MONO_M, std::max(8.5f, 9.2f * msc), ex, ey + penR * 0.55f, L"SOLAR ECLIPSE SHADOW", Color{0.96f, 0.82f, 0.54f, 0.86f}, Align::Center, 0.12f);
        }
    }

    // 11. On This Day, Pinned [offline]
    if (st.worldOnThisDay) {
        const float px = L.x(otd.lon, 0), py = L.y(otd.lat);
        if (!hitsClockZone(px, py) && py >= L.clipY + 12.f && py <= L.clipY + L.clipH - 12.f) {
            g.strokeCircle(px, py, 5.0f * msc, Color{0.78f, 0.84f, 0.92f, 0.38f}, 1.f);
            g.fillCircle(px, py, 1.9f * msc, Color{0.90f, 0.95f, 1.0f, 0.84f});
            if (L.mode != LM_PORTRAIT) {
                const std::wstring olbl = Ws(util::upper(otd.title));
                const float ofs = std::max(8.f, 8.6f * msc);
                float lx = 0, ly = 0; Align la = Align::Left;
                if (placeLabel(px, py, 9.f * msc, 9.f * msc, g.textWidth(F_MONO_M, ofs, olbl, 0.06f) + 11.f * msc, 15.f * msc, lx, ly, la)) {
                    drawMapCallout(g, lx, ly, ofs, 0.06f, la, olbl, Color{0.84f, 0.90f, 0.96f, 0.88f},
                                   Color{0.58f, 0.72f, 0.84f, 0.22f}, msc);
                }
            }
        }
    }

    // 12. Live Global Tropical Cyclones / Storms (shared with st.stormWatch / StormWorker)
    if (st.stormWatch && stormData.valid && !stormData.list.empty()) {
        int drawn = 0;
        for (const auto& s : stormData.list) {
            if (drawn >= 6) break;
            if (s.lat < L.latMin || s.lat > L.latMax) continue;
            const float sx = L.x(s.lon, 0), sy = L.y(s.lat);
            if (hitsClockZone(sx, sy)) continue;
            ++drawn;
            const float spin = util::phase(now, s.lat >= 0.0 ? -1.4 : 1.4);
            g.glow(sx, sy, 20.f * msc, rgb(0x52B8D8), 0.24f);
            g.strokeCircle(sx, sy, 10.f * msc, Color{0.44f, 0.78f, 0.90f, 0.44f}, 1.f);
            for (int arm = 0; arm < 2; ++arm) {
                std::vector<Pt> pts;
                for (int k = 0; k <= 12; ++k) {
                    const float t = (float)k / 12.f;
                    const float a = spin + (float)arm * 3.1415926f + t * 2.4f * (s.lat >= 0.0 ? 1.f : -1.f);
                    const float rad = (2.8f + 11.5f * t) * msc;
                    pts.push_back({sx + std::cos(a) * rad, sy + std::sin(a) * rad});
                }
                g.polyline(pts, false, Color{0.54f, 0.86f, 0.96f, 0.68f}, std::max(0.95f, 1.15f * msc), true);
            }
            g.fillCircle(sx, sy, 2.2f * msc, rgb(0xBCEEFF));
            std::string lbl = util::upper(s.kind.empty() ? "STORM" : s.kind) + " " + util::upper(s.name);
            if (s.windKmh > 10.0 && L.mode != LM_PORTRAIT) lbl += fmt(" \xC2\xB7 %.0f KM/H", s.windKmh);
            const std::wstring wlbl = Ws(lbl);
            const float sfs = std::max(8.2f, 9.2f * msc);
            float lx = 0, ly = 0; Align la = Align::Left;
            if (placeLabel(sx, sy, 15.f * msc, 14.f * msc, g.textWidth(F_MONO_M, sfs, wlbl, 0.08f) + 12.f * msc, 16.f * msc, lx, ly, la)) {
                drawMapCallout(g, lx, ly, sfs, 0.08f, la, wlbl, Color{0.80f, 0.94f, 1.00f, 0.96f},
                               Color{0.44f, 0.78f, 0.90f, 0.34f}, msc);
            }
        }
    }

    // 13. Live Global Earthquakes (shared with st.quakeWatch / quakes::Poller — zero downloads & zero rings when off!)
    if (st.quakeWatch) {
        std::vector<Pt> qPlaced;
        const size_t maxQuakes = (L.mode == LM_PORTRAIT) ? 3u : 5u;
        for (const auto& q : qList) {
            if (qPlaced.size() >= maxQuakes) break;
            if (q.lat < L.latMin || q.lat > L.latMax) continue;
            const float qx = L.x(q.lon, 0), qy = L.y(q.lat);
            if (hitsClockZone(qx, qy)) continue;
            bool clash = false;
            for (const auto& p : qPlaced) if (std::hypot(p.x - qx, p.y - qy) < 52.f * msc) { clash = true; break; }
            if (clash) continue;
            qPlaced.push_back({qx, qy});
            const float pulse = util::phase(now, 0.42, (double)qPlaced.size() * 0.31, 1.0);
            const float magScale = clamp01((float)((q.mag - 4.0) / 3.5));
            const float maxR = (16.f + 11.f * magScale) * msc;
            g.glow(qx, qy, 9.f * msc, rgb(0xE8B468), 0.34f);
            for (int r = 1; r <= 3; ++r) {
                const float rr = maxR * ((float)r / 3.f);
                const float ra = (0.40f - 0.09f * (float)r);
                g.strokeCircle(qx, qy, rr, Color{0.88f, 0.72f, 0.48f, ra}, std::max(0.75f, 0.9f * msc));
            }
            g.strokeCircle(qx, qy, maxR * (0.25f + 0.85f * pulse), Color{0.94f, 0.78f, 0.52f, 0.38f * (1.f - pulse)}, std::max(0.75f, 0.9f * msc));
            g.fillCircle(qx, qy, 1.9f * msc, rgb(0xFFE6B5));
            const std::wstring qlbl = Ws(fmt("M%.1f SEISMIC", q.mag));
            const float qfs = std::max(8.f, 8.8f * msc);
            float lx = 0, ly = 0; Align la = Align::Left;
            if (placeLabel(qx, qy, 14.f * msc, 13.f * msc, g.textWidth(F_MONO_M, qfs, qlbl, 0.08f) + 12.f * msc, 15.f * msc, lx, ly, la)) {
                drawMapCallout(g, lx, ly, qfs, 0.08f, la, qlbl, Color{0.93f, 0.94f, 0.96f, 0.96f},
                               Color{0.88f, 0.72f, 0.48f, 0.28f}, msc);
            }
        }
    }

    // 14. Major Satellites & Ground Tracks
    struct SatSpec { int id; bool enabled; Color core; Color glow; };
    const SatSpec secondarySats[4] = {
        { world::SAT_TERRA,  st.worldSatTerra,  rgb(0x78C8A4), rgb(0x78C8A4) },
        { world::SAT_NOAA20, st.worldSatNoaa20, rgb(0x74B2E2), rgb(0x74B2E2) },
        { world::SAT_HUBBLE, st.worldSatHubble, rgb(0xA49CF0), rgb(0xA49CF0) },
        { world::SAT_CSS,    st.worldSatCss,    rgb(0x6CD4C4), rgb(0x6CD4C4) },
    };
    for (const auto& s : secondarySats) {
        if (!s.enabled) continue;
        const auto& el = worldData.sats[s.id];
        world::SatPos sp{}; float hdg = 0.f;
        drawOrbitTrack(g, el, now, L, s.core, s.glow, std::max(0.75f, 0.85f * msc), false, sp, hdg);
        if (!sp.valid) continue;
        const float sx = L.x(sp.lonDeg, 0), sy = L.y(sp.latDeg);
        g.glow(sx, sy, 8.5f * msc, s.core, 0.36f);
        g.fillCircle(sx, sy, 2.2f * msc, lerp(s.core, rgb(0xFFFFFF), 0.45f));
        if (!hitsClockZone(sx, sy) && L.mode != LM_PORTRAIT) {
            const bool satStale = world::isOrbitStale(el, now);
            const std::wstring lbl = satStale
                ? Ws(fmt("%s \xC2\xB7 APPROX (%dD OLD)", el.shortLabel.c_str(), world::orbitAgeDays(el, now)))
                : Ws(fmt("%s \xC2\xB7 %.0f KM", el.shortLabel.c_str(), sp.altKm));
            const float sfs = std::max(8.2f, 9.0f * msc);
            float lx = 0, ly = 0; Align la = Align::Left;
            if (placeLabel(sx, sy, 10.f * msc, 11.f * msc, g.textWidth(F_MONO_M, sfs, lbl, 0.08f) + 12.f * msc, 15.f * msc, lx, ly, la)) {
                drawMapCallout(g, lx, ly, sfs, 0.08f, la, lbl, withA(lerp(s.core, rgb(0xFFFFFF), 0.56f), 0.94f),
                               withA(s.core, 0.30f), msc);
            }
        }
    }

    // Hero ISS unbroken golden orbital wave + +XVV solar-panel spacecraft + crisp champagne micro-callout
    if (st.worldSatIss) {
        const auto& el = worldData.sats[world::SAT_ISS];
        world::SatPos sp{}; float hdg = 0.f;
        drawOrbitTrack(g, el, now, L, rgb(0xECCB8E), rgb(0xE8B968), std::max(1.10f, 1.35f * msc), true, sp, hdg);
        if (sp.valid) {
            const float sx = L.x(sp.lonDeg, 0), sy = L.y(sp.latDeg);
            drawIssIcon(g, sx, sy, hdg, msc);
            const std::wstring lbl = issStale
                ? Ws(fmt("ISS  \xC2\xB7  APPROX (%dD OLD)", issAgeDays))
                : Ws(fmt("ISS  \xC2\xB7  ALT %.0f KM", sp.altKm));
            const float ifs = std::max(8.8f, 10.2f * msc);
            const float badgeW = g.textWidth(F_MONO_M, ifs, lbl, 0.10f) + 21.f * msc;
            float lx = 0, ly = 0; Align la = Align::Left;
            if (placeLabel(sx, sy, 15.f * msc, 14.f * msc, badgeW, 18.f * msc, lx, ly, la)) {
                drawMapCallout(g, lx, ly, ifs, 0.10f, la, lbl, Color{0.98f, 0.96f, 0.90f, 0.98f},
                               Color{0.91f, 0.77f, 0.48f, 0.42f}, msc, true, rgb(0xF5D28B));
            } else {
                const bool rightSide = (sx > L.clipX + L.clipW - badgeW - 24.f * msc);
                const float fbX = rightSide ? (sx - 15.f * msc) : (sx + 15.f * msc);
                const float fbY = std::max(L.clipY + 20.f * msc, std::min(L.clipY + L.clipH - 14.f * msc, sy + 3.5f * msc));
                drawMapCallout(g, fbX, fbY, ifs, 0.10f, rightSide ? Align::Right : Align::Left, lbl,
                               Color{0.98f, 0.96f, 0.90f, 0.98f}, Color{0.91f, 0.77f, 0.48f, 0.42f}, msc, true, rgb(0xF5D28B));
            }
        }
    }

    // 15. Build shared human-readable clock, pass, weather & rotating highlight strings
    const ClockParts cp = clockParts(*this);
    const util::LocalTime lt = util::toLocal(now, tzOff);
    const int tzMin = tzOff / 60;
    const std::string tzTag = fmt("UTC%c%02d:%02d", tzMin < 0 ? '-' : '+', std::abs(tzMin) / 60, std::abs(tzMin) % 60);
    const std::string dateSubStr = fmt("%s %d %s  \xC2\xB7  %s",
                                       util::upper(util::WEEKDAYS[lt.wday]).c_str(), lt.d,
                                       util::upper(util::MONTHS[lt.m - 1]).c_str(), tzTag.c_str());

    std::string passShort, passLong;
    if (st.worldSatIss || st.worldCrew) {
        if (issStale) {
            passShort = fmt("ORBIT STALE (%dD OLD)", issAgeDays);
            passLong  = fmt("ORBIT DATA STALE (%dD OLD \xC2\xB7 OFFLINE)", issAgeDays);
        } else if (wc.issPass.overheadNow) {
            passShort = fmt("ISS OVERHEAD (EL %.0f\xC2\xB0)", wc.issPass.curElDeg);
            passLong  = fmt("ISS OVERHEAD NOW \xC2\xB7 EL %.0f\xC2\xB0", wc.issPass.curElDeg);
        } else if (wc.issPass.found) {
            const int remS = std::max(0, (int)std::lround(wc.issPass.startUnix - now));
            const int hh = remS / 3600, mm = (remS % 3600) / 60, ss = remS % 60;
            if (hh > 0) {
                passShort = fmt("ISS IN %dh %02dm", hh, mm);
                passLong  = fmt("ISS IN %dh %02dm", hh, mm);
            } else {
                passShort = fmt("ISS IN %dm %02ds", mm, ss);
                passLong  = fmt("ISS IN %dm %02ds", mm, ss);
            }
        } else {
            passShort = "ISS TRACKING";
            passLong  = "ISS LIVE TRACKING";
        }
    } else {
        passShort = "EARTH MONITOR";
        passLong  = "WORLD EARTH MONITOR";
    }

    std::string wxCompact, wxTempOnly, wxCondOnly;
    if (wx.valid) {
        const auto kd = weather::describe(wx.cur.code, wx.cur.isDay);
        wxTempOnly = tempStr(*this, wx.cur.temp);
        wxCondOnly = util::upper(kd.text);
        wxCompact  = fmt("%s %s", wxTempOnly.c_str(), wxCondOnly.c_str());
    } else {
        wxTempOnly = util::upper(st.geo.name);
        wxCondOnly = tzTag;
        wxCompact  = util::upper(st.geo.name);
    }

    // 16a. WIDE MODE: Floating Bold Horological Clock over Pacific + Optional Breathing Halo
    if (L.clkOverMap) {
        const float em = L.clkEm;
        const float secEm = em * 0.42f;
        const float hmW = g.timeWidth(F_MEDIUM, em, cp.hm);
        const float secW = (st.seconds && !cp.sec.empty()) ? (g.timeWidth(F_MEDIUM, secEm, cp.sec) + 12.f * usc) : 0.f;
        const float totW = hmW + secW;

        // Soft feathered obsidian radial scrim so bold clock shines with gallery clarity
        g.radialEllipse(L.clkX + totW * 0.46f, L.clkBaseY - clkCapH * 0.34f, totW * 0.78f + 58.f * usc, clkCapH * 1.18f + 46.f * usc,
                        0.f, 0.f, {{0.f, Color{0.020f, 0.038f, 0.064f, 0.80f}}, {0.65f, Color{0.020f, 0.038f, 0.064f, 0.38f}}, {1.f, Color{0.f, 0.f, 0.f, 0.f}}});

        const bool haveLiveCrew = st.worldCrew && worldData.crewLive && worldData.crewCount > 0;
        std::vector<std::string> midLines;
        if (haveLiveCrew && st.worldTerminator && w >= 1080) {
            midLines.push_back(fmt("%d PEOPLE IN ORBIT  \xC2\xB7  %s", worldData.crewCount, util::upper(world::sunriseRegionLabel(subLat, subLon)).c_str()));
        } else {
            if (haveLiveCrew)       midLines.push_back(fmt("%d PEOPLE IN ORBIT RIGHT NOW", worldData.crewCount));
            if (st.worldTerminator) midLines.push_back(util::upper(world::sunriseRegionLabel(subLat, subLon)));
        }
        if (st.worldSolstice)   midLines.push_back(util::upper(world::solsticeNote(now, tzOff, st.geo.lat)));
        if (st.worldTides)      midLines.push_back(util::upper(world::tideStrengthNote(moon)));
        if (st.worldOnThisDay)  midLines.push_back(std::string("ON THIS DAY  \xC2\xB7  ") + util::upper(otd.title));
        if (midLines.empty())   midLines.push_back(issStale ? fmt("ORBIT DATA %dD OLD", issAgeDays) : "LIVE ORBITAL MONITOR");
        const size_t midIdx = (size_t)((long long)std::floor(now / 10.0) % (long long)midLines.size());

        if (st.worldBreathing) {
            const float phase = util::phase(now, 1.0, 0.0, 10.0) / 10.0f;
            const float breath = 0.5f - 0.5f * std::cos(phase * 6.2831853f);
            const float padX = (24.f + 13.f * breath) * usc;
            const float padY = (19.f + 10.f * breath) * usc;
            const float bx = L.clkX - padX, by = L.clkBaseY - clkCapH - padY;
            const float bw = totW + padX * 2.f, bh = clkCapH + 38.f * usc + padY * 2.f;
            const float br = bh * 0.48f;
            g.glowEllipse(bx + bw * 0.5f, by + bh * 0.5f, bw * 0.62f, bh * 0.68f, rgb(0x88C6E8), 0.05f + 0.08f * breath);
            g.strokeRoundRect(bx, by, bw, bh, br, Color{0.74f, 0.87f, 0.95f, 0.18f + 0.26f * breath}, std::max(1.0f, 1.35f * usc));
            g.strokeRoundRect(bx - 6.f * usc * breath, by - 6.f * usc * breath, bw + 12.f * usc * breath, bh + 12.f * usc * breath,
                              br + 6.f * usc * breath, Color{0.74f, 0.87f, 0.95f, 0.06f + 0.10f * breath}, std::max(0.8f, 1.0f * usc));
            g.text(F_MONO_M, 9.4f * usc, bx + bw * 0.5f, by - 8.f * usc,
                   phase < 0.5f ? L"BREATHE IN  \xB7  5S" : L"BREATHE OUT  \xB7  5S",
                   Color{0.78f, 0.90f, 0.98f, 0.54f + 0.34f * breath}, Align::Center, 0.16f);
        }

        g.timeText(F_MEDIUM, em, L.clkX, L.clkBaseY, cp.hm, rgb(0xFFFFFF), rgb(0xE2EBF4), Align::Left);
        if (st.seconds && !cp.sec.empty()) {
            g.timeText(F_MEDIUM, secEm, L.clkX + hmW + 12.f * usc, L.clkBaseY, cp.sec,
                       Color{0.86f, 0.92f, 0.98f, 0.92f}, Color{0.74f, 0.82f, 0.90f, 0.86f}, Align::Left);
        }
        if (!cp.ampm.empty()) {
            const float afs = 13.f * usc;
            g.text(F_MONO_M, afs, L.clkX + hmW + 12.f * usc, L.clkBaseY - clkCapH + g.capHeight(F_MONO_M, afs) + 3.f * usc,
                   cp.ampm, Color{0.84f, 0.90f, 0.96f, 0.90f}, Align::Left, 0.12f);
        }
        g.text(F_MONO_M, 12.2f * usc, L.clkX + 2.f * usc, L.clkBaseY + 29.f * usc, Ws(dateSubStr),
               Color{0.82f, 0.88f, 0.94f, 0.92f}, Align::Left, 0.11f);
        const float hfs = std::max(9.2f, 10.2f * usc);
        const float hlY = st.worldBreathing ? (L.clkBaseY + 86.f * usc) : (L.clkBaseY + 46.f * usc);
        g.fillCircle(L.clkX + 4.5f * usc, hlY, 2.1f * usc, Color{0.94f, 0.79f, 0.50f, 0.90f});
        g.text(F_MONO_M, hfs, L.clkX + 13.f * usc, hlY + 3.5f * usc,
               g.ellipsize(F_MONO_M, hfs, Ws(midLines[midIdx]), std::max(220.f * usc, W * 0.40f), 0.08f),
               Color{0.78f, 0.85f, 0.92f, 0.88f}, Align::Left, 0.08f);
    }

    g.popClip();

    // 16b. Precision Architectural Atlas Plate Frame & Corner Registration Reticles (Windowed / Portrait / 16:10)
    if (L.framed) {
        const float fx = L.clipX, fy = L.clipY, fw = L.clipW, fh = L.clipH;
        const Color rimCol{0.46f, 0.66f, 0.82f, 0.19f};
        g.line(fx, fy, fx + fw, fy, rimCol, 1.f, false);
        g.line(fx, fy + fh, fx + fw, fy + fh, rimCol, 1.f, false);
        if (L.padX > 1.f) {
            g.line(fx, fy, fx, fy + fh, rimCol, 1.f, false);
            g.line(fx + fw, fy, fx + fw, fy + fh, rimCol, 1.f, false);
            // 4 delicate warm champagne-gold Swiss cartographic L-corner brackets
            const float tk = std::round(9.f * usc);
            const Color brk{0.91f, 0.78f, 0.52f, 0.52f};
            // Top-left
            g.line(fx, fy, fx + tk, fy, brk, 1.25f, false);
            g.line(fx, fy, fx, fy + tk, brk, 1.25f, false);
            // Top-right
            g.line(fx + fw - tk, fy, fx + fw, fy, brk, 1.25f, false);
            g.line(fx + fw, fy, fx + fw, fy + tk, brk, 1.25f, false);
            // Bottom-left
            g.line(fx, fy + fh, fx + tk, fy + fh, brk, 1.25f, false);
            g.line(fx, fy + fh - tk, fx, fy + fh, brk, 1.25f, false);
            // Bottom-right
            g.line(fx + fw - tk, fy + fh, fx + fw, fy + fh, brk, 1.25f, false);
            g.line(fx + fw, fy + fh - tk, fx + fw, fy + fh, brk, 1.25f, false);
        }
    }

    // 16c. Externalized Precision Longitude Scale Bar (STRICTLY BELOW THE MAP — ZERO overlap with Antarctica!)
    {
        const float ry = L.rulerY;
        const float rfs = std::max(8.2f, 9.4f * std::min(usc, 1.10f));
        const Color tickLine{0.52f, 0.70f, 0.84f, 0.28f};
        if (!L.framed) {
            g.line(L.clipX, ry, L.clipX + L.clipW, ry, Color{0.46f, 0.66f, 0.82f, 0.14f}, 1.f, false);
        }
        const int lons[5] = {-120, -60, 0, 60, 120};
        for (int tile = L.tileLo; tile <= L.tileHi; ++tile) {
            for (int lon : lons) {
                const float gx = L.x((double)lon, tile);
                if (gx < L.clipX + 24.f || gx > L.clipX + L.clipW - 24.f) continue;
                g.line(gx, ry, gx, ry + 4.5f * usc, tickLine, 1.f, false);
                const std::wstring lb = lon == 0 ? L"0\u00B0" : (lon > 0 ? Ws(fmt("%d\xC2\xB0" "E", lon)) : Ws(fmt("%d\xC2\xB0" "W", -lon)));
                g.text(F_MONO_M, rfs, gx, ry + L.rulerH * 0.78f, lb, Color{0.62f, 0.74f, 0.84f, 0.76f}, Align::Center, 0.06f);
            }
        }
    }

    // 17. WINDOWED / PORTRAIT EDITORIAL HOROLOGICAL HEADER (bold numerals cleanly above the framed atlas!)
    if (!L.clkOverMap) {
        const float em = L.clkEm;
        const float secEm = em * 0.42f;
        const float hmW = g.timeWidth(F_MEDIUM, em, cp.hm);
        const float secGap = 10.f * usc;
        const float secW = (st.seconds && !cp.sec.empty()) ? (g.timeWidth(F_MEDIUM, secEm, cp.sec) + secGap) : 0.f;
        const float amW  = (!cp.ampm.empty() && !st.seconds) ? (g.textWidth(F_MONO_M, 12.5f * usc, cp.ampm, 0.10f) + 10.f * usc) : 0.f;
        const float totW = hmW + std::max(secW, amW);
        const float drawX = L.clkCentered ? (L.clkX - totW * 0.5f) : L.clkX;

        // Delicate eyebrow kicker above the clock (replaced cleanly by the Breathing cue when Breathing Halo is active)
        const float efs = std::max(8.4f, 9.4f * usc);
        const float eyeY = std::max(20.f * usc, L.clkBaseY - clkCapH - 18.f * usc);
        if (!st.worldBreathing) {
            if (!L.clkCentered) {
                g.fillCircle(drawX + 3.f * usc, eyeY - g.capHeight(F_MONO_M, efs) * 0.44f, 2.2f * usc, Color{0.94f, 0.79f, 0.50f, 0.92f});
                g.text(F_MONO_M, efs, drawX + 11.f * usc, eyeY, L"WORLD OBSERVATORY  \xB7  LIVE ATLAS",
                       Color{0.68f, 0.80f, 0.90f, 0.80f}, Align::Left, 0.16f);
            } else {
                g.text(F_MONO_M, efs, L.clkX, eyeY, L"WORLD OBSERVATORY  \xB7  LIVE ATLAS",
                       Color{0.68f, 0.80f, 0.90f, 0.80f}, Align::Center, 0.16f);
            }
        }

        // Optional calm 5s-in / 5s-out Breathing Halo framing the header clock cleanly inside the header band
        if (st.worldBreathing) {
            const float phase = util::phase(now, 1.0, 0.0, 10.0) / 10.0f;
            const float breath = 0.5f - 0.5f * std::cos(phase * 6.2831853f);
            const float pX = (18.f + 9.f * breath) * usc;
            const float pY = (12.f + 6.f * breath) * usc;
            const float bx = drawX - pX, by = L.clkBaseY - clkCapH - pY;
            const float bw = totW + pX * 2.f, bh = clkCapH + 34.f * usc + pY * 2.f;
            const float br = bh * 0.46f;
            g.glowEllipse(bx + bw * 0.5f, by + bh * 0.5f, bw * 0.60f, bh * 0.65f, rgb(0x88C6E8), 0.05f + 0.08f * breath);
            g.strokeRoundRect(bx, by, bw, bh, br, Color{0.74f, 0.87f, 0.95f, 0.20f + 0.24f * breath}, std::max(1.0f, 1.3f * usc));
            g.text(F_MONO_M, std::max(8.2f, 9.0f * usc), bx + bw * 0.5f, by - 6.f * usc,
                   phase < 0.5f ? L"BREATHE IN  \xB7  5S" : L"BREATHE OUT  \xB7  5S",
                   Color{0.78f, 0.90f, 0.98f, 0.54f + 0.34f * breath}, Align::Center, 0.14f);
        }

        // Bold luminous clock numerals
        g.timeText(F_MEDIUM, em, drawX, L.clkBaseY, cp.hm, rgb(0xFFFFFF), rgb(0xE0EAF4), Align::Left);
        if (st.seconds && !cp.sec.empty()) {
            g.timeText(F_MEDIUM, secEm, drawX + hmW + secGap, L.clkBaseY, cp.sec,
                       Color{0.86f, 0.92f, 0.98f, 0.92f}, Color{0.74f, 0.82f, 0.90f, 0.86f}, Align::Left);
        }
        if (!cp.ampm.empty()) {
            const float afs = std::max(10.5f, 12.5f * usc);
            g.text(F_MONO_M, afs, drawX + hmW + secGap, L.clkBaseY - clkCapH + g.capHeight(F_MONO_M, afs) + 2.f * usc,
                   cp.ampm, Color{0.86f, 0.91f, 0.96f, 0.90f}, Align::Left, 0.12f);
        }
        // Date + UTC offset subline
        const float dfs = std::max(9.8f, 11.4f * usc);
        const float dateY = L.clkBaseY + std::round(24.f * usc);
        g.text(F_MONO_M, dfs, L.clkCentered ? L.clkX : (drawX + 1.f * usc), dateY, Ws(dateSubStr),
               Color{0.82f, 0.88f, 0.94f, 0.92f}, L.clkCentered ? Align::Center : Align::Left, 0.11f);

        // Right-aligned live conditions & orbital readout in Windowed mode (balances the clock symmetrically!)
        if (!L.clkCentered && L.W >= 580.f) {
            const float rightX = L.clipX + L.clipW;
            const float maxRightW = std::max(140.f, rightX - (drawX + totW + 34.f * usc));
            g.text(F_MONO_M, efs, rightX, eyeY,
                   wx.valid ? L"LOCAL CONDITIONS" : L"OBSERVATORY STATUS",
                   Color{0.64f, 0.76f, 0.86f, 0.78f}, Align::Right, 0.16f);

            // Hero bold temperature + condition aligned cleanly with the clock body
            const float condY = L.clkBaseY - clkCapH * 0.14f;
            if (wx.valid) {
                const float cfs = std::max(10.2f, 11.8f * usc);
                const float tfs = std::max(22.f, 30.f * usc);
                const std::wstring wCond = g.ellipsize(F_MONO_M, cfs, Ws(wxCondOnly), maxRightW * 0.68f, 0.10f);
                const float cw = g.textWidth(F_MONO_M, cfs, wCond, 0.10f);
                g.text(F_MONO_M, cfs, rightX, condY, wCond, Color{0.78f, 0.86f, 0.93f, 0.92f}, Align::Right, 0.10f);
                g.text(F_MEDIUM, tfs, rightX - cw - 11.f * usc, condY + 1.f * usc, Ws(wxTempOnly),
                       Color{0.98f, 0.99f, 1.00f, 0.98f}, Align::Right, 0.01f);
            } else {
                const float tfs = std::max(16.f, 22.f * usc);
                g.text(F_MEDIUM, tfs, rightX, condY, g.ellipsize(F_MEDIUM, tfs, Ws(wxTempOnly), maxRightW, 0.02f),
                       Color{0.96f, 0.98f, 1.00f, 0.96f}, Align::Right, 0.02f);
            }

            // Secondary orbital pass status aligned precisely with the date line!
            const std::string passHdr = issStale ? passShort : (std::string("NEXT PASS  \xC2\xB7  ") + passShort);
            const std::wstring passLine = g.ellipsize(F_MONO_M, dfs, Ws(passHdr), maxRightW - 12.f * usc, 0.09f);
            const float pw = g.textWidth(F_MONO_M, dfs, passLine, 0.09f);
            g.fillCircle(rightX - pw - 9.f * usc, dateY - g.capHeight(F_MONO_M, dfs) * 0.44f, 2.2f * usc, Color{0.95f, 0.80f, 0.52f, 0.94f});
            g.text(F_MONO_M, dfs, rightX, dateY, passLine, Color{0.95f, 0.87f, 0.68f, 0.95f}, Align::Right, 0.09f);
        }
    }

    // 18. LOWER ARCHITECTURAL INSTRUMENT DECK (Spacious Windowed / Half-Screen / Square — 3 sleek flat hairline cards!)
    const float barVis = clamp01(1.f - dockT * 1.45f);
    const bool dockNearDeck = (L.deckY + L.deckH > H - 86.f * usc);
    const float deckAlpha = clamp01(1.f - dockT * (dockNearDeck ? 0.84f : 0.22f));
    if (L.hasDeck && deckAlpha > 0.02f) {
        const float gap = std::round(14.f * usc);
        const float cardW = (L.clipW - 2.f * gap) / 3.f;
        const float cx0 = L.clipX;
        const float cx1 = cx0 + cardW + gap;
        const float cx2 = cx1 + cardW + gap;

        // Card 1: ORBITAL TRACK
        const bool haveLiveCrew = st.worldCrew && worldData.crewLive && worldData.crewCount > 0;
        std::wstring orbHero = (st.worldSatIss && issCur.valid)
            ? (issStale ? L"ISS  \xB7  APPROX" : Ws(fmt("ISS  \xC2\xB7  %.0f KM", issCur.altKm)))
            : Ws(passShort);
        std::vector<std::pair<std::wstring, std::wstring>> orbRows;
        if (issStale) {
            orbRows.push_back({L"ORBIT AGE", Ws(fmt("%dD OLD (OFFLINE)", issAgeDays))});
        } else {
            orbRows.push_back({L"NEXT PASS", Ws(wc.issPass.overheadNow
                ? fmt("EL %.0f\xC2\xB0 NOW", wc.issPass.curElDeg)
                : stripPrefix(passShort, "ISS IN "))});
        }
        if (haveLiveCrew) {
            orbRows.push_back({L"IN ORBIT", Ws(fmt("%d PEOPLE", worldData.crewCount))});
        } else if (issCur.valid && !issStale) {
            orbRows.push_back({L"SUB-SAT", Ws(fmtCoordLatLon(issCur.latDeg, issCur.lonDeg))});
        }
        if (issCur.valid) {
            orbRows.push_back({issStale ? L"APPROX POS" : L"POSITION", Ws(fmtCoordLatLon(issCur.latDeg, issCur.lonDeg))});
        }
        drawObservatoryCard(g, cx0, L.deckY, cardW, L.deckH, usc, deckAlpha,
                            rgb(0xE8C47C), L"ORBITAL TRACK", orbHero, orbRows);

        // Card 2: SOLAR & LUNAR
        const std::string dawnReg = util::upper(stripPrefix(world::sunriseRegionLabel(subLat, subLon), "Sunrise right now: "));
        const std::wstring solHero = st.worldTerminator ? Ws(dawnReg) : L"DAYLIGHT CYCLE";
        std::vector<std::pair<std::wstring, std::wstring>> solRows;
        if (st.worldTides) {
            std::string tn = util::upper(world::tideStrengthNote(moon));
            // Concise table formatting
            if (tn.find("SPRING") != std::string::npos)      tn = "SPRING (HIGH)";
            else if (tn.find("NEAP") != std::string::npos)   tn = "NEAP (GENTLE)";
            else if (tn.find("WAXING") != std::string::npos) tn = "MODERATE \xC2\xB7 WAXING";
            else                                             tn = "MODERATE \xC2\xB7 WANING";
            solRows.push_back({L"TIDES", Ws(tn)});
        }
        if (st.worldSolstice) {
            const std::string sn = util::upper(world::solsticeNote(now, tzOff, st.geo.lat));
            std::string shortSn = sn;
            const size_t dotPos = sn.find("\xC2\xB7");
            if (dotPos != std::string::npos) {
                shortSn = sn.substr(0, dotPos);
                while (!shortSn.empty() && shortSn.back() == ' ') shortSn.pop_back();
            } else if (sn.find("LONGER") != std::string::npos) shortSn = "DAYS GROWING LONGER";
            else if (sn.find("SHORTER") != std::string::npos) shortSn = "DAYS GROWING SHORTER";
            solRows.push_back({L"SEASON", Ws(shortSn)});
        }
        solRows.push_back({L"SUBSOLAR", Ws(fmtCoordLatLon(subLat, subLon))});
        drawObservatoryCard(g, cx1, L.deckY, cardW, L.deckH, usc, deckAlpha,
                            rgb(0xE89B62), L"DAWN & LUNAR", solHero, solRows);

        // Card 3: LIVE EARTH
        std::wstring earthHero;
        Color earthAccent = rgb(0x46C99E);
        if (st.stormWatch && stormData.valid && !stormData.list.empty()) {
            const auto& s0 = stormData.list[0];
            earthHero = Ws(util::upper(s0.kind.empty() ? "STORM" : s0.kind) + " " + util::upper(s0.name));
            earthAccent = rgb(0x52B8D8);
        } else if (st.quakeWatch && !qList.empty()) {
            double maxM = 0.0;
            for (const auto& q : qList) if (q.mag > maxM) maxM = q.mag;
            earthHero = Ws(fmt("M%.1f SEISMIC", maxM));
            earthAccent = rgb(0xE2AA5A);
        } else {
            earthHero = Ws(fmt("AURORA KP %.1f", kp));
        }
        std::vector<std::pair<std::wstring, std::wstring>> earthRows;
        if (st.worldAurora) {
            const char* kpWord = (kp >= 5.0f) ? "STORM" : (kp >= 4.0f ? "ACTIVE" : "QUIET");
            earthRows.push_back({L"AURORA", Ws(fmt("KP %.1f \xC2\xB7 %s", kp, kpWord))});
        }
        if (st.quakeWatch) {
            if (!qList.empty()) {
                double maxM = 0.0;
                for (const auto& q : qList) if (q.mag > maxM) maxM = q.mag;
                earthRows.push_back({L"SEISMIC", Ws(fmt("%d EVENTS \xC2\xB7 M%.1f", (int)qList.size(), maxM))});
            } else {
                earthRows.push_back({L"SEISMIC", L"CALM FIELD"});
            }
        } else {
            earthRows.push_back({L"SEISMIC", L"OFF"});
        }
        if (st.stormWatch) {
            if (stormData.valid && !stormData.list.empty()) {
                const auto& s0 = stormData.list[0];
                earthRows.push_back({L"CYCLONES", s0.windKmh > 10.0
                    ? Ws(fmt("%d ACTIVE \xC2\xB7 %.0f KM/H", (int)stormData.list.size(), s0.windKmh))
                    : Ws(fmt("%d ACTIVE", (int)stormData.list.size()))});
            } else {
                earthRows.push_back({L"CYCLONES", L"NONE ACTIVE"});
            }
        } else {
            earthRows.push_back({L"CYCLONES", L"OFF"});
        }
        drawObservatoryCard(g, cx2, L.deckY, cardW, L.deckH, usc, deckAlpha,
                            earthAccent, L"LIVE EARTH", earthHero, earthRows);

        // Ultra-quiet architectural puller harbor rules flanking the open bottom-center dock puller pill
        if (barVis > 0.02f) {
            const float harborHalf = std::max(54.f, 64.f * usc);
            const float hy = H - std::round(22.f * usc);
            const Color hCol{0.50f, 0.68f, 0.82f, 0.12f * barVis};
            g.line(L.clipX, hy, W * 0.5f - harborHalf, hy, hCol, 1.f, false);
            g.line(W * 0.5f + harborHalf, hy, L.clipX + L.clipW, hy, hCol, 1.f, false);
        }
    }

    // 19. PORTRAIT CALM STACKED TELEMETRY PANEL (clean hairline rows, well clear of bottom puller!)
    if (L.hasList && deckAlpha > 0.02f) {
        const float lx = L.clipX, ly = L.deckY, lw = L.clipW, lh = L.deckH;
        const float r = std::round(4.f * usc);
        g.fillRoundRect(lx, ly, lw, lh, r, Color{0.036f, 0.062f, 0.096f, 0.66f * deckAlpha});
        g.strokeRoundRect(lx, ly, lw, lh, r, Color{0.44f, 0.64f, 0.80f, 0.16f * deckAlpha}, 1.f);
        g.line(lx + r, ly + 0.75f, lx + lw - r, ly + 0.75f, Color{0.91f, 0.78f, 0.52f, 0.52f * deckAlpha}, 1.5f, false);

        struct PRow { std::wstring k; std::wstring v; Color dot; };
        const std::string dawnReg = util::upper(stripPrefix(world::sunriseRegionLabel(subLat, subLon), "Sunrise right now: "));
        std::string tideBrief = util::upper(world::tideStrengthNote(moon));
        if (tideBrief.find("SPRING") != std::string::npos)      tideBrief = "SPRING TIDES";
        else if (tideBrief.find("NEAP") != std::string::npos)   tideBrief = "NEAP TIDES";
        else                                                    tideBrief = "MODERATE TIDES";
        const bool haveLiveCrewP = st.worldCrew && worldData.crewLive && worldData.crewCount > 0;
        std::vector<PRow> rows;
        rows.push_back({issStale ? L"ORBIT STATUS" : L"ORBITAL PASS", Ws(passLong + (haveLiveCrewP ? fmt("  \xC2\xB7  %d CREW", worldData.crewCount) : "")), rgb(0xE8C47C)});
        rows.push_back({L"DAWN & TIDES", Ws(dawnReg + (st.worldTides ? ("  \xC2\xB7  " + tideBrief) : "")), rgb(0xE89B62)});
        rows.push_back({L"LOCAL & KP",   Ws(wxCompact + fmt("  \xC2\xB7  KP %.1f", kp)), rgb(0x46C99E)});
        rows.push_back({L"ON THIS DAY",  Ws(util::upper(otd.title)), rgb(0x7FA8CC)});

        const float pad = std::round(16.f * usc);
        const float rowH = lh / (float)rows.size();
        const float kfs = std::max(8.2f, 9.0f * usc);
        const float vfs = std::max(10.5f, 12.2f * usc);
        for (size_t i = 0; i < rows.size(); ++i) {
            const float ry = ly + (float)i * rowH;
            if (i > 0) g.line(lx + pad, ry, lx + lw - pad, ry, Color{0.62f, 0.78f, 0.90f, 0.09f * deckAlpha}, 1.f, false);
            const float ky = ry + rowH * 0.36f;
            const float vy = ry + rowH * 0.74f;
            g.fillCircle(lx + pad + 2.5f * usc, ky - g.capHeight(F_MONO_M, kfs) * 0.44f, 1.9f * usc, mulA(rows[i].dot, 0.92f * deckAlpha));
            g.text(F_MONO_M, kfs, lx + pad + 10.f * usc, ky, rows[i].k, Color{0.64f, 0.76f, 0.86f, 0.84f * deckAlpha}, Align::Left, 0.14f);
            g.text(F_MONO_M, vfs, lx + pad, vy, g.ellipsize(F_MONO_M, vfs, rows[i].v, lw - 2.f * pad, 0.04f),
                   Color{0.95f, 0.97f, 1.00f, 0.98f * deckAlpha}, Align::Left, 0.04f);
        }
    }

    // 20. FLANKED BOTTOM TELEMETRY BAR (Wide / Fullscreen & Compact 4:3 — center harbor 100% open for dock puller!)
    if (L.hasBottomBar && barVis > 0.02f) {
        const float by = L.footY;
        g.fillRect(0.f, by, W, L.footH, withA(rgb(0x050910), 0.92f * barVis));
        g.line(0.f, by, W, by, Color{0.54f, 0.72f, 0.86f, 0.14f * barVis}, 1.f, false);
        const float bfs = std::max(9.4f, 10.8f * usc);
        const float bMid = by + L.footH * 0.5f + g.capHeight(F_MONO_M, bfs) * 0.5f;
        const Color bDim   {0.64f, 0.75f, 0.84f, 0.88f * barVis};
        const Color bBright{0.95f, 0.97f, 1.00f, 0.98f * barVis};

        const float harborHalf = std::max(54.f, 66.f * usc);
        const Color notchCol{0.62f, 0.76f, 0.88f, 0.18f * barVis};
        g.line(W * 0.5f - harborHalf, by + 9.f * usc, W * 0.5f - harborHalf, by + L.footH - 9.f * usc, notchCol, 1.f, false);
        g.line(W * 0.5f + harborHalf, by + 9.f * usc, W * 0.5f + harborHalf, by + L.footH - 9.f * usc, notchCol, 1.f, false);

        const float sidePad = std::max(16.f, 22.f * usc);
        const float sideMaxW = std::max(96.f, W * 0.5f - harborHalf - sidePad - 14.f * usc);
        const bool narrow = (w < 1050);

        // Left of center harbor: gold pip + crisp key + bold value
        const std::wstring lKey = issStale ? (narrow ? L"ORBIT: " : L"ORBIT STATUS: ") : (narrow ? L"PASS: " : L"NEXT ORBITAL PASS: ");
        const float lkW = g.textWidth(F_MONO_M, bfs, lKey, 0.08f);
        g.fillCircle(sidePad + 2.5f * usc, bMid - g.capHeight(F_MONO_M, bfs) * 0.44f, 2.2f * usc, Color{0.95f, 0.80f, 0.52f, 0.94f * barVis});
        g.text(F_MONO_M, bfs, sidePad + 10.f * usc, bMid, lKey, bDim, Align::Left, 0.08f);
        g.text(F_MONO_M, bfs, sidePad + 10.f * usc + lkW, bMid,
               g.ellipsize(F_MONO_M, bfs, Ws(narrow ? passShort : passLong), std::max(40.f, sideMaxW - lkW - 10.f * usc), 0.08f),
               bBright, Align::Left, 0.08f);

        // Right of center harbor: crisp key + bold weather & UTC
        const std::wstring rKey = wx.valid ? (narrow ? L"WX: " : L"LOCAL WEATHER: ") : L"LOCATION: ";
        const std::wstring rVal = Ws(wxCompact + "  \xC2\xB7  " + tzTag);
        const float rkW = g.textWidth(F_MONO_M, bfs, rKey, 0.08f);
        const std::wstring rValEll = g.ellipsize(F_MONO_M, bfs, rVal, std::max(40.f, sideMaxW - rkW), 0.08f);
        const float rvW = g.textWidth(F_MONO_M, bfs, rValEll, 0.08f);
        g.text(F_MONO_M, bfs, W - sidePad, bMid, rValEll, bBright, Align::Right, 0.08f);
        g.text(F_MONO_M, bfs, W - sidePad - rvW, bMid, rKey, bDim, Align::Right, 0.08f);
    }
}

} // namespace app
