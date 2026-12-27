// Meridian built-in year-round "ASCII" tab (FACE_ASCII):
//   - Giant interactive typographic ASCII Live Clock (HH : MM : SS) with LegendaryTech-inspired
//     swept hover wake, 20 Hz ASCII scramble, and sub-pixel RGB chromatic split
//   - Optional swimming ASCII sharks ocean backdrop with dynamic legibility moat
//   - Bottom-Left: WORLD CLOCK (11 landmark countries) with 192x60 LED country artwork + compact 5x9 pixel clock
//                  (automatically hides the duplicate clock and showcases full artwork on your own local timezone)
//   - Bottom-Center: Live Meridian Weather + 16-condition cursor-reactive 36x12 ASCII Weather Diorama & AQI
//   - Bottom-Right: Static astronomical GLOBAL DAY / NIGHT terminator + Current Midnight (00:00) meridian map
//   - Hard 90-degree architectural edges, full resize/portrait optimization, and Settings > ASCII integration
#include "scene_ascii_engine.h"

namespace app {
namespace {

using namespace gfx;
using namespace ascii_fx;

struct AsciiTabState {
    dm_ocean::OceanBackdrop ocean;
    TypoAsciiEngine clockEng;
    AsciiWeatherWidget weather;
    double lastFrameNow = -1e9;
    uint32_t lastClickSeq = 0;

    void release(Gfx& g) {
        ocean.release(g);
        clockEng.release(g);
        weather.release(g);
        asciiWorldLandmarkRelease(g);
        lastFrameNow = -1e9;
    }
};

static AsciiTabState g_ascii;

} // namespace

void asciiRelease(Gfx& g) { g_ascii.release(g); }

void App::renderAscii(Gfx& g, int w, int h) {
    const float W = (float)w, H = (float)h;
    if (W < 64.f || H < 64.f) return;

    const bool portrait = (W < H * 0.95f);
    const bool compactW = (W < 860.f);
    const bool stackCards = portrait || compactW;
    const float s = clampf(std::min(W / 1920.f, H / 1080.f), 0.48f, 1.45f);
    const float emb = pal.ember;
    const HudTokens T = HudTokens::make(emb);
    const MoodPalette MP = getMoodPalette(st.asciiMood, emb);
    const bool uiActive = !showSettings && !showHelp && !isSaver;

    const util::LocalTime LT = util::toLocal(now, tzOff);
    const GlobalSolarInfo solar = computeGlobalSolar(now);
    const float dtF = (float)std::max(0.0, std::min(0.1, dt));
    const bool snapReset = (g_ascii.lastFrameNow < -1e8 || std::fabs(now - g_ascii.lastFrameNow) > 1.5);
    g_ascii.lastFrameNow = now;

    // 1. Deep abyssal obsidian backdrop
    g.fillRect(0.f, 0.f, W, H, emberize(rgb(0x05080F), emb));

    const float edgeX = clampf(26.f * s, 12.f, 34.f);
    const float topY  = clampf(14.f * s, 10.f, 20.f);
    const float barH  = clampf(32.f * s, 24.f, 36.f);
    const float botMargin = clampf(28.f * s, 16.f, 34.f); // clean breathing room above resting dock pill

    // Compute adaptive bottom module bounds FIRST so the giant ASCII clock always centers cleanly in open space!
    const bool debloat = st.asciiDebloat;
    const float gap = clampf(16.f * s, 10.f, 20.f);
    const float cardH = stackCards
        ? clampf(std::min(H * 0.165f, 152.f * s), 104.f, 160.f)
        : clampf(std::min(H * 0.170f, 162.f * s), 112.f, 174.f);
    const float wxStackH = stackCards
        ? clampf(std::min(H * 0.150f, 128.f * s), 92.f, 138.f)
        : 0.f;
    const float cardY = H - botMargin - cardH;
    const float modulesTopY = debloat ? (H - botMargin) : (stackCards ? (cardY - gap - wxStackH) : cardY);
    const float topZoneEnd = topY + barH + (portrait ? 24.f * s : 8.f * s);
    const float openTop = topZoneEnd + 6.f * s;
    const float openBot = std::max(openTop + 80.f, modulesTopY - 12.f * s);
    const float openMidY = (openTop + openBot) * 0.5f;

    // 2. Ensure Typographic ASCII clock grid fits cleanly inside the open vertical & horizontal zone
    g_ascii.clockEng.ensureReady(g, w, h, portrait, st.asciiFont, false, false, openBot - openTop);
    const int cols = g_ascii.clockEng.cols, rows = g_ascii.clockEng.rows;
    const int cw = g_ascii.clockEng.cw, ch = g_ascii.clockEng.ch;
    const int dW = g_ascii.clockEng.digCols, dH = g_ascii.clockEng.digRows, cW = g_ascii.clockEng.colCols;

    const float cxG = (cols - 1) * 0.5f;
    // Shift slightly above visual midpoint of open zone to account for unit labels + AM/PM sub-line beneath digits
    const float cyG = clampf((openMidY - 14.f * s) / std::max(1.f, (float)ch), (float)(dH / 2 + 4), (float)(rows - dH / 2 - 4));
    const int pairGap = portrait ? 1 : 2;
    const int sepPad  = portrait ? 1 : 2;
    const int sepW    = sepPad + cW + sepPad;
    const int wPair   = 2 * dW + pairGap;
    const int totalRowW = 3 * wPair + 2 * sepW;
    const bool stacked = portrait || (totalRowW > cols - 6);

    dm_ocean::MoatRect m1{}, m2{};
    if (!stacked) {
        int sx = (cols - totalRowW) / 2, sy = (int)std::lround(cyG - dH * 0.5f);
        m1 = {true, (sx - 4.f) * cw, (sy - 3.f) * ch, (sx + totalRowW + 4.f) * cw, (sy + dH + 5.5f) * ch};
    } else {
        int mw = wPair * 2 + sepW;
        int yTop = (int)std::lround(cyG - dH - 1.5f);
        int yBot = (int)std::lround(cyG + 2.5f);
        m1 = {true, (cxG - mw * 0.5f - 4.f) * cw, (yTop - 3.f) * ch, (cxG + mw * 0.5f + 4.f) * cw, (yBot + dH + 5.f) * ch};
    }

    // 3. Optional Live ASCII Sharks Ocean Backdrop (Settings > ASCII > ASCII sharks ocean)
    if (st.asciiSharks) {
        if (canvasClickSeq != g_ascii.lastClickSeq) {
            g_ascii.lastClickSeq = canvasClickSeq;
            if (uiActive && canvasClickX >= 0.f && canvasClickY >= 0.f)
                g_ascii.ocean.splash(canvasClickX, canvasClickY);
        }
        float mCx = (m1.x0 + m1.x1) * 0.5f, mCy = (m1.y0 + m1.y1) * 0.5f;
        g_ascii.ocean.setClearEllipse(mCx, mCy,
                                      std::max(W * 0.24f, (m1.x1 - m1.x0) * 0.54f),
                                      std::max(H * 0.14f, (m1.y1 - m1.y0) * 0.60f));
        g_ascii.ocean.ensureReady(g, W, H, portrait, emb);
        g_ascii.ocean.setPointer(mouseX, mouseY, uiActive && mouseInside);
        g_ascii.ocean.stepAndRender(g, dtF, snapReset, emb, 1.f, m1, m2);
    } else {
        g_ascii.lastClickSeq = canvasClickSeq;
        // Subtle calm terminal grid when sharks are switched off
        const float gridPitch = std::max(16.f, 24.f * s);
        const Color gCol = withA(T.graphInk, 0.14f);
        for (float gx = gridPitch; gx < W; gx += gridPitch) g.line(gx, 0.f, gx, H, gCol, 0.75f, false);
        for (float gy = gridPitch; gy < H; gy += gridPitch) g.line(0.f, gy, W, gy, gCol, 0.75f, false);
    }

    // 4. Step Giant Interactive Typographic ASCII Clock (zero 1-Hz bottom splash!)
    g_ascii.clockEng.beginFrame();
    g_ascii.clockEng.stepHoverField(dtF, mouseTrail, mouseX, mouseY, uiActive && mouseInside, st.asciiHover, s);
    mouseTrail.clear();

    const int dispH = st.h24 ? LT.hh : ((LT.hh % 12 == 0) ? 12 : (LT.hh % 12));
    const int digs[6] = { dispH / 10, dispH % 10, LT.mm / 10, LT.mm % 10, LT.ss / 10, LT.ss % 10 };
    g_ascii.clockEng.stepClockSlots(6, digs, dtF, snapReset, st.asciiAnim);
    float lblX[3]{}, lblY[3]{};
    const float colonPulse = 0.58f + 0.42f * std::cos((float)LT.fracSec * 2.f * PI_F);

    if (!stacked) {
        int x0 = (cols - totalRowW) / 2;
        int y0 = (int)std::lround(cyG - dH * 0.5f);
        int si = 0;
        for (int pair = 0; pair < 3; ++pair) {
            int ps = x0;
            for (int k = 0; k < 2; ++k) {
                g_ascii.clockEng.plotAnimatedDigit(g_ascii.clockEng.slots[si], x0, y0, now, st.asciiAnim, MP, emb);
                x0 += dW + (k == 0 ? pairGap : 0);
                ++si;
            }
            lblX[pair] = (ps + x0) * 0.5f * cw;
            lblY[pair] = (y0 + dH + 2.0f) * ch;
            if (pair < 2) {
                g_ascii.clockEng.plotAsciiColon(x0 + sepPad, y0, colonPulse, MP);
                x0 += sepW;
            }
        }
    } else {
        // Resize-safe 2-row stacked HH:MM / SS centered inside openTop..openBot!
        const int topW = wPair * 2 + sepW;
        const int rowGap = std::max(3, (int)std::lround(dH * 0.28f));
        const int totalStackH = dH * 2 + rowGap;
        int yTop = clampi((int)std::lround((openMidY - totalStackH * 0.5f * ch - 12.f * s) / std::max(1.f, (float)ch)),
                          (int)std::ceil(openTop / std::max(1.f, (float)ch)),
                          std::max(1, rows - totalStackH - 4));
        int yBot = yTop + dH + rowGap;
        int x0 = (cols - topW) / 2, si = 0, xs = x0;
        for (int k = 0; k < 2; ++k) {
            g_ascii.clockEng.plotAnimatedDigit(g_ascii.clockEng.slots[si], x0, yTop, now, st.asciiAnim, MP, emb);
            x0 += dW + (k == 0 ? pairGap : 0); ++si;
        }
        lblX[0] = (xs + x0) * 0.5f * cw; lblY[0] = (yTop + dH + 1.6f) * ch;
        g_ascii.clockEng.plotAsciiColon(x0 + sepPad, yTop, colonPulse, MP); x0 += sepW;
        xs = x0;
        for (int k = 0; k < 2; ++k) {
            g_ascii.clockEng.plotAnimatedDigit(g_ascii.clockEng.slots[si], x0, yTop, now, st.asciiAnim, MP, emb);
            x0 += dW + (k == 0 ? pairGap : 0); ++si;
        }
        lblX[1] = (xs + x0) * 0.5f * cw; lblY[1] = (yTop + dH + 1.6f) * ch;
        x0 = (cols - wPair) / 2; xs = x0;
        for (int k = 0; k < 2; ++k) {
            g_ascii.clockEng.plotAnimatedDigit(g_ascii.clockEng.slots[si], x0, yBot, now, st.asciiAnim, MP, emb);
            x0 += dW + (k == 0 ? pairGap : 0); ++si;
        }
        lblX[2] = (xs + x0) * 0.5f * cw; lblY[2] = (yBot + dH + 1.6f) * ch;
    }

    g_ascii.clockEng.composite(g, 1.f);

    // 5. Clean Architectural Unit Labels beneath main ASCII Time
    {
        static const wchar_t* const UNITS[3] = {L"HOURS", L"MINUTES", L"SECONDS"};
        const float uFs = clampf((stacked ? 11.5f : 13.8f) * s, 9.f, 15.5f);
        for (int i = 0; i < 3; ++i) {
            if (lblY[i] + 10.f * s > modulesTopY) continue;
            float tw = g.textWidth(F_MONO_M, uFs, UNITS[i], 0.24f);
            g.text(F_MONO_M, uFs, lblX[i], lblY[i], UNITS[i], withA(MP.unitLabel, 0.92f), Align::Center, 0.24f);
            g.line(lblX[i] - tw * 0.42f, lblY[i] + 5.5f * s, lblX[i] + tw * 0.42f, lblY[i] + 5.5f * s,
                   withA(MP.unitRule, 0.36f), 1.f, false);
        }
        const float subY = (stacked ? lblY[2] : lblY[1]) + 22.f * s;
        if (subY + 6.f * s < modulesTopY) {
            std::wstring subInfo = Ws(util::fmt("%s  \xC2\xB7  %s",
                st.h24 ? "24H" : (LT.hh < 12 ? "AM" : "PM"),
                fmtTzOffset(tzOff).c_str()));
            float sfs = clampf(10.2f * s, 8.2f, 11.8f);
            g.text(F_MONO, sfs, W * 0.5f, subY, subInfo, withA(T.slateInk, 0.85f), Align::Center, 0.14f);
        }
    }

    auto hovered = [&](float x, float y, float bw0, float bh0) -> bool {
        return uiActive && mouseInside && mouseX >= x && mouseX < x + bw0 && mouseY >= y && mouseY < y + bh0;
    };

    // 6. BOTTOM MODULE ROW (Hard-Edged Architectural Instruments — Exact Same Outer Card Frames!)
    auto isSameLocalCountryClock = [&](int idx, int cityOff) -> bool {
        // Never hide the world clock when its active time differs from the main ASCII clock!
        if (cityOff != tzOff) return false;
        // Both clocks show the exact same HH:MM:SS. Only CHN (3) and SGP (4) share UTC+08:00:
        // disambiguate CN vs SG when a country hint is known; otherwise hide the duplicate clock.
        if (idx == 3 || idx == 4) {
            std::string uIso;
            if (placeIdx == -1 && !homeCountry.empty()) uIso = util::upper(homeCountry);
            else if (placeIdx == -1 && !sysCountry.empty()) uIso = util::upper(sysCountry);
            const std::string gName = util::upper(st.geo.name);
            if (gName.find("SINGAPORE") != std::string::npos) uIso = "SG";
            else if (gName.find("BEIJING") != std::string::npos || gName.find("SHANGHAI") != std::string::npos || gName.find("CHINA") != std::string::npos) uIso = "CN";
            if (uIso == "CN") return idx == 3;
            if (uIso == "SG") return idx == 4;
        }
        return true;
    };

    // ---- CARD 1 (LEFT): WORLD CLOCK — 11 Country LED Landmark Artworks + Compact 5x9 Pixel Time (or Full Artwork on Local TZ)
    auto drawWorldClockCard = [&](float x, float y, float w0, float h0) {
        drawHardCard(g, x, y, w0, h0, T);
        const int nCountries = landmarkCountryCount();
        const int cIdx = clampi(st.asciiWorldCity, 0, nCountries - 1);
        const int cityOff = landmarkCountryLiveTzSec(cIdx, now);
        const util::LocalTime WT = util::toLocal(now, cityOff);
        const bool sameAsLocal = isSameLocalCountryClock(cIdx, cityOff);

        const float px = clampf(14.f * s, 9.f, 18.f);
        const float hfs = clampf(10.2f * s, 8.2f, 11.8f);
        const float navW = clampf(42.f * s, 32.f, 48.f), navH = clampf(18.f * s, 15.f, 21.f);
        const float navX = x + w0 - px - navW, navY = y + clampf(9.f * s, 7.f, 12.f);

        const std::string hdrRaw = sameAsLocal
            ? util::fmt("%s  \xC2\xB7  %s", landmarkCountryName(cIdx), landmarkCityName(cIdx))
            : util::fmt("WORLD CLOCK  \xC2\xB7  %s", landmarkCountryChipName(cIdx));
        std::wstring hdr = g.ellipsize(F_MONO_M, hfs, Ws(hdrRaw),
                                       std::max(40.f, (navX - 8.f * s) - (x + px)), 0.10f);
        g.text(F_MONO_M, hfs, x + px, y + clampf(21.f * s, 16.f, 24.f), hdr, T.slateInk, Align::Left, 0.10f);

        // Keep the < | > country-switcher arrows intact in the top-right corner
        bool hPv = hovered(navX, navY, navW * 0.5f, navH), hNx = hovered(navX + navW * 0.5f, navY, navW * 0.5f, navH);
        g.fillRect(navX, navY, navW, navH, emberize(rgb(0x04070E, 0.94f), emb));
        g.strokeRoundRect(navX, navY, navW, navH, 0.f, (hPv || hNx) ? withA(T.goldAccent, 0.78f) : T.cardBorder, 1.f);
        g.line(navX + navW * 0.5f, navY + 3.f, navX + navW * 0.5f, navY + navH - 3.f, withA(T.graphInk, 0.55f), 1.f, false);
        g.text(F_MONO_M, clampf(11.f * s, 9.f, 12.5f), navX + navW * 0.25f, navY + navH * 0.72f, L"\x2039", hPv ? T.goldAccent : T.pearlInk, Align::Center);
        g.text(F_MONO_M, clampf(11.f * s, 9.f, 12.5f), navX + navW * 0.75f, navY + navH * 0.72f, L"\x203A", hNx ? T.goldAccent : T.pearlInk, Align::Center);
        if (uiActive) {
            App* ap = this;
            addAction(navX, navY, navW * 0.5f, navH, [ap, nCountries] {
                ap->st.asciiWorldCity = (ap->st.asciiWorldCity + nCountries - 1) % nCountries;
                ap->cmd(CMD_SAVE);
            }, 0);
            addAction(navX + navW * 0.5f, navY, navW * 0.5f, navH, [ap, nCountries] {
                ap->st.asciiWorldCity = (ap->st.asciiWorldCity + 1) % nCountries;
                ap->cmd(CMD_SAVE);
            }, 0);
        }

        // Recessed inner frame aligned pixel-for-pixel vertically with the Live Weather diorama box
        const float boxX = x + px;
        const float boxY = y + clampf(29.f * s, 24.f, 34.f);
        const float boxW = std::max(60.f, w0 - px * 2.f);
        const float boxH = std::max(38.f, (y + h0 - clampf(11.f * s, 8.f, 14.f)) - boxY);
        const float innerY = boxY + 1.f;
        const float innerH = std::max(10.f, boxH - 2.f);
        g.fillRect(boxX, boxY, boxW, boxH, emberize(rgb(0x03060C, 0.97f), emb));

        if (sameAsLocal) {
            // Own country / identical local timezone: remove duplicate clock and showcase full panoramic LED artwork!
            const float aw = std::max(10.f, boxW - 2.f);
            g.pushClip(boxX + 1.f, innerY, aw, innerH);
            drawAsciiWorldLandmark(g, boxX + 1.f, innerY, aw, innerH, cIdx, now, emb, 1.f);
            g.popClip();
        } else {
            // Different country: Pure selectable World Clock face (0 = Digital HH:MM, 1 = Analog pixel watch; NEVER both, NO seconds!)
            const bool isAnalog = (st.asciiWorldFace == 1);
            const float prefBay = isAnalog ? std::max(innerH + 22.f * s, boxW * 0.27f) : (boxW * 0.34f);
            const float loBay   = isAnalog ? std::min(boxW * 0.36f, 94.f) : std::min(boxW * 0.40f, 108.f);
            const float hiBay   = isAnalog ? (boxW * 0.36f) : (boxW * 0.40f);
            const float bayW    = std::floor(clampf(prefBay, loBay, std::max(loBay, hiBay)));
            const float artX    = boxX + bayW;
            const float artW    = std::max(40.f, (boxX + boxW - 1.f) - artX);

            // Panoramic LED landmark diorama on the right with subtle left-edge vitrine vignette
            g.pushClip(artX, innerY, artW, innerH);
            drawAsciiWorldLandmark(g, artX, innerY, artW, innerH, cIdx, now, emb, 1.f);
            const float vigW = std::min(artW * 0.12f, 12.f * s);
            const float stripW = std::max(1.f, vigW * 0.25f);
            for (int vi = 0; vi < 4; ++vi) {
                const float va = 0.52f * (1.f - (float)vi * 0.25f) * (1.f - (float)vi * 0.25f);
                g.fillRect(artX + vi * stripW, innerY, stripW + 0.5f, innerH, emberize(rgb(0x03060C, va), emb));
            }
            g.popClip();

            // Subtle machined-obsidian depth gradient inside the left clock bay + watchmaker vertical rule
            g.vGradientRect(boxX + 1.f, innerY, std::max(1.f, bayW - 1.f), innerH,
                            emberize(rgb(0x060C17, 0.98f), emb), emberize(rgb(0x03060C, 0.98f), emb));
            g.line(boxX + 1.f, innerY, artX - 1.f, innerY, withA(T.cardTopSpec, 0.38f), 1.f, false);
            g.line(artX, boxY + 1.f, artX, boxY + boxH - 1.f, withA(T.graphInk, 0.58f), 1.f, false);
            g.line(artX, boxY + 1.f, artX, boxY + std::min(11.f, innerH * 0.16f), withA(T.goldAccent, 0.62f), 1.2f, false);

            const float bPad = clampf(9.5f * s, 6.f, 12.5f);
            const float bx0 = boxX + bPad;
            const float bwIn = std::max(40.f, bayW - bPad * 2.f);
            const bool tightH = (innerH < 92.f);

            // Top row: gold status pip + City name + hard-edged AM/PM/24H micro-badge pill
            const float tfs = clampf((tightH ? 8.4f : 9.4f) * s, 7.0f, 10.6f);
            const float badgeFs = clampf((tightH ? 7.6f : 8.4f) * s, 6.6f, 9.6f);
            const float topRowH = clampf((tightH ? 15.f : 19.f) * s, 12.f, 22.f);
            const float topCy = innerY + clampf((tightH ? 9.5f : 12.f) * s, 7.5f, 14.5f);
            const std::wstring ampmW = Ws((!isAnalog && st.h24) ? "24H" : (WT.hh < 12 ? "AM" : "PM"));
            const float badgePadX = clampf(4.5f * s, 3.f, 6.f);
            const float badgeW = g.textWidth(F_MONO_M, badgeFs, ampmW, 0.06f) + badgePadX * 2.f;
            const float badgeH = clampf((tightH ? 11.5f : 13.5f) * s, 10.f, 15.f);
            const float badgeX = bx0 + bwIn - badgeW;
            const float badgeY = std::floor(topCy - badgeH * 0.5f);
            const bool show24Tag = (!isAnalog && st.h24);
            const Color badgeAcc = show24Tag ? T.slateInk : MP.secondaryAccent;
            g.fillRect(badgeX, badgeY, badgeW, badgeH, withA(badgeAcc, 0.13f));
            g.strokeRoundRect(badgeX + 0.5f, badgeY + 0.5f, std::max(1.f, badgeW - 1.f), std::max(1.f, badgeH - 1.f), 0.f, withA(badgeAcc, 0.44f), 0.9f);
            g.text(F_MONO_M, badgeFs, badgeX + badgeW * 0.5f, badgeY + badgeH * 0.5f + g.capHeight(F_MONO_M, badgeFs) * 0.5f,
                   ampmW, withA(show24Tag ? T.slateInk : MP.secondaryBright, 0.95f), Align::Center, 0.06f);

            const float pipH = clampf((tightH ? 7.f : 9.f) * s, 5.5f, 10.f);
            g.fillRect(bx0, std::floor(topCy - pipH * 0.5f), 2.f, pipH, T.goldAccent);
            const float cityX = bx0 + 5.5f;
            g.text(F_MONO_M, tfs, cityX, topCy + g.capHeight(F_MONO_M, tfs) * 0.5f,
                   g.ellipsize(F_MONO_M, tfs, Ws(landmarkCityName(cIdx)), std::max(20.f, (badgeX - 5.f) - cityX), 0.07f),
                   T.goldAccent, Align::Left, 0.07f);

            // Bottom footer: hairline rule + UTC offset + relative hour delta
            const float bfs = clampf((tightH ? 7.8f : 8.6f) * s, 6.8f, 9.8f);
            const float botBase = innerY + innerH - clampf((tightH ? 5.f : 7.f) * s, 4.f, 9.f);
            const float ruleY = botBase - clampf((tightH ? 10.5f : 13.5f) * s, 9.f, 15.5f);
            g.line(bx0, ruleY, bx0 + bwIn, ruleY, withA(T.graphInk, 0.28f), 1.f, false);

            const int diffMin = (cityOff - tzOff) / 60;
            const std::string diffStr = util::fmt("%c%dH%s", diffMin >= 0 ? '+' : '-', std::abs(diffMin) / 60,
                                                  (std::abs(diffMin) % 60) ? util::fmt("%02d", std::abs(diffMin) % 60).c_str() : "");
            const std::wstring diffW = Ws(diffStr);
            const float dfW = g.textWidth(F_MONO_M, bfs, diffW, 0.04f);

            std::string utcLabel;
            if (bwIn < 118.f) {
                const char sg = cityOff < 0 ? '-' : '+';
                const int ab = std::abs(cityOff);
                utcLabel = (ab % 3600) ? util::fmt("UTC%c%d:%02d", sg, ab / 3600, (ab % 3600) / 60)
                                       : util::fmt("UTC%c%d", sg, ab / 3600);
            } else {
                utcLabel = fmtTzOffset(cityOff);
            }
            g.text(F_MONO, bfs, bx0, botBase,
                   g.ellipsize(F_MONO, bfs, Ws(utcLabel), std::max(20.f, bwIn - dfW - 4.f), 0.03f),
                   T.slateInk, Align::Left, 0.03f);
            g.text(F_MONO_M, bfs, bx0 + bwIn, botBase, diffW, withA(MP.secondaryAccent, 0.94f), Align::Right, 0.04f);

            // Center hero clock zone: strictly ONE pure clock face (Digital HH:MM OR Analog pixel dial)
            const float heroTop = innerY + topRowH + clampf(2.f * s, 1.f, 4.f);
            const float heroBot = ruleY - clampf(3.f * s, 2.f, 5.f);
            const float heroH = std::max(16.f, heroBot - heroTop);
            const float heroCy = heroTop + heroH * 0.5f;

            if (isAnalog) {
                // PURE PIXEL ANALOG WATCH FACE (23x23 high-craft dial, NO second hand, NO duplicate digital text)
                const float dialSz = std::floor(clampf(std::min(heroH - 2.f, bwIn - 4.f), 30.f, 70.f * s));
                drawPixelAnalogClock(g, bx0 + bwIn * 0.5f, heroCy, (dialSz - 6.f) * 0.5f, WT, T, MP, 1.f, false);
            } else {
                // PURE PIXEL DIGITAL CLOCK (Bold 5x9 LED matrix HH:MM, NO seconds, NO analog dial)
                const int wh = st.h24 ? WT.hh : ((WT.hh % 12 == 0) ? 12 : (WT.hh % 12));
                drawCompactPixelClock(g, bx0, heroTop + 1.f, bwIn, heroH - 2.f,
                                      wh, WT.mm, (float)WT.fracSec, T, MP, emb, 1.f);
            }
        }

        g.strokeRoundRect(boxX, boxY, boxW, boxH, 0.f, withA(T.graphInk, 0.52f), 1.f);
    };

    // ---- CARD 2 (CENTER): LIVE MERIDIAN WEATHER + 16-CONDITION REACTIVE ASCII WEATHER DIORAMA (NO fake demo arrows!)
    auto drawWeatherCard = [&](float x, float y, float w0, float h0) {
        const ResolvedAsciiWeather rw = resolveAsciiWeather(*this, emb);
        drawHardCard(g, x, y, w0, h0, T);

        const float px = clampf(14.f * s, 9.f, 18.f);
        const float hfs = clampf(10.2f * s, 8.2f, 11.8f);
        const float hdrY = y + clampf(21.f * s, 16.f, 24.f);

        float rightLimit = x + w0 - px;
        if (rw.isLive) {
            if (rw.hasAqi) {
                const float afs = clampf(9.2f * s, 7.6f, 10.6f);
                const std::wstring aqiW = Ws(rw.aqiText);
                const float aw = g.textWidth(F_MONO_M, afs, aqiW, 0.08f);
                const float dotSz = clampf(5.f * s, 4.f, 6.f);
                g.fillRect(rightLimit - aw - dotSz - 6.f * s, hdrY - dotSz - 1.f * s, dotSz, dotSz, withA(rw.aqiColor, 0.94f));
                g.text(F_MONO_M, afs, rightLimit, hdrY, aqiW, withA(rw.aqiColor, 0.94f), Align::Right, 0.08f);
                rightLimit -= aw + dotSz + 16.f * s;
            } else if (!rw.sourceTag.empty()) {
                const float sfs = clampf(8.8f * s, 7.4f, 10.0f);
                const std::wstring srcW = Ws(rw.sourceTag);
                const float sw = g.textWidth(F_MONO, sfs, srcW, 0.08f);
                g.text(F_MONO, sfs, rightLimit, hdrY, srcW, withA(T.slateInk, 0.72f), Align::Right, 0.08f);
                rightLimit -= sw + 12.f * s;
            }
        } else {
            // Only shown when the user explicitly turned on a preview chip inside Settings > ASCII: 1-click return to Live
            const float rfs = clampf(9.0f * s, 7.6f, 10.4f);
            const std::wstring rstW = L"BACK TO LIVE";
            const float rw0 = g.textWidth(F_MONO_M, rfs, rstW, 0.08f) + 14.f * s;
            const float rh0 = clampf(18.f * s, 15.f, 21.f);
            const float rx0 = rightLimit - rw0, ry0 = y + clampf(9.f * s, 7.f, 12.f);
            const bool hRst = hovered(rx0, ry0, rw0, rh0);
            g.fillRect(rx0, ry0, rw0, rh0, emberize(rgb(0x04070E, 0.94f), emb));
            g.strokeRoundRect(rx0, ry0, rw0, rh0, 0.f, hRst ? withA(rw.accent, 0.92f) : withA(rw.accent, 0.45f), 1.f);
            g.text(F_MONO_M, rfs, rx0 + rw0 * 0.5f, ry0 + rh0 * 0.71f, rstW, hRst ? T.pearlInk : rw.accent, Align::Center, 0.08f);
            if (uiActive) {
                App* ap = this;
                addAction(rx0, ry0, rw0, rh0, [ap] { ap->st.asciiWxPreview = 0; ap->cmd(CMD_SAVE); }, 0);
            }
            rightLimit = rx0 - 10.f * s;
        }

        std::string titleStr;
        if (rw.isLive) {
            titleStr = rw.placeTag.empty() ? "LIVE WEATHER" : ("LIVE WEATHER  \xC2\xB7  " + rw.placeTag);
        } else {
            titleStr = "WEATHER PREVIEW  \xC2\xB7  SETTINGS";
        }
        g.text(F_MONO_M, hfs, x + px, hdrY,
               g.ellipsize(F_MONO_M, hfs, Ws(titleStr), std::max(40.f, rightLimit - (x + px)), 0.10f),
               T.slateInk, Align::Left, 0.10f);

        // Recessed hard-edged live reactive 36x12 ASCII weather diorama box (STRICTLY clipped, NEVER overflows!)
        const float iconX = x + px;
        const float iconY = y + clampf(29.f * s, 24.f, 34.f);
        const float iconH = std::max(38.f, (y + h0 - clampf(11.f * s, 8.f, 14.f)) - iconY);
        const float iconW = clampf(w0 * (stackCards ? 0.36f : 0.45f), 130.f, std::min(326.f * s, w0 * 0.48f));
        const bool iHov = hovered(iconX, iconY, iconW, iconH);
        g.fillRect(iconX, iconY, iconW, iconH, emberize(rgb(0x03060C, 0.96f), emb));
        g.strokeRoundRect(iconX, iconY, iconW, iconH, 0.f, iHov ? withA(rw.accent, 0.76f) : withA(T.graphInk, 0.50f), 1.f);

        g_ascii.weather.render(g, iconX + 2.f, iconY + 2.f, std::max(10.f, iconW - 4.f), std::max(10.f, iconH - 4.f),
                               rw.kind, dtF, now, mouseX, mouseY, uiActive && mouseInside, st.asciiHover, emb, 1.f);

        // Right-side architectural telemetry (adaptive heights for short stacked/portrait cards!)
        const float tx = iconX + iconW + clampf(15.f * s, 10.f, 20.f);
        const float tw = std::max(60.f, (x + w0 - px) - tx);
        const bool compactH = (h0 < 126.f);
        const float tempFs = clampf((compactH ? 24.f : 31.f) * s, 18.f, 36.f);
        const float tempY = iconY + tempFs * 0.96f + (compactH ? 0.f : 4.f * s);
        g.text(F_MEDIUM, tempFs, tx, tempY, Ws(rw.tempText), T.pearlInk, Align::Left, 0.02f);
        const float tW0 = g.textWidth(F_MEDIUM, tempFs, Ws(rw.tempText), 0.02f);

        const float condX = tx + tW0 + clampf(12.f * s, 8.f, 16.f);
        const float condMaxW = std::max(30.f, (tx + tw) - condX);
        const float condFs = clampf((compactH ? 10.8f : 11.8f) * s, 8.8f, 13.5f);
        const float hintFs = clampf(8.8f * s, 7.2f, 10.0f);
        const float hintY = tempY - 1.f;
        const float condY = std::min(tempY - tempFs * 0.44f, hintY - hintFs - 4.5f);
        g.text(F_MONO_M, condFs, condX, condY,
               g.ellipsize(F_MONO_M, condFs, Ws(rw.condText), condMaxW, 0.08f), rw.accent, Align::Left, 0.08f);
        g.text(F_MONO, hintFs, condX, hintY,
               g.ellipsize(F_MONO, hintFs, Ws(rw.subLine), condMaxW, 0.03f),
               withA(T.slateInk, iHov ? 0.98f : 0.76f), Align::Left, 0.03f);

        const float divY = y + h0 - clampf(compactH ? 42.f * s : 52.f * s, 36.f, 56.f);
        g.line(tx, divY, tx + tw, divY, withA(T.graphInk, 0.34f), 1.f, false);
        const float colW = tw / 3.f;
        const float lfs = clampf(8.6f * s, 7.2f, 9.8f), vfs = clampf(11.2f * s, 8.8f, 12.8f);
        struct Met { const wchar_t* k; const std::string* v; };
        Met mets[3] = { {L"WIND", &rw.windText}, {L"HUMIDITY", &rw.humText}, {L"FEELS", &rw.feelsText} };
        for (int i = 0; i < 3; ++i) {
            float mx = tx + i * colW;
            g.text(F_MONO, lfs, mx, divY + clampf(15.f * s, 12.f, 18.f), mets[i].k, T.slateInk, Align::Left, 0.08f);
            g.text(F_MONO_M, vfs, mx, divY + clampf(31.f * s, 25.f, 35.f),
                   g.ellipsize(F_MONO_M, vfs, Ws(*mets[i].v), colW - 4.f, 0.04f),
                   withA(T.pearlInk, 0.90f), Align::Left, 0.04f);
        }
    };

    // ---- CARD 3 (RIGHT): STATIC ASTRONOMICAL GLOBAL DAY / NIGHT MAP (NO Expand, NO Big-Map Redirect!)
    auto drawStaticSolarMapCard = [&](float x, float y, float w0, float h0) {
        drawHardCard(g, x, y, w0, h0, T, false, false);
        const float px = clampf(14.f * s, 9.f, 18.f);
        const float hfs = clampf(10.2f * s, 8.2f, 11.8f);
        g.text(F_MONO_M, hfs, x + px, y + clampf(21.f * s, 16.f, 24.f), L"GLOBAL DAY / NIGHT", T.slateInk, Align::Left, 0.12f);
        if (w0 >= 250.f) {
            float tagFs = clampf(8.8f * s, 7.4f, 10.0f);
            g.text(F_MONO, tagFs, x + w0 - px, y + clampf(21.f * s, 16.f, 24.f), L"LIVE TERMINATOR", withA(T.slateInk, 0.72f), Align::Right, 0.08f);
        }

        const float mTop = y + clampf(31.f * s, 24.f, 36.f);
        const float footLineY = y + h0 - clampf(28.f * s, 22.f, 32.f);
        const float mBot = footLineY - 4.f * s;
        const float mp = std::min((w0 - px * 2.f) / 72.f, std::max(1.f, (mBot - mTop)) / 32.f);
        const float mgw = mp * 72.f, mgh = mp * 32.f;
        const float mx0 = x + (w0 - mgw) * 0.5f, my0 = mTop + ((mBot - mTop) - mgh) * 0.5f;
        const float midU = (float)((solar.lonMid + 180.0) / 360.0);
        const float dotSz = std::max(1.5f, mp * 0.72f);

        for (int r = 0; r < 32; ++r) {
            double cLat = 78.0 - ((r + 0.5) / 32.0) * 136.0;
            for (int c = 0; c < 72; ++c) {
                float cx = mx0 + (c + 0.5f) * mp, cy = my0 + (r + 0.5f) * mp;
                if (!worldLandMini72x32(c, r)) {
                    if ((c & 1) == 0 && (r & 1) == 0) g.fillRect(cx - 0.6f, cy - 0.6f, 1.2f, 1.2f, emberize(rgb(0x0F1A2A, 0.55f), emb));
                    continue;
                }
                double cLon = -180.0 + (c + 0.5) * (360.0 / 72.0);
                float sinAlt = solarElevationSin(cLat, cLon, solar);
                float dayT = clampf((sinAlt + 0.08f) / 0.16f, 0.f, 1.f);
                float sunBoost = clampf(sinAlt, 0.f, 1.f);
                Color nightCol = emberize(rgb(0x2894E8, 0.92f), emb);
                Color dayCol   = emberize(lerp(rgb(0xFF8C1A, 0.96f), rgb(0xFFBE4F, 0.98f), sunBoost * 0.75f), emb);
                g.fillRect(cx - dotSz * 0.5f, cy - dotSz * 0.5f, dotSz, dotSz, lerp(nightCol, dayCol, dayT));
            }
        }
        const float bx = mx0 + midU * mgw;
        g.glowEllipse(bx, my0 + mgh * 0.5f, 8.f * s, mgh * 0.52f, emberize(rgb(0xE8F6FF), emb), 0.24f);
        g.line(bx, my0 - 1.f, bx, my0 + mgh + 1.f, emberize(rgb(0xF5FAFF, 0.96f), emb), 1.3f, false);

        g.line(x + px, footLineY, x + w0 - px, footLineY, withA(T.graphInk, 0.32f), 1.f, false);
        const float fy = y + h0 - clampf(11.5f * s, 8.5f, 13.5f);
        const float ffs = clampf(9.0f * s, 7.4f, 10.4f);
        g.fillRect(x + px, fy - 6.f * s, 5.5f * s, 5.5f * s, emberize(rgb(0xFF9424), emb));
        g.text(F_MONO, ffs, x + px + 9.f * s, fy, L"DAY", withA(T.pearlInk, 0.88f), Align::Left, 0.05f);
        const float nx0 = x + px + 40.f * s;
        g.fillRect(nx0, fy - 6.f * s, 5.5f * s, 5.5f * s, emberize(rgb(0x2894E8), emb));
        g.text(F_MONO, ffs, nx0 + 9.f * s, fy, L"NIGHT", withA(T.pearlInk, 0.82f), Align::Left, 0.05f);
        std::wstring wMid = Ws(solar.midLabel);
        float mw0 = g.textWidth(F_MONO_M, ffs, wMid, 0.04f);
        g.text(F_MONO_M, ffs, x + w0 - px, fy, wMid, emberize(rgb(0xF5FAFF, 0.92f), emb), Align::Right, 0.04f);
        g.fillRect(x + w0 - px - mw0 - 7.f * s, fy - 7.f * s, 1.8f * s, 8.f * s, emberize(rgb(0xF5FAFF, 0.95f), emb));
    };

    if (!debloat) {
        const float fullW = W - edgeX * 2.f;
        if (!stackCards) {
            const float leftW = std::round(fullW * 0.285f), rightW = std::round(fullW * 0.305f);
            const float midW = fullW - leftW - rightW - gap * 2.f;
            drawWorldClockCard(edgeX, cardY, leftW, cardH);
            drawWeatherCard(edgeX + leftW + gap, cardY, midW, cardH);
            drawStaticSolarMapCard(edgeX + leftW + gap + midW + gap, cardY, rightW, cardH);
        } else {
            const float halfW = (fullW - gap) * 0.5f;
            drawWeatherCard(edgeX, cardY - gap - wxStackH, fullW, wxStackH);
            drawWorldClockCard(edgeX, cardY, halfW, cardH);
            drawStaticSolarMapCard(edgeX + halfW + gap, cardY, halfW, cardH);
        }
    }

    // 7. Clean 3-Zone Top Instrument Strip (Date-only center badge + 12H/24H switcher synced with st.h24)
    g.vGradientRect(0.f, 0.f, W, 62.f * s, emberize(rgb(0x04070D, 0.86f), emb), emberize(rgb(0x04070D, 0.f), emb));
    const float topCy = topY + barH * 0.5f;
    const float tfs = clampf(12.f * s, 9.5f, 13.5f);
    const float tcap = g.capHeight(F_MONO_M, tfs);
    const float pulseL = 0.72f + 0.28f * std::sin(util::phase(now, 3.5));
    drawHardLedSquare(g, edgeX + 5.f * s, topCy, 3.2f * s, MP.secondaryAccent, withA(T.pearlInk, pulseL), true, 0.75f * pulseL, 1.f);
    g.text(F_MONO_M, tfs, edgeX + 18.f * s, topCy + tcap * 0.5f, L"ASCII", T.pearlInk, Align::Left, 0.16f);
    if (W >= 620.f) {
        float nw = g.textWidth(F_MONO_M, tfs, L"ASCII", 0.16f);
        g.text(F_MONO, tfs * 0.92f, edgeX + 28.f * s + nw, topCy + tcap * 0.5f, L"\x00B7  MERIDIAN", T.slateInk, Align::Left, 0.10f);
    }

    // Centered Date-Only Badge (no UTC/LOCAL toggle!)
    {
        const float dfY = portrait ? (topY + barH + 6.f * s) : topY;
        const float dfs = clampf(11.5f * s, 9.f, 13.f);
        std::wstring dateTxt = Ws(util::fmt("%s  \xC2\xB7  %s %02d, %04d",
            util::upper(util::WEEKDAYS3[LT.wday]).c_str(),
            util::upper(util::MONTHS3[LT.m - 1]).c_str(), LT.d, LT.y));
        const float dbW = g.textWidth(F_MONO_M, dfs, dateTxt, 0.08f) + 30.f * s;
        const float dbX = (W - dbW) * 0.5f;
        drawHardCard(g, dbX, dfY, dbW, barH, T, false, false);
        g.text(F_MONO_M, dfs, dbX + dbW * 0.5f, dfY + barH * 0.5f + g.capHeight(F_MONO_M, dfs) * 0.5f,
               dateTxt, withA(T.pearlInk, 0.94f), Align::Center, 0.08f);
    }

    // Top-right hard-edged 12H / 24H toggle synced directly to Meridian's global st.h24
    if (W >= 480.f) {
        const float fmW = clampf(100.f * s, 76.f, 112.f);
        const float fmX = W - edgeX - fmW;
        const bool fHov = hovered(fmX, topY, fmW, barH);
        drawHardCard(g, fmX, topY, fmW, barH, T, false, fHov);
        const float sx = fmX + 4.f * s, sy = topY + 4.f * s, sw = fmW - 8.f * s, sh = barH - 8.f * s;
        const float hw = sw * 0.5f;
        const float ax = st.h24 ? (sx + hw + 1.f) : (sx + 1.f);
        g.fillRect(ax, sy + 1.f, hw - 2.f, sh - 2.f, withA(MP.secondaryAccent, 0.24f));
        g.strokeRoundRect(ax, sy + 1.f, hw - 2.f, sh - 2.f, 0.f, withA(MP.secondaryAccent, 0.80f), 1.f);
        g.line(sx + hw, sy + 2.f, sx + hw, sy + sh - 2.f, withA(T.graphInk, 0.45f), 1.f, false);
        const float ffs = clampf(9.8f * s, 8.f, 11.2f);
        const float fcap = g.capHeight(F_MONO_M, ffs);
        g.text(F_MONO_M, ffs, sx + hw * 0.5f, topCy + fcap * 0.5f, L"12H",
               withA(!st.h24 ? MP.secondaryBright : T.slateInk, 0.96f), Align::Center, 0.08f);
        g.text(F_MONO_M, ffs, sx + hw * 1.5f, topCy + fcap * 0.5f, L"24H",
               withA(st.h24 ? MP.secondaryBright : T.slateInk, 0.96f), Align::Center, 0.08f);
        if (uiActive) {
            App* ap = this;
            addAction(fmX, topY, fmW * 0.5f, barH, [ap] {
                if (ap->st.h24) { ap->st.h24 = false; ap->minuteCacheAt = -1e9; ap->dayIndex = -1; ap->cmd(CMD_SAVE); }
            }, 0);
            addAction(fmX + fmW * 0.5f, topY, fmW * 0.5f, barH, [ap] {
                if (!ap->st.h24) { ap->st.h24 = true; ap->minuteCacheAt = -1e9; ap->dayIndex = -1; ap->cmd(CMD_SAVE); }
            }, 0);
        }
    }
}

int asciiWorldCityCount() { return landmarkCountryCount(); }
const char* asciiWorldCityName(int idx) { return landmarkCountryChipName(idx); }
int asciiWxPreviewCount() { return ascii_fx::WX_KIND_COUNT; }
const char* asciiWxPreviewShortName(int idx) { return ascii_fx::wxPreviewLabel(idx); }

} // namespace app
