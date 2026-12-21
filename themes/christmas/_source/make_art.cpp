// Meridian Christmas Theme ("Winter Nocturne") — High-Resolution Procedural Art Generator
// Generates all transparent 4K/2K PNG assets into ../art/ and window/ornament glow marks into marks.json.
// Build: g++ -std=c++17 -O2 -o make_art.exe make_art.cpp -ld2d1 -lwindowscodecs -lole32 -luuid
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d2d1.h>
#include <wincodec.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <fstream>
#include <string>
#include <vector>

static constexpr float PI = 3.14159265358979323846f;

struct RGBA { float r, g, b, a; };
static RGBA hexC(uint32_t hex, float a = 1.f) {
    return {((hex >> 16) & 255) / 255.f, ((hex >> 8) & 255) / 255.f, (hex & 255) / 255.f, a};
}
static D2D1_COLOR_F d2c(RGBA c) { return D2D1::ColorF(c.r, c.g, c.b, c.a); }
static RGBA lerpC(RGBA a, RGBA b, float t) {
    t = std::max(0.f, std::min(1.f, t));
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}

// Deterministic hash [0, 1]
static float hashf(int i, int salt = 0) {
    uint32_t x = (uint32_t)i * 374761393u + (uint32_t)salt * 668265263u;
    x = (x ^ (x >> 13)) * 1274126177u;
    x ^= x >> 16;
    return (x & 0xFFFFu) / 65535.f;
}
static float smoothstep(float a, float b, float x) {
    float t = std::max(0.f, std::min(1.f, (x - a) / (b - a)));
    return t * t * (3.f - 2.f * t);
}
static float vnoise1(float x, int seed) {
    int i = (int)std::floor(x);
    float f = x - i;
    f = f * f * (3.f - 2.f * f);
    return hashf(i, seed) * (1.f - f) + hashf(i + 1, seed) * f;
}
static float fbm1(float x, int seed, int oct = 4) {
    float s = 0.f, amp = 0.5f, norm = 0.f;
    for (int i = 0; i < oct; ++i) { s += amp * vnoise1(x, seed + i * 97); norm += amp; x *= 2.03f; amp *= 0.5f; }
    return s / norm;
}
static float vnoise2(float x, float y, int seed) {
    int ix = (int)std::floor(x), iy = (int)std::floor(y);
    float fx = x - ix, fy = y - iy;
    fx = fx * fx * (3.f - 2.f * fx); fy = fy * fy * (3.f - 2.f * fy);
    auto h = [&](int a, int b) { return hashf(a * 73856093 ^ b * 19349663, seed); };
    float a = h(ix, iy), b = h(ix + 1, iy), c = h(ix, iy + 1), d = h(ix + 1, iy + 1);
    return (a * (1.f - fx) + b * fx) * (1.f - fy) + (c * (1.f - fx) + d * fx) * fy;
}

struct Pt { float x, y; };

static std::vector<Pt> catmullRom(const std::vector<Pt>& pts, int steps = 12, bool closed = false) {
    std::vector<Pt> out;
    if (pts.size() < 2) return pts;
    std::vector<Pt> Q;
    if (closed) {
        Q.push_back(pts.back());
        Q.insert(Q.end(), pts.begin(), pts.end());
        Q.push_back(pts[0]);
        Q.push_back(pts[1]);
    } else {
        Q.push_back(pts.front());
        Q.insert(Q.end(), pts.begin(), pts.end());
        Q.push_back(pts.back());
    }
    size_t count = closed ? pts.size() : (pts.size() - 1);
    for (size_t i = 1; i <= count; ++i) {
        Pt p0 = Q[i - 1], p1 = Q[i], p2 = Q[i + 1], p3 = Q[i + 2];
        for (int k = 0; k < steps; ++k) {
            float t = (float)k / steps, t2 = t * t, t3 = t2 * t;
            float x = 0.5f * ((2 * p1.x) + (-p0.x + p2.x) * t + (2 * p0.x - 5 * p1.x + 4 * p2.x - p3.x) * t2 + (-p0.x + 3 * p1.x - 3 * p2.x + p3.x) * t3);
            float y = 0.5f * ((2 * p1.y) + (-p0.y + p2.y) * t + (2 * p0.y - 5 * p1.y + 4 * p2.y - p3.y) * t2 + (-p0.y + 3 * p1.y - 3 * p2.y + p3.y) * t3);
            out.push_back({x, y});
        }
    }
    if (!closed) out.push_back(pts.back());
    return out;
}

// ---------------------------------------------------------------- Direct2D + WIC Canvas
struct Engine {
    ID2D1Factory* d2d = nullptr;
    IWICImagingFactory* wic = nullptr;
    bool init() {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d))) return false;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) return false;
        return true;
    }
    void shutdown() {
        if (wic) { wic->Release(); wic = nullptr; }
        if (d2d) { d2d->Release(); d2d = nullptr; }
        CoUninitialize();
    }
    bool saveStraightBGRA(const std::wstring& path, int w, int h, const std::vector<uint8_t>& bgra) {
        IWICStream* stm = nullptr; IWICBitmapEncoder* enc = nullptr; IWICBitmapFrameEncode* fr = nullptr;
        bool ok = false;
        if (SUCCEEDED(wic->CreateStream(&stm)) && SUCCEEDED(stm->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
            SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) && SUCCEEDED(enc->Initialize(stm, WICBitmapEncoderNoCache)) &&
            SUCCEEDED(enc->CreateNewFrame(&fr, nullptr)) && SUCCEEDED(fr->Initialize(nullptr)) && SUCCEEDED(fr->SetSize((UINT)w, (UINT)h))) {
            WICPixelFormatGUID pf = GUID_WICPixelFormat32bppBGRA;
            fr->SetPixelFormat(&pf);
            if (SUCCEEDED(fr->WritePixels((UINT)h, (UINT)(w * 4), (UINT)bgra.size(), const_cast<BYTE*>(bgra.data()))) &&
                SUCCEEDED(fr->Commit()) && SUCCEEDED(enc->Commit())) ok = true;
        }
        if (fr) fr->Release(); if (enc) enc->Release(); if (stm) stm->Release();
        return ok;
    }
};

struct Canvas {
    Engine& eng;
    int W, H, SS;
    int bw, bh;
    IWICBitmap* bmp = nullptr;
    ID2D1RenderTarget* rt = nullptr;
    ID2D1SolidColorBrush* brush = nullptr;
    ID2D1StrokeStyle* roundStroke = nullptr;

    Canvas(Engine& e, int w, int h, int ss = 2) : eng(e), W(w), H(h), SS(ss), bw(w * ss), bh(h * ss) {
        eng.wic->CreateBitmap((UINT)bw, (UINT)bh, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bmp);
        D2D1_RENDER_TARGET_PROPERTIES rp = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.f, 96.f);
        eng.d2d->CreateWicBitmapRenderTarget(bmp, rp, &rt);
        rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &brush);
        D2D1_STROKE_STYLE_PROPERTIES sp = D2D1::StrokeStyleProperties(
            D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND, 10.f, D2D1_DASH_STYLE_SOLID, 0.f);
        eng.d2d->CreateStrokeStyle(sp, nullptr, 0, &roundStroke);
        rt->BeginDraw();
        rt->Clear(D2D1::ColorF(0, 0, 0, 0));
        rt->SetTransform(D2D1::Matrix3x2F::Scale((float)SS, (float)SS));
    }
    ~Canvas() {
        if (roundStroke) roundStroke->Release();
        if (brush) brush->Release();
        if (rt) rt->Release();
        if (bmp) bmp->Release();
    }

    void fillPoly(const std::vector<Pt>& pts, RGBA c) {
        if (pts.size() < 3) return;
        ID2D1PathGeometry* g = nullptr; ID2D1GeometrySink* s = nullptr;
        eng.d2d->CreatePathGeometry(&g); g->Open(&s);
        s->BeginFigure(D2D1::Point2F(pts[0].x, pts[0].y), D2D1_FIGURE_BEGIN_FILLED);
        for (size_t i = 1; i < pts.size(); ++i) s->AddLine(D2D1::Point2F(pts[i].x, pts[i].y));
        s->EndFigure(D2D1_FIGURE_END_CLOSED); s->Close(); s->Release();
        brush->SetColor(d2c(c));
        rt->FillGeometry(g, brush);
        g->Release();
    }

    void fillPolyVGrad(const std::vector<Pt>& pts, float y0, float y1, RGBA top, RGBA bot) {
        if (pts.size() < 3) return;
        ID2D1PathGeometry* g = nullptr; ID2D1GeometrySink* s = nullptr;
        eng.d2d->CreatePathGeometry(&g); g->Open(&s);
        s->BeginFigure(D2D1::Point2F(pts[0].x, pts[0].y), D2D1_FIGURE_BEGIN_FILLED);
        for (size_t i = 1; i < pts.size(); ++i) s->AddLine(D2D1::Point2F(pts[i].x, pts[i].y));
        s->EndFigure(D2D1_FIGURE_END_CLOSED); s->Close(); s->Release();
        D2D1_GRADIENT_STOP st[2] = {{0.f, d2c(top)}, {1.f, d2c(bot)}};
        ID2D1GradientStopCollection* sc = nullptr; ID2D1LinearGradientBrush* lb = nullptr;
        rt->CreateGradientStopCollection(st, 2, &sc);
        rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, y0), D2D1::Point2F(0, y1)), sc, &lb);
        rt->FillGeometry(g, lb);
        lb->Release(); sc->Release(); g->Release();
    }

    void fillPolyLGrad(const std::vector<Pt>& pts, Pt p0, Pt p1, RGBA c0, RGBA c1) {
        if (pts.size() < 3) return;
        ID2D1PathGeometry* g = nullptr; ID2D1GeometrySink* s = nullptr;
        eng.d2d->CreatePathGeometry(&g); g->Open(&s);
        s->BeginFigure(D2D1::Point2F(pts[0].x, pts[0].y), D2D1_FIGURE_BEGIN_FILLED);
        for (size_t i = 1; i < pts.size(); ++i) s->AddLine(D2D1::Point2F(pts[i].x, pts[i].y));
        s->EndFigure(D2D1_FIGURE_END_CLOSED); s->Close(); s->Release();
        D2D1_GRADIENT_STOP st[2] = {{0.f, d2c(c0)}, {1.f, d2c(c1)}};
        ID2D1GradientStopCollection* sc = nullptr; ID2D1LinearGradientBrush* lb = nullptr;
        rt->CreateGradientStopCollection(st, 2, &sc);
        rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(p0.x, p0.y), D2D1::Point2F(p1.x, p1.y)), sc, &lb);
        rt->FillGeometry(g, lb);
        lb->Release(); sc->Release(); g->Release();
    }

    void strokePoly(const std::vector<Pt>& pts, RGBA c, float w, bool closed = false) {
        if (pts.size() < 2) return;
        ID2D1PathGeometry* g = nullptr; ID2D1GeometrySink* s = nullptr;
        eng.d2d->CreatePathGeometry(&g); g->Open(&s);
        s->BeginFigure(D2D1::Point2F(pts[0].x, pts[0].y), D2D1_FIGURE_BEGIN_HOLLOW);
        for (size_t i = 1; i < pts.size(); ++i) s->AddLine(D2D1::Point2F(pts[i].x, pts[i].y));
        s->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN); s->Close(); s->Release();
        brush->SetColor(d2c(c));
        rt->DrawGeometry(g, brush, w, roundStroke);
        g->Release();
    }

    void fillRect(float x, float y, float w, float h, RGBA c) {
        brush->SetColor(d2c(c));
        rt->FillRectangle(D2D1::RectF(x, y, x + w, y + h), brush);
    }
    void fillRoundRect(float x, float y, float w, float h, float r, RGBA c) {
        brush->SetColor(d2c(c));
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), r, r), brush);
    }
    void fillEllipse(float cx, float cy, float rx, float ry, RGBA c) {
        brush->SetColor(d2c(c));
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rx, ry), brush);
    }
    void strokeEllipse(float cx, float cy, float rx, float ry, RGBA c, float w) {
        brush->SetColor(d2c(c));
        rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rx, ry), brush, w);
    }
    void line(float x1, float y1, float x2, float y2, RGBA c, float w) {
        brush->SetColor(d2c(c));
        rt->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), brush, w, roundStroke);
    }
    void glow(float cx, float cy, float rx, float ry, RGBA c, float strength = 1.f) {
        if (rx <= 0.2f || ry <= 0.2f || strength <= 0.002f) return;
        D2D1_GRADIENT_STOP st[5] = {
            {0.00f, D2D1::ColorF(c.r, c.g, c.b, 1.00f * strength * c.a)},
            {0.20f, D2D1::ColorF(c.r, c.g, c.b, 0.58f * strength * c.a)},
            {0.46f, D2D1::ColorF(c.r, c.g, c.b, 0.22f * strength * c.a)},
            {0.75f, D2D1::ColorF(c.r, c.g, c.b, 0.05f * strength * c.a)},
            {1.00f, D2D1::ColorF(c.r, c.g, c.b, 0.00f)}
        };
        ID2D1GradientStopCollection* sc = nullptr; ID2D1RadialGradientBrush* rb = nullptr;
        rt->CreateGradientStopCollection(st, 5, &sc);
        rt->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(D2D1::Point2F(cx, cy), D2D1::Point2F(0, 0), rx, ry), sc, &rb);
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rx, ry), rb);
        rb->Release(); sc->Release();
    }

    // End draw, box-filter downsample SSxSS in premultiplied space, unpremultiply to straight BGRA, save PNG
    bool save(const std::wstring& path) {
        rt->EndDraw();
        std::vector<uint8_t> hi((size_t)bw * bh * 4);
        WICRect rc = {0, 0, bw, bh};
        bmp->CopyPixels(&rc, (UINT)(bw * 4), (UINT)hi.size(), hi.data());
        std::vector<uint8_t> out((size_t)W * H * 4);
        const float invN = 1.f / (SS * SS);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                float pb = 0, pg = 0, pr = 0, pa = 0;
                for (int dy = 0; dy < SS; ++dy) {
                    const uint8_t* row = &hi[((size_t)(y * SS + dy) * bw + x * SS) * 4];
                    for (int dx = 0; dx < SS; ++dx) {
                        pb += row[dx * 4 + 0];
                        pg += row[dx * 4 + 1];
                        pr += row[dx * 4 + 2];
                        pa += row[dx * 4 + 3];
                    }
                }
                pb *= invN; pg *= invN; pr *= invN; pa *= invN;
                uint8_t* dst = &out[((size_t)y * W + x) * 4];
                int ia = std::max(0, std::min(255, (int)std::lround(pa)));
                dst[3] = (uint8_t)ia;
                if (ia > 0) {
                    float unp = 255.f / pa;
                    dst[0] = (uint8_t)std::max(0, std::min(255, (int)std::lround(pb * unp)));
                    dst[1] = (uint8_t)std::max(0, std::min(255, (int)std::lround(pg * unp)));
                    dst[2] = (uint8_t)std::max(0, std::min(255, (int)std::lround(pr * unp)));
                } else {
                    dst[0] = dst[1] = dst[2] = 0;
                }
            }
        }
        return eng.saveStraightBGRA(path, W, H, out);
    }
};

struct Mark { std::string kind; float x, y; std::string color; float rate; };
static std::vector<Mark> gMarks;

static std::wstring outPath(const std::wstring& dir, const wchar_t* name) { return dir + L"\\" + name; }

// ============================================================================================================
//  1. AURORA BOREALIS CURTAINS (pixel shader for silky organic vertical northern-light draperies)
// ============================================================================================================
static void makeAurora(Engine& eng, const std::wstring& dir, const wchar_t* name, int seed, bool variantB) {
    const int W = 1800, H = 680;
    std::vector<uint8_t> out((size_t)W * H * 4, 0);
    for (int y = 0; y < H; ++y) {
        float v = (float)y / (H - 1); // 0 top, 1 bottom
        float edgeV = smoothstep(0.0f, 0.18f, v) * (1.f - smoothstep(0.84f, 1.0f, v));
        for (int x = 0; x < W; ++x) {
            float u = (float)x / (W - 1);
            float edgeH = smoothstep(0.0f, 0.16f, u) * (1.f - smoothstep(0.84f, 1.0f, u));
            // Two organic sweeping boreal arcs across the northern sky
            float w1 = (variantB ? 0.56f : 0.64f)
                     + 0.14f * std::sin(u * 4.4f + (variantB ? 2.2f : 0.5f))
                     + 0.06f * std::sin(u * 8.7f + (variantB ? 0.9f : 2.8f))
                     + 0.05f * (fbm1(u * 5.0f, seed) - 0.5f);
            float w2 = (variantB ? 0.44f : 0.48f)
                     + 0.11f * std::sin(u * 3.6f + (variantB ? 4.4f : 2.5f))
                     + 0.05f * std::cos(u * 7.8f + (variantB ? 1.5f : 0.3f));
            // Silky irregular vertical rays tilted gently along magnetic field lines (zero picket-fence banding!)
            auto curtain = [&](float baseY, float height, float sOff, float gain) -> float {
                float dy = baseY - v; // positive above lower emission edge
                if (dy < -0.10f || dy > height) return 0.f;
                float prof = dy < 0.f ? std::exp(-(dy * dy) / (0.042f * 0.042f))
                                      : std::pow(1.f - dy / height, 1.85f) * smoothstep(-0.04f, 0.065f, dy);
                // Tilt rays slightly + multi-scale organic fBm curtains (never periodic sine stripes)
                float ut = u + dy * (variantB ? -0.11f : 0.13f);
                float broad = 0.45f + 0.55f * fbm1(ut * 9.5f + sOff, seed + 17, 4);
                float wisps = 0.50f + 0.50f * fbm1(ut * 26.0f + sOff * 1.7f, seed + 43, 3);
                float micro = 0.72f + 0.28f * fbm1(ut * 58.0f + sOff * 0.6f, seed + 79, 2);
                // Softly vary curtain envelope horizontally so it glows in poetic clouds rather than a uniform wall
                float patch = 0.42f + 0.58f * fbm1(u * 3.8f + sOff, seed + 111, 3);
                return prof * broad * wisps * micro * patch * gain;
            };
            float c1 = curtain(w1, 0.58f, 0.0f, 1.05f);
            float c2 = curtain(w2, 0.48f, 13.4f, 0.66f);
            float inten = std::min(1.f, (c1 + c2) * edgeH * edgeV);
            if (inten <= 0.002f) continue;

            // Physical aurora altitude color shift: bright emerald-mint base -> glacial cyan -> polar violet high up
            float alt = std::max(0.f, std::min(1.f, (w1 - v) / 0.52f));
            RGBA colLow  = variantB ? hexC(0x4EE8C8) : hexC(0x3EE8AE);
            RGBA colMid  = variantB ? hexC(0x4BB6EC) : hexC(0x46CEDA);
            RGBA colHigh = variantB ? hexC(0x9C68EC) : hexC(0x7476EC);
            RGBA c = alt < 0.44f ? lerpC(colLow, colMid, alt / 0.44f) : lerpC(colMid, colHigh, (alt - 0.44f) / 0.56f);
            // Soft luminous mist along the lower emission fold (wide & silky, no sharp wire line)
            float rim = std::exp(-std::pow((w1 - v) / 0.065f, 2.f)) * 0.16f;
            c = lerpC(c, hexC(0xD8FFF0), rim);

            float alpha = std::min(1.f, inten * (variantB ? 0.58f : 0.72f));
            uint8_t* dst = &out[((size_t)y * W + x) * 4];
            dst[0] = (uint8_t)std::lround(c.b * 255.f);
            dst[1] = (uint8_t)std::lround(c.g * 255.f);
            dst[2] = (uint8_t)std::lround(c.r * 255.f);
            dst[3] = (uint8_t)std::lround(alpha * 255.f);
        }
    }
    eng.saveStraightBGRA(outPath(dir, name), W, H, out);
    std::printf("  wrote %ls (%dx%d)\n", name, W, H);
}

// ============================================================================================================
//  2. SCULPTED NORTH STAR / STAR OF BETHLEHEM (luxury cathedral 12-ray gold starburst — scales cleanly to blazing glory!)
// ============================================================================================================
static void makeNorthStar(Engine& eng, const std::wstring& dir) {
    Canvas cv(eng, 768, 768, 2);
    float cx = 384.f, cy = 384.f;
    // Layered ethereal champagne-gold & warm diamond halos
    cv.glow(cx, cy, 368, 368, hexC(0xF6C96E), 0.36f);
    cv.glow(cx, cy, 240, 240, hexC(0xFFE39A), 0.56f);
    cv.glow(cx, cy, 125, 125, hexC(0xFFF6D6), 0.82f);
    // Thin delicate concentric celestial compass aura ring
    cv.strokeEllipse(cx, cy, 134, 134, hexC(0xF6D78E, 0.20f), 1.6f);
    auto drawRay = [&](float ang, float len, float halfW, RGBA inner, RGBA outer) {
        float dx = std::cos(ang), dy = std::sin(ang), nx = -dy, ny = dx;
        std::vector<Pt> poly = {
            {cx + dx * len, cy + dy * len},
            {cx + nx * halfW, cy + ny * halfW},
            {cx - dx * len * 0.12f, cy - dy * len * 0.12f},
            {cx - nx * halfW, cy - ny * halfW}
        };
        cv.fillPolyLGrad(poly, {cx, cy}, {cx + dx * len, cy + dy * len}, inner, outer);
    };
    // 8 fine tertiary crystalline needle rays (shimmer vividly as star grows!)
    for (int i = 0; i < 8; ++i) {
        float a = PI * 0.125f + i * PI * 0.25f;
        drawRay(a, 148.f, 4.0f, hexC(0xFFF3CE, 0.55f), hexC(0xF6D38B, 0.0f));
    }
    // 4 sculpted secondary diagonal rays
    for (int i = 0; i < 4; ++i) {
        float a = PI * 0.25f + i * PI * 0.5f;
        drawRay(a, 222.f, 9.5f, hexC(0xFFF5D4, 0.90f), hexC(0xF6D38B, 0.0f));
    }
    // 4 primary tall cathedral rays (vertical longer than horizontal for iconic Star of Bethlehem silhouette)
    drawRay(-PI * 0.5f, 345.f, 15.f, hexC(0xFFFDF5, 1.00f), hexC(0xF6D38B, 0.0f));
    drawRay( PI * 0.5f, 372.f, 15.f, hexC(0xFFFDF5, 1.00f), hexC(0xF6D38B, 0.0f));
    drawRay( 0.f,       312.f, 13.f, hexC(0xFFFDF5, 0.98f), hexC(0xF6D38B, 0.0f));
    drawRay( PI,        312.f, 13.f, hexC(0xFFFDF5, 0.98f), hexC(0xF6D38B, 0.0f));
    // Incandescent faceted diamond core
    cv.fillPoly({{cx, cy - 34}, {cx + 24, cy}, {cx, cy + 34}, {cx - 24, cy}}, hexC(0xFFF8DE, 0.95f));
    cv.fillEllipse(cx, cy, 20.f, 20.f, hexC(0xFFFFFF, 0.98f));
    cv.glow(cx, cy, 56, 56, hexC(0xFFFFFF), 0.95f);
    cv.save(outPath(dir, L"north_star.png"));
    std::printf("  wrote north_star.png (768x768)\n");
}

// ============================================================================================================
//  3. WINTER SOLSTICE FULL MOON (silvery-champagne sculpted moon with subtle maria)
// ============================================================================================================
static void makeMoon(Engine& eng, const std::wstring& dir) {
    const int S = 640;
    std::vector<uint8_t> out((size_t)S * S * 4, 0);
    float cx = S * 0.5f, cy = S * 0.5f, R = S * 0.44f;
    for (int y = 0; y < S; ++y) {
        for (int x = 0; x < S; ++x) {
            float dx = (x - cx) / R, dy = (y - cy) / R;
            float d = std::sqrt(dx * dx + dy * dy);
            if (d > 1.08f) continue;
            float inside = smoothstep(1.005f, 0.985f, d);
            if (inside <= 0.001f) continue;
            // Subtle warm ivory-silver moon with gentle limb shading and delicate maria
            RGBA hi = hexC(0xFFF9EC), lo = hexC(0xCFDCE8);
            float lit = std::max(0.f, std::min(1.f, 0.82f - 0.28f * dx - 0.22f * dy));
            RGBA col = lerpC(lo, hi, lit);
            float n = vnoise2(dx * 3.1f + 4.2f, dy * 3.1f + 1.9f, 77) * 0.65f
                    + vnoise2(dx * 7.2f + 1.1f, dy * 7.2f + 6.3f, 91) * 0.35f;
            float maria = smoothstep(0.46f, 0.72f, n) * 0.16f;
            col = lerpC(col, hexC(0x9BB2C8), maria);
            float limb = 1.f - 0.14f * std::pow(std::min(1.f, d), 2.8f);
            col.r *= limb; col.g *= limb; col.b *= limb;
            // Delicate icy bright rim
            float rim = std::exp(-std::pow((d - 0.965f) / 0.03f, 2.f)) * 0.14f;
            col = lerpC(col, hexC(0xFFFFFF), rim);
            uint8_t* dst = &out[((size_t)y * S + x) * 4];
            dst[0] = (uint8_t)std::min(255, (int)std::lround(col.b * 255.f));
            dst[1] = (uint8_t)std::min(255, (int)std::lround(col.g * 255.f));
            dst[2] = (uint8_t)std::min(255, (int)std::lround(col.r * 255.f));
            dst[3] = (uint8_t)std::min(255, (int)std::lround(inside * 255.f));
        }
    }
    eng.saveStraightBGRA(outPath(dir, L"moon.png"), S, S, out);
    std::printf("  wrote moon.png (%dx%d)\n", S, S);
}

// ============================================================================================================
//  4. DISTANT SNOW-CAPPED SWISS ALPS (3840 x 800 — majestic amphitheater dipping in center!)
// ============================================================================================================
static void makeAlpsFar(Engine& eng, const std::wstring& dir) {
    const int W = 3840, H = 800;
    Canvas cv(eng, W, H, 2);

    // Helper: draw one mountain range with faceted moonlit-snow slopes & deep indigo shadow faces
    auto drawRange = [&](int seed, float yBase, float ampMax, float centerDip, RGBA shadowTop, RGBA shadowBot, RGBA snowTop, RGBA snowBot, bool drawSnow) {
        const int N = 160;
        std::vector<Pt> ridge;
        ridge.reserve(N + 3);
        for (int i = 0; i <= N; ++i) {
            float u = (float)i / N;
            float x = u * W;
            // Amphitheater envelope: tall dramatic peaks on left & right, graceful lower pass in center
            float edge = std::abs(u - 0.5f) * 2.f;
            float env = centerDip + (1.f - centerDip) * std::pow(edge, 1.15f);
            // Sharp ridged noise for genuine Alpine peaks (1 - |2*noise - 1|)
            float r1 = 1.f - std::abs(2.f * vnoise1(u * 10.5f, seed) - 1.f);
            float r2 = 1.f - std::abs(2.f * vnoise1(u * 23.0f, seed + 19) - 1.f);
            float r3 = 1.f - std::abs(2.f * vnoise1(u * 48.0f, seed + 53) - 1.f);
            float peak = std::pow(r1, 1.35f) * 0.65f + std::pow(r2, 1.5f) * 0.25f + r3 * 0.10f;
            float y = yBase - peak * ampMax * env;
            ridge.push_back({x, y});
        }
        std::vector<Pt> body = ridge;
        body.push_back({(float)W, (float)H});
        body.push_back({0.f, (float)H});
        cv.fillPolyVGrad(body, yBase - ampMax, (float)H, shadowTop, shadowBot);

        if (drawSnow) {
            // Faceted snow-lit faces on slopes angled toward the center moonlight (x = W*0.5)
            for (int i = 1; i < N; ++i) {
                bool peakHere = ridge[i].y < ridge[i - 1].y && ridge[i].y <= ridge[i + 1].y && ridge[i].y < yBase - ampMax * 0.22f;
                if (!peakHere) continue;
                Pt pk = ridge[i];
                bool onLeft = pk.x < W * 0.5f;
                float dir = onLeft ? 1.f : -1.f; // sunlit/moonlit side faces center
                float span = 95.f + hashf(i, seed + 7) * 145.f;
                float drop = (yBase - pk.y) * (0.62f + 0.25f * hashf(i, seed + 11));
                std::vector<Pt> snowFace = {
                    pk,
                    {pk.x + dir * span * 0.36f, pk.y + drop * 0.34f},
                    {pk.x + dir * span * 0.72f, pk.y + drop * 0.66f},
                    {pk.x + dir * span,         pk.y + drop},
                    {pk.x + dir * span * 0.26f, pk.y + drop * 0.82f},
                    {pk.x - dir * span * 0.08f, pk.y + drop * 0.48f},
                    {pk.x - dir * span * 0.04f, pk.y + drop * 0.22f}
                };
                cv.fillPolyVGrad(snowFace, pk.y, pk.y + drop, snowTop, snowBot);
                // Secondary crisp silver snow-gully ridge highlight
                std::vector<Pt> rim = {pk, {pk.x + dir * span * 0.45f, pk.y + drop * 0.42f}, {pk.x + dir * span * 0.28f, pk.y + drop * 0.46f}};
                cv.fillPoly(rim, hexC(0xE8F5FF, 0.30f));
            }
            // Delicate silver moonlit ridgeline contour
            cv.strokePoly(ridge, hexC(0xB8D8F5, 0.28f), 2.4f, false);
        }
    };

    // Far misty glacial range
    drawRange(41, 750.f, 620.f, 0.28f, hexC(0x162E4E, 0.85f), hexC(0x0D1E38, 0.92f), hexC(0x9BC2E5, 0.42f), hexC(0x3B5E86, 0.06f), true);
    // Closer bold Alpine peaks
    drawRange(89, 770.f, 510.f, 0.20f, hexC(0x0F223D, 0.96f), hexC(0x081326, 1.00f), hexC(0xCEE5FA, 0.64f), hexC(0x355980, 0.08f), true);

    // Subtle frosty valley mist along the bottom so it melts cleanly behind the village
    std::vector<Pt> mist = {{0, 560}, {(float)W, 560}, {(float)W, (float)H}, {0, (float)H}};
    cv.fillPolyVGrad(mist, 560, (float)H, hexC(0x1D3B56, 0.0f), hexC(0x18344E, 0.36f));

    cv.save(outPath(dir, L"alps_far.png"));
    std::printf("  wrote alps_far.png (%dx%d)\n", W, H);
}

// ============================================================================================================
//  5. STORYBOOK ALPINE CHRISTMAS VILLAGE + GRAND TOWN SQUARE TREE (3840 x 720) + marks.json
// ============================================================================================================
static void drawSpruce(Canvas& cv, float cx, float baseY, float h, float w, RGBA body, RGBA snow, bool fairyLights, int seed) {
    // Trunk
    cv.fillRect(cx - w * 0.06f, baseY - h * 0.14f, w * 0.12f, h * 0.15f, hexC(0x07121E));
    int tiers = 5;
    for (int i = 0; i < tiers; ++i) {
        float t0 = (float)i / tiers;
        float t1 = (float)(i + 1) / tiers;
        float ty = baseY - h * (0.10f + 0.90f * t1);
        float by = baseY - h * (0.08f + 0.82f * t0);
        float hw = w * 0.5f * (1.f - t0 * 0.72f);
        std::vector<Pt> bough = {
            {cx, ty},
            {cx + hw * 0.58f, ty + (by - ty) * 0.56f},
            {cx + hw, by},
            {cx + hw * 0.45f, by - (by - ty) * 0.10f},
            {cx, by + (by - ty) * 0.06f},
            {cx - hw * 0.45f, by - (by - ty) * 0.10f},
            {cx - hw, by},
            {cx - hw * 0.58f, ty + (by - ty) * 0.56f}
        };
        cv.fillPoly(bough, body);
        // Sculpted moonlit snow cap along upper bough edges
        std::vector<Pt> cap = {
            {cx, ty},
            {cx + hw * 0.62f, ty + (by - ty) * 0.54f},
            {cx + hw * 0.94f, by - (by - ty) * 0.08f},
            {cx + hw * 0.52f, ty + (by - ty) * 0.68f},
            {cx, ty + (by - ty) * 0.24f},
            {cx - hw * 0.52f, ty + (by - ty) * 0.68f},
            {cx - hw * 0.94f, by - (by - ty) * 0.08f},
            {cx - hw * 0.62f, ty + (by - ty) * 0.54f}
        };
        cv.fillPoly(cap, snow);
        if (fairyLights && i < tiers - 1) {
            for (int k = -1; k <= 1; ++k) {
                float lx = cx + k * hw * 0.46f + (hashf(seed + i * 7 + k, 13) - 0.5f) * 8.f;
                float ly = by - (by - ty) * (0.22f + 0.20f * hashf(seed + i * 11 + k, 5));
                RGBA lc = (i + k) % 2 == 0 ? hexC(0xFFD982) : hexC(0xFF7B6B);
                cv.glow(lx, ly, 9.f, 9.f, lc, 0.55f);
                cv.fillEllipse(lx, ly, 2.6f, 2.6f, lc);
            }
        }
    }
}

// Shared village architecture coordinates so progressive decoration overlays align pixel-for-pixel!
struct ChaletSpec { float x, baseY, w, h; int seed; bool heroMark; };
static const ChaletSpec kChalets[] = {
    {40,   668, 195, 240, 11, true},
    {248,  668, 178, 215, 12, false},
    {695,  668, 210, 265, 13, true},
    {922,  668, 185, 225, 14, false},
    {1125, 668, 160, 185, 15, false},
    {1310, 676, 128, 135, 16, false},
    {2400, 676, 134, 140, 17, false},
    {2560, 668, 178, 215, 21, false},
    {3130, 668, 205, 250, 22, true},
    {3480, 668, 195, 235, 23, false},
    {3670, 668, 165, 210, 24, false}
};
static const float kSpruceXs[] = {220, 445, 668, 912, 1110, 1295, 2545, 2755, 3115, 3330, 3470, 3665};

static void drawChalet(Canvas& cv, float x, float baseY, float w, float h, int seed, int W, int H, bool heroMark = false, bool hasChimney = true) {
    RGBA wallTop = hexC(0x13243B), wallBot = hexC(0x0A1526);
    RGBA roofDark = hexC(0x0D1B2E), snowRoof = hexC(0xDDECFB), snowShade = hexC(0x9BBDDC);
    float wallH = h * 0.56f, roofH = h * 0.44f;
    float yRoofBase = baseY - wallH;
    float yPeak = baseY - h;
    float cx = x + w * 0.5f;

    // Chimney
    if (hasChimney) {
        float chX = x + w * (hashf(seed, 3) > 0.5f ? 0.72f : 0.20f);
        float chW = std::max(14.f, w * 0.11f);
        float chTop = yPeak + roofH * 0.22f;
        cv.fillRect(chX, chTop, chW, yRoofBase - chTop + 10.f, hexC(0x0D1A2B));
        cv.fillRoundRect(chX - 3.f, chTop - 5.f, chW + 6.f, 8.f, 3.f, snowRoof);
        // Gentle chimney smoke wisps
        for (int s = 0; s < 4; ++s) {
            float sx = chX + chW * 0.5f + s * 11.f + std::sin(s * 1.1f + seed) * 5.f;
            float sy = chTop - 16.f - s * 22.f;
            cv.glow(sx, sy, 14.f + s * 6.f, 10.f + s * 4.f, hexC(0xB8D4EE), 0.14f * (1.f - s * 0.2f));
        }
    }

    // Chalet body + gable triangle (extends +28px down into snowbank so no dark sliver peeks beneath!)
    std::vector<Pt> body = {{x, baseY + 28.f}, {x, yRoofBase}, {cx, yPeak + 8.f}, {x + w, yRoofBase}, {x + w, baseY + 28.f}};
    cv.fillPolyVGrad(body, yPeak, baseY, wallTop, wallBot);
    // Subtle timber framing & balcony ledge
    cv.line(x + 4, yRoofBase + wallH * 0.46f, x + w - 4, yRoofBase + wallH * 0.46f, hexC(0x07101C), 4.f);
    cv.fillRect(x - 4, yRoofBase + wallH * 0.44f, w + 8, 5.f, hexC(0x9AB9D8, 0.75f));

    // Overhanging pitched roof + thick curved snow blanket
    float ov = std::max(14.f, w * 0.12f);
    std::vector<Pt> roofUnder = {
        {x - ov, yRoofBase + 10.f}, {cx, yPeak - 4.f}, {x + w + ov, yRoofBase + 10.f},
        {x + w + ov - 6.f, yRoofBase + 18.f}, {cx, yPeak + 10.f}, {x - ov + 6.f, yRoofBase + 18.f}
    };
    cv.fillPoly(roofUnder, roofDark);
    std::vector<Pt> roofSnow = {
        {x - ov - 3.f, yRoofBase + 8.f},
        {cx, yPeak - 14.f},
        {x + w + ov + 3.f, yRoofBase + 8.f},
        {x + w + ov - 2.f, yRoofBase + 15.f},
        {cx, yPeak + 2.f},
        {x - ov + 2.f, yRoofBase + 15.f}
    };
    cv.fillPolyVGrad(roofSnow, yPeak - 14.f, yRoofBase + 15.f, snowRoof, snowShade);

    // Warm golden lit windows + selective hero marks for live hearth flicker!
    auto drawWin = [&](float wx, float wy, float ww, float wh, bool arched, bool addMark) {
        cv.glow(wx + ww * 0.5f, wy + wh * 0.5f, ww * 1.45f, wh * 1.35f, hexC(0xFFAF42), 0.34f);
        if (arched) {
            std::vector<Pt> wp = {{wx, wy + wh}, {wx, wy + ww * 0.5f}, {wx + ww * 0.5f, wy}, {wx + ww, wy + ww * 0.5f}, {wx + ww, wy + wh}};
            cv.fillPolyVGrad(wp, wy, wy + wh, hexC(0xFFF0BE), hexC(0xF59F36));
        } else {
            std::vector<Pt> wp = {{wx, wy}, {wx + ww, wy}, {wx + ww, wy + wh}, {wx, wy + wh}};
            cv.fillPolyVGrad(wp, wy, wy + wh, hexC(0xFFF0BE), hexC(0xF59F36));
        }
        cv.line(wx + ww * 0.5f, wy, wx + ww * 0.5f, wy + wh, hexC(0x1A1E2B), 2.0f);
        cv.line(wx, wy + wh * 0.52f, wx + ww, wy + wh * 0.52f, hexC(0x1A1E2B), 2.0f);
        cv.fillRoundRect(wx - 3.f, wy + wh - 1.f, ww + 6.f, 4.5f, 2.f, hexC(0xD8EAFA, 0.9f));
        if (addMark) {
            gMarks.push_back({"hearth", (wx + ww * 0.5f) / W, (wy + wh * 0.5f) / H, "#FFB85C", 0.7f + 0.7f * hashf(seed + (int)wx, 29)});
        }
    };

    // Attic gable window
    float aw = std::max(14.f, w * 0.18f), ah = std::max(18.f, roofH * 0.28f);
    drawWin(cx - aw * 0.5f, yPeak + roofH * 0.44f, aw, ah, true, false);

    // Upper & lower rows of chalet windows
    int cols = w > 170.f ? 3 : 2;
    float ww = std::max(14.f, (w - 32.f) / (cols * 1.75f));
    float wh = std::max(20.f, wallH * 0.28f);
    float gap = (w - 28.f - cols * ww) / std::max(1, cols - 1);
    for (int row = 0; row < 2; ++row) {
        float wy = yRoofBase + (row == 0 ? wallH * 0.11f : wallH * 0.56f);
        for (int c = 0; c < cols; ++c) {
            if (hashf(seed * 17 + row * 7 + c, 41) < 0.18f) continue;
            float wx = x + 14.f + c * (ww + gap);
            drawWin(wx, wy, ww, wh, false, (heroMark && row == 1 && c == 1));
        }
    }
}

static void makeVillageMid(Engine& eng, const std::wstring& dir) {
    const int W = 3840, H = 720;
    Canvas cv(eng, W, H, 2);
    gMarks.clear();

    const float base = 668.f; // snow shoreline baseline (leaving ~52px at bottom for sculpted foreground snow drifts)

    // ---- Background pine forest silhouettes along left and right ridges
    for (int i = 0; i < 65; ++i) {
        float fx = hashf(i, 101);
        if (fx > 0.34f && fx < 0.66f) continue; // keep center lakefront open
        float tx = fx * W;
        float th = 120.f + hashf(i, 102) * 180.f;
        float tw = th * (0.42f + 0.12f * hashf(i, 103));
        drawSpruce(cv, tx, base + 12.f, th, tw, hexC(0x0B1E32), hexC(0x88AFD4, 0.42f), false, i + 10);
    }

    // ---- LEFT RIDGE: Alpine Gothic Chapel (x = 520, ~0.135)
    {
        float cx = 540.f, bw = 160.f, bh = 210.f, spireH = 290.f;
        float yWall = base - bh;
        // Nave & tower
        cv.fillPolyVGrad({{cx - bw * 0.55f, base}, {cx - bw * 0.55f, yWall + 55.f}, {cx + bw * 0.85f, yWall + 55.f}, {cx + bw * 0.85f, base}}, yWall, base, hexC(0x162942), hexC(0x0B1728));
        // Nave pitched snow roof
        cv.fillPoly({{cx - bw * 0.62f, yWall + 60.f}, {cx + bw * 0.15f, yWall - 12.f}, {cx + bw * 0.92f, yWall + 60.f}}, hexC(0x0E1D31));
        cv.fillPolyVGrad({{cx - bw * 0.64f, yWall + 56.f}, {cx + bw * 0.15f, yWall - 18.f}, {cx + bw * 0.94f, yWall + 56.f}, {cx + bw * 0.15f, yWall - 6.f}}, yWall - 18.f, yWall + 56.f, hexC(0xE2F0FD), hexC(0x9ABBD9));
        // Tall Bell Tower
        cv.fillPolyVGrad({{cx - 48, base}, {cx - 48, yWall - 85}, {cx + 48, yWall - 85}, {cx + 48, base}}, yWall - 85, base, hexC(0x182C46), hexC(0x0B1728));
        // Slender needle spire + snow glaze + golden cross finial
        float apexY = yWall - 85 - spireH;
        cv.fillPolyVGrad({{cx - 56, yWall - 80}, {cx, apexY}, {cx + 56, yWall - 80}}, apexY, yWall - 80, hexC(0x1A2F4B), hexC(0x0C192C));
        cv.fillPolyVGrad({{cx, apexY}, {cx + 56, yWall - 80}, {cx + 12, yWall - 82}}, apexY, yWall - 80, hexC(0xD8ECFA, 0.72f), hexC(0x88B0D4, 0.25f));
        cv.line(cx, apexY - 38.f, cx, apexY + 4.f, hexC(0xF6D78E), 3.4f);
        cv.line(cx - 12.f, apexY - 24.f, cx + 12.f, apexY - 24.f, hexC(0xF6D78E), 3.0f);
        cv.glow(cx, apexY - 24.f, 22.f, 22.f, hexC(0xFFE5A0), 0.55f);
        gMarks.push_back({"star", cx / W, (apexY - 24.f) / H, "#FFE49E", 1.1f});
        // Illuminated rose window & tall arched stained-glass windows
        cv.glow(cx, yWall - 18.f, 36, 36, hexC(0xFFBE58), 0.50f);
        cv.fillEllipse(cx, yWall - 18.f, 18.f, 18.f, hexC(0xFFEBA8));
        cv.strokeEllipse(cx, yWall - 18.f, 18.f, 18.f, hexC(0x0E1B2D), 2.5f);
        cv.line(cx - 18, yWall - 18, cx + 18, yWall - 18, hexC(0x0E1B2D), 2.f);
        cv.line(cx, yWall - 36, cx, yWall, hexC(0x0E1B2D), 2.f);
        gMarks.push_back({"hearth", cx / W, (yWall - 18.f) / H, "#FFC86E", 0.9f});
        for (int k = 0; k < 3; ++k) {
            float wx = cx + 52.f + k * 28.f, wy = yWall + 82.f;
            cv.glow(wx + 7, wy + 22, 22, 30, hexC(0xFFAE42), 0.40f);
            cv.fillPolyVGrad({{wx, wy + 44}, {wx, wy + 12}, {wx + 7, wy}, {wx + 14, wy + 12}, {wx + 14, wy + 44}}, wy, wy + 44, hexC(0xFFF0B8), hexC(0xF09830));
        }
        // Warm arched chapel door
        cv.glow(cx, base - 30.f, 38, 32, hexC(0xFFAD40), 0.45f);
        cv.fillPolyVGrad({{cx - 18, base}, {cx - 18, base - 42}, {cx, base - 62}, {cx + 18, base - 42}, {cx + 18, base}}, base - 62, base, hexC(0xFFE7A2), hexC(0xE88D2A));
    }

    // ---- LEFT VILLAGE CHALETS (base serene snow — decorations build progressively across deco_stage1..4!)
    for (int i = 0; i < 6; ++i) {
        const auto& c = kChalets[i];
        drawChalet(cv, c.x, c.baseY, c.w, c.h, c.seed, W, H, c.heroMark);
    }
    {
        // Stone arched bridge spanning x = 1510 .. 2330, low & elegant
        float bx0 = 1510.f, bx1 = 2330.f, topY = base - 58.f;
        cv.fillPolyVGrad({{bx0, base + 12}, {bx0 + 60, topY}, {bx1 - 60, topY}, {bx1, base + 12}}, topY, base + 12, hexC(0x162942), hexC(0x0B1626));
        cv.fillRoundRect(bx0 + 50, topY - 8.f, bx1 - bx0 - 100, 10.f, 4.f, hexC(0xD8EBFA, 0.92f));
        for (int a = 0; a < 3; ++a) {
            float acx = bx0 + 180.f + a * 230.f;
            cv.fillEllipse(acx, base + 8.f, 78.f, 44.f, hexC(0x071222));
        }
        // 5 warm Victorian gas lamps along the bridge
        for (int l = 0; l < 5; ++l) {
            float lx = bx0 + 115.f + l * 147.5f;
            float ly = topY - 42.f;
            cv.line(lx, topY - 4.f, lx, ly + 8.f, hexC(0x0D192A), 3.2f);
            cv.fillRoundRect(lx - 6.f, ly, 12.f, 14.f, 3.f, hexC(0xFFEAB0));
            cv.fillPoly({{lx - 9.f, ly + 1.f}, {lx, ly - 8.f}, {lx + 9.f, ly + 1.f}}, hexC(0x0D192A));
            cv.glow(lx, ly + 6.f, 34.f, 34.f, hexC(0xFFC464), 0.58f);
            if (l % 2 == 0) gMarks.push_back({"lamp", lx / W, (ly + 6.f) / H, "#FFCA6E", 0.6f + 0.3f * l});
        }
    }

    // ---- RIGHT VILLAGE SQUARE CHALETS
    for (int i = 6; i < 11; ++i) {
        const auto& c = kChalets[i];
        drawChalet(cv, c.x, c.baseY, c.w, c.h, c.seed, W, H, c.heroMark);
    }

    // Stately Alpine Clocktower Hall (x = 3405)
    {
        float cx = 3405.f, tw = 112.f, th = 355.f;
        float yTop = base - th;
        cv.fillPolyVGrad({{cx - tw * 0.5f, base}, {cx - tw * 0.5f, yTop + 95}, {cx + tw * 0.5f, yTop + 95}, {cx + tw * 0.5f, base}}, yTop, base, hexC(0x182C47), hexC(0x0B1626));
        cv.fillPolyVGrad({{cx - tw * 0.62f, yTop + 100}, {cx, yTop}, {cx + tw * 0.62f, yTop + 100}}, yTop, yTop + 100, hexC(0x13263E), hexC(0x0B182A));
        cv.fillPolyVGrad({{cx, yTop}, {cx - tw * 0.62f, yTop + 100}, {cx - tw * 0.14f, yTop + 96}}, yTop, yTop + 100, hexC(0xDFF0FC, 0.78f), hexC(0x90B4D8, 0.25f));
        float dy = yTop + 152.f;
        cv.glow(cx, dy, 46, 46, hexC(0xFFD27A), 0.55f);
        cv.fillEllipse(cx, dy, 26.f, 26.f, hexC(0xFFF2C8));
        cv.strokeEllipse(cx, dy, 26.f, 26.f, hexC(0xC9963A), 3.6f);
        cv.line(cx, dy, cx - 5.f, dy - 16.f, hexC(0x162235), 2.8f);
        cv.line(cx, dy, cx - 10.f, dy - 9.f, hexC(0x162235), 3.2f);
        gMarks.push_back({"lamp", cx / W, dy / H, "#FFD682", 0.8f});
    }

    // ---- THE GRAND TOWN SQUARE CHRISTMAS TREE (base snowy evergreen — garlands, baubles, topper & gifts bloom across deco_stage1..4!)
    {
        float tx = 2945.f, th = 435.f, tw = 248.f;
        cv.fillRect(tx - 16.f, base - 42.f, 32.f, 48.f, hexC(0x1C1414));
        int tiers = 7;
        for (int i = 0; i < tiers; ++i) {
            float t0 = (float)i / tiers;
            float t1 = (float)(i + 1) / tiers;
            float ty = base - 34.f - (th - 34.f) * t1;
            float by = base - 24.f - (th - 65.f) * t0;
            float hw = tw * 0.5f * (1.f - t0 * 0.76f);
            std::vector<Pt> bough = {
                {tx, ty - 8.f},
                {tx + hw * 0.62f, ty + (by - ty) * 0.55f},
                {tx + hw, by},
                {tx + hw * 0.58f, by - 6.f},
                {tx + hw * 0.28f, by + 5.f},
                {tx, by - 2.f},
                {tx - hw * 0.28f, by + 5.f},
                {tx - hw * 0.58f, by - 6.f},
                {tx - hw, by},
                {tx - hw * 0.62f, ty + (by - ty) * 0.55f}
            };
            cv.fillPolyVGrad(bough, ty, by, hexC(0x143832), hexC(0x0A1F21));
            std::vector<Pt> snowTips = {
                {tx, ty - 8.f}, {tx + hw * 0.64f, ty + (by - ty) * 0.52f}, {tx + hw * 0.96f, by - 4.f},
                {tx + hw * 0.62f, ty + (by - ty) * 0.64f}, {tx, ty + 10.f},
                {tx - hw * 0.62f, ty + (by - ty) * 0.64f}, {tx - hw * 0.96f, by - 4.f}, {tx - hw * 0.64f, ty + (by - ty) * 0.52f}
            };
            cv.fillPoly(snowTips, hexC(0xDCEEFD, 0.58f));
        }
        // Subtle base warm sparkle marks (awakened progressively by deco1/deco2 in theme.json!)
        gMarks.push_back({"treestar", tx / W, (base - th - 16.f) / H, "#FFE9A8", 1.8f});
        gMarks.push_back({"tree", (tx - 58.f) / W, (base - 95.f) / H,  "#FF4458", 1.5f});
        gMarks.push_back({"tree", (tx + 46.f) / W, (base - 155.f) / H, "#FFE498", 1.9f});
        gMarks.push_back({"tree", (tx - 34.f) / W, (base - 235.f) / H, "#48F0C4", 1.7f});
    }

    // ---- Midground snow-dusted spruces tucked around the village (plain snowy base — fairy lights & baubles bloom in deco_stage1..4!)
    for (int i = 0; i < 12; ++i) {
        float h = 115.f + hashf(i, 211) * 95.f;
        drawSpruce(cv, kSpruceXs[i], base + 14.f, h, h * 0.46f, hexC(0x0D2634), hexC(0xCEE5F8, 0.72f), false, 50 + i);
    }

    // ---- Sculpted moonlit snow shoreline & rolling drifts across the full base
    std::vector<Pt> driftPts = {{0, base - 6}};
    for (int i = 1; i < 24; ++i) {
        float ux = (float)i / 24.f;
        float dy = std::sin(ux * 14.f) * 10.f + (hashf(i, 303) - 0.5f) * 14.f;
        driftPts.push_back({ux * W, base + dy});
    }
    driftPts.push_back({(float)W, base - 4});
    auto smoothDrift = catmullRom(driftPts, 10, false);
    smoothDrift.push_back({(float)W, (float)H});
    smoothDrift.push_back({0, (float)H});
    cv.fillPolyVGrad(smoothDrift, base - 18, (float)H, hexC(0xDCEEFD), hexC(0x4F749B));
    // Soft moonlit water edge rim at very bottom
    cv.fillRect(0, H - 10.f, (float)W, 10.f, hexC(0x0A1828, 0.55f));

    cv.save(outPath(dir, L"village_mid.png"));
    std::printf("  wrote village_mid.png (%dx%d), %zu marks\n", W, H, gMarks.size());
}

// ============================================================================================================
//  6. FOREGROUND SNOW-LADEN EVERGREEN PINES (left & right framing, gentle breeze sway)
// ============================================================================================================
static void makeForegroundPine(Engine& eng, const std::wstring& dir, const wchar_t* name, bool flipRight, int seed) {
    const int W = 960, H = 1240;
    Canvas cv(eng, W, H, 2);

    // Lush, natural Alpine Norway Spruce: dense dark conical core + sweeping diagonal overlapping boughs + organic feathery tips + snow mounds!
    auto drawOrganicPine = [&](float bx, float baseY, float h, float maxW, float lean, int s) {
        RGBA deepPine = hexC(0x05111B), midPine = hexC(0x0A1F2B), rimPine = hexC(0x133240);
        RGBA snowHi = hexC(0xE8F4FE, 0.90f), snowMid = hexC(0xB4D3EE, 0.72f), snowLo = hexC(0x6E98BE, 0.35f);

        // 1. Solid inner evergreen core (gives dense natural forest volume with zero ladder gaps!)
        std::vector<Pt> coreL, coreR;
        for (int i = 0; i <= 18; ++i) {
            float u = (float)i / 18.f;
            float cx = bx + lean * h * 0.08f * u * u;
            float cy = baseY - h * 0.96f * u;
            float hw = maxW * 0.30f * std::pow(1.f - u * 0.95f, 0.95f) * (0.90f + 0.16f * hashf(i + s, 7));
            coreL.push_back({cx - hw, cy});
            coreR.push_back({cx + hw, cy});
        }
        std::reverse(coreR.begin(), coreR.end());
        coreL.insert(coreL.end(), coreR.begin(), coreR.end());
        cv.fillPoly(coreL, deepPine);

        // 2. Overlapping sweeping downward-angled conifer boughs from bottom up to spire
        const int tiers = 16;
        for (int lv = 0; lv < tiers; ++lv) {
            float u = (float)lv / (tiers - 1); // 0 bottom .. 1 crown
            float cy = baseY - h * (0.04f + 0.91f * u);
            float cx = bx + lean * h * 0.08f * u * u;
            float reach = maxW * 0.50f * std::pow(1.f - u * 0.90f, 0.88f) * (0.88f + 0.20f * hashf(lv * 7 + s, 3));
            float boughDrop = reach * (0.48f - 0.14f * u) + 18.f;

            // Asymmetric left & right drooping bough masses (curved swooping spruce arms with jagged needle undersides!)
            for (int side : {-1, 1}) {
                float rL = reach * (0.86f + 0.24f * hashf(lv * 13 + side + s, 11));
                float dr = boughDrop * (0.88f + 0.22f * hashf(lv * 17 + side + s, 13));
                float tx = cx + side * rL;
                float ty = cy + dr;

                // Sweeping curved upper contour (concave ski-slope spruce bough!)
                Pt p0 = {cx, cy - dr * 0.32f};
                Pt p1 = {cx + side * rL * 0.46f, cy + dr * 0.38f};
                Pt p2 = {tx, ty};

                // Build lush irregular feathery bough polygon
                std::vector<Pt> poly;
                for (int k = 0; k <= 8; ++k) {
                    float f = (float)k / 8.f;
                    float fx = (1 - f) * (1 - f) * p0.x + 2 * (1 - f) * f * p1.x + f * f * p2.x;
                    float fy = (1 - f) * (1 - f) * p0.y + 2 * (1 - f) * f * p1.y + f * f * p2.y;
                    poly.push_back({fx, fy});
                }
                // Shaggy irregular drooping needle fringe along underside back toward trunk
                int teeth = std::max(4, (int)(rL / 26.f));
                for (int k = teeth; k >= 1; --k) {
                    float f = (float)k / (teeth + 0.4f);
                    float fx = (1 - f) * (1 - f) * p0.x + 2 * (1 - f) * f * p1.x + f * f * p2.x;
                    float fy = (1 - f) * (1 - f) * p0.y + 2 * (1 - f) * f * p1.y + f * f * p2.y;
                    float thick = (32.f + 36.f * (1.f - u)) * (0.45f + 0.55f * (1.f - f * 0.65f));
                    float jag = (0.72f + 0.52f * hashf(lv * 37 + k * 9 + side + s, 21));
                    poly.push_back({fx + side * 6.f, fy + thick * jag});
                    poly.push_back({fx - side * (rL / (teeth * 2.1f)), fy + thick * 0.52f});
                }
                poly.push_back({cx, cy + dr * 0.65f});
                cv.fillPolyVGrad(poly, cy - dr * 0.35f, cy + dr + 45.f, (lv % 2 == 0) ? rimPine : midPine, deepPine);

                // Soft billowing moonlit snow pillow hugging the concave upper curve of the bough
                std::vector<Pt> sTop, sBot;
                for (int k = 0; k <= 10; ++k) {
                    float f = (float)k / 10.f;
                    float fx = (1 - f) * (1 - f) * p0.x + 2 * (1 - f) * f * p1.x + f * f * p2.x;
                    float fy = (1 - f) * (1 - f) * p0.y + 2 * (1 - f) * f * p1.y + f * f * p2.y;
                    float envS = std::sin(f * PI * 0.94f);
                    float st = (14.f + 16.f * (1.f - u)) * envS * (0.70f + 0.42f * hashf(lv * 23 + k + side + s, 31));
                    sTop.push_back({fx, fy - st * 0.72f});
                    sBot.push_back({fx, fy + st * 0.58f});
                }
                std::reverse(sBot.begin(), sBot.end());
                sTop.insert(sTop.end(), sBot.begin(), sBot.end());
                cv.fillPolyVGrad(sTop, cy - dr * 0.4f, ty + 16.f, snowHi, snowLo);

                // (Base foreground pine stays serene snowy evergreen — progressive fairy lights, garlands & colourful baubles are layered in pines_deco1/2!)
            }

            // Center-front overlapping bough cluster (gives lush 3D roundness across the trunk!)
            float cw = reach * 0.42f, cd = boughDrop * 0.65f;
            std::vector<Pt> midBough = {
                {cx, cy - cd * 0.25f}, {cx + cw * 0.55f, cy + cd * 0.35f}, {cx + cw * 0.85f, cy + cd * 0.82f},
                {cx + cw * 0.35f, cy + cd * 0.70f}, {cx, cy + cd * 1.05f}, {cx - cw * 0.35f, cy + cd * 0.70f},
                {cx - cw * 0.85f, cy + cd * 0.82f}, {cx - cw * 0.55f, cy + cd * 0.35f}
            };
            cv.fillPolyVGrad(midBough, cy - cd * 0.25f, cy + cd * 1.05f, midPine, deepPine);
            std::vector<Pt> midSnow = {
                {cx, cy - cd * 0.25f}, {cx + cw * 0.52f, cy + cd * 0.30f}, {cx + cw * 0.72f, cy + cd * 0.65f},
                {cx + cw * 0.22f, cy + cd * 0.34f}, {cx, cy + cd * 0.22f}, {cx - cw * 0.22f, cy + cd * 0.34f},
                {cx - cw * 0.72f, cy + cd * 0.65f}, {cx - cw * 0.52f, cy + cd * 0.30f}
            };
            cv.fillPolyVGrad(midSnow, cy - cd * 0.25f, cy + cd * 0.65f, snowMid, snowLo);
        }
        // Tapered snow-capped spruce spire tip
        float topX = bx + lean * h * 0.08f, topY = baseY - h * 0.99f;
        cv.fillPoly({{topX, topY}, {topX + 20.f, topY + 72.f}, {topX, topY + 62.f}, {topX - 20.f, topY + 72.f}}, midPine);
        cv.fillPoly({{topX, topY}, {topX + 12.f, topY + 42.f}, {topX, topY + 30.f}, {topX - 12.f, topY + 42.f}}, snowHi);
    };

    float sgn = flipRight ? -1.f : 1.f;
    // Companion snow pine tucked behind + towering hero evergreen in front
    drawOrganicPine(W * 0.5f + sgn * 195.f, H + 20.f, 790.f, 460.f, sgn * 0.10f, seed + 50);
    drawOrganicPine(W * 0.5f - sgn * 30.f,  H + 20.f, 1140.f, 640.f, sgn * 0.05f, seed);

    cv.save(outPath(dir, name));
    std::printf("  wrote %ls (%dx%d)\n", name, W, H);
}

// ============================================================================================================
//  7. SANTA'S SLEIGH & 4 GALLOPING REINDEER FOR SKY BANNER (1120 x 280, nose RIGHT, tail at left-middle!)
// ============================================================================================================
static void drawReindeer(Canvas& cv, float ox, float oy, float sc, bool rudolph, float stridePhase) {
    auto T = [&](float x, float y) -> Pt { return {ox + x * sc, oy + y * sc}; };
    RGBA coat1 = hexC(0x7D4F30), coat2 = hexC(0x4A2B18), belly = hexC(0xC69C72), gold = hexC(0xF6D38B);
    RGBA antlerC = hexC(0xD8B480);

    // Back legs (galloping stretch)
    float s1 = std::sin(stridePhase) * 14.f;
    std::vector<Pt> hindLeg = {T(-38, 12), T(-58, 34 + s1 * 0.4f), T(-84, 52 + s1 * 0.6f), T(-78, 57 + s1 * 0.6f), T(-50, 40), T(-26, 18)};
    cv.fillPoly(hindLeg, coat2);
    std::vector<Pt> hindLeg2 = {T(-28, 14), T(-44, 38 - s1 * 0.3f), T(-66, 58 - s1 * 0.4f), T(-58, 61 - s1 * 0.4f), T(-36, 42), T(-18, 18)};
    cv.fillPoly(hindLeg2, coat1);

    // Front legs (leaping forward!)
    std::vector<Pt> frontLeg = {T(22, 10), T(48, 22 - s1 * 0.4f), T(72, 34 - s1 * 0.5f), T(68, 41 - s1 * 0.5f), T(42, 30), T(16, 18)};
    cv.fillPoly(frontLeg, coat2);
    std::vector<Pt> frontLeg2 = {T(28, 8), T(54, 14 + s1 * 0.4f), T(80, 20 + s1 * 0.5f), T(76, 27 + s1 * 0.5f), T(48, 22), T(22, 16)};
    cv.fillPoly(frontLeg2, coat1);

    // Sculpted leaping torso + arched neck + tail
    std::vector<Pt> bodyPts = catmullRom({
        T(-44, -4), T(-24, -14), T(8, -14), T(30, -24), T(44, -46), T(56, -54),
        T(76, -48), T(78, -38), T(60, -34), T(48, -16), T(36, 10), T(12, 18), T(-22, 18), T(-46, 10)
    }, 8, true);
    cv.fillPolyVGrad(bodyPts, oy - 56 * sc, oy + 22 * sc, coat1, coat2);
    // Warm cream chest/belly highlight + white bob tail
    cv.fillPoly(catmullRom({T(-14, 15), T(18, 14), T(34, 4), T(28, 14), T(4, 18)}, 6, true), belly);
    cv.fillEllipse(T(-47, -2).x, T(-47, -2).y, 6.f * sc, 4.f * sc, hexC(0xF5EFE2));
    // Ear
    cv.fillPoly({T(48, -50), T(38, -62), T(54, -56)}, coat1);

    // Branching noble antlers (warm gold-ivory so they read crisply against midnight sky!)
    std::vector<Pt> antMain = {T(52, -52), T(48, -74), T(38, -94), T(24, -104)};
    cv.strokePoly(antMain, antlerC, 3.0f * sc);
    cv.line(T(48, -74).x, T(48, -74).y, T(62, -88).x, T(62, -88).y, antlerC, 2.4f * sc);
    cv.line(T(42, -84).x, T(42, -84).y, T(54, -98).x, T(54, -98).y, antlerC, 2.0f * sc);
    cv.line(T(38, -94).x, T(38, -94).y, T(38, -108).x, T(38, -108).y, antlerC, 1.8f * sc);

    // Crimson & gold festive harness collar + bell
    cv.line(T(26, -14).x, T(26, -14).y, T(44, 6).x, T(44, 6).y, hexC(0xD62839), 5.2f * sc);
    cv.line(T(26, -14).x, T(26, -14).y, T(44, 6).x, T(44, 6).y, gold, 1.8f * sc);
    cv.fillEllipse(T(44, 8).x, T(44, 8).y, 4.2f * sc, 4.2f * sc, gold);
    // Eye
    cv.fillEllipse(T(61, -46).x, T(61, -46).y, 2.2f * sc, 2.2f * sc, hexC(0x160C08));

    // Rudolph's legendary glowing ruby nose!
    if (rudolph) {
        Pt nose = T(78, -42);
        cv.glow(nose.x, nose.y, 28.f * sc, 28.f * sc, hexC(0xFF2B3D), 0.92f);
        cv.glow(nose.x, nose.y, 12.f * sc, 12.f * sc, hexC(0xFF8C94), 0.95f);
        cv.fillEllipse(nose.x, nose.y, 4.6f * sc, 4.6f * sc, hexC(0xFF3A4C));
    }
}

static void makeSleighBanner(Engine& eng, const std::wstring& dir) {
    const int W = 1120, H = 280;
    Canvas cv(eng, W, H, 2);

    // Subtle golden stardust aura under the sleigh & team
    cv.glow(220, 175, 190, 42, hexC(0xF6D38B), 0.24f);
    cv.glow(720, 145, 340, 52, hexC(0xFFE09E), 0.18f);

    // ---- SANTA'S ORNATE VICTORIAN SLEIGH (rear tip at x = 6, y = 140 where tow lines tie on!)
    RGBA crimson1 = hexC(0xE02A3D), crimson2 = hexC(0x8A1121);
    RGBA gold1 = hexC(0xFFE39E), gold2 = hexC(0xC9902E);

    // Golden curled sleigh runner
    std::vector<Pt> runner = catmullRom({
        {14, 148}, {32, 196}, {64, 212}, {150, 216}, {265, 214}, {345, 206}, {382, 186}, {396, 162}, {384, 150}, {366, 158}
    }, 10, false);
    cv.strokePoly(runner, gold2, 8.f);
    cv.strokePoly(runner, gold1, 4.f);
    // Struts connecting sleigh hull to runner
    cv.line(96, 186, 92, 214, gold1, 5.f);
    cv.line(210, 186, 210, 214, gold1, 5.f);
    cv.line(302, 180, 306, 208, gold1, 5.f);

    // Gift sack & wrapped presents peeking out of the back of the sleigh
    cv.fillEllipse(128, 122, 54, 42, hexC(0x7D4224));
    cv.fillEllipse(122, 114, 44, 32, hexC(0x9C5932));
    // Wrapped festive gift boxes
    cv.fillRoundRect(92, 74, 34, 34, 3, hexC(0x2B9E8F));
    cv.line(109, 74, 109, 108, gold1, 4.f); cv.line(92, 91, 126, 91, gold1, 4.f);
    cv.fillRoundRect(132, 68, 30, 38, 3, hexC(0xF6D38B));
    cv.line(147, 68, 147, 106, crimson1, 4.f); cv.line(132, 87, 162, 87, crimson1, 4.f);
    cv.fillRoundRect(156, 82, 28, 28, 3, hexC(0xC83044));
    cv.line(170, 82, 170, 110, gold1, 3.5f);

    // Santa Claus seated proudly in the sleigh
    cv.fillEllipse(216, 118, 34, 36, crimson1);                                  // velvet coat torso
    cv.fillRoundRect(198, 122, 42, 10, 4, hexC(0x181214));                       // belt
    cv.fillRoundRect(222, 120, 12, 14, 2, gold1);                                // gold buckle
    cv.fillEllipse(226, 76, 18, 18, hexC(0xFCD6BD));                             // face
    // Snowy beard & mustache
    cv.fillPoly(catmullRom({{216, 82}, {238, 80}, {252, 92}, {244, 112}, {226, 116}, {214, 102}}, 8, true), hexC(0xFAF6EE));
    // Classic curved Santa cap + snowy fur brim & pom-pom
    cv.fillPoly(catmullRom({{208, 66}, {222, 46}, {240, 56}, {236, 70}}, 8, true), crimson1);
    cv.fillPoly(catmullRom({{212, 54}, {190, 56}, {176, 72}, {196, 68}, {214, 64}}, 8, true), crimson1);
    cv.fillEllipse(174, 74, 8, 8, hexC(0xFAF6EE));
    cv.fillRoundRect(204, 62, 38, 11, 5, hexC(0xFAF6EE));
    // Raised arm holding golden reins
    cv.line(232, 108, 272, 118, crimson1, 14.f);
    cv.fillEllipse(276, 119, 8.f, 7.f, hexC(0xFAF6EE));

    // Main curved crimson sleigh hull with ornate gold scroll trim
    std::vector<Pt> hull = catmullRom({
        {6, 140}, {24, 114}, {52, 110}, {74, 134}, {132, 146}, {215, 148},
        {272, 142}, {314, 120}, {348, 112}, {356, 126}, {338, 162}, {304, 186},
        {210, 192}, {98, 190}, {46, 174}, {16, 156}
    }, 10, true);
    cv.fillPolyVGrad(hull, 110, 194, crimson1, crimson2);
    // Gold filigree upper trim + decorative side swirl
    std::vector<Pt> trim = catmullRom({{8, 140}, {26, 114}, {54, 112}, {76, 136}, {136, 148}, {216, 150}, {274, 144}, {316, 122}, {350, 114}}, 10, false);
    cv.strokePoly(trim, gold1, 5.0f);
    std::vector<Pt> swirl = catmullRom({{82, 168}, {140, 176}, {204, 168}, {268, 174}, {312, 154}}, 10, false);
    cv.strokePoly(swirl, gold1, 3.2f);
    // Tiny lantern mounted on sleigh prow
    cv.glow(352, 112, 24, 24, hexC(0xFFE088), 0.72f);
    cv.fillEllipse(352, 112, 5.f, 6.f, hexC(0xFFF6CF));

    // ---- GOLDEN REINS sweeping gracefully from Santa's hand to the 4 soaring reindeer
    cv.strokePoly(catmullRom({{276, 119}, {410, 148}, {550, 150}, {730, 142}, {950, 124}}, 10), hexC(0xF6D38B, 0.85f), 2.4f);
    cv.strokePoly(catmullRom({{276, 121}, {420, 164}, {600, 160}, {800, 148}, {1018, 116}}, 10), hexC(0xF6D38B, 0.72f), 2.0f);

    // ---- 4 GALLOPING REINDEER (staggered pairs climbing gently toward the right)
    drawReindeer(cv, 515.f, 156.f, 0.90f, false, 0.4f);
    drawReindeer(cv, 625.f, 172.f, 0.96f, false, 1.9f);
    drawReindeer(cv, 795.f, 146.f, 0.92f, false, 0.9f);
    drawReindeer(cv, 965.f, 134.f, 1.04f, true,  2.5f); // Rudolph leading!

    cv.save(outPath(dir, L"sleigh_banner.png"));
    std::printf("  wrote sleigh_banner.png (%dx%d)\n", W, H);
}

// ============================================================================================================
//  8. SANTA MAP ICON (360 x 140 — crisp luminous sleigh+reindeer facing LEFT for East->West world tour!)
// ============================================================================================================
static void makeSantaMap(Engine& eng, const std::wstring& dir) {
    const int W = 360, H = 140;
    Canvas cv(eng, W, H, 2);
    // Warm golden magic halo behind the icon so it pops over dark ocean & lit countries alike
    cv.glow(180, 74, 155, 52, hexC(0xFFE094), 0.34f);

    RGBA gold = hexC(0xFFE8A4), gold2 = hexC(0xD49B3E), crimson = hexC(0xE82E42), ivory = hexC(0xFFF9EC);

    // Sleigh (right side, facing LEFT)
    std::vector<Pt> runner = catmullRom({{334, 88}, {300, 110}, {240, 110}, {204, 102}, {190, 88}, {198, 82}}, 8);
    cv.strokePoly(runner, gold, 6.5f);
    cv.line(234, 92, 232, 108, gold, 4.f);
    cv.line(292, 92, 294, 108, gold, 4.f);
    std::vector<Pt> hull = catmullRom({{338, 72}, {314, 58}, {290, 74}, {244, 76}, {214, 64}, {204, 72}, {218, 94}, {304, 96}, {332, 84}}, 8, true);
    // Santa silhouette & gift sack (seated snugly inside sleigh hull with zero gap!)
    cv.fillEllipse(298, 66, 22, 18, gold2);
    cv.fillEllipse(256, 66, 17, 19, crimson);
    cv.fillEllipse(252, 46, 10, 10, ivory);
    cv.fillPoly({{242, 40}, {258, 25}, {272, 40}}, crimson);
    cv.fillEllipse(274, 40, 5.f, 5.f, ivory);
    // Main crimson sleigh hull drawn in front of Santa's lower torso so he sits INSIDE the sleigh!
    cv.fillPoly(hull, crimson);
    cv.strokePoly(hull, gold, 3.2f, true);

    // Golden reins leading left to the reindeer pair
    cv.strokePoly(catmullRom({{236, 56}, {180, 74}, {118, 70}, {68, 60}}, 8), gold, 3.0f);

    // Two stylized luminous soaring reindeer facing LEFT
    auto miniDeer = [&](float cx, float cy, float sc, bool rudolph) {
        auto P = [&](float dx, float dy) -> Pt { return {cx - dx * sc, cy + dy * sc}; }; // mirrored to face LEFT!
        cv.fillPoly(catmullRom({P(-26, 2), P(-8, -10), P(16, -12), P(28, -28), P(44, -22), P(42, -14), P(26, -6), P(16, 12), P(-16, 12)}, 6, true), gold);
        cv.line(P(14, 8).x, P(14, 8).y, P(36, 22).x, P(36, 22).y, gold, 5.f * sc);
        cv.line(P(-16, 8).x, P(-16, 8).y, P(-36, 26).x, P(-36, 26).y, gold, 5.f * sc);
        // Antler
        cv.line(P(26, -24).x, P(26, -24).y, P(16, -44).x, P(16, -44).y, ivory, 3.2f * sc);
        cv.line(P(21, -34).x, P(21, -34).y, P(30, -44).x, P(30, -44).y, ivory, 2.5f * sc);
        // Crimson collar
        cv.line(P(14, -8).x, P(14, -8).y, P(24, 6).x, P(24, 6).y, crimson, 4.5f * sc);
        if (rudolph) {
            Pt n = P(45, -18);
            cv.glow(n.x, n.y, 26.f, 26.f, hexC(0xFF283C), 0.98f);
            cv.fillEllipse(n.x, n.y, 6.f, 6.f, hexC(0xFF4254));
            cv.fillEllipse(n.x, n.y, 2.8f, 2.8f, hexC(0xFFFFFF));
        }
    };
    miniDeer(142.f, 76.f, 0.90f, false);
    miniDeer(68.f,  66.f, 1.00f, true);

    cv.save(outPath(dir, L"santa_map.png"));
    std::printf("  wrote santa_map.png (%dx%d)\n", W, H);
}

// ============================================================================================================
//  9. WRAPPED CHRISTMAS GIFT DROP ICON (160 x 160 — jewel-like crimson & gold present!)
// ============================================================================================================
static void makeGiftBox(Engine& eng, const std::wstring& dir) {
    const int S = 160;
    Canvas cv(eng, S, S, 2);
    float cx = 80.f, cy = 86.f;
    cv.glow(cx, cy, 72.f, 72.f, hexC(0xFFD678), 0.62f);
    // Box body
    cv.fillRoundRect(36, 62, 88, 68, 7, hexC(0xCC2236));
    cv.fillRoundRect(36, 62, 88, 22, 6, hexC(0xE8364A)); // lid highlight
    cv.fillRoundRect(32, 54, 96, 20, 6, hexC(0xE63348)); // lid overhang
    // Champagne gold satin ribbon
    cv.fillRect(72, 54, 16, 76, hexC(0xFFE196));
    cv.fillRect(36, 86, 88, 14, hexC(0xF6D38B));
    // Sculpted bow loops on top
    cv.fillPoly(catmullRom({{80, 56}, {56, 30}, {42, 42}, {58, 56}}, 8, true), hexC(0xFFE6A3));
    cv.fillPoly(catmullRom({{80, 56}, {104, 30}, {118, 42}, {102, 56}}, 8, true), hexC(0xFFE6A3));
    cv.strokePoly(catmullRom({{80, 56}, {56, 30}, {42, 42}, {58, 56}}, 8, true), hexC(0xC98D2E), 2.2f, true);
    cv.strokePoly(catmullRom({{80, 56}, {104, 30}, {118, 42}, {102, 56}}, 8, true), hexC(0xC98D2E), 2.2f, true);
    cv.fillEllipse(80, 54, 9, 8, hexC(0xFFF3CA));
    cv.save(outPath(dir, L"gift_box.png"));
    std::printf("  wrote gift_box.png (%dx%d)\n", S, S);
}

// ============================================================================================================
//  10. 3-LAYER SEAMLESS VERTICALLY-TILING BOKEH SNOWFALL (far / mid / near)
// ============================================================================================================
static void makeSnowLayer(Engine& eng, const std::wstring& dir, const wchar_t* name, int count, float rMin, float rMax, float opMin, float opMax, int seed, bool bokeh) {
    const int W = 1920, H = 1080;
    Canvas cv(eng, W, H, 1);
    for (int i = 0; i < count; ++i) {
        float x = hashf(i, seed + 1) * W;
        float y = hashf(i, seed + 2) * H;
        float r = rMin + (rMax - rMin) * std::pow(hashf(i, seed + 3), 1.4f);
        float a = opMin + (opMax - opMin) * hashf(i, seed + 4);
        RGBA c = hashf(i, seed + 5) > 0.25f ? hexC(0xF5FAFF) : hexC(0xCDE8FF);
        // Draw wrapped at y, y - H, y + H so vertical tiling is 100% seamless!
        for (int wrap = -1; wrap <= 1; ++wrap) {
            float yy = y + wrap * H;
            if (yy < -r * 3.f || yy > H + r * 3.f) continue;
            if (bokeh) {
                cv.glow(x, yy, r * 2.1f, r * 2.1f, c, a * 0.65f);
                cv.fillEllipse(x, yy, r * 0.65f, r * 0.65f, {c.r, c.g, c.b, a * 0.35f});
            } else {
                cv.glow(x, yy, r * 1.9f, r * 1.9f, c, a * 0.75f);
                cv.fillEllipse(x, yy, r * 0.55f, r * 0.55f, {c.r, c.g, c.b, a});
            }
        }
    }
    cv.save(outPath(dir, name));
    std::printf("  wrote %ls (%dx%d, %d flakes)\n", name, W, H, count);
}

// ============================================================================================================
//  11. LUXURY EDITORIAL HOLLY & GOLD FILIGREE CREST (480 x 120)
// ============================================================================================================
static void makeHollyCrest(Engine& eng, const std::wstring& dir) {
    const int W = 480, H = 120;
    Canvas cv(eng, W, H, 2);
    float cx = 240.f, cy = 60.f;
    RGBA gold = hexC(0xF6D78E, 0.85f), goldSoft = hexC(0xF6D78E, 0.32f), pine = hexC(0x1E5E4F), pineHi = hexC(0x368C75), ruby = hexC(0xE02A3D);

    // Symmetrical tapering fine gold hairlines
    cv.fillPolyLGrad({{24, cy - 1.2f}, {162, cy - 1.5f}, {162, cy + 1.5f}, {24, cy + 1.2f}}, {24, cy}, {162, cy}, hexC(0xF6D78E, 0.0f), gold);
    cv.fillPolyLGrad({{456, cy - 1.2f}, {318, cy - 1.5f}, {318, cy + 1.5f}, {456, cy + 1.2f}}, {456, cy}, {318, cy}, hexC(0xF6D78E, 0.0f), gold);
    // Tiny diamond finials
    for (float sx : {-1.f, 1.f}) {
        float dx = cx + sx * 92.f;
        cv.fillPoly({{dx, cy - 5}, {dx + 5, cy}, {dx, cy + 5}, {dx - 5, cy}}, gold);
    }
    // Two delicate sculpted holly leaves framing 3 ruby berries
    for (float sx : {-1.f, 1.f}) {
        std::vector<Pt> leaf = {
            {cx + sx * 10, cy},
            {cx + sx * 28, cy - 22}, {cx + sx * 38, cy - 12},
            {cx + sx * 58, cy - 20}, {cx + sx * 62, cy - 6},
            {cx + sx * 76, cy},
            {cx + sx * 62, cy + 6},  {cx + sx * 58, cy + 20},
            {cx + sx * 38, cy + 12}, {cx + sx * 28, cy + 22}
        };
        cv.fillPolyVGrad(leaf, cy - 22, cy + 22, pineHi, pine);
        cv.strokePoly(leaf, gold, 1.5f, true);
        cv.line(cx + sx * 14, cy, cx + sx * 68, cy, goldSoft, 1.3f);
    }
    // 3 ruby holly berries with champagne specular glints
    cv.glow(cx, cy, 24, 24, ruby, 0.40f);
    Pt berries[3] = {{cx - 9, cy + 5}, {cx + 9, cy + 5}, {cx, cy - 7}};
    for (auto b : berries) {
        cv.fillEllipse(b.x, b.y, 8.2f, 8.2f, ruby);
        cv.strokeEllipse(b.x, b.y, 8.2f, 8.2f, hexC(0x881220), 1.2f);
        cv.fillEllipse(b.x - 2.4f, b.y - 2.4f, 2.4f, 2.4f, hexC(0xFFE8E0, 0.85f));
    }
    cv.save(outPath(dir, L"holly_crest.png"));
    std::printf("  wrote holly_crest.png (%dx%d)\n", W, H);
}

// ============================================================================================================
//  12. PROGRESSIVE VILLAGE CHRISTMAS DECORATION OVERLAYS (4 escalating stages, 3840x720 aligned to village_mid!)
// ============================================================================================================
static void makeVillageDecoStages(Engine& eng, const std::wstring& dir) {
    const int W = 3840, H = 720;
    const float base = 668.f;

    // Festive jewel palettes
    const std::vector<RGBA> warmGold = {hexC(0xFFE394), hexC(0xFFF3CA), hexC(0xFFC85E)};
    const std::vector<RGBA> midFestive = {hexC(0xFF3A4C), hexC(0xFFE088), hexC(0x2EE088), hexC(0x52D8F6)};
    const std::vector<RGBA> fullRainbow = {
        hexC(0xFF334A), hexC(0xFFD866), hexC(0x28E686), hexC(0x4AB8FF), hexC(0xFF5EC4), hexC(0x58F2DC), hexC(0xFF8C3B)
    };

    auto drawStringLights = [&](Canvas& cv, Pt a, Pt b, int n, float sag, const std::vector<RGBA>& cols, float bulbR, float glowR, float glowStr, RGBA wireC, int phaseOff = 0) {
        std::vector<Pt> wire;
        for (int k = 0; k <= 20; ++k) {
            float u = (float)k / 20.f;
            wire.push_back({a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u + std::sin(u * PI) * sag});
        }
        if (wireC.a > 0.01f) cv.strokePoly(wire, wireC, 1.8f, false);
        for (int i = 0; i < n; ++i) {
            float u = (n == 1) ? 0.5f : (float)i / (n - 1);
            float lx = a.x + (b.x - a.x) * u;
            float ly = a.y + (b.y - a.y) * u + std::sin(u * PI) * sag;
            RGBA c = cols[(i + phaseOff) % cols.size()];
            cv.glow(lx, ly, glowR, glowR, c, glowStr);
            cv.fillEllipse(lx, ly, bulbR, bulbR * 1.15f, c);
            cv.fillEllipse(lx - bulbR * 0.25f, ly - bulbR * 0.25f, bulbR * 0.42f, bulbR * 0.42f, hexC(0xFFFFFF, 0.90f));
        }
    };

    auto drawGarlandSwag = [&](Canvas& cv, Pt a, Pt b, float sag, float thick, bool bows, const std::vector<RGBA>& cols, int phaseOff = 0) {
        std::vector<Pt> pts;
        for (int k = 0; k <= 24; ++k) {
            float u = (float)k / 24.f;
            pts.push_back({a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u + std::sin(u * PI) * sag});
        }
        cv.strokePoly(pts, hexC(0x0E3D30), thick + 2.5f, false);
        cv.strokePoly(pts, hexC(0x1F6E52), thick, false);
        cv.strokePoly(pts, hexC(0xF6D38B, 0.65f), thick * 0.30f, false);
        int nb = std::max(4, (int)(std::hypot(b.x - a.x, b.y - a.y) / 22.f));
        for (int i = 1; i < nb; ++i) {
            float u = (float)i / nb;
            float lx = a.x + (b.x - a.x) * u;
            float ly = a.y + (b.y - a.y) * u + std::sin(u * PI) * sag;
            RGBA c = cols[(i + phaseOff) % cols.size()];
            cv.glow(lx, ly, 12.f, 12.f, c, 0.72f);
            cv.fillEllipse(lx, ly, 3.2f, 3.2f, c);
        }
        if (bows) {
            for (Pt ep : {a, b}) {
                cv.fillPoly({{ep.x, ep.y}, {ep.x - 10, ep.y - 6}, {ep.x - 8, ep.y + 6}}, hexC(0xE02A3D));
                cv.fillPoly({{ep.x, ep.y}, {ep.x + 10, ep.y - 6}, {ep.x + 8, ep.y + 6}}, hexC(0xE02A3D));
                cv.fillEllipse(ep.x, ep.y, 3.6f, 3.6f, hexC(0xFFE088));
            }
        }
    };

    auto drawWreath = [&](Canvas& cv, float cx, float cy, float r) {
        cv.glow(cx, cy, r * 1.9f, r * 1.9f, hexC(0xFFD982), 0.34f);
        cv.strokeEllipse(cx, cy, r, r, hexC(0x134E3C), r * 0.56f);
        cv.strokeEllipse(cx, cy, r, r, hexC(0x288462), r * 0.30f);
        for (int k = 0; k < 6; ++k) {
            float a = k * PI / 3.f + 0.3f;
            cv.fillEllipse(cx + std::cos(a) * r, cy + std::sin(a) * r, 2.2f, 2.2f, (k & 1) ? hexC(0xFF3A4C) : hexC(0xFFE088));
        }
        // Crimson ribbon bow at bottom
        cv.fillPoly({{cx, cy + r}, {cx - r * 0.68f, cy + r - 3.f}, {cx - r * 0.55f, cy + r + 5.f}}, hexC(0xE02A3D));
        cv.fillPoly({{cx, cy + r}, {cx + r * 0.68f, cy + r - 3.f}, {cx + r * 0.55f, cy + r + 5.f}}, hexC(0xE02A3D));
        cv.fillEllipse(cx, cy + r, 2.8f, 2.8f, hexC(0xFF5A6C));
    };

    auto drawGiftParcel = [&](Canvas& cv, float cx, float by, float gw, float gh, RGBA boxC, RGBA ribC) {
        float x0 = cx - gw * 0.5f, y0 = by - gh;
        cv.glow(cx, by - gh * 0.5f, gw * 0.95f, gh * 0.95f, boxC, 0.28f);
        cv.fillRoundRect(x0, y0, gw, gh, 2.5f, boxC);
        cv.fillRoundRect(x0 - 2.f, y0 - 2.f, gw + 4.f, std::max(5.f, gh * 0.24f), 2.f, lerpC(boxC, hexC(0xFFFFFF), 0.18f));
        float rw = std::max(3.5f, gw * 0.18f);
        cv.fillRect(cx - rw * 0.5f, y0 - 2.f, rw, gh + 2.f, ribC);
        cv.fillRect(x0, y0 + gh * 0.44f, gw, rw * 0.85f, ribC);
        // Sculpted ribbon bow
        cv.fillEllipse(cx - 5.5f, y0 - 5.f, 5.5f, 3.6f, ribC);
        cv.fillEllipse(cx + 5.5f, y0 - 5.f, 5.5f, 3.6f, ribC);
        cv.fillEllipse(cx, y0 - 4.f, 3.0f, 3.0f, hexC(0xFFF6D4));
    };

    auto drawCandyPost = [&](Canvas& cv, float cx, float by, float h) {
        float w = 7.f;
        cv.fillRoundRect(cx - w * 0.5f, by - h, w, h, 3.f, hexC(0xFAF4EA));
        for (float y = by - h + 4.f; y < by - 4.f; y += 11.f) {
            cv.fillPoly({{cx - w * 0.5f, y}, {cx + w * 0.5f, y - 4.f}, {cx + w * 0.5f, y + 1.5f}, {cx - w * 0.5f, y + 5.5f}}, hexC(0xE02A3D));
        }
        cv.glow(cx, by - h - 4.f, 18.f, 18.f, hexC(0xFFE088), 0.65f);
        cv.fillEllipse(cx, by - h - 4.f, 5.2f, 5.2f, hexC(0xFFF3C4));
    };

    auto drawMarketStall = [&](Canvas& cv, float x, float by, float w, float h, int seed) {
        float yTop = by - h, awnH = h * 0.30f;
        // Cozy warm stall interior glow
        cv.glow(x + w * 0.5f, yTop + h * 0.55f, w * 0.85f, h * 0.65f, hexC(0xFFB448), 0.48f);
        cv.fillRect(x + 6.f, yTop + awnH, w - 12.f, h - awnH, hexC(0x3D2118));
        cv.fillRect(x + 10.f, yTop + awnH + 2.f, w - 20.f, h * 0.36f, hexC(0xFFD688, 0.72f));
        // Wooden front counter + timber corner posts
        cv.fillRect(x + 4.f, by - h * 0.36f, w - 8.f, h * 0.36f, hexC(0x5A2E1B));
        cv.fillRect(x + 2.f, by - h * 0.38f, w - 4.f, 5.f, hexC(0xE8F3FC, 0.90f));
        cv.fillRect(x + 6.f, yTop + awnH, 5.f, h - awnH, hexC(0x4A2516));
        cv.fillRect(x + w - 11.f, yTop + awnH, 5.f, h - awnH, hexC(0x4A2516));
        // Festive treats & colourful ornaments displayed on counter
        for (int k = 0; k < 4; ++k) {
            float ix = x + 16.f + k * ((w - 32.f) / 3.f);
            RGBA ic = fullRainbow[(seed + k) % fullRainbow.size()];
            cv.fillRoundRect(ix - 5.f, by - h * 0.38f - 9.f, 10.f, 9.f, 2.f, ic);
        }
        // Iconic Crimson & Cream striped festive peaked awning!
        int stripes = 7;
        float sw = (w + 10.f) / stripes;
        for (int s = 0; s < stripes; ++s) {
            float sx0 = x - 5.f + s * sw, sx1 = sx0 + sw;
            RGBA sc = (s % 2 == 0) ? hexC(0xD92638) : hexC(0xFAF2E2);
            cv.fillPoly({{sx0, yTop + awnH}, {sx0 + 3.f, yTop}, {sx1 - 1.f, yTop}, {sx1, yTop + awnH}}, sc);
            cv.fillEllipse((sx0 + sx1) * 0.5f, yTop + awnH, sw * 0.50f, 5.5f, sc);
        }
        // Snow dusting along roof ridge + tiny glowing garland lights
        cv.fillRoundRect(x - 3.f, yTop - 4.f, w + 6.f, 7.f, 3.f, hexC(0xE4F2FE, 0.92f));
        drawStringLights(cv, {x - 2.f, yTop + awnH + 2.f}, {x + w + 2.f, yTop + awnH + 2.f}, 6, 3.f, warmGold, 2.4f, 10.f, 0.72f, hexC(0, 0), seed);
    };

    auto drawSnowman = [&](Canvas& cv, float cx, float by, float sc) {
        cv.glow(cx, by - 36.f * sc, 42.f * sc, 42.f * sc, hexC(0xA8E0FF), 0.30f);
        // 3 stacked snowballs with soft moonlit shading
        cv.fillEllipse(cx, by - 16.f * sc, 20.f * sc, 18.f * sc, hexC(0xDCEEFD));
        cv.fillEllipse(cx - 4.f * sc, by - 19.f * sc, 12.f * sc, 10.f * sc, hexC(0xFFFFFF, 0.72f));
        cv.fillEllipse(cx, by - 42.f * sc, 15.f * sc, 14.f * sc, hexC(0xE2F2FE));
        cv.fillEllipse(cx - 3.f * sc, by - 45.f * sc, 9.f * sc, 8.f * sc, hexC(0xFFFFFF, 0.78f));
        cv.fillEllipse(cx, by - 63.f * sc, 10.5f * sc, 10.f * sc, hexC(0xECF7FF));
        // Crimson & gold fluttering scarf
        cv.fillRoundRect(cx - 12.f * sc, by - 54.f * sc, 24.f * sc, 6.f * sc, 3.f, hexC(0xE02A3D));
        cv.fillPoly({{cx + 5.f * sc, by - 51.f * sc}, {cx + 18.f * sc, by - 44.f * sc}, {cx + 15.f * sc, by - 34.f * sc}, {cx + 4.f * sc, by - 46.f * sc}}, hexC(0xE02A3D));
        cv.line(cx - 9.f * sc, by - 51.f * sc, cx + 9.f * sc, by - 51.f * sc, hexC(0xFFE088), 1.6f * sc);
        // Carrot nose, coal eyes & buttons
        cv.fillPoly({{cx + 1.f * sc, by - 63.f * sc}, {cx + 12.f * sc, by - 61.f * sc}, {cx + 1.f * sc, by - 59.f * sc}}, hexC(0xFF7B28));
        cv.fillEllipse(cx - 3.5f * sc, by - 66.f * sc, 1.8f * sc, 1.8f * sc, hexC(0x101824));
        cv.fillEllipse(cx + 3.5f * sc, by - 66.f * sc, 1.8f * sc, 1.8f * sc, hexC(0x101824));
        for (int b = 0; b < 3; ++b) cv.fillEllipse(cx, by - (44.f - b * 7.5f) * sc, 2.0f * sc, 2.0f * sc, hexC(0x141E2C));
        // Jaunty top hat with crimson band
        cv.fillRoundRect(cx - 13.f * sc, by - 73.f * sc, 26.f * sc, 4.f * sc, 2.f, hexC(0x121B2B));
        cv.fillRoundRect(cx - 8.5f * sc, by - 88.f * sc, 17.f * sc, 16.f * sc, 2.f, hexC(0x182336));
        cv.fillRect(cx - 8.5f * sc, by - 77.f * sc, 17.f * sc, 3.5f * sc, hexC(0xE02A3D));
        // Twig arms + tiny warm glowing lantern!
        cv.line(cx - 13.f * sc, by - 42.f * sc, cx - 28.f * sc, by - 52.f * sc, hexC(0x52311E), 2.4f * sc);
        cv.line(cx + 13.f * sc, by - 42.f * sc, cx + 28.f * sc, by - 50.f * sc, hexC(0x52311E), 2.4f * sc);
        cv.glow(cx + 28.f * sc, by - 42.f * sc, 20.f * sc, 20.f * sc, hexC(0xFFD678), 0.78f);
        cv.fillRoundRect(cx + 24.f * sc, by - 48.f * sc, 8.f * sc, 11.f * sc, 2.f, hexC(0xFFF0B8));
    };

    // Grand Tree constants (exact match to village_mid.png)
    const float gtx = 2945.f, gth = 435.f, gtw = 248.f;
    const int gTiers = 7;

    // ---------------------------------------------------------------- STAGE 1: EARLY DEC — WARM GOLDEN AWAKENING
    {
        Canvas cv(eng, W, H, 2);
        // 1. Warm champagne fairy lights tracing ALL 11 chalet roofs + evergreen wreaths under gables
        for (int i = 0; i < 11; ++i) {
            const auto& c = kChalets[i];
            float wallH = c.h * 0.56f, roofH = c.h * 0.44f;
            float yRoof = c.baseY - wallH, yPeak = c.baseY - c.h, cx = c.x + c.w * 0.5f;
            float ov = std::max(14.f, c.w * 0.12f);
            int nb = std::max(6, (int)(c.w / 22.f));
            drawStringLights(cv, {c.x - ov, yRoof + 11.f}, {cx, yPeak - 4.f}, nb, 2.f, warmGold, 2.4f, 11.f, 0.62f, hexC(0xF6D38B, 0.30f), i);
            drawStringLights(cv, {cx, yPeak - 4.f}, {c.x + c.w + ov, yRoof + 11.f}, nb, 2.f, warmGold, 2.4f, 11.f, 0.62f, hexC(0xF6D38B, 0.30f), i + 2);
            if (c.w >= 140.f) drawWreath(cv, cx, yPeak + roofH * 0.25f, c.w >= 180.f ? 10.5f : 8.5f);
        }
        // 2. Gothic Chapel golden fairy lights along nave roof & spire + glowing wreath
        {
            float cx = 540.f, bw = 160.f, bh = 210.f, spireH = 290.f;
            float yWall = base - bh, apexY = yWall - 85.f - spireH;
            drawStringLights(cv, {cx - 56, yWall - 80}, {cx, apexY + 8}, 11, 0.f, warmGold, 2.3f, 11.f, 0.65f, hexC(0xF6D38B, 0.30f), 0);
            drawStringLights(cv, {cx, apexY + 8}, {cx + 56, yWall - 80}, 11, 0.f, warmGold, 2.3f, 11.f, 0.65f, hexC(0xF6D38B, 0.30f), 1);
            drawStringLights(cv, {cx - bw * 0.62f, yWall + 58.f}, {cx + bw * 0.15f, yWall - 14.f}, 9, 2.f, warmGold, 2.5f, 12.f, 0.65f, hexC(0xF6D38B, 0.30f), 2);
            drawStringLights(cv, {cx + bw * 0.15f, yWall - 14.f}, {cx + bw * 0.92f, yWall + 58.f}, 9, 2.f, warmGold, 2.5f, 12.f, 0.65f, hexC(0xF6D38B, 0.30f), 3);
            drawWreath(cv, cx, base - 76.f, 11.5f);
        }
        // 3. Clocktower golden spire lights + wreath
        {
            float cx = 3405.f, tw = 112.f, th = 355.f, yTop = base - th;
            drawStringLights(cv, {cx - tw * 0.62f, yTop + 100}, {cx, yTop}, 8, 0.f, warmGold, 2.3f, 11.f, 0.66f, hexC(0xF6D38B, 0.30f), 0);
            drawStringLights(cv, {cx, yTop}, {cx + tw * 0.62f, yTop + 100}, 8, 0.f, warmGold, 2.3f, 11.f, 0.66f, hexC(0xF6D38B, 0.30f), 1);
            drawStringLights(cv, {cx - tw * 0.52f, yTop + 102}, {cx + tw * 0.52f, yTop + 102}, 7, 4.f, warmGold, 2.4f, 11.f, 0.66f, hexC(0xF6D38B, 0.30f), 2);
        }
        // 4. Stone Bridge evergreen & champagne-gold garlands + crimson bows on all 5 gas lamps!
        {
            float bx0 = 1510.f, topY = base - 58.f;
            for (int l = 0; l < 4; ++l) {
                float lx0 = bx0 + 115.f + l * 147.5f;
                float lx1 = lx0 + 147.5f;
                drawGarlandSwag(cv, {lx0, topY - 4.f}, {lx1, topY - 4.f}, 20.f, 5.5f, true, warmGold, l);
            }
            for (int l = 0; l < 5; ++l) {
                float lx = bx0 + 115.f + l * 147.5f;
                drawWreath(cv, lx, topY - 14.f, 7.2f);
            }
        }
        // 5. Grand Town Square Christmas Tree Stage 1: golden garlands, warm golden lights & Star Topper!
        {
            cv.glow(gtx, base - 20.f, 200.f, 70.f, hexC(0xFFB84D), 0.36f);
            for (int i = 0; i < gTiers - 1; ++i) {
                float t0 = (float)i / gTiers, t1 = (float)(i + 1) / gTiers;
                float by = base - 24.f - (gth - 65.f) * t0;
                float hw = gtw * 0.5f * (1.f - t0 * 0.76f);
                drawStringLights(cv, {gtx - hw * 0.76f, by - 12.f}, {gtx + hw * 0.76f, by - 12.f}, std::max(5, 11 - i), 16.f, warmGold, 2.6f, 12.f, 0.72f, hexC(0xF6D38B, 0.80f), i);
            }
            float sy = base - gth - 16.f;
            cv.glow(gtx, sy, 54.f, 54.f, hexC(0xFFE394), 0.92f);
            std::vector<Pt> star;
            for (int p = 0; p < 10; ++p) {
                float a = -PI * 0.5f + p * PI / 5.f;
                float r = (p & 1) ? 10.f : 27.f;
                star.push_back({gtx + std::cos(a) * r, sy + std::sin(a) * r});
            }
            cv.fillPoly(star, hexC(0xFFF6D6));
        }
        // 6. Warm champagne fairy lights on alternating village spruces
        for (int i = 0; i < 12; i += 2) {
            float sx = kSpruceXs[i], sh = 115.f + hashf(i, 211) * 95.f, sw = sh * 0.46f;
            for (int t = 0; t < 4; ++t) {
                float u = (t + 0.35f) / 5.f;
                float y = base + 14.f - sh * (0.14f + 0.72f * u);
                float hw = sw * 0.45f * (1.f - u * 0.75f);
                drawStringLights(cv, {sx - hw, y}, {sx + hw, y}, 4, 6.f, warmGold, 2.2f, 10.f, 0.65f, hexC(0, 0), i + t);
            }
        }
        cv.save(outPath(dir, L"deco_stage1.png"));
        std::printf("  wrote deco_stage1.png (%dx%d)\n", W, H);
    }

    // ---------------------------------------------------------------- STAGE 2: MID DEC — MARKET STALLS, SNOWMAN & FESTIVE GARLANDS
    {
        Canvas cv(eng, W, H, 2);
        // 1. Lush evergreen & colourful festive garlands along every chalet balcony ledge
        for (int i = 0; i < 11; ++i) {
            const auto& c = kChalets[i];
            float wallH = c.h * 0.56f, yRoof = c.baseY - wallH;
            float by = yRoof + wallH * 0.46f;
            drawGarlandSwag(cv, {c.x - 2.f, by}, {c.x + c.w * 0.5f, by}, 10.f, 4.5f, true, midFestive, i);
            drawGarlandSwag(cv, {c.x + c.w * 0.5f, by}, {c.x + c.w + 2.f, by}, 10.f, 4.5f, true, midFestive, i + 2);
        }
        // 2. Colourful lights on ALL 12 village spruces
        for (int i = 0; i < 12; ++i) {
            float sx = kSpruceXs[i], sh = 115.f + hashf(i, 211) * 95.f, sw = sh * 0.46f;
            for (int t = 0; t < 4; ++t) {
                float u = (t + 0.35f) / 5.f;
                float y = base + 14.f - sh * (0.14f + 0.72f * u);
                float hw = sw * 0.46f * (1.f - u * 0.74f);
                drawStringLights(cv, {sx - hw, y}, {sx + hw, y}, 5, 7.f, midFestive, 2.5f, 11.f, 0.72f, hexC(0, 0), i * 3 + t);
            }
        }
        // 3. Three Cozy Alpine Christmas Market Stalls!
        drawMarketStall(cv, 1435.f, base + 8.f,  84.f, 76.f, 1);
        drawMarketStall(cv, 2750.f, base + 6.f, 102.f, 84.f, 3);
        drawMarketStall(cv, 3044.f, base + 6.f,  96.f, 82.f, 5);
        // 4. Cheerful Alpine Village Snowman beside the stone bridge!
        drawSnowman(cv, 2368.f, base + 8.f, 1.08f);
        // 5. Candy-cane striped festive posts framing the bridge & square!
        drawCandyPost(cv, 1528.f, base + 8.f, 64.f);
        drawCandyPost(cv, 2312.f, base + 8.f, 64.f);
        drawCandyPost(cv, 2742.f, base + 6.f, 58.f);
        drawCandyPost(cv, 3148.f, base + 6.f, 58.f);
        drawCandyPost(cv,  682.f, base + 6.f, 56.f);
        // 6. Grand Tree Stage 2: gleaming ruby, gold & turquoise ornaments!
        for (int i = 0; i < gTiers; ++i) {
            float t0 = (float)i / gTiers, t1 = (float)(i + 1) / gTiers;
            float ty = base - 34.f - (gth - 34.f) * t1;
            float by = base - 24.f - (gth - 65.f) * t0;
            float hw = gtw * 0.5f * (1.f - t0 * 0.76f);
            int nOrn = std::max(2, 6 - i / 2);
            for (int k = 0; k < nOrn; ++k) {
                float u = (k + 0.5f) / nOrn;
                float ox = gtx + (u - 0.5f) * hw * 1.42f;
                float oy = by - 10.f - hashf(i * 19 + k, 77) * (by - ty) * 0.34f;
                RGBA oc = midFestive[(i + k) % midFestive.size()];
                cv.glow(ox, oy, 14.f, 14.f, oc, 0.78f);
                cv.fillEllipse(ox, oy, 4.8f, 4.8f, oc);
                cv.fillEllipse(ox - 1.3f, oy - 1.3f, 1.6f, 1.6f, hexC(0xFFFFFF, 0.88f));
            }
        }
        cv.save(outPath(dir, L"deco_stage2.png"));
        std::printf("  wrote deco_stage2.png (%dx%d)\n", W, H);
    }

    // ---------------------------------------------------------------- STAGE 3: FINAL WEEK — GIFTS, ICICLE LIGHTS & JEWEL ORNAMENTS
    {
        Canvas cv(eng, W, H, 2);
        // 1. Sparkling crystal-ice & warm gold icicle light curtains dripping from EVERY chalet roof & the stone bridge!
        auto drawIcicles = [&](Pt a, Pt b, int count, float maxDrop, int seed) {
            for (int i = 0; i < count; ++i) {
                float u = (i + 0.5f) / count;
                float ix = a.x + (b.x - a.x) * u;
                float iy = a.y + (b.y - a.y) * u;
                float len = maxDrop * (0.42f + 0.58f * hashf(i * 7 + seed, 19));
                RGBA ic = (i % 3 == 0) ? hexC(0xFFE7A2, 0.90f) : hexC(0x9CE6FF, 0.88f);
                cv.line(ix, iy, ix, iy + len, ic, 2.0f);
                cv.glow(ix, iy + len, 8.f, 8.f, ic, 0.55f);
                cv.fillEllipse(ix, iy + len, 2.0f, 2.0f, hexC(0xFFFFFF, 0.92f));
            }
        };
        for (int i = 0; i < 11; ++i) {
            const auto& c = kChalets[i];
            float wallH = c.h * 0.56f, yRoof = c.baseY - wallH, yPeak = c.baseY - c.h, cx = c.x + c.w * 0.5f;
            float ov = std::max(14.f, c.w * 0.12f);
            int ni = std::max(6, (int)(c.w / 20.f));
            drawIcicles({c.x - ov + 2.f, yRoof + 13.f}, {cx, yPeak + 2.f}, ni, 15.f, i * 11);
            drawIcicles({cx, yPeak + 2.f}, {c.x + c.w + ov - 2.f, yRoof + 13.f}, ni, 15.f, i * 11 + 5);
        }
        // Bridge balustrade sparkling icicle curtain across full span!
        drawIcicles({1566.f, base - 56.f}, {2274.f, base - 56.f}, 38, 17.f, 99);
        // Chapel glowing golden doorway evergreen arch
        {
            float cx = 540.f;
            std::vector<Pt> arch;
            for (int k = 0; k <= 16; ++k) {
                float a = PI + (float)k / 16.f * PI;
                arch.push_back({cx + std::cos(a) * 28.f, base - 38.f + std::sin(a) * 32.f});
            }
            cv.strokePoly(arch, hexC(0x1B6B4E), 9.f, false);
            for (size_t k = 0; k < arch.size(); k += 2) {
                RGBA lc = fullRainbow[k % fullRainbow.size()];
                cv.glow(arch[k].x, arch[k].y, 12.f, 12.f, lc, 0.72f);
                cv.fillEllipse(arch[k].x, arch[k].y, 3.0f, 3.0f, lc);
            }
        }
        // 2. Generous colourful pile of 16 Wrapped Christmas Presents around the Grand Town Square Christmas Tree!
        struct GiftSpec { float dx, gw, gh; uint32_t box, rib; };
        GiftSpec gifts[] = {
            {-92, 34, 26, 0xD92438, 0xFFE088}, {-64, 28, 34, 0x1D9A6C, 0xFF3E52}, {-36, 38, 24, 0x2A7AE2, 0xFFE088},
            { -6, 30, 32, 0xE6A928, 0xD92438}, { 26, 36, 26, 0xB83280, 0xFFE8A4}, { 58, 30, 34, 0x1C9EA8, 0xFFE088},
            { 88, 34, 24, 0xE02E42, 0xFAF4E8}, {-78, 24, 22, 0xF0A830, 0x1D9A6C}, {-48, 26, 28, 0xE03143, 0xFFE294},
            {-18, 26, 24, 0x26B87A, 0xFFE294}, { 12, 28, 28, 0x3A8CE8, 0xFAF4E8}, { 44, 24, 22, 0xE8508A, 0xFFE294},
            { 74, 26, 26, 0x1E9A68, 0xFFE294}, {-26, 22, 18, 0xFF3A4C, 0xFFE8A4}, {  4, 22, 20, 0xF6C64C, 0xE02A3D},
            { 32, 20, 18, 0x48D8CC, 0xE02A3D}
        };
        for (int g = 0; g < 16; ++g) {
            float yOff = (g < 7) ? 6.f : ((g < 13) ? 14.f : -8.f);
            drawGiftParcel(cv, gtx + gifts[g].dx, base + yOff, gifts[g].gw, gifts[g].gh, hexC(gifts[g].box), hexC(gifts[g].rib));
        }
        // Extra gift parcels by the Chapel & Market stalls
        drawGiftParcel(cv, 502.f, base + 8.f, 26.f, 22.f, hexC(0xD92438), hexC(0xFFE088));
        drawGiftParcel(cv, 578.f, base + 8.f, 24.f, 26.f, hexC(0x1D9A6C), hexC(0xFFE088));
        drawGiftParcel(cv, 2856.f, base + 10.f, 24.f, 20.f, hexC(0x3A8CE8), hexC(0xFFE088));
        drawGiftParcel(cv, 3034.f, base + 10.f, 24.f, 22.f, hexC(0xE03143), hexC(0xFAF4E8));
        // 3. Extra rich spiral tinsel & multi-colour jewel baubles on Grand Tree + star toppers on all 12 village spruces!
        for (int i = 0; i < gTiers - 1; ++i) {
            float t0 = (float)i / gTiers, t1 = (float)(i + 1) / gTiers;
            float ty = base - 34.f - (gth - 34.f) * t1;
            float by = base - 24.f - (gth - 65.f) * t0;
            float hw = gtw * 0.5f * (1.f - t0 * 0.76f);
            drawStringLights(cv, {gtx - hw * 0.80f, by - 4.f}, {gtx + hw * 0.80f, ty + 14.f}, std::max(5, 10 - i), 8.f, fullRainbow, 3.0f, 14.f, 0.78f, hexC(0xFFE394, 0.55f), i * 2);
        }
        for (int i = 0; i < 12; ++i) {
            float sx = kSpruceXs[i], sh = 115.f + hashf(i, 211) * 95.f;
            float sy = base + 14.f - sh - 4.f;
            RGBA sc = fullRainbow[i % fullRainbow.size()];
            cv.glow(sx, sy, 18.f, 18.f, hexC(0xFFE394), 0.72f);
            cv.fillPoly({{sx, sy - 9}, {sx + 3, sy - 2}, {sx + 9, sy}, {sx + 3, sy + 2}, {sx, sy + 9}, {sx - 3, sy + 2}, {sx - 9, sy}, {sx - 3, sy - 2}}, hexC(0xFFF6D6));
            // Colourful baubles dotted across each spruce
            for (int k = 0; k < 5; ++k) {
                float bx = sx + (hashf(i * 17 + k, 41) - 0.5f) * sh * 0.34f;
                float by2 = base - sh * (0.20f + 0.56f * hashf(i * 23 + k, 61));
                RGBA bc = fullRainbow[(i + k) % fullRainbow.size()];
                cv.glow(bx, by2, 10.f, 10.f, bc, 0.65f);
                cv.fillEllipse(bx, by2, 3.4f, 3.4f, bc);
            }
        }
        cv.save(outPath(dir, L"deco_stage3.png"));
        std::printf("  wrote deco_stage3.png (%dx%d)\n", W, H);
    }

    // ---------------------------------------------------------------- STAGE 4: CHRISTMAS EVE -> CHRISTMAS DAY FULL COLOURFUL SPECTACULAR!
    {
        Canvas cv(eng, W, H, 2);
        // 1. Bright, warm festive illumination bathing the ENTIRE village land, rooftops, square & snowdrifts (sky stays deep black!)
        // Bright warm snowbank illumination across the full village ground
        cv.fillPolyVGrad({{0, base - 26}, {(float)W, base - 26}, {(float)W, (float)H}, {0, (float)H}}, base - 26.f, (float)H,
                         hexC(0xFFF0C4, 0.36f), hexC(0xD8ECFF, 0.24f));
        // Warm bright town-square & chalet bounce light pools illuminating every building & snowy lane!
        for (int k = 0; k < 22; ++k) {
            float ux = (k + 0.5f) / 22.f;
            float gx = ux * W;
            RGBA gc = fullRainbow[k % fullRainbow.size()];
            cv.glow(gx, base - 45.f, 210.f, 115.f, hexC(0xFFE4A0), 0.40f);
            cv.glow(gx, base - 20.f, 175.f,  85.f, gc, 0.36f);
            cv.glow(gx, base + 14.f, 165.f,  48.f, hexC(0xFFF6D6), 0.44f);
        }
        // Bright glowing snow-roof specular wash on every chalet & bridge parapet so the land reads vividly lit!
        for (int i = 0; i < 11; ++i) {
            const auto& c = kChalets[i];
            float wallH = c.h * 0.56f, yRoof = c.baseY - wallH, yPeak = c.baseY - c.h, cx = c.x + c.w * 0.5f;
            cv.glow(cx, c.baseY - wallH * 0.45f, c.w * 0.72f, wallH * 0.78f, hexC(0xFFE39E), 0.34f);
            cv.glow(cx, yPeak + (yRoof - yPeak) * 0.45f, c.w * 0.65f, (yRoof - yPeak) * 0.65f, hexC(0xFFF4D6), 0.28f);
        }
        cv.glow(1920.f, base - 36.f, 460.f, 82.f, hexC(0xFFE6A6), 0.42f); // bright illuminated stone bridge!
        cv.glow(2945.f, base - 65.f, 360.f, 145.f, hexC(0xFFE49A), 0.50f); // blazing bright Grand Town Square!
        // 2. Dense jewel-toned RAINBOW holiday bulb outlines on EVERY chalet roof ridge, gable, balcony & chimney!
        for (int i = 0; i < 11; ++i) {
            const auto& c = kChalets[i];
            float wallH = c.h * 0.56f, yRoof = c.baseY - wallH, yPeak = c.baseY - c.h, cx = c.x + c.w * 0.5f;
            float ov = std::max(14.f, c.w * 0.12f);
            int nb = std::max(8, (int)(c.w / 15.f));
            // Bright rainbow upper snow-ridge lights
            drawStringLights(cv, {c.x - ov - 2.f, yRoof + 6.f}, {cx, yPeak - 13.f}, nb, 0.f, fullRainbow, 3.2f, 16.f, 0.84f, hexC(0, 0), i * 3);
            drawStringLights(cv, {cx, yPeak - 13.f}, {c.x + c.w + ov + 2.f, yRoof + 6.f}, nb, 0.f, fullRainbow, 3.2f, 16.f, 0.84f, hexC(0, 0), i * 3 + 2);
            // Vertical corner fairy light columns framing chalet walls
            drawStringLights(cv, {c.x + 3.f, yRoof + 12.f}, {c.x + 3.f, c.baseY - 4.f}, 6, 0.f, fullRainbow, 2.5f, 12.f, 0.72f, hexC(0, 0), i);
            drawStringLights(cv, {c.x + c.w - 3.f, yRoof + 12.f}, {c.x + c.w - 3.f, c.baseY - 4.f}, 6, 0.f, fullRainbow, 2.5f, 12.f, 0.72f, hexC(0, 0), i + 4);
            // Glowing rooftop festive star finial atop each gable peak!
            RGBA peakC = fullRainbow[i % fullRainbow.size()];
            cv.glow(cx, yPeak - 18.f, 24.f, 24.f, peakC, 0.72f);
            cv.fillPoly({{cx, yPeak - 28.f}, {cx + 3.f, yPeak - 20.f}, {cx + 10.f, yPeak - 18.f}, {cx + 3.f, yPeak - 16.f},
                         {cx, yPeak - 8.f},  {cx - 3.f, yPeak - 16.f}, {cx - 10.f, yPeak - 18.f}, {cx - 3.f, yPeak - 20.f}}, hexC(0xFFF9DF));
        }
        // 3. Gothic Chapel & Clocktower dazzling festive illumination!
        {
            float cx = 540.f, bw = 160.f, bh = 210.f, spireH = 290.f;
            float yWall = base - bh, apexY = yWall - 85.f - spireH;
            drawStringLights(cv, {cx - 56, yWall - 80}, {cx, apexY + 8}, 14, 0.f, fullRainbow, 3.0f, 15.f, 0.82f, hexC(0, 0), 1);
            drawStringLights(cv, {cx, apexY + 8}, {cx + 56, yWall - 80}, 14, 0.f, fullRainbow, 3.0f, 15.f, 0.82f, hexC(0, 0), 4);
            drawStringLights(cv, {cx - 48, yWall - 82}, {cx + 48, yWall - 82}, 8, 6.f, fullRainbow, 3.0f, 14.f, 0.80f, hexC(0, 0), 2);
            cv.glow(cx, apexY - 24.f, 68.f, 68.f, hexC(0xFFE49A), 0.75f);
            // Clocktower rainbow outline + crown halo
            float kx = 3405.f, tw = 112.f, th = 355.f, yTop = base - th;
            drawStringLights(cv, {kx - tw * 0.62f, yTop + 100}, {kx, yTop}, 10, 0.f, fullRainbow, 3.0f, 15.f, 0.82f, hexC(0, 0), 2);
            drawStringLights(cv, {kx, yTop}, {kx + tw * 0.62f, yTop + 100}, 10, 0.f, fullRainbow, 3.0f, 15.f, 0.82f, hexC(0, 0), 5);
            cv.glow(kx, yTop - 6.f, 52.f, 52.f, hexC(0xFFE49A), 0.70f);
        }
        // 4. Aerial Festival Festoon Strings & Colourful Pennants + Glowing Paper Lanterns crisscrossing the ENTIRE village & bridge!!
        auto drawAerialFestoon = [&](Pt a, Pt b, float sag, int count, int seed) {
            std::vector<Pt> cord;
            for (int k = 0; k <= 28; ++k) {
                float u = (float)k / 28.f;
                cord.push_back({a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u + std::sin(u * PI) * sag});
            }
            cv.strokePoly(cord, hexC(0xF6D38B, 0.72f), 2.0f, false);
            for (int i = 1; i < count; ++i) {
                float u = (float)i / count;
                float fx = a.x + (b.x - a.x) * u;
                float fy = a.y + (b.y - a.y) * u + std::sin(u * PI) * sag;
                RGBA col = fullRainbow[(i + seed) % fullRainbow.size()];
                // Alternating festive triangle pennant & glowing round holiday lantern!
                if (i % 2 == 0) {
                    cv.fillPoly({{fx - 7.f, fy}, {fx + 7.f, fy}, {fx, fy + 16.f}}, col);
                    cv.strokePoly({{fx - 7.f, fy}, {fx + 7.f, fy}, {fx, fy + 16.f}}, hexC(0xFFF6D4, 0.65f), 1.0f, true);
                } else {
                    cv.glow(fx, fy + 8.f, 18.f, 18.f, col, 0.85f);
                    cv.fillEllipse(fx, fy + 8.f, 5.2f, 6.2f, col);
                    cv.fillEllipse(fx - 1.4f, fy + 6.5f, 1.8f, 1.8f, hexC(0xFFFFFF, 0.90f));
                }
            }
        };
        // Left village aerial festoons between roofs & chapel
        drawAerialFestoon({140.f, 445.f},  {340.f, 468.f},  26.f, 10, 0);
        drawAerialFestoon({340.f, 468.f},  {540.f, 412.f},  28.f, 11, 2);
        drawAerialFestoon({620.f, 452.f},  {800.f, 415.f},  24.f, 10, 4);
        drawAerialFestoon({800.f, 415.f},  {1015.f, 455.f}, 26.f, 11, 1);
        drawAerialFestoon({1015.f, 455.f}, {1205.f, 495.f}, 22.f, 10, 3);
        drawAerialFestoon({1205.f, 495.f}, {1375.f, 545.f}, 22.f, 10, 5);
        // Stone bridge overhead festival arcs connecting all 5 Victorian lamp posts & sweeping across the arches!
        {
            float bx0 = 1510.f, topY = base - 58.f;
            drawAerialFestoon({1435.f, 548.f}, {bx0 + 115.f, topY - 40.f}, 24.f, 9, 2);
            for (int l = 0; l < 4; ++l) {
                float lx0 = bx0 + 115.f + l * 147.5f;
                drawAerialFestoon({lx0, topY - 40.f}, {lx0 + 147.5f, topY - 40.f}, 26.f, 9, l * 2);
            }
            drawAerialFestoon({bx0 + 115.f + 4 * 147.5f, topY - 40.f}, {2465.f, 545.f}, 24.f, 9, 4);
            // Rainbow lights tracing all 3 bridge arch curves!
            for (int a = 0; a < 3; ++a) {
                float acx = bx0 + 180.f + a * 230.f;
                for (int k = 0; k <= 10; ++k) {
                    float ang = PI + (float)k / 10.f * PI;
                    float ax = acx + std::cos(ang) * 80.f;
                    float ay = base + 6.f + std::sin(ang) * 46.f;
                    RGBA ac = fullRainbow[(a * 3 + k) % fullRainbow.size()];
                    cv.glow(ax, ay, 13.f, 13.f, ac, 0.80f);
                    cv.fillEllipse(ax, ay, 3.0f, 3.0f, ac);
                }
            }
        }
        // Right village & Grand Town Square festoons radiating from the Grand Christmas Tree!
        drawAerialFestoon({2465.f, 545.f}, {2648.f, 462.f}, 22.f, 10, 1);
        drawAerialFestoon({2648.f, 462.f}, {gtx - 40.f, base - 310.f}, 34.f, 12, 3);
        drawAerialFestoon({gtx + 40.f, base - 310.f}, {3232.f, 430.f}, 34.f, 12, 5);
        drawAerialFestoon({3232.f, 430.f}, {3405.f, 398.f}, 24.f, 10, 0);
        drawAerialFestoon({3405.f, 398.f}, {3578.f, 445.f}, 24.f, 10, 2);
        drawAerialFestoon({3578.f, 445.f}, {3755.f, 470.f}, 22.f, 10, 4);

        // 5. Grand Tree Christmas Day FULL RADIANT GLORY: luminous rainbow halo + blazing topper starburst!
        cv.glow(gtx, base - 210.f, 215.f, 235.f, hexC(0xFFD878), 0.34f);
        cv.glow(gtx, base - 150.f, 165.f, 165.f, hexC(0xFF4262), 0.22f);
        cv.glow(gtx, base - gth - 16.f, 95.f, 95.f, hexC(0xFFF0B4), 0.90f);
        // Sparkling multi-colour ornament shower across the Grand Tree
        for (int i = 0; i < gTiers; ++i) {
            float t0 = (float)i / gTiers, t1 = (float)(i + 1) / gTiers;
            float ty = base - 34.f - (gth - 34.f) * t1;
            float by = base - 24.f - (gth - 65.f) * t0;
            float hw = gtw * 0.5f * (1.f - t0 * 0.76f);
            int nB = std::max(3, 8 - i);
            for (int k = 0; k < nB; ++k) {
                float u = (k + 0.5f) / nB;
                float ox = gtx + (u - 0.5f) * hw * 1.56f;
                float oy = ty + (by - ty) * (0.35f + 0.52f * hashf(i * 31 + k, 83));
                RGBA oc = fullRainbow[(i * 3 + k) % fullRainbow.size()];
                cv.glow(ox, oy, 16.f, 16.f, oc, 0.85f);
                cv.fillEllipse(ox, oy, 4.6f, 4.6f, oc);
                cv.fillEllipse(ox - 1.2f, oy - 1.2f, 1.5f, 1.5f, hexC(0xFFFFFF, 0.92f));
            }
        }
        cv.save(outPath(dir, L"deco_stage4_xmas.png"));
        std::printf("  wrote deco_stage4_xmas.png (%dx%d)\n", W, H);
    }
}

// ============================================================================================================
//  13. PROGRESSIVE FOREGROUND PINE DECORATION OVERLAYS (Stage 1 = golden lights & tinsel, Stage 2 = vibrant baubles, bows & candy canes!)
// ============================================================================================================
static void makeForegroundPineDeco(Engine& eng, const std::wstring& dir, const wchar_t* name, bool flipRight, int seed, int stage) {
    const int W = 960, H = 1240;
    Canvas cv(eng, W, H, 2);
    const std::vector<RGBA> baubleCols = {
        hexC(0xF02E44), hexC(0xFFE088), hexC(0x28DC84), hexC(0x4AB8FF), hexC(0xFF5EC4), hexC(0x52F0DC)
    };

    auto drawPineDeco = [&](float bx, float baseY, float h, float maxW, float lean, int s, bool isHero) {
        const int tiers = 16;
        for (int lv = 1; lv < tiers - 1; ++lv) {
            float u = (float)lv / (tiers - 1);
            float cy = baseY - h * (0.04f + 0.91f * u);
            float cx = bx + lean * h * 0.08f * u * u;
            float reach = maxW * 0.50f * std::pow(1.f - u * 0.90f, 0.88f) * (0.88f + 0.20f * hashf(lv * 7 + s, 3));
            float boughDrop = reach * (0.48f - 0.14f * u) + 18.f;

            // Compute exact left & right bough curves identical to makeForegroundPine!
            Pt lTip{}, rTip{};
            for (int side : {-1, 1}) {
                float rL = reach * (0.86f + 0.24f * hashf(lv * 13 + side + s, 11));
                float dr = boughDrop * (0.88f + 0.22f * hashf(lv * 17 + side + s, 13));
                Pt p0 = {cx, cy - dr * 0.32f};
                Pt p1 = {cx + side * rL * 0.46f, cy + dr * 0.38f};
                Pt p2 = {cx + side * rL, cy + dr};
                auto evalB = [&](float f) -> Pt {
                    return {(1 - f) * (1 - f) * p0.x + 2 * (1 - f) * f * p1.x + f * f * p2.x,
                            (1 - f) * (1 - f) * p0.y + 2 * (1 - f) * f * p1.y + f * f * p2.y};
                };
                Pt midPt = evalB(0.76f);
                if (side < 0) lTip = midPt; else rTip = midPt;

                if (stage == 1) {
                    // Stage 1: warm champagne-gold fairy lights tucked snugly under every snowy bough!
                    int nL = (lv < 8) ? 3 : 2;
                    for (int k = 0; k < nL; ++k) {
                        float f = 0.26f + 0.56f * ((float)k / std::max(1, nL - 1)) + (hashf(lv * 19 + k + side + s, 53) - 0.5f) * 0.10f;
                        f = std::max(0.18f, std::min(0.88f, f));
                        Pt lp = evalB(f);
                        lp.y += 14.f;
                        RGBA gc = ((lv + k) % 2 == 0) ? hexC(0xFFE08C) : hexC(0xFFF4D2);
                        cv.glow(lp.x, lp.y, 24.f, 24.f, gc, 0.62f);
                        cv.fillEllipse(lp.x, lp.y, 4.0f, 4.0f, gc);
                        cv.fillEllipse(lp.x - 1.0f, lp.y - 1.0f, 1.5f, 1.5f, hexC(0xFFFFFF, 0.90f));
                    }
                } else {
                    // Stage 2: Rich jewel-toned glass baubles, vibrant colourful lights, velvet bows & mini candy canes!
                    int nB = (lv < 9) ? 2 : 1;
                    for (int k = 0; k < nB; ++k) {
                        float f = (nB == 2) ? (0.34f + k * 0.40f) : 0.52f;
                        Pt bp = evalB(f);
                        bp.y += 22.f;
                        RGBA bc = baubleCols[(lv * 3 + k + (side > 0 ? 2 : 0) + s) % baubleCols.size()];
                        float br = (isHero ? 12.5f : 9.5f) * (1.f - u * 0.32f);
                        // Delicate gold hanger + crown cap
                        cv.line(bp.x, bp.y - br - 8.f, bp.x, bp.y - br, hexC(0xF6D38B), 2.0f);
                        cv.fillRoundRect(bp.x - br * 0.34f, bp.y - br - 3.f, br * 0.68f, 4.5f, 1.5f, hexC(0xF6D38B));
                        // Luminous bauble glow + jewel sphere + glassy specular glint
                        cv.glow(bp.x, bp.y, br * 2.5f, br * 2.5f, bc, 0.68f);
                        cv.fillEllipse(bp.x, bp.y, br, br, bc);
                        cv.strokeEllipse(bp.x, bp.y, br, br, hexC(0xFFF4D2, 0.45f), 1.4f);
                        cv.fillEllipse(bp.x - br * 0.32f, bp.y - br * 0.32f, br * 0.32f, br * 0.24f, hexC(0xFFFFFF, 0.85f));
                    }
                    // Vibrant colourful twinkling fairy lights tucked between the baubles
                    Pt fp = evalB(0.72f);
                    fp.y += 12.f;
                    RGBA fc = baubleCols[(lv * 5 + side + s + 1) % baubleCols.size()];
                    cv.glow(fp.x, fp.y, 22.f, 22.f, fc, 0.78f);
                    cv.fillEllipse(fp.x, fp.y, 4.2f, 4.2f, fc);
                    cv.fillEllipse(fp.x, fp.y, 1.8f, 1.8f, hexC(0xFFFFFF, 0.92f));

                    // Festive velvet crimson bow on prominent mid/lower boughs!
                    if (isHero && (lv % 3 == 1) && lv >= 3 && lv <= 12) {
                        Pt wp = evalB(0.84f);
                        wp.y += 6.f;
                        cv.fillPoly({{wp.x, wp.y}, {wp.x - 16, wp.y - 9}, {wp.x - 14, wp.y + 9}}, hexC(0xE82B3E));
                        cv.fillPoly({{wp.x, wp.y}, {wp.x + 16, wp.y - 9}, {wp.x + 14, wp.y + 9}}, hexC(0xE82B3E));
                        cv.line(wp.x, wp.y, wp.x - 9, wp.y + 20, hexC(0xC91C2E), 4.5f);
                        cv.line(wp.x, wp.y, wp.x + 9, wp.y + 20, hexC(0xC91C2E), 4.5f);
                        cv.fillEllipse(wp.x, wp.y, 5.f, 5.f, hexC(0xFFE088));
                    }
                }
            }
            // Sweeping golden/crimson garland swag draping horizontally across the front of the pine!
            if (lv >= 2 && lv <= tiers - 3 && (lv % 2 == (stage == 1 ? 0 : 1))) {
                std::vector<Pt> swag;
                for (int k = 0; k <= 16; ++k) {
                    float f = (float)k / 16.f;
                    swag.push_back({lTip.x + (rTip.x - lTip.x) * f, lTip.y + (rTip.y - lTip.y) * f + std::sin(f * PI) * (34.f * (1.f - u * 0.45f))});
                }
                if (stage == 1) {
                    cv.strokePoly(swag, hexC(0xF6D38B, 0.82f), 4.2f, false);
                    for (int k = 2; k <= 14; k += 3) {
                        cv.glow(swag[k].x, swag[k].y, 14.f, 14.f, hexC(0xFFE599), 0.55f);
                        cv.fillEllipse(swag[k].x, swag[k].y, 3.2f, 3.2f, hexC(0xFFF6D4));
                    }
                } else {
                    cv.strokePoly(swag, hexC(0xE02A3D, 0.85f), 4.8f, false);
                    cv.strokePoly(swag, hexC(0xFFE394, 0.72f), 1.8f, false);
                    for (int k = 2; k <= 14; k += 2) {
                        RGBA gc = baubleCols[(lv + k + s) % baubleCols.size()];
                        cv.glow(swag[k].x, swag[k].y, 16.f, 16.f, gc, 0.72f);
                        cv.fillEllipse(swag[k].x, swag[k].y, 3.6f, 3.6f, gc);
                    }
                }
            }
        }
        // Glowing golden star topper crowning the companion & hero foreground pines in Stage 2!
        if (stage == 2) {
            float topX = bx + lean * h * 0.08f, topY = baseY - h * 0.99f - 6.f;
            float sr = isHero ? 26.f : 20.f;
            cv.glow(topX, topY, sr * 2.8f, sr * 2.8f, hexC(0xFFE08C), 0.88f);
            std::vector<Pt> st;
            for (int p = 0; p < 10; ++p) {
                float a = -PI * 0.5f + p * PI / 5.f;
                float r = (p & 1) ? sr * 0.40f : sr;
                st.push_back({topX + std::cos(a) * r, topY + std::sin(a) * r});
            }
            cv.fillPoly(st, hexC(0xFFF7D6));
            cv.strokePoly(st, hexC(0xF6C458), 1.8f, true);
        }
    };

    float sgn = flipRight ? -1.f : 1.f;
    drawPineDeco(W * 0.5f + sgn * 195.f, H + 20.f, 790.f, 460.f, sgn * 0.10f, seed + 50, false);
    drawPineDeco(W * 0.5f - sgn * 30.f,  H + 20.f, 1140.f, 640.f, sgn * 0.05f, seed, true);

    cv.save(outPath(dir, name));
    std::printf("  wrote %ls (%dx%d)\n", name, W, H);
}

// ============================================================================================================
//  14. ADVENT KEEPSAKE GARLAND CORD (1440 x 120) — scalloped gold ribbon + miniature evergreen swags & berries!
// ============================================================================================================
static void makeAdventGarland(Engine& eng, const std::wstring& dir) {
    const int W = 1440, H = 120;
    Canvas cv(eng, W, H, 2);
    // 12 keepsake hang anchors span x = 70 .. 1370 (spacing = 118.18 px)
    const float x0 = 70.f, x1 = 1370.f, yHook = 52.f;
    // Soft golden ambient cord halo
    for (int i = 0; i < 12; ++i) {
        float hx = x0 + (x1 - x0) * (float)i / 11.f;
        cv.glow(hx, yHook, 28.f, 18.f, hexC(0xF6D38B), 0.25f);
    }
    // Delicate scalloped evergreen pine swag + gold filament draping between each ornament hook!
    for (int i = 0; i < 11; ++i) {
        float ax = x0 + (x1 - x0) * (float)i / 11.f;
        float bx = x0 + (x1 - x0) * (float)(i + 1) / 11.f;
        std::vector<Pt> seg;
        for (int k = 0; k <= 18; ++k) {
            float u = (float)k / 18.f;
            seg.push_back({ax + (bx - ax) * u, yHook - 10.f + std::sin(u * PI) * 18.f});
        }
        cv.strokePoly(seg, hexC(0x134A3A, 0.90f), 9.5f, false);
        cv.strokePoly(seg, hexC(0x247A5C, 0.85f), 5.0f, false);
        cv.strokePoly(seg, hexC(0xF6D78E, 0.90f), 2.2f, false);
        // Little pine needle tufts + ruby holly berry cluster at midpoint of each scallop
        float mx = (ax + bx) * 0.5f, my = yHook + 8.f;
        cv.fillEllipse(mx - 4.f, my + 1.f, 3.2f, 3.2f, hexC(0xE02A3D));
        cv.fillEllipse(mx + 4.f, my + 1.f, 3.2f, 3.2f, hexC(0xE02A3D));
        cv.fillEllipse(mx, my - 3.f, 3.2f, 3.2f, hexC(0xFF4254));
        cv.fillEllipse(mx - 1.f, my - 4.f, 1.1f, 1.1f, hexC(0xFFFFFF, 0.85f));
    }
    // Tapering outer filigree tail swoops on left & right ends
    cv.strokePoly(catmullRom({{14, yHook - 24}, {40, yHook - 14}, {x0, yHook - 10}}, 8), hexC(0xF6D78E, 0.72f), 2.4f);
    cv.strokePoly(catmullRom({{x1, yHook - 10}, {1400, yHook - 14}, {1426, yHook - 24}}, 8), hexC(0xF6D78E, 0.72f), 2.4f);
    // Brass pin clasps right above each of the 12 hanging keepsakes
    for (int i = 0; i < 12; ++i) {
        float hx = x0 + (x1 - x0) * (float)i / 11.f;
        cv.fillEllipse(hx, yHook - 10.f, 5.5f, 5.5f, hexC(0xFFE394));
        cv.strokeEllipse(hx, yHook - 10.f, 5.5f, 5.5f, hexC(0xA87424), 1.4f);
        cv.line(hx, yHook - 5.f, hx, yHook + 6.f, hexC(0xF6D38B), 2.2f);
    }
    cv.save(outPath(dir, L"advent_garland.png"));
    std::printf("  wrote advent_garland.png (%dx%d)\n", W, H);
}

// ============================================================================================================
//  15. 12 BESPOKE ILLUSTRATED CHRISTMAS KEEPSAKE ORNAMENTS (orn_01.png .. orn_12.png, 220x220 @ 2x SS!)
// ============================================================================================================
static void makeChristmasOrnaments(Engine& eng, const std::wstring& dir) {
    const int S = 220;
    const float cx = 110.f;
    RGBA gold = hexC(0xFFE08C), goldDk = hexC(0xB87E26), crimson = hexC(0xE0263A), crimDk = hexC(0x8E1122);
    RGBA emerald = hexC(0x1E8A5E), emDk = hexC(0x0E4A34), snow = hexC(0xFAF6EE), snowSh = hexC(0xCFE0F2);

    auto drawHanger = [&](Canvas& cv, float topY = 38.f) {
        cv.strokeEllipse(cx, 18.f, 10.f, 10.f, goldDk, 4.6f);
        cv.strokeEllipse(cx, 18.f, 10.f, 10.f, gold, 2.6f);
        cv.line(cx, 27.f, cx, topY, gold, 3.6f);
        cv.fillRoundRect(cx - 10.f, topY - 4.f, 20.f, 9.f, 3.f, gold);
        cv.fillRect(cx - 8.f, topY - 2.f, 16.f, 2.5f, hexC(0xFFF9E0));
    };

    // ---- 01. VELVET CHRISTMAS STOCKING (SOCK)
    {
        Canvas cv(eng, S, S, 2);
        drawHanger(cv, 46.f);
        // Sculpted crimson velvet stocking curving joyfully right
        std::vector<Pt> sock = catmullRom({
            {78, 62}, {126, 62}, {128, 122}, {154, 140}, {168, 160}, {162, 186},
            {138, 198}, {100, 196}, {74, 182}, {66, 156}, {76, 128}
        }, 10, true);
        cv.fillPolyVGrad(sock, 60, 200, crimson, crimDk);
        cv.strokePoly(sock, gold, 2.8f, true);
        // Antique-gold knitted heel & toe patches
        cv.fillEllipse(78, 166, 14, 18, gold);
        cv.fillEllipse(154, 168, 15, 22, gold);
        // Re-clip crimson overlap line cleanly + white knit stitch dashes
        cv.line(84, 114, 122, 114, hexC(0xFFE394, 0.78f), 2.8f);
        // Fluffy snowy white fur cuff at top
        cv.fillRoundRect(66, 44, 72, 30, 14, snow);
        cv.fillRoundRect(68, 56, 68, 18, 9, snowSh);
        cv.fillEllipse(76, 56, 14, 12, snow);
        cv.fillEllipse(102, 54, 18, 13, snow);
        cv.fillEllipse(128, 56, 14, 12, snow);
        // Cute holly sprig pinned on cuff
        cv.fillPoly({{118, 64}, {132, 54}, {140, 64}, {128, 72}}, emerald);
        cv.fillPoly({{116, 64}, {104, 56}, {100, 68}, {112, 72}}, emerald);
        cv.fillEllipse(118, 65, 5.5f, 5.5f, hexC(0xFF2B3E));
        cv.fillEllipse(116.5f, 63.5f, 1.8f, 1.8f, hexC(0xFFFFFF, 0.90f));
        cv.save(outPath(dir, L"orn_01.png"));
    }

    // ---- 02. SPICED GINGERBREAD MAN
    {
        Canvas cv(eng, S, S, 2);
        drawHanger(cv, 44.f);
        RGBA gb1 = hexC(0xD4833E), gb2 = hexC(0x98511C), icing = hexC(0xFFFDF8);
        // Outstretched arms & legs + plump torso + round head (warm golden-brown cookie!)
        cv.line(54, 116, 166, 116, gb2, 34.f); cv.line(54, 116, 166, 116, gb1, 28.f);
        cv.line(96, 146, 72, 188, gb2, 32.f);  cv.line(96, 146, 72, 188, gb1, 26.f);
        cv.line(124, 146, 148, 188, gb2, 32.f); cv.line(124, 146, 148, 188, gb1, 26.f);
        cv.fillEllipse(cx, 132, 32, 36, gb1);
        cv.fillEllipse(cx, 74, 30, 29, gb1);
        cv.strokeEllipse(cx, 74, 30, 29, gb2, 2.8f);
        // Crisp white royal-icing wavy cuffs on wrists & ankles
        cv.line(60, 106, 60, 126, icing, 5.f);
        cv.line(160, 106, 160, 126, icing, 5.f);
        cv.line(66, 174, 86, 184, icing, 5.f);
        cv.line(154, 174, 134, 184, icing, 5.f);
        // Cheerful gingerbread face (icing eyes, rosy cheeks, wide happy icing smile!)
        cv.fillEllipse(98, 69, 4.8f, 4.8f, icing);  cv.fillEllipse(98, 69, 2.4f, 2.4f, hexC(0x2B160B));
        cv.fillEllipse(122, 69, 4.8f, 4.8f, icing); cv.fillEllipse(122, 69, 2.4f, 2.4f, hexC(0x2B160B));
        cv.fillEllipse(90, 79, 5.5f, 3.8f, hexC(0xF05868, 0.72f));
        cv.fillEllipse(130, 79, 5.5f, 3.8f, hexC(0xF05868, 0.72f));
        std::vector<Pt> smile;
        for (int k = 0; k <= 10; ++k) {
            float a = 0.2f * PI + (float)k / 10.f * 0.6f * PI;
            smile.push_back({cx + std::cos(a) * 14.f, 76.f + std::sin(a) * 11.f});
        }
        cv.strokePoly(smile, icing, 4.0f, false);
        // Cute crimson bowtie + emerald & ruby gumdrop buttons!
        cv.fillPoly({{cx, 105}, {cx - 17, 97}, {cx - 17, 113}}, crimson);
        cv.fillPoly({{cx, 105}, {cx + 17, 97}, {cx + 17, 113}}, crimson);
        cv.fillEllipse(cx, 105, 5.5f, 5.5f, gold);
        cv.fillEllipse(cx, 126, 7.5f, 7.5f, emerald); cv.fillEllipse(cx - 2, 124, 2.4f, 2.4f, icing);
        cv.fillEllipse(cx, 146, 7.5f, 7.5f, crimson); cv.fillEllipse(cx - 2, 144, 2.4f, 2.4f, icing);
        cv.save(outPath(dir, L"orn_02.png"));
    }

    // ---- 03. PEPPERMINT CANDY CANE
    {
        Canvas cv(eng, S, S, 2);
        drawHanger(cv, 42.f);
        // Graceful hooked candy-cane centerline
        std::vector<Pt> spine = catmullRom({
            {84, 192}, {92, 152}, {102, 112}, {112, 74}, {126, 52}, {148, 52}, {158, 70}, {150, 88}
        }, 12, false);
        cv.strokePoly(spine, hexC(0xC0D4E6), 31.f);
        cv.strokePoly(spine, snow, 26.f);
        // Alternating bold peppermint ruby stripes along the cane
        for (size_t i = 4; i + 5 < spine.size(); i += 11) {
            std::vector<Pt> seg(spine.begin() + i, spine.begin() + std::min(spine.size(), i + 6));
            cv.strokePoly(seg, crimson, 26.f);
        }
        // Subtle glossy white sheen along front edge
        cv.strokePoly(spine, hexC(0xFFFFFF, 0.32f), 8.f);
        // Pine sprig & gold-trimmed bow tied around the cane!
        cv.fillPoly({{104, 114}, {76, 98}, {86, 118}, {72, 128}, {102, 124}}, emerald);
        cv.fillPoly({{106, 114}, {136, 102}, {126, 120}, {140, 130}, {108, 124}}, emerald);
        cv.fillPoly({{104, 118}, {82, 106}, {82, 130}}, gold);
        cv.fillPoly({{104, 118}, {126, 106}, {126, 130}}, gold);
        cv.fillEllipse(104, 118, 7.5f, 7.5f, crimson);
        cv.save(outPath(dir, L"orn_03.png"));
    }

    // ---- 04. HOLIDAY HOLLY WREATH
    {
        Canvas cv(eng, S, S, 2);
        drawHanger(cv, 46.f);
        float wy = 122.f, R = 58.f;
        cv.strokeEllipse(cx, wy, R, R, emDk, 34.f);
        cv.strokeEllipse(cx, wy, R, R, emerald, 24.f);
        // Sculpted holly leaf scallops around the wreath
        for (int k = 0; k < 16; ++k) {
            float a = k * 2.f * PI / 16.f;
            float lx = cx + std::cos(a) * R, ly = wy + std::sin(a) * R;
            cv.fillEllipse(lx, ly, 12.f, 12.f, (k & 1) ? hexC(0x2EA672) : emerald);
        }
        // Golden ribbon spiral + clusters of glossy ruby berries
        cv.strokeEllipse(cx, wy, R, R, hexC(0xF6D38B, 0.72f), 3.6f);
        for (int k = 0; k < 8; ++k) {
            float a = k * PI * 0.25f + 0.2f;
            float bx = cx + std::cos(a) * R, by = wy + std::sin(a) * R;
            RGBA c = (k % 2 == 0) ? hexC(0xFF2D42) : gold;
            cv.fillEllipse(bx, by, 7.2f, 7.2f, c);
            cv.fillEllipse(bx - 2.f, by - 2.f, 2.2f, 2.2f, hexC(0xFFFFFF, 0.85f));
        }
        // Sculpted crimson velvet bow crowning the bottom!
        cv.fillPoly({{cx, wy + R - 2}, {cx - 28, wy + R - 18}, {cx - 24, wy + R + 12}}, crimson);
        cv.fillPoly({{cx, wy + R - 2}, {cx + 28, wy + R - 18}, {cx + 24, wy + R + 12}}, crimson);
        cv.line(cx - 4, wy + R + 2, cx - 18, wy + R + 28, crimDk, 9.f);
        cv.line(cx + 4, wy + R + 2, cx + 18, wy + R + 28, crimDk, 9.f);
        cv.fillEllipse(cx, wy + R - 2, 9.5f, 9.5f, hexC(0xFF4254));
        cv.save(outPath(dir, L"orn_04.png"));
    }

    // ---- 05. TWIN GOLDEN JINGLE BELLS
    {
        Canvas cv(eng, S, S, 2);
        drawHanger(cv, 46.f);
        auto drawBell = [&](float bx, float by, float tilt) {
            auto R = [&](float x, float y) -> Pt {
                float cs = std::cos(tilt), sn = std::sin(tilt);
                return {bx + x * cs - y * sn, by + x * sn + y * cs};
            };
            std::vector<Pt> body = catmullRom({
                R(-16, -34), R(0, -40), R(16, -34), R(26, 2), R(42, 34), R(36, 44),
                R(0, 48), R(-36, 44), R(-42, 34), R(-26, 2)
            }, 8, true);
            cv.fillPolyVGrad(body, by - 44, by + 50, hexC(0xFFF2B8), hexC(0xC48824));
            cv.strokePoly(body, goldDk, 2.6f, true);
            // Bell opening rim & clapper ball
            Pt cl = R(0, 48);
            cv.fillEllipse(cl.x, cl.y, 11.f, 11.f, hexC(0x8C5814));
            cv.fillEllipse(cl.x - 2.5f, cl.y - 2.5f, 3.5f, 3.5f, gold);
            // Specular highlight arc
            cv.line(R(-12, -20).x, R(-12, -20).y, R(-22, 22).x, R(-22, 22).y, hexC(0xFFFFFF, 0.72f), 5.f);
        };
        drawBell(82.f, 134.f, 0.34f);
        drawBell(138.f, 134.f, -0.34f);
        // Emerald holly leaves + bold crimson velvet bow tying both bells together!
        cv.fillPoly({{cx, 80}, {66, 60}, {74, 86}, {94, 88}}, emerald);
        cv.fillPoly({{cx, 80}, {154, 60}, {146, 86}, {126, 88}}, emerald);
        cv.fillPoly({{cx, 78}, {72, 56}, {70, 92}}, crimson);
        cv.fillPoly({{cx, 78}, {148, 56}, {150, 92}}, crimson);
        cv.fillEllipse(cx, 78, 11.f, 11.f, hexC(0xFF4254));
        cv.strokeEllipse(cx, 78, 11.f, 11.f, gold, 2.2f);
        cv.save(outPath(dir, L"orn_05.png"));
    }

    // ---- 06. WRAPPED CHRISTMAS GIFT BOX
    {
        Canvas cv(eng, S, S, 2);
        drawHanger(cv, 44.f);
        // Jewel emerald box body & overhanging lid
        cv.fillRoundRect(52, 92, 116, 102, 9, emerald);
        cv.fillRoundRect(52, 136, 116, 58, 8, emDk);
        cv.fillRoundRect(46, 78, 128, 28, 8, hexC(0x28A672));
        cv.strokePoly({{52, 106}, {168, 106}}, hexC(0x0B3424, 0.55f), 3.f);
        // Crimson & gold satin cross ribbons
        cv.fillRect(98, 78, 24, 116, crimson);
        cv.fillRect(52, 130, 116, 22, crimson);
        cv.fillRect(102, 78, 16, 116, gold);
        cv.fillRect(52, 134, 116, 14, gold);
        // Sculpted crimson & gold bow loops on top
        auto loopL = catmullRom({{cx, 80}, {72, 46}, {56, 62}, {78, 80}}, 8, true);
        auto loopR = catmullRom({{cx, 80}, {148, 46}, {164, 62}, {142, 80}}, 8, true);
        cv.fillPoly(loopL, crimson); cv.strokePoly(loopL, gold, 3.2f, true);
        cv.fillPoly(loopR, crimson); cv.strokePoly(loopR, gold, 3.2f, true);
        cv.fillEllipse(cx, 78, 11.f, 10.f, gold);
        cv.save(outPath(dir, L"orn_06.png"));
    }

    // ---- 07. FROSTY ALPINE SNOWMAN
    {
        Canvas cv(eng, S, S, 2);
        drawHanger(cv, 42.f);
        // Bottom & top snow spheres with crisp moonlit shading
        cv.fillEllipse(cx, 156, 46, 42, snowSh);
        cv.fillEllipse(cx - 5, 152, 38, 34, snow);
        cv.fillEllipse(cx, 96, 32, 30, snowSh);
        cv.fillEllipse(cx - 4, 93, 26, 24, snow);
        // Cute stick arms
        cv.line(68, 142, 42, 120, hexC(0x784828), 6.f);
        cv.line(152, 142, 178, 120, hexC(0x784828), 6.f);
        // Vibrant crimson scarf + gold stripe
        cv.fillRoundRect(76, 116, 68, 16, 8, crimson);
        cv.fillPoly({{122, 124}, {148, 136}, {142, 164}, {118, 154}}, crimson);
        cv.line(82, 124, 138, 124, gold, 3.2f);
        // Bright orange carrot nose, coal eyes, rosy cheeks & coal buttons
        cv.fillPoly({{cx + 2, 92}, {cx + 28, 98}, {cx + 2, 104}}, hexC(0xFF7B22));
        cv.fillEllipse(98, 86, 4.5f, 4.5f, hexC(0x121B2A));
        cv.fillEllipse(122, 86, 4.5f, 4.5f, hexC(0x121B2A));
        cv.fillEllipse(88, 97, 5.f, 3.5f, hexC(0xFF6B7B, 0.65f));
        cv.fillEllipse(cx, 146, 5.f, 5.f, hexC(0x121B2A));
        cv.fillEllipse(cx, 166, 5.f, 5.f, hexC(0x121B2A));
        // Classic charcoal top hat with ruby band & gold buckle
        cv.fillRoundRect(72, 66, 76, 11, 5, hexC(0x182436));
        cv.fillRoundRect(84, 38, 52, 32, 4, hexC(0x22324A));
        cv.fillRect(84, 58, 52, 9, crimson);
        cv.fillRoundRect(104, 57, 12, 11, 2, gold);
        cv.save(outPath(dir, L"orn_07.png"));
    }

    // ---- 08. RUBY & GOLD FILIGREE GLASS BAUBLE
    {
        Canvas cv(eng, S, S, 2);
        drawHanger(cv, 46.f);
        float by = 128.f, R = 64.f;
        // Crown ferrule cap
        cv.fillRoundRect(92, 46, 36, 22, 5, gold);
        cv.strokePoly({{92, 58}, {128, 58}}, goldDk, 2.5f);
        // Deep ruby Venetian glass sphere with layered highlights
        cv.fillEllipse(cx, by, R, R, crimDk);
        cv.fillEllipse(cx - 4, by - 4, R * 0.92f, R * 0.92f, crimson);
        cv.fillEllipse(cx - 12, by - 14, R * 0.65f, R * 0.65f, hexC(0xF84458, 0.72f));
        // Ornate golden filigree band & zigzag chevron around equator
        cv.fillRect(cx - R + 2, by - 16, (R - 2) * 2, 32, hexC(0xB87E26, 0.45f));
        std::vector<Pt> zig;
        for (int k = 0; k <= 8; ++k) {
            float zx = (cx - R + 8) + (float)k / 8.f * (2 * R - 16);
            float zy = by + ((k & 1) ? -14.f : 14.f);
            zig.push_back({zx, zy});
        }
        cv.strokePoly(zig, gold, 5.2f);
        for (int k = 0; k <= 8; ++k) cv.fillEllipse(zig[k].x, zig[k].y, 4.5f, 4.5f, hexC(0xFFF6D6));
        cv.strokeEllipse(cx, by, R, R, gold, 3.2f);
        // Glossy curved glass specular highlight
        cv.fillEllipse(cx - 26, by - 28, 16, 10, hexC(0xFFFFFF, 0.78f));
        cv.save(outPath(dir, L"orn_08.png"));
    }

    // ---- 09. DECORATED MINI CHRISTMAS TREE
    {
        Canvas cv(eng, S, S, 2);
        drawHanger(cv, 40.f);
        // Trunk & warm gold stand
        cv.fillRoundRect(98, 168, 24, 28, 4, hexC(0x6E3B20));
        cv.fillRoundRect(82, 188, 56, 12, 5, gold);
        // 3 lush emerald bough tiers
        float ys[3][2] = {{174, 120}, {136, 86}, {102, 54}};
        float ws[3] = {68.f, 54.f, 38.f};
        for (int i = 0; i < 3; ++i) {
            float by = ys[i][0], ty = ys[i][1], hw = ws[i];
            std::vector<Pt> poly = {{cx, ty}, {cx + hw, by}, {cx + hw * 0.45f, by - 4}, {cx, by + 4}, {cx - hw * 0.45f, by - 4}, {cx - hw, by}};
            cv.fillPolyVGrad(poly, ty, by, hexC(0x28A874), emDk);
            cv.strokePoly(poly, hexC(0xA8F0D0, 0.45f), 2.f, true);
            // Sweeping gold garland across tier
            cv.strokePoly(catmullRom({{cx - hw * 0.72f, by - 14}, {cx, by - 2}, {cx + hw * 0.72f, by - 14}}, 8), gold, 4.2f);
        }
        // Jewelled ornaments on tree
        Pt obs[6] = {{84, 158}, {136, 158}, {110, 146}, {92, 118}, {128, 118}, {110, 92}};
        RGBA ocs[6] = {crimson, hexC(0x4AB8FF), gold, hexC(0xFF5EC4), crimson, gold};
        for (int k = 0; k < 6; ++k) {
            cv.fillEllipse(obs[k].x, obs[k].y, 7.5f, 7.5f, ocs[k]);
            cv.fillEllipse(obs[k].x - 2, obs[k].y - 2, 2.5f, 2.5f, hexC(0xFFFFFF, 0.88f));
        }
        // Bright golden star topper
        std::vector<Pt> st;
        for (int p = 0; p < 10; ++p) {
            float a = -PI * 0.5f + p * PI / 5.f, r = (p & 1) ? 8.f : 20.f;
            st.push_back({cx + std::cos(a) * r, 52.f + std::sin(a) * r});
        }
        cv.fillPoly(st, hexC(0xFFF6C8)); cv.strokePoly(st, goldDk, 1.8f, true);
        cv.save(outPath(dir, L"orn_09.png"));
    }

    // ---- 10. SCANDINAVIAN NORDIC SNOWFLAKE MITTEN
    {
        Canvas cv(eng, S, S, 2);
        drawHanger(cv, 44.f);
        RGBA sap1 = hexC(0x2D76C8), sap2 = hexC(0x16427C);
        // Sculpted mitten palm + cozy thumb
        cv.fillRoundRect(68, 66, 86, 128, 42, sap1);
        cv.fillPolyVGrad(catmullRom({{68, 80}, {154, 80}, {154, 156}, {138, 192}, {84, 192}, {68, 156}}, 8, true), 76, 194, sap1, sap2);
        cv.fillPoly(catmullRom({{144, 112}, {178, 122}, {182, 146}, {162, 160}, {138, 146}}, 8, true), sap1);
        // Crimson festive knitted border stripe
        cv.fillRect(72, 154, 78, 16, crimson);
        cv.line(72, 154, 150, 154, gold, 3.f);
        cv.line(72, 170, 150, 170, gold, 3.f);
        // Fluffy ivory knitted cuff at top
        cv.fillRoundRect(60, 46, 102, 30, 14, snow);
        cv.fillRoundRect(62, 58, 98, 18, 9, snowSh);
        // Crisp 6-pointed golden Nordic snowflake emblem in center!
        float sx = 111.f, sy = 116.f;
        for (int k = 0; k < 3; ++k) {
            float a = k * PI / 3.f;
            cv.line(sx - std::cos(a) * 24, sy - std::sin(a) * 24, sx + std::cos(a) * 24, sy + std::sin(a) * 24, gold, 4.2f);
        }
        for (int k = 0; k < 6; ++k) {
            float a = k * PI / 3.f;
            float px = sx + std::cos(a) * 15, py = sy + std::sin(a) * 15;
            cv.line(px, py, px + std::cos(a + 0.7f) * 8, py + std::sin(a + 0.7f) * 8, gold, 2.8f);
            cv.line(px, py, px + std::cos(a - 0.7f) * 8, py + std::sin(a - 0.7f) * 8, gold, 2.8f);
        }
        cv.fillEllipse(sx, sy, 5.5f, 5.5f, snow);
        cv.save(outPath(dir, L"orn_10.png"));
    }

    // ---- 11. STEAMING HOT COCOA MUG
    {
        Canvas cv(eng, S, S, 2);
        drawHanger(cv, 44.f);
        // Rising curly warm steam wisps
        cv.strokePoly(catmullRom({{88, 84}, {80, 68}, {92, 54}, {84, 42}}, 8), hexC(0xEEF7FF, 0.78f), 4.2f);
        cv.strokePoly(catmullRom({{124, 82}, {132, 66}, {120, 52}, {128, 42}}, 8), hexC(0xEEF7FF, 0.72f), 4.0f);
        // Curved crimson mug handle on right
        cv.strokeEllipse(154, 140, 22, 26, crimDk, 14.f);
        cv.strokeEllipse(154, 140, 22, 26, crimson, 9.f);
        // Peppermint stir-stick peeking diagonally out of the cocoa!
        cv.line(124, 96, 152, 56, snow, 11.f);
        cv.line(128, 90, 134, 82, crimson, 11.f);
        cv.line(140, 74, 146, 65, crimson, 11.f);
        // Rich crimson enamel mug cylinder
        cv.fillRoundRect(56, 94, 96, 98, 14, crimson);
        cv.fillRoundRect(56, 144, 96, 48, 14, crimDk);
        cv.strokePoly({{58, 100}, {150, 100}}, gold, 3.2f);
        // Golden Nordic band across mug front + tiny star
        cv.fillRect(56, 132, 96, 22, hexC(0xB8182C));
        cv.line(56, 132, 152, 132, gold, 3.2f);
        cv.line(56, 154, 152, 154, gold, 3.2f);
        cv.fillEllipse(104, 143, 7.f, 7.f, gold);
        // Rich dark hot chocolate rim + plump floating white marshmallows!
        cv.fillEllipse(104, 96, 46, 13, snow);
        cv.fillEllipse(104, 96, 41, 10, hexC(0x522916));
        cv.fillRoundRect(76, 82, 18, 16, 5, snow);
        cv.fillRoundRect(98, 79, 20, 17, 5, snow);
        cv.fillRoundRect(118, 84, 16, 14, 5, snowSh);
        cv.save(outPath(dir, L"orn_11.png"));
    }

    // ---- 12. CROWNING JEWELLED CHRISTMAS STAR
    {
        Canvas cv(eng, S, S, 2);
        drawHanger(cv, 40.f);
        float sy = 122.f;
        cv.glow(cx, sy, 86.f, 86.f, hexC(0xFFE088), 0.50f);
        // 8-point sculpted antique-gold royal star (long cardinal + medium diagonal points)
        std::vector<Pt> st;
        for (int p = 0; p < 16; ++p) {
            float a = -PI * 0.5f + p * PI / 8.f;
            float r = (p & 1) ? 28.f : ((p % 4 == 0) ? 78.f : 56.f);
            st.push_back({cx + std::cos(a) * r, sy + std::sin(a) * r});
        }
        cv.fillPolyVGrad(st, sy - 78, sy + 78, hexC(0xFFF6C6), hexC(0xD49328));
        cv.strokePoly(st, hexC(0xFFFDF0), 2.8f, true);
        // Faceted inner star bevels + ruby cabochon jewel center
        for (int p = 0; p < 8; ++p) {
            float a = -PI * 0.5f + p * PI / 4.f;
            float r = (p & 1) ? 54.f : 74.f;
            cv.line(cx, sy, cx + std::cos(a) * r, sy + std::sin(a) * r, hexC(0xFFFDF2, 0.72f), 2.2f);
        }
        cv.fillEllipse(cx, sy, 18.f, 18.f, goldDk);
        cv.fillEllipse(cx, sy, 14.f, 14.f, crimson);
        cv.fillEllipse(cx - 4.f, sy - 4.f, 4.5f, 4.5f, hexC(0xFFFFFF, 0.88f));
        cv.save(outPath(dir, L"orn_12.png"));
    }

    std::printf("  wrote orn_01.png .. orn_12.png (12 bespoke Christmas keepsakes, %dx%d)\n", S, S);
}

// ============================================================================================================
//  16. CHRISTMAS DAY ALPINE SKY CELEBRATION SPARKLES (1920 x 620 — flanks left & right peaks, keeps center crisp!)
// ============================================================================================================
static void makeXmasSparkles(Engine& eng, const std::wstring& dir) {
    const int W = 1920, H = 620;
    Canvas cv(eng, W, H, 1);

    auto drawBurst = [&](float cx, float cy, float R, RGBA col, RGBA col2, int rays) {
        cv.glow(cx, cy, R * 1.15f, R * 1.15f, col, 0.34f);
        for (int i = 0; i < rays; ++i) {
            float a = (float)i / rays * 2.f * PI + 0.15f;
            float len = R * (0.68f + 0.32f * hashf(i * 13 + (int)cx, 7));
            float ex = cx + std::cos(a) * len, ey = cy + std::sin(a) * len;
            RGBA rc = (i % 2 == 0) ? col : col2;
            cv.line(cx + std::cos(a) * (R * 0.14f), cy + std::sin(a) * (R * 0.14f), ex, ey, {rc.r, rc.g, rc.b, 0.72f}, 2.2f);
            cv.glow(ex, ey, 11.f, 11.f, rc, 0.78f);
            cv.fillEllipse(ex, ey, 2.8f, 2.8f, hexC(0xFFFFFF, 0.92f));
        }
        cv.fillEllipse(cx, cy, 5.f, 5.f, hexC(0xFFFDF4, 0.95f));
    };

    // Tasteful golden, crimson-rose, and aurora-mint starbursts blooming in the open Alpine sky BELOW both flank cards and ABOVE the village!
    // (Canvas 1920x620 placed centered at y=0.52 -> screen y = 0.23..0.80, so canvas y = 260..470 lands cleanly at screen y = 0.46..0.66!)
    drawBurst(235.f,  355.f, 88.f, hexC(0xFFE088), hexC(0xFF4C64), 18);
    drawBurst(455.f,  310.f, 62.f, hexC(0x6CE8D5), hexC(0xFFE6A4), 14);
    drawBurst(1685.f, 345.f, 92.f, hexC(0xFFE088), hexC(0xFF4C64), 18);
    drawBurst(1465.f, 305.f, 64.f, hexC(0x6CE8D5), hexC(0xFFE6A4), 14);
    drawBurst(110.f,  290.f, 46.f, hexC(0xFF5C72), hexC(0xFFE8A4), 12);
    drawBurst(1810.f, 285.f, 48.f, hexC(0xFF5C72), hexC(0xFFE8A4), 12);

    // Delicate floating champagne stardust glints across the Alpine sky flanks
    for (int i = 0; i < 65; ++i) {
        float x = hashf(i, 401) * W;
        if (x > 560.f && x < 1360.f) continue; // keep center typography pristine!
        float y = 230.f + hashf(i, 402) * 260.f;
        float r = 2.0f + hashf(i, 403) * 4.5f;
        RGBA c = (i % 3 == 0) ? hexC(0xFFE494) : ((i % 3 == 1) ? hexC(0xFF586E) : hexC(0x6CE8D5));
        cv.glow(x, y, r * 3.5f, r * 3.5f, c, 0.55f);
        cv.fillEllipse(x, y, r * 0.55f, r * 0.55f, hexC(0xFFFFFF, 0.88f));
    }

    cv.save(outPath(dir, L"xmas_sparkles.png"));
    std::printf("  wrote xmas_sparkles.png (%dx%d)\n", W, H);
}

// ============================================================================================================
//  17. CRYSTALLINE SNOWFLAKES LAYER (1920 x 1080 seamlessly tiling — true 6-fold hexagonal frost crystals!)
// ============================================================================================================
static void makeSnowCrystals(Engine& eng, const std::wstring& dir) {
    const int W = 1920, H = 1080;
    Canvas cv(eng, W, H, 2);

    auto drawCrystalFlake = [&](float cx, float cy, float R, float rot, float alpha, bool warmTint) {
        RGBA halo = warmTint ? hexC(0xFFF0C8, alpha * 0.45f) : hexC(0xB8ECFF, alpha * 0.52f);
        RGBA arm  = hexC(0xF6FCFF, alpha);
        RGBA core = hexC(0xFFFFFF, std::min(1.f, alpha * 1.15f));
        cv.glow(cx, cy, R * 1.55f, R * 1.55f, halo, 0.72f);

        float thick = std::max(1.1f, R * 0.085f);
        // 6 symmetrical primary dendrite branches + nested 60-degree crystal side-needles!
        for (int k = 0; k < 6; ++k) {
            float a = rot + k * PI / 3.f;
            float dx = std::cos(a), dy = std::sin(a);
            cv.line(cx, cy, cx + dx * R, cy + dy * R, arm, thick);
            // Outer diamond tip glint
            if (R >= 11.f) {
                float tx = cx + dx * R, ty = cy + dy * R;
                cv.fillEllipse(tx, ty, thick * 0.85f, thick * 0.85f, core);
            }
            // Two tiers of 60-degree hexagonal fern-crystal branches
            float fracs[2] = {0.42f, 0.70f};
            float lens[2]  = {0.36f, 0.25f};
            for (int b = 0; b < 2; ++b) {
                float bx = cx + dx * (R * fracs[b]), by = cy + dy * (R * fracs[b]);
                float bl = R * lens[b];
                for (float sgn : {-1.f, 1.f}) {
                    float ba = a + sgn * (PI / 3.f);
                    cv.line(bx, by, bx + std::cos(ba) * bl, by + std::sin(ba) * bl, arm, thick * 0.78f);
                }
            }
        }
        // Faceted inner hexagonal crystal ring + diamond center
        std::vector<Pt> hex;
        for (int k = 0; k < 6; ++k) {
            float a = rot + k * PI / 3.f + PI / 6.f;
            hex.push_back({cx + std::cos(a) * (R * 0.28f), cy + std::sin(a) * (R * 0.28f)});
        }
        cv.strokePoly(hex, core, thick * 0.72f, true);
        cv.fillEllipse(cx, cy, thick * 1.1f, thick * 1.1f, core);
    };

    const int N = 72;
    for (int i = 0; i < N; ++i) {
        float x = hashf(i, 501) * W;
        float y = hashf(i, 502) * H;
        float r = 7.5f + 16.5f * std::pow(hashf(i, 503), 1.6f); // crisp 7.5px .. 24px showcase frost crystals!
        float rot = hashf(i, 504) * PI / 3.f;
        float a = 0.42f + 0.46f * hashf(i, 505);
        bool warm = (i % 5 == 0);
        // Seamless vertical wrap so 2 scrolling copies tile with zero jump!
        for (int wrap = -1; wrap <= 1; ++wrap) {
            float yy = y + wrap * H;
            if (yy < -r * 2.5f || yy > H + r * 2.5f) continue;
            drawCrystalFlake(x, yy, r, rot, a, warm);
        }
    }

    cv.save(outPath(dir, L"snow_crystals.png"));
    std::printf("  wrote snow_crystals.png (%dx%d, %d 6-fold crystals)\n", W, H, N);
}

// ============================================================================================================
//  18. FROZEN CRYSTALLINE ALPINE ICE LAKE RINK (3840 x 320 — overlays fjord below horizon gradually!)
// ============================================================================================================
static void makeLakeIce(Engine& eng, const std::wstring& dir) {
    const int W = 3840, H = 320;
    Canvas cv(eng, W, H, 2);

    // 1. Bright, gleaming translucent crystalline alpine ice surface (reflects village glow brightly while keeping reflections clear!)
    cv.fillPolyVGrad({{0, 6}, {(float)W, 6}, {(float)W, (float)H}, {0, (float)H}}, 6.f, (float)H,
                     hexC(0xD8F2FF, 0.52f), hexC(0x7AB4DC, 0.24f));
    // Luminous polished frozen skating rink glow right in front of the bridge & village square!
    cv.glow(W * 0.50f, H * 0.38f, 1380.f, 135.f, hexC(0xE8F7FF), 0.56f);
    cv.glow(W * 0.50f, H * 0.34f,  860.f,  84.f, hexC(0xFFF6DE), 0.44f);
    cv.glow(W * 0.26f, H * 0.26f,  620.f,  72.f, hexC(0xFFE5A8), 0.34f);
    cv.glow(W * 0.74f, H * 0.26f,  620.f,  72.f, hexC(0xFFE5A8), 0.36f);

    // 2. Sculpted frozen snow-and-ice crystalline bank rim along the top shoreline
    std::vector<Pt> rim = {{0, 0}};
    for (int i = 0; i <= 40; ++i) {
        float u = (float)i / 40.f;
        float ry = 18.f + 10.f * std::sin(u * 18.f) + 8.f * hashf(i, 611);
        rim.push_back({u * W, ry});
    }
    rim.push_back({(float)W, 0});
    cv.fillPolyVGrad(rim, 0.f, 34.f, hexC(0xEAF6FF, 0.88f), hexC(0x9ED0F2, 0.12f));

    // 3. Delicate crystalline ice fractures & frost crystal starburst patches etched into the frozen surface!
    for (int i = 0; i < 28; ++i) {
        float fx = 280.f + hashf(i, 621) * (W - 560.f);
        float fy = 36.f + hashf(i, 622) * (H - 80.f);
        float len = 45.f + hashf(i, 623) * 145.f;
        float ang = (hashf(i, 624) - 0.5f) * 0.55f;
        Pt p0 = {fx, fy}, p1 = {fx + std::cos(ang) * len, fy + std::sin(ang) * len * 0.35f};
        cv.line(p0.x, p0.y, p1.x, p1.y, hexC(0xE8F8FF, 0.34f), 1.6f);
        // Secondary crystalline branch crack
        float ba = ang + (hashf(i, 625) > 0.5f ? 0.48f : -0.48f);
        Pt pm = {(p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f};
        cv.line(pm.x, pm.y, pm.x + std::cos(ba) * len * 0.48f, pm.y + std::sin(ba) * len * 0.22f, hexC(0xDFF4FF, 0.25f), 1.2f);
    }

    // 4. Graceful carved figure-8 & sweeping skate-blade swirl arcs across the frozen skating rink!
    for (int s = 0; s < 14; ++s) {
        float cx = 920.f + s * 148.f + (hashf(s, 631) - 0.5f) * 80.f;
        float cy = 62.f + hashf(s, 632) * 135.f;
        float rx = 75.f + hashf(s, 633) * 110.f;
        float ry = 14.f + hashf(s, 634) * 20.f;
        std::vector<Pt> arc;
        float a0 = hashf(s, 635) * PI, a1 = a0 + PI * (0.65f + 0.55f * hashf(s, 636));
        for (int k = 0; k <= 16; ++k) {
            float a = a0 + (a1 - a0) * (float)k / 16.f;
            arc.push_back({cx + std::cos(a) * rx, cy + std::sin(a) * ry});
        }
        cv.strokePoly(arc, hexC(0xFFFFFF, 0.32f), 1.8f, false);
    }

    // 5. Specular moonlit & festive crystal diamond glints twinkling across the ice sheet
    for (int i = 0; i < 65; ++i) {
        float gx = 180.f + hashf(i, 641) * (W - 360.f);
        float gy = 26.f + hashf(i, 642) * (H - 54.f);
        float r = 3.f + hashf(i, 643) * 6.f;
        RGBA gc = (i % 4 == 0) ? hexC(0xFFE8A4) : hexC(0xDFF6FF);
        cv.glow(gx, gy, r * 3.f, r * 1.4f, gc, 0.42f);
        cv.line(gx - r, gy, gx + r, gy, hexC(0xFFFFFF, 0.65f), 1.2f);
        cv.line(gx, gy - r * 0.55f, gx, gy + r * 0.55f, hexC(0xFFFFFF, 0.65f), 1.2f);
    }

    cv.save(outPath(dir, L"lake_ice.png"));
    std::printf("  wrote lake_ice.png (%dx%d)\n", W, H);
}

// ============================================================================================================
//  19. LIVE ANIMATED ICE-SKATING KIDS SPRITES (skater_01..04.png, 240x240 @ 2x SS — glide across frozen lake!)
// ============================================================================================================
static void makeSkaters(Engine& eng, const std::wstring& dir) {
    const int S = 240;

    // Reusable storybook skating kid renderer with crisp winter outfit, fluttering scarf, silver skates & soft ice reflection!
    auto drawKidSkater = [&](Canvas& cv, float cx, float footY, float sc, RGBA coat, RGBA pants, RGBA scarf, RGBA hat, bool faceRight, bool twirl) {
        float dir = faceRight ? 1.f : -1.f;
        auto P = [&](float dx, float dy) -> Pt { return {cx + dir * dx * sc, footY + dy * sc}; };

        // Soft ice contact shadow + subtle mirrored reflection below blades
        cv.glow(cx, footY + 6.f * sc, 46.f * sc, 12.f * sc, hexC(0x0B1E34), 0.34f);
        cv.fillEllipse(cx, footY + 18.f * sc, 24.f * sc, 16.f * sc, {coat.r, coat.g, coat.b, 0.20f});
        // Crisp trailing white skate-ice spray behind back blade!
        for (int k = 0; k < 5; ++k) {
            Pt sp = P(-26.f - k * 8.f, -2.f - k * 3.f);
            cv.fillEllipse(sp.x, sp.y, (3.2f - k * 0.4f) * sc, (2.2f - k * 0.3f) * sc, hexC(0xEAF8FF, 0.78f - k * 0.12f));
        }
        // Dynamic gliding legs + gleaming silver ice skates!
        Pt hip = P(-2, -48), kneeF = P(12, -26), footF = P(18, -5);
        Pt kneeB = P(twirl ? -16.f : -18.f, -28), footB = P(twirl ? -26.f : -32.f, twirl ? -12.f : -16.f);
        cv.line(hip.x, hip.y, kneeB.x, kneeB.y, pants, 11.f * sc);
        cv.line(kneeB.x, kneeB.y, footB.x, footB.y, pants, 9.5f * sc);
        cv.line(hip.x, hip.y, kneeF.x, kneeF.y, pants, 11.f * sc);
        cv.line(kneeF.x, kneeF.y, footF.x, footF.y, pants, 9.5f * sc);
        // Boots + shining silver skate blades
        for (Pt fp : {footB, footF}) {
            cv.fillRoundRect(fp.x - 8.f * sc, fp.y - 7.f * sc, 17.f * sc, 10.f * sc, 3.f * sc, hexC(0x2A1B16));
            cv.line(fp.x - 10.f * sc, fp.y + 5.f * sc, fp.x + 13.f * sc, fp.y + 5.f * sc, hexC(0xE8F6FF), 2.8f * sc);
        }
        // Cozy flared winter coat + fur hem!
        std::vector<Pt> torso = {P(-12, -92), P(14, -92), P(22, -44), P(-20, -44)};
        cv.fillPolyVGrad(torso, footY - 94.f * sc, footY - 42.f * sc, lerpC(coat, hexC(0xFFFFFF), 0.12f), lerpC(coat, hexC(0x000000), 0.25f));
        cv.line(P(-20, -44).x, P(-20, -44).y, P(22, -44).x, P(22, -44).y, hexC(0xFAF4E8), 5.f * sc);
        // Joyful outstretched arms + mittens!
        Pt sh = P(4, -84);
        Pt handF = P(twirl ? 32.f : 36.f, twirl ? -104.f : -78.f);
        Pt handB = P(twirl ? -32.f : -30.f, twirl ? -98.f : -70.f);
        cv.line(sh.x, sh.y, handB.x, handB.y, coat, 10.f * sc);
        cv.line(sh.x, sh.y, handF.x, handF.y, coat, 10.f * sc);
        cv.fillEllipse(handB.x, handB.y, 6.f * sc, 6.f * sc, scarf);
        cv.fillEllipse(handF.x, handF.y, 6.f * sc, 6.f * sc, scarf);
        // Fluttering winter scarf streaming back in the crisp breeze!
        cv.strokePoly(catmullRom({P(-6, -90), P(-26, -88), P(-44, -96), P(-56, -86)}, 8), scarf, 9.5f * sc);
        cv.strokePoly(catmullRom({P(-6, -90), P(-26, -88), P(-44, -96), P(-56, -86)}, 8), hexC(0xFFF3CA, 0.55f), 2.5f * sc);
        cv.fillRoundRect(P(-14, -95).x, P(-14, -95).y, 28.f * sc, 11.f * sc, 5.f * sc, scarf);
        // Happy smiling head with rosy cheeks!
        Pt hd = P(2, -110);
        cv.fillEllipse(hd.x, hd.y, 16.f * sc, 16.f * sc, hexC(0xFCD6BA));
        cv.fillEllipse(hd.x + dir * 7.f * sc, hd.y + 2.f * sc, 4.f * sc, 2.8f * sc, hexC(0xFF6878, 0.65f));
        cv.fillEllipse(hd.x + dir * 6.f * sc, hd.y - 3.f * sc, 2.2f * sc, 2.2f * sc, hexC(0x18141C));
        // Knitted winter beanie + snowy pom-pom!
        cv.fillPoly(catmullRom({P(-16, -112), P(-10, -134), P(14, -134), P(19, -112)}, 8, true), hat);
        cv.fillRoundRect(P(-18, -116).x, P(-18, -116).y, 36.f * sc, 9.f * sc, 4.f * sc, hexC(0xFAF4E8));
        cv.fillEllipse(P(-8, -138).x, P(-8, -138).y, 7.5f * sc, 7.5f * sc, hexC(0xFAF4E8));
    };

    // Skater 1: Joyful kid in Ruby coat & Gold scarf gliding right
    {
        Canvas cv(eng, S, S, 2);
        cv.glow(120, 128, 72, 60, hexC(0xFFE08C), 0.22f);
        drawKidSkater(cv, 122, 186, 1.05f, hexC(0xE02A3D), hexC(0x1A2E4C), hexC(0xFFE088), hexC(0xE02A3D), true, false);
        cv.save(outPath(dir, L"skater_01.png"));
    }
    // Skater 2: Kid twirling happily in Emerald coat & Crimson scarf
    {
        Canvas cv(eng, S, S, 2);
        cv.glow(120, 128, 72, 60, hexC(0x6CE8D5), 0.24f);
        drawKidSkater(cv, 118, 186, 1.02f, hexC(0x1E9A68), hexC(0x182842), hexC(0xFF3E54), hexC(0xFFE088), false, true);
        cv.save(outPath(dir, L"skater_02.png"));
    }
    // Skater 3: Two happy kids skating hand-in-hand (Sapphire & Berry-Pink coats!)
    {
        Canvas cv(eng, S, S, 2);
        cv.glow(120, 134, 96, 60, hexC(0xFFE08C), 0.24f);
        drawKidSkater(cv, 84,  188, 0.86f, hexC(0x2D7BE0), hexC(0x16243C), hexC(0xFFE088), hexC(0xE02A3D), true, false);
        drawKidSkater(cv, 156, 188, 0.84f, hexC(0xE64888), hexC(0x1A243C), hexC(0x6CE8D5), hexC(0x2D7BE0), false, false);
        cv.save(outPath(dir, L"skater_03.png"));
    }
    // Skater 4: Kid in Amber-Gold coat pulling a wooden alpine sled carrying a giggling toddler & gift box!
    {
        Canvas cv(eng, S, S, 2);
        cv.glow(120, 136, 98, 58, hexC(0xFFE08C), 0.24f);
        // Wooden sled with curled metal runners on left
        cv.glow(72, 188, 52, 12, hexC(0x0B1E34), 0.32f);
        cv.strokePoly(catmullRom({{28, 188}, {108, 188}, {122, 174}, {112, 166}}, 8), hexC(0xDCEEFD), 4.5f);
        cv.fillRoundRect(34, 168, 76, 10, 4, hexC(0x9E5228));
        cv.line(48, 178, 48, 188, hexC(0x783C1C), 4.f);
        cv.line(94, 178, 94, 188, hexC(0x783C1C), 4.f);
        // Little gift parcel on back of sled + happy toddler in royal blue snowsuit!
        cv.fillRoundRect(38, 146, 22, 22, 3, hexC(0xE02A3D));
        cv.fillRect(46, 146, 6, 22, hexC(0xFFE088));
        cv.fillEllipse(82, 152, 17, 19, hexC(0x2D7BE0));
        cv.fillEllipse(84, 128, 12, 12, hexC(0xFCD6BA));
        cv.fillPoly({{70, 124}, {84, 108}, {96, 124}}, hexC(0xE02A3D));
        cv.fillEllipse(84, 108, 5.f, 5.f, hexC(0xFAF4E8));
        // Rope to older sibling skating happily ahead!
        cv.line(118, 170, 156, 136, hexC(0xFFE088), 2.8f);
        drawKidSkater(cv, 168, 188, 0.88f, hexC(0xE6A428), hexC(0x18263C), hexC(0xE02A3D), hexC(0x1E9A68), true, false);
        cv.save(outPath(dir, L"skater_04.png"));
    }
    std::printf("  wrote skater_01..04.png (4 animated skating kid sprites, %dx%d)\n", S, S);
}

// ============================================================================================================
//  20. PROGRESSIVE HAPPY VILLAGER CROWDS WITH TASKS (people_stage1..3.png, 3840x720 aligned to village_mid!)
// ============================================================================================================
static void makeVillagePeople(Engine& eng, const std::wstring& dir) {
    const int W = 3840, H = 720;
    const float base = 668.f;

    enum Task { T_WALK, T_LANTERN, T_GIFTS, T_CAROLER, T_WAVE, T_COCOA, T_SNOWBALL, T_VENDOR, T_LADDER };

    // Storybook Alpine villager figure with distinct festive winter outfit & active task!
    auto drawVillager = [&](Canvas& cv, float x, float footY, float h, RGBA coat, RGBA scarf, RGBA hat, Task task, bool right) {
        float d = right ? 1.f : -1.f;
        float sc = h / 46.f;
        // Soft ground shadow on snow
        cv.fillEllipse(x, footY + 1.5f * sc, 9.f * sc, 3.f * sc, hexC(0x06101E, 0.40f));
        // Boots & dark winter trousers
        cv.line(x - 3.5f * sc, footY - 14.f * sc, x - 4.5f * sc, footY, hexC(0x162234), 4.2f * sc);
        cv.line(x + 3.5f * sc, footY - 14.f * sc, x + 4.5f * sc, footY, hexC(0x162234), 4.2f * sc);
        // Sculpted flared winter parka / coat
        std::vector<Pt> body = {
            {x - 5.5f * sc, footY - 33.f * sc}, {x + 5.5f * sc, footY - 33.f * sc},
            {x + 8.5f * sc, footY - 12.f * sc}, {x - 8.5f * sc, footY - 12.f * sc}
        };
        cv.fillPoly(body, coat);
        cv.line(x - 8.f * sc, footY - 12.5f * sc, x + 8.f * sc, footY - 12.5f * sc, hexC(0xFAF4E8, 0.85f), 2.2f * sc);
        // Scarf + fluttering tail
        cv.fillRoundRect(x - 6.5f * sc, footY - 35.f * sc, 13.f * sc, 4.5f * sc, 2.f * sc, scarf);
        cv.line(x - d * 3.f * sc, footY - 33.f * sc, x - d * 9.f * sc, footY - 25.f * sc, scarf, 3.2f * sc);
        // Head + knitted winter hat & snowy pom-pom
        float hy = footY - 40.f * sc;
        cv.fillEllipse(x, hy, 5.8f * sc, 5.8f * sc, hexC(0xFCD6BA));
        cv.fillPoly({{x - 6.5f * sc, hy - 1.f * sc}, {x, hy - 10.f * sc}, {x + 6.5f * sc, hy - 1.f * sc}}, hat);
        cv.fillEllipse(x, hy - 10.5f * sc, 2.6f * sc, 2.6f * sc, hexC(0xFAF4E8));

        // Task-specific arms & props!
        float sy = footY - 30.f * sc;
        if (task == T_LANTERN) {
            cv.line(x + d * 4 * sc, sy, x + d * 13 * sc, sy + 2 * sc, coat, 3.8f * sc);
            float lx = x + d * 14 * sc, ly = sy + 9 * sc;
            cv.glow(lx, ly, 20.f * sc, 20.f * sc, hexC(0xFFD678), 0.78f);
            cv.fillRoundRect(lx - 3.2f * sc, ly - 4.f * sc, 6.4f * sc, 8.f * sc, 1.5f * sc, hexC(0xFFF3C6));
        } else if (task == T_GIFTS) {
            cv.line(x + d * 4 * sc, sy, x + d * 12 * sc, sy + 4 * sc, coat, 3.8f * sc);
            float gx = x + d * 11 * sc;
            cv.fillRoundRect(gx - 6 * sc, sy - 2 * sc, 12 * sc, 10 * sc, 1.5f * sc, hexC(0xE02A3D));
            cv.fillRect(gx - 1.5f * sc, sy - 2 * sc, 3 * sc, 10 * sc, hexC(0xFFE088));
            cv.fillRoundRect(gx - 5 * sc, sy - 11 * sc, 10 * sc, 9 * sc, 1.5f * sc, hexC(0x24A874));
            cv.fillRect(gx - 1.2f * sc, sy - 11 * sc, 2.4f * sc, 9 * sc, hexC(0xFFE088));
        } else if (task == T_CAROLER) {
            cv.line(x + d * 4 * sc, sy, x + d * 11 * sc, sy + 3 * sc, coat, 3.6f * sc);
            cv.fillPoly({{x + d * 8 * sc, sy - 1 * sc}, {x + d * 15 * sc, sy - 3 * sc}, {x + d * 14 * sc, sy + 6 * sc}, {x + d * 7 * sc, sy + 6 * sc}}, hexC(0xFAF4E8));
        } else if (task == T_WAVE) {
            cv.line(x - 4 * sc, sy, x - 12 * sc, sy - 10 * sc, coat, 3.6f * sc);
            cv.line(x + 4 * sc, sy, x + 12 * sc, sy - 11 * sc, coat, 3.6f * sc);
            cv.fillEllipse(x + 12 * sc, sy - 11 * sc, 2.5f * sc, 2.5f * sc, scarf);
            cv.glow(x + 12 * sc, sy - 14 * sc, 14.f * sc, 14.f * sc, hexC(0xFFE494), 0.65f);
        } else if (task == T_COCOA) {
            cv.line(x + d * 4 * sc, sy, x + d * 10 * sc, sy + 3 * sc, coat, 3.6f * sc);
            cv.fillRoundRect(x + d * 8 * sc, sy, 5.5f * sc, 6.f * sc, 1.f * sc, hexC(0xE02A3D));
            cv.line(x + d * 11 * sc, sy - 1 * sc, x + d * 11 * sc, sy - 6 * sc, hexC(0xFFFFFF, 0.72f), 1.4f * sc);
        } else if (task == T_SNOWBALL) {
            cv.line(x - d * 4 * sc, sy, x - d * 11 * sc, sy - 8 * sc, coat, 3.6f * sc);
            cv.line(x + d * 4 * sc, sy, x + d * 12 * sc, sy - 5 * sc, coat, 3.6f * sc);
            cv.fillEllipse(x + d * 13 * sc, sy - 6 * sc, 3.5f * sc, 3.5f * sc, hexC(0xFFFFFF));
        } else if (task == T_LADDER) {
            cv.line(x + d * 4 * sc, sy, x + d * 11 * sc, sy - 12 * sc, coat, 3.8f * sc);
            cv.glow(x + d * 12 * sc, sy - 13 * sc, 14.f * sc, 14.f * sc, hexC(0xFFE088), 0.80f);
        }
    };

    const RGBA coats[] = {
        hexC(0xDC283C), hexC(0x1E8F64), hexC(0x2E74C8), hexC(0xE29E26),
        hexC(0xC23C7A), hexC(0x289EA8), hexC(0x8848C2), hexC(0xD85A34)
    };
    const RGBA scarves[] = {hexC(0xFFE088), hexC(0xFAF4E8), hexC(0xFF4254), hexC(0x6CE8D5), hexC(0x52C8FF)};

    // ---------------------------------------------------------------- PEOPLE STAGE 1 (Early/Mid Dec: ~11 villagers preparing!)
    {
        Canvas cv(eng, W, H, 2);
        // 1. Villager on wooden ladder hanging fairy lights on Chalet 2 (x = 710) & Chalet 8 (x = 3142)
        for (float lx : {712.f, 3144.f}) {
            cv.line(lx - 14, base + 6, lx - 4, base - 95, hexC(0x8A5228), 3.2f);
            cv.line(lx + 4,  base + 6, lx + 14, base - 95, hexC(0x8A5228), 3.2f);
            for (int r = 0; r < 6; ++r) {
                float ry = base - 8.f - r * 15.f;
                float rx = lx - 13.f + r * 1.6f;
                cv.line(rx, ry, rx + 18.f, ry, hexC(0xA66836), 2.4f);
            }
            drawVillager(cv, lx + 2.f, base - 44.f, 44.f, coats[0], scarves[0], coats[1], T_LADDER, true);
        }
        // 2. Two villagers carrying a freshly cut snowy pine tree across the snow toward the square!
        drawVillager(cv, 2610.f, base + 12.f, 45.f, coats[2], scarves[1], coats[0], T_WALK, true);
        drawVillager(cv, 2678.f, base + 12.f, 44.f, coats[3], scarves[2], coats[2], T_WALK, true);
        cv.fillPoly({{2598, base - 10}, {2692, base - 22}, {2686, base - 4}, {2628, base - 2}}, hexC(0x165E44));
        cv.line(2605, base - 12, 2688, base - 16, hexC(0xDCEEFD, 0.78f), 4.f);
        // 3. Strolling couple arm-in-arm across the stone bridge carrying a glowing lantern!
        float brY = base - 58.f;
        drawVillager(cv, 1855.f, brY, 40.f, coats[0], scarves[0], coats[4], T_LANTERN, true);
        drawVillager(cv, 1878.f, brY, 39.f, coats[1], scarves[1], coats[0], T_WALK, true);
        // 4. Parent & child starting to roll snow by the bridge!
        drawVillager(cv, 2340.f, base + 12.f, 44.f, coats[4], scarves[0], coats[2], T_WALK, true);
        drawVillager(cv, 2394.f, base + 12.f, 30.f, coats[5], scarves[2], coats[0], T_SNOWBALL, false);
        // 5. Villager walking with a warm lantern near the Gothic Chapel
        drawVillager(cv, 575.f, base + 10.f, 44.f, coats[2], scarves[0], coats[0], T_LANTERN, true);
        drawVillager(cv, 1225.f, base + 10.f, 43.f, coats[1], scarves[1], coats[3], T_LANTERN, false);

        cv.save(outPath(dir, L"people_stage1.png"));
        std::printf("  wrote people_stage1.png (%dx%d)\n", W, H);
    }

    // ---------------------------------------------------------------- PEOPLE STAGE 2 (Mid/Late Dec: +24 bustling market shoppers, carolers & kids!)
    {
        Canvas cv(eng, W, H, 2);
        float brY = base - 58.f;
        // 1. Friendly vendors behind all 3 Christmas Market stalls + happy shoppers drinking hot cocoa!
        drawVillager(cv, 1476.f, base - 20.f, 36.f, coats[0], scarves[1], coats[0], T_VENDOR, true);
        drawVillager(cv, 1456.f, base + 14.f, 42.f, coats[2], scarves[0], coats[4], T_COCOA, true);
        drawVillager(cv, 1502.f, base + 14.f, 31.f, coats[3], scarves[2], coats[1], T_GIFTS, false);

        drawVillager(cv, 2800.f, base - 22.f, 36.f, coats[1], scarves[0], coats[0], T_VENDOR, true);
        drawVillager(cv, 2774.f, base + 14.f, 44.f, coats[4], scarves[1], coats[2], T_COCOA, true);
        drawVillager(cv, 2824.f, base + 14.f, 42.f, coats[2], scarves[0], coats[0], T_GIFTS, false);

        drawVillager(cv, 3092.f, base - 22.f, 36.f, coats[0], scarves[0], coats[1], T_VENDOR, false);
        drawVillager(cv, 3066.f, base + 14.f, 43.f, coats[5], scarves[2], coats[3], T_COCOA, true);
        drawVillager(cv, 3118.f, base + 14.f, 32.f, coats[0], scarves[0], coats[2], T_GIFTS, false);

        // 2. Quartet of joyful Christmas Carolers singing on the stone bridge with songbooks & lantern!
        drawVillager(cv, 1938.f, brY, 41.f, coats[0], scarves[0], coats[1], T_CAROLER, true);
        drawVillager(cv, 1966.f, brY, 42.f, coats[2], scarves[1], coats[0], T_CAROLER, true);
        drawVillager(cv, 1994.f, brY, 39.f, coats[4], scarves[0], coats[3], T_CAROLER, false);
        drawVillager(cv, 2022.f, brY, 41.f, coats[1], scarves[2], coats[0], T_LANTERN, false);

        // 3. Shoppers carrying stacks of colourful wrapped Christmas presents along the village streets!
        drawVillager(cv,  325.f, base + 12.f, 44.f, coats[3], scarves[2], coats[0], T_GIFTS, true);
        drawVillager(cv,  852.f, base + 12.f, 45.f, coats[0], scarves[0], coats[2], T_GIFTS, true);
        drawVillager(cv, 1175.f, base + 12.f, 43.f, coats[6], scarves[1], coats[3], T_GIFTS, false);
        drawVillager(cv, 2692.f, base + 12.f, 44.f, coats[1], scarves[0], coats[0], T_GIFTS, true);
        drawVillager(cv, 3268.f, base + 12.f, 44.f, coats[4], scarves[1], coats[2], T_GIFTS, false);

        // 4. Laughing kids having a snowball fight on the left village snowbank!
        drawVillager(cv, 1025.f, base + 14.f, 31.f, coats[0], scarves[0], coats[2], T_SNOWBALL, true);
        drawVillager(cv, 1082.f, base + 14.f, 30.f, coats[2], scarves[2], coats[3], T_SNOWBALL, false);
        // Flying snowy snowballs mid-air!
        cv.fillEllipse(1054.f, base - 20.f, 3.8f, 3.8f, hexC(0xFFFFFF));

        // 5. Villagers decorating & admiring the Grand Town Square Christmas Tree!
        drawVillager(cv, 2864.f, base + 12.f, 43.f, coats[2], scarves[0], coats[0], T_WAVE, true);
        drawVillager(cv, 3018.f, base + 12.f, 42.f, coats[0], scarves[1], coats[1], T_LANTERN, false);
        // Family strolling across left end of the stone bridge
        drawVillager(cv, 1658.f, brY, 41.f, coats[3], scarves[2], coats[2], T_LANTERN, true);
        drawVillager(cv, 1684.f, brY, 29.f, coats[0], scarves[0], coats[1], T_WAVE, true);

        cv.save(outPath(dir, L"people_stage2.png"));
        std::printf("  wrote people_stage2.png (%dx%d)\n", W, H);
    }

    // ---------------------------------------------------------------- PEOPLE STAGE 3 (Christmas Eve -> Christmas Day: FULL JOYFUL BUSTLING VILLAGE!)
    {
        Canvas cv(eng, W, H, 2);
        float brY = base - 58.f;
        // 1. Joyful crowd lining the stone bridge watching & cheering the kids skating on the frozen lake!
        float brXs[] = {1568, 1605, 1732, 1764, 1796, 1898, 2068, 2102, 2145, 2182, 2224, 2268};
        for (int i = 0; i < 12; ++i) {
            bool kid = (i % 4 == 2);
            Task tk = (i % 3 == 0) ? T_WAVE : ((i % 3 == 1) ? T_LANTERN : T_COCOA);
            drawVillager(cv, brXs[i], brY, kid ? 29.f : 40.f, coats[(i * 3) % 8], scarves[i % 5], coats[(i + 2) % 8], tk, (i % 2 == 0));
        }
        // 2. Warm lantern-lit family crowd gathering outside the Gothic Chapel!
        float chXs[] = {456, 488, 522, 554, 608, 642};
        for (int i = 0; i < 6; ++i) {
            drawVillager(cv, chXs[i], base + 12.f, (i == 2 || i == 4) ? 30.f : 44.f, coats[(i + 1) % 8], scarves[(i + 2) % 5], coats[(i + 5) % 8],
                         (i % 2 == 0) ? T_LANTERN : T_WAVE, i < 3);
        }
        // 3. Big lively Christmas Day celebration crowd filling the Grand Town Square & surrounding chalets!
        float sqXs[] = {2448, 2494, 2542, 2588, 2722, 2895, 2932, 2968, 2998, 3172, 3212, 3315, 3365, 3432, 3525, 3585, 3645};
        for (int i = 0; i < 17; ++i) {
            bool kid = (i % 3 == 1);
            Task tk = (i % 4 == 0) ? T_WAVE : ((i % 4 == 1) ? T_GIFTS : ((i % 4 == 2) ? T_LANTERN : T_COCOA));
            drawVillager(cv, sqXs[i], base + 15.f + (i % 2) * 3.f, kid ? 30.f : 43.f, coats[(i * 5) % 8], scarves[(i * 2) % 5], coats[(i + 3) % 8], tk, (i % 2 == 0));
        }
        // 4. Bustling left village chalets — families, kids & lantern strollers filling the whole left shoreline!
        float lvXs[] = {135, 185, 268, 385, 765, 808, 945, 985, 1132, 1265, 1345, 1392};
        for (int i = 0; i < 12; ++i) {
            bool kid = (i % 3 == 2);
            Task tk = (i % 3 == 0) ? T_LANTERN : ((i % 3 == 1) ? T_WAVE : T_GIFTS);
            drawVillager(cv, lvXs[i], base + 14.f + (i % 2) * 3.f, kid ? 30.f : 44.f, coats[(i * 3 + 2) % 8], scarves[i % 5], coats[(i + 1) % 8], tk, (i % 2 == 0));
        }

        cv.save(outPath(dir, L"people_stage3_xmas.png"));
        std::printf("  wrote people_stage3_xmas.png (%dx%d)\n", W, H);
    }
}

int main(int argc, char** argv) {
    std::wstring artDir = L"..\\art";
    std::string marksPath = "marks.json";
    if (argc >= 2) {
        int n = MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, nullptr, 0);
        artDir.resize(n - 1);
        MultiByteToWideChar(CP_UTF8, 0, argv[1], -1, &artDir[0], n);
    }
    if (argc >= 3) marksPath = argv[2];
    CreateDirectoryW(artDir.c_str(), nullptr);

    Engine eng;
    if (!eng.init()) { std::fprintf(stderr, "Failed to init Direct2D/WIC\n"); return 1; }

    std::printf("Rendering Winter Nocturne Christmas artwork (v2 Progressive Edition)...\n");
    makeAurora(eng, artDir, L"aurora_a.png", 17, false);
    makeAurora(eng, artDir, L"aurora_b.png", 43, true);
    makeNorthStar(eng, artDir);
    makeMoon(eng, artDir);
    makeAlpsFar(eng, artDir);
    makeVillageMid(eng, artDir);
    makeVillageDecoStages(eng, artDir);
    makeForegroundPine(eng, artDir, L"pines_left.png", false, 101);
    makeForegroundPine(eng, artDir, L"pines_right.png", true, 207);
    makeForegroundPineDeco(eng, artDir, L"pines_deco1_left.png",  false, 101, 1);
    makeForegroundPineDeco(eng, artDir, L"pines_deco1_right.png", true,  207, 1);
    makeForegroundPineDeco(eng, artDir, L"pines_deco2_left.png",  false, 101, 2);
    makeForegroundPineDeco(eng, artDir, L"pines_deco2_right.png", true,  207, 2);
    makeSleighBanner(eng, artDir);
    makeSantaMap(eng, artDir);
    makeGiftBox(eng, artDir);
    makeSnowLayer(eng, artDir, L"snow_far.png",  210, 1.4f, 2.8f, 0.28f, 0.62f, 11, false);
    makeSnowLayer(eng, artDir, L"snow_mid.png",   90, 2.6f, 5.2f, 0.42f, 0.78f, 37, false);
    makeSnowLayer(eng, artDir, L"snow_near.png",  26, 7.5f, 16.f, 0.14f, 0.30f, 73, true);
    makeHollyCrest(eng, artDir);
    makeAdventGarland(eng, artDir);
    makeChristmasOrnaments(eng, artDir);
    makeXmasSparkles(eng, artDir);
    makeSnowCrystals(eng, artDir);
    makeLakeIce(eng, artDir);
    makeSkaters(eng, artDir);
    makeVillagePeople(eng, artDir);

    // Save marks.json for live animated window hearths, lamps, tree fairy lights, and star glow
    std::ofstream mf(marksPath);
    mf << "[\n";
    for (size_t i = 0; i < gMarks.size(); ++i) {
        const auto& m = gMarks[i];
        mf << "  {\"kind\":\"" << m.kind << "\",\"x\":" << m.x << ",\"y\":" << m.y
           << ",\"color\":\"" << m.color << "\",\"rate\":" << m.rate << "}"
           << (i + 1 < gMarks.size() ? "," : "") << "\n";
    }
    mf << "]\n";
    std::printf("Wrote %s (%zu marks)\n", marksPath.c_str(), gMarks.size());

    eng.shutdown();
    return 0;
}
