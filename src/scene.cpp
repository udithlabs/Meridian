// Meridian: frame composition, the Sky and Quiet faces, dock and overlays.
#include "scene.h"
#include "reveal.h"
#include "dockanim.h"
#include "ufo_audio.h"
#include <cmath>
#include <algorithm>

namespace app {

using namespace gfx;
using util::fmt;

float App::layoutScale(int w, int h) const {
    float W = (float)w, H = (float)h;
    if (W < H * 0.90f) return W / 1100.f;
    return std::min(H / 1080.f, W / 1440.f);
}

void App::render(Gfx& g, int w, int h) {
    hits.clear(); actions.clear(); actionGlassKeys.clear(); packKeys.clear();
    spaceShipDrew = false;
    if (!showSettings) { edInit = false; textTarget = nullptr; settingsFocus = -1; settingsFocusStart = settingsFocusEnd = -1; settingsFocusKey.clear(); settingsFocusList.clear(); stopAboutScrollModes(); }
    if (!inAboutTab()) secretBuf.clear();
    eventsBeginFrame(*this);
    holidaysBeginFrame(*this);
    glass.beginFrame((float)dt, isSaver);
    // Choreographed bottom-dock navigation: bloom dock from bottom, let active pill seed on current tab,
    // switch face & glide pill physically across to target tab with ripple, then smoothly retract dock.
    if (dockNav.active) {
        if (showSettings || showHelp || isSaver || dockOverride >= 0.f) {
            dockNav.active = false;
        } else {
            dockNav.elapsed += (float)std::max(0.0, std::min(0.1, dt));
            if (!dockNav.switched) {
                if (dockT >= 0.90f && dockNav.seedFrames >= 2 && dockNav.elapsed >= 0.20f) {
                    st.face = dockNav.targetFace;
                    if (dockNav.targetTimerMode >= 0) {
                        timer.mode = dockNav.targetTimerMode;
                        timer.entry.clear();
                    }
                    faceChangedAt = now;
                    glass.resetFaceSlides();
                    dockNav.switched = true;
                    dockNav.switchedAt = dockNav.elapsed;
                    dockNav.needSave = true;
                }
            } else if (dockNav.elapsed - dockNav.switchedAt >= 0.46f) {
                dockNav.active = false;
            }
        }
    }
    if (!g.begin()) return;
    g.setClockFont(st.clockFont);
    g.setTokyoFont(st.themePack.empty() && st.theme == THEME_NEON_TOKYO);
    const float W = (float)w, H = (float)h, s = layoutScale(w, h);
    auto fillSkyBg = [&](float alpha) {
        if (pal.bgMidMix > 0.01f) {
            const Color mid = lerp(lerp(pal.bgTop, pal.bgBottom, 0.5f), pal.bgMid, pal.bgMidMix);
            g.vGradient3Rect(0, 0, W, H, withA(pal.bgTop, alpha), withA(mid, alpha), withA(pal.bgBottom, alpha), 0.5f);
        } else {
            g.vGradientRect(0, 0, W, H, withA(pal.bgTop, alpha), withA(pal.bgBottom, alpha));
        }
    };
    if ((st.face == FACE_FOCUS && st.focusStyle == 1) || st.face == FACE_WORLD) g.fillRect(0, 0, W, H, rgb(st.face == FACE_WORLD ? 0x060A0F : 0x050607));
    else fillSkyBg(1.f);

    // The screen saver's start (reveal.h): where it is now, 0 to 1. The first frame is drawn black and pays for the first-time work (fonts,
    // pictures), so the clock for the animation starts on the second; after that it follows the wall clock.
    reveal::Look rv{}; bool revealing = false;
    {
        double rp = -1.0;
        if (leaveOverride >= 0.f) { rv = reveal::leaving(leaveOverride, W, H); revealing = true; }
        else if (leaveArmed) {
            // leaving: from the picture as it is (fully up, or part way through the start) back to black. A start that was still going plays backwards at
            // four times its speed; a finished picture gets the quick close-in. The clock starts on the first frame drawn after the request.
            if (leaveStart < 0.0) leaveStart = now;
            const double el = std::max(0.0, now - leaveStart);
            if (leaveFrom >= 1.0) {
                const double q = el / reveal::kLeaveSeconds;
                if (q >= 1.0) leaveDone = true;
                rv = reveal::leaving(q, W, H);
            } else {
                const double p = leaveFrom - el * 4.0 / reveal::kSeconds;
                if (p <= 0.0) leaveDone = true;
                rv = reveal::at(std::max(0.0, p), W, H);
            }
            revealing = true;
        }
        else {
            if (revealOverride >= 0.f) rp = revealOverride;
            else if (revealArmed) {
                if (++revealFrames == 2) revealStart = now;
                rp = revealFrames < 2 ? 0.0 : (now - revealStart) / reveal::kSeconds;
                if (rp >= 1.0) revealArmed = false;
                revealP = rp;
            }
            if (rp >= 0.0) { rv = reveal::at(rp, W, H); revealing = !rv.done; }
        }
    }
    if (revealing) g.setReveal(rv.scale, W * 0.5f, H * 0.5f);      // the picture settles from slightly large (the background above is plain, it needs no zoom)

    shiftX = shiftY = 0;
    if (st.pixelShift) {
        shiftX = std::round((float)std::sin(now / 2700.0 * 6.2831853) * 6.f * s);
        shiftY = std::round((float)std::cos(now / 3300.0 * 6.2831853) * 4.f * s);
    }
    g.setOffset(shiftX, shiftY);
    // theme packs: the neon bloom a pack asks for, and its scene behind the faces (the full one behind Quiet, a lighter one behind the rest)
    {
        themes::Pack* bp = backdropId.empty() ? nullptr : themes::find(backdropId);
        const Color neonCol = bp ? bp->neonColor : (pal.neon > 0.01f ? pal.accent : gfx::Color{1.f, 0.24f, 0.57f, 1.f});
        g.setNeon(neonCol, pal.neon);
        if (bp && bp->ok && st.face != FACE_PACK && st.face != FACE_WORLD && !(st.face == FACE_FOCUS && st.focusStyle == 1) && backdropT > 0.002f) { Ctx c{g, *this, pal, W, H, s}; drawThemeBackdrop(c, *bp, st.face == FACE_QUIET, backdropT); }
    }
    if (st.face != FACE_FOCUS) { focusOrbT = focusOrbTarget = 0.f; }
    switch (st.face) {
        case FACE_QUIET: renderQuiet(g, w, h); break;
        case FACE_TIMER: renderTimer(g, w, h); break;
        case FACE_ALMANAC: renderAlmanac(g, w, h); break;
        case FACE_WORLD: renderWorld(g, w, h); break;
        case FACE_FOCUS: renderFocus(g, w, h); break;
        case FACE_ASCII: renderAscii(g, w, h); break;
        case FACE_PACK: {                                           // an extra tab from a theme pack
            themes::Pack* tp = nullptr; themes::Face* tf = nullptr;
            if (packFace(tp, tf)) { Ctx c{g, *this, pal, W, H, s}; g.setNeon(tp->neonColor, pal.neon); drawThemeFace(c, *tp, *tf); }
        } break;
        default: renderSky(g, w, h); break;
    }
    if (!spaceShipDrew) ufoaudio::stop();
    g.setOffset(0, 0);
    shiftX = shiftY = 0;
    if (revealing) g.setReveal(1.f, 0.f, 0.f);                      // the dock, the overlays and the cover below are never zoomed

    float ft = clamp01((float)((now - faceChangedAt) / 0.35));
    if (ft < 1.f) {
        if (st.face == FACE_FOCUS && st.focusStyle == 1) g.fillRect(0, 0, W, H, withA(rgb(0x050607), 1.f - ft));
        else if (st.face == FACE_WORLD) g.fillRect(0, 0, W, H, withA(rgb(0x060A0F), 1.f - ft));
        else fillSkyBg(1.f - ft);
    }

    renderDock(g, w, h);
    renderOverlays(g, w, h);
    glass.endFrame();
    const float bright = effectiveBrightness();
    if (bright < 0.999f) g.fillRect(0, 0, W, H, Color{0, 0, 0, 1.f - std::max(0.08f, bright)});
    if (revealing) {                                                // last, over everything: the circle of light opening, and the whole picture coming up
        g.vignette(W * 0.5f, H * 0.5f, rv.inner, rv.outer, W, H);
        if (rv.dim > 0.002f) g.fillRect(0, 0, W, H, Color{0, 0, 0, rv.dim});
    }
    if (!g.end()) wantRecreate = true;
}

// ---------------------------------------------------------------- Sky
void App::renderSky(Gfx& g, int w, int h) {
    const float W = (float)w, H = (float)h, s = layoutScale(w, h);
    const bool portrait = W < H * 0.90f;
    Ctx c{g, *this, pal, W, H, s};
    const Palette& P = pal;
    drawScenery(c);                                             // behind everything: the theme's scenery and the soft sun flare (also on the Quiet face; the other faces have none)
    drawSkyRain(c);                                             // and the rain, when it rains
    const util::LocalTime L = util::toLocal(now, tzOff);
    const ClockParts cp = clockParts(*this);
    const float m = (portrait ? 56.f : 72.f) * s;

    float xL = m, xR, domeCx, domeCy, R, ringO, bandY, capY, bandX, bandW;
    float ty;                                   // top of the left column
    float timeEm, wL;

    const float tw1 = g.timeWidth(F_DISPLAY, 1.f, L"00:00");

    if (!portrait) {
        R = std::min(0.295f * H, 0.19f * W);
        ringO = R + 36 * s;
        float total = 2 * ringO + 270 * s;
        float topY = std::max(m * 0.6f, (H - total) * 0.5f);
        domeCx = W - m - ringO; domeCy = topY + ringO;
        xR = domeCx - ringO - 56 * s;
        wL = xR - xL;
        ty = topY;
        bandX = domeCx - ringO; bandW = 2 * ringO;
        bandY = domeCy + ringO + 40 * s;
        capY = bandY + 92 * s;
        timeEm = std::min(0.30f * H, wL / (tw1 + 0.36f));
    } else {
        xR = W - m; wL = xR - xL; ty = m * 0.6f;
        timeEm = std::min((wL) / (tw1 + 0.36f), 0.2f * H);
        R = 0; ringO = 0; domeCx = W * 0.5f; domeCy = 0; bandX = xL; bandW = wL; bandY = 0; capY = 0;
    }

    // dome or Solar System Orrery first so nothing of the left column is painted over by its mask
    if (!portrait) {
        if (st.skyViewMode == 1) drawOrrery(c, domeCx, domeCy, R, true, false);
        else drawDome(c, domeCx, domeCy, R, true);
        if (st.elBand) drawDayBand(c, bandX, bandY, bandW, 12 * s);
        if (st.evChips) drawEventChips(c, bandX, domeCy + ringO + 5 * s, bandW);
        if (st.elSunMoon) drawSunMoonLines(c, bandX, capY, bandW);
        // Sleek unobtrusive top-right corner switcher: [SKY | ORRERY]
        if (!isSaver) {
            const float ph = 26.f * s, py = std::max(14.f * s, ty - 6.f * s);
            const float wSky = 50.f * s, wOrr = 76.f * s, gap = 4.f * s;
            const float totW = wSky + wOrr + gap;
            const float sx0 = W - m - totW;
            std::vector<SegItem> segs = {
                {L"SKY", sx0, wSky, st.skyViewMode == 0, HIT_SKY_VIEW_DOME, (uint64_t)HIT_SKY_VIEW_DOME},
                {L"ORRERY", sx0 + wSky + gap, wOrr, st.skyViewMode == 1, HIT_SKY_VIEW_ORRERY, (uint64_t)HIT_SKY_VIEW_ORRERY},
            };
            drawSlidingButtons(c, glassfx::SLIDE_SKY_VIEW, py, ph, segs, F_MONO_M, 10.5f, !showSettings && !showHelp);
        }
    }

    // meta row
    {
        std::string loc = util::upper(st.geo.name) + fmt("  ·  %.2f°%c %.2f°%c", std::fabs(st.geo.lat), st.geo.lat >= 0 ? 'N' : 'S', std::fabs(st.geo.lon), st.geo.lon >= 0 ? 'E' : 'W');
        g.text(F_MONO, 15.f * s, xL, ty + 14 * s, g.ellipsize(F_MONO, 15.f * s, Ws(loc), wL * 0.72f, 0.14f), P.ink3, Align::Left, 0.14f);
        int off = tzOff / 60; std::string tz = fmt("UTC%c%d:%02d", off < 0 ? '-' : '+', std::abs(off) / 60, std::abs(off) % 60);
        if (isDstActive()) tz += " \xC2\xB7 DST";
        g.text(F_MONO, 15.f * s, xR, ty + 14 * s, Ws(tz), P.ink3, Align::Right, 0.14f);
        if (st.stormWatch && !stormNear.empty()) {         // named storms nearby: shown between the place and the time zone
            const std::wstring locT = g.ellipsize(F_MONO, 15.f * s, Ws(loc), wL * 0.72f, 0.14f);
            const float right = xR - g.textWidth(F_MONO, 15.f * s, Ws(tz), 0.14f) - 26 * s, left = xL + g.textWidth(F_MONO, 15.f * s, locT, 0.14f) + 26 * s;
            const float avail = right - left - 16 * s;
            if (avail > 150 * s) {
                const std::wstring full = Ws(util::upper(storms::headerLine(stormNear, false)));
                std::wstring t;
                if (g.textWidth(F_MONO, 15.f * s, full, 0.14f) <= avail) {
                    t = full;
                } else if (stormNear.size() > 1) {
                    const std::wstring compact = Ws(util::upper(storms::headerLine(stormNear, true)));
                    t = g.ellipsize(F_MONO, 15.f * s, compact, avail, 0.14f);
                } else {
                    t = g.ellipsize(F_MONO, 15.f * s, full, avail, 0.14f);
                }
                const float tw = g.textWidth(F_MONO, 15.f * s, t, 0.14f);
                const Color sc = tint(P, P.accent);
                g.fillCircle(right - tw - 10 * s, ty + 14 * s - 5 * s, 4 * s, sc);
                g.text(F_MONO, 15.f * s, right, ty + 14 * s, t, sc, Align::Right, 0.14f);
            }
        } else if (st.auroraAuto && spacewx::isLive(spaceWx, now) && spaceWx.kp >= 4.0) {
            const std::wstring locT = g.ellipsize(F_MONO, 15.f * s, Ws(loc), wL * 0.72f, 0.14f);
            const float right = xR - g.textWidth(F_MONO, 15.f * s, Ws(tz), 0.14f) - 26 * s, left = xL + g.textWidth(F_MONO, 15.f * s, locT, 0.14f) + 26 * s;
            const float avail = right - left - 16 * s;
            if (avail > 140 * s) {
                const std::string kpLine = fmt("KP %.1f  \xC2\xB7  %s", spaceWx.kp, util::upper(spacewx::scaleLabel(spaceWx.kp)).c_str());
                const std::wstring t = g.ellipsize(F_MONO, 14.f * s, Ws(kpLine), avail, 0.12f);
                const float tw = g.textWidth(F_MONO, 14.f * s, t, 0.12f);
                const Color ac = tint(P, rgb(spaceWx.kp >= 4.67 ? 0x46FFB4 : 0x5CE0D8));
                g.fillCircle(right - tw - 10 * s, ty + 14 * s - 5 * s, 3.8f * s, ac);
                g.text(F_MONO, 14.f * s, right, ty + 14 * s, t, ac, Align::Right, 0.12f);
            }
        }
    }

    // time
    float capH = g.capHeight(F_DISPLAY, timeEm);
    float base = ty + 46 * s + capH;
    float twA = g.timeWidth(F_DISPLAY, timeEm, cp.hm);
    g.timeText(F_DISPLAY, timeEm, xL, base, cp.hm, P.ink, lerp(P.ink, P.ink2, 0.55f), Align::Left);
    {
        float sx = xL + twA + 0.05f * timeEm;
        if (!cp.ampm.empty()) { float fs = 0.085f * timeEm; g.text(F_MONO_M, fs, sx, base - capH + g.capHeight(F_MONO_M, fs), cp.ampm, P.ink2, Align::Left, 0.14f); }
        if (st.seconds) g.text(F_LIGHT, 0.17f * timeEm, sx, base, cp.sec, P.ink3, Align::Left);
    }
    // seconds hairline
    {
        float hy = base + 0.115f * timeEm;
        float p = clamp01((float)((L.ss + L.fracSec) / 60.0));
        g.line(xL, hy, xL + twA, hy, mulA(P.ink, 0.13f), std::max(1.5f, 2.f * s), true);
        if (st.seconds && p > 0.004f) {
            g.line(xL, hy, xL + twA * p, hy, P.accent, std::max(1.5f, 2.f * s), true);
            g.fillCircle(xL + twA * p, hy, 3.4f * s, P.accent);
        }
        base = hy;
    }
    // date
    float dateBase = base + 74 * s;
    {
        std::wstring wd = Ws(util::WEEKDAYS[L.wday]);
        std::wstring dm = Ws(fmt("%d %s", L.d, util::MONTHS[L.m - 1]));
        int iy; int wk = astro::isoWeek(L.y, L.m, L.d, &iy);
        std::wstring wkStr = Ws(fmt("%d  ·  WEEK %d", L.y, wk));
        float wkW = g.textWidth(F_MONO, 15.f * s, wkStr, 0.14f);
        float fs = 56 * s;
        float need = g.textWidth(F_SERIF, fs, wd) + 18 * s + g.textWidth(F_SERIF_I, fs, dm);
        float avail = std::max(120 * s, wL - wkW - 24 * s);
        if (need > avail) fs *= avail / need;
        float ww = g.textWidth(F_SERIF, fs, wd);
        g.text(F_SERIF, fs, xL, dateBase, wd, P.ink);
        g.text(F_SERIF_I, fs, xL + ww + 18 * s * (fs / (56 * s)), dateBase, dm, P.ink2);
        g.text(F_MONO, 15.f * s, xR, dateBase, wkStr, P.ink3, Align::Right, 0.14f);
    }

    // Optional floating Liquid Glass Timer / Stopwatch / Alarm mini-widget (only drawn when active)
    float listTop = dateBase + 70 * s;
    float liveWidgetH = 0.f;
    if (liveTimerWidgetCount() > 0) {
        const float ly = dateBase + (portrait ? 15.f : 18.f) * s;
        liveWidgetH = drawLiveTimerWidget(c, xL, ly, wL, portrait);
        if (liveWidgetH > 0.f) listTop = ly + liveWidgetH + (portrait ? 28.f : 32.f) * s;
    }
    float weatherH = 262 * s;
    float bottomY = H - m * 0.8f;
    float weatherY = bottomY - weatherH;
    if (portrait) {
        const float extrasH = (st.elBand ? 78 * s : 24 * s) + (st.elSunMoon ? 168 * s : 0.f) + 34 * s;
        const float availH = std::max(160 * s, (st.elWeather ? weatherY : bottomY) - listTop);
        int rows = 2;
        float space = availH - extrasH - rows * 112 * s - 24 * s;
        R = std::min(wL * 0.5f - 40 * s, space * 0.5f - 36 * s);
        if (R < 150 * s) { rows = 1; space += 112 * s; R = std::min(wL * 0.5f - 40 * s, space * 0.5f - 36 * s); }
        if (R < 120 * s) { rows = 0; space += 112 * s; R = std::min(wL * 0.5f - 40 * s, space * 0.5f - 36 * s); }
        R = std::max(56.f * s, R);
        ringO = R + 36 * s;
        domeCy = listTop + ringO - 12 * s; domeCx = W * 0.5f;
        if (st.skyViewMode == 1) drawOrrery(c, domeCx, domeCy, R, false, false);
        else drawDome(c, domeCx, domeCy, R, false);
        // Pointer-accessible [SKY | ORRERY] sliding switcher in portrait Sky (cleanly tucked into the upper-right flank beside the dome)
        if (!isSaver) {
            const float ph = std::max(22.f, 26.f * s);
            const float py = std::max(dateBase + 16.f * s, listTop - 6.f * s);
            const float wSky = std::max(40.f, 50.f * s), wOrr = std::max(60.f, 76.f * s), gap = std::max(3.f, 4.f * s);
            const float sx0 = xR - (wSky + wOrr + gap);
            const float fontSz = std::max(9.0f / std::max(0.35f, s), 10.5f);
            std::vector<SegItem> segs = {
                {L"SKY", sx0, wSky, st.skyViewMode == 0, HIT_SKY_VIEW_DOME, (uint64_t)HIT_SKY_VIEW_DOME},
                {L"ORRERY", sx0 + wSky + gap, wOrr, st.skyViewMode == 1, HIT_SKY_VIEW_ORRERY, (uint64_t)HIT_SKY_VIEW_ORRERY},
            };
            drawSlidingButtons(c, glassfx::SLIDE_SKY_VIEW, py, ph, segs, F_MONO_M, fontSz, !showSettings && !showHelp);
        }
        bandY = domeCy + ringO + 34 * s;
        if (st.elBand) drawDayBand(c, xL, bandY, wL, 12 * s);
        if (st.evChips) drawEventChips(c, xL, domeCy + ringO + 3 * s, wL);
        capY = (st.elBand ? bandY + 78 * s : domeCy + ringO + 30 * s);
        if (st.elSunMoon) drawSunMoonLines(c, xL, capY, wL);
        float todayTop = st.elSunMoon ? capY + 172 * s : capY + 12 * s;
        float panelH = (st.elWeather ? weatherY : bottomY) - todayTop - 16 * s;
        if (rows > 0 && panelH > 80 * s) drawSkyPanel(c, xL, todayTop, wL, panelH);
        if (st.elWeather) drawWeatherBlock(c, xL, weatherY, wL, weatherH);
        drawSpaceFront(c);
        return;
    }

    float todayTop = listTop + 14 * s;
    drawSkyPanel(c, xL, todayTop, wL, (st.elWeather ? weatherY : bottomY) - todayTop - 18 * s);
    if (st.elWeather) drawWeatherBlock(c, xL, weatherY, wL, weatherH);
    drawSpaceFront(c);                                          // Galaxy: once a day, a saucer
}

// ---------------------------------------------------------------- Quiet
void App::renderQuiet(Gfx& g, int w, int h) {
    const float W = (float)w, H = (float)h, s = layoutScale(w, h);
    const Palette& P = pal;
    const util::LocalTime L = util::toLocal(now, tzOff);
    const ClockParts cp = clockParts(*this);
    { Ctx c{g, *this, pal, W, H, s}; drawQuietFx(c); }          // clouds, wind, rain or a tornado, behind everything
    float tw1 = g.timeWidth(F_DISPLAY, 1.f, L"00:00");
    float em = std::min(W * 0.86f / (tw1 + 0.1f), 0.74f * H);
    float capH = g.capHeight(F_DISPLAY, em);
    float dateFs = std::max(26.f * s, 0.048f * H);
    float gap = 0.075f * H;
    float blockH = capH + gap + dateFs * 0.7f;
    float base = (H - blockH) * 0.5f + capH;
    float twA = g.timeWidth(F_DISPLAY, em, cp.hm);
    float x0 = (W - twA) * 0.5f;
    g.timeText(F_DISPLAY, em, x0, base, cp.hm, P.ink, lerp(P.ink, P.ink2, 0.6f), Align::Left);
    if (!cp.ampm.empty()) { float fs = 0.06f * em; g.text(F_MONO_M, fs, x0 + twA + 0.035f * em, base - capH + g.capHeight(F_MONO_M, fs), cp.ampm, P.ink3, Align::Left, 0.14f); }
    std::wstring wd = Ws(util::WEEKDAYS[L.wday]), dm = Ws(fmt("%d %s", L.d, util::MONTHS[L.m - 1]));
    float ww = g.textWidth(F_SERIF, dateFs, wd), dw = g.textWidth(F_SERIF_I, dateFs, dm), gp = dateFs * 0.32f;
    float dx = (W - (ww + gp + dw)) * 0.5f, db = base + gap + dateFs * 0.7f;
    g.text(F_SERIF, dateFs, dx, db, wd, P.ink2);
    g.text(F_SERIF_I, dateFs, dx + ww + gp, db, dm, P.ink3);
    { Ctx c{g, *this, pal, W, H, s}; drawQuietWetReflection(c, x0, base, capH, em, cp.hm, db); }   // rain-slicked mirrored clock shimmer
    size_t stormRowCount = 0;
    float stormBottomY = db;
    if (st.stormWatch && !stormNear.empty()) {            // named storms nearby: show every active storm by name quietly under the date
        const std::vector<std::string> lines = storms::quietLines(stormNear);
        stormRowCount = lines.size();
        float fs = stormRowCount == 1
            ? std::min(std::max(14.f * s, 0.0185f * H), W * 0.028f)
            : stormRowCount == 2
                ? std::min(std::max(13.5f * s, 0.0172f * H), W * 0.025f)
                : std::min(std::max(12.5f * s, 0.0155f * H), W * 0.024f);
        float dotR = fs * 0.30f;
        {   // gently shrink font uniformly on narrow/portrait screens so full storm names & winds fit without ellipsis
            float maxW = 0.f;
            for (const auto& ln : lines) maxW = std::max(maxW, g.textWidth(F_MONO_M, fs, Ws(util::upper(ln)), 0.14f));
            const float availW = W * 0.88f - 2 * dotR - 14 * s;
            if (maxW > availW && maxW > 1.f && availW > 40.f) {
                fs = std::max(10.5f * s, fs * (availW / maxW));
                dotR = fs * 0.30f;
            }
        }
        const float rowStep = stormRowCount == 2 ? fs * 1.62f : (stormRowCount >= 3 ? fs * 1.48f : 0.f);
        const float ys0 = db + dateFs * (stormRowCount == 1 ? 1.75f : (stormRowCount == 2 ? 1.24f : 1.06f));
        const Color sc = tint(P, P.accent);
        for (size_t i = 0; i < stormRowCount; ++i) {
            const float ys = ys0 + (float)i * rowStep;
            const std::wstring t = g.ellipsize(F_MONO_M, fs, Ws(util::upper(lines[i])), W * 0.88f - 2 * dotR - 14 * s, 0.14f);
            const float tw = g.textWidth(F_MONO_M, fs, t, 0.14f);
            const float tot = tw + 2 * dotR + 14 * s;
            const float x0s = (W - tot) * 0.5f;
            g.fillCircle(x0s + dotR, ys - fs * 0.36f, dotR, sc);
            g.glow(x0s + dotR, ys - fs * 0.36f, dotR * 4.5f, sc, 0.35f);
            g.text(F_MONO_M, fs, x0s + 2 * dotR + 14 * s, ys, t, sc, Align::Left, 0.14f);
            stormBottomY = ys;
        }
    }
    { Ctx c{g, *this, pal, W, H, s}; drawQuietFront(c, (base - capH + db) * 0.5f, db - (base - capH)); }   // one cloud passes in front, never hiding the time
    {
        Ctx c{g, *this, pal, W, H, s};
        const float qm = std::max(24.f * s, std::min(56.f * s, W * 0.04f));
        const quakes::Quake* q = activeQuakeAlert();
        const bool qBanner = (q != nullptr) && (!showHelp || q != &quakeDemo);
        const float clockTop = base - capH;

        // Top-center flat Liquid Glass live Timer / Stopwatch / Alarm widget (only shown when active)
        if (liveTimerWidgetCount() > 0) {
            float wantY = qBanner ? ((st.quakeDetails || q->tsunami) ? 98.f : 76.f) * s : 28.f * s;
            if (!qBanner && clockTop > 76.f * s) wantY = std::min(wantY, std::max(14.f * s, (clockTop - 54.f * s) * 0.42f));
            drawLiveTimerWidget(c, qm, wantY, W - 2.f * qm, true);
        }

        // Bottom-center flat Liquid Glass Weather & AQI card (centered cleanly below the date, above the bottom dock pill)
        const bool hasStormLine = stormRowCount > 0;
        const float cardBgA = P.dark ? 0.36f : 0.42f;
        const Color cardBg = withA(P.plate, cardBgA);
        const float mxC = mouseX - shiftX, myC = mouseY - shiftY;
        const bool allowCardHover = !showSettings && !showHelp && !isSaver && mouseX >= 0.f && mouseX <= W && mouseY >= 0.f && mouseY <= H;
        const float dockSafeBot = H - std::max(38.f * s, 44.f * s);
        const float anchorTop = hasStormLine ? (stormBottomY + (stormRowCount >= 3 ? 14.f : 16.f) * s) : (db + std::max(26.f * s, dateFs * 0.72f));
        const float availH = dockSafeBot - anchorTop;

        if (wx.valid && availH >= 40.f * s) {
            const weather::Current& cu = wx.cur;
            const weather::Kind kd = weather::describe(cu.code, cu.isDay);
            const std::wstring tW = Ws(tempStr(*this, cu.temp));
            const std::wstring cW = Ws(kd.text);
            std::string meta = util::upper(st.geo.name);
            if (weather::airFresh(wx, now)) meta += fmt("  \xC2\xB7  %s %.0f", weather::aqiScaleShort(wx.aqiScale), wx.aqi);
            const std::wstring mW = Ws(meta);

            const float cardH = std::min(72.f * s, std::max(54.f * s, availH * 0.86f));
            const float kH = cardH / (72.f * s);
            const float cardR = 18.f * s * kH;
            const float tFs = 32.f * s * kH, tWpx = g.textWidth(F_LIGHT, tFs, tW);
            const float cFs = 16.f * s * kH, mFs = 10.5f * s * kH;
            const float icoS = 38.f * s * kH;
            const float padX = 20.f * s * kH;
            const float txtColW = std::min(W * 0.42f, std::max(g.textWidth(F_LIGHT, cFs, cW), g.textWidth(F_MONO, mFs, mW, 0.12f)) + 8.f * s);
            const float cardW = std::min(W - 2.f * qm, padX + icoS + 12.f * s * kH + tWpx + 15.f * s * kH + txtColW + padX);
            const float cxCard = (W - cardW) * 0.5f;
            const float wy = std::min(dockSafeBot - cardH, anchorTop + std::max(0.f, (availH - cardH) * 0.18f));

            const bool hovW = allowCardHover && mxC >= cxCard && mxC <= cxCard + cardW && myC >= wy && myC <= wy + cardH;
            const glassfx::Pose gpW = glass.pose(HIT_QUIET_WEATHER, cxCard, wy, cardW, cardH, cardR, s, hovW, true);
            if (gpW.sheenA > 0.02f || gpW.bounceEnergy > 0.02f) {
                g.fillRoundRect(gpW.x, gpW.y + 3.f * s, gpW.w, gpW.h, gpW.r, Color{0, 0, 0, (P.dark ? 0.22f : 0.09f) * clamp01(gpW.sheenA + gpW.bounceEnergy)});
            }
            g.fillRoundRect(gpW.x, gpW.y, gpW.w, gpW.h, gpW.r, cardBg);
            g.strokeRoundRect(gpW.x + 0.5f, gpW.y + 0.5f, std::max(1.f, gpW.w - 1.f), std::max(1.f, gpW.h - 1.f), std::max(0.5f, gpW.r - 0.5f), mulA(P.line, 0.85f), std::max(1.f, s));
            drawGlassEffects(c, HIT_QUIET_WEATHER, gpW, false, true);

            const float rOffX = (gpW.x - cxCard) * 0.30f, rOffY = (gpW.y - wy) * 0.30f;
            const float midY = wy + rOffY + cardH * 0.5f;
            g.weatherIcon(kd.icon, cxCard + rOffX + padX + icoS * 0.5f, midY, icoS, P.ink, P.accent, P.plate);
            const float tx0 = cxCard + rOffX + padX + icoS + 12.f * s * kH;
            g.text(F_LIGHT, tFs, tx0, midY + g.capHeight(F_LIGHT, tFs) * 0.5f, tW, P.ink);
            const float cx0 = tx0 + tWpx + 15.f * s * kH;
            const float availTxt = std::max(60.f * s, cxCard + cardW - padX - (tx0 - rOffX + tWpx + 15.f * s * kH));
            g.text(F_LIGHT, cFs, cx0, midY - 4.5f * s * kH, g.ellipsize(F_LIGHT, cFs, cW, availTxt), P.ink);
            g.text(F_MONO, mFs, cx0, midY + g.capHeight(F_MONO, mFs) + 6.5f * s * kH, g.ellipsize(F_MONO, mFs, mW, availTxt, 0.12f), P.ink3, Align::Left, 0.12f);
            if (!isSaver) addHit(*this, cxCard, wy, cardW, cardH, HIT_QUIET_WEATHER);
        } else if (!st.geo.name.empty() && availH >= 38.f * s) {
            const std::wstring pW = Ws(util::upper(st.geo.name));
            const float cardW = std::min(W - 2.f * qm, g.textWidth(F_MONO, 12.f * s, pW, 0.14f) + 42.f * s);
            const float rh = 44.f * s;
            const float cxCard = (W - cardW) * 0.5f;
            const float wy = std::min(dockSafeBot - rh, anchorTop + std::max(0.f, (availH - rh) * 0.18f));
            const bool hovW = allowCardHover && mxC >= cxCard && mxC <= cxCard + cardW && myC >= wy && myC <= wy + rh;
            const glassfx::Pose gpW = glass.pose(HIT_QUIET_WEATHER, cxCard, wy, cardW, rh, 16.f * s, s, hovW, true);
            if (gpW.sheenA > 0.02f || gpW.bounceEnergy > 0.02f) {
                g.fillRoundRect(gpW.x, gpW.y + 3.f * s, gpW.w, gpW.h, gpW.r, Color{0, 0, 0, (P.dark ? 0.22f : 0.09f) * clamp01(gpW.sheenA + gpW.bounceEnergy)});
            }
            g.fillRoundRect(gpW.x, gpW.y, gpW.w, gpW.h, gpW.r, cardBg);
            g.strokeRoundRect(gpW.x + 0.5f, gpW.y + 0.5f, std::max(1.f, gpW.w - 1.f), std::max(1.f, gpW.h - 1.f), std::max(0.5f, gpW.r - 0.5f), mulA(P.line, 0.85f), std::max(1.f, s));
            drawGlassEffects(c, HIT_QUIET_WEATHER, gpW, false, true);
            g.text(F_MONO, 12.f * s, gpW.x + gpW.w * 0.5f, gpW.y + gpW.h * 0.5f + g.capHeight(F_MONO, 12.f * s) * 0.5f, pW, P.ink2, Align::Center, 0.14f);
            if (!isSaver) addHit(*this, cxCard, wy, cardW, rh, HIT_QUIET_WEATHER);
        }
    }
    { Ctx c{g, *this, pal, W, H, s}; drawSpaceFront(c); }        // Galaxy: once a day, a saucer
    (void)s;
}

// ---------------------------------------------------------------- Dock
// Rests as a sleek bottom-center pill; hovering over the pill fluidly morphs it into the frosted navigation dock
// (matching the Focus Studio Orb liquid-glass animation), and leaving smoothly collapses it back into the pill.
void App::renderDock(Gfx& g, int w, int h) {
    const float W = (float)w, H = (float)h, s = layoutScale(w, h);
    const float bh = 38 * s, pad = 20 * s, gap = 6 * s, fs = 14.f;
    struct B { std::wstring label; bool active; int id; };
    std::vector<B> bs = {{L"SKY", st.face == FACE_SKY, HIT_FACE0 + FACE_SKY}, {L"QUIET", st.face == FACE_QUIET, HIT_FACE0 + FACE_QUIET},
                         {L"TIMER", st.face == FACE_TIMER, HIT_FACE0 + FACE_TIMER}, {L"ALMANAC", st.face == FACE_ALMANAC, HIT_FACE0 + FACE_ALMANAC},
                         {L"WORLD", st.face == FACE_WORLD, HIT_FACE0 + FACE_WORLD}, {L"FOCUS", st.face == FACE_FOCUS, HIT_FACE0 + FACE_FOCUS},
                         {L"ASCII", st.face == FACE_ASCII, HIT_FACE0 + FACE_ASCII},
                         {L"|", false, 0},
                         {Ws(std::string("THEME ") + util::upper(themeName())), false, HIT_THEME}, {L"TOP", st.topmost, HIT_PIN},
                         {L"FULL", st.fullscreen, HIT_FULLSCREEN}, {L"SETTINGS", showSettings, HIT_SETTINGS}, {L"?", showHelp, HIT_HELP}};
    // tabs brought by theme packs go right after the built-in ones
    packFaceKeys.clear();
    {
        size_t at = FACE_COUNT;
        for (themes::Pack* p : livePacks()) for (themes::Face& f : p->faces) {
            if (packFaceKeys.size() >= 60) break;
            const std::string key = themes::faceKey(*p, f);
            bs.insert(bs.begin() + (long)at++, B{Ws(util::upper(f.name)), st.face == FACE_PACK && st.facePack == key, HIT_PACKFACE0 + (int)packFaceKeys.size()});
            packFaceKeys.push_back(key);
        }
    }
    float total = 0; std::vector<float> ws;
    float dockFs = fs, dockPad = pad, dockGap = gap, dockInset = 12 * s;
    auto measureDock = [&]() {
        ws.clear(); total = 0;
        for (auto& b : bs) {
            float bw = b.label == L"|" ? std::max(4.f, 10.f * s * (dockFs / fs)) : g.textWidth(F_MONO_M, dockFs * s, b.label, 0.08f) + dockPad * 2;
            ws.push_back(bw); total += bw + dockGap;
        }
        if (!ws.empty()) total -= dockGap;
    };
    measureDock();
    const float maxOuterW = std::max(160.f, W - 24.f * s);
    const float maxTotal = std::max(120.f, maxOuterW - 2.f * dockInset);
    if (total > maxTotal) {
        const float f = std::max(0.42f, maxTotal / total);
        dockFs *= f; dockPad *= f; dockGap *= f; dockInset *= std::max(0.6f, f);
        measureDock();
        const float maxTotal2 = std::max(120.f, maxOuterW - 2.f * dockInset);
        if (total > maxTotal2 && total > 1.f) {
            const float f2 = std::max(0.55f, maxTotal2 / total);
            dockFs *= f2; dockPad = std::max(3.f, dockPad * f2); dockGap = std::max(2.f, dockGap * f2);
            measureDock();
        }
    }

    dockanim::Input din{};
    din.W = W; din.H = H; din.s = s;
    din.expW = total + 2.f * dockInset;
    din.expH = bh + 20.f * s;
    din.mouseX = mouseX; din.mouseY = mouseY;
    din.idleSec = (float)std::max(0.0, now - lastMouseMove);
    din.dt = (float)dt;
    din.blocked = showSettings || showHelp || isSaver;
    din.forceOpen = dockNav.active;
    din.overrideT = dockOverride;
    dockanim::State dst{dockT, dockTarget};
    const dockanim::Frame df = dockanim::step(din, dst);
    dockT = dst.t; dockTarget = dst.target;
    if (!df.visible) return;

    // Subtle accent wake-up glow when pointer touches the resting pill
    if (df.pillGlowA > 0.01f) {
        g.glowEllipse(df.curX + df.curW * 0.5f, df.curY + df.curH * 0.5f, df.curW * 0.65f, std::max(10.f * s, df.curH * 1.8f), pal.accent, 0.16f * df.pillGlowA);
    }
    // Soft shadow emerging smoothly as the pill inflates into the floating dock
    if (df.shadowA > 0.005f) {
        g.fillRoundRect(df.curX, df.curY + 3.f * s, df.curW, df.curH, df.curR, Color{0, 0, 0, (pal.dark ? 0.22f : 0.11f) * df.shadowA});
    }
    // Single seamless liquid-glass capsule morphing from resting pill into frosted dock plate
    const Color pillBase = mulA(df.inPill ? lerp(pal.ink2, pal.ink, 0.35f) : pal.ink2, pal.dark ? 0.45f : 0.48f);
    const Color dockBase = withA(pal.plate, pal.dark ? 0.94f : 0.96f);
    const Color fillC = mulA(lerp(pillBase, dockBase, smoothstep(0.05f, 0.52f, df.e)), df.vis);
    g.fillRoundRect(df.curX, df.curY, df.curW, df.curH, df.curR, fillC);
    if (df.rimA > 0.005f) {
        const Color rimC = (df.inPill && df.e < 0.45f)
            ? lerp(withA(pal.accent, 0.55f * df.rimA), mulA(pal.line, df.rimA), smoothstep(0.10f, 0.45f, df.e))
            : mulA(pal.line, (0.95f + 0.15f * df.e) * df.rimA);
        g.strokeRoundRect(df.curX + 0.5f, df.curY + 0.5f, std::max(1.f, df.curW - 1.f), std::max(1.f, df.curH - 1.f), std::max(0.5f, df.curR - 0.5f), rimC, std::max(1.f, s));
    }
    // Absorb clicks over the dock capsule / active pill so tapping gaps never accidentally toggles fullscreen
    if (df.swallowClick) {
        if (df.e > 0.30f) addHit(*this, df.curX, df.curY, df.curW, df.curH, HIT_DOCK_BG);
        else addHit(*this, df.pillX - 24.f * s, df.pillY - 18.f * s, df.pillW + 48.f * s, H - (df.pillY - 18.f * s), HIT_DOCK_BG);
    }

    // Navigation buttons smoothly bloom inside the rounded capsule clip as it opens past 36%
    if (df.contentA > 0.02f) {
        Palette Pd = pal;
        for (Color* col : {&Pd.ink, &Pd.ink2, &Pd.ink3, &Pd.line, &Pd.panel, &Pd.plate, &Pd.accent}) col->a *= df.contentA;
        Ctx c{g, *this, Pd, W, H, s};
        const float btnY = (df.curY + df.curH * 0.5f) - bh * 0.5f;
        const bool needClip = df.e < 0.995f || total > df.curW - 2.f * s;
        if (needClip) g.pushRoundRectClip(df.curX + 1.f, df.curY + 1.f, std::max(1.f, df.curW - 2.f), std::max(1.f, df.curH - 2.f), std::max(0.5f, df.curR - 1.f));
        float x = (W - total) * 0.5f;
        std::vector<SegItem> faceSegs;
        size_t sepIdx = bs.size();
        for (size_t i = 0; i < bs.size(); ++i) {
            if (bs[i].label == L"|") { sepIdx = i; break; }
            const int hitId = dockanim::buttonClickable(df, x, ws[i], s) ? bs[i].id : 0;
            faceSegs.push_back({bs[i].label, x, ws[i], bs[i].active, hitId, (uint64_t)bs[i].id});
            x += ws[i] + dockGap;
        }
        if (dockNav.active && !dockNav.switched && df.contentA >= 0.60f) ++dockNav.seedFrames;
        if (dockNav.active && dockNav.switched && !dockNav.pulseSent) {
            for (const SegItem& seg : faceSegs) {
                if (seg.glassKey == (uint64_t)(HIT_FACE0 + dockNav.targetFace)) {
                    glass.onPress(seg.glassKey, seg.x + seg.w * 0.5f, btnY + bh * 0.5f, seg.x, btnY, seg.w, bh, 1.15f, false);
                    dockNav.pulseSent = true;
                    break;
                }
            }
        }
        drawSlidingButtons(c, glassfx::SLIDE_DOCK_FACE, btnY, bh, faceSegs, F_MONO_M, dockFs, df.canHit);
        for (size_t i = sepIdx; i < bs.size(); ++i) {
            if (bs[i].label == L"|") {
                g.line(x + ws[i] * 0.5f, btnY + 8.f * s, x + ws[i] * 0.5f, btnY + bh - 8.f * s, Pd.line, std::max(1.f, s), false);
            } else {
                const int hitId = dockanim::buttonClickable(df, x, ws[i], s) ? bs[i].id : 0;
                drawButton(c, x, btnY, ws[i], bh, bs[i].label, bs[i].active, hitId, F_MONO_M, dockFs, (uint64_t)bs[i].id, df.canHit);
            }
            x += ws[i] + dockGap;
        }
        if (needClip) g.popRoundRectClip();
    }
}

// ---------------------------------------------------------------- Overlays: help, earthquake alert and toast
void App::renderOverlays(Gfx& g, int w, int h) {
    const float W = (float)w, H = (float)h, s = layoutScale(w, h);
    const Palette& P = pal;
    { Ctx c{g, *this, pal, W, H, s}; drawEventTooltip(c); drawHolidayTooltip(c); }
    if (showSettings) renderSettings(g, w, h);

    const quakes::Quake* q = activeQuakeAlert();
    const bool isRealQuake = q != nullptr && q != &quakeDemo;
    // R11: Real urgent earthquakes ALWAYS remain visible & dismissible on top of Help (only synthetic TEST ALERT hides behind Help).
    const bool showQuakeBanner = (q != nullptr) && (!showHelp || isRealQuake);

    if (showHelp) {
        g.fillRect(0, 0, W, H, withA(P.plate, 0.965f));
        const float minHelpY = showQuakeBanner ? (96.f * s) : (24.f * s);
        float cw = std::min(W - 80 * s, 1040 * s), x0 = (W - cw) * 0.5f, y0 = std::max(minHelpY, (H - 780 * s) * 0.5f);
        g.text(F_SERIF_I, 76 * s, x0, y0 + 70 * s, L"Meridian", P.ink);
        g.text(F_LIGHT, 22 * s, x0, y0 + 108 * s, L"An always-on clock with the sky, the moon, the weather and what is special today.", P.ink2);
        struct K { const wchar_t* k; const wchar_t* d; };
        const bool packs = !livePacks().empty();
        const K ks[] = {
            {L"T", packs ? L"Cycle theme: all eleven, then your theme packs" : L"Cycle theme: all eleven"},
            {L"O", L"Switch between Sky Dome and live 3D Solar System Orrery (on Sky)"},
            {L"Left  Right", packFaceKeys.empty() ? L"Switch face: Sky, Quiet, Timer, Almanac, Widgets, Focus, ASCII  (1–7 also)" : L"Switch face: Sky, Quiet, Timer, Almanac, Widgets, Focus, ASCII, then theme packs  (1–9 also)"},
            {L"F   F11", L"Fullscreen  (double-click too, Esc leaves)"}, {L"Space", L"Start / pause Focus, timer, stopwatch or alarm; dismiss a ringing one"},
            {L"R   L", L"Reset  ·  stopwatch lap"}, {L"0–9", L"Type a time on Focus, Timer or Alarm, like a microwave"},
            {L"+   -", L"Adjust the timer or alarm by a minute  (Shift for more)"}, {L"S   C   H", L"Seconds on/off  ·  °C/°F  ·  12/24 hour"},
            {L"P   K", L"Keep window on top  ·  keep the screen awake"}, {L"[   ]", L"Dim / brighten  (mouse wheel too)"},
            {L"B", L"Red Ember theme during bedtime hours"}, {L"W   N", L"Refresh the weather  ·  next place"},
            {L"Tab", L"Next panel on the Sky face, next page on the Widgets face  (Shift for back)"},
            {L"M", L"Burn-in pixel shift on/off"}, {L",", L"Settings: widgets, rotation, sky map, quiet face, elements, weather, places"},
            {L"G", L"Open settings.ini"}, {L"?   Esc", L"This help"},
        };
        const int nk = (int)(sizeof ks / sizeof ks[0]);
        float ky = y0 + 170 * s;
        float rowH = std::max(24.f * s, std::min(42.f * s, (H - 64 * s - ky) / (nk + 1)));
        for (int i = 0; i < nk; ++i) {
            float yy = ky + i * rowH;
            g.line(x0, yy + 0.3f * rowH, x0 + cw, yy + 0.3f * rowH, P.line, std::max(1.f, s), false);
            g.text(F_MONO_M, 17 * s, x0, yy, ks[i].k, P.accent, Align::Left, 0.08f);
            g.text(F_LIGHT, 20 * s, x0 + 240 * s, yy, g.ellipsize(F_LIGHT, 20 * s, ks[i].d, std::max(120 * s, cw - 240 * s)), P.ink);
        }
        g.text(F_MONO, 13.5f * s, x0, ky + nk * rowH + 14 * s, L"Sun, moon and planets are computed on this PC. Live multi-source weather, AQI, and optional space weather, storms & USGS earthquakes.", P.ink3, Align::Left, 0.06f);
    }

    // Opt-in Earthquake Alert banner (top-center frosted crimson/amber Liquid Glass card, full-details or compact mode)
    if (showQuakeBanner) {
        Ctx c{g, *this, pal, W, H, s};
        const bool isDemo = (q == &quakeDemo);
        const bool details = st.quakeDetails;
        const bool urgent = q->mag >= 6.0;
        const Color danger = urgent ? rgb(0xFF4F5E) : rgb(0xFF9F43);
        const float pulse = 0.55f + 0.45f * (float)std::sin(now * 6.0);
        const std::string tag = isDemo ? "TEST ALERT" : std::string(quakes::severityLabel(q->mag, q->tsunami));
        const std::string distTxt = (!isDemo && !home.name.empty() && q->distKm < 15.0)
            ? ("NEAR " + util::upper(home.name))
            : (util::upper(quakes::where(*q)) + (!isDemo && !home.name.empty() ? (" OF " + util::upper(home.name)) : std::string()));
        const std::wstring head = Ws(fmt("%s  \xC2\xB7  M%.1f  \xC2\xB7  %s", tag.c_str(), q->mag, distTxt.c_str()));
        std::wstring sub;
        if (details || q->tsunami) {
            std::string sl;
            if (q->tsunami) sl = "Check official tsunami bulletins";
            if (details) {
                if (q->depthKm > 0.1) sl += (sl.empty() ? "" : "  \xC2\xB7  ") + fmt("Depth %.0f km", q->depthKm);
                const std::string age = quakes::ageText(q->timeSec, now);
                if (!age.empty()) sl += (sl.empty() ? "" : "  \xC2\xB7  ") + age;
                if (!q->place.empty()) sl += (sl.empty() ? "" : "  \xC2\xB7  ") + q->place;
            }
            sub = Ws(sl);
        }
        const bool showSub = !sub.empty();
        const float fsHead = 14.5f * s, fsSub = 14.5f * s, btnFs = 11.5f;
        const float btnW = isSaver ? 0.f : (g.textWidth(F_MONO_M, btnFs * s, L"DISMISS", 0.12f) + 28.f * s);
        const float padL = 44.f * s, padR = isSaver ? 22.f * s : (btnW + 30.f * s);
        const float maxCardW = std::min(W - 36.f * s, showSub ? 860.f * s : 620.f * s);
        const float maxTextW = std::max(140.f * s, maxCardW - padL - padR);
        const std::wstring headEl = g.ellipsize(F_MONO_M, fsHead, head, maxTextW, 0.10f);
        const std::wstring subEl = showSub ? g.ellipsize(F_LIGHT, fsSub, sub, maxTextW) : L"";
        const float textW = std::max(g.textWidth(F_MONO_M, fsHead, headEl, 0.10f),
                                     showSub ? g.textWidth(F_LIGHT, fsSub, subEl) : 0.f);
        const float cardW = std::min(maxCardW, padL + textW + padR);
        const float cardH = showSub ? 68.f * s : 46.f * s;
        const float cx = (W - cardW) * 0.5f;
        const float cy = std::max(12.f, 18.f * s);
        const float rad = showSub ? 20.f * s : cardH * 0.5f;
        // Soft alert aura + shadow + frosted crimson-tinted Liquid Glass body
        g.glowEllipse(cx + cardW * 0.5f, cy + cardH * 0.5f, cardW * 0.52f, cardH * 1.15f, danger, 0.16f + 0.08f * pulse);
        g.fillRoundRect(cx, cy + 4.f * s, cardW, cardH, rad, Color{0, 0, 0, P.dark ? 0.34f : 0.18f});
        g.fillRoundRect(cx, cy, cardW, cardH, rad, withA(P.plate, P.dark ? 0.95f : 0.97f));
        g.fillRoundRect(cx, cy, cardW, cardH, rad, withA(danger, P.dark ? 0.14f : 0.10f));
        g.strokeRoundRect(cx + 0.5f, cy + 0.5f, cardW - 1.f, cardH - 1.f, rad, withA(danger, 0.62f + 0.25f * pulse), std::max(1.2f, 1.4f * s));
        // Pulsing seismic beacon dot
        const float dotX = cx + 22.f * s, dotY = cy + cardH * 0.5f;
        g.glow(dotX, dotY, 16.f * s, danger, 0.45f * pulse);
        g.fillCircle(dotX, dotY, (4.8f + 1.0f * pulse) * s, danger);
        g.fillCircle(dotX, dotY, 2.2f * s, Color{1, 1, 1, 0.85f});
        if (showSub) {
            g.text(F_MONO_M, fsHead, cx + padL, cy + 25.f * s, headEl, P.dark ? lerp(P.ink, danger, 0.30f) : lerp(P.ink, danger, 0.45f), Align::Left, 0.10f);
            g.text(F_LIGHT, fsSub, cx + padL, cy + 50.f * s, subEl, P.ink2);
        } else {
            g.text(F_MONO_M, fsHead, cx + padL, cy + cardH * 0.5f + g.capHeight(F_MONO_M, fsHead) * 0.5f, headEl, P.dark ? lerp(P.ink, danger, 0.30f) : lerp(P.ink, danger, 0.45f), Align::Left, 0.10f);
        }
        if (!isSaver) {
            addHit(*this, cx, cy, cardW, cardH, HIT_DOCK_BG);
            const float bh = 30.f * s;
            const float bx = cx + cardW - btnW - 12.f * s;
            const float by = cy + (cardH - bh) * 0.5f;
            drawButton(c, bx, by, btnW, bh, L"DISMISS", false, HIT_QUAKE_DISMISS, F_MONO_M, btnFs, (uint64_t)HIT_QUAKE_DISMISS, true);
        }
    }
    if (now < toastUntil && !toast.empty()) {
        float al = clamp01((float)(toastUntil - now) / 0.4f);
        float fs = 21 * s; float tw = g.textWidth(F_MEDIUM, fs, toast, 0.02f);
        float bw = tw + 52 * s, bh = 46 * s, bx = (W - bw) * 0.5f, by = H - 120.f * s;
        g.fillRoundRect(bx, by, bw, bh, bh * 0.5f, withA(P.plate, 0.94f * al));
        g.strokeRoundRect(bx + 0.5f, by + 0.5f, bw - 1, bh - 1, bh * 0.5f, mulA(P.line, al), std::max(1.f, s));
        g.text(F_MEDIUM, fs, W * 0.5f, by + bh * 0.5f + g.capHeight(F_MEDIUM, fs) * 0.5f, toast, mulA(P.ink, al), Align::Center, 0.02f);
    }
}

} // namespace app
