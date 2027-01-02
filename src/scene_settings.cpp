// Meridian: the hidden settings panel. Opened from the dock or with the comma key.
// Immediate mode: every control draws itself and registers a click handler (App::addAction) for the frame.
#include "scene.h"
#include "saver.h"
#include <shellapi.h>
#include <cmath>
#include <cctype>
#include <chrono>
#include <algorithm>
#include <memory>

namespace app {

using namespace gfx;
using util::fmt;

void App::addAction(float x, float y, float w, float h, std::function<void()> fn, uint64_t glassKey) {
    actions.push_back(std::move(fn));
    actionGlassKeys.push_back(glassKey);
    hits.push_back({x, y, w, h, HIT_ACTION0 + (int)actions.size() - 1});
}

namespace {

uint64_t fnvMix(uint64_t h, const void* data, size_t n) {
    const uint8_t* p = (const uint8_t*)data;
    for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ULL; }
    return h;
}
uint64_t settingsGlassKey(int tab, const char* kind, const char* id, uint64_t extra = 0) {
    uint64_t h = 14695981039346656037ULL;
    h = fnvMix(h, &tab, sizeof(tab));
    if (kind) h = fnvMix(h, kind, std::strlen(kind));
    const uint8_t sep = 0x1F;
    h = fnvMix(h, &sep, 1);
    if (id) h = fnvMix(h, id, std::strlen(id));
    if (extra) h = fnvMix(h, &extra, sizeof(extra));
    return (h & 0x00FFFFFFFFFFFFFFULL) | 0x2200000000000000ULL;
}
uint64_t settingsGlassKeyW(int tab, const char* kind, const std::wstring& id, uint64_t extra = 0) {
    uint64_t h = 14695981039346656037ULL;
    h = fnvMix(h, &tab, sizeof(tab));
    if (kind) h = fnvMix(h, kind, std::strlen(kind));
    const uint8_t sep = 0x1F;
    h = fnvMix(h, &sep, 1);
    if (!id.empty()) h = fnvMix(h, id.data(), id.size() * sizeof(wchar_t));
    if (extra) h = fnvMix(h, &extra, sizeof(extra));
    return (h & 0x00FFFFFFFFFFFFFFULL) | 0x2200000000000000ULL;
}

// To add a settings tab: add its name to these three lists, write a tabXxx() function below, and add a case in renderSettings().
const int NTABS = 15;
const char* const TAB_NAMES[NTABS] = {"WIDGETS", "ELEMENTS", "THEMES", "ROTATION", "SKY MAP", "QUIET", "SKY EVENTS", "WEATHER", "PLACE", "HOLIDAYS", "AWAY", "ASCII", "FOCUS", "WORLD", "ABOUT"};
const char* const TAB_TITLES[NTABS] = {"Widgets", "Elements", "Themes", "Rotation", "Sky map", "Quiet face", "Sky events", "Weather", "Place", "Holidays", "Away", "ASCII", "Focus", "World", "About"};
const char* const TAB_SUB[NTABS] = {"Choose what the Sky panel shows, and in which order.",
                                "Switch parts of the Sky face and of the window on or off.",
                                "Color palettes, minimalist clock fonts, theme packs and weather lighting.",
                                "The Sky panel cards take turns, with a transition between them.",
                                "Turn the sky: face any direction you like, or let it rotate freely.",
                                "Clouds, wind, rain, snow and storms drawn behind the clock.",
                                "Meteor showers, supermoons, planets and eclipses on the sky map.",
                                "Several free sources, tried in order until one of them answers.",
                                "Where the sky, the Sun and Moon times and the weather are for.",
                                "Whose public holidays to show: Sri Lanka, the UK, the US, or any mix.",
                                "Turn Meridian on when the PC is not used, then sleep or shut down when nobody comes back.",
                                "Typographic ASCII clock, digit transitions, hover wake, reactive weather diorama and world city.",
                                "Choose between Focus Studio and Blind Focus burning incense for the Focus tab.",
                                "Live orbital satellites, storms, earthquakes, aurora and calm astronomical earth layers.",
                                "Files, shortcuts and where the data comes from."};

bool parseNum(const std::string& s, double lo, double hi, double& out) {
    if (s.empty()) return false;
    char* e = nullptr; double v = std::strtod(s.c_str(), &e);
    if (e == s.c_str() || *e) return false;
    if (!(v >= lo && v <= hi)) return false;
    out = v; return true;
}
std::string coordText(const astro::Geo& g) {
    return fmt("%.2f\xC2\xB0%c  %.2f\xC2\xB0%c", std::fabs(g.lat), g.lat >= 0 ? 'N' : 'S', std::fabs(g.lon), g.lon >= 0 ? 'E' : 'W');
}
std::string cleanName(std::string n) {
    for (auto& ch : n) if (ch == '=' || ch == '\n' || ch == '\r') ch = '-';
    n = util::trim(n);
    while (!n.empty() && (n[0] == ';' || n[0] == '#' || n[0] == '[')) n.erase(0, 1);
    return n;
}
// "Today, 10:42 AM" or "Wed 28 Oct, 10:42 AM"
std::string stampText(const App& a, double t) {
    if (t <= 0) return "never";
    const util::LocalTime L = util::toLocal(t, a.tzOff), N = util::toLocal(a.now, a.tzOff);
    const std::string clk = util::fmtClock(t, a.tzOff, a.st.h24);
    if (L.y == N.y && L.m == N.m && L.d == N.d) return "Today, " + clk;
    return fmt("%s %d %s, ", util::WEEKDAYS3[L.wday], L.d, util::MONTHS3[L.m - 1]) + clk;
}
// "20 Dec 2026" from "2026-12-20"
std::string niceDate(const std::string& ymd) {
    int y = 0, m = 0, d = 0;
    if (std::sscanf(ymd.c_str(), "%d-%d-%d", &y, &m, &d) == 3 && m >= 1 && m <= 12) return fmt("%d %s %d", d, util::MONTHS3[m - 1], y);
    return ymd;
}
std::string agoText(double now, double t) {
    if (t <= 0) return "never";
    double d = std::max(0.0, now - t);
    if (d < 90) return "just now";
    if (d < 5400) return fmt("%d min ago", (int)std::lround(d / 60.0));
    if (d < 172800) return fmt("%d h ago", (int)std::lround(d / 3600.0));
    return fmt("%d days ago", (int)std::lround(d / 86400.0));
}

// What a click in a text box needs to find the character under it: the layout that was drawn this frame.
struct ClickMap {
    std::vector<std::wstring> lines;                   // the lines that are showing
    std::vector<size_t> startW;                        // where each of them starts in the whole text (UTF-16 units)
    std::vector<size_t> byteAt;                        // UTF-16 unit -> byte offset
    float x0 = 0, top = 0, lh = 0, fs = 0;
    Gfx* g = nullptr;
    size_t pick(float mx, float my) const {            // byte offset of the character boundary nearest the click
        if (lines.empty()) return 0;
        int li = lh > 0 ? (int)std::floor((my - top) / lh) : 0;
        li = std::max(0, std::min(li, (int)lines.size() - 1));
        const std::wstring& ln = lines[(size_t)li];
        const float rel = mx - x0;
        size_t lo = 0, hi = ln.size();                 // the longest start of the line that is still left of the click
        while (lo < hi) { const size_t mid = (lo + hi + 1) / 2; if (g->textWidth(F_LIGHT, fs, ln.substr(0, mid)) <= rel) lo = mid; else hi = mid - 1; }
        if (lo < ln.size() && rel - g->textWidth(F_LIGHT, fs, ln.substr(0, lo)) > g->textWidth(F_LIGHT, fs, ln.substr(0, lo + 1)) - rel) ++lo;
        return byteAt[std::min(startW[(size_t)li] + lo, byteAt.size() - 1)];
    }
};

struct UI {
    Ctx& c; App& a; Gfx& g; const Palette& P; float s;
    explicit UI(Ctx& cc) : c(cc), a(cc.a), g(cc.g), P(cc.P), s(cc.s) {}

    bool over(float x, float y, float w, float h) const { return !a.showHelp && a.mouseX >= x && a.mouseX <= x + w && a.mouseY >= y && a.mouseY <= y + h; }
    void act(float x, float y, float w, float h, std::function<void()> f, uint64_t glassKey = 0) { a.addAction(x, y, w, h, std::move(f), glassKey); }
    float capMid(FontId f, float size, float mid) { return mid + g.capHeight(f, size) * 0.5f; }
    Color acc() const { return tint(P, P.accent); }

    void drawSwitch(float rx, float mid, bool on, uint64_t key, bool hovered = false) {
        const float tw = 46 * s, th = 26 * s, x = rx - tw, y = mid - th * 0.5f;
        const bool hv = hovered || over(x - 4 * s, y - 4 * s, tw + 8 * s, th + 8 * s);
        const glassfx::Pose gp = a.glass.pose(key, x, y, tw, th, th * 0.5f, s, hv, false);
        const glassfx::TogglePose tp = a.glass.stepToggle(key, on);
        const Color offTrack = mulA(P.ink, 0.16f + 0.06f * gp.hoverT);
        const Color onTrack  = withA(acc(), 0.86f + 0.12f * gp.hoverT);
        const Color trackCol = lerp(offTrack, onTrack, tp.pos);
        g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, trackCol);
        const Color rimCol = lerp(lerp(P.line, withA(acc(), 0.55f), gp.hoverT),
                                  withA(lerp(acc(), P.ink, 0.25f), 0.72f + 0.20f * gp.hoverT), tp.pos);
        g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, std::max(1.f, gp.w - 1.f), std::max(1.f, gp.h - 1.f), std::max(0.5f, gp.r - 0.5f), rimCol, std::max(1.f, s));
        drawGlassEffects(c, key, gp, tp.pos > 0.5f, false);
        // Liquid-glass gliding droplet knob: elongates smoothly while zipping across the pill track
        const float rBase = std::max(4.f, gp.h * 0.5f - 3.f * s);
        const float travel = std::max(0.f, gp.w - gp.h);
        const float kcx = gp.x + gp.h * 0.5f + travel * tp.pos;
        const float kcy = gp.y + gp.h * 0.5f;
        const float extraW = (6.5f * tp.stretch + 1.8f * gp.holdT) * s;
        const float kw = std::min(gp.w - 6.f * s, 2.f * rBase + extraW);
        const float kh = std::max(6.f, 2.f * rBase - 1.6f * tp.stretch * s);
        const float kx = std::max(gp.x + 3.f * s, std::min(gp.x + gp.w - 3.f * s - kw, kcx - kw * 0.5f));
        const float ky = kcy - kh * 0.5f;
        const Color knobCol = lerp(lerp(P.ink2, P.ink, gp.hoverT), P.plate, tp.pos);
        g.fillRoundRect(kx, ky + 1.f * s, kw, kh, kh * 0.5f, Color{0, 0, 0, P.dark ? 0.22f : 0.12f});
        g.fillRoundRect(kx, ky, kw, kh, kh * 0.5f, knobCol);
        // Crisp glass specular glint on the upper side of the droplet knob
        const Color glintC = tp.pos > 0.5f ? Color{1, 1, 1, P.dark ? 0.28f : 0.45f} : Color{1, 1, 1, P.dark ? 0.36f : 0.55f};
        g.glowEllipse(kx + kw * 0.42f, ky + kh * 0.30f, kw * 0.30f, kh * 0.22f, glintC, 0.75f);
    }

    // a labelled on/off row; returns its height
    float toggle(float x, float y, float w, const char* label, const char* hint, bool& v, std::function<void()> after = {}) {
        const float h = hint ? 62.f * s : 46.f * s;
        const bool hv = over(x - 10 * s, y, w + 20 * s, h);
        if (hv) g.fillRoundRect(x - 10 * s, y + 2 * s, w + 20 * s, h - 4 * s, 14 * s, mulA(P.ink, 0.05f));
        const float mid = y + h * 0.5f;
        const float lw = w - 66 * s;
        if (hint) {
            g.text(F_LIGHT, 19.5f * s, x, mid - 3 * s, g.ellipsize(F_LIGHT, 19.5f * s, Ws(label), lw), P.ink);
            g.text(F_LIGHT, 14.f * s, x, mid + 17 * s, g.ellipsize(F_LIGHT, 14.f * s, Ws(hint), lw), P.ink3);
        } else g.text(F_LIGHT, 19.5f * s, x, capMid(F_LIGHT, 19.5f * s, mid), g.ellipsize(F_LIGHT, 19.5f * s, Ws(label), lw), P.ink);
        const uint64_t gkey = settingsGlassKey(a.settingsTab, "tog", label);
        drawSwitch(x + w, mid, v, gkey, hv);
        bool* vp = &v; App* ap = &a;
        act(x - 10 * s, y, w + 20 * s, h, [vp, ap, after] { *vp = !*vp; if (after) after(); ap->cmd(CMD_SAVE); }, gkey);
        return h;
    }

    // like toggle(), for a state that is not one plain bool: flip() makes the change
    float toggleFn(float x, float y, float w, const char* label, const char* hint, bool on, std::function<void()> flip) {
        const float h = hint ? 62.f * s : 46.f * s;
        const bool hv = over(x - 10 * s, y, w + 20 * s, h);
        if (hv) g.fillRoundRect(x - 10 * s, y + 2 * s, w + 20 * s, h - 4 * s, 14 * s, mulA(P.ink, 0.05f));
        const float mid = y + h * 0.5f;
        const float lw = w - 66 * s;
        if (hint) {
            g.text(F_LIGHT, 19.5f * s, x, mid - 3 * s, g.ellipsize(F_LIGHT, 19.5f * s, Ws(label), lw), P.ink);
            g.text(F_LIGHT, 14.f * s, x, mid + 17 * s, g.ellipsize(F_LIGHT, 14.f * s, Ws(hint), lw), P.ink3);
        } else g.text(F_LIGHT, 19.5f * s, x, capMid(F_LIGHT, 19.5f * s, mid), g.ellipsize(F_LIGHT, 19.5f * s, Ws(label), lw), P.ink);
        const uint64_t gkey = settingsGlassKey(a.settingsTab, "togf", label);
        drawSwitch(x + w, mid, on, gkey, hv);
        App* ap = &a;
        act(x - 10 * s, y, w + 20 * s, h, [ap, flip] { flip(); ap->dayIndex = -1; ap->minuteCacheAt = -1e9; ap->cmd(CMD_SAVE); }, gkey);
        return h;
    }

    float segmented(float x, float y, const std::vector<std::wstring>& o, int sel, std::function<void(int)> on) {
        const float h = 38 * s, pad = 12 * s, fs = 12.5f * s;
        std::vector<float> ws; float tot = 0;
        for (auto& t : o) { float w = g.textWidth(F_MONO_M, fs, t, 0.1f) + 2 * pad; ws.push_back(w); tot += w; }
        g.fillRoundRect(x, y, tot, h, h * 0.5f, mulA(P.ink, 0.07f));
        float xx = x;
        for (size_t i = 0; i < o.size(); ++i) {
            const bool cur = (int)i == sel;
            const bool hv = over(xx, y, ws[i], h);
            const uint64_t gkey = settingsGlassKeyW(a.settingsTab, "seg", o[i]);
            const glassfx::Pose gp = a.glass.pose(gkey, xx + 3 * s, y + 3 * s, std::max(8.f, ws[i] - 6 * s), h - 6 * s, (h - 6 * s) * 0.5f, s, hv, false);
            if (cur) g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, withA(acc(), 0.24f));
            else if (gp.hoverT > 0.01f) g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, mulA(P.ink, 0.07f * gp.hoverT));
            drawGlassEffects(c, gkey, gp, false, false);
            g.text(F_MONO_M, fs, gp.x + gp.w * 0.5f, capMid(F_MONO_M, fs, gp.y + gp.h * 0.5f), o[i], cur ? P.ink : lerp(P.ink3, P.ink, gp.hoverT), Align::Center, 0.1f);
            int idx = (int)i;
            act(xx, y, ws[i], h, [on, idx] { on(idx); }, gkey);
            xx += ws[i];
        }
        return tot;
    }

    // label at the left, [-] value [+] at the right (tactile circular Liquid Glass buttons)
    float stepper(float x, float y, float w, const char* label, const std::string& val, std::function<void()> minus, std::function<void()> plus) {
        const float h = 46 * s, r = 16 * s;
        const float mid = y + h * 0.5f;
        g.text(F_LIGHT, 19.5f * s, x, capMid(F_LIGHT, 19.5f * s, mid), Ws(label), P.ink);
        const float pcx = x + w - r, vcx = pcx - r - 40 * s, mcx = vcx - 40 * s - r;
        for (int k = 0; k < 2; ++k) {
            const float cx = k ? pcx : mcx;
            const bool hv = over(cx - r - 3 * s, mid - r - 3 * s, 2 * r + 6 * s, 2 * r + 6 * s);
            const uint64_t gkey = settingsGlassKey(a.settingsTab, k ? "step+" : "step-", label);
            const glassfx::Pose gp = a.glass.pose(gkey, cx - r, mid - r, 2 * r, 2 * r, r, s, hv, false);
            const float gcx = gp.x + gp.w * 0.5f, gcy = gp.y + gp.h * 0.5f;
            g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, mulA(P.ink, 0.08f + 0.06f * gp.hoverT));
            if (gp.hoverT > 0.01f) g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, withA(acc(), (P.dark ? 0.24f : 0.16f) * gp.hoverT));
            g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, std::max(1.f, gp.w - 1.f), std::max(1.f, gp.h - 1.f), std::max(0.5f, gp.r - 0.5f),
                              lerp(P.line, withA(acc(), 0.78f), gp.hoverT), std::max(1.f, s));
            drawGlassEffects(c, gkey, gp, false, false);
            const Color ic = lerp(P.ink2, P.ink, gp.hoverT);
            const float lw = std::max(1.5f, (1.75f + 0.25f * gp.hoverT) * s);
            g.line(gcx - 5.5f * s, gcy, gcx + 5.5f * s, gcy, ic, lw, true);
            if (k) g.line(gcx, gcy - 5.5f * s, gcx, gcy + 5.5f * s, ic, lw, true);
            act(cx - r - 3 * s, mid - r - 3 * s, 2 * r + 6 * s, 2 * r + 6 * s, k ? plus : minus, gkey);
        }
        g.text(F_MEDIUM, 19.f * s, vcx, capMid(F_MEDIUM, 19.f * s, mid), Ws(val), P.ink, Align::Center);
        return h;
    }

    float button(float x, float y, float w, float h, const wchar_t* label, std::function<void()> fn, bool primary = false, uint64_t customKey = 0) {
        const bool hv = over(x, y, w, h);
        const uint64_t gkey = customKey ? customKey : settingsGlassKeyW(a.settingsTab, "btn", label ? std::wstring(label) : std::wstring());
        const glassfx::Pose gp = a.glass.pose(gkey, x, y, w, h, h * 0.5f, s, hv, false);
        if (primary) g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, withA(acc(), 0.82f + 0.14f * gp.hoverT));
        else {
            g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, mulA(P.ink, 0.06f + 0.07f * gp.hoverT));
            g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, std::max(1.f, gp.w - 1), std::max(1.f, gp.h - 1), std::max(0.5f, gp.r - 0.5f), P.line, std::max(1.f, s));
        }
        drawGlassEffects(c, gkey, gp, primary, false);
        g.text(F_MONO_M, 12.5f * s, gp.x + gp.w * 0.5f, capMid(F_MONO_M, 12.5f * s, gp.y + gp.h * 0.5f), label, primary ? P.plate : lerp(P.ink2, P.ink, gp.hoverT), Align::Center, 0.12f);
        act(x, y, w, h, std::move(fn), gkey);
        return h;
    }
    float buttonAuto(float x, float y, const wchar_t* label, std::function<void()> fn, bool primary = false, uint64_t customKey = 0) {
        float w = g.textWidth(F_MONO_M, 12.5f * s, label, 0.12f) + 36 * s;
        button(x, y, w, 36 * s, label, std::move(fn), primary, customKey);
        return w;
    }

    // Custom vector "<-- BACK" button (no font arrow glyph so it never shows "?" in any font or theme)
    float backButton(float x, float y, std::function<void()> fn) {
        const float h = 36 * s, fs = 12.5f * s;
        const float tw = g.textWidth(F_MONO_M, fs, L"BACK", 0.12f);
        const float padL = 16 * s, arrowW = 18 * s, gap = 9 * s, padR = 18 * s;
        const float w = padL + arrowW + gap + tw + padR;
        const bool hv = over(x, y, w, h);
        const uint64_t gkey = settingsGlassKey(a.settingsTab, "back", "BACK");
        const glassfx::Pose gp = a.glass.pose(gkey, x, y, w, h, h * 0.5f, s, hv, false);
        g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, mulA(P.ink, 0.06f + 0.08f * gp.hoverT));
        g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, std::max(1.f, gp.w - 1), std::max(1.f, gp.h - 1), std::max(0.5f, gp.r - 0.5f), lerp(P.line, withA(acc(), 0.55f), gp.hoverT), std::max(1.f, s));
        drawGlassEffects(c, gkey, gp, false, false);
        const float mid = gp.y + gp.h * 0.5f;
        const float bx0 = gp.x + (gp.w - w) * 0.5f;
        const float ax0 = bx0 + padL + 1.5f * s, ax1 = bx0 + padL + arrowW - 0.5f * s;
        const float barbX = ax0 + 5.2f * s, barbY = 4.6f * s;
        const Color col = lerp(P.ink2, P.ink, gp.hoverT);
        const float sw = std::max(1.4f, 1.75f * s);
        g.line(ax0 + 0.6f * s, mid, ax1, mid, col, sw, true);
        g.polyline({{barbX, mid - barbY}, {ax0, mid}, {barbX, mid + barbY}}, false, col, sw, true);
        g.text(F_MONO_M, fs, bx0 + padL + arrowW + gap, capMid(F_MONO_M, fs, mid), L"BACK", col, Align::Left, 0.12f);
        act(x, y, w, h, std::move(fn), gkey);
        return w;
    }

    // a pill that flows: advances x, wraps at right
    void chip(float& x, float& y, float x0, float right, const std::string& label, bool on, std::function<void()> fn, float pad = 14.f) {
        const float fs = 15.f * s, h = 34 * s, gap = (pad < 12.f ? 6.f : 8.f) * s;
        const std::wstring t = Ws(label);
        const float w = g.textWidth(F_LIGHT, fs, t) + 2.f * pad * s;
        if (x + w > right && x > x0) { x = x0; y += h + gap; }
        const bool hv = over(x, y, w, h);
        const uint64_t gkey = settingsGlassKey(a.settingsTab, "chip", label.c_str());
        const glassfx::Pose gp = a.glass.pose(gkey, x, y, w, h, h * 0.5f, s, hv, false);
        if (on) { g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, withA(acc(), 0.20f + 0.06f * gp.hoverT)); g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, std::max(1.f, gp.w - 1), std::max(1.f, gp.h - 1), std::max(0.5f, gp.r - 0.5f), withA(acc(), 0.8f), std::max(1.f, s)); }
        else { g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, mulA(P.ink, 0.05f + 0.06f * gp.hoverT)); }
        drawGlassEffects(c, gkey, gp, false, false);
        g.text(F_LIGHT, fs, gp.x + gp.w * 0.5f, capMid(F_LIGHT, fs, gp.y + gp.h * 0.5f), t, on ? P.ink : lerp(P.ink2, P.ink, gp.hoverT), Align::Center);
        act(x, y, w, h, std::move(fn), gkey);
        x += w + gap;
    }

    void sectionLabel(float x, float y, const char* t) { g.text(F_MONO, 12.f * s, x, y + 10 * s, Ws(util::upper(t)), P.ink3, Align::Left, 0.18f); }

    // text input. Returns the height used (label + box).
    // The box shows the caret and the selection of a.ted (see textedit.h). A click puts the caret where you clicked, a double click selects all.
    // Not focused, it shows the start of the text; focused, it scrolls to keep the caret in view.
    float field(float x, float y, float w, float boxH, const char* label, std::string& t, size_t maxLen, bool numeric, bool multi,
                std::function<void()> onChange = {}, const char* placeholder = "") {
        const float lh = label && *label ? 22 * s : 0.f;
        if (lh > 0) g.text(F_MONO, 11.5f * s, x, y + 11 * s, Ws(util::upper(label)), P.ink3, Align::Left, 0.14f);
        const float by = y + lh;
        const bool foc = a.textTarget == &t;
        g.fillRoundRect(x, by, w, boxH, 12 * s, mulA(P.ink, foc ? 0.10f : 0.06f));
        g.strokeRoundRect(x + 0.5f, by + 0.5f, w - 1, boxH - 1, 12 * s, foc ? withA(acc(), 0.9f) : P.line, std::max(1.f, s));
        const float fs = 18.f * s, padX = 14 * s, avail = w - 2 * padX;
        const std::wstring full = Ws(t);
        auto map = std::make_shared<ClickMap>();
        map->byteAt = textedit::wideToByte(t); map->x0 = x + padX; map->fs = fs; map->g = &g;
        if (map->byteAt.size() != full.size() + 1) { map->byteAt.assign(full.size() + 1, t.size()); for (size_t i = 0; i < full.size(); ++i) map->byteAt[i] = std::min(i, t.size()); }   // (cannot happen: both read the text the same way)
        if (foc) textedit::clamp(t, a.ted);
        const size_t cW = foc ? textedit::byteToWide(map->byteAt, a.ted.caret) : 0, aW = foc ? textedit::byteToWide(map->byteAt, a.ted.anchor) : 0;
        const size_t selLo = std::min(cW, aW), selHi = std::max(cW, aW);
        const Color selCol = withA(acc(), 0.34f);
        const auto isLow = [&](size_t i) { return i < full.size() && full[i] >= 0xDC00 && full[i] < 0xE000; };      // second half of a surrogate pair
        float caretX = x + padX, caretTop = by + boxH * 0.5f - 11 * s, caretBot = by + boxH * 0.5f + 11 * s;
        if (!multi) {
            const float base = capMid(F_LIGHT, fs, by + boxH * 0.5f);
            auto W = [&](size_t from, size_t len) { return g.textWidth(F_LIGHT, fs, full.substr(from, len)); };
            size_t sc = 0;
            if (foc) {
                sc = std::min(a.textScroll, full.size());
                if (cW < sc) sc = cW;
                while (sc < cW && W(sc, cW - sc) > avail - 2 * s) ++sc;                                           // scroll right until the caret is in view
                if (sc > 0 && W(sc, std::wstring::npos) < avail) while (sc > 0 && W(sc - 1, std::wstring::npos) <= avail) --sc;   // text got shorter: no gap on the right
                if (isLow(sc)) ++sc;
                a.textScroll = sc;
            }
            size_t lo = sc, hi = full.size();                                                                    // how much of it fits
            while (lo < hi) { const size_t mid = (lo + hi + 1) / 2; if (W(sc, mid - sc) <= avail) lo = mid; else hi = mid - 1; }
            size_t eW = lo; if (eW > sc && eW < full.size() && isLow(eW)) --eW;
            if (full.empty()) g.text(F_LIGHT, fs, x + padX, base, g.ellipsize(F_LIGHT, fs, Ws(placeholder), std::max(20.f, avail)), mulA(P.ink3, 0.8f));
            if (foc && selHi > selLo) {
                const size_t s0 = std::max(selLo, sc), s1 = std::min(selHi, eW);
                if (s1 > s0) { const float xa = W(sc, s0 - sc), xb = W(sc, s1 - sc); g.fillRect(x + padX + xa, by + boxH * 0.5f - 12 * s, xb - xa, 24 * s, selCol); }
            }
            g.text(F_LIGHT, fs, x + padX, base, full.substr(sc, eW - sc), P.ink);
            if (foc) caretX = x + padX + W(sc, std::min(cW, eW) - sc);
            map->lines = {full.substr(sc, eW - sc)}; map->startW = {sc}; map->top = by; map->lh = boxH;
        } else {
            std::vector<std::wstring> lines; std::vector<size_t> startW;                                         // exact source-preserving wrap so caret/selection stay aligned
            auto wrapExact = [&](const std::wstring& part, size_t baseOff) {
                if (part.empty()) { lines.push_back(L""); startW.push_back(baseOff); return; }
                size_t pos = 0; const size_t n = part.size();
                while (pos < n) {
                    size_t lo = pos, hi = n;
                    while (lo < hi) {
                        const size_t mid = (lo + hi + 1) / 2;
                        if (g.textWidth(F_LIGHT, fs, part.substr(pos, mid - pos)) <= avail) lo = mid; else hi = mid - 1;
                    }
                    if (lo == pos) { lo = pos + 1; if (lo < n && isLow(baseOff + lo)) ++lo; }
                    else if (lo < n && isLow(baseOff + lo)) { --lo; if (lo == pos) lo = std::min(n, pos + 2); }
                    size_t end = lo;
                    if (end < n) {
                        size_t sp = end;
                        while (sp > pos && part[sp - 1] != L' ') --sp;
                        if (sp > pos) end = sp;
                    }
                    lines.push_back(part.substr(pos, end - pos));
                    startW.push_back(baseOff + pos);
                    pos = end;
                }
            };
            size_t i0 = 0;
            for (;;) {
                const size_t nl = full.find(L'\n', i0);
                const std::wstring part = full.substr(i0, nl == std::wstring::npos ? std::wstring::npos : nl - i0);
                wrapExact(part, i0);
                if (nl == std::wstring::npos) break;
                i0 = nl + 1;
            }
            const float lhgt = fs * 1.4f;
            const int fit = std::max(1, (int)((boxH - 22 * s) / lhgt)), nLines = (int)lines.size();
            int ci = 0; while (ci + 1 < nLines && startW[(size_t)ci + 1] <= cW) ++ci;                            // the line the caret is on
            int first = 0;
            if (foc) {
                first = (int)std::min<size_t>(a.textScroll, (size_t)std::max(0, nLines - 1));
                if (ci < first) first = ci;
                if (ci >= first + fit) first = ci - fit + 1;
                first = std::max(0, std::min(first, std::max(0, nLines - fit)));
                a.textScroll = (size_t)first;
                a.textLines.resize(startW.size()); for (size_t i = 0; i < startW.size(); ++i) a.textLines[i] = map->byteAt[std::min(startW[i], map->byteAt.size() - 1)];   // for Up / Down / Home / End
            }
            if (full.empty()) g.text(F_LIGHT, fs, x + padX, by + 14 * s + fs, g.ellipsize(F_LIGHT, fs, Ws(placeholder), std::max(20.f, avail)), mulA(P.ink3, 0.8f));
            const float y0 = by + 12 * s + fs;
            const int last = std::min(nLines, first + fit);
            for (int i = first; i < last; ++i) {
                const float yy = y0 + (float)(i - first) * lhgt;
                const std::wstring& ln = lines[(size_t)i]; const size_t st = startW[(size_t)i];
                if (foc && selHi > selLo) {                                                                      // the part of the selection on this line
                    const size_t s0 = std::max(selLo, st), s1 = std::min(selHi, st + ln.size());
                    if (s1 > s0) { const float xa = g.textWidth(F_LIGHT, fs, ln.substr(0, s0 - st)), xb = g.textWidth(F_LIGHT, fs, ln.substr(0, s1 - st)); g.fillRect(x + padX + xa, yy - fs * 0.85f, xb - xa, lhgt * 0.95f, selCol); }
                    else if (ln.empty() && selLo <= st && st < selHi) g.fillRect(x + padX, yy - fs * 0.85f, 5 * s, lhgt * 0.95f, selCol);          // an empty line inside the selection
                }
                g.text(F_LIGHT, fs, x + padX, yy, ln, P.ink);
            }
            if (foc) {
                const std::wstring& cl = lines[(size_t)ci];
                caretX = x + padX + g.textWidth(F_LIGHT, fs, cl.substr(0, std::min(cl.size(), cW - std::min(cW, startW[(size_t)ci]))));
                caretBot = y0 + (float)(ci - first) * lhgt + fs * 0.35f; caretTop = caretBot - fs * 1.05f;
            }
            for (int i = first; i < last; ++i) { map->lines.push_back(lines[(size_t)i]); map->startW.push_back(startW[(size_t)i]); }
            map->top = by + 12 * s; map->lh = lhgt;
        }
        if (foc && std::fmod(a.now - a.textFocusAt, 1.0) < 0.62) g.line(caretX + 2 * s, caretTop, caretX + 2 * s, caretBot, acc(), std::max(1.5f, 1.6f * s), false);
        std::string* tp = &t; App* ap = &a;
        act(x, by, w, boxH, [ap, tp, maxLen, numeric, multi, onChange, map] {
            const bool same = ap->textTarget == tp;
            ap->textTarget = tp; ap->textMulti = multi; ap->textMax = maxLen; ap->textNumeric = numeric; ap->textChanged = onChange; ap->textClicked = true;
            if (!same) { ap->ted.reset(0); ap->textScroll = 0; ap->textLines.clear(); }
            ap->textFocusAt = ap->now;
            if (ap->settingsActFromKey) textedit::moveTo(*tp, ap->ted, tp->size(), false);
            else if (ap->dblClick) textedit::selectAll(*tp, ap->ted);
            else textedit::moveTo(*tp, ap->ted, map->pick(ap->mouseX, ap->mouseY), false);
        });
        return lh + boxH + 12 * s;
    }

    void divider(float x, float y, float w) { g.line(x, y, x + w, y, P.line, std::max(1.f, s), false); }
};

// ---------------------------------------------------------------- widgets
void toggleWidget(App* a, int id) {
    auto& v = a->st.widgets;
    auto it = std::find(v.begin(), v.end(), id);
    if (it != v.end()) v.erase(it);
    else v.push_back(id);
    a->cmd(CMD_SAVE);
}
void moveWidget(App* a, int id, int dir) {
    auto& v = a->st.widgets;
    auto it = std::find(v.begin(), v.end(), id);
    if (it == v.end()) return;
    int i = (int)(it - v.begin()), j = i + dir;
    if (j < 0 || j >= (int)v.size()) return;
    std::swap(v[i], v[j]);
    a->cmd(CMD_SAVE);
}

void tabWidgets(UI& u, float x, float y, float w, float h) {
    App& a = u.a; Gfx& g = u.g; const Palette& P = u.P; const float s = u.s; App* ap = &a;
    int sel = a.widgetSel;
    if (sel < 0 || sel >= WG_COUNT) sel = a.st.widgets.empty() ? 0 : a.st.widgets[0];
    a.widgetSel = sel;
    const float lw = w * 0.47f, gap = 40 * s, rx = x + lw + gap, rw = w - lw - gap;

    // left: the catalogue
    u.sectionLabel(x, y, "All widgets");
    float yy = y + 24 * s;
    const float rowH = std::min(41.f * s, std::max(33.f * s, (h - 50.f * s) / (float)WG_COUNT));
    const float rowFs = rowH < 39.f * s ? 18.5f * s : 20.f * s;
    for (int id = 0; id < WG_COUNT; ++id) {
        const auto& v = a.st.widgets;
        auto it = std::find(v.begin(), v.end(), id);
        const bool on = it != v.end();
        const int order = on ? (int)(it - v.begin()) + 1 : 0;
        const bool cur = id == sel;
        if (cur) { g.fillRoundRect(x, yy, lw, rowH - 6 * s, 16 * s, mulA(P.ink, 0.06f)); g.strokeRoundRect(x + 0.5f, yy + 0.5f, lw - 1, rowH - 6 * s - 1, 16 * s, withA(u.acc(), 0.55f), std::max(1.f, s)); }
        else if (u.over(x, yy, lw, rowH - 6 * s)) g.fillRoundRect(x, yy, lw, rowH - 6 * s, 16 * s, mulA(P.ink, 0.04f));
        const float mid = yy + (rowH - 6 * s) * 0.5f;
        u.act(x, yy, lw, rowH - 6 * s, [ap, id] { ap->widgetSel = id; });
        // order badge
        if (on) {
            g.fillCircle(x + 26 * s, mid, 12 * s, withA(u.acc(), 0.22f));
            g.text(F_MONO_M, 12.5f * s, x + 26 * s, u.capMid(F_MONO_M, 12.5f * s, mid), Ws(fmt("%d", order)), P.ink, Align::Center);
        } else g.strokeCircle(x + 26 * s, mid, 11.5f * s, mulA(P.ink, 0.2f), std::max(1.f, s));
        g.text(F_LIGHT, rowFs, x + 52 * s, u.capMid(F_LIGHT, rowFs, mid), Ws(widgetName(id)), on ? P.ink : P.ink2);
        if (a.st.pinned == id) g.text(F_MONO, 10.5f * s, x + 52 * s + g.textWidth(F_LIGHT, rowFs, Ws(widgetName(id))) + 12 * s, u.capMid(F_MONO, 10.5f * s, mid), L"ON SKY", withA(P.accent2, 0.95f), Align::Left, 0.14f);
        // arrows and switch
        const float swR = x + lw - 14 * s;
        const uint64_t swKey = settingsGlassKey(a.settingsTab, "wg_sw", widgetName(id), (uint64_t)id + 1);
        u.drawSwitch(swR, mid, on, swKey, u.over(swR - 52 * s, mid - 20 * s, 56 * s, 40 * s));
        u.act(swR - 52 * s, mid - 20 * s, 56 * s, 40 * s, [ap, id] { toggleWidget(ap, id); }, swKey);
        if (on) {
            for (int k = 0; k < 2; ++k) {
                const float ax = swR - 52 * s - 44 * s * (2 - k) + 10 * s;     // up, down
                const bool can = k == 0 ? order > 1 : order < (int)v.size();
                const bool hv = u.over(ax - 14 * s, mid - 16 * s, 28 * s, 32 * s) && can;
                const float rBtn = 13.f * s;
                const uint64_t aKey = can ? settingsGlassKey(a.settingsTab, k == 0 ? "wg_up" : "wg_dn", widgetName(id), (uint64_t)id + 1) : 0;
                const glassfx::Pose gpA = a.glass.pose(aKey, ax - rBtn, mid - rBtn, 2.f * rBtn, 2.f * rBtn, rBtn, s, hv, false);
                if (can) {
                    g.fillRoundRect(gpA.x, gpA.y, gpA.w, gpA.h, gpA.r, mulA(P.ink, 0.06f + 0.06f * gpA.hoverT));
                    if (gpA.hoverT > 0.01f) g.fillRoundRect(gpA.x, gpA.y, gpA.w, gpA.h, gpA.r, withA(u.acc(), 0.22f * gpA.hoverT));
                    g.strokeRoundRect(gpA.x + 0.5f, gpA.y + 0.5f, std::max(1.f, gpA.w - 1.f), std::max(1.f, gpA.h - 1.f), std::max(0.5f, gpA.r - 0.5f), lerp(P.line, withA(u.acc(), 0.72f), gpA.hoverT), std::max(1.f, s));
                    drawGlassEffects(u.c, aKey, gpA, false, false);
                }
                const float gcx = gpA.x + gpA.w * 0.5f, gcy = gpA.y + gpA.h * 0.5f;
                Color col = can ? lerp(P.ink2, P.ink, gpA.hoverT) : mulA(P.ink3, 0.35f);
                const float d = k == 0 ? 1.f : -1.f;           // up chevron points up, down chevron points down
                g.polyline({{gcx - 5.5f * s, gcy + d * 2.8f * s}, {gcx, gcy - d * 2.8f * s}, {gcx + 5.5f * s, gcy + d * 2.8f * s}}, false, col, std::max(1.4f, 1.7f * s), true);
                if (can) u.act(ax - 14 * s, mid - 16 * s, 28 * s, 32 * s, [ap, id, k] { moveWidget(ap, id, k == 0 ? -1 : 1); }, aKey);
            }
        }
        yy += rowH;
    }
    g.text(F_LIGHT, 14.f * s, x, yy + 18 * s, L"Open them from the dock, or press 5. They take turns, a few at a time (Rotation tab).", P.ink3);

    // right: options of the selected widget
    u.divider(rx - gap * 0.5f, y, 0); g.line(rx - gap * 0.5f, y, rx - gap * 0.5f, y + h - 10 * s, P.line, std::max(1.f, s), false);
    float ry = y;
    g.text(F_SERIF, 32.f * s, rx, ry + 30 * s, Ws(widgetName(sel)), P.ink);
    ry += 46 * s;
    {
        auto lines = g.wrap(F_LIGHT, 16.f * s, Ws(widgetBlurb(sel)), rw, 0, 3);
        for (auto& l : lines) { g.text(F_LIGHT, 16.f * s, rx, ry + 16 * s, l, P.ink2); ry += 22 * s; }
    }
    ry += 14 * s;
    if (sel != WG_ORRERY) {
        bool pin = a.st.pinned == sel;
        const float hh = 62.f * s;
        const float mid = ry + hh * 0.5f;
        const bool hvPin = u.over(rx - 10 * s, ry, rw + 20 * s, hh);
        if (hvPin) g.fillRoundRect(rx - 10 * s, ry + 2 * s, rw + 20 * s, hh - 4 * s, 14 * s, mulA(P.ink, 0.05f));
        g.text(F_LIGHT, 19.5f * s, rx, mid - 3 * s, L"Add to the rotating panel", P.ink);
        g.text(F_LIGHT, 14.f * s, rx, mid + 17 * s, L"Takes the place of the Today list", P.ink3);
        const uint64_t pinKey = settingsGlassKey(a.settingsTab, "wg_pin", widgetName(sel), (uint64_t)sel + 1);
        u.drawSwitch(rx + rw, mid, pin, pinKey, hvPin);
        u.act(rx - 10 * s, ry, rw + 20 * s, hh, [ap, sel] { ap->st.pinned = ap->st.pinned == sel ? -1 : sel; ap->cmd(CMD_SAVE); }, pinKey);
        ry += hh + 10 * s;
    } else {
        auto lines = g.wrap(F_LIGHT, 14.5f * s, L"Shown on the Widgets face and via the SKY | ORRERY switch on Sky (key O).", rw, 0, 2);
        for (auto& l : lines) { g.text(F_LIGHT, 14.5f * s, rx, ry + 14 * s, l, P.ink3); ry += 20 * s; }
        ry += 8 * s;
    }
    u.divider(rx, ry, rw); ry += 18 * s;

    switch (sel) {
        case WG_WORLD: {
            u.sectionLabel(rx, ry, "Cities (up to four)");
            float cx = rx, cy = ry + 28 * s;
            for (int i = 0; i < cityCount(); ++i) {
                const bool on = std::find(a.st.clocks.begin(), a.st.clocks.end(), i) != a.st.clocks.end();
                u.chip(cx, cy, rx, rx + rw, cityName(i), on, [ap, i] {
                    auto& v = ap->st.clocks; auto it = std::find(v.begin(), v.end(), i);
                    if (it != v.end()) v.erase(it);
                    else if (v.size() < 4) v.push_back(i);
                    else ap->setToast(L"Up to four cities");
                    ap->cmd(CMD_SAVE);
                });
            }
            break;
        }
        case WG_MONTH: {
            ry += u.toggle(rx, ry, rw, "Week starts on Monday", nullptr, a.st.weekMon);
            u.sectionLabel(rx, ry + 6 * s, "Your dates");
            ry += 32 * s;
            // add: "12-25 Christmas" repeats every year, "2027-03-14 Exam" happens once
            const float bw = 84 * s;
            u.field(rx, ry, rw - bw - 12 * s, 46 * s, "", a.evField, 60, false, false, {}, "12-25 Christmas   or   2027-03-14 Exam");
            u.button(rx + rw - bw, ry + 5 * s, bw, 36 * s, L"ADD", [ap] {
                int y = 0, m = 0, d = 0; const char* p = ap->evField.c_str();
                const int n = util::parseEventDatePrefix(p, y, m, d);
                if (!n) { ap->setToast(L"Not a real date. Try 12-25 Christmas or 2027-03-14 Exam"); return; }
                const std::string title = cleanName(std::string(p + n));
                if (title.empty()) { ap->setToast(L"Add a name after the date, like 12-25 Christmas"); return; }
                if (ap->st.events.size() >= 200) { ap->setToast(L"That is plenty of dates (200). Remove one first"); return; }
                today::CustomEvent e; e.y = y; e.m = m; e.d = d; e.title = title;
                ap->st.events.push_back(e); ap->evField.clear(); ap->dayIndex = -1; ap->textTarget = nullptr; ap->cmd(CMD_SAVE); ap->setToast(L"Date added");
            }, true);
            ry += 58 * s;
            // four dates to a page, with Back / Next when there are more (every date can be reached and removed here)
            const int per = 4, total = (int)a.st.events.size(), pages = std::max(1, (total + per - 1) / per);
            ap->evPage = std::max(0, std::min(ap->evPage, pages - 1));
            const int first = ap->evPage * per;
            for (int i = first; i < total && i < first + per; ++i) {
                const auto& e = a.st.events[i];
                std::string when = e.y ? fmt("%d %s %d", e.d, util::MONTHS3[e.m - 1], e.y) : fmt("%d %s", e.d, util::MONTHS3[e.m - 1]);
                g.text(F_MONO, 12.f * s, rx, u.capMid(F_MONO, 12.f * s, ry + 17 * s), Ws(util::upper(when)), P.accent2, Align::Left, 0.1f);
                g.text(F_LIGHT, 17.f * s, rx + 112 * s, u.capMid(F_LIGHT, 17.f * s, ry + 17 * s), g.ellipsize(F_LIGHT, 17.f * s, Ws(e.title), rw - 112 * s - 40 * s), P.ink);
                const float xx = rx + rw - 14 * s, mid = ry + 17 * s;
                const bool hv = u.over(xx - 16 * s, mid - 16 * s, 32 * s, 32 * s);
                g.line(xx - 5 * s, mid - 5 * s, xx + 5 * s, mid + 5 * s, hv ? P.ink : P.ink3, std::max(1.5f, 1.7f * s), true);
                g.line(xx - 5 * s, mid + 5 * s, xx + 5 * s, mid - 5 * s, hv ? P.ink : P.ink3, std::max(1.5f, 1.7f * s), true);
                u.act(xx - 16 * s, mid - 16 * s, 32 * s, 32 * s, [ap, i] { if (i < (int)ap->st.events.size()) { ap->st.events.erase(ap->st.events.begin() + i); ap->dayIndex = -1; ap->cmd(CMD_SAVE); } });
                ry += 36 * s;
            }
            if (pages > 1) {
                const float bw = 64 * s, bh = 32 * s;
                if (ap->evPage > 0) u.button(rx, ry + 2 * s, bw, bh, L"BACK", [ap] { --ap->evPage; });
                if (ap->evPage < pages - 1) u.button(rx + rw - bw, ry + 2 * s, bw, bh, L"NEXT", [ap] { ++ap->evPage; });
                g.text(F_MONO, 11.f * s, rx + rw * 0.5f, u.capMid(F_MONO, 11.f * s, ry + 2 * s + bh * 0.5f), Ws(fmt("PAGE %d OF %d \xC2\xB7 %d DATES", ap->evPage + 1, pages, total)), P.ink3, Align::Center, 0.1f);
            }
            break;
        }
        case WG_NOTE:
            u.field(rx, ry, rw, std::min(190.f * s, h - (ry - y) - 40 * s), "Your note", a.st.note, 400, false, true, [ap] { ap->cmd(CMD_SAVE); }, "Type here. Enter starts a new line.");
            break;
        case WG_COUNTDOWN: {
            ry += u.field(rx, ry, rw, 46 * s, "What are you counting down to", a.st.cdLabel, 40, false, false, [ap] { ap->cmd(CMD_SAVE); }, "Exams, Trip, Birthday");
            ry += u.field(rx, ry, rw, 46 * s, "Date  (YYYY-MM-DD)", a.st.cdDate, 10, true, false, [ap] { ap->cmd(CMD_SAVE); }, "2027-01-15");
            int yy_ = 0, mm_ = 0, dd_ = 0;
            bool okd = util::parseDateStrict(a.st.cdDate, yy_, mm_, dd_);                   // 2027-02-31 is not a date
            if (okd) {
                util::LocalTime N = util::toLocal(a.now, a.tzOff);
                long long days = (long long)std::llround(astro::daysFromCivil(yy_, mm_, dd_) - astro::daysFromCivil(N.y, N.m, N.d));
                g.text(F_LIGHT, 16.f * s, rx, ry + 14 * s, Ws(days == 0 ? std::string("That is today") : days > 0 ? fmt("%lld day%s from today", days, days == 1 ? "" : "s") : fmt("%lld day%s ago", -days, days == -1 ? "" : "s")), P.accent2);
            } else if (!a.st.cdDate.empty()) g.text(F_LIGHT, 16.f * s, rx, ry + 14 * s, L"Not a real date yet", rgb(0xFF9F7A));
            break;
        }
        default:
            g.text(F_LIGHT, 16.f * s, rx, ry + 16 * s, L"Nothing to set for this one.", P.ink3);
            break;
    }
}

// ---------------------------------------------------------------- elements
void tabElements(UI& u, float x, float y, float w, float h) {
    App& a = u.a; Settings& st = a.st; Gfx& g = u.g; const float s = u.s; App* ap = &a;
    const float colW = (w - 56 * s) * 0.5f, x2 = x + colW + 56 * s;
    float yy = y;
    u.sectionLabel(x, yy, "Sky face"); yy += 28 * s;
    yy += u.toggle(x, yy, colW, "Weather block", "Current weather and the hours ahead", st.elWeather);
    yy += u.toggle(x, yy, colW, "Sun and Moon lines", "Rise, set, phase and distance", st.elSunMoon);
    yy += u.toggle(x, yy, colW, "Day band", "Sun and Moon up across the day", st.elBand);
    yy += u.toggle(x, yy, colW, "Planet and star names", nullptr, st.elLabels);
    yy += u.toggle(x, yy, colW, "Constellation lines", nullptr, st.elConst);
    yy += u.toggle(x, yy, colW, "Milky Way", nullptr, st.elMilky);
    yy += u.toggle(x, yy, colW, "Ecliptic line", nullptr, st.elEcliptic);
    yy += u.toggle(x, yy, colW, "Clouds on the sky map", "From the weather", st.elClouds);
    yy += u.toggle(x, yy, colW, "Sun and Moon tracks", "Today's path across the sky", st.elTracks);
    yy += 10 * s;
    u.divider(x, yy, colW); yy += 16 * s;
    u.sectionLabel(x, yy, "Sound"); yy += 26 * s;
    u.toggle(x, yy, colW, "Soft hourly chime", "Gentle bell on the hour (silent during bedtime)", st.hourlyChime);

    yy = y;
    u.sectionLabel(x2, yy, "Clock and window"); yy += 28 * s;
    yy += u.toggle(x2, yy, colW, "Seconds", nullptr, st.seconds);
    yy += u.toggle(x2, yy, colW, "24-hour clock", nullptr, st.h24, [ap] { ap->minuteCacheAt = -1e9; ap->dayIndex = -1; });
    yy += u.toggle(x2, yy, colW, "Fahrenheit", nullptr, st.useF);
    yy += u.toggle(x2, yy, colW, "Holidays in Today", "Public holidays of the countries you chose, and Poya days", st.poya, [ap] { ap->dayIndex = -1; });
    yy += u.toggle(x2, yy, colW, "Burn-in shift", "Moves the picture a few pixels now and then", st.pixelShift);
    yy += u.toggle(x2, yy, colW, "Keep the screen awake", nullptr, st.keepAwake, [ap] { ap->cmd(CMD_KEEPAWAKE); });
    yy += u.toggle(x2, yy, colW, "Always on top", nullptr, st.topmost, [ap] { ap->cmd(CMD_TOPMOST); });
    yy += u.toggle(x2, yy, colW, "Red night mode at bedtime", nullptr, st.emberAtNight);
    if (st.emberAtNight) {
        yy += u.stepper(x2, yy, colW, "From", fmt("%02d:00", st.emberFrom), [ap] { ap->st.emberFrom = (ap->st.emberFrom + 23) % 24; ap->cmd(CMD_SAVE); }, [ap] { ap->st.emberFrom = (ap->st.emberFrom + 1) % 24; ap->cmd(CMD_SAVE); });
        yy += u.stepper(x2, yy, colW, "Until", fmt("%02d:00", st.emberTo), [ap] { ap->st.emberTo = (ap->st.emberTo + 23) % 24; ap->cmd(CMD_SAVE); }, [ap] { ap->st.emberTo = (ap->st.emberTo + 1) % 24; ap->cmd(CMD_SAVE); });
    }
    yy += 10 * s;
    g.text(F_LIGHT, 19.5f * s, x2, u.capMid(F_LIGHT, 19.5f * s, yy + 19 * s), L"Theme", u.P.ink);
    {
        const bool isCuratedPal = st.themePack.empty() && themeSlot(st.theme) >= THEME_CLASSIC_COUNT;
        const std::wstring palLbl = isCuratedPal
            ? (Ws(util::upper(a.themeName())) + L"  \u00B7  ALL 27")
            : L"ALL 27 PALETTES & FONTS";
        const float pfs = 11.f * s;
        const float pw = g.textWidth(F_MONO_M, pfs, palLbl, 0.10f) + 20.f * s, ph = 28.f * s;
        const float px = x2 + colW - pw, py = yy + 5.f * s;
        const bool phv = u.over(px, py, pw, ph);
        const uint64_t pgk = settingsGlassKey(a.settingsTab, "allpal", "go");
        const glassfx::Pose pgp = a.glass.pose(pgk, px, py, pw, ph, ph * 0.5f, s, phv, false);
        g.fillRoundRect(pgp.x, pgp.y, pgp.w, pgp.h, pgp.r, isCuratedPal ? withA(u.acc(), 0.22f + 0.08f * pgp.hoverT) : mulA(u.P.ink, 0.07f + 0.06f * pgp.hoverT));
        g.strokeRoundRect(pgp.x + 0.5f, pgp.y + 0.5f, std::max(1.f, pgp.w - 1.f), std::max(1.f, pgp.h - 1.f), std::max(0.5f, pgp.r - 0.5f),
                          isCuratedPal ? withA(u.acc(), 0.65f) : lerp(u.P.line, withA(u.acc(), 0.72f), pgp.hoverT), std::max(1.f, s));
        drawGlassEffects(u.c, pgk, pgp, isCuratedPal, false);
        g.text(F_MONO_M, pfs, pgp.x + pgp.w * 0.5f, u.capMid(F_MONO_M, pfs, pgp.y + pgp.h * 0.5f), palLbl,
               isCuratedPal ? u.P.ink : lerp(u.P.ink2, u.P.ink, pgp.hoverT), Align::Center, 0.10f);
        u.act(px, py, pw, ph, [ap] { ap->settingsTab = 2; ap->themesSub = 0; ap->textTarget = nullptr; ap->edInit = false; }, pgk);
    }
    {
        std::vector<std::wstring> names = {L"AUTO", L"DAY", L"SUNLIT", L"SUNLIT II", L"DAWN", L"SUNSET", L"DUSK", L"NIGHT", L"MIDNIGHT", L"GALAXY", L"EMBER"};
        std::vector<float> cw; float tot = 0;
        for (auto& n : names) { cw.push_back(g.textWidth(F_MONO_M, 12.5f * s, n, 0.1f) + 24 * s); tot += cw.back(); }
        yy += 42 * s;
        const int slot = themeSlot(st.theme);
        const int cur = (st.themePack.empty() && slot < THEME_CLASSIC_COUNT) ? slot : -1;           // -1: a curated palette or theme pack is in use
        if (tot <= colW) {
            u.segmented(x2, yy, names, cur,
                        [ap](int i) { ap->st.themePack.clear(); ap->st.theme = THEME_ORDER[i]; ap->cmd(CMD_SAVE); });
        } else {                                                                                   // too many for one row: even rows that each fit
            const int rows = (int)std::ceil(tot / colW);
            const float target = tot / rows;
            size_t i = 0;
            while (i < names.size()) {
                float rw = 0; size_t j = i;
                while (j < names.size() && (j == i || (rw + cw[j] <= colW && rw + cw[j] * 0.5f <= target))) rw += cw[j++];
                const int off = (int)i, end = (int)j;
                std::vector<std::wstring> row(names.begin() + i, names.begin() + j);
                u.segmented(x2, yy, row, (cur >= off && cur < end) ? cur - off : -1,
                            [ap, off](int k) { ap->st.themePack.clear(); ap->st.theme = THEME_ORDER[off + k]; ap->cmd(CMD_SAVE); });
                if (j < names.size()) yy += 44 * s;
                i = j;
            }
        }
    }
    yy += 52 * s;
    u.stepper(x2, yy, colW, "Brightness", fmt("%.0f%%", st.brightness * 100.f),
              [ap] { ap->st.brightness = std::max(0.15f, ap->st.brightness - 0.05f); ap->cmd(CMD_SAVE); },
              [ap] { ap->st.brightness = std::min(1.0f, ap->st.brightness + 0.05f); ap->cmd(CMD_SAVE); });
    (void)h;
}

// ---------------------------------------------------------------- themes (visual color palette gallery, clock fonts & theme packs)
void tabThemes(UI& u, float x, float y, float w, float h) {
    App& a = u.a; Settings& st = a.st; Gfx& g = u.g; const Palette& P = u.P; const float s = u.s; App* ap = &a;
    if (a.themesSub < 0 || a.themesSub > 1) a.themesSub = 0;

    // Top bar: sub-tab switcher + current active theme badge
    u.segmented(x, y, {L"PALETTES", L"THEME PACKS"}, a.themesSub, [ap](int i) { ap->themesSub = i; });
    {
        const bool isTokyo = st.themePack.empty() && st.theme == THEME_NEON_TOKYO;
        const std::string fontLbl = isTokyo ? "VIAODA LIBRE (TOKYO)" : util::upper(clockFontName(st.clockFont));
        const std::wstring activeLbl = Ws(std::string("ACTIVE  \xC2\xB7  ") + util::upper(a.themeName()) + "  \xC2\xB7  " + fontLbl);
        const float afs = 11.5f * s;
        g.text(F_MONO_M, afs, x + w, u.capMid(F_MONO_M, afs, y + 19.f * s), g.ellipsize(F_MONO_M, afs, activeLbl, w * 0.56f, 0.12f), P.ink2, Align::Right, 0.12f);
    }

    const float bodyY = y + 52.f * s;
    const float bodyH = std::max(120.f * s, h - 52.f * s);

    if (a.themesSub == 0) {
        float yy = bodyY;

        // 1. Minimalist clock typeface selector (instant live preview on the clock behind Settings)
        {
            g.text(F_MONO_M, 12.f * s, x, u.capMid(F_MONO_M, 12.f * s, yy + 19.f * s), L"CLOCK FONT", P.ink3, Align::Left, 0.16f);
            std::vector<std::wstring> fnames;
            fnames.reserve(CF_COUNT);
            float fTot = 0.f;
            for (int i = 0; i < CF_COUNT; ++i) {
                std::wstring fn = Ws(util::upper(clockFontName(i)));
                fTot += g.textWidth(F_MONO_M, 12.5f * s, fn, 0.1f) + 24.f * s;
                fnames.push_back(std::move(fn));
            }
            const float fx = (w - fTot > 130.f * s) ? (x + w - fTot) : (x + 122.f * s);
            u.segmented(fx, yy, fnames, st.clockFont, [ap](int i) { ap->st.clockFont = i; ap->cmd(CMD_SAVE); });
            yy += 52.f * s;
        }

        // Helper to draw a responsive visual gradient swatch grid
        auto drawSwatchGrid = [&](int startSlot, int count, int cols, float cardH, float gapX, float gapY) {
            const float cardW = (w - (float)(cols - 1) * gapX) / (float)cols;
            const float rad = 13.f * s;
            const int rows = (count + cols - 1) / cols;
            for (int i = 0; i < count; ++i) {
                const int tid = THEME_ORDER[startSlot + i];
                const int r = i / cols, col = i % cols;
                const float cx = x + (float)col * (cardW + gapX);
                const float cy = yy + (float)r * (cardH + gapY);
                const bool cur = st.themePack.empty() && st.theme == tid;
                const bool hv = u.over(cx, cy, cardW, cardH);
                const uint64_t gkey = settingsGlassKey(a.settingsTab, "pal", App::builtinThemeName(tid), (uint64_t)(tid + 1));
                const glassfx::Pose gp = a.glass.pose(gkey, cx, cy, cardW, cardH, rad, s, hv, true);
                const Palette tp = App::builtinThemePalette(tid);

                // Soft elevation shadow on hover or active swatch
                if (cur || gp.hoverT > 0.02f) {
                    g.fillRoundRect(gp.x, gp.y + 3.f * s, gp.w, gp.h, gp.r, Color{0, 0, 0, (P.dark ? 0.34f : 0.14f) * (cur ? 0.9f : gp.hoverT)});
                }
                // Paint the theme's true 2-stop or 3-stop gradient inside the rounded swatch card
                g.pushRoundRectClip(gp.x, gp.y, gp.w, gp.h, gp.r);
                if (tp.bgMidMix > 0.01f) {
                    const Color mid = lerp(lerp(tp.bgTop, tp.bgBottom, 0.5f), tp.bgMid, tp.bgMidMix);
                    g.vGradient3Rect(gp.x, gp.y, gp.w, gp.h, tp.bgTop, mid, tp.bgBottom, 0.5f);
                } else {
                    g.vGradientRect(gp.x, gp.y, gp.w, gp.h, tp.bgTop, tp.bgBottom);
                }
                // Subtle glass top sheen inside swatch
                g.glowEllipse(gp.x + gp.w * 0.35f, gp.y - gp.h * 0.15f, gp.w * 0.65f, gp.h * 0.58f, Color{1, 1, 1, 1}, tp.dark ? 0.11f : 0.28f);
                g.popRoundRectClip();

                // Signature color dots (accent + accent2) in top-left, active indicator dot in top-right
                const float dotY = gp.y + 13.5f * s;
                const float dotR = 4.2f * s;
                g.fillCircle(gp.x + 14.f * s, dotY, dotR, tp.accent);
                g.strokeCircle(gp.x + 14.f * s, dotY, dotR, withA(tp.ink, 0.22f), std::max(0.8f, 0.8f * s));
                g.fillCircle(gp.x + 25.5f * s, dotY, dotR, tp.accent2);
                g.strokeCircle(gp.x + 25.5f * s, dotY, dotR, withA(tp.ink, 0.22f), std::max(0.8f, 0.8f * s));
                if (cur) {
                    g.glow(gp.x + gp.w - 14.f * s, dotY, 10.f * s, tp.accent, 0.55f);
                    g.fillCircle(gp.x + gp.w - 14.f * s, dotY, 4.5f * s, tp.ink);
                    g.fillCircle(gp.x + gp.w - 14.f * s, dotY, 2.2f * s, tp.accent);
                }

                // Palette name drawn in that exact palette's tuned ink colour so contrast is previewed live
                const float nfs = (cols >= 6 ? 10.8f : 11.6f) * s;
                const std::wstring lbl = g.ellipsize(F_MONO_M, nfs, Ws(util::upper(App::builtinThemeName(tid))), gp.w - 20.f * s, 0.08f);
                g.text(F_MONO_M, nfs, gp.x + 11.f * s, gp.y + gp.h - 11.f * s, lbl, tp.ink, Align::Left, 0.08f);

                // Crisp rim (glowing active ring when selected) + Liquid Glass hover sheen
                const Color rim = cur ? u.acc() : (tp.dark ? Color{1, 1, 1, 0.22f + 0.20f * gp.hoverT} : Color{0, 0, 0, 0.14f + 0.16f * gp.hoverT});
                g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, std::max(1.f, gp.w - 1.f), std::max(1.f, gp.h - 1.f), std::max(0.5f, gp.r - 0.5f),
                                  rim, std::max(1.f, (cur ? 2.2f : 1.0f) * s));
                drawGlassEffects(u.c, gkey, gp, cur, true);
                u.act(cx, cy, cardW, cardH, [ap, tid] {
                    ap->st.themePack.clear();
                    ap->st.theme = tid;
                    ap->cmd(CMD_SAVE);
                }, gkey);
            }
            yy += (float)rows * cardH + (float)std::max(0, rows - 1) * gapY;
        };

        // 2. Original 11 Sky & Classic themes (6 cols x 2 rows)
        u.sectionLabel(x, yy, "Sky & classics"); yy += 24.f * s;
        drawSwatchGrid(0, THEME_CLASSIC_COUNT, 6, 52.f * s, 8.f * s, 8.f * s);
        yy += 18.f * s;

        // 3. 16 Curated color palettes (7 light & glass + 9 dark & vivid; 4 cols x 4 rows)
        u.sectionLabel(x, yy, "Curated palettes"); yy += 24.f * s;
        drawSwatchGrid(THEME_CLASSIC_COUNT, THEME_COUNT - THEME_CLASSIC_COUNT, 4, 56.f * s, 10.f * s, 9.f * s);
        yy += 18.f * s;

        // 4. Compact 2-column weather lighting & Galaxy sky toggles at the bottom
        u.divider(x, yy, w); yy += 14.f * s;
        const float colGap = 36.f * s, cw2 = (w - colGap) * 0.5f;
        u.toggle(x, yy, cw2, "Light follows the weather", "Cloud & fog enrich sky tones", st.weatherMood);
        u.toggle(x + cw2 + colGap, yy, cw2, "Galaxy sky", "Stars, nebulae, comet & UFO", st.spaceFx);
        return;
    }

    // ---- sub-tab 1: Theme packs manager (existing pack inspector & folder controls)
    const float lw = w * 0.55f, gap = 44 * s, rx = x + lw + gap, rw = w - lw - gap;
    const auto& all = themes::all();
    themes::Pack* sel = nullptr;
    for (const auto& p : all) if (p->id == a.packSel) sel = p.get();
    if (!sel && !all.empty()) { sel = all[0].get(); a.packSel = sel->id; }

    // ---- left: every pack found
    u.sectionLabel(x, bodyY, "Theme packs found");
    float yy = bodyY + 28 * s;
    if (all.empty()) {
        auto lines = g.wrap(F_LIGHT, 16.f * s, L"None yet. Drop a theme folder into the themes folder (button on the right) and it shows up here within a few seconds.", lw, 0, 4);
        for (auto& l : lines) { g.text(F_LIGHT, 16.f * s, x, yy + 16 * s, l, P.ink3); yy += 23 * s; }
        yy += 16 * s;
    }
    int shown = 0;
    for (const auto& up : all) {
        if (shown++ >= 4) break;
        themes::Pack* p = up.get();
        const float rowH = 74 * s, bh = rowH - 6 * s, mid = yy + bh * 0.5f;
        const bool cur = p == sel;
        if (cur) { g.fillRoundRect(x - 8 * s, yy, lw + 16 * s, bh, 16 * s, mulA(P.ink, 0.06f)); g.strokeRoundRect(x - 7.5f * s, yy + 0.5f, lw + 15 * s, bh - 1, 16 * s, withA(u.acc(), 0.5f), std::max(1.f, s)); }
        else if (u.over(x - 8 * s, yy, lw + 16 * s, bh)) g.fillRoundRect(x - 8 * s, yy, lw + 16 * s, bh, 16 * s, mulA(P.ink, 0.04f));
        const std::string id = p->id;
        u.act(x - 8 * s, yy, lw - 60 * s, bh, [ap, id] { ap->packSel = id; });

        // status: ON, OFF, BROKEN, WAITING (before its start date) or EXPIRED
        const themes::Pack::Window win = p->window(a.now, a.tzOff);       // (a yearly pack: the window it is in, or the next one)
        const double tStart = win.start, tEnd = win.end;
        std::string status; Color dot = P.accent2;
        if (!p->ok) { status = "COULD NOT LOAD"; dot = rgb(0xFF9F7A); }
        else if (p->disabled) { status = "SWITCHED OFF"; dot = mulA(P.ink, 0.25f); }
        else if (tEnd > 0 && a.now >= tEnd) { status = "EXPIRED " + util::upper(niceDate(win.endText)); dot = mulA(P.ink, 0.25f); }
        else if (tStart > 0 && a.now < tStart) { status = "STARTS " + util::upper(niceDate(win.startText)); dot = mulA(P.ink, 0.4f); }
        else {
            status = "ON";
            if (tEnd > 0) { const int days = (int)std::ceil((tEnd - a.now) / 86400.0); status += "  \xC2\xB7  HIDES ITSELF " + util::upper(niceDate(win.endText)) + fmt(" (%d DAY%s)", days, days == 1 ? "" : "S"); }
        }
        g.fillCircle(x + 8 * s, mid - 10 * s, 5 * s, dot);
        const float tw = lw - 30 * s - (p->ok ? 66 * s : 0);
        g.text(F_LIGHT, 20.5f * s, x + 28 * s, mid - 12 * s, g.ellipsize(F_LIGHT, 20.5f * s, Ws(p->name.empty() ? p->id : p->name), tw), p->ok && !p->disabled ? P.ink : P.ink3);
        std::string sub;
        if (!p->ok) sub = p->error;
        else {
            if (!p->faces.empty()) { sub = std::string("adds the tab ") + p->faces[0].name; for (size_t i = 1; i < p->faces.size(); ++i) sub += ", " + p->faces[i].name; }
            else sub = "a theme";
            if (!p->author.empty()) sub += "  \xC2\xB7  by " + p->author;
        }
        g.text(F_LIGHT, 14.f * s, x + 28 * s, mid + 8 * s, g.ellipsize(F_LIGHT, 14.f * s, Ws(sub), tw), p->ok ? P.ink3 : rgb(0xFF9F7A));
        g.text(F_MONO, 11.f * s, x + 28 * s, mid + 26 * s, g.ellipsize(F_MONO, 11.f * s, Ws(status), tw), P.ink3, Align::Left, 0.1f);
        if (p->ok) {                                                  // switch it off without deleting it
            const float swR = x + lw - 6 * s;
            const uint64_t pkKey = settingsGlassKey(a.settingsTab, "pack_sw", p->id.c_str());
            u.drawSwitch(swR, mid, !p->disabled, pkKey, u.over(swR - 56 * s, mid - 20 * s, 60 * s, 40 * s));
            u.act(swR - 56 * s, mid - 20 * s, 60 * s, 40 * s, [ap, id] {
                auto& v = ap->st.packsOff; auto it = std::find(v.begin(), v.end(), id);
                if (it != v.end()) v.erase(it); else v.push_back(id);
                ap->syncPacks(); ap->cmd(CMD_SAVE);
            }, pkKey);
        }
        yy += rowH;
    }
    if ((int)all.size() > 4) { g.text(F_LIGHT, 14.f * s, x, yy + 8 * s, Ws(fmt("and %d more in the themes folder", (int)all.size() - 4)), P.ink3); yy += 26 * s; }

    // ---- left, below: the weather changes the light on every tab
    yy += 10 * s; u.divider(x, yy, lw); yy += 18 * s;
    u.sectionLabel(x, yy, "Light and weather"); yy += 28 * s;
    yy += u.toggle(x, yy, lw, "Light follows the weather", "Night gets deeper, dusk and dawn richer. Packs never change", st.weatherMood);
    yy += u.toggle(x, yy, lw, "Galaxy sky", "Stars, nebulae, meteors, a comet and an evening visitor", st.spaceFx);
    if (st.weatherMood)
        u.stepper(x, yy, lw, "How strongly", fmt("%.0f%%", st.moodStrength * 100.f),
                  [ap] { ap->st.moodStrength = std::max(0.5f, std::round((ap->st.moodStrength - 0.25f) * 4.f) / 4.f); ap->cmd(CMD_SAVE); },
                  [ap] { ap->st.moodStrength = std::min(1.5f, std::round((ap->st.moodStrength + 0.25f) * 4.f) / 4.f); ap->cmd(CMD_SAVE); });

    // ---- right: the chosen pack, then where packs live
    g.line(rx - gap * 0.5f, bodyY, rx - gap * 0.5f, bodyY + bodyH - 10 * s, P.line, std::max(1.f, s), false);
    float ry = bodyY;
    if (sel) {
        g.text(F_SERIF, 32.f * s, rx, ry + 30 * s, g.ellipsize(F_SERIF, 32.f * s, Ws(sel->name.empty() ? sel->id : sel->name), rw), P.ink);
        ry += 44 * s;
        if (!sel->description.empty()) {
            auto lines = g.wrap(F_LIGHT, 15.5f * s, Ws(sel->description), rw, 0, 3);
            for (auto& l : lines) { g.text(F_LIGHT, 15.5f * s, rx, ry + 15 * s, l, P.ink2); ry += 22 * s; }
        }
        ry += 8 * s;
        auto fact = [&](const char* k, const std::string& v) {
            g.text(F_MONO_M, 11.5f * s, rx, ry + 12 * s, Ws(k), P.ink3, Align::Left, 0.14f);
            auto lines = g.wrap(F_LIGHT, 15.5f * s, Ws(v), rw - 92 * s, 0, 3);
            float ly = ry + 13 * s;
            for (auto& l : lines) { g.text(F_LIGHT, 15.5f * s, rx + 92 * s, ly, l, P.ink); ly += 21 * s; }
            ry += std::max(26.f * s, (float)lines.size() * 21 * s + 5 * s);
        };
        if (sel->ok) {
            fact("AFFECTS", sel->global ? "The whole clock, if you choose it as the theme" : "Only its own tab. Everything else stays as it is.");
            const themes::Pack::Window sw = sel->window(a.now, a.tzOff);
            if (!sw.startText.empty()) fact("STARTS", niceDate(sw.startText) + (sel->yearly ? "  (comes back every year)" : ""));
            if (!sw.endText.empty()) fact("ENDS", niceDate(sw.endText) + (sel->yearly ? "  (hides itself, back next year)" : "  (removes itself)"));
            fact("FOLDER", util::narrow(sel->dir.filename().wstring()));
            ry += 6 * s;
            float bx = rx;
            themes::Pack* sp = sel;
            if (sp->live(a.now, a.tzOff) && !sp->faces.empty()) {
                const std::string key = themes::faceKey(*sp, sp->faces[0]);
                bx += u.buttonAuto(bx, ry, L"OPEN ITS TAB", [ap, key] {
                    ap->st.face = FACE_PACK; ap->st.facePack = key; ap->faceChangedAt = ap->now; ap->showSettings = false; ap->textTarget = nullptr; ap->cmd(CMD_SAVE);
                }, true) + 10 * s;
            }
            if (sp->global && sp->live(a.now, a.tzOff)) {
                const bool using_ = st.themePack == sp->id; const std::string id = sp->id;
                bx += u.buttonAuto(bx, ry, using_ ? L"STOP USING AS THEME" : L"USE AS THEME", [ap, id, using_] { ap->st.themePack = using_ ? std::string() : id; ap->cmd(CMD_SAVE); }) + 10 * s;
            }
            ry += 50 * s;
        }
        // notes from loading (a skipped layer, a missing picture ...)
        if (!sel->warnings.empty()) {
            g.text(F_MONO_M, 11.5f * s, rx, ry + 12 * s, Ws(fmt("%d NOTE%s FROM LOADING", (int)sel->warnings.size(), sel->warnings.size() == 1 ? "" : "S")), rgb(0xFF9F7A), Align::Left, 0.12f);
            ry += 22 * s;
            for (size_t i = 0; i < sel->warnings.size() && i < 3; ++i) {
                auto lines = g.wrap(F_LIGHT, 13.5f * s, Ws(sel->warnings[i]), rw, 0, 2);
                for (auto& l : lines) { g.text(F_LIGHT, 13.5f * s, rx, ry + 12 * s, l, P.ink3); ry += 19 * s; }
            }
            ry += 6 * s;
        }
        u.divider(rx, ry, rw); ry += 18 * s;
    }
    u.sectionLabel(rx, ry, "Where themes live"); ry += 28 * s;
    {
        const auto& r = themes::roots();
        std::wstring where = r.empty() ? std::wstring(L"(no folder)") : r[0].wstring();
        if (g.textWidth(F_MONO, 11.5f * s, where) > rw) {                       // a long path: keep the end, which is the part that matters
            while (where.size() > 4 && g.textWidth(F_MONO, 11.5f * s, L"\u2026" + where) > rw) where.erase(0, 1);
            where = L"\u2026" + where;
        }
        g.text(F_MONO, 11.5f * s, rx, ry + 12 * s, where, P.ink2); ry += 26 * s;
        float bx = rx;
        bx += u.buttonAuto(bx, ry, L"OPEN THEMES FOLDER", [ap] { ap->cmd(CMD_OPEN_THEMES); }, sel == nullptr) + 10 * s;
        u.buttonAuto(bx, ry, L"RESCAN", [ap] { ap->cmd(CMD_RESCAN_THEMES); });
        ry += 54 * s;
        auto note = g.wrap(F_LIGHT, 14.f * s, L"To add a theme, put its folder in there. To remove one, delete its folder. Meridian notices by itself. The built-in themes are part of the program and are never touched. themes/README.txt explains how to make your own.", rw, 0, 6);
        for (auto& l : note) { g.text(F_LIGHT, 14.f * s, rx, ry + 12 * s, l, P.ink3); ry += 20 * s; }
    }
}

// ---------------------------------------------------------------- the rotating panel
void tabPanel(UI& u, float x, float y, float w, float h) {
    App& a = u.a; Settings& st = a.st; Gfx& g = u.g; const Palette& P = u.P; const float s = u.s; App* ap = &a;
    const float lw = w * 0.5f, gap = 48 * s, rx = x + lw + gap, rw = w - lw - gap;
    static const int SECS[] = {5, 8, 10, 12, 15, 20, 30, 45, 60, 90};
    static constexpr int NS = (int)(sizeof SECS / sizeof SECS[0]);
    auto nearest = [](int v) { int best = 0; for (int i = 0; i < NS; ++i) if (std::abs(SECS[i] - v) < std::abs(SECS[best] - v)) best = i; return best; };
    u.segmented(x, y, {L"SKY FACE", L"WIDGETS FACE"}, a.rotSub, [ap](int i) { ap->rotSub = i; });
    const float top = y + 58 * s;
    h -= 58 * s;
    float yy = top;
    if (a.rotSub == 0) {
        u.sectionLabel(x, yy, "Show on the Sky face"); yy += 28 * s;
        yy += u.toggle(x, yy, lw, "Today", "Holidays, Poya days, the Moon and other special days", st.elToday);
        yy += u.toggle(x, yy, lw, "Sky events", "Showers, supermoons, planets, eclipses, when close", st.elEvents, [ap] { ap->refreshEvents(true); });
        yy += u.toggle(x, yy, lw, "Holidays", "The next holidays of the countries you chose, hover for details", st.elHolidays);
        yy += u.toggle(x, yy, lw, "World clocks", "The cities from the Widgets tab", st.elWorld);
        if (st.pinned >= 0) {
            g.text(F_LIGHT, 15.5f * s, x, yy + 22 * s, Ws(std::string("Pinned widget: ") + widgetName(st.pinned)), P.accent2);
            yy += 34 * s;
        }
        yy += 10 * s;
        auto lines = g.wrap(F_LIGHT, 15.5f * s, L"Tick one to keep it on screen. Tick several and they take turns. Press Tab on the Sky face to skip to the next one.", lw, 0, 5);
        for (auto& l : lines) { g.text(F_LIGHT, 15.5f * s, x, yy + 14 * s, l, P.ink3); yy += 23 * s; }
    } else {
        u.sectionLabel(x, yy, "Pages of the Widgets face"); yy += 28 * s;
        {
            const float h2 = 52 * s;
            g.text(F_LIGHT, 19.5f * s, x, u.capMid(F_LIGHT, 19.5f * s, yy + h2 * 0.5f), L"Widgets per page", P.ink);
            std::vector<std::wstring> names = {L"1", L"2", L"3", L"4", L"6"};
            static const int PER[5] = {1, 2, 3, 4, 6};
            float tot = 0; for (auto& n : names) tot += g.textWidth(F_MONO_M, 12.5f * s, n, 0.1f) + 24 * s;
            const int cur = st.wgPerPage <= 0 ? 4 : (st.wgPerPage >= 6 ? 4 : std::max(0, std::min(3, st.wgPerPage - 1)));
            u.segmented(x + lw - tot, yy + (h2 - 38 * s) * 0.5f, names, cur, [ap](int i) { ap->st.wgPerPage = PER[i]; ap->cmd(CMD_SAVE); });
            yy += h2;
        }
        yy += u.stepper(x, yy, lw, "Each page stays", fmt("%d s", st.wgSecs),
                        [ap, nearest] { ap->st.wgSecs = SECS[std::max(0, nearest(ap->st.wgSecs) - 1)]; ap->cmd(CMD_SAVE); },
                        [ap, nearest] { ap->st.wgSecs = SECS[std::min(NS - 1, nearest(ap->st.wgSecs) + 1)]; ap->cmd(CMD_SAVE); });
        yy += 14 * s;
        const int n = (int)st.widgets.size(), per = st.wgPerPage <= 0 ? 6 : std::min(6, st.wgPerPage), pages = n == 0 ? 0 : (n + per - 1) / per;
        g.text(F_LIGHT, 17.f * s, x, yy + 14 * s, Ws(n == 0 ? std::string("No widgets chosen yet") : fmt("%d widget%s on %d page%s", n, n == 1 ? "" : "s", pages, pages == 1 ? "" : "s")), P.accent2);
        yy += 34 * s;
        auto lines = g.wrap(F_LIGHT, 15.5f * s, L"Pick the widgets and their order on the Widgets tab. With everything on one page nothing rotates. Press Tab on the Widgets face to skip to the next page.", lw, 0, 5);
        for (auto& l : lines) { g.text(F_LIGHT, 15.5f * s, x, yy + 14 * s, l, P.ink3); yy += 23 * s; }
    }

    g.line(rx - gap * 0.5f, top, rx - gap * 0.5f, top + h - 10 * s, P.line, std::max(1.f, s), false);
    float ry = top;
    if (a.rotSub == 0) {
        u.sectionLabel(rx, ry, "Timing"); ry += 28 * s;
        ry += u.stepper(rx, ry, rw, "Each panel stays", fmt("%d s", st.panelSecs),
                        [ap, nearest] { ap->st.panelSecs = SECS[std::max(0, nearest(ap->st.panelSecs) - 1)]; ap->cmd(CMD_SAVE); },
                        [ap, nearest] { ap->st.panelSecs = SECS[std::min(NS - 1, nearest(ap->st.panelSecs) + 1)]; ap->cmd(CMD_SAVE); });
    } else { u.sectionLabel(rx, ry, "Transition (shared with the Sky face)"); ry += 28 * s; }
    {
        const float h2 = 52 * s;
        g.text(F_LIGHT, 19.5f * s, rx, u.capMid(F_LIGHT, 19.5f * s, ry + h2 * 0.5f), L"Transition", P.ink);
        std::vector<std::wstring> names = {L"SLIDE", L"RISE", L"FADE"};
        float tot = 0; for (auto& n : names) tot += g.textWidth(F_MONO_M, 12.5f * s, n, 0.1f) + 24 * s;
        u.segmented(rx + rw - tot, ry + (h2 - 38 * s) * 0.5f, names, st.panelStyle, [ap](int i) { ap->st.panelStyle = i; ap->cmd(CMD_SAVE); });
        ry += h2;
    }
    ry += u.toggle(rx, ry, rw, "Pause while the pointer is on it", "So a card you are reading does not leave", st.panelHold);
    ry += u.toggle(rx, ry, rw, "Page buttons", "Previous and next buttons on Sky & Widgets", st.panelDots);
    (void)yy; (void)ry;
}


// ---------------------------------------------------------------- holidays: which countries
void tabHolidays(UI& u, float x, float y, float w, float h) {
    App& a = u.a; Settings& st = a.st; Gfx& g = u.g; const Palette& P = u.P; const float s = u.s; App* ap = &a;
    (void)h;
    const float lw = w * 0.5f, gap = 48 * s, rx = x + lw + gap, rw = w - lw - gap;
    g.line(rx - gap * 0.5f, y, rx - gap * 0.5f, y + h - 10 * s, P.line, std::max(1.f, s), false);
    const int cur = holiday::countries();
    const char* const nationName = holiday::ukNation() == holiday::R_UK_SCT ? "Scotland" : holiday::ukNation() == holiday::R_UK_NI ? "Northern Ireland" : "England & Wales";

    float yy = y;
    u.sectionLabel(x, yy, "Whose holidays"); yy += 28 * s;
    {
        const std::string hint = st.holAuto ? (cur ? "Now: " + holiday::countryList(cur, holiday::ukNation()) : std::string("Your place has no list, so no holidays"))
                                            : std::string("Off: you choose the countries below");
        yy += u.toggleFn(x, yy, lw, "Pick by my place", hint.c_str(), st.holAuto, [ap] {
            ap->st.holAuto = !ap->st.holAuto;
            if (!ap->st.holAuto) ap->st.holMask = holiday::countries();       // switching to "by hand" keeps what is on now
        });
    }
    auto country = [&](int bit, const char* label, const char* hint) {
        yy += u.toggleFn(x, yy, lw, label, hint, (holiday::countries() & bit) != 0, [ap, bit] {
            ap->st.holAuto = false; ap->st.holMask = holiday::countries() ^ bit;
        });
    };
    country(holiday::C_LK, "Sri Lanka", "LK  \xC2\xB7  public holidays and Poya days");
    country(holiday::C_UK, "United Kingdom", "UK  \xC2\xB7  bank holidays");
    country(holiday::C_US, "United States", "US  \xC2\xB7  federal holidays");
    if (cur & holiday::C_UK) {
        yy += 6 * s;
        g.text(F_LIGHT, 19.5f * s, x, u.capMid(F_LIGHT, 19.5f * s, yy + 14 * s), L"UK list for", P.ink);
        g.text(F_LIGHT, 14.f * s, x + lw, yy + 20 * s, Ws(std::string(st.ukPref == 0 ? "from your place: " : "using: ") + nationName), P.ink3, Align::Right);
        yy += 36 * s;
        std::vector<std::wstring> names = {L"AUTO", L"ENG & WALES", L"SCOTLAND", L"N. IRELAND"};
        u.segmented(x, yy, names, st.ukPref, [ap](int i) { ap->st.ukPref = i; ap->dayIndex = -1; ap->minuteCacheAt = -1e9; ap->cmd(CMD_SAVE); });
        yy += 46 * s;
    }
    yy += 10 * s;
    auto lines = g.wrap(F_LIGHT, 14.f * s, L"Switch on as many countries as you like. Their holidays are merged, and every holiday carries its country code (LK, UK, US). With Pick by my place on, Meridian uses the country of your place (FIND MY LOCATION, Place tab). A place in any other country gets no holidays.", lw, 0, 6);
    for (auto& l : lines) { g.text(F_LIGHT, 14.f * s, x, yy + 12 * s, l, P.ink3); yy += 20 * s; }

    float ry = y;
    u.sectionLabel(rx, ry, "Where they show"); ry += 28 * s;
    ry += u.toggle(rx, ry, rw, "On the month calendar", "Hover a date for the full story", st.holCal);
    {
        auto t = g.wrap(F_LIGHT, 14.f * s, L"The same countries are used in Today (Elements tab), on the Holidays panel (Rotation tab) and in the Holidays widget.", rw, 0, 3);
        for (auto& l : t) { g.text(F_LIGHT, 14.f * s, rx, ry + 12 * s, l, P.ink3); ry += 20 * s; }
    }
    ry += 18 * s;
    u.sectionLabel(rx, ry, "Dates"); ry += 28 * s;
    {
        auto t = g.wrap(F_LIGHT, 14.f * s, L"UK bank holidays and US federal holidays follow the law's rules and match the official 2026 to 2028 calendars. A holiday on a weekend shows the day off it moves to.", rw, 0, 4);
        for (auto& l : t) { g.text(F_LIGHT, 14.f * s, rx, ry + 12 * s, l, P.ink3); ry += 20 * s; }
    }
    ry += 10 * s;
    {
        auto t = g.wrap(F_LIGHT, 14.f * s, L"Sri Lanka follows the Government's published lists for 2026 and 2027. From 2028 onward, fixed holidays, Thai Pongal, Good Friday, and Poya days are estimated, while 5 lunar/festival dates (Maha Sivarathri, Eid al-Fitr, Eid al-Adha, Milad-un-Nabi, and Deepavali) are omitted until gazetted. Add exact dates in holidays.txt (Sri Lanka only) to replace or fill them in, with no restart.", rw, 0, 9);
        for (auto& l : t) { g.text(F_LIGHT, 14.f * s, rx, ry + 12 * s, l, P.ink3); ry += 20 * s; }
    }
    ry += 10 * s;
    u.buttonAuto(rx, ry, L"OPEN HOLIDAYS.TXT", [ap] { ap->cmd(CMD_OPEN_HOLIDAYS); });
    ry += 52 * s;
    if (!a.holStatus.empty()) {
        auto bad = g.wrap(F_LIGHT, 14.f * s, Ws("holidays.txt: " + a.holStatus), rw, 0, 3);
        for (auto& l : bad) { g.text(F_LIGHT, 14.f * s, rx, ry + 12 * s, l, P.accent); ry += 20 * s; }
    } else if (a.holCount > 0) {
        g.text(F_LIGHT, 14.f * s, rx, ry + 12 * s, Ws(util::fmt("%d date%s read from holidays.txt", a.holCount, a.holCount == 1 ? "" : "s")), P.ink3);
        ry += 20 * s;
    }
    (void)yy; (void)ry;
}

// ---------------------------------------------------------------- sky map orientation
const char* compassWord(double deg) {
    static const char* n[16] = {"N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE", "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};
    if (!std::isfinite(deg)) return "N";
    return n[((int)std::floor(astro::norm360(deg) / 22.5 + 0.5)) & 15];
}

void tabSkyMap(UI& u, float x, float y, float w, float h) {
    App& a = u.a; Settings& st = a.st; Gfx& g = u.g; const Palette& P = u.P; const float s = u.s; App* ap = &a;
    const float lw = w * 0.5f, gap = 48 * s, rx = x + lw + gap, rw = w - lw - gap;
    const double hd = a.skyHeadingCur;

    // ---- left: which direction is at the top of the map
    u.sectionLabel(x, y, "The top of the map faces"); float yy = y + 34 * s;
    const float R = 96 * s, dcx = x + R + 14 * s, dcy = yy + R + 10 * s;
    g.fillCircle(dcx, dcy, R, mulA(P.ink, 0.05f));
    g.strokeCircle(dcx, dcy, R, P.line, std::max(1.f, s));
    g.strokeCircle(dcx, dcy, R * 0.55f, mulA(P.ink, 0.07f), std::max(1.f, s));
    for (int i = 0; i < 72; ++i) {
        const float ang = (float)astro::rad(i * 5.0), len = (i % 18 == 0) ? 12.f * s : (i % 6 == 0 ? 8.f * s : 4.f * s);
        g.line(dcx + (R - len) * std::sin(ang), dcy - (R - len) * std::cos(ang), dcx + R * std::sin(ang), dcy - R * std::cos(ang), mulA(P.ink, (i % 18 == 0) ? 0.45f : 0.2f), std::max(1.f, s), false);
    }
    {
        struct L { const wchar_t* t; float ang; } ls[4] = {{L"N", 0}, {L"E", 90}, {L"S", 180}, {L"W", 270}};
        for (auto& l : ls) {
            const float ang = (float)astro::rad(l.ang), lr = R - 28 * s, fs = 15.f * s;
            g.text(F_MONO_M, fs, dcx + lr * std::sin(ang), dcy - lr * std::cos(ang) + g.capHeight(F_MONO_M, fs) * 0.5f, l.t, l.ang == 0 ? P.accent : P.ink2, Align::Center, 0.f);
        }
        const float ang = (float)astro::rad(hd), nr = R - 6 * s;
        g.line(dcx, dcy, dcx + nr * std::sin(ang), dcy - nr * std::cos(ang), u.acc(), std::max(2.f, 2.6f * s), true);
        g.fillCircle(dcx + nr * std::sin(ang), dcy - nr * std::cos(ang), 6.5f * s, u.acc());
        g.fillCircle(dcx, dcy, 4.f * s, mulA(P.ink, 0.5f));
        u.act(dcx - R, dcy - R, 2 * R, 2 * R, [ap, dcx, dcy] {
            if (ap->settingsActFromKey) {
                ap->skyHeadingSet(astro::norm360(std::round(ap->skyHeadingCur) + 45.0));
            } else {
                const double ang = astro::deg(std::atan2((double)(ap->mouseX - dcx), -(double)(ap->mouseY - dcy)));
                ap->skyHeadingSet(std::round(ang));
            }
            ap->edHeading.clear(); ap->cmd(CMD_SAVE);
        });
    }
    {   // readout
        const float tx = dcx + R + 36 * s;
        std::string deg = fmt("%.0f", st.skySpin ? std::floor(hd) : std::round(hd));
        g.text(F_LIGHT, 62.f * s, tx, dcy - 4 * s, Ws(deg) + L"°", P.ink, Align::Left);
        g.text(F_MONO_M, 15.f * s, tx, dcy + 26 * s, Ws(std::string(compassWord(hd))), u.acc(), Align::Left, 0.14f);
        g.text(F_LIGHT, 14.f * s, tx, dcy + 52 * s, st.skySpin ? L"turning right now" : L"is at the top of the map", P.ink3, Align::Left);
    }
    yy = dcy + R + 22 * s;
    {   // quick directions
        static const struct { const char* n; double d; } dirs[8] = {{"N", 0}, {"NE", 45}, {"E", 90}, {"SE", 135}, {"S", 180}, {"SW", 225}, {"W", 270}, {"NW", 315}};
        float cx = x, cy = yy;
        for (auto& d : dirs) {
            const bool on = !st.skySpin && std::fabs(astro::norm180(st.skyHeading - d.d)) < 0.5;
            const double dd = d.d;
            u.chip(cx, cy, x, x + lw, d.n, on, [ap, dd] { ap->skyHeadingSet(dd); ap->edHeading.clear(); ap->cmd(CMD_SAVE); });
        }
        yy = cy + 34 * s + 18 * s;
    }
    {   // an exact angle
        if (a.textTarget != &a.edHeading) { if (a.edHeading.empty()) a.edHeading = fmt("%.0f", st.skyHeading); }
        {   // clicking into the box starts a fresh number instead of appending to the old one
            static bool wasFocus = false;
            const bool foc = a.textTarget == &a.edHeading;
            if (foc && !wasFocus) a.edHeading.clear();
            wasFocus = foc;
        }
        const float fw = 150 * s;
        u.field(x, yy, fw, 46 * s, "Or type an angle  (0 to 359)", a.edHeading, 5, true, false, [ap] {
            double v; if (parseNum(ap->edHeading, 0, 360, v)) { ap->skyHeadingSet(v >= 360 ? 0 : v); ap->cmd(CMD_SAVE); }
        }, "124");
        u.buttonAuto(x + fw + 16 * s, yy + 22 * s + 5 * s, L"RESET TO NORTH", [ap] { ap->skyHeadingSet(0); ap->edHeading.clear(); ap->textTarget = nullptr; ap->cmd(CMD_SAVE); });
    }

    // ---- right: free rotation
    g.line(rx - gap * 0.5f, y, rx - gap * 0.5f, y + h - 10 * s, P.line, std::max(1.f, s), false);
    float ry = y;
    u.sectionLabel(rx, ry, "Free rotate"); ry += 28 * s;
    ry += u.toggle(rx, ry, rw, "Turn the sky slowly", "Everything turns together, so it stays true", st.skySpin, [ap] { ap->skySpinChanged(); ap->edHeading.clear(); });
    static const int SPINS[] = {20, 30, 60, 120, 300, 600, 1800, 3600};
    static constexpr int NSP = (int)(sizeof SPINS / sizeof SPINS[0]);
    auto spinIdx = [](int v) { int best = 0; for (int i = 0; i < NSP; ++i) if (std::abs(SPINS[i] - v) < std::abs(SPINS[best] - v)) best = i; return best; };
    auto spinText = [](int sec) { return sec < 60 ? fmt("%d s", sec) : sec < 3600 ? fmt("%d min", sec / 60) : fmt("%d hour", sec / 3600); };
    ry += u.stepper(rx, ry, rw, "One full turn takes", spinText(st.skySpinSecs),
                    [ap, spinIdx] { ap->skySpinChanged(); ap->st.skySpinSecs = SPINS[std::max(0, spinIdx(ap->st.skySpinSecs) - 1)]; ap->skySpinChanged(); ap->cmd(CMD_SAVE); },
                    [ap, spinIdx] { ap->skySpinChanged(); ap->st.skySpinSecs = SPINS[std::min(NSP - 1, spinIdx(ap->st.skySpinSecs) + 1)]; ap->skySpinChanged(); ap->cmd(CMD_SAVE); });
    {
        const float h2 = 52 * s;
        g.text(F_LIGHT, 19.5f * s, rx, u.capMid(F_LIGHT, 19.5f * s, ry + h2 * 0.5f), L"Turns", P.ink);
        std::vector<std::wstring> names = {L"CLOCKWISE", L"COUNTER-CLOCKWISE"};
        float tot = 0; for (auto& n : names) tot += g.textWidth(F_MONO_M, 12.5f * s, n, 0.1f) + 24 * s;
        const bool narrow = tot + g.textWidth(F_LIGHT, 19.5f * s, L"Turns") + 24 * s > rw;
        if (narrow) ry += 40 * s;
        u.segmented(narrow ? rx : rx + rw - tot, narrow ? ry : ry + (h2 - 38 * s) * 0.5f, names, st.skySpinDir > 0 ? 0 : 1, [ap](int i) { ap->skySpinChanged(); ap->st.skySpinDir = i == 0 ? 1 : -1; ap->skySpinChanged(); ap->cmd(CMD_SAVE); });
        ry += h2;
    }
    ry += 14 * s;
    {
        auto lines = g.wrap(F_LIGHT, 14.5f * s, L"The Sun, Moon, planets, stars and the compass letters all turn together, so nothing moves relative to anything else. Turn it off and the map stays facing the direction it stopped at. Free rotate redraws the sky 30 times a second, which uses a little more power than the usual once a second.", rw, 0, 8);
        for (auto& l : lines) { g.text(F_LIGHT, 14.5f * s, rx, ry + 12 * s, l, P.ink3); ry += 21 * s; }
    }
    ry += 16 * s;
    u.divider(rx, ry, rw); ry += 18 * s;
    u.sectionLabel(rx, ry, "Star patterns"); ry += 26 * s;
    ry += u.toggle(rx, ry, rw, "Show star patterns during the day", "Off by default — constellations appear only at night", st.dayStars);
    (void)h;
}

// ---------------------------------------------------------------- the Quiet face
void tabQuiet(UI& u, float x, float y, float w, float h) {
    App& a = u.a; Settings& st = a.st; Gfx& g = u.g; const Palette& P = u.P; const float s = u.s; App* ap = &a;
    const float lw = w * 0.5f, gap = 48 * s, rx = x + lw + gap, rw = w - lw - gap;
    float yy = y;
    u.sectionLabel(x, yy, "Weather behind the clock"); yy += 28 * s;
    yy += u.toggle(x, yy, lw, "Show the weather", "Drawn behind the time, with one cloud drifting across it", st.quietFx);
    yy += u.stepper(x, yy, lw, "Strength", fmt("%.0f%%", st.quietStrength * 100.f),
                    [ap] { ap->st.quietStrength = std::max(0.5f, std::round((ap->st.quietStrength - 0.25f) * 4.f) / 4.f); ap->cmd(CMD_SAVE); },
                    [ap] { ap->st.quietStrength = std::min(2.0f, std::round((ap->st.quietStrength + 0.25f) * 4.f) / 4.f); ap->cmd(CMD_SAVE); });
    yy += u.toggle(x, yy, lw, "Sun flare", "On the Quiet and Sky faces, at sunrise and sunset", st.quietFlare);
    yy += u.toggle(x, yy, lw, "Rain & snow on the Sky tab", "Falls behind the map, never over the labels", st.skyRain);
    yy += u.toggle(x, yy, lw, "Smooth motion", "Rain, snow and wind at refresh rate (off: 30 fps)", st.quietSmooth);
    yy += 8 * s;
    u.sectionLabel(x, yy, "Preview"); yy += 22 * s;
    {
        std::vector<std::wstring> names = {L"LIVE", L"CLOUDS", L"FOG", L"WIND", L"GALE", L"BOTH", L"DRIZZLE", L"RAIN", L"SLEET", L"HAIL", L"SNOW", L"BLIZZARD", L"THUNDER", L"T-STORM", L"TORNADO", L"AURORA", L"SUN FLARE"};
        static const int previewIdx[17] = {0, 1, 8, 2, 15, 3, 12, 4, 13, 14, 10, 11, 6, 7, 5, 16, 9};
        float cx = x, cy = yy;
        const float cfs = 10.2f * s, ch = 24 * s, cgap = 3.4f * s;
        for (size_t i = 0; i < names.size(); ++i) {
            int idx = previewIdx[i];
            const bool on = st.quietPreview == idx;
            const float cw = g.textWidth(F_LIGHT, cfs, names[i]) + 7.2f * s;
            if (cx + cw > x + lw + 1.f && cx > x) { cx = x; cy += ch + cgap; }
            const bool hv = u.over(cx, cy, cw, ch);
            const uint64_t gkey = settingsGlassKey(a.settingsTab, "qprev", "", (uint64_t)(idx + 1));
            const glassfx::Pose gp = a.glass.pose(gkey, cx, cy, cw, ch, ch * 0.5f, s, hv, false);
            if (on) { g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, withA(u.acc(), 0.20f + 0.06f * gp.hoverT)); g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, std::max(1.f, gp.w - 1.f), std::max(1.f, gp.h - 1.f), std::max(0.5f, gp.r - 0.5f), withA(u.acc(), 0.8f), std::max(1.f, s)); }
            else { g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, mulA(P.ink, 0.05f + 0.06f * gp.hoverT)); }
            drawGlassEffects(u.c, gkey, gp, false, false);
            g.text(F_LIGHT, cfs, gp.x + gp.w * 0.5f, u.capMid(F_LIGHT, cfs, gp.y + gp.h * 0.5f), names[i], on ? P.ink : lerp(P.ink2, P.ink, gp.hoverT), Align::Center);
            u.act(cx, cy, cw, ch, [ap, idx] { ap->st.quietPreview = idx; ap->st.quietFx = true; if (idx == 9) ap->st.quietFlare = true; ap->cmd(CMD_SAVE); ap->setToast(idx == 0 ? L"Quiet face follows the live weather" : L"Previewing: open the Quiet face with 2"); }, gkey);
            cx += cw + cgap;
        }
        yy = cy + ch + 8 * s;
    }
    {
        auto lines = g.wrap(F_LIGHT, 13.4f * s, L"Pick one to preview on Quiet (key 2). Set back to Live to follow real weather.", lw, 0, 2);
        for (auto& l : lines) { g.text(F_LIGHT, 13.4f * s, x, yy + 10 * s, l, P.ink3); yy += 18 * s; }
    }
    yy += 8 * s;
    u.sectionLabel(x, yy, "Named storms"); yy += 22 * s;
    yy += u.toggle(x, yy, lw, "Show storms near me", "Shared with World tab \xC2\xB7 off downloads no storm data", st.stormWatch, [ap] { ap->st.worldStorms = ap->st.stormWatch; ap->cmd(CMD_STORM_CFG); });
    if (st.stormWatch) {
        const float rH = 34 * s, mid = yy + rH * 0.5f;
        const bool hv = u.over(x - 8 * s, yy, lw + 16 * s, rH);
        if (hv) g.fillRoundRect(x - 8 * s, yy + 1 * s, lw + 16 * s, rH - 2 * s, 10 * s, mulA(P.ink, 0.05f));
        g.text(F_LIGHT, 15.5f * s, x, u.capMid(F_LIGHT, 15.5f * s, mid),
               g.ellipsize(F_LIGHT, 15.5f * s, st.stormLive ? L"Live storm tracking (every 30m)" : L"Live storm tracking (30m) \xB7 off = every 3h", lw - 58 * s), P.ink);
        const uint64_t gk = settingsGlassKey(a.settingsTab, "qt_stog", "live");
        u.drawSwitch(x + lw, mid, st.stormLive, gk, hv);
        u.act(x - 8 * s, yy, lw + 16 * s, rH, [ap] { ap->st.stormLive = !ap->st.stormLive; ap->cmd(CMD_STORM_CFG); ap->cmd(CMD_SAVE); }, gk);
        yy += rH + 4 * s;
    }
    {
        static const int steps[6] = {300, 500, 1000, 1500, 2500, 4000};
        auto idxOf = [](int km) { int b = 0; for (int i = 0; i < 6; ++i) if (std::abs(steps[i] - km) < std::abs(steps[b] - km)) b = i; return b; };
        yy += u.stepper(x, yy, lw, "Radius in km", fmt("%d", st.stormRadius),
                        [ap, idxOf] { ap->st.stormRadius = steps[std::max(0, idxOf(ap->st.stormRadius) - 1)]; ap->cmd(CMD_SAVE); },
                        [ap, idxOf] { ap->st.stormRadius = steps[std::min(5, idxOf(ap->st.stormRadius) + 1)]; ap->cmd(CMD_SAVE); });
    }
    if (st.stormWatch) {                                       // when the storm reports were fetched, from where, and a button to ask again
        const double stormAt = a.stormData.fetched > 0 ? a.stormData.fetched : a.stormOk;
        const std::string line = a.stormBusy ? std::string("Asking for storm reports\xE2\x80\xA6")
                               : stormAt > 0 ? "Fetched " + stampText(a, stormAt) + (a.stormData.source.empty() ? std::string() : " from " + a.stormData.source)
                               : std::string("No storm report yet");
        g.text(F_LIGHT, 14.5f * s, x, yy + 14 * s, g.ellipsize(F_LIGHT, 14.5f * s, Ws(line), lw - 130 * s), P.ink2);
        u.buttonAuto(x + lw - (g.textWidth(F_MONO_M, 12.5f * s, L"REFRESH", 0.12f) + 36 * s), yy - 2 * s, L"REFRESH", [ap] { ap->cmd(CMD_STORM_REFRESH); });
        yy += 36 * s;
    }
    {
        std::string note;
        if (!st.stormWatch) note = "Off. No storm names are downloaded.";
        else if (!a.stormData.valid) note = "Waiting for the first storm report (GDACS, then NASA EONET).";
        else if (a.stormNear.empty()) note = fmt("No named storm within %d km. %d active in the world. Source: %s.", st.stormRadius, (int)a.stormData.list.size(), a.stormData.source.c_str());
        else note = storms::settingsNote(a.stormNear, a.stormData.source);
        auto lines = g.wrap(F_LIGHT, 14.5f * s, Ws(note), lw, 0, 4);
        for (auto& l : lines) { g.text(F_LIGHT, 14.5f * s, x, yy + 14 * s, l, st.stormWatch && !a.stormNear.empty() ? u.acc() : P.ink3); yy += 21 * s; }
    }

    g.line(rx - gap * 0.5f, y, rx - gap * 0.5f, y + h - 10 * s, P.line, std::max(1.f, s), false);
    float ry = y;
    u.sectionLabel(rx, ry, "Right now"); ry += 30 * s;
    {
        std::string now = quietFxDescribe(a);
        auto lines = g.wrap(F_SERIF_I, 26.f * s, Ws(now), rw, 0, 3);
        for (auto& l : lines) { g.text(F_SERIF_I, 26.f * s, rx, ry + 26 * s, l, P.ink); ry += 34 * s; }
        if (a.wx.valid) {
            const auto& c = a.wx.cur;
            const std::string sCloud = c.hasCloud ? fmt("%.0f%%", c.cloud) : std::string("--");
            const std::string sWind  = c.hasWind  ? fmt("%.0f km/h", c.wind) : std::string("--");
            const std::string sGust  = c.hasGust  ? fmt("%.0f km/h", c.gust) : std::string("--");
            std::string d = fmt("Cloud %s  \xC2\xB7  wind %s  \xC2\xB7  gusts %s", sCloud.c_str(), sWind.c_str(), sGust.c_str());
            g.text(F_MONO, 12.5f * s, rx, ry + 14 * s, Ws(util::upper(d)), P.ink3, Align::Left, 0.1f);
            ry += 30 * s;
        }
    }
    ry += 8 * s; u.divider(rx, ry, rw); ry += 16 * s;
    u.sectionLabel(rx, ry, "Aurora & reflections"); ry += 24 * s;
    ry += u.toggle(rx, ry, rw, "Live NOAA aurora", "Emerges at night during geomagnetic storms", st.auroraAuto, [ap] { ap->cmd(CMD_SPACEWX_CFG); });
    ry += u.toggle(rx, ry, rw, "Wet-horizon reflections", "Soft wave-rippled Quiet clock shimmer in rain", st.glassDrops);
    {
        const bool swLive = spacewx::isLive(a.spaceWx, a.now);
        const bool swStale = spacewx::isStale(a.spaceWx, a.now);
        const std::string age = a.spaceWx.valid ? spacewx::ageLabel(a.spaceWx.updated, a.now) : std::string();
        std::string kpLine;
        if (a.spaceWxBusy) {
            kpLine = "Checking NOAA Kp-index\xE2\x80\xA6";
        } else if (swLive) {
            kpLine = fmt("NOAA Kp %.1f  \xC2\xB7  %s", a.spaceWx.kp, spacewx::scaleLabel(a.spaceWx.kp));
            if (!age.empty()) kpLine += "  \xC2\xB7  " + age;
        } else if (swStale) {
            kpLine = fmt("NOAA Kp %.1f  \xC2\xB7  Stale (%s)", a.spaceWx.kp, age.empty() ? "expired" : age.c_str());
        } else if (!a.spaceWxErr.empty()) {
            kpLine = "NOAA feed unavailable";
        } else if (!st.auroraAuto) {
            kpLine = "Live NOAA aurora off";
        } else {
            kpLine = "NOAA SWPC geomagnetic feed waiting";
        }
        g.text(F_MONO, 11.5f * s, rx, ry + 11 * s, g.ellipsize(F_MONO, 11.5f * s, Ws(util::upper(kpLine)), rw - 110 * s, 0.08f), (swLive && a.spaceWx.kp >= 4.66) ? u.acc() : P.ink3, Align::Left, 0.08f);
        u.buttonAuto(rx + rw - (g.textWidth(F_MONO_M, 11.5f * s, L"REFRESH", 0.10f) + 32 * s), ry - 4 * s, L"REFRESH", [ap] { ap->cmd(CMD_SPACEWX_REFRESH); });
        ry += 32 * s;
    }
    ry += 6 * s; u.divider(rx, ry, rw); ry += 16 * s;
    u.sectionLabel(rx, ry, "What shows up"); ry += 24 * s;
    struct Row { const wchar_t* k; const wchar_t* d; };
    static const Row rows[] = {
        {L"AURORA", L"emerald-to-violet geomagnetic curtains at night during solar storms"},
        {L"CLOUDS & FOG", L"sculpted cirrus, cumulus and layered valley mist with drifting tendrils"},
        {L"WIND & GALE", L"painterly wind from 12 km/h; strong gusts unleash sweeping gale ribbons"},
        {L"DRIZZLE & RAIN", L"silky drizzle ripples; three-depth rain, splashes and wet reflections"},
        {L"SLEET & HAIL", L"freezing icy streaks with wet snow; faceted ice stones that bounce"},
        {L"SNOW & STORM", L"drifting flakes or driving blizzard; lightning and severe tornadoes"}};
    for (const Row& r : rows) {
        g.text(F_MONO_M, 11.0f * s, rx, ry + 12 * s, r.k, u.acc(), Align::Left, 0.10f);
        auto lines = g.wrap(F_LIGHT, 13.8f * s, r.d, rw - 118 * s, 0, 2);
        for (auto& l : lines) { g.text(F_LIGHT, 13.8f * s, rx + 118 * s, ry + 12 * s, l, P.ink2); ry += 18.5f * s; }
        ry += 3.5f * s;
    }
}

// ---------------------------------------------------------------- sky events
Color kindColor(UI& u, int kind) {
    switch (kind) {
        case skyev::METEOR: return u.P.accent2;
        case skyev::SOLAR_ECLIPSE: case skyev::LUNAR_ECLIPSE: return rgb(0xFF9F7A);
        case skyev::LUNAR_SPECIAL: return u.P.dark ? rgb(0xC6D8FF) : rgb(0x526DB2);
        default: return u.acc();
    }
}
void tabSky(UI& u, float x, float y, float w, float h) {
    App& a = u.a; Settings& st = a.st; Gfx& g = u.g; const Palette& P = u.P; const float s = u.s; App* ap = &a;
    const float lw = w * 0.5f, gap = 48 * s, rx = x + lw + gap, rw = w - lw - gap;
    auto refresh = [ap] { ap->refreshEvents(true); };
    float yy = y;
    u.sectionLabel(x, yy, "Show"); yy += 28 * s;
    yy += u.toggle(x, yy, lw, "Meteor showers", "A shower of streaks, with its radiant point", st.evMeteors, refresh);
    yy += u.toggle(x, yy, lw, "Planets lining up", "Meetings, oppositions, brilliance and planet parades", st.evPlanets, refresh);
    yy += u.toggle(x, yy, lw, "Eclipses & lunar events", "Solar and lunar eclipses, supermoons and blue moons", st.evEclipses, refresh);
    yy += u.toggle(x, yy, lw, "Only visible from my location", "Hide showers, eclipses and events you cannot see here", st.evOnlyVisible, refresh);
    yy += u.toggle(x, yy, lw, "Event chips under the map", "Tap or hover them for details", st.evChips);
    yy += u.toggle(x, yy, lw, "Animate meteors", "Off keeps the screen perfectly still", st.evAnimate);
    yy += 8 * s;
    yy += u.stepper(x, yy, lw, "Show events within", fmt("%d day%s", st.evDays, st.evDays == 1 ? "" : "s"),
                    [ap] { ap->st.evDays = std::max(1, ap->st.evDays - 1); ap->refreshEvents(true); ap->cmd(CMD_SAVE); },
                    [ap] { ap->st.evDays = std::min(30, ap->st.evDays + 1); ap->refreshEvents(true); ap->cmd(CMD_SAVE); });

    g.line(rx - gap * 0.5f, y, rx - gap * 0.5f, y + h - 10 * s, P.line, std::max(1.f, s), false);
    const std::string locHead = st.evOnlyVisible
        ? (st.geo.name.empty() ? std::string("Coming up · your area") : "Coming up · " + st.geo.name)
        : std::string("Coming up · worldwide");
    u.sectionLabel(rx, y, locHead.c_str());
    float ry = y + 30 * s;
    if (a.events.empty()) {
        auto lines = g.wrap(F_SERIF_I, 24.f * s, Ws(fmt("Nothing in the next %d day%s.", st.evDays, st.evDays == 1 ? "" : "s")), rw, 0, 3);
        for (auto& l : lines) { g.text(F_SERIF_I, 24.f * s, rx, ry + 24 * s, l, P.ink2); ry += 32 * s; }
    }
    const int maxShow = std::max(5, std::min(9, (int)std::floor((h - 90 * s) / (44 * s))));
    int n = 0;
    for (const auto& e : a.events) {
        if (n >= maxShow) break;
        ++n;
        const double d = e.daysAway(a.now);
        std::string when = e.active(a.now) ? "NOW" : d < 1.0 ? fmt("IN %d H", std::max(1, (int)std::lround(d * 24.0))) : fmt("IN %d D", (int)std::lround(d));
        const float mid = ry + 22 * s;
        g.fillCircle(rx + 6 * s, mid, 4.5f * s, kindColor(u, e.kind));
        g.text(F_LIGHT, 18.5f * s, rx + 24 * s, u.capMid(F_LIGHT, 18.5f * s, mid), g.ellipsize(F_LIGHT, 18.5f * s, Ws(e.title), rw - 24 * s - 96 * s), P.ink);
        g.text(F_MONO_M, 12.5f * s, rx + rw, u.capMid(F_MONO_M, 12.5f * s, mid), Ws(when), P.ink3, Align::Right, 0.12f);
        ry += 44 * s;
    }
    if ((int)a.events.size() > n) {
        g.text(F_MONO, 12.f * s, rx + 24 * s, ry + 14 * s, Ws(fmt("+%d MORE IN WINDOW", (int)a.events.size() - n)), P.ink3, Align::Left, 0.12f);
    }
    {
        auto lines = g.wrap(F_LIGHT, 14.f * s, L"Worked out on this PC from the Sun, Moon and planets. No network needed.", rw, 0, 3);
        float fy = y + h - 12 * s - (float)(lines.size() - 1) * 20 * s;
        for (auto& l : lines) { g.text(F_LIGHT, 14.f * s, rx, fy, l, P.ink3); fy += 20 * s; }
    }
}

// ---------------------------------------------------------------- weather
// Left: all eight sources, optional free API keys, and optional MET Norway / NWS contact.
// Right: when weather, air quality, and storms were last fetched and from where.
void tabWeather(UI& u, float x, float y, float w, float h) {
    App& a = u.a; Settings& st = a.st; Gfx& g = u.g; const Palette& P = u.P; const float s = u.s; App* ap = &a;
    const float lw = w * 0.52f, gap = 44 * s, rx = x + lw + gap, rw = w - lw - gap;
    u.sectionLabel(x, y, "Sources, in the order they are tried");
    float yy = y + 24 * s;
    const float rowH = 48 * s;
    auto hasKey = [](const std::string& k) { for (unsigned char c : k) if (c > ' ') return true; return false; };
    for (int i = 0; i < weather::PV_COUNT; ++i) {
        const weather::ProviderStatus& ps = a.wxProv[i];
        const bool en = st.provEnabled[i];
        const bool needsKey = weather::providerNeedsKey(i);
        const bool keyOk = !needsKey || (i == weather::PV_WEATHERAPI ? hasKey(st.weatherApiKey) : hasKey(st.openWeatherKey));
        const bool hvProv = u.over(x - 10 * s, yy, lw + 20 * s, rowH);
        if (hvProv) g.fillRoundRect(x - 10 * s, yy + 2 * s, lw + 20 * s, rowH - 4 * s, 12 * s, mulA(P.ink, 0.05f));
        const float mid = yy + rowH * 0.5f;
        const bool inUse = a.wx.valid && a.wx.source == weather::providerName(i);
        Color dotC = !en ? mulA(P.ink, 0.25f) : (ps.ok || inUse) ? P.accent2 : (needsKey && !keyOk) ? mulA(P.ink, 0.35f) : ps.tried ? rgb(0xFF9F7A) : mulA(P.ink, 0.45f);
        g.fillCircle(x + 8 * s, mid, 4.5f * s, dotC);
        g.text(F_LIGHT, 17.5f * s, x + 28 * s, mid - 2 * s, Ws(weather::providerName(i)), en ? P.ink : P.ink3);
        std::string status;
        if (!en) status = "off";
        else if (inUse) status = "in use \xC2\xB7 " + agoText(a.now, a.wx.fetched);
        else if (needsKey && !keyOk) status = "optional \xC2\xB7 add free API key below";
        else if (ps.ok) status = "working \xC2\xB7 " + agoText(a.now, ps.lastOk);
        else if (ps.tried) status = ps.err.empty() ? "no answer" : ps.err;
        else status = i == 0 ? "waiting for the first answer" : (i == weather::PV_BRIGHTSKY ? "backup \xC2\xB7 DWD / Europe" : (i == weather::PV_NWS ? "backup \xC2\xB7 US / NOAA" : "kept as a backup"));
        g.text(F_LIGHT, 13.f * s, x + 28 * s, mid + 15.5f * s, g.ellipsize(F_LIGHT, 13.f * s, Ws(status), lw - 28 * s - 86 * s), (ps.ok || inUse) && en ? P.accent2 : P.ink3);
        const uint64_t provKey = settingsGlassKey(a.settingsTab, "wx_prov", weather::providerId(i), (uint64_t)i + 1);
        u.drawSwitch(x + lw, mid, en, provKey, hvProv);
        bool* vp = &st.provEnabled[i];
        u.act(x - 10 * s, yy, lw + 20 * s, rowH, [vp, ap] { *vp = !*vp; ap->cmd(CMD_WEATHER_CFG); ap->cmd(CMD_WEATHER_REFRESH); ap->cmd(CMD_SAVE); }, provKey);
        yy += rowH;
    }
    yy += 10 * s;
    {
        const float kg = 12 * s, kw = (lw - kg) * 0.5f;
        const float fh = u.field(x, yy, kw, 38 * s, "WeatherAPI key  (optional)", st.weatherApiKey, 96, false, false, [ap] { ap->cmd(CMD_WEATHER_CFG); ap->cmd(CMD_SAVE); }, "free API key");
        u.field(x + kw + kg, yy, kw, 38 * s, "OpenWeather key  (optional)", st.openWeatherKey, 96, false, false, [ap] { ap->cmd(CMD_WEATHER_CFG); ap->cmd(CMD_SAVE); }, "free API key");
        yy += fh + 10 * s;
    }
    yy += u.field(x, yy, lw, 38 * s, "Contact for MET Norway / NWS  (optional)", st.contact, 80, false, false, [ap] { ap->cmd(CMD_WEATHER_CFG); ap->cmd(CMD_SAVE); }, "an email or a website");
    {
        auto lines = g.wrap(F_LIGHT, 12.8f * s, L"Each key is sent to its provider. MET Norway and NWS receive your optional contact. Values are saved in settings.ini.", lw, 0, 2);
        float ty = yy + 10 * s;
        for (auto& l : lines) { g.text(F_LIGHT, 12.8f * s, x, ty + 11 * s, l, P.ink3); ty += 17 * s; }
    }

    // ---- right: last refreshed, cyclones, and opt-in earthquake alerts
    g.line(rx - gap * 0.5f, y, rx - gap * 0.5f, y + h - 10 * s, P.line, std::max(1.f, s), false);
    float ry = y;
    u.sectionLabel(rx, ry, "Weather, last fetched"); ry += 28 * s;
    {
        const bool have = a.wx.valid && a.wx.fetched > 0;
        g.text(F_SERIF, 29.f * s, rx, ry + 22 * s, g.ellipsize(F_SERIF, 29.f * s, Ws(have ? stampText(a, a.wx.fetched) : std::string("Nothing yet")), rw), P.ink);
        ry += 34 * s;
        std::string from = have ? (a.wx.source.empty() ? std::string("from a saved copy") : "from " + a.wx.source) : std::string();
        std::string line = have ? agoText(a.now, a.wx.fetched) + "  \xC2\xB7  " + from : (a.wxOffline ? a.wxStatus : std::string("Waiting for the first answer"));
        if (have && a.wxOffline) line += "  \xC2\xB7  " + a.wxStatus;
        g.text(F_LIGHT, 15.f * s, rx, ry + 13 * s, g.ellipsize(F_LIGHT, 15.f * s, Ws(line), rw), have && !a.wxOffline ? P.ink2 : rgb(0xFF9F7A));
        ry += 23 * s;
        if (have) {
            const std::string aqSrc = a.wx.airSource.empty() ? std::string("Open-Meteo") : a.wx.airSource;
            const bool aqFresh = weather::airFresh(a.wx, a.now);
            const std::string air = aqFresh
                ? fmt("Air quality from %s  \xC2\xB7  %s %.0f (%s)", aqSrc.c_str(), weather::aqiScaleName(a.wx.aqiScale), a.wx.aqi, weather::aqiLabel(a.wx.aqi, a.wx.aqiScale))
                : (a.wx.hasAir ? fmt("Air quality from %s  \xC2\xB7  stale reading (refreshing)", aqSrc.c_str())
                               : std::string("Air quality  \xC2\xB7  waiting or unavailable (retrying automatically)"));
            g.text(F_LIGHT, 13.5f * s, rx, ry + 12 * s, g.ellipsize(F_LIGHT, 13.5f * s, Ws(air), rw), P.ink3);
            ry += 22 * s;
        }
        if (a.wxStatus == "Refreshing\xE2\x80\xA6") { g.text(F_LIGHT, 13.5f * s, rx, ry + 12 * s, L"Asking the sources\u2026", u.acc()); ry += 20 * s; }
        ry += 6 * s;
        float bx = rx;
        bx += u.buttonAuto(bx, ry, L"REFRESH WEATHER", [ap] { ap->cmd(CMD_WEATHER_REFRESH); }, true, settingsGlassKey(a.settingsTab, "btn", "refresh_weather")) + 10 * s;
        u.buttonAuto(bx, ry, L"OPEN LOG", [ap] { ap->cmd(CMD_OPEN_LOG); }, false, settingsGlassKey(a.settingsTab, "btn", "open_log"));
        ry += 46 * s;
    }
    u.divider(rx, ry, rw); ry += 12 * s;
    u.sectionLabel(rx, ry, "Cyclones and storms, last fetched"); ry += 24 * s;
    {
        const double stormAt = a.stormData.fetched > 0 ? a.stormData.fetched : a.stormOk;
        const bool have = stormAt > 0;
        if (!st.stormWatch) {
            g.text(F_LIGHT, 15.f * s, rx, ry + 13 * s, g.ellipsize(F_LIGHT, 15.f * s, L"Switched off (Quiet tab). Nothing is downloaded while off.", rw), P.ink3); ry += 26 * s;
        } else {
            const char* rateLbl = st.stormLive ? "every 30m" : "every 3h";
            std::string line = a.stormBusy ? std::string("Asking for storm reports\xE2\x80\xA6")
                             : have ? stampText(a, stormAt) + "  \xC2\xB7  " + (a.stormData.source.empty() ? std::string("GDACS") : a.stormData.source) + fmt("  \xC2\xB7  %d active  \xC2\xB7  %s", (int)a.stormData.list.size(), rateLbl)
                             : fmt("Waiting for report (GDACS / EONET \xC2\xB7 %s)", rateLbl);
            g.text(F_LIGHT, 15.f * s, rx, ry + 13 * s, g.ellipsize(F_LIGHT, 15.f * s, Ws(line), rw), P.ink2); ry += 22 * s;
            if (!a.stormErr.empty() && !a.stormBusy) { g.text(F_LIGHT, 13.5f * s, rx, ry + 12 * s, g.ellipsize(F_LIGHT, 13.5f * s, Ws("Last try failed: " + a.stormErr), rw), rgb(0xFF9F7A)); ry += 20 * s; }
            ry += 4 * s;
            const float btnW = u.buttonAuto(rx, ry, L"REFRESH STORMS", [ap] { ap->cmd(CMD_STORM_REFRESH); }, false, settingsGlassKey(a.settingsTab, "btn", "refresh_storms"));
            // Compact right-aligned Live (30m) switch on the same row as REFRESH STORMS
            const float stX = rx + btnW + 18 * s, stW = std::max(120 * s, rw - btnW - 18 * s);
            const float stH = 34 * s, stMid = ry + stH * 0.5f;
            const bool stHv = u.over(stX - 6 * s, ry, stW + 12 * s, stH);
            if (stHv) g.fillRoundRect(stX - 6 * s, ry, stW + 12 * s, stH, 10 * s, mulA(P.ink, 0.05f));
            g.text(F_LIGHT, 15.5f * s, stX, u.capMid(F_LIGHT, 15.5f * s, stMid), g.ellipsize(F_LIGHT, 15.5f * s, st.stormLive ? L"Live (30m)" : L"Live (30m) \xB7 off=3h", stW - 56 * s), P.ink);
            const uint64_t sgk = settingsGlassKey(a.settingsTab, "stog", "live");
            u.drawSwitch(stX + stW, stMid, st.stormLive, sgk, stHv);
            u.act(stX - 6 * s, ry, stW + 12 * s, stH, [ap] { ap->st.stormLive = !ap->st.stormLive; ap->cmd(CMD_STORM_CFG); ap->cmd(CMD_SAVE); }, sgk);
            ry += 40 * s;
        }
    }
    u.divider(rx, ry, rw); ry += 12 * s;
    u.sectionLabel(rx, ry, "Earthquake alerts (opt-in)"); ry += 22 * s;
    {
        const char* qSub = st.quakeLive
            ? "Live 60s USGS feed \xC2\xB7 shared with World tab"
            : "Every 3h (calm) \xC2\xB7 turn on Live below for 60s";
        ry += u.toggle(rx, ry, rw, "Earthquake alerts near me", qSub, st.quakeWatch, [ap] { ap->st.worldQuakes = ap->st.quakeWatch; ap->cmd(CMD_QUAKE_CFG); });
        if (!st.quakeWatch) {
            auto ls = g.wrap(F_LIGHT, 13.5f * s, L"Off by default — zero seismic data is downloaded while off (alerts & World map).", rw, 0, 2);
            for (auto& l : ls) { g.text(F_LIGHT, 13.5f * s, rx, ry + 12 * s, l, P.ink3); ry += 18 * s; }
            ry += 8 * s;
            u.buttonAuto(rx, ry, L"TEST ALERT", [ap] { ap->cmd(CMD_QUAKE_TEST); }, false, settingsGlassKey(a.settingsTab, "btn", "quake_test"));
        } else {
            // Compact 2x2 toggle grid: Live (60s) | Danger sound, Show details | cadence hint
            const float halfG = 20 * s, halfW = (rw - halfG) * 0.5f;
            const float rowH = 36 * s;
            auto miniToggle = [&](float tx, float ty, const char* lbl, bool& val, const char* keyId) {
                const float mid = ty + rowH * 0.5f;
                const bool hv = u.over(tx - 8 * s, ty, halfW + 16 * s, rowH);
                if (hv) g.fillRoundRect(tx - 8 * s, ty + 2 * s, halfW + 16 * s, rowH - 4 * s, 10 * s, mulA(P.ink, 0.05f));
                g.text(F_LIGHT, 16.f * s, tx, u.capMid(F_LIGHT, 16.f * s, mid), g.ellipsize(F_LIGHT, 16.f * s, Ws(lbl), halfW - 56 * s), P.ink);
                const uint64_t gk = settingsGlassKey(a.settingsTab, "qtog", keyId);
                u.drawSwitch(tx + halfW, mid, val, gk, hv);
                bool* vp = &val;
                u.act(tx - 8 * s, ty, halfW + 16 * s, rowH, [vp, ap] { *vp = !*vp; ap->quakesChanged(); ap->cmd(CMD_QUAKE_CFG); ap->cmd(CMD_SAVE); }, gk);
            };
            miniToggle(rx, ry, "Live (60s)", st.quakeLive, "live");
            miniToggle(rx + halfW + halfG, ry, "Danger sound", st.quakeSound, "sound");
            ry += rowH + 2 * s;
            miniToggle(rx, ry, "Show details", st.quakeDetails, "details");
            g.text(F_LIGHT, 13.5f * s, rx + halfW + halfG, u.capMid(F_LIGHT, 13.5f * s, ry + rowH * 0.5f),
                   g.ellipsize(F_LIGHT, 13.5f * s, st.quakeLive ? L"Polling USGS every 60s" : L"Off: checks every 3h", halfW), P.ink3);
            ry += rowH + 6 * s;

            // Radius chips (km) — all 4 fit cleanly on one aligned row (including portrait/narrow layouts)
            const bool tightChips = rw < 370 * s;
            const float chipLblW = tightChips ? 56 * s : 68 * s;
            const float chipPad = tightChips ? 7.f : 14.f;
            {
                g.text(F_MONO, 11.f * s, rx, ry + 19 * s, L"RADIUS", P.ink3, Align::Left, 0.12f);
                static const int kRads[4] = {250, 500, 1000, 2000};
                float cx = rx + chipLblW, cy = ry;
                for (int rkm : kRads) {
                    u.chip(cx, cy, rx + chipLblW, rx + rw + 4 * s, fmt("%d", rkm), st.quakeRadiusKm == rkm, [ap, rkm] {
                        ap->st.quakeRadiusKm = rkm; ap->quakesChanged(); ap->cmd(CMD_SAVE);
                    }, chipPad);
                }
                if (cx + 22 * s <= rx + rw + 6 * s) g.text(F_MONO, 11.5f * s, cx + 2 * s, cy + 20 * s, L"KM", P.ink3, Align::Left, 0.10f);
                ry = cy + 38 * s;
            }
            // Min magnitude chips
            {
                g.text(F_MONO, 11.f * s, rx, ry + 19 * s, L"MIN MAG", P.ink3, Align::Left, 0.12f);
                static const double kMags[4] = {3.5, 4.5, 5.0, 6.0};
                float cx = rx + chipLblW, cy = ry;
                for (double mg : kMags) {
                    u.chip(cx, cy, rx + chipLblW, rx + rw + 4 * s, fmt("M%.1f+", mg), std::fabs(st.quakeMinMag - mg) < 0.05, [ap, mg] {
                        ap->st.quakeMinMag = mg; ap->quakesChanged(); ap->cmd(CMD_SAVE);
                    }, chipPad);
                }
                ry = cy + 38 * s;
            }
            const double qAt = a.quakeData.fetched > 0 ? a.quakeData.fetched : a.quakeOk;
            const bool degraded = a.quakeData.valid && a.quakeData.feedMinMag > st.quakeMinMag + 0.05;
            std::string qLine;
            if (!a.located) qLine = "Confirm your home in Place first — alerts pause until set";
            else if (a.quakeBusy) qLine = "Checking USGS seismic feed\xE2\x80\xA6";
            else if (!a.quakeErr.empty()) qLine = "Last check failed: " + a.quakeErr;
            else if (degraded) qLine = fmt("Backup USGS M%.1f+ feed only (M%.1f\xE2\x80\x93%.1f unavailable)", a.quakeData.feedMinMag, st.quakeMinMag, a.quakeData.feedMinMag - 0.1);
            else if (qAt > 0) qLine = fmt("Watching %s \xC2\xB7 %s \xC2\xB7 %d within %d km (M%.1f+)", a.home.name.empty() ? "home" : a.home.name.c_str(), agoText(a.now, qAt).c_str(), (int)a.quakeNear.size(), st.quakeRadiusKm, st.quakeMinMag);
            else qLine = fmt("Watching %s \xC2\xB7 waiting for first USGS check (%s)", a.home.name.empty() ? "home" : a.home.name.c_str(), st.quakeLive ? "60s" : "every 3h");
            g.text(F_LIGHT, 13.5f * s, rx, ry + 12 * s, g.ellipsize(F_LIGHT, 13.5f * s, Ws(qLine), rw), (a.quakeErr.empty() && !degraded && a.located) ? P.ink3 : rgb(0xFF9F7A));
            ry += 22 * s;
            float bx = rx;
            bx += u.buttonAuto(bx, ry, L"CHECK NOW", [ap] { ap->cmd(CMD_QUAKE_REFRESH); }, true, settingsGlassKey(a.settingsTab, "btn", "quake_refresh")) + 10 * s;
            u.buttonAuto(bx, ry, L"TEST ALERT", [ap] { ap->cmd(CMD_QUAKE_TEST); }, false, settingsGlassKey(a.settingsTab, "btn", "quake_test"));
        }
    }
    (void)h;
}

// ---------------------------------------------------------------- place
// the line under the location name: where it came from and how sure it is
std::string locStatusText(const App& a) {
    if (a.locBusy) {
        return a.locRunningGps
            ? "Asking Windows System GPS / Wi-Fi for your exact position. This can take up to 18 seconds."
            : "Looking up your city from your network connection (default). Turn on Use system GPS above for exact coordinates.";
    }
    if (!a.located) {
        return a.st.useGps
            ? "Not found yet. Press FIND MY LOCATION to ask Windows System GPS, or type your place by hand."
            : "Not found yet. Press the button. Until then Meridian shows its built-in default place.";
    }
    if (a.locSource.empty()) return "Saved in settings.ini. Press the button to find where you are right now.";
    if (a.locSource == "set by hand") return "Set by hand. Kept until you press FIND MY LOCATION.";
    std::string t = "Found by " + a.locSource;
    if (a.locAcc >= 0) t += a.locAcc < 1000 ? fmt(", within about %d m", (int)std::lround(std::max(10.0, a.locAcc))) : fmt(", within about %.0f km", a.locAcc / 1000.0);
    else if (a.locSource == "IP address") t += " (network city level)";
    t += "  \xC2\xB7  " + stampText(a, a.locAt) + ".";
    if (a.locSource == "IP address") t += " ISPs can point to a hub city: turn on Use system GPS above for exact coordinates, or type it in.";
    return t;
}
void applyHomeEdit(App* ap) {
    double la, lo; std::string nm = cleanName(ap->edName);
    if (nm.empty() || !parseNum(ap->edLat, -89, 89, la) || !parseNum(ap->edLon, -180, 180, lo)) return;
    if (la != ap->home.lat || lo != ap->home.lon) ap->home.tz.clear();
    ap->home.name = nm; ap->home.lat = la; ap->home.lon = lo;
    ap->homeCountry.clear(); ap->homeRegion.clear();       // a place typed by hand: its country is not known, the holidays work it out (Sri Lanka by position, else the Windows region)
    ++ap->locGen; ap->locBusy = false;                     // invalidate any in-flight lookup so a stale reply cannot overwrite this manual choice
    ap->located = true; ap->deferAutoLocate = false; ap->locSource = "set by hand"; ap->locAcc = -1; ap->locAt = 0; ap->locErr.clear();
    if (ap->placeIdx < 0) ap->cmd(CMD_GEO_SOON);
    ap->cmd(CMD_SAVE);
}
void tabPlace(UI& u, float x, float y, float w, float h) {
    App& a = u.a; Gfx& g = u.g; const Palette& P = u.P; const float s = u.s; App* ap = &a;
    if (!a.edInit) { a.edName = a.home.name; a.edLat = fmt("%.4f", a.home.lat); a.edLon = fmt("%.4f", a.home.lon); a.edInit = true; }
    const float lw = w * 0.44f, gap = 48 * s, rx = x + lw + gap, rw = w - lw - gap;
    auto onHome = [ap] { applyHomeEdit(ap); };
    float yy = y;
    u.sectionLabel(x, yy, "Your location"); yy += 26 * s;
    u.buttonAuto(x, yy, a.locBusy ? L"LOOKING\u2026" : L"FIND MY LOCATION", [ap] { ap->cmd(CMD_LOCATE); }, true, settingsGlassKey(a.settingsTab, "btn", "find_location"));
    yy += 42 * s;
    yy += u.toggle(x, yy, lw, "Use system GPS", "Off: network IP \xC2\xB7 On: Windows GPS / Wi-Fi", a.st.useGps, [ap] {
        ++ap->locGen; ap->locBusy = false; ap->locErr.clear();
    });
    g.text(F_LIGHT, 12.2f * s, x, yy + 10 * s, g.ellipsize(F_LIGHT, 12.2f * s, L"Town names use BigDataCloud / OpenStreetMap (coords ~100 m).", lw), P.ink3);
    yy += 20 * s;
    g.text(F_SERIF, 28.f * s, x, yy + 22 * s, g.ellipsize(F_SERIF, 28.f * s, Ws(a.home.name), lw), P.ink); yy += 32 * s;
    {
        auto ls = g.wrap(F_LIGHT, 13.8f * s, Ws(locStatusText(a)), lw, 0, 3);
        for (auto& l : ls) { g.text(F_LIGHT, 13.8f * s, x, yy + 11 * s, l, P.ink2); yy += 18 * s; }
        if (!a.locErr.empty() && !a.locBusy) {
            auto es = g.wrap(F_LIGHT, 13.5f * s, Ws(a.locErr), lw, 0, 4);
            yy += 4 * s;
            for (auto& l : es) { g.text(F_LIGHT, 13.5f * s, x, yy + 11 * s, l, rgb(0xFF9F7A)); yy += 18 * s; }
            if (a.st.useGps) {
                yy += 6 * s;
                u.buttonAuto(x, yy, L"OPEN WINDOWS LOCATION SETTINGS", [ap] { ap->cmd(CMD_OPEN_LOCATION_SETTINGS); }, false, settingsGlassKey(a.settingsTab, "btn", "open_loc_settings"));
                yy += 42 * s;
            }
        }
        yy += 6 * s;
    }
    u.divider(x, yy, lw); yy += 14 * s;
    u.sectionLabel(x, yy, "Or set it by hand"); yy += 24 * s;
    yy += u.field(x, yy, lw, 42 * s, "Name", a.edName, 40, false, false, onHome);
    const float half = (lw - 14 * s) * 0.5f;
    u.field(x, yy, half, 42 * s, "Latitude", a.edLat, 12, true, false, onHome);
    yy += u.field(x + half + 14 * s, yy, half, 42 * s, "Longitude", a.edLon, 12, true, false, onHome);
    double t1, t2;
    const bool bad = !parseNum(a.edLat, -89, 89, t1) || !parseNum(a.edLon, -180, 180, t2);
    g.text(F_LIGHT, 13.8f * s, x, yy + 4 * s, g.ellipsize(F_LIGHT, 13.8f * s, bad ? L"Latitude -89 to 89, longitude -180 to 180" : L"Positive is north and east, negative is south and west.", lw), bad ? rgb(0xFF9F7A) : P.ink3);
    yy += 30 * s;
    if (yy + 44 * s < y + h) {
        auto lines = g.wrap(F_LIGHT, 13.5f * s, L"Tip: right-click a spot in Google Maps and the first line of the menu is its latitude and longitude.", lw, 0, 2);
        for (auto& l : lines) { g.text(F_LIGHT, 13.5f * s, x, yy + 11 * s, l, P.ink3); yy += 18 * s; }
    }

    g.line(rx - gap * 0.5f, y, rx - gap * 0.5f, y + h - 10 * s, P.line, std::max(1.f, s), false);
    float ry = y;
    u.sectionLabel(rx, ry, "Showing now and saved places"); ry += 28 * s;
    auto row = [&](const std::string& name, const std::string& sub, bool current, std::function<void()> use, std::function<void()> del) {
        const float rh = 54 * s, mid = ry + rh * 0.5f;
        if (current) g.fillRoundRect(rx - 8 * s, ry + 2 * s, rw + 16 * s, rh - 4 * s, 14 * s, mulA(P.ink, 0.06f));
        g.text(F_LIGHT, 19.f * s, rx, mid - 2 * s, g.ellipsize(F_LIGHT, 19.f * s, Ws(name), rw - 150 * s), P.ink);
        g.text(F_MONO, 11.5f * s, rx, mid + 17 * s, Ws(sub), P.ink3, Align::Left, 0.08f);
        float bx = rx + rw;
        if (del) {
            bx -= 28 * s;
            const bool hv = u.over(bx - 14 * s, mid - 16 * s, 32 * s, 32 * s);
            g.line(bx - 5 * s, mid - 5 * s, bx + 5 * s, mid + 5 * s, hv ? P.ink : P.ink3, std::max(1.5f, 1.7f * s), true);
            g.line(bx - 5 * s, mid + 5 * s, bx + 5 * s, mid - 5 * s, hv ? P.ink : P.ink3, std::max(1.5f, 1.7f * s), true);
            u.act(bx - 14 * s, mid - 16 * s, 32 * s, 32 * s, std::move(del));
            bx -= 10 * s;
        }
        if (current) { g.text(F_MONO_M, 11.5f * s, bx, u.capMid(F_MONO_M, 11.5f * s, mid), L"SHOWING", withA(P.accent2, 0.95f), Align::Right, 0.14f); }
        else { const float bw = 64 * s; u.button(bx - bw, mid - 17 * s, bw, 34 * s, L"USE", std::move(use), false, settingsGlassKey(a.settingsTab, "place_use", (name + "|" + sub).c_str())); }
        ry += rh;
    };
    row(a.home.name + "  \xC2\xB7  your location", coordText(a.home), a.placeIdx < 0, [ap] { ap->placeIdx = -1; ap->cmd(CMD_GEO); ap->cmd(CMD_SAVE); }, nullptr);
    const int shown = (int)std::min<size_t>(3, a.st.places.size());
    for (int i = 0; i < shown; ++i) {
        const astro::Geo& p = a.st.places[i];
        row(p.name, coordText(p), a.placeIdx == i,
            [ap, i] { ap->placeIdx = i; ap->cmd(CMD_GEO); ap->cmd(CMD_SAVE); },
            [ap, i] {
                if (i >= (int)ap->st.places.size()) return;
                ap->st.places.erase(ap->st.places.begin() + i);
                if (ap->placeIdx == i) { ap->placeIdx = -1; ap->cmd(CMD_GEO); }
                else if (ap->placeIdx > i) ap->placeIdx--;
                ap->cmd(CMD_SAVE);
            });
    }
    if ((int)a.st.places.size() > shown) { g.text(F_LIGHT, 14.f * s, rx, ry + 14 * s, Ws(fmt("and %d more in settings.ini", (int)a.st.places.size() - shown)), P.ink3); ry += 26 * s; }
    ry += 8 * s;
    ry += u.toggle(rx, ry, rw, "Use saved place's local time", "Show a saved place's own clock when cycling with N", a.st.placeLocalTime, [ap] { ap->dayIndex = -1; ap->minuteCacheAt = -1e9; });
    ry += 10 * s;
    u.divider(rx, ry, rw); ry += 16 * s;
    u.sectionLabel(rx, ry, "Add a place"); ry += 26 * s;
    ry += u.field(rx, ry, rw, 46 * s, "", a.addName, 40, false, false, {}, "Name, for example Tokyo");
    const float h2 = (rw - 14 * s - 96 * s - 14 * s) * 0.5f;
    u.field(rx, ry, h2, 46 * s, "", a.addLat, 12, true, false, {}, "Latitude");
    u.field(rx + h2 + 14 * s, ry, h2, 46 * s, "", a.addLon, 12, true, false, {}, "Longitude");
    u.button(rx + rw - 96 * s, ry + 5 * s, 96 * s, 36 * s, L"ADD", [ap] {
        if (ap->st.places.size() >= kMaxSavedPlaces) {
            ap->setToast(L"The saved places list is full. Remove a place before adding another.");
            return;
        }
        double la, lo; std::string nm = cleanName(ap->addName);
        if (nm.empty() || !parseNum(ap->addLat, -89, 89, la) || !parseNum(ap->addLon, -180, 180, lo)) { ap->setToast(L"Enter a name, a latitude and a longitude"); return; }
        astro::Geo gg; gg.name = nm; gg.lat = la; gg.lon = lo;
        ap->st.places.push_back(gg); ap->addName.clear(); ap->addLat.clear(); ap->addLon.clear(); ap->textTarget = nullptr;
        ap->cmd(CMD_SAVE); ap->setToast(L"Place added. Press N to switch between places");
    }, true);
}

// ---------------------------------------------------------------- ASCII tab settings
void tabAscii(UI& u, float x, float y, float w, float h) {
    App& a = u.a; Settings& st = a.st; Gfx& g = u.g; const Palette& P = u.P; const float s = u.s; App* ap = &a;
    const float lw = w * 0.49f, gap = 44 * s, rx = x + lw + gap, rw = w - lw - gap;
    float yy = y;

    // ---- Left column: Clock, transitions, typography & style
    u.sectionLabel(x, yy, "Clock & motion"); yy += 22 * s;
    yy += u.toggle(x, yy, lw, "24-hour clock", "Applies to ASCII and every face in Meridian (key H)", st.h24, [ap] {
        ap->minuteCacheAt = -1e9; ap->dayIndex = -1;
    });
    yy += u.toggle(x, yy, lw, "Hover chromatic wake", "Interactive RGB ripple when pointing at the digits", st.asciiHover);
    yy += u.toggle(x, yy, lw, "ASCII sharks ocean", "Ambient sharks and fish drifting behind the clock", st.asciiSharks);
    yy += u.toggle(x, yy, lw, "Debloat", "Hide all three bottom tiles on the ASCII tab", st.asciiDebloat);

    yy += 8 * s;
    u.sectionLabel(x, yy, "Digit transition"); yy += 22 * s;
    u.segmented(x, yy, {L"ROLL", L"WAVE", L"BLUR", L"CIPHER", L"SONNET"}, std::max(0, std::min(4, st.asciiAnim)), [ap](int i) {
        ap->st.asciiAnim = i; ap->cmd(CMD_SAVE);
    });
    yy += 46 * s;

    yy += 6 * s;
    u.sectionLabel(x, yy, "ASCII typeface"); yy += 22 * s;
    u.segmented(x, yy, {L"DM MONO", L"SORA MED", L"SORA LIGHT", L"VECTOR"}, std::max(0, std::min(3, st.asciiFont)), [ap](int i) {
        ap->st.asciiFont = i; ap->cmd(CMD_SAVE);
    });
    yy += 46 * s;

    yy += 6 * s;
    u.sectionLabel(x, yy, "Color harmony"); yy += 22 * s;
    u.segmented(x, yy, {L"PEARL", L"AMBER", L"MINT"}, std::max(0, std::min(2, st.asciiMood)), [ap](int i) {
        ap->st.asciiMood = i; ap->cmd(CMD_SAVE);
    });
    yy += 48 * s;

    u.buttonAuto(x, yy, L"OPEN ASCII TAB", [ap] {
        ap->st.face = FACE_ASCII;
        ap->faceChangedAt = ap->now;
        ap->showSettings = false;
        ap->textTarget = nullptr;
        ap->settingsFocus = -1;
        ap->settingsFocusKey.clear();
        ap->stopAboutScrollModes();
        ap->glass.cancelHold();
        ap->cmd(CMD_SAVE);
    }, true, settingsGlassKey(a.settingsTab, "btn", "open_ascii"));

    // ---- Right column: Reactive ASCII Weather & World Clock city
    g.line(rx - gap * 0.5f, y, rx - gap * 0.5f, y + h - 10 * s, P.line, std::max(1.f, s), false);
    float ry = y;
    u.sectionLabel(rx, ry, "ASCII weather diorama"); ry += 24 * s;
    ry += u.toggle(rx, ry, rw, "Fahrenheit (\xC2\xB0""F)", "Shared temperature unit across Meridian (key C)", st.useF);

    ry += 8 * s;
    u.sectionLabel(rx, ry, "Weather source / preview"); ry += 22 * s;
    {
        float cx = rx, cy = ry;
        const float cfs = 9.8f * s, ch = 24 * s, cgap = 4.0f * s;
        const int nWx = asciiWxPreviewCount();
        for (int idx = 0; idx <= nWx; ++idx) {
            const std::wstring label = Ws(asciiWxPreviewShortName(idx));
            const bool on = st.asciiWxPreview == idx;
            const float cw = g.textWidth(F_MONO_M, cfs, label, 0.05f) + 11.f * s;
            if (cx + cw > rx + rw + 1.f && cx > rx) { cx = rx; cy += ch + cgap; }
            const bool hv = u.over(cx, cy, cw, ch);
            const uint64_t gkey = settingsGlassKey(a.settingsTab, "awx", "", (uint64_t)(idx + 1));
            const glassfx::Pose gp = a.glass.pose(gkey, cx, cy, cw, ch, ch * 0.5f, s, hv, false);
            if (on) {
                g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, withA(u.acc(), 0.22f + 0.06f * gp.hoverT));
                g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, std::max(1.f, gp.w - 1.f), std::max(1.f, gp.h - 1.f), std::max(0.5f, gp.r - 0.5f), withA(u.acc(), 0.82f), std::max(1.f, s));
            } else {
                g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, mulA(P.ink, 0.05f + 0.06f * gp.hoverT));
            }
            drawGlassEffects(u.c, gkey, gp, false, false);
            g.text(F_MONO_M, cfs, gp.x + gp.w * 0.5f, u.capMid(F_MONO_M, cfs, gp.y + gp.h * 0.5f), label,
                   on ? P.ink : lerp(P.ink2, P.ink, gp.hoverT), Align::Center, 0.05f);
            u.act(cx, cy, cw, ch, [ap, idx] {
                ap->st.asciiWxPreview = idx;
                ap->cmd(CMD_SAVE);
                ap->setToast(idx == 0 ? L"ASCII weather follows live weather" : L"Previewing ASCII weather on the ASCII tab (key 7)");
            }, gkey);
            cx += cw + cgap;
        }
        ry = cy + ch + 10 * s;
    }
    {
        auto lines = g.wrap(F_LIGHT, 13.8f * s, L"Live follows Meridian's real multi-source weather and NOAA aurora automatically. Pick any condition to preview its cursor-reactive ASCII diorama.", rw, 0, 3);
        for (auto& l : lines) { g.text(F_LIGHT, 13.8f * s, rx, ry + 11 * s, l, P.ink3); ry += 19 * s; }
    }

    ry += 10 * s;
    u.divider(rx, ry, rw); ry += 14 * s;
    u.sectionLabel(rx, ry, "World clock face"); ry += 22 * s;
    u.segmented(rx, ry, {L"DIGITAL", L"ANALOG"}, std::max(0, std::min(1, st.asciiWorldFace)), [ap](int i) {
        ap->st.asciiWorldFace = i; ap->cmd(CMD_SAVE);
    });
    ry += 48 * s;
    u.sectionLabel(rx, ry, "World clock country"); ry += 22 * s;
    {
        const int nCities = asciiWorldCityCount();
        float cx = rx, cy = ry;
        const float cfs = 10.6f * s, ch = 26 * s, cgap = 4.5f * s;
        for (int idx = 0; idx < nCities; ++idx) {
            const std::wstring label = Ws(asciiWorldCityName(idx));
            const bool on = st.asciiWorldCity == idx;
            const float cw = g.textWidth(F_MONO_M, cfs, label, 0.05f) + 14.f * s;
            if (cx + cw > rx + rw + 1.f && cx > rx) { cx = rx; cy += ch + cgap; }
            const bool hv = u.over(cx, cy, cw, ch);
            const uint64_t gkey = settingsGlassKey(a.settingsTab, "acity", "", (uint64_t)(idx + 1));
            const glassfx::Pose gp = a.glass.pose(gkey, cx, cy, cw, ch, ch * 0.5f, s, hv, false);
            if (on) {
                g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, withA(u.acc(), 0.22f + 0.06f * gp.hoverT));
                g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, std::max(1.f, gp.w - 1.f), std::max(1.f, gp.h - 1.f), std::max(0.5f, gp.r - 0.5f), withA(u.acc(), 0.82f), std::max(1.f, s));
            } else {
                g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, mulA(P.ink, 0.05f + 0.06f * gp.hoverT));
            }
            drawGlassEffects(u.c, gkey, gp, false, false);
            g.text(F_MONO_M, cfs, gp.x + gp.w * 0.5f, u.capMid(F_MONO_M, cfs, gp.y + gp.h * 0.5f), label,
                   on ? P.ink : lerp(P.ink2, P.ink, gp.hoverT), Align::Center, 0.05f);
            u.act(cx, cy, cw, ch, [ap, idx] {
                ap->st.asciiWorldCity = idx;
                ap->cmd(CMD_SAVE);
            }, gkey);
            cx += cw + cgap;
        }
        ry = cy + ch + 10 * s;
    }
    {
        auto lines = g.wrap(F_LIGHT, 13.8f * s, L"11 landmark countries with live Windows DST rules. Automatically hides the duplicate time and showcases full artwork when set to your own local time zone.", rw, 0, 3);
        for (auto& l : lines) { g.text(F_LIGHT, 13.8f * s, rx, ry + 11 * s, l, P.ink3); ry += 19 * s; }
    }
}

// ---------------------------------------------------------------- Focus tab settings (Studio vs Incense Focus)
void tabFocus(UI& u, float x, float y, float w, float h) {
    App& a = u.a; Settings& st = a.st; Gfx& g = u.g; const Palette& P = u.P; const float s = u.s; App* ap = &a;
    const float lw = w * 0.50f, gap = 44 * s, rx = x + lw + gap, rw = w - lw - gap;
    float yy = y;

    // ---- Left column: mutually-exclusive Focus tab style selector
    u.sectionLabel(x, yy, "Focus tab style"); yy += 26 * s;
    struct StyleOpt {
        int id;
        const wchar_t* title;
        const wchar_t* tag;
        const wchar_t* desc;
        const wchar_t* toastMsg;
        const char* keyId;
    };
    static const StyleOpt opts[2] = {
        {0, L"Focus Studio",  L"CLASSIC  \xB7  DEFAULT",
         L"Countdown medallion ring, live clock, weather card, duration presets and 15 ambient backdrops.",
         L"Focus tab \xB7 Focus Studio", "studio"},
        {1, L"Incense Focus", L"BLIND FOCUS  \xB7  GPU SMOKE",
         L"Minimalist obsidian incense stick with curling GPU smoke, drag wake, custom timer and gentle meditation bell.",
         L"Focus tab \xB7 Incense Focus", "incense"},
    };
    const float cardH = 146.f * s, cardGap = 16.f * s, rad = 18.f * s;
    for (const StyleOpt& opt : opts) {
        const bool cur = (st.focusStyle == opt.id);
        const bool hv = u.over(x, yy, lw, cardH);
        const uint64_t gkey = settingsGlassKey(a.settingsTab, "focus_style", opt.keyId, (uint64_t)(opt.id + 1));
        const glassfx::Pose gp = a.glass.pose(gkey, x, yy, lw, cardH, rad, s, hv, true);
        if (cur || gp.hoverT > 0.02f) {
            g.fillRoundRect(gp.x, gp.y + 3.f * s, gp.w, gp.h, gp.r, Color{0, 0, 0, (P.dark ? 0.28f : 0.10f) * (cur ? 0.85f : gp.hoverT)});
        }
        const Color bg = cur ? withA(u.acc(), P.dark ? 0.14f : 0.11f) : mulA(P.ink, 0.04f + 0.04f * gp.hoverT);
        const Color rim = cur ? withA(u.acc(), 0.86f) : lerp(P.line, withA(u.acc(), 0.52f), gp.hoverT);
        g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, bg);
        g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, std::max(1.f, gp.w - 1.f), std::max(1.f, gp.h - 1.f), std::max(0.5f, gp.r - 0.5f),
                          rim, std::max(1.f, (cur ? 1.8f : 1.0f) * s));
        drawGlassEffects(u.c, gkey, gp, cur, true);

        const float padX = 22.f * s;
        // Radio indicator top-right
        const float rcx = gp.x + gp.w - 26.f * s, rcy = gp.y + 28.f * s, rr = 9.5f * s;
        g.strokeCircle(rcx, rcy, rr, cur ? u.acc() : mulA(P.ink, 0.28f), std::max(1.2f, 1.5f * s));
        if (cur) {
            g.glow(rcx, rcy, rr * 1.9f, u.acc(), 0.35f);
            g.fillCircle(rcx, rcy, rr * 0.52f, u.acc());
        }

        // Tag & title
        g.text(F_MONO_M, 11.f * s, gp.x + padX, gp.y + 28.f * s, opt.tag, cur ? u.acc() : P.ink3, Align::Left, 0.14f);
        g.text(F_SERIF, 27.f * s, gp.x + padX, gp.y + 62.f * s, opt.title, P.ink);

        // Description
        auto lines = g.wrap(F_LIGHT, 14.5f * s, opt.desc, gp.w - padX * 2.f, 0, 3);
        float ly = gp.y + 88.f * s;
        for (const auto& l : lines) {
            g.text(F_LIGHT, 14.5f * s, gp.x + padX, ly, l, P.ink2);
            ly += 20.f * s;
        }

        const int id = opt.id;
        const wchar_t* msg = opt.toastMsg;
        u.act(x, yy, lw, cardH, [ap, id, msg] {
            if (ap->st.focusStyle != id) {
                ap->st.focusStyle = id;
                ap->incenseCustomEdit = false;
                ap->incenseCustomInput.clear();
                ap->incensePeek = false;
                ap->incenseDrag = false;
                ap->cmd(CMD_SAVE);
                ap->setToast(msg);
            }
        }, gkey);
        yy += cardH + cardGap;
    }

    yy += 4.f * s;
    {
        auto lines = g.wrap(F_LIGHT, 14.f * s, L"Only one Focus tab style is active at a time. Switch back whenever you like \x2014 your focus session duration stays synced.", lw, 0, 3);
        for (const auto& l : lines) { g.text(F_LIGHT, 14.f * s, x, yy + 11 * s, l, P.ink3); yy += 20 * s; }
    }
    yy += 16.f * s;
    u.buttonAuto(x, yy, L"OPEN FOCUS TAB", [ap] {
        ap->st.face = FACE_FOCUS;
        ap->faceChangedAt = ap->now;
        ap->showSettings = false;
        ap->textTarget = nullptr;
        ap->settingsFocus = -1;
        ap->settingsFocusKey.clear();
        ap->stopAboutScrollModes();
        ap->glass.cancelHold();
        ap->cmd(CMD_SAVE);
    }, true, settingsGlassKey(a.settingsTab, "btn", "open_focus"));

    // ---- Right column: contextual guide for the active Focus style
    g.line(rx - gap * 0.5f, y, rx - gap * 0.5f, y + h - 10 * s, P.line, std::max(1.f, s), false);
    float ry = y;
    const bool isIncense = (st.focusStyle == 1);
    u.sectionLabel(rx, ry, isIncense ? "How Incense Focus works" : "How Focus Studio works"); ry += 30 * s;
    struct Row { const wchar_t* k; const wchar_t* d; };
    static const Row kIncenseRows[] = {
        {L"DURATION", L"Pick a preset (30s \x2013 60m), use \x2212 / +, or click the time / Custom to type MM:SS, HH:MM:SS, or plain minutes."},
        {L"LIGHT",    L"Click Light Incense or press Enter. The timer softly dissolves and the ember burns smoothly from left to right."},
        {L"SMOKE",    L"Drag across the rising plume with the left mouse button to swirl and part the smoke. Hovering leaves it undisturbed."},
        {L"PEEK",     L"Hold Space at any time to softly peek at the remaining time and % burned. Press R to reset back to duration setup."},
        {L"FINISH",   L"When the stick finishes burning, the ember cools out, lingering wisps drift away, and a gentle meditation bell sounds."},
    };
    static const Row kStudioRows[] = {
        {L"TIMER",    L"Dedicated Focus timer kept separate from the Timer tab. Pick a 5m \x2013 1h preset or type digits directly."},
        {L"CONTROLS", L"Press Space or Enter to start or pause, R to reset, and use the mouse wheel or +/\x2212 keys to adjust minutes."},
        {L"AMBIENCE", L"Hover the studio orb on the Focus tab to switch between 15 live weather, rain, snow, starry and aurora backdrops."},
        {L"CONTEXT",  L"Keeps a subtle live clock and weather card alongside the frosted countdown medallion."},
    };
    const Row* rows = isIncense ? kIncenseRows : kStudioRows;
    const size_t rowCount = isIncense ? (sizeof(kIncenseRows) / sizeof(kIncenseRows[0])) : (sizeof(kStudioRows) / sizeof(kStudioRows[0]));
    for (size_t i = 0; i < rowCount; ++i) {
        g.text(F_MONO_M, 11.5f * s, rx, ry + 13 * s, rows[i].k, u.acc(), Align::Left, 0.12f);
        auto lines = g.wrap(F_LIGHT, 15.f * s, rows[i].d, rw - 104 * s, 0, 4);
        for (const auto& l : lines) {
            g.text(F_LIGHT, 15.f * s, rx + 104 * s, ry + 13 * s, l, P.ink2);
            ry += 21.f * s;
        }
        ry += 11.f * s;
    }

    // Active status summary pinned cleanly near the bottom of the right column
    const int dSec = std::max(5, (int)std::lround(a.focus.durationSec));
    const std::string durStr = dSec >= 3600
        ? fmt("%d:%02d:%02d", dSec / 3600, (dSec % 3600) / 60, dSec % 60)
        : fmt("%02d:%02d", dSec / 60, dSec % 60);
    const std::wstring foot = Ws(std::string("ACTIVE  \xC2\xB7  ") + (isIncense ? "INCENSE FOCUS" : "FOCUS STUDIO") + "  \xC2\xB7  SESSION " + durStr);
    const float fy = std::max(ry + 18.f * s, y + h - 22.f * s);
    g.text(F_MONO, 11.5f * s, rx, fy, g.ellipsize(F_MONO, 11.5f * s, foot, rw, 0.10f), P.ink3, Align::Left, 0.10f);
}

// ---------------------------------------------------------------- world tab
void tabWorld(UI& u, float x, float y, float w, float h) {
    App& a = u.a; Gfx& g = u.g; const Palette& P = u.P; const float s = u.s; App* ap = &a;
    Settings& st = a.st;
    const float lw = w * 0.49f, gap = 38.f * s, rx = x + lw + gap, rw = w - lw - gap;

    // Compact 54px two-line toggle tailored for World's 21 controls so both columns fit cleanly without scrolling
    auto wtog = [&](float tx, float ty, float tw, const char* label, const char* hint, bool& v, bool notifyWorld) -> float {
        const float rh = 52.f * s;
        const bool hv = u.over(tx - 10 * s, ty, tw + 20 * s, rh);
        if (hv) g.fillRoundRect(tx - 10 * s, ty + 2 * s, tw + 20 * s, rh - 4 * s, 12 * s, mulA(P.ink, 0.05f));
        const float mid = ty + rh * 0.5f;
        const float lwid = tw - 62 * s;
        g.text(F_LIGHT, 17.5f * s, tx, mid - 3.f * s, g.ellipsize(F_LIGHT, 17.5f * s, Ws(label), lwid), P.ink);
        g.text(F_LIGHT, 13.f * s, tx, mid + 15.f * s, g.ellipsize(F_LIGHT, 13.f * s, Ws(hint), lwid), P.ink3);
        const uint64_t gkey = settingsGlassKey(a.settingsTab, "wtog", label);
        u.drawSwitch(tx + tw, mid, v, gkey, hv);
        bool* vp = &v;
        u.act(tx - 10 * s, ty, tw + 20 * s, rh, [vp, ap, notifyWorld] {
            *vp = !*vp;
            if (notifyWorld) ap->cmd(CMD_WORLD_CFG);
            ap->cmd(CMD_SAVE);
        }, gkey);
        return rh;
    };

    // ---- Left column: individual satellites + live Earth & space feeds
    float yy = y;
    u.sectionLabel(x, yy, "Satellites in orbit"); yy += 24.f * s;
    {
        float cx = x, cy = yy;
        auto satChip = [&](const char* name, bool& flag) {
            bool* fp = &flag;
            u.chip(cx, cy, x, x + lw, name, flag, [fp, ap] {
                *fp = !*fp;
                ap->cmd(CMD_WORLD_CFG);
                ap->cmd(CMD_SAVE);
            }, 11.5f);
        };
        satChip("ISS",      st.worldSatIss);
        satChip("Tiangong", st.worldSatCss);
        satChip("Hubble",   st.worldSatHubble);
        satChip("NOAA-20",  st.worldSatNoaa20);
        satChip("Terra",    st.worldSatTerra);
        yy = cy + 34.f * s + 12.f * s;
    }
    yy += wtog(x, yy, lw, "People in space & next pass", "Live orbit crew count and next local ISS pass.", st.worldCrew, true);
    yy += wtog(x, yy, lw, "ISS flyover chime", "Soft harmonic bell when ISS crosses your sky.", st.worldIssChime, true);
    yy += 12.f * s;
    u.sectionLabel(x, yy, "Live earth & space feeds"); yy += 24.f * s;
    yy += u.toggle(x, yy, lw, "Tropical storms",
        !st.stormWatch ? "Shared with Quiet & Weather \xC2\xB7 off downloads none."
        : st.stormLive ? "Live 30m feed \xC2\xB7 change pace in Quiet or Weather."
                       : "Every 3h (calm) \xC2\xB7 enable Live (30m) in Weather.", st.stormWatch, [ap] {
        ap->st.worldStorms = ap->st.stormWatch;
        ap->cmd(CMD_STORM_CFG);
        ap->cmd(CMD_SAVE);
    });
    yy += u.toggle(x, yy, lw, "Earthquakes",
        !st.quakeWatch ? "Shared with Weather alerts \xC2\xB7 off downloads none."
        : st.quakeLive ? "Live 60s USGS feed \xC2\xB7 change pace in Weather."
                       : "Every 3h (calm) \xC2\xB7 enable Live (60s) in Weather.", st.quakeWatch, [ap] {
        ap->st.worldQuakes = ap->st.quakeWatch;
        ap->cmd(CMD_QUAKE_CFG);
        ap->cmd(CMD_SAVE);
    });
    yy += wtog(x, yy, lw, "Live aurora glow", "NOAA Kp & OVATION emerald-violet polar halos.", st.worldAurora, true);
    yy += wtog(x, yy, lw, "Real Earth night-lights", "Opt-in NASA VIIRS Black Marble satellite backdrop.", st.worldEarthImg, true);
    yy += 16.f * s;

    float bx = x;
    bx += u.buttonAuto(bx, yy, L"OPEN WORLD TAB", [ap] {
        ap->st.face = FACE_WORLD;
        ap->faceChangedAt = ap->now;
        ap->showSettings = false;
        ap->textTarget = nullptr;
        ap->settingsFocus = -1;
        ap->settingsFocusKey.clear();
        ap->stopAboutScrollModes();
        ap->glass.cancelHold();
        ap->cmd(CMD_SAVE);
    }, true, settingsGlassKey(a.settingsTab, "btn", "open_world")) + 12.f * s;
    (void)bx;

    // Live feed telemetry caption pinned cleanly under left column
    {
        std::string stLine = std::string("ORBITS ") + (a.worldData.satsFetched > 0.0 ? "LIVE" : "OFFLINE")
            + (a.worldData.crewLive && a.worldData.crewCount > 0 ? fmt("  \xC2\xB7  CREW %d", a.worldData.crewCount) : "");
        if (st.quakeWatch && a.quakeData.valid) {
            int qCnt = 0;
            for (const auto& q : a.quakeData.list) if (q.mag >= 4.5) ++qCnt;
            stLine += fmt("  \xC2\xB7  QUAKES %d", qCnt);
        }
        if (a.spaceWx.valid) stLine += fmt("  \xC2\xB7  KP %.1f", a.spaceWx.kp);
        const float fy = std::max(yy + 50.f * s, y + h - 20.f * s);
        g.text(F_MONO, 11.f * s, x, fy, g.ellipsize(F_MONO, 11.f * s, Ws(stLine), lw, 0.10f), P.ink3, Align::Left, 0.10f);
    }

    // ---- Right column: offline sky, daylight & contemplative layers
    g.line(rx - gap * 0.5f, y, rx - gap * 0.5f, y + h - 10 * s, P.line, std::max(1.f, s), false);
    float ry = y;
    u.sectionLabel(rx, ry, "Offline sky & earth layers"); ry += 24.f * s;
    ry += wtog(rx, ry, rw, "Where the day is breaking", "Day/night sunlight glow, twilight horizon & night city lights.", st.worldTerminator, false);
    ry += wtog(rx, ry, rw, "Midnight sun & polar night", "Glowing summer pole & shadowed winter pole caps.", st.worldPolarCaps, false);
    ry += wtog(rx, ry, rw, "Days growing longer", "Subsolar marker & calm solstice daylight caption.", st.worldSolstice, false);
    ry += wtog(rx, ry, rw, "Eclipse shadow", "Moon's dark umbra crossing Earth during an eclipse.", st.worldEclipse, false);
    ry += wtog(rx, ry, rw, "Shooting stars", "Faint night-side meteors, denser during showers.", st.worldMeteors, false);
    ry += wtog(rx, ry, rw, "Tide strength & Moon", "Sublunar tidal ring & spring/neap tide note.", st.worldTides, false);
    ry += wtog(rx, ry, rw, "On this day, pinned", "Calm historical milestone pinned where it happened.", st.worldOnThisDay, false);
    ry += wtog(rx, ry, rw, "Seasonal migration trails", "Drifting whale & bird routes for the current month.", st.worldMigrations, false);
    ry += wtog(rx, ry, rw, "Breathing ring", "Slow 5s-in / 5s-out luminous halo around the clock.", st.worldBreathing, false);

    {
        const float fy = std::max(ry + 12.f * s, y + h - 20.f * s);
        g.text(F_MONO, 11.f * s, rx, fy, g.ellipsize(F_MONO, 11.f * s, L"NATURAL EARTH 1:50M TOPOGRAPHY  \xB7  ALL LAYERS TOGGLEABLE", rw, 0.10f), P.ink3, Align::Left, 0.10f);
    }
}

// ---------------------------------------------------------------- about
// WHAT'S NEW: edit this list when you make a new version (and change MERIDIAN_VERSION in app.h). Newest first. Give each version its release date too.
// date: the day the version came out, as "15 Nov 2026". Leave it "" (or leave it off) when you do not know it and nothing is shown.
struct Release { const char* version; const char* name; std::vector<const char*> notes; const char* date = ""; };
const std::vector<Release>& releaseNotes() {
    static const std::vector<Release> r = {
        {"3.0.5.7", "Zenith", {
            "Zenith. Introduces an interactive World Observatory Dossier card and collapsible World Feed drawer for earthquakes, storms, satellites, and sky events, paired with a comprehensive weather, location, theme-loader, screensaver, and hardening pass.",
            "World Map Interactive Observatory Dossier & Collapsible Feed Drawer (Key 5): hover or click any earthquake, tropical storm, satellite, or On This Day marker to open a floating flat-hairline Observatory Dossier card with targeting reticle — displaying earthquake severity tier, full epicenter place, origin time & age, depth classification, distance & bearing from your place, coordinates, PAGER alert, and tsunami status, alongside full storm wind/distance/alert details and orbital telemetry. Click to pin (Esc, close button, or map click dismisses). A quiet top-right summary pill expands into a 4-tab World Feed drawer (ALL, QUAKES, STORMS, EVENTS) with up to 16 global M4.5+ earthquakes, active storms, upcoming sky events, and On This Day entries, while quake pins add magnitude-tiered accents and short region callouts (e.g., M6.0 INDONESIA) and the windowed LIVE EARTH card surfaces richer live seismic, cyclone, and sky-event rows.",
            "Weather & Geolocation Accuracy: NWS now scales rain, shower, snow, and thunderstorm codes and precipitation amounts by probability of precipitation so low-chance outlooks stay dry instead of predicting rain likely; Bright Sky UTC (+00:00) timestamps bucket daily highs and lows in your local timezone (including half-hour zones like UTC+5:30); 7Timer reports true hourly mm/hr rainfall instead of dividing by 3; wttr.in now honors chanceofsnow alongside chanceofrain; removed the broken WAQI demo-token AQI call (3 clean AQI tiers: Open-Meteo, WeatherAPI, OpenWeatherMap); and IP-based geolocation skips BigDataCloud's device-GPS-only reverse-geocode endpoint.",
            "Theme Safety, Settings Preservation & Away Backup Resilience: theme packs with non-UTF-8 / ANSI file paths now record a warning cleanly instead of throwing out of fs::u8path, and the hot-reload file scanner expands from 1,000 to 16,000 entries; hand-edited invalid [places] or [events] lines in settings.ini are preserved verbatim across saves while numeric settings clamp safely on load; screensaver Away hashing checks ReadFile failures explicitly; and enabling Away from a moved or new Meridian folder while Windows still points at an older Meridian.scr preserves your original pre-Meridian screen saver backup.",
            "Runtime, Network & Installer Hardening: every WinHTTP caller now enforces an overall monotonic deadline against trickle-slow servers; the crash handler reserves emergency stack space via SetThreadStackGuarantee; storm timestamp parsing bounds sscanf field widths; file timestamp helpers guard against pre-1970 unsigned underflow; Setup uses locale-independent CompareStringOrdinal for path comparisons; and dead code & ARCHITECTURE.md service docs are cleaned up.",
        }, "2 Jan 2027"},
        {"3.0.5.6", "Perihelion", {
            "Perihelion. Delivers a targeted reliability, animation precision, and Windows DLL-loading hardening release alongside live East-to-West New Year Wave tracking.",
            "Smooth 60 FPS Animations Across All Tabs: fixed 32-bit float precision truncation on large Unix timestamps (~1.8 billion seconds, which previously froze trigonometric and scrolling animations for ~2 minutes between jumps) by wrapping animation phases in double precision via util::phase across the ASCII weather widget, ASCII banner, World map (storms, quakes, migrations, and breathing ring), LED landmark artwork, New Year countdown & Expanded Global Map, and Sky animations.",
            "Live East-to-West New Year Wave Map (New Year Tab & Expanded Global Map): automatically switches both the mini map and Expanded Global Map into a celebratory champagne-gold (IN 2027) vs. sapphire-blue (WAITING) wave mode from Dec 31 10:00 UTC through Jan 7 with twinkling LED sparks, gold-lit city pins, monotonic 1/24 to 24/24 zone counting, an inline DAY / NIGHT | 2027 WAVE toggle (W), and a pre-rollout PREVIEW WAVE sweep (V) that hides automatically once rollout begins.",
            "System32-Only DLL Loading & Delay-Loaded Imports: hardened Meridian.exe, Meridian-Setup, and Incense Focus OpenGL loading against DLL search-order planting (such as a planted DLL in Downloads beside Setup) by locking SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32) first in WinMain, enforcing System32-only loading on opengl32.dll, and delay-loading all non-KnownDLL system imports (d2d1, dwmapi, DWrite, ktmw32, WINHTTP, WINMM) through a System32-only notify hook while keeping both executables standalone single-file binaries with zero bundled DLLs.",
            "Honest Orbit Staleness, Live Crew Count, Sleep-Safe Alarms & 2028+ Holiday Notice: World tab now detects orbit elements older than 14 days, labels approximate/stale orbit age, hides drifted pass countdowns, suppresses stale ISS flyover chimes, and shows the people-in-orbit count only when the live feed succeeds; wall-clock alarms that expire more than 10 minutes late (such as after laptop sleep) now surface a calm ALARM MISSED notice instead of ringing hours late; and Settings > Holidays now clearly notes which 5 Sri Lankan lunar/festival dates are omitted in 2028+ estimates until gazetted or added in holidays.txt.",
        }, "27 Dec 2026"},
        {"3.0.5.5", "Solstice", {
            "Solstice. Brings location-based astronomical, Earth, and lunar Sky Events (including Supermoon, Micromoon, Blue Moon, and Black Moon) with multi-page Today & Sky Events pagination, calm 3-hour default polling with opt-in Live switches for Earthquakes and Storms, a streamlined GNU GPLv3 release package, and a comprehensive security, DST, clock-step, and installer hardening pass.",
            "Location-Based Sky, Lunar & Earth Events + Multi-Page Pagination (Settings > Sky Events): Sky Events now defaults to Only visible from my location = ON (filtering eclipses, meteor showers, and planetary events to your hemisphere and region while displaying where each event is visible), expands to 19 IMO annual meteor showers, adds Supermoon, Micromoon, Calendar & Seasonal Blue Moon, Black Moon (with Moon halo & chip under the Sky Dome), Venus Greatest Brilliancy, and Blood Moon labels, removes holiday/Poya suppression on upcoming lunar events, sorts upcoming events cleanly ahead of recent past ones, and paginates Today and Sky Events across unlimited < > pages (1 / N, 2 / N, ...) so high-count custom events and busy event schedules stay fully reachable. Today & World also add hemisphere-aware solstices/equinoxes (+1-day Shortest/Longest day tomorrow notices), Earth Perihelion & Aphelion, Equilux, Earliest/Latest Sunrise & Sunset, Zero Shadow Day (Lahaina Noon), Midnight Sun / Polar Night transitions, King Tide, and dynamic annual global sky days (Earth Hour, International Dark Sky Week, Astronomy Day, and NASA Observe the Moon Night).",
            "Calm 3-Hour Default Polling + Opt-In Live Switches (Settings > Weather, World): Earthquakes and Tropical Storms now check calmly every 3 hours by default when enabled, with opt-in Live switches (both OFF by default) for 60-second live seismic tracking and 30-minute live storm tracking — and zero network requests whenever the master switches are off.",
            "Streamlined Seasonal Packs & GNU GPLv3 License: Meridian is now licensed under the GNU General Public License v3.0 (GPLv3; bundled third-party font, map, audio, and simulation notices remain intact in licenses\\), and Setup / portable archives now bundle the two annual seasonal packs (Halloween and New Year) cleanly while retiring legacy GTA VI and Christmas pack files on upgrade.",
            "DST Precision, Clock-Step Alarms & World Resilience: weather parsing and daily bucketing across Open-Meteo, Bright Sky, and NWS now resolve per-sample UTC offsets across spring-forward and fall-back transitions instead of shifting by an hour; Today calculates true 23h/24h/25h civil midnights and per-instant phase dates on DST transition nights; armed wall-clock alarms re-arm cleanly on manual forward/backward clock adjustments without skipping tiny NTP ticks across the alarm second; WM_TIMECHANGE wakes Meridian immediately on system clock or timezone changes; and World tab polling now rejects truncated WinHTTP streams, schedules refreshes on monotonic ticks immune to clock jumps, and hardens its night-lights cache writes.",
            "Security & Installer Hardening: Install-ScreenSaver.bat and Remove-ScreenSaver.bat now delegate directly to native Win32 CLI handlers inside Meridian.exe (--install-screensaver / --remove-screensaver) so registry values are never expanded into cmd.exe command lines and Meridian.scr removal verifies file ownership; Setup's installer and uninstaller reject NTFS junctions and symbolic links at the install root or any ancestor folder (while keeping OneDrive cloud-file ancestors working) and revalidate targets before directory creation, moves, and deletions; and crash-restart / screen saver Configure process launches pass explicit executable paths via CreateProcessW.",
        }, "26 Dec 2026"},
        {"3.0.5.4", "Atlas", {
            "Atlas. Introduces a brand-new high-detail architectural World orbital & cartographic tab (replacing the standalone Widgets face while keeping Sky's rotating widgets panel intact) and a switchable Incense Focus blind-focus mode with GPU curl-noise smoke inside Settings > Focus.",
            "World Tab — Live Orbital & Cartographic Earth Monitor (Key 5, Settings > World): built on embedded Natural Earth 1:50m cartography (1,443 land polygons, 338 major lakes, 358 country borders, 3-tier coastal bathymetry, 6-tier interior topographic contours, and continent/ocean geography labels) with true aspect-locked responsive layouts across fullscreen, ultrawide, half-screen windowed, compact 4:3, and portrait views, bold horological typography, external longitude scale bar, and open dock puller clearance. Individually toggle 5 live satellites (ISS in +XVV attitude with unbroken edge-to-edge golden orbital track, Tiangong, Hubble, NOAA-20, and Terra via CelesTrak GP + J2 propagator with offline fallback), People in space count & next local ISS pass (plus optional ISS flyover chime), active tropical storms, compact global M4.5+ USGS seismic ripple rings, live NOAA Kp & OVATION emerald-violet aurora curtains, opt-in NASA VIIRS Black Marble night-lights backdrop, and 9 offline calm layers (smooth sunlit Day/Night terminator & night city lights, Midnight sun & polar night caps, solstice days-growing-longer note, real solar eclipse umbra shadow, night shooting stars, lunar tide strength ring, On This Day location pin, seasonal bird/whale migration trails, and a 5s-in/5s-out clock Breathing ring).",
            "Switchable Focus Tab (Focus Studio or Incense Focus) & Dedicated Settings > Focus Page (Key 6): choose either the classic Focus Studio or the new obsidian Incense Focus blind-focus mode in Settings > Focus (mutually exclusive, with your session duration synced). Incense Focus lets you pick a preset (30s – 60m) or click the time / Custom to enter any MM:SS or HH:MM:SS duration, softly dissolves the timer when lit, burns a horizontal incense stick from left to right leaving organic ash, drives 131,072 GPU curl-noise smoke particles (adapted from zlollo/realistic-webgl-smoke and ashima/webgl-noise, MIT) with strictly left-mouse drag-only wake interaction, lets you hold Space to softly peek remaining time and % burned, and finishes with a gentle synthesized meditation bell.",
        }, "20 Dec 2026"},
        {"3.0.5.3", "Beacon", {
            "Beacon. Brings a brand-new year-round architectural ASCII tab with dedicated Settings > ASCII controls and 16 live-integrated cursor-reactive ASCII weather dioramas, a remodeled New Year countdown & Expanded Global Map with 11 high-resolution LED landmark artworks, the bundled Christmas · Winter Nocturne seasonal theme pack, 16 curated 3-stop color palettes + 6 minimalist clock fonts with a visual swatch gallery in Settings > Themes, a flat Liquid Glass Live Timer widget on Sky and Quiet plus a Quiet weather card, full multi-storm display, Setup Place & Alerts onboarding with instant preloaded weather, Away Sleep or Shut down choice, authentic CC0 WEA earthquake siren, and a full installer, windowing, and parser hardening pass.",
            "Year-Round ASCII Tab & Dedicated Settings > ASCII Page (Key 7): introduces a built-in architectural Obsidian & Gold typographic ASCII clock face with interactive cursor-reactive RGB chromatic hover wake, 5 silky 60 FPS digit transitions (Sonnet default with right-to-left staggered carry ripple & glowing scan seam, Vertical Roll, Liquid Wave, Blur Dissolve, and Clean Cipher), 4 ASCII typefaces (DM Mono, Sora Medium, Sora Light, and monoline Vector SDF with embossed highlights), 3 color harmonies (Abyssal Pearl, Champagne Amber, Aurora Mint), optional ASCII sharks backdrop, a Debloat toggle to hide all three bottom tiles and center the clock, a remodeled 11-country LED landmark World Clock with switchable no-seconds Digital (5x9 micro-LED) or Analog (23x23 pixel dial) clock faces (automatically hiding the duplicate time to showcase full panoramic artwork on your own local timezone), a live-integrated 16-condition cursor-reactive ASCII Weather & AQI card (Sunny, Clear Night, Partly Cloudy, Partly Night, Overcast, Fog/Mist, Light Drizzle, Rain Showers, Heavy Rain, Sleet, Hail, Snowfall, Blizzard, Thunderstorm, Windy/Gales, and Aurora Borealis — driven directly by Meridian's live weather, AQI, wind gusts, and NOAA Kp aurora), and a live astronomical Day/Night solar terminator + Current Midnight meridian map — all configured in Settings > ASCII.",
            "Seasonal New Year Architectural ASCII Tab & Bundled Christmas Theme Pack: upgrades the seasonal New Year countdown (1 Dec – 7 Jan) with typographic ASCII numerals, interactive hover wake, ASCII sharks & schooling fish ocean (ported from stackedlol/ascii-sharks, MIT), explicit LOCAL (system time) vs. UTC (live DST-aware time of the selected map country) segmented toggle, crisp 5x9 LED + pixel-art live clock, 48-segment year progress bar, live Day/Night solar terminator + Current Midnight meridian map, an overhauled full-screen Expanded Global Map (Esc collapses) with responsive 2-row narrow/square dock, CITY TIME readout, collision-guarded UTC ruler, Day/Night/Midnight legend, 11 high-resolution LED landmark artworks, and Jan 1 fireworks; and bundles the Christmas · Winter Nocturne seasonal theme pack (1 Nov – 10 Jan) directly in Setup and portable ZIPs — featuring 12 Advent starlight nights, alpine village decorations, snowfall, aurora, and a 14-zone Santa World Tracker (selectable in Setup, /NoChristmas).",
            "16 Curated Color Palettes & 6 Minimalist Clock Fonts: expands Settings > Themes with a live visual Liquid Glass swatch gallery featuring all 11 classic sky themes plus 16 smooth 3-stop palettes with custom-tuned typography colors (7 light & glass: Serene Mist, Mint Breeze, Arctic Bloom, Aurora Blend, Matcha Latte, Rose Gold, Ivory Taupe; 9 dark & vivid: Aurora Night, Peacock, Forest Glow, Abyss, Midnight Bloom, Afterglow, Neon Tokyo, Cherry Cola, Steel Slate), paired with 6 selectable minimalist clock typefaces (Sora, Outfit, Plus Jakarta Sans, Space Grotesk, Instrument Serif, and DM Mono) plus an exclusive modern minimalist Japanese-inspired display font (Viaoda Libre) automatically applied only on Neon Tokyo — all bundled SIL OFL 1.1.",
            "Flat Liquid Glass Live Timer Widget, Quiet Weather Card & Multi-Storm Display: whenever you start a timer, run the stopwatch, or arm an alarm, a sleek flat hairline-bordered Liquid Glass info card appears on both Sky and Quiet showing strictly the active item(s) (1, 2, or all 3 side-by-side) with live remaining/elapsed time, progress rings, hover sheen, and tactile click ripples without navigating away — paired right next to a minimalist clock icon button that raises the bottom menu selector and physically glides across to the Timer tab. Quiet also gains a matching Focus-style flat Liquid Glass weather & AQI card centered beneath the date, and multiple nearby tropical storms now display every active storm name cleanly instead of collapsing to +1 MORE.",
            "Setup Place & Alerts + Instant Weather on Launch: Setup adds a dedicated Place & alerts page where you can optionally find your place (with an opt-in Windows GPS toggle), opt in to Earthquake alerts (radius + WEA siren), and opt in to Named tropical storm tracking with your chosen radius — preloading local weather and air quality during install so Meridian opens straight onto live weather with zero first-run setup.",
            "Away Sleep or Shut Down Choice: While you're away (in both Setup and Settings > Away) now lets you pick either Sleep (default) or a graceful Shut down (Windows still prompts for unsaved work) if nobody returns after your chosen away timer, plus /Shutdown and /PowerAction=sleep|shutdown script switches.",
            "Authentic Earthquake Alert Sound: replaces the melodic ringtone alarm with a real CC0 1.0 Public Domain Cell Broadcast / Wireless Emergency Alert attention tone (FCC 47 CFR 10.520 dual-tone 853 Hz + 960 Hz cadence, decoded from embedded M4A via Media Foundation with exact dual-tone fallback) and bundles its license in licenses\\QuakeAlert-CC0.txt.",
            "Bulletproof Installer ACID, Crash Recovery & Uninstall: distinguishes registry read errors from missing keys during commit convergence, persists empty V2 manifests before deleting uninstall.exe so locked-file retries never fall back to legacy deletion, journals crash-durable fallback registry undo snapshots (.meridian-reg-undo), resumes interrupted folder moves cleanly across retries, upgrades V1-manifest Meridian.scr copies safely, shrinks staging/backup prefixes for 140+ char install paths, verifies settings and Uninstall-key removal before reporting success, matches screen savers strictly by resolved path, and never deletes user-created .old/.new files.",
            "Error UI, Help Overlay, Parsers, Pollers & Smooth Windowing: Setup's Error page now shows a full wrapped scrollable details box alongside always-visible recovery advice; real urgent earthquakes render and remain dismissible on top of the Help overlay; windowed dragging and resizing now glide natively via WM_ENTERSIZEMOVE/WM_EXITSIZEMOVE with deferred GPU resize, cached sprite reuse, and auto-healed non-maximized window bounds; minimizing Meridian releases Keep the screen awake so the Windows screen saver activates reliably; wttr.in disambiguates Pacific date-line offsets (such as Samoa UTC+13); WAQI checks time.iso and time.s without fabricating fresh timestamps on undated readings; and background space-weather/earthquake pollers own shared state safely across detached teardown.",
        }, "15 Dec 2026"},
        {"3.0.5.2", "Lodestar", {
            "Lodestar. Deep adversarial reliability pass across the installer engine, Setup UI and silent CLI, real-time earthquake alerting, System GPS consent and cancellation, weather/storm parsers, and overlay input handling.",
            "Bulletproof Installer ACID & Ownership: fails closed on locked or corrupt .meridian-manifest files (never falling back to legacy mode), gates forward journal convergence strictly on STATE COMMITTING with LastInstallOpId written last inside KTM registration, preserves backups until journal cleanup succeeds, checks FAT32/exFAT/SMB directory identity, rejects Windows DOS device names and malformed MPK payloads before allocation, cleans version-retired manifest files, and safely sweeps windowless or elevated Meridian processes.",
            "Setup UI & Silent CLI Polish: adds a direct Clean up old folder action on Setup's completion page, caps and clips long space-free paths across Uninstall/Error/Done notices, supports trailing-backslash /D=\"...\\\" paths and silent exit code 5 on non-fatal warnings, cleans up deferred temp uninstallers on every exit path, and retries transient lock collisions on rapid uninstall-to-reinstall chains.",
            "Earthquake, System GPS & UI Hardening: real urgent earthquakes preempt synthetic TEST ALERT banners (which now auto-expire cleanly), earthquake dismissals and alerts flush immediately to settings.ini and survive logoff (WM_ENDSESSION), Today quake ages tick live every minute, tsunami safety bulletins stay visible even in compact mode, WinRT GPS consent keeps rendering smoothly and cancels immediately on toggle/edit/exit, and weather/AQI/storm parsers guard against NaN, huge-timestamp loops, and invalid calendar dates.",
        }, "27 Nov 2026"},
        {"3.0.5.1", "Quartz", {
            "Quartz maintenance update: unified file ownership preserving edited optional packs and independent LICENSE files with .meridian-new sidecars, two-phase file and registry commits with automatic rollback on denied registration, folder-bound uninstall.exe routing, USGS / Earthquakes Canada magnitude wording, and WinRT GPS consent generation tracking.",
        }, "26 Nov 2026"},
        {"3.0.5", "Quartz", {
            "Quartz. Precision, frosted glass, and rock-solid footing — Liquid Glass Setup wizard with cleaned-up layouts, opt-in privacy-first Earthquake Alerts with danger alarm, opt-in True System GPS toggle, middle-mouse scrolling and Liquid Glass scrollbar sliders, plus comprehensive installer, weather, and resilience hardening.",
            "Liquid Glass Setup Wizard & Layout Fixes: Meridian Setup now brings Liquid Glass specular sheen, hover bloom, gliding droplet toggle switches, expanding click ripples, and a draggable frosted glass scrollbar to every page, while fixing text clipping and overlaps across Welcome, Update, Uninstall, Make it yours, While you're away, What's new, All set, and Error.",
            "Opt-in Earthquake Alerts (Privacy-First): off by default with zero network requests until enabled in Settings > Weather. When enabled, polls USGS global seismic feeds every 60 seconds and filters 100% locally by your chosen radius (250-2000 km) and magnitude (M3.5+-M6.0+) so your coordinates never leave your PC — with toggles for an urgent danger alarm sound and full details vs. compact alert banner.",
            "Opt-in True System GPS Toggle: Settings > Place now keeps fast network IP lookup as the default while adding an optional Use system GPS (Windows Location) toggle powered by modern WinRT high-accuracy Windows Geolocation (with legacy COM fallback) — avoiding inaccurate ISP city routing without silently overwriting your place on failure.",
            "Middle-Mouse Scrolling & Liquid Glass Sliders: Settings > About > What's new and Setup's What's new now support smooth wheel inertia, direct drag on a wider Liquid Glass pill scrollbar, and middle-mouse hold-drag or click-to-toggle autoscroll with a frosted anchor reticle.",
            "Production Hardening: transactional installer journals and KTM registry commits, cross-process setup lock, safe directory-identity checks during move/uninstall, worker-owned WinHTTP lifetime safety, quantitative PM2.5-only AQI normalization, strict weather date/null validation, atomic non-destructive file saves, and deterministic release linking.",
        }, "25 Nov 2026"},
        {"3.0.0", "Aurora", {
            "Aurora. Official v3 release featuring Museum-Grade Aurora Borealis powered by live NOAA Space Weather, a remade modern 3D Fisheye Crystal Sky Dome, a 3D Planetarium Solar System Orrery, photorealistic volumetric fBm Clouds, and wet-horizon clock reflections on Quiet.",
            "Museum-Grade Aurora Borealis & Live NOAA Space Weather: three depth-layered 3D perspective serpentine aurora curtains painted with vertical magnetic-field oxygen-emerald, seafoam-teal, violet-amethyst, and rose-magenta nitrogen-fringe ray striations — shimmering live on Quiet, softly crowning the Sky dome, previewable in Settings > Quiet (AURORA), featured in Focus Studio's Ambience Orb (now 15 studio backdrops), and triggered automatically at night from NOAA SWPC's live Planetary Kp-index geomagnetic storm feed.",
            "Modern 3D Fisheye Crystal Sky Dome: remakes the Sky dome into a convex optical sapphire hemisphere with an orthogonal 3D bowed great-circle fisheye grid and foreshortened altitude parallels (15-75 deg), full 360-degree horizon-to-horizon Sun and Moon orbital arcs with luminous rise/set horizon nodes and below-horizon rim glows, a layered radiant solar sphere, cached Fresnel optical glass sheen, precision zenith reticle, and a clean double-step optical bezel.",
            "3D Planetarium Solar System Orrery: switch the Sky face cleanly between the 3D Fisheye Sky Dome and a 3D perspective-tilted heliocentric Solar System Orrery (key O or SKY | ORRERY) — featuring a cached deep-space celestial vault, 520-rock Main Asteroid Belt, icy Kuiper Belt halo, radiant coronal Sun, depth-sorted directionally sun-lit 3D spheres for Mercury through Neptune, banded Jupiter with 4 live Galilean moons, Saturn's split back/front Cassini-division rings, and Earth's tilted orbiting Moon — also available as a new Solar System widget.",
            "Photorealistic Volumetric fBm Clouds: replaces smooth oval puffs with multi-octave domain-warped fractal Brownian motion clouds with Beer-Lambert directional self-shadowing and silver-lining edge scattering — rendering authentic wispy cirrus, ragged turbulent cumulus, and sweeping nocturnal stratocumulus decks across Quiet, Overcast, and Focus Studio.",
            "Wet-Horizon Clock Reflections on Quiet: during Rain, Storm, Drizzle, Sleet, or Hail, the live Quiet clock casts a silky 34-strip wave-rippled reflection across the wet lower horizon beneath the date line — toggleable anytime in Settings > Quiet.",
        }, "24 Nov 2026"},
        {"2.9.9", "Nimbus", {
            "Nimbus. Completely remade high-end sculpted Clouds and cinematic atmospheric Fog, four brand-new artistic weather systems (Drizzle, Sleet, Hail, and Gale), the Deep-Space Cosmos theme renamed to Galaxy, and a brand-new intentional Prussian-velvet & moonlit champagne-gold Midnight theme.",
            "Galaxy & Brand-New Artistic Midnight Theme: the deep-space cosmos theme (Milky Way, emission nebulae, Andromeda, ringed Saturn, meteors, comet, and U-key UFO visitor) is now named Galaxy, while a brand-new Midnight theme brings a gallery-grade Prussian-velvet to moonlit indigo-cerulean palette, moon-pearl typography, champagne-gold & cerulean accents, frosted sapphire-crystal panels, subtle lunar airglow, and crisp zenith stars engineered to flatter every face and every weather mode.",
            "Remade Sculpted Volumetric Clouds: replaces the old uniform circle blobs with three intentional sky-altitude archetypes painted with smooth directional elliptical gradients (zero polka-dot artifacts) — feathery wind-swept cirrus wisps high overhead, asymmetric cauliflower cumulus towers with flat shadowed bases and crisp sunlit/moonlit crown rims, and sweeping coastal/storm stratocumulus decks sorted cleanly back-to-front. Harmonized across all 11 built-in themes, paired with a sculpted storm canopy and an ethereal feathered foreground cloud veil.",
            "Remade Cinematic Atmospheric Fog: transforms fog from a flat uniform haze into intentional four-tone layered valley mist with luminous contrast on both dark and light themes — a cached diffused upper-sky light bloom, three sculpted rolling mist-bank sprites with cool troughs beneath bright crests, counter-drifting thermal depth strata, slow velvety vapor tendrils, floating dew-light micro-motes, and a whisper-soft low foreground mist veil on Quiet.",
            "Four New Artistic Weather Effects — Drizzle, Sleet, Hail & Gale: Drizzle weaves a poetic, ultra-fine misty micro-rain veil with delicate ground ripples and damp low haze; Sleet blends brisk translucent ice-beaded freezing streaks with tumbling wet snowflakes and icy ground flecks; Hail sends faceted glacier-lit ice stones plunging into kinetic two-hop parabolic ground bounces with crystalline shard sparks; Gale unleashes Meridian's painterly wind language into sweeping double-curled storm ribbons, racing gust-shear mist plumes, motion-streaked spray, and swirling leaf whirlwinds.",
            "Live Weather, Sky & Focus Studio Integration: Drizzle, Sleet, Hail, and Gale trigger automatically from live WMO weather codes and gale-force wind gusts, join the Sky tab's behind-the-dome precipitation, add dedicated preview chips in Settings > Quiet, and expand the Focus Studio Ambience Orb to 14 curated studio backdrops (Off, Live, Drizzle, Rain, Storm, Hail, Sleet, Snow, Blizzard, Gale, Clouds, Fog, Midnight, and Stars) while applying the active Midnight or Galaxy sky directly behind Focus Studio.",
        }, "22 Nov 2026"},
        {"2.9.8", "Glass", {
            "Glass. Tactile Liquid Glass physics across every button, sliding segmented pills, touch-reactive Focus Studio cards, a dramatic artistic Blizzard snowstorm, and a completely remade Deep-Space Cosmos for Midnight & Stars.",
            "Liquid Glass buttons everywhere: every button across Timer (mode tabs, duration presets, Start & Reset), Focus Studio (duration presets, Start & Reset, Ambience & Theme orb), the bottom navigation dock, Sky & Widgets < / > page arrows and Month Calendar arrows, and all Settings controls (including liquid-droplet gliding toggle switches and frosted -/+ steppers) now responds with smooth spring-eased hover bloom, cursor-tracking specular glass sheen, tactile press-and-hold compression, elastic liquid-jelly rebound on release, and an expanding refractive caustic ripple from the exact point you click.",
            "Gliding segmented pills: active selection capsules on Timer (Timer / Stopwatch / Alarm and 1m–1h presets), Focus Studio (5m–1h presets), and the bottom navigation dock now glide and stretch fluidly from one button to the next instead of snapping.",
            "Touch-reactive glass cards & Sky AQI badge: the Focus Studio top-left Clock & Date card, top-right Weather & AQI card, and the Sky face Air Quality pill badge all respond to hover and click with volume-preserving liquid-glass jelly wobble, cursor-tracking glass sheen, and a dual-ring shimmering caustic ripple — purely tactile motion when touched, with zero unintended side effects.",
            "Artistic Blizzard / Harsh Snowstorm: alongside the existing calm snowfall, Meridian now renders a fierce yet deeply artistic driving snowstorm — four organic blowing-snow variants across three parallax depths, billowing whiteout squall curtains, curling frosted spindrift ribbons, racing ground snowdrifts, and fast foreground wisps that keep every digit crisp. Triggers automatically during real winter snowstorms and thundersnow, previews with a new BLIZZARD chip in Settings > Quiet, falls cleanly behind the Sky map, and joins the Focus Studio Ambience Orb.",
            "Remade Deep-Space Cosmos (Midnight & Focus Stars): a museum-grade deep-sky backdrop featuring a sculpted Milky Way with its meandering Great Dark Rift, multi-layered Orion/Carina-inspired organic emission nebula ridges, ~1,400 spectral O–M stars with 4-point optical diffraction starbursts, the Pleiades reflection cluster, a feathered logarithmic-arm Andromeda spiral galaxy with companion dwarf galaxy, an axially tilted banded Saturn with Cassini Division gap and orbiting moons, a distant backlit crescent ice-giant, 44 living scintillating jewel stars, whisper-slow galactic stardust, a breathing nebula veil, and weather-immune dual shooting-star streams & comets in Focus Studio STARS.",
            "Windowed z-order & zero idle overhead: fixed normal/fullscreen windows staying stuck above other apps when clicking away (only Keep on top / P or screen saver stays topmost, with a clear title-bar indicator when pinned). All Liquid Glass springs, ripples, toggles, and sliding pills settle cleanly back to 1 FPS idle within half a second.",
        }, "22 Nov 2026"},
        {"2.9.7", "Snowfall", {
            "Snowfall. Meditative layered snowfall, Focus Studio ambient backdrops, Daylight Saving awareness, shooting-star physics, Air Quality emblem, Golden and Blue Hour, and precision polish across every face.",
            "Calm snowfall: three soft depths of drifting snowflakes with gentle dual-sine sway, soft foreground bokeh and a subtle frosted ground glow now appear behind both the Quiet and Sky faces whenever snow is falling (plus a SNOW preview chip in Settings > Quiet).",
            "Focus tab: a brand-new dedicated Focus Studio tab (key 6) pairs an independent focus timer (default 25m Pomodoro) with a smaller live clock, live weather card, frosted focus medallion, calm breathing halo and a collapsible side Ambience & Theme orb that smoothly expands on hover (Off, Live, Rain, Snow, Clouds, Fog, Storm or Stars) — completely clutter-free at rest, clear of the main bottom dock, and leaving the classic Timer tab untouched.",
            "Daylight Saving Time: zones that observe DST now stay accurate across spring-forward and fall-back nights, display a subtle DST indicator when active, show a 48-hour clock-change notice in Today, and use per-year Windows Dynamic DST rules across 31 World Clock cities — while countries without DST stay completely untouched.",
            "Air quality, weather sources & Golden Hour: the Sky weather block displays a custom air-waves emblem and color-coded AQI badge backed by staggered multi-source AQI (Open-Meteo, WeatherAPI.com, OpenWeatherMap and WAQI); four new weather fallbacks (Bright Sky, NWS / NOAA, WeatherAPI.com and OpenWeatherMap) join hardened WinHTTP recovery (longer timeouts, request staggering and TLS 1.2 + HTTP/1.1 retry on E_ABORT 2147500036); Almanac adds exact morning and evening Golden Hour and Blue Hour spans.",
            "Living night sky, 42-constellation atlas & compass fix: the Sky map now uses natural compass East/West orientation (N up, E right, S down, W left), deepens Midnight/Night/Ember dome skies to true dark cosmos, and renders 42 accurate year-round constellations across both hemispheres with spectral star colors, trimmed filigree threads and diamond glints — visible strictly at night by default (even on dark themes), with an optional daytime toggle in Settings > Sky Map; shooting stars ignite, flare and stream across a 6-week alternating cycle.",
            "Quality of life & precision polish: fluid liquid-glass pill-to-dock hover expansion (hovering the bottom-center pill smoothly morphs it into the full navigation dock at screen refresh rate without accidental corner triggers), optional Soft hourly chime (off by default in Settings > Elements), optional Saved place local time in Settings > Place, global Celsius and km defaults, optically centered circular panel arrows, a custom vector Back button in About, and case-insensitive hidden soundtracks and jukebox controls inside Settings > About.",
        }, "21 Nov 2026"},
        {"2.9.6", "Compass", {
            "Compass. Effortless navigation through rotating panels and widget pages, neutral privacy defaults, and hidden soundtracks waiting inside About.",
            "Panel and page arrows: crisp previous and next buttons now flank the page dots on both the Sky panel and the Widgets face, with generous click targets so you never need pixel-perfect aim. They follow every theme, daylight shift, weather mood, red-night tint and theme pack automatically.",
            "Privacy and neutrality: Meridian now defaults to the Prime Meridian (Greenwich) with no personal names, hometown coordinates or local build paths in the app, source or installer.",
            "Hidden jukebox: just like classic cheat codes, Settings > About quietly listens with no text box in sight — know the right words and you can play the full unedited stereo track or the setup music right inside Meridian, compactly stored and streamed straight from memory.",
        }, "21 Nov 2026"},
        {"2.9.5", "Anchor", {
            "Anchor. A hardening pass from an independent Windows review — upgrades recover cleanly, readings always belong to the place on screen, and Settings works from the keyboard.",
            "Upgrades and uninstall: setup now unpacks and verifies every file into a staging folder first, backs up the old files before swapping, and restores them all if anything is locked. Moving to a new folder retires the old binaries cleanly, an old uninstaller can no longer erase a newer copy's Apps entry, and silent uninstall waits and reports the real exit code.",
            "Weather, air quality, storms and places: air quality caches now carry their coordinates and time so another city's AQI can never leak in; incomplete weather replies with null temperature or condition codes are rejected so backup providers take over; stale storm warnings expire after 72 hours even while offline; and two saved places with the same name stay distinct after a restart.",
            "Screen saver and privacy: screen saver mode can no longer reset its crash-restart guard after ten minutes, and an automatic first-start lookup now respects an explicit Windows Location denial instead of silently calling IP geolocation (FIND MY LOCATION still falls back when you ask for it).",
            "Settings and builds: Tab and Shift+Tab now step through Settings controls with a focus ring (Space or Enter activates), small windows such as 640x400 expand the Settings card for legibility, and dev builds write to build-dev so CI always ships the clean release binary.",
        }, "21 Nov 2026"},
        {"2.9.4", "Visitor", {
            "Visitor. A quiet way to hush the Midnight saucer, and fresh polish across the About page and setup.",
            "If you ever decide that visitors from outer space simply do not exist, someone who knows the right words to whisper right here on this page — with no text box in sight — can make the saucer and its music vanish for good, and call them back again whenever they change their mind.",
            "The About page and the setup wizard now carry the release's name, new tips while installing, and the complete version history all the way back to 1.x.",
        }, "21 Nov 2026"},
        {"2.9.3", "Flyby", {
            "Flyby. The little flying saucer in the Midnight sky now brings a tune of its own as it crosses your screen.",
            "Instead of darting past in a blink, it now takes an unhurried nine-second glide across the night — staying in view for about seven seconds, wobbling and hopping sideways along the way.",
            "As it goes, the music moves with it across your speakers: starting on the side it enters from, swelling as it passes the middle of your screen, and fading out cleanly on the far side — whether it flies left to right or right to left.",
            "Press U on the Midnight theme (Sky or Quiet face) whenever you want to summon it for a closer listen. It stays silent in screen saver mode and fades out gently if you switch themes, change faces, minimise, or when an alarm rings.",
        }, "21 Nov 2026"},
        {"2.9.2", "Clear", {
            "Clear. A thorough round of fixes and polish across the clock, the weather, the sky, theme packs and the setup.",
            "Weather and saving: long weather requests and settings lines can no longer be cut short; 7Timer snow and rain rates, Pacific time zones and Open-Meteo air quality caching are fixed; downloads now handle compression, refresh system proxies and stop at once when you close Meridian.",
            "Sky, faces and Settings: the equation of time, polar day lengths, yearly meteor showers, three-planet lineups and the Halloween countdown are tightened up; Settings steppers, multi-line notes, burn-in hover alignment, portrait and 4:3 layouts, and the Skylight dome edge all behave cleanly.",
            "Setup and stability: Direct2D resources shut down in the right order, idle redraws in Settings, Help and Setup are trimmed back, and the setup writes files safely with rollback and clean screen-saver restore.",
        }, "20 Nov 2026"},
        {"2.9.1", "Skylight", {
            "Skylight. The sky map on the Sky face now wears your theme.",
            "Before, the round sky map was only ever day blue or night blue, whatever theme you picked, which looked out of place on Sunset, Dusk, Dawn and the rest. Now every theme paints its own sky: Sunset is a warm glow of orange going up into plum, Dusk a soft violet, Dawn a rosy blue, Night a deep navy, and so on. The rim ring takes on the sky's colour too.",
            "The real time of day still counts. Late in the evening the sky deepens into the theme's night colours and the stars come out, with the constellation lines tinted to match. Dark themes keep a few faint stars even at midday.",
            "Auto is unchanged: it still follows the real Sun, from day blue through dusk and dawn to night. Weather still shows too: cloud greys a light theme's sky, fog hazes it, while the twilight and night themes keep their colour.",
            "Your own theme packs get a sky for free, made from their background colours. To choose it yourself, add \"skyTop\" and \"skyHorizon\" to the palette in theme.json (see themes\\README.txt).",
        }, "15 Nov 2026"},
        {"2.9.0", "Reveal", {
            "Reveal. Holidays for three countries, a gentler start for the screen saver, and a What's new that shows every version.",
            "Holidays by country: Sri Lanka, the United Kingdom (England and Wales, Scotland, Northern Ireland) and the United States, each as its own list. Settings has a new Holidays tab: switch on any mix, or let Meridian pick the country your place is in. A place in any other country gets no holidays.",
            "A holiday that countries share, Christmas Day for one, is shown once and marked International. Every holiday carries its country code, and a holiday that falls on a weekend shows the day off it moves to (Independence Day observed on Fri 3 Jul, Christmas Day substitute on Mon 27 Dec).",
            "The screen saver no longer pops on. It starts dark, a soft circle of light opens from the middle while the picture fades up and settles into place, in about two seconds. Starting Meridian by hand is unchanged.",
            "Settings > About > What's new now scrolls through every version, newest first: mouse wheel, arrow keys, PageUp and PageDown, or click the bar.",
            "UK and US dates follow the law's rules and match the official 2026 to 2028 calendars. holidays.txt still replaces Sri Lanka's estimates and stays Sri Lanka only.",
        }, "15 Nov 2026"},
        {"2.8.1", "Tidy", {
            "Tidy. A round of fixes from a code review, and a few things that make Meridian easier to look after. Nothing looks different.",
            "Fixes: a graphics card reset no longer leaves the window blank (it retries once a second). Holding a key no longer flips settings back and forth. A touchpad flick no longer jumps the brightness or a timer. Typing digits no longer resets a running countdown.",
            "Privacy: weather services get your position rounded to about a kilometre, and the contact line in Settings > Weather goes only to MET Norway.",
            "New: holidays.txt. Type a new government list's dates in and they replace the estimates, live, with no restart (Rotation tab, OPEN HOLIDAYS.TXT). The built-in lists still end with 2027.",
            "New: a crash now also saves a small dump file next to crash.log. settings.ini records its layout and keeps a copy of a file that came from a newer Meridian. The timer's shortest length is one second everywhere.",
            "Setup and the .bat files: C:folder is refused, Uninstall can be tried again if a file was in use, 08 and 09 minutes work, and your old screen saver comes back exactly as it was. Theme pictures may use 192 MB at most.",
        }, "13 Nov 2026"},
        {"2.8.0", "Away", {
            "Away. Meridian can turn itself on when you are away and put the PC to sleep when nobody comes back. Settings has a new tab, Away, and the setup has a new page, While you are away, with the same two switches.",
            "Turn Meridian on when I am away: after 1 to 60 minutes of not touching the PC, Meridian starts full screen as your screen saver. Any key, click or mouse move closes it.",
            "Then put the PC to sleep: if nobody comes back within another 20 to 120 minutes, Meridian closes and Windows goes to sleep. With 10 and 60, for example, the PC sleeps after 70 minutes of no use.",
            "A small timeline in both places shows how it plays out. Switching it on makes Meridian.scr next to Meridian.exe and remembers your earlier screen saver; switching it off puts that one back.",
            "Windows' own screen and sleep timers (Settings, System, Power) still apply: if one is shorter, it wins. The sleep step only runs while Meridian is the screen saver.",
            "Setup: the screen saver choice moved to its own page. New flags /SleepAfter=N and /NoSleep, and /ScreenSaver=N now takes 1 to 60. Install-ScreenSaver.bat takes 1 to 60 too.",
        }, "11 Nov 2026"},
        {"2.7.0", "Sonnet", {
            "The Sonnet Edition. Meridian now has an edition name, shown here and in the setup, the way other hand-made lines of the app have theirs.",
            "A real setup program: Meridian-Setup.exe. A dark, graphical wizard in Meridian's own style: it greets you, shows tonight's real Moon, and installs for you alone (no administrator needed).",
            "In the setup you choose the folder, shortcuts, starting with Windows, and the screen saver with its minutes. The Moon in it fills up as it installs. It shows what is new. Open it again later and it offers Update (your settings stay) or Uninstall.",
            "Uninstalling (Settings > Apps) puts your old screen saver back and asks whether to keep your settings, places and notes. Nothing else of yours is touched.",
            "Meridian itself is unchanged apart from the name: same clock, same faces, same files.",
        }, "11 Nov 2026"},
        {"2.6.1", "Sturdy", {
            "Fixes from a code review. A theme file that is nested absurdly deep, or has stray text after its end, can no longer crash Meridian; it is refused with the line to fix.",
            "Minimised, Meridian now idles instead of spinning, and a timer or alarm that goes off still gets your attention (the taskbar button flashes).",
            "The alarm is right on the night the clocks change. A date such as 31 February or a time such as 99:99 is refused instead of turning into another day.",
            "Settings text boxes have a caret: arrow keys, Shift to select, Ctrl+A / C / X / V / Z, click to place it, double-click to select all.",
            "Changing the place can no longer be overwritten by the old place's weather. Closing Meridian while it is loading weather no longer leaves it running. A note keeps its backslashes.",
            "If saving fails, Meridian tells you and tries again. The Halloween theme now comes back every year, and every date you add can be reached, four to a page.",
        }, "7 Nov 2026"},
        {"2.6.0", "Saver", {
            "Meridian can be your screen saver. Run Install-ScreenSaver.bat (in the Meridian folder) and Windows starts Meridian full screen after 5 minutes of not touching the PC. Any key, click or mouse move closes it.",
            "The screen saver shows Meridian as you left it (same tab, theme, place and weather) and never changes your settings. Other monitors go black. Meridian.exe itself works exactly as before.",
        }},
        {"2.5.1", "Steady", {
            "Built to run for months: settings and the forecast are saved so that a power cut can no longer leave a half-written file.",
            "Only one Meridian runs at a time: opening it again brings the first one to the front.",
            "If Meridian ever crashes it writes a line to crash.log (in %LOCALAPPDATA%\\Meridian) and starts itself again, up to three times in a row.",
            "The window comes back on the monitor it was on, not always the main one.",
            "If the PC's time is corrected or changed, a running countdown or stopwatch keeps its place, and the screen no longer waits for the old time to come round again.",
            "Right-click opens a small menu (face, theme, fullscreen, keep on top, settings, exit) instead of changing the theme. A long press does the same on a touch screen.",
            "New in the menu: Start with Windows, and Dim with the sun (the brightness eases down from sunset to the end of twilight and back up at dawn).",
            "On battery, Keep screen awake lets go until the charger is back. A covered window or a screen that is off no longer draws frames.",
            "The Moon is no longer shown twice on the Sky and Almanac faces. The backup weather source 7Timer no longer falls back to plain http.",
        }},
        {"2.5.0", "Midnight", {
            "New theme, Midnight: a deep night sky behind the Quiet and Sky tabs, with dim stars, the Milky Way, a ringed planet, a far galaxy, passing meteors and the odd comet. Cloud, fog and rain dim the stars.",
            "New theme, Sunlit II: a deeper azure sky over a golden horizon, with soft rays from the Sun and wisps of cloud. Sunlit stays as it was.",
            "Rain and wind are smooth now: drawn from pre-made pictures at your screen's own refresh rate (Settings > Quiet > Smooth motion). Wind has the same art style as the rain.",
            "Rain brings a few clouds, even at night, and thunderstorm lightning comes out of them. A few drops fall in front of the time. Rain also falls on the Sky tab, behind the map, so every label stays readable.",
        }},
        {"2.4.0", "Sunlit", {
            "A new daylight theme, Sunlit: a clear blue sky above a warm cream horizon, made for the sun flare. The old Day theme stays as the plain light mode. Find it in Settings > Themes.",
            "In Sunlit the Sun glows all day: it comes in from the left edge in the morning, walks across the top of the screen and sets at the right edge, softest at noon and warmest when it is low.",
            "The sun flare is now on the Sky tab as well as the Quiet tab (it stays off the Timer, Almanac and Widgets tabs). It sits behind the clock and around the dome, never over it.",
            "Theme packs can use Sunlit as their base: \"base\": \"sunlit\" in theme.json.",
        }},
        {"2.3.0", "Rain and flare", {
            "Rain on the Quiet tab is much more noticeable: longer, brighter streaks in three depths, over a wet ground.",
            "Every drop that reaches the ground splashes there: a ring that opens out, a flash, a small spout and a crown of droplets thrown up and falling back.",
            "A soft sun flare comes in from the side the Sun is on while it is low: from the left in the morning, from the right in the evening. Cloud, fog and rain take it away.",
            "Settings > Quiet has a Sun flare switch to turn it off, and a SUN FLARE preview button to see it at any hour.",
        }},
        {"2.2.1", "Stays put", {
            "The place you choose now stays after a restart. Before, a saved place you had picked (or one you typed) could jump back to the place found by Wi-Fi or your internet address, such as Colombo.",
            "The lookup that runs by itself on a brand new install can no longer replace a place you set while it was still working.",
            "weather.log now starts each run with a line saying which place is showing.",
        }},
        {"2.2.0", "Deep night", {
            "Night is now deep dark under cloud and fog: blue-black, the way it is on a clear night, no longer turning grey. The cloud and fog on the Quiet tab turn into dim shapes at night too.",
            "Dusk, Dawn and Sunset show more of their own colours when it is cloudy or foggy: the purple and the orange come out instead of fading to grey.",
            "Theme packs such as GTA VI and Halloween are no longer touched by the weather. Their colours and scenes always stay exactly the same. (A pack can still ask for the weather with \"weather\": true in its theme.json.)",
        }},
        {"2.1.0", "Find my location", {
            "Settings > Place has a FIND MY LOCATION button. It asks Windows for your real position (GPS, or nearby Wi-Fi), falls back to your internet address, and keeps the answer until you press the button again.",
            "A brand new install looks up its location once, at its first start. After that nothing looks it up by itself, so the place never wanders.",
            "The Halloween theme pack, and the plane on the GTA VI tab now flies behind the numbers.",
        }},
        {"2.0.0", "Theme packs", {
            "Themes are now modular. A theme pack is a folder in the themes folder, with its own tab, fonts, artwork and animation. Drop it in to add it, delete it to remove it.",
            "The first pack is GTA VI: a neon countdown tab to the 19 November 2026 release. It only adds its own tab, and removes itself on 20 December 2026.",
            "Fog on the Quiet tab, and the light now follows the weather on every theme: heavy cloud and storms darken it, fog flattens it.",
            "Changing the theme no longer makes the clock stutter.",
            "Settings > Weather shows when the weather and the storm reports were last fetched and which source they came from, with refresh buttons.",
            "Quiet tab: wind now blows small bright particles with trailing tails. The clouds no longer jump around while you resize the window.",
            "Almanac tab: the Moon and the text keep clear of each other when the window is resized. What is special today shows again.",
            "A version number, and this page.",
        }},
        {"1.x", "Earlier", {
            "Widgets face: world clocks, month calendar, countdown, note and more, in pages.",
            "Dawn and Sunset themes, Red night mode, burn-in shift.",
            "Quiet tab weather: clouds, wind, rain, thunder and tornado, softer and lighter.",
            "Named cyclones, typhoons and hurricanes near you, from GDACS and NASA EONET.",
            "Holidays for Sri Lanka, the UK and the US, Poya days, meteor showers, eclipses and planets lining up.",
        }},
    };
    return r;
}

// "VERSION 2.9.4  ·  VISITOR  ·  SONNET EDITION  ·  21 NOV 2026": the line under the name on the About page
static std::string versionLine() {
    std::string ver = MERIDIAN_VERSION; for (char& c : ver) c = (char)std::toupper((unsigned char)c);
    std::string cn = MERIDIAN_CODENAME; for (char& c : cn) c = (char)std::toupper((unsigned char)c);
    std::string o = std::string("VERSION ") + ver + "  \xC2\xB7  " + cn + "  \xC2\xB7  " + MERIDIAN_EDITION;
    const auto& rel = releaseNotes();
    if (!rel.empty() && rel[0].date && *rel[0].date) { std::string d = rel[0].date; for (char& c : d) c = (char)std::toupper((unsigned char)c); o += "  \xC2\xB7  " + d; }
    return o;
}

void tabAbout(UI& u, float x, float y, float w, float h) {
    App& a = u.a; Gfx& g = u.g; const Palette& P = u.P; const float s = u.s; App* ap = &a;
    if (a.aboutSub == 1) {                                                   // ---- features and what's new
        u.backButton(x, y, [ap] { ap->aboutSub = 0; ap->aboutScroll = ap->aboutScrollTarget = 0; ap->stopAboutScrollModes(); });
        g.text(F_MONO_M, 12.5f * s, x + w, u.capMid(F_MONO_M, 12.5f * s, y + 18 * s), Ws(versionLine()), P.ink3, Align::Right, 0.14f);
        const float top = y + 58 * s, lw = w * 0.42f, gap = 44 * s, rx = x + lw + gap, rw = w - lw - gap;
        u.sectionLabel(x, top, "What it does");
        float yy = top + 30 * s;
        struct F { const wchar_t* k; const wchar_t* d; };
        static const F fs[] = {
            {L"SKY", L"The live sky map with the Sun, Moon, planets, stars and eclipses, plus weather, air quality, sunrise, sunset and Today."},
            {L"QUIET", L"The big clock with the weather behind it: clouds, fog, drizzle, rain, sleet, hail, snow, blizzard, gale and storms."},
            {L"TIMER", L"Timer, stopwatch and alarm."},
            {L"ALMANAC", L"The Moon, Golden and Blue Hour, the day and the year, and what is special today."},
            {L"WORLD", L"High-detail 1:50m topographic world map with live satellites (ISS, Tiangong, Hubble, NOAA-20, Terra), storms, earthquakes, NOAA aurora, sunrise greetings, tides, migrations and breathing ring in Settings > World."},
            {L"FOCUS", L"Choose Focus Studio (medallion timer with live clock, weather and ambient backdrops) or Incense Focus (minimalist blind-focus burning stick with GPU smoke) in Settings > Focus."},
            {L"THEMES", L"Auto, Day, Sunlit, Sunlit II, Dawn, Sunset, Dusk, Night, Midnight, Galaxy and Ember, plus theme packs you drop in."},
        };
        for (const F& f : fs) {
            g.text(F_MONO_M, 12.f * s, x, yy + 13 * s, f.k, u.acc(), Align::Left, 0.14f);
            auto lines = g.wrap(F_LIGHT, 15.f * s, f.d, lw - 96 * s, 0, 4);
            for (auto& l : lines) { g.text(F_LIGHT, 15.f * s, x + 96 * s, yy + 13 * s, l, P.ink2); yy += 21 * s; }
            yy += 9 * s;
        }
        g.line(rx - gap * 0.5f, top, rx - gap * 0.5f, y + h - 10 * s, P.line, std::max(1.f, s), false);
        // What's new: wheel inertia, middle-mouse scroll/autoscroll, keyboard navigation, and a draggable Liquid Glass scrollbar slider
        u.sectionLabel(rx, top, "What's new");
        const auto& rel = releaseNotes();
        g.text(F_MONO, 11.f * s, x + w, top + 9 * s, Ws(util::fmt("%d VERSIONS  \xC2\xB7  WHEEL, MIDDLE-CLICK OR DRAG", (int)rel.size())), P.ink3, Align::Right, 0.12f);
        const float viewTop = top + 30 * s, viewBot = y + h - 6 * s, viewH = viewBot - viewTop;
        const float textW = rw - 38 * s;
        a.aboutViewX = rx - 10 * s; a.aboutViewY = viewTop; a.aboutViewW = rw + 20 * s; a.aboutViewH = viewH; a.aboutScale = s;
        static float cachedW = -1, cachedS = -1; static std::vector<std::vector<std::vector<std::wstring>>> lineCache;
        if (cachedW != textW || cachedS != s || lineCache.size() != rel.size()) {
            lineCache.assign(rel.size(), {});
            for (size_t i = 0; i < rel.size(); ++i) for (const char* n : rel[i].notes) lineCache[i].push_back(g.wrap(F_LIGHT, 15.f * s, Ws(n), textW, 0, 16));
            cachedW = textW; cachedS = s;
        }
        // Step middle-mouse autoscroll velocity smoothly when active: hold-drag tracks outside all edges symmetrically,
        // while click-to-toggle pauses cleanly whenever the pointer leaves the client area or Help is open.
        if (!a.showHelp && a.midScrollActive && a.aboutScrollMax > 0.f && (a.midScrollHold || a.mouseInside)) {
            const float dy = a.mouseY - a.midScrollOriginY;
            const float dead = 12.f * s;
            if (std::fabs(dy) > dead) {
                const float mag = (std::fabs(dy) - dead) / std::max(0.35f, s);
                const float speed = (dy > 0.f ? 1.f : -1.f) * std::min(2200.f, mag * 6.5f + mag * mag * 0.032f);
                a.aboutScrollTarget = std::max(0.f, std::min(a.aboutScrollMax, a.aboutScrollTarget + speed * (float)a.dt));
            }
        }
        a.aboutScrollTarget = std::max(0.f, std::min(a.aboutScrollMax, a.aboutScrollTarget));
        if (a.aboutScrollDrag) {
            a.aboutScroll = a.aboutScrollTarget;
        } else {
            const float k = 1.f - std::exp(-18.f * (float)std::max(0.001, std::min(0.1, a.dt)));
            a.aboutScroll += (a.aboutScrollTarget - a.aboutScroll) * k;
            if (std::fabs(a.aboutScrollTarget - a.aboutScroll) < 0.25f) a.aboutScroll = a.aboutScrollTarget;
        }
        a.aboutScroll = std::max(0.f, std::min(a.aboutScrollMax, a.aboutScroll));
        g.pushClip(rx - 10 * s, viewTop, rw + 20 * s, viewH);
        float ry = viewTop - a.aboutScroll * s;
        for (size_t i = 0; i < rel.size(); ++i) {
            const Release& r = rel[i];
            if (ry + 40 * s > viewTop && ry < viewBot) {
                const std::wstring title = Ws(std::string(r.version) + "  \xC2\xB7  " + r.name);
                g.text(F_SERIF, 28.f * s, rx, ry + 22 * s, title, P.ink);
                float hx = rx + g.textWidth(F_SERIF, 28.f * s, title) + 14 * s;
                if (r.date && *r.date) {
                    std::string d = r.date; for (char& c : d) c = (char)std::toupper((unsigned char)c);
                    const std::wstring dw = Ws(d);
                    g.text(F_MONO, 11.f * s, hx, ry + 20 * s, dw, P.ink3, Align::Left, 0.12f);
                    hx += g.textWidth(F_MONO, 11.f * s, dw, 0.12f) + 14 * s;
                }
                if (i == 0) g.text(F_MONO_M, 11.f * s, hx, ry + 20 * s, L"CURRENT", u.acc(), Align::Left, 0.14f);
            }
            ry += 36 * s;
            for (const auto& lines : lineCache[i]) {
                const float hN = (float)lines.size() * 21 * s;
                if (ry + hN > viewTop && ry < viewBot) {
                    g.fillCircle(rx + 4 * s, ry + 10 * s, 2.6f * s, u.acc());
                    for (size_t k = 0; k < lines.size(); ++k) g.text(F_LIGHT, 15.f * s, rx + 20 * s, ry + 14 * s + (float)k * 21 * s, lines[k], P.ink2);
                }
                ry += hN + 6 * s;
            }
            ry += 12 * s;
        }
        g.popClip();
        const float contentH = (ry - (viewTop - a.aboutScroll * s)) - 12 * s;
        a.aboutScrollMax = std::max(0.f, (contentH - viewH) / s);
        if (a.aboutScroll > a.aboutScrollMax) a.aboutScroll = a.aboutScrollMax;
        if (a.aboutScrollTarget > a.aboutScrollMax) a.aboutScrollTarget = a.aboutScrollMax;
        if (a.aboutScrollMax > 0) {
            // Draggable Liquid Glass scrollbar track + specular pill slider
            const float bw = 10.f * s;
            const float bx = x + w - bw;
            const float th = std::max(44.f * s, viewH * viewH / std::max(viewH, contentH));
            const float ty = viewTop + (viewH - th) * (a.aboutScroll / std::max(1.f, a.aboutScrollMax));
            a.aboutBarX = bx; a.aboutBarY = viewTop; a.aboutBarW = bw; a.aboutBarH = viewH;
            a.aboutThumbY = ty; a.aboutThumbH = th;
            const bool trackHv = u.over(bx - 10 * s, viewTop, bw + 20 * s, viewH) || a.aboutScrollDrag;
            const bool thumbHv = u.over(bx - 10 * s, ty - 4 * s, bw + 20 * s, th + 8 * s) || a.aboutScrollDrag;
            // Frosted glass track groove
            g.fillRoundRect(bx, viewTop, bw, viewH, bw * 0.5f, mulA(P.ink, trackHv ? 0.11f : 0.06f));
            g.strokeRoundRect(bx + 0.5f, viewTop + 0.5f, std::max(1.f, bw - 1.f), std::max(1.f, viewH - 1.f), bw * 0.5f, mulA(P.line, trackHv ? 0.95f : 0.55f), std::max(1.f, s));
            // Liquid Glass pill thumb with hover lift, specular glint, and drag glow
            const uint64_t sbKey = settingsGlassKey(a.settingsTab, "scroll", "about_thumb");
            const float pad = 1.5f * s;
            const float tx = bx + pad, tw = std::max(4.f, bw - 2.f * pad);
            const glassfx::Pose gp = a.glass.pose(sbKey, tx, ty, tw, th, tw * 0.5f, s, thumbHv, false);
            if (thumbHv || a.aboutScrollDrag) {
                g.glowEllipse(gp.x + gp.w * 0.5f, gp.y + gp.h * 0.5f, gp.w * 2.2f, gp.h * 0.58f, u.acc(), a.aboutScrollDrag ? 0.28f : 0.15f);
            }
            const Color thumbFill = a.aboutScrollDrag
                ? withA(u.acc(), 0.92f)
                : lerp(mulA(P.ink, P.dark ? 0.36f : 0.30f), withA(u.acc(), 0.80f), gp.hoverT);
            g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, thumbFill);
            g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, std::max(1.f, gp.w - 1.f), std::max(1.f, gp.h - 1.f), std::max(0.5f, gp.r - 0.5f),
                              lerp(withA(Color{1, 1, 1, 1}, P.dark ? 0.32f : 0.55f), withA(u.acc(), 0.95f), a.aboutScrollDrag ? 1.f : gp.hoverT), std::max(1.f, s));
            drawGlassEffects(u.c, sbKey, gp, a.aboutScrollDrag, false);
            // Crisp specular droplet sheen along upper-left edge of the glass slider
            g.glowEllipse(gp.x + gp.w * 0.36f, gp.y + std::min(gp.h * 0.28f, 16.f * s), gp.w * 0.36f, std::min(gp.h * 0.22f, 12.f * s),
                          Color{1, 1, 1, P.dark ? 0.42f : 0.65f}, 0.85f);
            // Click-to-jump fallback (WM_LBUTTONDOWN also starts live thumb drag directly)
            const float vt = viewTop, vh = viewH, tt = th;
            u.act(bx - 10 * s, viewTop, bw + 20 * s, viewH, [ap, vt, vh, tt] {
                if (ap->settingsActFromKey) {
                    ap->aboutScrollTarget = (ap->aboutScrollTarget >= ap->aboutScrollMax - 1.f)
                        ? 0.f
                        : std::min(ap->aboutScrollMax, ap->aboutScrollTarget + 360.f);
                    return;
                }
                const float f = std::max(0.f, std::min(1.f, (ap->mouseY - vt - tt * 0.5f) / std::max(1.f, vh - tt)));
                ap->aboutScroll = ap->aboutScrollTarget = f * ap->aboutScrollMax;
            }, sbKey);
        } else {
            a.aboutBarW = a.aboutBarH = 0;
        }
        // Frosted Liquid Glass middle-mouse autoscroll anchor reticle
        if (!a.showHelp && a.midScrollActive) {
            const float ox = a.midScrollOriginX, oy = a.midScrollOriginY, rad = 18.f * s;
            g.glow(ox, oy, rad * 1.9f, u.acc(), 0.24f);
            g.fillCircle(ox, oy, rad, withA(P.plate, P.dark ? 0.90f : 0.94f));
            g.fillCircle(ox, oy, rad, withA(u.acc(), 0.14f));
            g.strokeCircle(ox, oy, rad, withA(u.acc(), 0.82f), std::max(1.2f, 1.4f * s));
            g.fillCircle(ox, oy, 2.6f * s, u.acc());
            const Color chev = P.ink;
            const float sw = std::max(1.2f, 1.5f * s);
            g.polyline({{ox - 4.5f * s, oy - 7.f * s}, {ox, oy - 11.5f * s}, {ox + 4.5f * s, oy - 7.f * s}}, false, chev, sw, true);
            g.polyline({{ox - 4.5f * s, oy + 7.f * s}, {ox, oy + 11.5f * s}, {ox + 4.5f * s, oy + 7.f * s}}, false, chev, sw, true);
        }
        return;
    }
    g.text(F_SERIF_I, 56.f * s, x, y + 50 * s, L"Meridian", P.ink);
    const float merW = g.textWidth(F_SERIF_I, 56.f * s, L"Meridian") + 18 * s;
    g.text(F_MONO_M, 13.f * s, x + merW, y + 48 * s, g.ellipsize(F_MONO_M, 13.f * s, Ws(versionLine()), std::max(80.f * s, w - merW), 0.14f), u.acc(), Align::Left, 0.14f);
    g.text(F_LIGHT, 18.f * s, x, y + 82 * s, L"An always-on clock with the sky, the Moon, the weather and what is special today.", P.ink2);
    g.text(F_MONO, 11.5f * s, x, y + 106 * s, L"MERIDIAN  \xB7  SONNET EDITION  \xB7  GNU GPLv3", P.ink3, Align::Left, 0.12f);
    float yy = y + 120 * s;
    float bx = x;
    bx += u.buttonAuto(bx, yy, L"ABOUT FEATURES  \xB7  WHAT'S NEW", [ap] { ap->aboutSub = 1; ap->aboutScroll = ap->aboutScrollTarget = 0; ap->stopAboutScrollModes(); }, true) + 10 * s;
    bx += u.buttonAuto(bx, yy, L"OPEN SETTINGS.INI", [ap] { ap->cmd(CMD_OPEN_INI); }) + 10 * s;
    u.buttonAuto(bx, yy, L"OPEN WEATHER LOG", [ap] { ap->cmd(CMD_OPEN_LOG); });
    yy += 64 * s;
    u.divider(x, yy, w); yy += 24 * s;
    struct K { const wchar_t* k; const wchar_t* d; };
    static const K ks[] = {
        {L"Comma", L"Open and close these settings"}, {L"?", L"Every keyboard shortcut"}, {L"1  2  3  4  5  6", L"Sky, Quiet, Timer, Almanac, World, Focus (then ASCII & theme packs)"},
        {L"T", L"Cycle the theme"}, {L"F", L"Fullscreen"}, {L"G", L"Open settings.ini for your places and dates"},
    };
    for (const K& k : ks) {
        g.text(F_MONO_M, 15.f * s, x, yy + 12 * s, k.k, P.accent, Align::Left, 0.08f);
        g.text(F_LIGHT, 18.f * s, x + 190 * s, yy + 12 * s, k.d, P.ink);
        yy += 38 * s;
    }
    yy += 12 * s;
    u.divider(x, yy, w); yy += 26 * s;
    auto lines = g.wrap(F_LIGHT, 15.5f * s, L"The Sun, Moon, planets, eclipses and meteor showers are worked out on this PC. Weather uses up to eight sources (Open-Meteo, MET Norway, wttr.in, 7Timer, NWS, WeatherAPI, OpenWeatherMap and Bright Sky), plus optional NOAA space weather & OVATION aurora, CelesTrak orbits, GDACS/EONET storms, USGS earthquakes and opt-in NASA GIBS imagery (1:50m map via Natural Earth, Public Domain). Everything you change here is saved automatically to settings.ini.", w, 0, 6);
    for (auto& l : lines) { g.text(F_LIGHT, 15.5f * s, x, yy + 12 * s, l, P.ink3); yy += 23 * s; }
    (void)h;
}

// ---- Away: Meridian on when the PC is not used (Windows' screen saver), then the PC to sleep (see saver.h). What Windows has is read again about
// once a second, because it can be changed in Windows as well; every click here is written straight away.
struct AwayView {
    saver::Away cur;
    bool have = false, sleepOn = false;
    int lastSleep = 60;                                           // what comes back when the sleep switch is turned on again
    std::chrono::steady_clock::time_point readAt;
} gAway;

int awayStep(int m, int dir) {                                    // 1 to 60 minutes: single steps up to 10, then fives
    if (dir > 0) return std::min(saver::kAwayMaxMinutes, m < 10 ? m + 1 : (m / 5 + 1) * 5);
    return std::max(saver::kAwayMinMinutes, m <= 10 ? m - 1 : ((m - 1) / 5) * 5);
}
int sleepStep(int m, int dir) {                                   // 20 to 120 minutes, in fives
    if (dir > 0) return std::min(saver::kSleepMaxMinutes, (m / 5 + 1) * 5);
    return std::max(saver::kSleepMinMinutes, ((m - 1) / 5) * 5);
}

void tabAway(UI& u, float x, float y, float w, float h) {
    App& a = u.a; Gfx& g = u.g; const Palette& P = u.P; const float s = u.s; App* ap = &a;
    AwayView& v = gAway;
    const auto now = std::chrono::steady_clock::now();
    if (!v.have || now - v.readAt > std::chrono::milliseconds(1000)) {
        v.cur = saver::readAway(); v.have = true; v.readAt = now;
        if (v.cur.sleepMinutes > 0) v.lastSleep = v.cur.sleepMinutes;
    }
    v.sleepOn = v.cur.sleepMinutes > 0;
    const float lw = w * 0.5f, gap = 48 * s, rx = x + lw + gap, rw = w - lw - gap;
    float yy = y;

    u.sectionLabel(x, yy, "Turn Meridian on"); yy += 28 * s;
    yy += u.toggle(x, yy, lw, "Turn Meridian on when I am away", "It becomes your screen saver. Any key or click closes it.", v.cur.on, [ap] {
        std::wstring problem;
        if (!saver::setAway(gAway.cur.on, gAway.cur.minutes, &problem)) { gAway.cur.on = !gAway.cur.on; ap->setToast(problem, 6.0); }
        gAway.readAt = std::chrono::steady_clock::now();
    });
    if (v.cur.on) {
        yy += u.stepper(x, yy, lw, "After no use for", fmt("%d min", v.cur.minutes),
                        [ap] { gAway.cur.minutes = awayStep(gAway.cur.minutes, -1); saver::setAwayMinutes(gAway.cur.minutes); gAway.readAt = std::chrono::steady_clock::now(); },
                        [ap] { gAway.cur.minutes = awayStep(gAway.cur.minutes, +1); saver::setAwayMinutes(gAway.cur.minutes); gAway.readAt = std::chrono::steady_clock::now(); });
        yy += u.toggleFn(x, yy, lw, "Let Windows sleep timers override",
                         "Off by default — Meridian keeps the PC awake while showing.",
                         !a.st.saverKeepAwake, [ap] { ap->st.saverKeepAwake = !ap->st.saverKeepAwake; ap->cmd(CMD_SAVE_NOW); });
    }
    yy += 14 * s;
    const bool shut = (v.cur.idleAction == saver::IdleAction::Shutdown);
    u.sectionLabel(x, yy, "Then sleep or shut down"); yy += 28 * s;
    if (v.cur.on) {
        yy += u.toggle(x, yy, lw, "Sleep or shut down afterwards",
                       shut ? "Meridian closes and the PC shuts down if nobody is back." : "Meridian closes and the PC sleeps if nobody is back.",
                       v.sleepOn, [ap] {
            const int wantMin = gAway.sleepOn ? gAway.lastSleep : 0;
            if (!saver::setIdlePolicy(wantMin, gAway.cur.idleAction)) {
                gAway.cur = saver::readAway();
                ap->setToast(L"Windows rejected saving the idle power setting.", 5.0);
            } else {
                gAway.cur.sleepMinutes = wantMin;
            }
            gAway.readAt = std::chrono::steady_clock::now();
        });
        if (v.sleepOn) {
            // Action selector: Sleep (default) or Shut down
            const float rowH = 48 * s, mid = yy + rowH * 0.5f;
            g.text(F_LIGHT, 19.5f * s, x, u.capMid(F_LIGHT, 19.5f * s, mid), L"Action", P.ink);
            const std::vector<std::wstring> acts = {L"SLEEP", L"SHUT DOWN"};
            const float segPad = 12 * s, segFs = 12.5f * s;
            float segW = 0;
            for (const auto& t : acts) segW += g.textWidth(F_MONO_M, segFs, t, 0.1f) + 2 * segPad;
            u.segmented(x + lw - segW, yy + 5 * s, acts, shut ? 1 : 0, [ap](int idx) {
                const saver::IdleAction nextAct = (idx == 1) ? saver::IdleAction::Shutdown : saver::IdleAction::Sleep;
                if (!saver::setIdlePolicy(gAway.cur.sleepMinutes, nextAct)) {
                    gAway.cur = saver::readAway();
                    ap->setToast(L"Windows rejected saving the idle power action.", 5.0);
                } else {
                    gAway.cur.idleAction = nextAct;
                }
                gAway.readAt = std::chrono::steady_clock::now();
            });
            yy += rowH;
            yy += u.stepper(x, yy, lw, "After another", fmt("%d min", v.cur.sleepMinutes),
                            [ap] {
                                const int nextMin = sleepStep(gAway.cur.sleepMinutes, -1);
                                if (!saver::setIdlePolicy(nextMin, gAway.cur.idleAction)) {
                                    gAway.cur = saver::readAway();
                                    ap->setToast(L"Windows rejected saving the idle timer.", 5.0);
                                } else {
                                    gAway.cur.sleepMinutes = gAway.lastSleep = nextMin;
                                }
                                gAway.readAt = std::chrono::steady_clock::now();
                            },
                            [ap] {
                                const int nextMin = sleepStep(gAway.cur.sleepMinutes, +1);
                                if (!saver::setIdlePolicy(nextMin, gAway.cur.idleAction)) {
                                    gAway.cur = saver::readAway();
                                    ap->setToast(L"Windows rejected saving the idle timer.", 5.0);
                                } else {
                                    gAway.cur.sleepMinutes = gAway.lastSleep = nextMin;
                                }
                                gAway.readAt = std::chrono::steady_clock::now();
                            });
        }
    } else {
        auto lines = g.wrap(F_LIGHT, 15.f * s, L"Switch Meridian on above first: the PC can only sleep or shut down while Meridian is the screen saver.", lw, 0, 3);
        for (auto& l : lines) { g.text(F_LIGHT, 15.f * s, x, yy + 14 * s, l, P.ink3); yy += 22 * s; }
    }

    // the right side: the same thing as a timeline, and in words
    g.line(rx - gap * 0.5f, y, rx - gap * 0.5f, y + h - 10 * s, P.line, std::max(1.f, s), false);
    float ry = y;
    u.sectionLabel(rx, ry, "How it plays out"); ry += 34 * s;
    const int m1 = v.cur.minutes, m2 = v.cur.sleepMinutes;
    const bool saverOn = v.cur.on, sleepOn = saverOn && m2 > 0;
    {
        const float by = ry + 44 * s, bh = 12 * s, bx = rx, bw = rw;
        g.fillRoundRect(bx, by, bw, bh, bh * 0.5f, mulA(P.ink, 0.10f));
        if (saverOn) {
            const float x1 = bx + bw * (float)m1 / (float)(m1 + (sleepOn ? m2 : std::max(m1, 20)));
            g.fillRoundRect(x1, by, bx + bw - x1, bh, bh * 0.5f, withA(u.acc(), sleepOn ? 0.85f : 0.40f));
            g.fillCircle(x1, by + bh * 0.5f, 8 * s, u.acc());
            const std::wstring on = Ws(fmt("MERIDIAN ON  \xC2\xB7  %d MIN", m1));
            const float tw = g.textWidth(F_MONO_M, 12.f * s, on, 0.12f);
            g.text(F_MONO_M, 12.f * s, std::max(bx, std::min(bx + bw - tw, x1 - tw * 0.5f)), by - 16 * s, on, P.ink, Align::Left, 0.12f);
            if (sleepOn) {
                g.fillCircle(bx + bw - bh * 0.5f, by + bh * 0.5f, 8 * s, P.ink2);
                g.text(F_MONO_M, 12.f * s, bx + bw, by + bh + 28 * s,
                       Ws(fmt(shut ? "PC SHUTS DOWN  \xC2\xB7  %d MIN IN ALL" : "PC SLEEPS  \xC2\xB7  %d MIN IN ALL", m1 + m2)),
                       P.ink2, Align::Right, 0.12f);
            }
        }
        g.text(F_MONO, 11.5f * s, bx, by + bh + 28 * s, L"NO ONE AT THE PC", P.ink3, Align::Left, 0.12f);
        ry = by + bh + 52 * s;
    }
    {
        std::wstring t;
        if (!saverOn) t = L"Meridian stays an ordinary window. Switch on the first option and Windows starts Meridian full screen once the PC has not been used for the time you choose.";
        else if (!sleepOn) t = Ws(fmt("After %d minute%s without touching the PC, Meridian takes over the screen. Any key, click or mouse move gives it back. %s",
                                      m1, m1 == 1 ? "" : "s",
                                      a.st.saverKeepAwake ? "Meridian keeps the display and PC awake until you return." : "The PC stays awake until Windows' own power settings say otherwise."));
        else if (shut) t = Ws(fmt("After %d minute%s without touching the PC, Meridian takes over the screen. If nobody comes back within another %d minutes (%d in all), Meridian closes and the PC shuts down (Windows still prompts for unsaved work).", m1, m1 == 1 ? "" : "s", m2, m1 + m2));
        else t = Ws(fmt("After %d minute%s without touching the PC, Meridian takes over the screen. If nobody comes back within another %d minutes (%d in all), Meridian closes and the PC goes to sleep.", m1, m1 == 1 ? "" : "s", m2, m1 + m2));
        auto lines = g.wrap(F_LIGHT, 16.f * s, t, rw, 0, 6);
        for (auto& l : lines) { g.text(F_LIGHT, 16.f * s, rx, ry + 14 * s, l, P.ink2); ry += 24 * s; }
        ry += 10 * s;
        const wchar_t* noteText = a.st.saverKeepAwake
            ? (sleepOn
                ? L"By default, Meridian keeps the display and PC awake while on screen until your timer finishes. Turn on 'Let Windows sleep timers override' on the left if you want shorter Windows sleep timers to cut in first. Meridian keeps a copy called Meridian.scr next to Meridian.exe."
                : L"By default, Meridian keeps the display and PC awake while on screen until you return. Turn on 'Let Windows sleep timers override' on the left if you want Windows' own display or sleep timers to take over instead. Meridian keeps a copy called Meridian.scr next to Meridian.exe.")
            : L"Opt-in override active: Windows' own screen and sleep timers (Settings > System > Power) take priority if one is shorter. Meridian keeps a copy of itself called Meridian.scr next to Meridian.exe, because Windows only starts files with that name.";
        auto note = g.wrap(F_LIGHT, 14.f * s, noteText, rw, 0, 5);
        for (auto& l : note) { g.text(F_LIGHT, 14.f * s, rx, ry + 12 * s, l, P.ink3); ry += 20 * s; }
        ry += 14 * s;
        u.buttonAuto(rx, ry, L"WINDOWS SCREEN SAVER SETTINGS", [] { ShellExecuteW(nullptr, L"open", L"control.exe", L"desk.cpl,,1", nullptr, SW_SHOWNORMAL); });
    }
}

} // namespace

// ---------------------------------------------------------------- the panel
bool App::inAboutTab() const {
    return showSettings && !showHelp && settingsTab == NTABS - 1;
}

void App::settingsWheel(int delta) {
    if (showHelp || settingsTab != NTABS - 1 || aboutSub != 1) return;
    aboutScrollTarget = std::max(0.f, std::min(aboutScrollMax, aboutScrollTarget - (float)delta / 120.f * 92.f));      // smooth inertia target
}

bool App::settingsKey(unsigned vk, bool shift) {
    if (vk == 0x09) {                                         // Tab / Shift+Tab: traverse strictly within Settings modal interactive controls
        const int n = (int)settingsFocusList.size();
        if (n <= 0) { settingsFocus = -1; settingsFocusKey.clear(); return true; }
        int curPos = -1;
        if (!settingsFocusKey.empty()) {
            for (int i = 0; i < n; ++i) {
                if (settingsFocusList[(size_t)i].second == settingsFocusKey) { curPos = i; break; }
            }
        }
        if (curPos < 0 && settingsFocus >= 0) {
            for (int i = 0; i < n; ++i) {
                if (settingsFocusList[(size_t)i].first == settingsFocus) { curPos = i; break; }
            }
        }
        int nextPos = (curPos < 0) ? (shift ? n - 1 : 0) : (((curPos + (shift ? -1 : 1)) % n) + n) % n;
        settingsFocus = settingsFocusList[(size_t)nextPos].first;
        settingsFocusKey = settingsFocusList[(size_t)nextPos].second;
        return true;
    }
    if (vk == 0x0D || vk == 0x20) {
        // Resolve strictly against Settings modal controls so Enter/Space can never activate the face behind Settings or the dismissal backdrop.
        int actIdx = -1;
        if (!settingsFocusKey.empty()) {
            for (const auto& it : settingsFocusList) {
                if (it.second == settingsFocusKey) { actIdx = it.first; break; }
            }
        }
        if (actIdx < 0 && settingsFocus >= settingsFocusStart && settingsFocus < settingsFocusEnd) actIdx = settingsFocus;
        if (actIdx >= settingsFocusStart && actIdx < settingsFocusEnd && actIdx < (int)actions.size()) {
            settingsFocus = actIdx;
            std::function<void()> fn = actions[(size_t)actIdx];
            if (fn) {
                struct KeyActGuard { App& app; KeyActGuard(App& a) : app(a) { app.settingsActFromKey = true; app.dblClick = false; } ~KeyActGuard() { app.settingsActFromKey = false; } } guard(*this);
                fn();
            }
            return true;
        }
    }
    if (settingsTab != NTABS - 1 || aboutSub != 1) return false;
    float v = aboutScrollTarget;
    switch (vk) {
        case 0x26: v -= 68; break;                    // up
        case 0x28: v += 68; break;                    // down
        case 0x21: v -= 360; break;                   // page up
        case 0x22: v += 360; break;                   // page down
        case 0x24: v = 0; break;                      // home
        case 0x23: v = aboutScrollMax; break;         // end
        default: return false;
    }
    aboutScrollTarget = std::max(0.f, std::min(aboutScrollMax, v));
    return true;
}

void App::renderSettings(Gfx& g, int w, int h) {
    const float W = (float)w, H = (float)h;
    // Restore crisp 2.9.3 proportional card sizing (at 640x400: ~459x315 leaving breathing room around Settings to see the sky)
    const float s = layoutScale(w, h);
    Ctx c{g, *this, pal, W, H, s};
    UI u(c);
    const Palette& P = pal;
    dockT = 0; dockTarget = 0;
    if (settingsTab < 0 || settingsTab >= NTABS) settingsTab = 0;

    // scrim; a click outside the card closes the panel (NEVER added to keyboard focus traversal)
    g.fillRect(0, 0, W, H, withA(P.plate, 0.84f));
    addAction(0, 0, W, H, [this] { showSettings = false; textTarget = nullptr; settingsFocus = -1; settingsFocusKey.clear(); stopAboutScrollModes(); glass.cancelHold(); cmd(CMD_SAVE); }, 0);
    const float cw = std::min(W - 40.f * s, 1240.f * s), ch = std::min(H - 40.f * s, 850.f * s);
    const float cx = (W - cw) * 0.5f, cy = (H - ch) * 0.5f;
    addAction(cx, cy, cw, ch, [this] { textTarget = nullptr; }, 0);       // card backdrop absorbs clicks; NOT keyboard-focusable
    g.fillRoundRect(cx, cy + 6 * s, cw, ch, 34 * s, Color{0, 0, 0, 0.22f});
    g.fillRoundRect(cx, cy, cw, ch, 34 * s, withA(P.plate, 0.985f));
    g.fillRoundRect(cx, cy, cw, ch, 34 * s, mulA(P.ink, 0.025f));
    g.strokeRoundRect(cx + 0.5f, cy + 0.5f, cw - 1, ch - 1, 34 * s, P.line, std::max(1.f, s));

    // Start recording strictly modal interactive controls AFTER the underlying face + scrim + card backdrop!
    settingsFocusList.clear();
    settingsFocusStart = (int)actions.size();

    // sidebar
    const float sw = 232.f * s;
    const float sideFs = 13.5f * s;
    g.text(F_SERIF_I, 46.f * s, cx + 38 * s, cy + 78 * s, L"Settings", P.ink);
    g.line(cx + sw, cy + 34 * s, cx + sw, cy + ch - 34 * s, P.line, std::max(1.f, s), false);
    float ty = cy + 122 * s;
    for (int i = 0; i < NTABS; ++i) {
        const float th = 39 * s;
        const bool cur = i == settingsTab;
        const float tx = cx + 22 * s, tw = sw - 44 * s;
        const bool hv = u.over(tx, ty, tw, th);
        const uint64_t gkey = settingsGlassKey(-1, "tab", TAB_NAMES[i], (uint64_t)i + 1);
        const glassfx::Pose gp = glass.pose(gkey, tx, ty, tw, th, th * 0.5f, s, hv, false);
        if (cur) {
            g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, withA(u.acc(), 0.16f + 0.05f * gp.hoverT));
            g.fillRoundRect(gp.x, gp.y + gp.h * 0.5f - 9 * s, 3.5f * s, 18 * s, 2 * s, u.acc());
        } else if (gp.hoverT > 0.01f) {
            g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, mulA(P.ink, 0.06f * gp.hoverT));
        }
        drawGlassEffects(c, gkey, gp, false, false);
        g.text(F_MONO_M, sideFs, cx + 46.f * s + (gp.x - tx) * 0.25f, u.capMid(F_MONO_M, sideFs, gp.y + gp.h * 0.5f), Ws(TAB_NAMES[i]), cur ? P.ink : lerp(P.ink2, P.ink, gp.hoverT), Align::Left, 0.10f);
        const int tabActIdx = (int)actions.size();
        addAction(tx, ty, tw, th, [this, i] { settingsTab = i; textTarget = nullptr; edInit = false; aboutSub = 0; aboutScroll = aboutScrollTarget = 0; stopAboutScrollModes(); }, gkey);
        settingsFocusList.push_back({tabActIdx, std::string("tab:") + TAB_NAMES[i]});
        ty += th + 2 * s;
    }
    const float footX = cx + 46.f * s;
    const float footFs = 11.5f * s;
    g.text(F_MONO, footFs, footX, cy + ch - 40 * s, g.ellipsize(F_MONO, footFs, L"ESC OR COMMA TO CLOSE", std::max(20.f, cx + sw - footX - 8.f * s), 0.14f), P.ink3, Align::Left, 0.14f);

    // content
    const float x0 = cx + sw + 44 * s, cwid = cw - sw - 44 * s - 40 * s;
    g.text(F_SERIF, 40.f * s, x0, cy + 74 * s, Ws(TAB_TITLES[settingsTab]), P.ink);
    g.text(F_LIGHT, 17.f * s, x0, cy + 106 * s, Ws(TAB_SUB[settingsTab]), P.ink3);
    const int doneActIdx = (int)actions.size();
    u.button(cx + cw - 40 * s - 96 * s, cy + 44 * s, 96 * s, 40 * s, L"DONE", [this] { showSettings = false; textTarget = nullptr; settingsFocus = -1; settingsFocusKey.clear(); stopAboutScrollModes(); glass.cancelHold(); cmd(CMD_SAVE); }, true, settingsGlassKey(-1, "btn", "DONE"));
    settingsFocusList.push_back({doneActIdx, "btn:DONE"});
    const int tabBodyStart = (int)actions.size();
    const float y0 = cy + 144 * s, hh = ch - 144 * s - 30 * s;
    g.pushClip(x0 - 16 * s, y0 - 6 * s, cwid + 32 * s, hh + 12 * s);
    switch (settingsTab) {
        case 0: tabWidgets(u, x0, y0, cwid, hh); break;
        case 1: tabElements(u, x0, y0, cwid, hh); break;
        case 2: tabThemes(u, x0, y0, cwid, hh); break;
        case 3: tabPanel(u, x0, y0, cwid, hh); break;
        case 4: tabSkyMap(u, x0, y0, cwid, hh); break;
        case 5: tabQuiet(u, x0, y0, cwid, hh); break;
        case 6: tabSky(u, x0, y0, cwid, hh); break;
        case 7: tabWeather(u, x0, y0, cwid, hh); break;
        case 8: tabPlace(u, x0, y0, cwid, hh); break;
        case 9: tabHolidays(u, x0, y0, cwid, hh); break;
        case 10: tabAway(u, x0, y0, cwid, hh); break;
        case 11: tabAscii(u, x0, y0, cwid, hh); break;
        case 12: tabFocus(u, x0, y0, cwid, hh); break;
        case 13: tabWorld(u, x0, y0, cwid, hh); break;
        default: tabAbout(u, x0, y0, cwid, hh); break;
    }
    g.popClip();
    settingsFocusEnd = (int)actions.size();
    for (int idx = tabBodyStart; idx < settingsFocusEnd; ++idx) {
        settingsFocusList.push_back({idx, fmt("tab%d:ctrl:%d", settingsTab, idx - tabBodyStart)});
    }
    // Re-sync settingsFocus from stable named key so focus stays pinned on the same control across redraws & carousel changes!
    if (!settingsFocusKey.empty()) {
        int resolved = -1;
        for (const auto& it : settingsFocusList) {
            if (it.second == settingsFocusKey) { resolved = it.first; break; }
        }
        settingsFocus = resolved;
        if (resolved < 0) settingsFocusKey.clear();
    } else if (settingsFocus >= 0 && (settingsFocus < settingsFocusStart || settingsFocus >= settingsFocusEnd)) {
        settingsFocus = -1;
    }
    if (settingsFocus >= settingsFocusStart && settingsFocus < settingsFocusEnd) {
        const int wantId = HIT_ACTION0 + settingsFocus;
        for (const auto& hr : hits) {
            if (hr.id == wantId && hr.w > 2.f && hr.h > 2.f) {
                const float r = std::min(16.f * s, std::min(hr.w, hr.h) * 0.5f);
                g.strokeRoundRect(hr.x - 2.f, hr.y - 2.f, hr.w + 4.f, hr.h + 4.f, r, withA(u.acc(), 0.92f), std::max(1.5f, 2.f * s));
                break;
            }
        }
    }
}

} // namespace app
