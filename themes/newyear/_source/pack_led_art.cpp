// Meridian LED Art-to-Code Generator (themes/newyear/_source/pack_led_art.cpp)
// Converts 11 panoramic landmark images (PNG/JPG) into a compact, zero-dependency,
// high-resolution 192x60 255-color RLE C++17 header (src/scene_dotmatrix_art_data.h)
// plus an optional simulated hardware LED matrix contact sheet PNG.
//
// Build (MinGW-w64):
//   g++ -std=c++17 -O2 -Wall -Wextra pack_led_art.cpp -o pack_led_art.exe -lwindowscodecs -lole32
// Usage:
//   pack_led_art.exe <image_list.txt> <out_header.h> [preview_dir]
//   image_list.txt: 11 lines (East->West order 00..10), each:
//     path [| y0 y1 [maxStretch]]
//   Example:
//     05_lka.jpg | 0.22 0.78 1.04
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wincodec.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

static constexpr int OUT_W = 192;
static constexpr int OUT_H = 60;
static constexpr int PAL_MAX = 255;    // 0 = pure unlit black PCB; 1..254 = quantized RGB; 255 = RLE escape
static constexpr uint8_t RLE_ESC = 255;

struct Rgb { uint8_t r, g, b; };
struct Img { int w = 0, h = 0; std::vector<uint8_t> rgba; };

static std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

static bool loadImageWic(IWICImagingFactory* fac, const std::string& path, Img& out) {
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* frm = nullptr;
    IWICFormatConverter* conv = nullptr;
    std::wstring wp = widen(path);
    if (FAILED(fac->CreateDecoderFromFilename(wp.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec))) return false;
    if (FAILED(dec->GetFrame(0, &frm))) { dec->Release(); return false; }
    UINT w = 0, h = 0;
    frm->GetSize(&w, &h);
    if (FAILED(fac->CreateFormatConverter(&conv))) { frm->Release(); dec->Release(); return false; }
    if (FAILED(conv->Initialize(frm, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.f, WICBitmapPaletteTypeCustom))) {
        conv->Release(); frm->Release(); dec->Release(); return false;
    }
    out.w = (int)w; out.h = (int)h;
    out.rgba.assign((size_t)w * h * 4u, 0);
    HRESULT hr = conv->CopyPixels(nullptr, w * 4u, (UINT)out.rgba.size(), out.rgba.data());
    conv->Release(); frm->Release(); dec->Release();
    return SUCCEEDED(hr);
}

static bool savePngWic(IWICImagingFactory* fac, const std::string& path, int w, int h, const std::vector<uint8_t>& bgra) {
    IWICStream* st = nullptr;
    IWICBitmapEncoder* enc = nullptr;
    IWICBitmapFrameEncode* frm = nullptr;
    IPropertyBag2* bag = nullptr;
    std::wstring wp = widen(path);
    if (FAILED(fac->CreateStream(&st))) return false;
    if (FAILED(st->InitializeFromFilename(wp.c_str(), GENERIC_WRITE))) { st->Release(); return false; }
    if (FAILED(fac->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc))) { st->Release(); return false; }
    if (FAILED(enc->Initialize(st, WICBitmapEncoderNoCache))) { enc->Release(); st->Release(); return false; }
    if (FAILED(enc->CreateNewFrame(&frm, &bag))) { enc->Release(); st->Release(); return false; }
    if (FAILED(frm->Initialize(bag))) { if (bag) bag->Release(); frm->Release(); enc->Release(); st->Release(); return false; }
    frm->SetSize((UINT)w, (UINT)h);
    WICPixelFormatGUID pf = GUID_WICPixelFormat32bppBGRA;
    frm->SetPixelFormat(&pf);
    frm->WritePixels((UINT)h, (UINT)(w * 4), (UINT)bgra.size(), const_cast<BYTE*>(bgra.data()));
    frm->Commit();
    enc->Commit();
    if (bag) bag->Release();
    frm->Release(); enc->Release(); st->Release();
    return true;
}

static inline float luma(uint8_t r, uint8_t g, uint8_t b) {
    return 0.299f * r + 0.587f * g + 0.114f * b;
}

static inline uint8_t clampU8(float v) {
    int i = (int)std::lround(v);
    return (uint8_t)(i < 0 ? 0 : (i > 255 ? 255 : i));
}

static inline uint32_t hashU(unsigned x, unsigned y, unsigned s) {
    uint32_t v = x * 374761393u ^ y * 668265263u ^ s * 1442695041u;
    v = (v ^ (v >> 13)) * 1274126177u;
    return v ^ (v >> 16);
}

// Determine the active vertical window [cy0, cy0+ch) inside src that preserves 100% of
// monument spires plus ~24% rich waterfront reflection, without squashing geometry.
static void computeVerticalBand(const Img& src, double forceY0, double forceY1, int& cy0, int& ch) {
    if (forceY0 >= 0.0 && forceY1 > forceY0 && forceY1 <= 1.0) {
        int y0 = std::max(0, std::min(src.h - 2, (int)std::lround(forceY0 * src.h)));
        int y1 = std::max(y0 + 1, std::min(src.h, (int)std::lround(forceY1 * src.h)));
        cy0 = y0; ch = y1 - y0;
        return;
    }
    auto rowActive = [&](int y) {
        int cnt = 0;
        const uint8_t* p = &src.rgba[(size_t)y * src.w * 4u];
        for (int x = 0; x < src.w; ++x) {
            if (p[x*4] > 20 || p[x*4+1] > 20 || p[x*4+2] > 20) ++cnt;
        }
        return cnt;
    };
    int minY = 0, maxY = src.h - 1;
    while (minY < src.h / 2 && rowActive(minY) < 4) ++minY;
    while (maxY > src.h / 2 && rowActive(maxY) < 4) --maxY;
    minY = std::max(0, minY - 6);
    maxY = std::min(src.h - 1, maxY + 4);

    // Find waterfront horizon in lower 45% of active band
    int bestWater = minY + (int)std::lround((maxY - minY) * 0.72);
    float bestScore = -1.f;
    for (int y = minY + (maxY - minY) * 55 / 100; y <= minY + (maxY - minY) * 84 / 100; ++y) {
        float rowSum = 0.f; int warm = 0;
        const uint8_t* p = &src.rgba[(size_t)y * src.w * 4u];
        for (int x = 0; x < src.w; x += 2) {
            float L = luma(p[x*4], p[x*4+1], p[x*4+2]);
            rowSum += L;
            if (L > 85.f && p[x*4] >= p[x*4+2]) ++warm;
        }
        float sc = rowSum / (src.w * 0.5f) + warm * 0.45f;
        if (sc > bestScore) { bestScore = sc; bestWater = y; }
    }
    // Target ~75% sky+monuments above waterline, ~25% crisp fading water reflection below
    int above = std::max(1, bestWater - minY);
    int wantBottom = bestWater + (int)std::lround(above * 0.34);
    int y1 = std::min(maxY + 1, std::max(bestWater + 40, wantBottom));
    cy0 = minY;
    ch = std::max(1, y1 - cy0);
}

static int detectWaterlineGrid(const std::vector<Rgb>& grid, int w, int h) {
    int bestY = (int)std::lround(h * 0.74);
    float bestScore = -1.f;
    // Search strictly in the lower shoreline band (67%..85% height) so high bridges aren't mistaken for waterlines
    for (int y = h * 67 / 100; y <= h * 85 / 100; ++y) {
        float rowSum = 0.f;
        int warmCnt = 0;
        for (int x = 0; x < w; ++x) {
            const Rgb& c = grid[(size_t)y * w + x];
            float L = luma(c.r, c.g, c.b);
            rowSum += L;
            if (L > 80.f && c.r >= c.b) ++warmCnt;
        }
        float score = rowSum / w + warmCnt * 0.65f;
        if (score > bestScore) { bestScore = score; bestY = y; }
    }
    return std::max(h * 67 / 100, std::min(h - 5, bestY + 1));
}

// Peak-preserving luminous LED cell sampler onto target (dstW x dstH)
static std::vector<Rgb> sampleLedBox(const Img& src, int cx0, int cy0, int cw, int ch, int dstW, int dstH) {
    std::vector<Rgb> out((size_t)dstW * dstH);
    struct Sample { float score; uint8_t r, g, b; };
    std::vector<Sample> buf;
    buf.reserve(128);

    for (int gy = 0; gy < dstH; ++gy) {
        int y0 = cy0 + (int)std::floor((double)gy * ch / dstH);
        int y1 = cy0 + (int)std::ceil((double)(gy + 1) * ch / dstH);
        y0 = std::max(0, std::min(src.h - 1, y0));
        y1 = std::max(y0 + 1, std::min(src.h, y1));
        for (int gx = 0; gx < dstW; ++gx) {
            int x0 = cx0 + (int)std::floor((double)gx * cw / dstW);
            int x1 = cx0 + (int)std::ceil((double)(gx + 1) * cw / dstW);
            x0 = std::max(0, std::min(src.w - 1, x0));
            x1 = std::max(x0 + 1, std::min(src.w, x1));

            buf.clear();
            for (int y = y0; y < y1; ++y) {
                const uint8_t* row = &src.rgba[(size_t)y * src.w * 4u];
                for (int x = x0; x < x1; ++x) {
                    uint8_t r = row[x*4], g = row[x*4+1], b = row[x*4+2];
                    float mx = (float)std::max({r, g, b});
                    float mn = (float)std::min({r, g, b});
                    float score = luma(r, g, b) + 0.35f * (mx - mn);
                    buf.push_back({score, r, g, b});
                }
            }
            std::sort(buf.begin(), buf.end(), [](const Sample& a, const Sample& b) { return a.score > b.score; });
            // Average top 36% brightest/most-vivid pixels in each cell to reject dark source grid gaps
            size_t take = std::max<size_t>(1, (buf.size() * 36 + 99) / 100);
            float sr = 0, sg = 0, sb = 0;
            for (size_t i = 0; i < take; ++i) { sr += buf[i].r; sg += buf[i].g; sb += buf[i].b; }
            sr /= take; sg /= take; sb /= take;

            float lum = 0.299f * sr + 0.587f * sg + 0.114f * sb;
            float peak = std::max({sr, sg, sb});
            if (peak < 15.f && lum < 11.f) {
                out[(size_t)gy * dstW + gx] = {0, 0, 0};
            } else {
                sr = lum + (sr - lum) * 1.12f;
                sg = lum + (sg - lum) * 1.12f;
                sb = lum + (sb - lum) * 1.12f;
                out[(size_t)gy * dstW + gx] = {clampU8(sr), clampU8(sg), clampU8(sb)};
            }
        }
    }
    return out;
}

// Compose aspect-safe hero panorama into full OUT_W x OUT_H (192x60) LED canvas,
// seamlessly extending left/right edges with continuing horizon/foliage/water and starry sky
// when source aspect < 3.2:1 so spires are never clipped and circles are never squashed.
static std::vector<Rgb> composePanoramicLed(const Img& src, int cy0, int ch, double maxStretch, unsigned seed, int& outInnerW, int& outWaterY) {
    const double srcAspect = (double)src.w / (double)ch;
    const double dstAspect = (double)OUT_W / (double)OUT_H;
    const double allowedAspect = std::min(dstAspect, srcAspect * maxStretch);
    int innerW = std::max(112, std::min(OUT_W, (int)std::lround(OUT_H * allowedAspect)));
    // Snap near-full widths to exact OUT_W
    if (innerW >= OUT_W - 6) innerW = OUT_W;
    outInnerW = innerW;

    auto core = sampleLedBox(src, 0, cy0, src.w, ch, innerW, OUT_H);
    outWaterY = detectWaterlineGrid(core, innerW, OUT_H);

    // Gentle bottom 3-row water fade so reflection ends softly in pitch-black water
    for (int y = OUT_H - 3; y < OUT_H; ++y) {
        float fade = (y == OUT_H - 3) ? 0.84f : ((y == OUT_H - 2) ? 0.62f : 0.38f);
        for (int x = 0; x < innerW; ++x) {
            auto& c = core[(size_t)y * innerW + x];
            c = {clampU8(c.r * fade), clampU8(c.g * fade), clampU8(c.b * fade)};
        }
    }

    if (innerW == OUT_W) return core;

    std::vector<Rgb> full((size_t)OUT_W * OUT_H, {0, 0, 0});
    const int padL = (OUT_W - innerW) / 2;
    const int padR = OUT_W - innerW - padL;

    // Copy core hero panorama into center with a gentle 3-column feather on upper/mid edges
    // so overhanging branches/bridges never show a harsh vertical cut line against starry margins.
    for (int y = 0; y < OUT_H; ++y) {
        const bool isShoreOrWater = (y >= outWaterY - 2);
        for (int x = 0; x < innerW; ++x) {
            Rgb c = core[(size_t)y * innerW + x];
            if (!isShoreOrWater) {
                int distEdge = std::min(x, innerW - 1 - x);
                if (distEdge < 3) {
                    float f = (distEdge == 0) ? 0.55f : ((distEdge == 1) ? 0.78f : 0.92f);
                    c = {clampU8(c.r * f), clampU8(c.g * f), clampU8(c.b * f)};
                }
            }
            full[(size_t)y * OUT_W + (padL + x)] = c;
        }
    }

    // Seamlessly continue left & right margins with dark starry sky, subtle indigo clouds,
    // continuous waterfront glow & gentle navy water ripples — NEVER mirroring hero objects!
    auto fillMargin = [&](int side) {
        const int span = (side == 0) ? padL : padR;
        if (span <= 0) return;
        const int edgeX = (side == 0) ? 0 : (innerW - 1);
        const int inner1 = (side == 0) ? std::min(innerW - 1, 1) : std::max(0, innerW - 2);
        // Compute average waterfront horizon color at this edge for continuous promenade line
        float hR = 140.f, hG = 92.f, hB = 34.f;
        {
            float sr = 0, sg = 0, sb = 0; int cnt = 0;
            for (int y = std::max(0, outWaterY - 2); y <= std::min(OUT_H - 1, outWaterY); ++y) {
                for (int k = 0; k < 4 && k < innerW; ++k) {
                    int sx = (side == 0) ? k : (innerW - 1 - k);
                    Rgb c = core[(size_t)y * innerW + sx];
                    if (luma(c.r, c.g, c.b) > 40.f) { sr += c.r; sg += c.g; sb += c.b; ++cnt; }
                }
            }
            if (cnt > 0) { hR = sr / cnt; hG = sg / cnt; hB = sb / cnt; }
        }
        for (int y = 0; y < OUT_H; ++y) {
            const bool isWater = (y >= outWaterY);
            const bool isHorizon = (y == outWaterY - 1);
            const bool isShore = (y >= outWaterY - 3 && y < outWaterY - 1);
            const bool isSky   = (y < outWaterY - 10);
            // Sample only the outermost 2 columns (soft average) so landmarks/pandas/flags never duplicate
            Rgb e0 = core[(size_t)y * innerW + edgeX];
            Rgb e1 = core[(size_t)y * innerW + inner1];
            Rgb edgeAvg{
                clampU8(0.65f * e0.r + 0.35f * e1.r),
                clampU8(0.65f * e0.g + 0.35f * e1.g),
                clampU8(0.65f * e0.b + 0.35f * e1.b)
            };
            for (int d = 1; d <= span; ++d) {
                const int gx = (side == 0) ? (padL - d) : (padL + innerW - 1 + d);
                const float t = (float)d / (float)std::max(1, span); // 0 near edge -> 1 at outer border
                Rgb px{0, 0, 0};

                if (isHorizon) {
                    // Continuous subtle glowing waterfront line with soft warm promenade dots
                    float fall = std::pow(1.f - 0.72f * t, 1.15f);
                    bool lamp = ((d % 5) == 3) && (d < span - 1);
                    float boost = lamp ? 1.18f : 0.72f;
                    px = {clampU8(hR * fall * boost), clampU8(hG * fall * boost), clampU8(hB * fall * boost)};
                } else if (isWater) {
                    // Deep dark-navy water + gentle rippled horizontal shimmer from shoreline lamps
                    int wy = y - outWaterY;
                    float depthFade = std::max(0.f, 1.f - (float)wy / (float)std::max(1, OUT_H - outWaterY));
                    float edgeFade = std::max(0.f, 1.f - 0.85f * t);
                    float wave = 0.65f + 0.35f * std::sin((float)wy * 1.15f + (float)d * 0.55f);
                    // Blend edge water reflection gently for first 5 columns, then pure deep navy water + subtle lamp streak
                    float keepEdge = std::max(0.f, 1.f - (float)d / 6.f) * 0.65f;
                    bool underLamp = ((d % 5) == 3) && (wy < 6) && ((wy % 2) == 0);
                    float rr = edgeAvg.r * keepEdge + (underLamp ? hR * 0.36f * depthFade * edgeFade : 4.f * depthFade);
                    float gg = edgeAvg.g * keepEdge + (underLamp ? hG * 0.34f * depthFade * edgeFade : 10.f * depthFade);
                    float bb = edgeAvg.b * keepEdge + (underLamp ? hB * 0.28f * depthFade * edgeFade : 28.f * depthFade * (0.65f + 0.35f * edgeFade));
                    px = {clampU8(rr * wave), clampU8(gg * wave), clampU8(bb * wave)};
                } else if (isShore) {
                    // Only carry dark foliage/embankment color for 3 columns, smoothly fading to midnight
                    float fall = std::max(0.f, 1.f - (float)d / 5.f);
                    float rr = edgeAvg.r * fall * 0.65f;
                    float gg = edgeAvg.g * fall * 0.65f;
                    float bb = edgeAvg.b * fall * 0.65f;
                    px = {clampU8(rr), clampU8(gg), clampU8(bb)};
                } else if (isSky) {
                    // Preserve ONLY faint indigo night cloud edge fading cleanly into pitch-black sky
                    float L = luma(edgeAvg.r, edgeAvg.g, edgeAvg.b);
                    bool blueCloud = (edgeAvg.b > edgeAvg.r + 6 && edgeAvg.b >= edgeAvg.g && L < 105.f);
                    if (blueCloud) {
                        float fall = std::max(0.f, (1.f - t) * (1.f - (float)d / 12.f));
                        px = {clampU8(edgeAvg.r * fall * 0.85f), clampU8(edgeAvg.g * fall * 0.85f), clampU8(edgeAvg.b * fall * 0.85f)};
                    }
                } else {
                    // Mid-height band: softly dissipate outer 2 columns only if dark/foliage, never clone bright subjects
                    float fall = std::max(0.f, 1.f - (float)d / 4.f);
                    float L = luma(edgeAvg.r, edgeAvg.g, edgeAvg.b);
                    float damp = (L > 120.f) ? 0.25f : 0.60f;
                    px = {clampU8(edgeAvg.r * fall * damp), clampU8(edgeAvg.g * fall * damp), clampU8(edgeAvg.b * fall * damp)};
                }

                // Scatter crisp twinkling pixel stars in dark upper night sky margins
                if (y >= 2 && y < outWaterY - 8 && luma(px.r, px.g, px.b) < 26.f) {
                    uint32_t h = hashU((unsigned)gx, (unsigned)y, seed * 31u + 7u);
                    if ((h & 127u) == 0u) {
                        bool warm = (h & 256u) != 0;
                        float br = 0.55f + 0.45f * ((float)((h >> 9) & 15u) / 15.f);
                        px = warm ? Rgb{clampU8(245*br), clampU8(225*br), clampU8(185*br)}
                                  : Rgb{clampU8(190*br), clampU8(220*br), clampU8(255*br)};
                    }
                }
                if (std::max({px.r, px.g, px.b}) < 14) px = {0, 0, 0};
                full[(size_t)y * OUT_W + gx] = px;
            }
        }
    };
    fillMargin(0);
    fillMargin(1);
    return full;
}

// High-precision 254-color Median-Cut + Perceptual Weighted K-Means quantizer (0 = {0,0,0})
static void quantizeCountry(const std::vector<Rgb>& img, std::array<Rgb, PAL_MAX>& pal, std::vector<uint8_t>& idxOut) {
    pal.fill({0, 0, 0});
    struct Col { float r, g, b; float w; };
    std::vector<Col> pts;
    pts.reserve(img.size());
    for (const auto& c : img) {
        if (c.r == 0 && c.g == 0 && c.b == 0) continue;
        float mx = (float)std::max({c.r, c.g, c.b});
        float mn = (float)std::min({c.r, c.g, c.b});
        float wt = 1.0f + (mx - mn) / 120.f + mx / 200.f;
        pts.push_back({(float)c.r, (float)c.g, (float)c.b, wt});
    }

    struct Box { int lo, hi; float rMin, rMax, gMin, gMax, bMin, bMax; float span() const { return std::max({rMax-rMin, gMax-gMin, bMax-bMin}); } };
    auto makeBox = [&](int lo, int hi) {
        Box bx{lo, hi, 255, 0, 255, 0, 255, 0};
        for (int i = lo; i < hi; ++i) {
            bx.rMin = std::min(bx.rMin, pts[i].r); bx.rMax = std::max(bx.rMax, pts[i].r);
            bx.gMin = std::min(bx.gMin, pts[i].g); bx.gMax = std::max(bx.gMax, pts[i].g);
            bx.bMin = std::min(bx.bMin, pts[i].b); bx.bMax = std::max(bx.bMax, pts[i].b);
        }
        return bx;
    };

    std::vector<Box> boxes;
    if (!pts.empty()) boxes.push_back(makeBox(0, (int)pts.size()));
    while ((int)boxes.size() < PAL_MAX - 1 && !boxes.empty()) {
        int best = -1; float bestScore = 0.f;
        for (int i = 0; i < (int)boxes.size(); ++i) {
            if (boxes[i].hi - boxes[i].lo < 2) continue;
            float sc = boxes[i].span() * std::sqrt((float)(boxes[i].hi - boxes[i].lo));
            if (sc > bestScore) { bestScore = sc; best = i; }
        }
        if (best < 0 || bestScore < 0.8f) break;
        Box b = boxes[best];
        float dr = b.rMax - b.rMin, dg = b.gMax - b.gMin, db = b.bMax - b.bMin;
        int axis = (dg >= dr && dg >= db) ? 1 : ((dr >= db) ? 0 : 2);
        std::sort(pts.begin() + b.lo, pts.begin() + b.hi, [axis](const Col& x, const Col& y) {
            return axis == 0 ? x.r < y.r : (axis == 1 ? x.g < y.g : x.b < y.b);
        });
        int mid = (b.lo + b.hi) / 2;
        boxes[best] = makeBox(b.lo, mid);
        boxes.push_back(makeBox(mid, b.hi));
    }

    int K = (int)boxes.size();
    std::vector<std::array<float, 3>> cent(K);
    for (int k = 0; k < K; ++k) {
        double sr = 0, sg = 0, sb = 0, sw = 0;
        for (int i = boxes[k].lo; i < boxes[k].hi; ++i) {
            sr += pts[i].r * pts[i].w; sg += pts[i].g * pts[i].w; sb += pts[i].b * pts[i].w; sw += pts[i].w;
        }
        if (sw > 0) cent[k] = {(float)(sr/sw), (float)(sg/sw), (float)(sb/sw)};
    }

    for (int it = 0; it < 10 && K > 0; ++it) {
        std::vector<double> sr(K,0), sg(K,0), sb(K,0), sw(K,0);
        for (size_t i = 0; i < pts.size(); ++i) {
            int best = 0; float bestD = 1e30f;
            for (int k = 0; k < K; ++k) {
                float dr = pts[i].r - cent[k][0], dg = pts[i].g - cent[k][1], db = pts[i].b - cent[k][2];
                float d = 2.0f*dr*dr + 4.0f*dg*dg + 3.0f*db*db;
                if (d < bestD) { bestD = d; best = k; }
            }
            sr[best] += pts[i].r * pts[i].w; sg[best] += pts[i].g * pts[i].w; sb[best] += pts[i].b * pts[i].w; sw[best] += pts[i].w;
        }
        for (int k = 0; k < K; ++k) {
            if (sw[k] > 0) cent[k] = {(float)(sr[k]/sw[k]), (float)(sg[k]/sw[k]), (float)(sb[k]/sw[k])};
        }
    }

    for (int k = 0; k < K; ++k) {
        pal[k + 1] = {clampU8(cent[k][0]), clampU8(cent[k][1]), clampU8(cent[k][2])};
    }

    idxOut.resize(img.size());
    for (size_t i = 0; i < img.size(); ++i) {
        const auto& c = img[i];
        if (c.r == 0 && c.g == 0 && c.b == 0) { idxOut[i] = 0; continue; }
        int best = 1; float bestD = 1e30f;
        for (int k = 1; k <= K; ++k) {
            float dr = (float)c.r - pal[k].r, dg = (float)c.g - pal[k].g, db = (float)c.b - pal[k].b;
            float d = 2.0f*dr*dr + 4.0f*dg*dg + 3.0f*db*db;
            if (d < bestD) { bestD = d; best = k; }
        }
        idxOut[i] = (uint8_t)best;
    }
}

static std::vector<uint8_t> rleEncode(const std::vector<uint8_t>& idx) {
    std::vector<uint8_t> out;
    out.reserve(idx.size() * 2 / 3);
    size_t i = 0, n = idx.size();
    while (i < n) {
        size_t j = i + 1;
        while (j < n && idx[j] == idx[i] && (j - i) < 255) ++j;
        size_t run = j - i;
        if (run >= 4) {
            out.push_back(RLE_ESC);
            out.push_back((uint8_t)run);
            out.push_back(idx[i]);
        } else {
            for (size_t k = 0; k < run; ++k) out.push_back(idx[i]);
        }
        i = j;
    }
    return out;
}

static void renderLedPreview(const std::array<Rgb, PAL_MAX>& pal, const std::vector<uint8_t>& idx, int cp, std::vector<uint8_t>& bgra) {
    int bw = OUT_W * cp, bh = OUT_H * cp;
    bgra.assign((size_t)bw * bh * 4u, 0);
    std::vector<float> gr(OUT_W*OUT_H), gg(OUT_W*OUT_H), gb(OUT_W*OUT_H);
    for (int i = 0; i < OUT_W*OUT_H; ++i) {
        Rgb c = pal[idx[i]];
        gr[i] = c.r / 255.f; gg[i] = c.g / 255.f; gb[i] = c.b / 255.f;
    }
    std::vector<float> br(OUT_W*OUT_H, 0.f), bg(OUT_W*OUT_H, 0.f), bb(OUT_W*OUT_H, 0.f);
    for (int y = 0; y < OUT_H; ++y) {
        for (int x = 0; x < OUT_W; ++x) {
            float sr=0, sg=0, sb=0;
            for (int dy=-1; dy<=1; ++dy) for (int dx=-1; dx<=1; ++dx) {
                int xx = std::max(0, std::min(OUT_W-1, x+dx));
                int yy = std::max(0, std::min(OUT_H-1, y+dy));
                float w = (dx==0 && dy==0) ? 0.40f : ((dx==0 || dy==0) ? 0.10f : 0.05f);
                sr += gr[yy*OUT_W+xx]*w; sg += gg[yy*OUT_W+xx]*w; sb += gb[yy*OUT_W+xx]*w;
            }
            br[y*OUT_W+x]=sr*0.20f; bg[y*OUT_W+x]=sg*0.20f; bb[y*OUT_W+x]=sb*0.20f;
        }
    }
    float half = (cp - 1) * 0.5f, rOut = cp * 0.41f;
    for (int gy = 0; gy < OUT_H; ++gy) {
        for (int gx = 0; gx < OUT_W; ++gx) {
            int k = gy * OUT_W + gx;
            float lr = gr[k], lg = gg[k], lb = gb[k];
            float peak = std::max({lr, lg, lb});
            for (int py = 0; py < cp; ++py) {
                uint8_t* dst = &bgra[((size_t)(gy * cp + py) * bw + gx * cp) * 4u];
                for (int px = 0; px < cp; ++px) {
                    float d = std::hypot(px - half, py - half);
                    float da = std::max(0.f, std::min(1.f, (rOut + 0.55f - d) / 1.05f));
                    float cr = 0.008f + (0.022f - 0.008f) * da + br[k];
                    float cg = 0.011f + (0.036f - 0.011f) * da + bg[k];
                    float cb = 0.020f + (0.062f - 0.020f) * da + bb[k];
                    if (peak > 0.01f && da > 0.01f) {
                        float a = da * std::min(1.f, peak * 1.45f);
                        cr = cr * (1.f - a) + lr * a;
                        cg = cg * (1.f - a) + lg * a;
                        cb = cb * (1.f - a) + lb * a;
                    }
                    dst[px*4+0] = clampU8(cb * 255.f);
                    dst[px*4+1] = clampU8(cg * 255.f);
                    dst[px*4+2] = clampU8(cr * 255.f);
                    dst[px*4+3] = 255;
                }
            }
        }
    }
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "Usage: pack_led_art <image_list.txt> <out_header.h> [preview_dir]\n");
        return 1;
    }
    std::string listPath = argv[1], outHdr = argv[2];
    std::string prevDir = (argc >= 4) ? argv[3] : "";

    struct Entry { std::string path; double y0 = -1.0, y1 = -1.0, maxStretch = 1.08; };
    std::vector<Entry> entries;
    std::ifstream lf(listPath);
    std::string line;
    while (std::getline(lf, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        Entry e;
        size_t p1 = line.find('|');
        if (p1 == std::string::npos) {
            e.path = line;
        } else {
            e.path = line.substr(0, p1);
            while (!e.path.empty() && e.path.back() == ' ') e.path.pop_back();
            std::istringstream ss(line.substr(p1 + 1));
            ss >> e.y0 >> e.y1;
            if (ss >> e.maxStretch) { /* optional */ }
        }
        entries.push_back(e);
    }
    if (entries.size() != 11) {
        std::fprintf(stderr, "Expected 11 image entries in %s, got %zu\n", listPath.c_str(), entries.size());
        return 2;
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IWICImagingFactory* fac = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&fac)))) {
        std::fprintf(stderr, "WIC init failed\n"); return 3;
    }

    std::array<std::array<Rgb, PAL_MAX>, 11> pals;
    std::array<std::vector<uint8_t>, 11> rles;
    std::array<int, 11> waterY{};
    std::array<std::vector<uint8_t>, 11> previews;
    const int cp = 4;
    int totalBytes = 0;

    for (int i = 0; i < 11; ++i) {
        Img src;
        if (!loadImageWic(fac, entries[i].path, src)) {
            std::fprintf(stderr, "Failed to load [%02d] %s\n", i, entries[i].path.c_str());
            fac->Release(); CoUninitialize(); return 4;
        }
        int cy0 = 0, ch = src.h, innerW = OUT_W;
        computeVerticalBand(src, entries[i].y0, entries[i].y1, cy0, ch);
        auto grid = composePanoramicLed(src, cy0, ch, entries[i].maxStretch, (unsigned)(i + 1), innerW, waterY[i]);
        std::vector<uint8_t> idx;
        quantizeCountry(grid, pals[i], idx);
        rles[i] = rleEncode(idx);
        totalBytes += (int)rles[i].size() + PAL_MAX * 3;
        if (!prevDir.empty()) renderLedPreview(pals[i], idx, cp, previews[i]);
        std::printf("[%02d] src=%dx%d band=y[%d..%d] innerW=%d/%d waterY=%d -> RLE %zu B\n",
                    i, src.w, src.h, cy0, cy0 + ch, innerW, OUT_W, waterY[i], rles[i].size());
    }

    if (!prevDir.empty()) {
        const int tileW = OUT_W * cp, tileH = OUT_H * cp, pad = 10;
        const int sheetW = tileW * 2 + pad * 3;
        const int sheetH = tileH * 6 + pad * 7;
        std::vector<uint8_t> sheet((size_t)sheetW * sheetH * 4u, 0);
        for (size_t i = 0; i < sheet.size(); i += 4) { sheet[i]=14; sheet[i+1]=8; sheet[i+2]=5; sheet[i+3]=255; }
        for (int i = 0; i < 11; ++i) {
            int col = i % 2, row = i / 2;
            int ox = pad + col * (tileW + pad);
            int oy = pad + row * (tileH + pad);
            for (int y = 0; y < tileH; ++y) {
                std::memcpy(&sheet[((size_t)(oy + y) * sheetW + ox) * 4u],
                            &previews[i][(size_t)y * tileW * 4u], (size_t)tileW * 4u);
            }
        }
        savePngWic(fac, prevDir + "\\contact_sheet.png", sheetW, sheetH, sheet);
    }

    FILE* f = std::fopen(outHdr.c_str(), "wb");
    if (!f) { std::fprintf(stderr, "Cannot open %s\n", outHdr.c_str()); return 5; }
    std::fprintf(f, "// Meridian: high-resolution 192x60 255-color RLE LED pixel-art data for 11 New Year showcase countries.\n");
    std::fprintf(f, "// Generated by themes/newyear/_source/pack_led_art.cpp. Included exclusively by src/scene_dotmatrix_art.h.\n");
    std::fprintf(f, "#pragma once\n#include <cstdint>\n\nnamespace app {\nnamespace dm_art {\n\n");
    std::fprintf(f, "constexpr int ART_SRC_W = %d;\nconstexpr int ART_SRC_H = %d;\nconstexpr int ART_PAL_N = %d;\nconstexpr uint8_t ART_RLE_ESC = %u;\n\n", OUT_W, OUT_H, PAL_MAX, RLE_ESC);

    std::fprintf(f, "static const uint8_t COUNTRY_WATER_Y[11] = { ");
    for (int i = 0; i < 11; ++i) std::fprintf(f, "%d%s", waterY[i], i < 10 ? ", " : " ");
    std::fprintf(f, "};\n\n");

    std::fprintf(f, "static const uint8_t COUNTRY_PALS[11][ART_PAL_N * 3] = {\n");
    for (int i = 0; i < 11; ++i) {
        std::fprintf(f, "  {");
        for (int k = 0; k < PAL_MAX; ++k) {
            if (k % 12 == 0) std::fprintf(f, "\n    ");
            std::fprintf(f, "%u,%u,%u,", pals[i][k].r, pals[i][k].g, pals[i][k].b);
        }
        std::fprintf(f, "\n  },\n");
    }
    std::fprintf(f, "};\n\n");

    for (int i = 0; i < 11; ++i) {
        std::fprintf(f, "static const uint8_t COUNTRY_RLE_%02d[%zu] = {", i, rles[i].size());
        for (size_t j = 0; j < rles[i].size(); ++j) {
            if (j % 24 == 0) std::fprintf(f, "\n  ");
            std::fprintf(f, "%u,", rles[i][j]);
        }
        std::fprintf(f, "\n};\n");
    }
    std::fprintf(f, "\nstruct CountryArtBlob { const uint8_t* rle; uint32_t len; };\n");
    std::fprintf(f, "static const CountryArtBlob COUNTRY_ART_BLOBS[11] = {\n");
    for (int i = 0; i < 11; ++i) {
        std::fprintf(f, "  { COUNTRY_RLE_%02d, %zuu },\n", i, rles[i].size());
    }
    std::fprintf(f, "};\n\n} // namespace dm_art\n} // namespace app\n");
    std::fclose(f);
    std::printf("Wrote %s (total payload: %d bytes = %.1f KB)\n", outHdr.c_str(), totalBytes, totalBytes / 1024.0);
    fac->Release();
    CoUninitialize();
    return 0;
}
