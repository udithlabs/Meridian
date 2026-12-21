// Meridian Setup (Sonnet Edition): the graphical installer / uninstaller.
// One 64-bit program, drawn with the same Direct2D / DirectWrite code and fonts as Meridian itself, carrying its files inside.
// Pages: Welcome -> (Make it yours) -> While you're away (Meridian on after no use, then sleep) -> (What's new) -> Setting the sky (progress, with a Moon that fills up) -> All set.
// When Meridian is already installed, Welcome offers Update and Uninstall (Uninstall switches to the "Remove Meridian?" page; Cancel comes back).
// The Windows work (files, shortcuts, registry, undo) is in install.cpp; this file is only the window.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <map>
#include <algorithm>
#include "../src/gfx.h"
#include "../src/astro.h"
#include "../src/locate.h"
#include "../src/weather.h"
#include "../src/moonsprite.h"
#include "../src/glassfx.h"
#include "install.h"
#include "pathcheck.h"
#include "song.h"

using gfx::Color; using gfx::rgb; using gfx::Align;
using gfx::F_DISPLAY; using gfx::F_LIGHT; using gfx::F_MEDIUM; using gfx::F_SERIF; using gfx::F_SERIF_I; using gfx::F_MONO; using gfx::F_MONO_M;

static const wchar_t* VERSION_W  = L"3.0.5.4";
static const wchar_t* CODENAME_W = L"Atlas";

// ------------------------------------------------------------------ look
static const int   W = 860, H = 540;                  // the window, in 96-dpi units (it is scaled for the screen)
static const float LPW = 288;                         // the left art panel
static const float RX = 328, RW = 492;                // the right side: where the words are
static const Color BG0 = rgb(0x060919), BG1 = rgb(0x0E1030);
static const Color INK = rgb(0xEAEEFF), INK2 = rgb(0x9FAAD3), INK3 = rgb(0x66719B);
static const Color GOLD = rgb(0xF2CC90), GOLD2 = rgb(0xE3A55A), LILAC = rgb(0xB8A4FF), SKY = rgb(0x8FBAFF);
static const Color LINEC = {0.60f, 0.67f, 0.88f, 0.16f}, PANEL = {1, 1, 1, 0.045f}, DARKINK = rgb(0x1A1330);

class SetupOperation {
public:
    SetupOperation() {
        PWSTR local = nullptr;
        if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &local))) return;
        const std::wstring path = std::wstring(local) + L"\\Meridian-setup.lock";
        CoTaskMemFree(local);
        // The exclusive open is the lock. Closing it or exiting releases the lock even when a previous run left the file on disk.
        // Bounded retry handles back-to-back silent uninstall -> reinstall scripts cleanly while the temp uninstaller finishes cleanup.
        const ULONGLONG deadline = GetTickCount64() + 8000ULL;
        for (;;) {
            h_ = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
            if (h_ != INVALID_HANDLE_VALUE) { error_ = ERROR_SUCCESS; break; }
            error_ = GetLastError();
            if (error_ != ERROR_SHARING_VIOLATION || GetTickCount64() >= deadline) break;
            Sleep(80);
        }
    }
    ~SetupOperation() { if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_); }
    SetupOperation(const SetupOperation&) = delete;
    SetupOperation& operator=(const SetupOperation&) = delete;
    bool acquired() const { return h_ != INVALID_HANDLE_VALUE; }
    bool busy() const { return error_ == ERROR_SHARING_VIOLATION; }
    const wchar_t* message() const {
        return busy() ? L"Another Meridian install or uninstall is in progress."
                      : L"Windows could not lock your setup files. Check access to Local AppData and retry.";
    }
private:
    HANDLE h_ = INVALID_HANDLE_VALUE;
    DWORD error_ = ERROR_PATH_NOT_FOUND;
};

enum class Mode { Install, Uninstall };
enum class Page { Welcome, Customise, Away, Prefs, Notes, Working, Done, Error };
enum Id { I_NONE = 0, I_PRIMARY, I_SECOND, I_BACK, I_LINK_NOTES, I_CHANGE, I_T_START, I_T_DESK, I_T_RUN, I_T_SAVER, I_T_GTA, I_T_HAL, I_T_NY, I_T_XMAS,
          I_T_DELSET, I_T_LAUNCH, I_MINUS, I_PLUS, I_CHIP0, I_CHIP1, I_CHIP2, I_CHIP3, I_UNINSTALL, I_LINK_CUSTOM,
          I_T_SLEEP, I_ACT_SLEEP, I_ACT_SHUTDOWN, I_MINUS2, I_PLUS2, I_CHIP4, I_CHIP5, I_CHIP6, I_CHIP7, I_SONG, I_MUTE, I_CLEANUP_OLD,
          I_T_GPS, I_FIND_LOC, I_T_QUAKE, I_T_QSOUND, I_QCHIP0, I_QCHIP1, I_QCHIP2, I_QCHIP3,
          I_T_STORM, I_SMINUS, I_SPLUS, I_SCHIP0, I_SCHIP1, I_SCHIP2, I_SCHIP3, I_COUNT };
static bool isStepper(int id) { return id == I_MINUS || id == I_PLUS || id == I_MINUS2 || id == I_PLUS2 || id == I_SMINUS || id == I_SPLUS; }
static bool inSleepGroup(int id) { return id == I_T_SLEEP || id == I_ACT_SLEEP || id == I_ACT_SHUTDOWN || id == I_MINUS2 || id == I_PLUS2 || (id >= I_CHIP4 && id <= I_CHIP7); }

// defined near WinMain; the "Uninstall" button needs them too
static std::wstring selfPath();
static bool startTempUninstaller(const std::wstring& self, const std::wstring& dir, bool silent, bool deleteSettings, int* silentRc = nullptr);

struct Rect { float x, y, w, h; bool has(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; } };
struct Hit { int id; Rect r; };
struct Star { float x, y, r, phase, speed; };
struct NoteSection { std::wstring title; std::vector<std::wstring> bullets; };

static float easeOut(float t) { t = gfx::clamp01(t); return 1 - (1 - t) * (1 - t) * (1 - t); }
static double nowSec() { LARGE_INTEGER f, c; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c); return (double)c.QuadPart / (double)f.QuadPart; }

struct App {
    gfx::Gfx g;
    HWND hwnd = nullptr;
    float dpi = 96;
    Mode mode = Mode::Install;
    Page page = Page::Welcome, prevPage = Page::Welcome;
    float pageT = 0;
    Payload pl;
    inst::Existing ex;
    inst::Options opt;
    std::wstring targetDir;                      // uninstall: the folder being removed
    bool deleteSettings = false, launchAfter = true;
    bool fromTemp = false;                       // the uninstaller runs from a copy in %TEMP% so that it can delete its own folder
    bool uninstallFromSetup = false;             // the Uninstall button on the Update page was pressed: Cancel goes back to that page
    bool cleaningOldFolder = false;              // removing a leftover old install folder (active install & settings stay untouched)
    bool cleanupFromDone = false;                // entered old-folder cleanup via Done page's Clean up old folder button
    bool startMenuOk = false;                    // actual applied Start Menu shortcut state from last install
    inst::UninstallResult lastUninstRes;
    std::wstring savedDonePendingOldDir;         // preserved so Cancel from old-folder cleanup returns to Done intact
    std::vector<std::wstring> savedDoneSummary, savedDoneFullNotes;

    // person and sky
    std::wstring userName, greeting;
    double moonPhaseAngle = 90, moonLimbPA = 270, moonElong = 90, moonIllum = 0.5;   // tonight's real Moon
    gfx::Bitmap moonBmp; long long moonKey = -1;

    // work in progress
    CRITICAL_SECTION cs;
    double progTarget = 0, progShown = 0;
    double workStart = 0, workDoneAt = 0;                     // graceful musical pacing for GUI wizard (silent /S never waits)
    std::vector<std::pair<double, std::wstring>> progLog;     // what the real work said, and how far along it was when it said it (the words follow the bar, not the work)
    bool songOpen = false; float songK = 0, toastT = 0; std::wstring toast;    // @hidden the hidden song panel, and the little note after pressing M
    bool workDone = false, errRunning = false; std::wstring errMsg;
    std::vector<std::wstring> warnMsgs;
    inst::InstallResult lastInstallRes;
    HANDLE worker = nullptr;
    bool failedOnce = false;

    // interaction
    std::vector<Hit> hits;
    int hover = 0, down = 0, focus = 0;
    float hov[I_COUNT] = {0}, tog[I_COUNT] = {0}, stepAnim = 0, stepAnim2 = 0;
    glassfx::Engine glass;                       // Liquid Glass springs, gliding droplet toggles, specular sheen & click ripples
    float tlF = -1, tlEnd = 0;                   // the little timeline on the Away page (where Meridian turns on; whether it ends in sleep)
    Rect stepArea1{0, 0, 0, 0}, stepArea2{0, 0, 0, 0};
    float mx = -1, my = -1;
    double lastT = 0, t0 = 0, holdStart = 0, holdLast = 0, lastPaintAt = 0, activeUntil = 0;
    float alpha = 1;
    std::vector<Star> stars;
    gfx::Bitmap noBmp;

    // notes page (smooth wheel, draggable Liquid Glass slider, middle-mouse scroll)
    std::vector<NoteSection> notes;
    float scrollTarget = 0, scrollShown = 0, scrollMax = 0, notesH = 0;
    struct NItem { int kind; float y; std::wstring text; std::vector<std::wstring> lines; };   // kind 0 heading, 1 bullet
    std::vector<NItem> nitems; float nlayoutW = 0;
    Rect notesView{0, 0, 0, 0}, notesBar{0, 0, 0, 0};
    float notesThumbY = 0, notesThumbH = 0;
    bool notesScrollDrag = false;
    float notesScrollDragOff = 0;
    bool midScrollActive = false, midScrollHold = false, midScrollMoved = false;
    float midScrollOriginX = 0, midScrollOriginY = 0;
    // completion page scrollable notices box (F13) & direct old-folder cleanup target (F02)
    std::wstring pendingOldDir;
    float doneScrollTarget = 0, doneScrollShown = 0, doneScrollMax = 0;
    Rect doneNotesView{0, 0, 0, 0}, doneNotesBar{0, 0, 0, 0};
    float doneThumbY = 0, doneThumbH = 0;
    bool doneScrollDrag = false;
    float doneScrollDragOff = 0;
    // error page scrollable details box (R14)
    float errScrollTarget = 0, errScrollShown = 0, errScrollMax = 0;
    Rect errView{0, 0, 0, 0}, errBar{0, 0, 0, 0};
    float errThumbY = 0, errThumbH = 0;
    bool errScrollDrag = false;
    float errScrollDragOff = 0;

    // Place & Alerts page: opt-in GPS/IP location lookup + pre-launch weather preload + storm/earthquake options
    struct SetupLocJob {
        std::mutex mu;
        bool done = false;
        uint64_t gen = 0;
        locate::Found res;
        std::atomic<bool> cancelled{false};
        std::atomic<bool> exited{false};
    };
    struct SetupLocSlot {
        std::thread th;
        std::shared_ptr<SetupLocJob> job;
    };
    std::shared_ptr<SetupLocJob> activeLoc;
    std::vector<SetupLocSlot> locWorkers;
    uint64_t locGen = 0;
    bool locBusy = false, locConsentActive = false, locCancelReq = false;
    std::wstring locErr;
    bool weatherPreloaded = false;
    bool prefsVisited = false, awayFromCustomise = false;
    Rect stormStepArea{0, 0, 0, 0};

    void reapLocWorkers() {
        for (auto it = locWorkers.begin(); it != locWorkers.end();) {
            if (!it->job || it->job->exited.load(std::memory_order_acquire)) {
                if (it->th.joinable()) it->th.join();
                it = locWorkers.erase(it);
            } else {
                ++it;
            }
        }
    }
    void cancelSetupLocate() {
        locCancelReq = true;
        ++locGen;
        locBusy = false;
        if (activeLoc) activeLoc->cancelled.store(true, std::memory_order_release);
        for (auto& w : locWorkers) if (w.job) w.job->cancelled.store(true, std::memory_order_release);
        activeLoc.reset();
        reapLocWorkers();
    }
    void shutdownLocate() {
        cancelSetupLocate();
        weather::cancelRequests();
        const ULONGLONG t0w = GetTickCount64();
        while (!locWorkers.empty() && GetTickCount64() - t0w < 450ULL) {
            reapLocWorkers();
            if (!locWorkers.empty()) Sleep(10);
        }
        for (auto& w : locWorkers) {
            if (w.th.joinable()) w.th.detach();
        }
        locWorkers.clear();
    }
    void startSetupLocate() {
        // B14: Process Cancel BEFORE the consent re-entry guard so the visible Cancel button always cancels during Windows GPS consent!
        if (locBusy) {
            cancelSetupLocate();
            locErr.clear();
            toast = L"LOCATION CANCELLED";
            toastT = 1.6f;
            return;
        }
        if (locConsentActive) return;
        cancelSetupLocate();
        locCancelReq = false;
        const uint64_t myGen = ++locGen;
        locBusy = true;
        locErr.clear();
        activeUntil = nowSec() + 1.0;

        locate::GpsMode mode = locate::GpsMode::NetworkIp;
        if (opt.prefs.useGps) {
            locConsentActive = true;
            std::string detail;
            const auto access = locate::requestSystemGpsAccess(
                detail,
                [this, myGen]() { return locCancelReq || locGen != myGen || (hwnd && !IsWindow(hwnd)); },
                [this]() {
                    MSG msg;
                    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                        if (msg.message == WM_QUIT) { locCancelReq = true; PostQuitMessage((int)msg.wParam); return; }
                        TranslateMessage(&msg);
                        DispatchMessageW(&msg);
                    }
                    if (hwnd && IsWindow(hwnd) && !IsIconic(hwnd)) draw();
                }
            );
            locConsentActive = false;
            if (locCancelReq || locGen != myGen || (hwnd && !IsWindow(hwnd))) {
                locBusy = false;
                return;
            }
            if (access == locate::GpsAccess::Denied) {
                locBusy = false;
                locErr = L"Windows Location access is denied. Enable it in Settings > Privacy > Location, or turn GPS off for IP lookup.";
                return;
            }
            if (access == locate::GpsAccess::Unspecified) {
                locBusy = false;
                locErr = detail.empty()
                    ? L"Windows Location is unavailable right now. Check Privacy > Location, or turn GPS off for IP lookup."
                    : inst::widen(detail);
                return;
            }
            mode = (access == locate::GpsAccess::Allowed) ? locate::GpsMode::SystemGpsWinRt : locate::GpsMode::SystemGpsLegacyOnly;
        }

        auto job = std::make_shared<SetupLocJob>();
        job->gen = myGen;
        activeLoc = job;
        std::thread th([job, mode]() {
            struct ExitGuard {
                std::shared_ptr<SetupLocJob> j;
                ~ExitGuard() { j->exited.store(true, std::memory_order_release); }
            } guard{job};
            locate::Found f = locate::findEx("Meridian-Setup/3.0.5.4", mode, &job->cancelled);
            std::lock_guard<std::mutex> l(job->mu);
            job->res = std::move(f);
            job->done = true;
        });
        locWorkers.push_back({std::move(th), std::move(job)});
    }
    void pollSetupLocate() {
        reapLocWorkers();
        if (!activeLoc) return;
        locate::Found r;
        uint64_t gId = 0;
        {
            std::lock_guard<std::mutex> l(activeLoc->mu);
            if (!activeLoc->done) return;
            r = activeLoc->res;
            gId = activeLoc->gen;
        }
        activeLoc.reset();
        if (gId != locGen) return;
        locBusy = false;
        activeUntil = nowSec() + 0.8;
        if (r.ok && std::isfinite(r.lat) && std::isfinite(r.lon)) {
            opt.prefs.apply = true;
            opt.prefs.setUseGps = true;
            opt.prefs.hasLocation = true;
            opt.prefs.locationUpdated = true;
            opt.prefs.deferLocation = false;
            opt.prefs.locName = r.name.empty() ? "My location" : r.name;
            opt.prefs.locCountry = r.country;
            opt.prefs.locRegion = r.region;
            opt.prefs.locSource = r.source.empty() ? (opt.prefs.useGps ? "Windows location" : "IP address") : r.source;
            opt.prefs.locLat = std::max(-89.0, std::min(89.0, r.lat));
            opt.prefs.locLon = std::max(-180.0, std::min(180.0, r.lon));
            opt.prefs.locAccM = r.accuracyM;
            opt.prefs.locFoundAt = (double)time(nullptr);
            locErr.clear();
            toast = L"LOCATION READY";
            toastT = 1.8f;
        } else {
            locErr = inst::widen(r.err.empty() ? "Could not determine your location. You can try again or skip." : r.err);
        }
    }

    // B03 + B12: Weather preload delegates to inst::prefetchWeatherForSetup (respects user-disabled providers & protects active saved city cache).
    static bool prefetchInitialWeatherCache(double lat, double lon) {
        return inst::prefetchWeatherForSetup(lat, lon);
    }

    void stopNotesScrollModes() { notesScrollDrag = false; doneScrollDrag = false; errScrollDrag = false; midScrollActive = false; midScrollHold = false; midScrollMoved = false; }

    // Path- and token-aware wrapper that breaks on spaces, directory separators ('\\', '/'), and UTF-16 codepoints
    // when a single component still exceeds `maxW` (F12, F13). Every returned row satisfies textWidth(row) <= maxW.
    std::vector<std::wstring> wrapTextSafe(gfx::FontId f, float size, const std::wstring& s, float maxW) {
        std::vector<std::wstring> out;
        auto pushOversized = [&](const std::wstring& tok) {
            std::wstring cur;
            for (size_t i = 0; i < tok.size();) {
                size_t step = 1;
                if (tok[i] >= 0xD800 && tok[i] <= 0xDBFF && i + 1 < tok.size() && tok[i + 1] >= 0xDC00 && tok[i + 1] <= 0xDFFF) step = 2;
                std::wstring next = cur + tok.substr(i, step);
                if (!cur.empty() && g.textWidth(f, size, next) > maxW) {
                    out.push_back(cur);
                    cur = tok.substr(i, step);
                } else {
                    cur = std::move(next);
                }
                i += step;
            }
            if (!cur.empty()) out.push_back(cur);
        };
        // Split into natural segments delimited by newlines, spaces, or path separators (keeping separators attached cleanly).
        size_t pos = 0;
        while (pos < s.size()) {
            size_t nl = s.find(L'\n', pos);
            std::wstring para = (nl == std::wstring::npos) ? s.substr(pos) : s.substr(pos, nl - pos);
            pos = (nl == std::wstring::npos) ? s.size() : (nl + 1);
            if (!para.empty() && para.back() == L'\r') para.pop_back();
            if (para.empty()) { out.push_back(L""); continue; }

            std::vector<std::wstring> segs;
            std::wstring seg;
            for (size_t i = 0; i < para.size(); ++i) {
                wchar_t ch = para[i];
                seg.push_back(ch);
                if (ch == L' ' || ch == L'\\' || ch == L'/') {
                    segs.push_back(seg);
                    seg.clear();
                }
            }
            if (!seg.empty()) segs.push_back(seg);

            std::wstring line;
            for (const auto& tk : segs) {
                if (line.empty()) {
                    std::wstring trimmed = tk;
                    while (!trimmed.empty() && trimmed.front() == L' ') trimmed.erase(0, 1);
                    std::wstring meas = trimmed;
                    while (!meas.empty() && meas.back() == L' ') meas.pop_back();
                    if (meas.empty()) continue;
                    if (g.textWidth(f, size, meas) <= maxW) { line = trimmed; }
                    else { pushOversized(meas); }
                    continue;
                }
                std::wstring cand = line + tk;
                std::wstring candTrim = cand;
                while (!candTrim.empty() && candTrim.back() == L' ') candTrim.pop_back();
                if (g.textWidth(f, size, candTrim) <= maxW) {
                    line = cand;
                } else {
                    while (!line.empty() && line.back() == L' ') line.pop_back();
                    if (!line.empty()) out.push_back(line);
                    line.clear();
                    std::wstring trimmed = tk;
                    while (!trimmed.empty() && trimmed.front() == L' ') trimmed.erase(0, 1);
                    std::wstring meas = trimmed;
                    while (!meas.empty() && meas.back() == L' ') meas.pop_back();
                    if (meas.empty()) continue;
                    if (g.textWidth(f, size, meas) <= maxW) line = trimmed;
                    else pushOversized(meas);
                }
            }
            while (!line.empty() && line.back() == L' ') line.pop_back();
            if (!line.empty()) out.push_back(line);
        }
        if (out.empty()) out.push_back(L"");
        return out;
    }

    App() { InitializeCriticalSection(&cs); }
    ~App() { DeleteCriticalSection(&cs); }

    // ---------------------------------------------------------------- start
    void loadNotes() {
        HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_NOTES), RT_RCDATA);
        if (!r) return;
        HGLOBAL h = LoadResource(nullptr, r); const char* p = h ? (const char*)LockResource(h) : nullptr; size_t n = SizeofResource(nullptr, r);
        if (!p) return;
        std::string s(p, n); size_t pos = 0;
        while (pos < s.size()) {
            size_t e = s.find('\n', pos); if (e == std::string::npos) e = s.size();
            std::string line = s.substr(pos, e - pos); pos = e + 1;
            if (line.compare(0, 3, "## ") == 0) {
                std::string t = line.substr(3); size_t bar = t.find(" | ");
                std::string ver = bar == std::string::npos ? t : t.substr(0, bar), name = bar == std::string::npos ? "" : t.substr(bar + 3), date;
                size_t bar2 = name.find(" | "); if (bar2 != std::string::npos) { date = name.substr(bar2 + 3); name = name.substr(0, bar2); }     // "## 2.9.1 | Skylight | 15 Nov 2026"
                std::wstring title = inst::widen(ver); for (auto& c : name) c = (char)toupper((unsigned char)c); for (auto& c : date) c = (char)toupper((unsigned char)c);
                if (!name.empty()) title += L"  ·  " + inst::widen(name);
                if (!date.empty()) title += L"  ·  " + inst::widen(date);
                notes.push_back({title, {}});
            } else if (line.compare(0, 2, "- ") == 0 && !notes.empty()) notes.back().bullets.push_back(inst::widen(line.substr(2)));
        }
    }
    void loadPerson() {
        std::wstring name;
        typedef BOOLEAN (WINAPI *GetUserNameExWFn)(int, LPWSTR, PULONG);
        if (HMODULE s = LoadLibraryExW(L"secur32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
            if (auto fn = (GetUserNameExWFn)(void*)GetProcAddress(s, "GetUserNameExW")) { wchar_t b[256]; ULONG n = 256; if (fn(3 /*NameDisplay*/, b, &n) && n) name = b; }
            FreeLibrary(s);
        }
        if (name.empty()) { wchar_t b[256]; DWORD n = 256; if (GetUserNameW(b, &n) && n) name = b; }
        size_t sp = name.find_first_of(L" \t"); if (sp != std::wstring::npos) name = name.substr(0, sp);
        size_t bs = name.find_last_of(L"\\@"); if (bs != std::wstring::npos && name[bs] == L'\\') name = name.substr(bs + 1);
        bool ok = !name.empty() && name.size() <= 18;
        for (wchar_t c : name) if (c < 32 || (c >= L'0' && c <= L'9') || c == L'@' || c == L'\\') ok = false;
        if (ok) { name[0] = towupper(name[0]); for (size_t i = 1; i < name.size(); ++i) name[i] = towlower(name[i]); userName = name; }
        SYSTEMTIME st; GetLocalTime(&st);
        if (st.wHour >= 5 && st.wHour < 12) greeting = L"Good morning,";
        else if (st.wHour >= 12 && st.wHour < 17) greeting = L"Good afternoon,";
        else if (st.wHour >= 17 && st.wHour < 22) greeting = L"Good evening,";
        else greeting = L"Up late,";
    }
    void loadMoon() {
        astro::Geo geo; double now = (double)time(nullptr);
        astro::MoonInfo mi = astro::moonInfo(now, geo);
        moonPhaseAngle = mi.phaseAngle; moonLimbPA = mi.brightLimbPA; moonElong = mi.elongation; moonIllum = mi.illum;
    }
    void makeStars() {
        unsigned s = 20261109u; auto rnd = [&]() { s = s * 1664525u + 1013904223u; return (s >> 8) / 16777216.f; };
        for (int i = 0; i < 130; ++i) stars.push_back({rnd() * W, rnd() * H, 0.5f + rnd() * 1.0f, rnd() * 6.28f, 0.6f + rnd() * 1.6f});
    }
    void init() {
        loadNotes(); loadPerson(); loadMoon(); makeStars();
        t0 = lastT = nowSec();
        activeUntil = t0 + 1.0;
        if (opt.dir.empty()) opt.dir = ex.found ? ex.dir : inst::defaultDir();
        stepAnim = opt.saver ? 1.f : 0.f; stepAnim2 = (opt.saver && opt.sleep) ? 1.f : 0.f;
        tog[I_T_START] = opt.startMenu; tog[I_T_DESK] = opt.desktop; tog[I_T_RUN] = opt.runAtLogon; tog[I_T_SAVER] = opt.saver; tog[I_T_SLEEP] = opt.sleep;
        tog[I_T_GTA] = opt.gta; tog[I_T_HAL] = opt.halloween; tog[I_T_NY] = opt.newyear; tog[I_T_XMAS] = opt.christmas; tog[I_T_LAUNCH] = 1;
        moonsprite::prewarm();
    }

    // ---------------------------------------------------------------- drawing helpers (everything fades with the page: `alpha`)
    Color C(const Color& c) const { return gfx::mulA(c, alpha); }
    void T(gfx::FontId f, float size, float x, float base, const std::wstring& s, const Color& c, Align al = Align::Left, float tr = 0) { g.text(f, size, x, base, s, C(c), al, tr); }
    bool hotspot(int id, Rect r) { hits.push_back({id, r}); return hover == id; }
    float animTo(float& v, float target, float dt, float speed = 14.f) { v += (target - v) * std::min(1.f, dt * speed); if (std::fabs(target - v) < 0.002f) v = target; return v; }

    void ensureMoon(double phaseAngle, double limbPA) {
        const int sz = std::max(160, std::min(300, (int)std::ceil(150.f * dpi / 96.f)));
        // Quantize animated phase to 2-degree steps (90 crisp frames across install/uninstall) so we don't raymarch on every 60 Hz frame.
        const long long paQ = (page == Page::Working) ? (long long)std::llround(phaseAngle / 2.0) : (long long)std::llround(phaseAngle * 6.0);
        const long long key = ((long long)sz << 32) | ((paQ & 0xFFFFLL) << 16) | ((long long)std::llround(limbPA) & 0xFFFFLL);
        if (key == moonKey && moonBmp.bmp) return;
        if (!moonsprite::ready()) return;
        moonsprite::Params p; p.size = sz; p.phaseAngleDeg = phaseAngle; p.brightLimbPA = limbPA; p.earthshine = 0.11;
        std::vector<uint8_t> px; moonsprite::render(p, px);
        g.freeBitmap(moonBmp); moonBmp = g.makeBitmap(px.data(), p.size, p.size); moonKey = key;
    }

    void star(const Star& s, double t, float mul) {
        float a = (0.25f + 0.75f * (0.5f + 0.5f * std::sin((float)t * s.speed + s.phase))) * mul;
        g.fillCircle(s.x, s.y, s.r, gfx::withA(rgb(0xDDE6FF), a * 0.55f));
    }

    // Modern flat frosted Liquid Glass physics overlay (matches Meridian's drawGlassEffects 1-to-1:
    // completely clean flat surface at rest; cursor-tracking radial sheen, subtle Fresnel catch,
    // reactive border rim, and dual-ring expanding caustic ripple on hover / press / click).
    void drawSetupGlass(uint64_t key, const glassfx::Pose& gp, bool active) {
        if (gp.w < 4.f || gp.h < 4.f) return;
        const bool needClip = gp.sheenA > 0.01f || gp.hasRipple;
        if (needClip) {
            g.pushRoundRectClip(gp.x, gp.y, gp.w, gp.h, gp.r);
            if (gp.sheenA > 0.01f) {
                const bool overCtl = mx >= gp.x - 24.f && mx <= gp.x + gp.w + 24.f && my >= gp.y - 24.f && my <= gp.y + gp.h + 24.f;
                const float sx = overCtl ? std::max(gp.x + 4.f, std::min(gp.x + gp.w - 4.f, mx)) : (gp.x + gp.w * 0.5f);
                const float sy = overCtl ? std::max(gp.y + 2.f, std::min(gp.y + gp.h - 2.f, my)) : (gp.y + gp.h * 0.35f);
                const Color sheenCol = active ? gfx::lerp(Color{1, 1, 1, 1}, GOLD, 0.32f) : gfx::lerp(INK, GOLD, 0.24f);
                const bool smallCtl = gp.w <= 48.f && gp.h <= 48.f;
                const float rx = smallCtl ? std::max(gp.w * 0.62f, 16.f) : std::max(gp.w * 0.56f, 42.f);
                const float ry = smallCtl ? std::max(gp.h * 0.62f, 14.f) : std::max(gp.h * 0.90f, 26.f);
                const float inten = (smallCtl ? 0.26f : (active ? 0.20f : 0.18f)) * gp.sheenA * alpha;
                g.glowEllipse(sx, sy, rx, ry, sheenCol, inten);
                const float topI = (smallCtl ? 0.18f : 0.11f) * gfx::clamp01(gp.sheenA * 0.68f + gp.bounceEnergy * 0.55f) * alpha;
                if (topI > 0.006f) {
                    g.glowEllipse(gp.x + gp.w * 0.5f, gp.y + 1.f, gp.w * 0.46f, std::max(5.f, gp.h * 0.36f), sheenCol, topI);
                }
            }
            if (gp.hasRipple) {
                static std::vector<glassfx::RippleDraw> rips;
                glass.collectRipples(key, gp.x, gp.y, gp.w, gp.h, 1.f, rips);
                const Color waveCol = active ? gfx::lerp(Color{1, 1, 1, 1}, GOLD, 0.45f) : gfx::lerp(INK, GOLD, 0.40f);
                for (const auto& rd : rips) {
                    const float ra = rd.alpha * alpha;
                    g.glow(rd.cx, rd.cy, rd.radius * 1.18f, waveCol, (active ? 0.30f : 0.25f) * ra);
                    g.strokeCircle(rd.cx, rd.cy, rd.radius, gfx::withA(waveCol, (active ? 0.58f : 0.52f) * ra), rd.ringWidth);
                    if (rd.secondaryAlpha > 0.01f) {
                        g.strokeCircle(rd.cx, rd.cy, rd.secondaryRadius, gfx::withA(GOLD, 0.42f * rd.secondaryAlpha * alpha), std::max(1.1f, rd.ringWidth * 0.78f));
                    }
                }
            }
            g.popRoundRectClip();
        }
        if (gp.rimBoost > 0.02f) {
            const Color rimCol = active
                ? gfx::withA(gfx::lerp(INK, GOLD, 0.45f), 0.46f * gp.rimBoost * alpha)
                : gfx::withA(gfx::lerp(INK, GOLD, 0.35f), 0.46f * gp.rimBoost * alpha);
            g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, std::max(1.f, gp.w - 1.f), std::max(1.f, gp.h - 1.f), std::max(0.5f, gp.r - 0.5f), rimCol, 1.f + 0.30f * gp.rimBoost);
        }
    }

    // Modern flat frosted capsule button (matches Meridian Focus Studio & Settings)
    void button(int id, const std::wstring& label, Rect r, bool primary) {
        const bool hv = hotspot(id, r);
        const uint64_t gkey = (uint64_t)id + 100ULL;
        const glassfx::Pose gp = glass.pose(gkey, r.x, r.y, r.w, r.h, r.h * 0.5f, 1.f, hv, false);
        const float cy = gp.y + gp.h * 0.5f;
        if (primary) {
            const Color bg = gfx::lerp(GOLD, gfx::lerp(GOLD, Color{1, 1, 1, 1}, 0.12f), gp.hoverT);
            g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, C(bg));
            drawSetupGlass(gkey, gp, true);
            T(F_MEDIUM, 14.f, gp.x + gp.w * 0.5f, cy + g.capHeight(F_MEDIUM, 14.f) * 0.5f, label, DARKINK, Align::Center, 0.04f);
        } else {
            const Color bg = gfx::lerp(PANEL, Color{1, 1, 1, 0.11f}, gp.hoverT);
            g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, C(bg));
            g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, std::max(1.f, gp.w - 1.f), std::max(1.f, gp.h - 1.f), std::max(0.5f, gp.r - 0.5f), C(LINEC), 1.f);
            drawSetupGlass(gkey, gp, false);
            T(F_MEDIUM, 14.f, gp.x + gp.w * 0.5f, cy + g.capHeight(F_MEDIUM, 14.f) * 0.5f, label, gfx::lerp(INK2, INK, 0.45f + 0.55f * gp.hoverT), Align::Center, 0.04f);
        }
        if (focus == id) g.strokeRoundRect(gp.x - 3, gp.y - 3, gp.w + 6, gp.h + 6, gp.r + 3, C(gfx::withA(LILAC, 0.9f)), 1.6f);
    }

    // a row with a title, a line of explanation and a clean flat frosted droplet switch
    void toggleRow(int id, float y, const wchar_t* title, const wchar_t* desc, bool on, float dt, bool enabled = true) {
        (void)dt;
        Rect r{RX, y, RW, 38};
        const float keepAlpha = alpha; if (!enabled) alpha = keepAlpha * 0.42f;
        const bool hv = enabled ? hotspot(id, r) : false;
        const uint64_t gkey = (uint64_t)id + 100ULL;
        const float tx = r.x + r.w - 42.f, ty = y + 8.f;
        const glassfx::Pose gp = enabled ? glass.pose(gkey, tx, ty, 42.f, 22.f, 11.f, 1.f, hv, false) : glassfx::Pose{tx, ty, 42.f, 22.f, 11.f, 0, 0, 0, 0, 0, false};
        const glassfx::TogglePose tp = glass.stepToggle(gkey, on);
        if (enabled && gp.hoverT > 0.01f) g.fillRoundRect(r.x - 8, r.y, r.w + 16, r.h, 12, C({1, 1, 1, 0.045f * gp.hoverT}));
        T(F_MEDIUM, 13.8f, r.x, y + 16.f, g.ellipsize(F_MEDIUM, 13.8f, title, RW - 58.f), INK);
        T(F_LIGHT, 11.5f, r.x, y + 31.5f, g.ellipsize(F_LIGHT, 11.5f, desc, RW - 58.f), INK3);
        const Color trackC = gfx::lerp({1, 1, 1, 0.12f + 0.05f * gp.hoverT}, GOLD, tp.pos);
        g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, C(trackC));
        if (tp.pos < 0.99f) g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, gp.w - 1.f, gp.h - 1.f, gp.r, C(gfx::mulA(LINEC, 1.f - tp.pos)), 1.f);
        drawSetupGlass(gkey, gp, tp.pos > 0.5f);
        // Gliding elastic droplet knob (identical to Meridian Settings drawSwitch)
        const float rBase = std::max(4.f, gp.h * 0.5f - 2.5f);
        const float travel = std::max(0.f, gp.w - gp.h);
        const float kcx = gp.x + gp.h * 0.5f + travel * tp.pos;
        const float kcy = gp.y + gp.h * 0.5f;
        const float kw = std::min(gp.w - 5.f, 2.f * rBase + 5.5f * tp.stretch + 1.5f * gp.holdT);
        const float kh = std::max(6.f, 2.f * rBase - 1.4f * tp.stretch);
        const float kx = std::max(gp.x + 2.5f, std::min(gp.x + gp.w - 2.5f - kw, kcx - kw * 0.5f));
        const float ky = kcy - kh * 0.5f;
        g.fillRoundRect(kx, ky, kw, kh, kh * 0.5f, C(gfx::lerp(gfx::lerp(INK2, INK, gp.hoverT), DARKINK, tp.pos)));
        g.line(r.x, y + 38, r.x + r.w, y + 38, C({0.6f, 0.67f, 0.88f, 0.08f}), 1.f, false);
        if (focus == id) g.strokeRoundRect(r.x - 8, r.y, r.w + 16, r.h, 12, C(gfx::withA(LILAC, 0.9f)), 1.6f);
        alpha = keepAlpha;
    }
    void chip(int id, Rect r, const std::wstring& label, bool on, float dt) {
        (void)dt;
        const bool hv = hotspot(id, r);
        const uint64_t gkey = (uint64_t)id + 100ULL;
        const glassfx::Pose gp = glass.pose(gkey, r.x, r.y, r.w, r.h, r.h * 0.5f, 1.f, hv, false);
        const glassfx::TogglePose tp = glass.stepToggle(gkey, on);
        const float k = tp.pos;
        g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, C(gfx::lerp(gfx::lerp(PANEL, {1, 1, 1, 0.11f}, gp.hoverT), gfx::withA(GOLD, 0.18f + 0.05f * gp.hoverT), k)));
        g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, gp.w - 1, gp.h - 1, gp.r, C(gfx::lerp(LINEC, gfx::withA(GOLD, 0.72f), k)), 1.f);
        drawSetupGlass(gkey, gp, k > 0.5f);
        const float cx = gp.x + 15.f, cy = gp.y + gp.h * 0.5f;
        g.strokeCircle(cx, cy, 5.5f, C(gfx::lerp(gfx::withA(INK3, 0.85f), GOLD, k)), 1.3f);
        if (k > 0.01f) g.fillCircle(cx, cy, 3.0f * k, C(GOLD));
        T(F_MEDIUM, 12.5f, gp.x + 28.f, cy + g.capHeight(F_MEDIUM, 12.5f) * 0.5f, label, gfx::lerp(INK2, INK, std::max(k, gp.hoverT * 0.65f)));
        if (focus == id) g.strokeRoundRect(gp.x - 3, gp.y - 3, gp.w + 6, gp.h + 6, gp.r + 3, C(gfx::withA(LILAC, 0.9f)), 1.6f);
    }
    void checkMark(float x, float y, const Color& c) {            // a small tick, centred on (x, y)
        g.polyline({{x - 4.5f, y + 0.5f}, {x - 1.2f, y + 3.8f}, {x + 5, y - 3.6f}}, false, C(c), 1.9f);
    }
    float paragraph(gfx::FontId f, float size, float x, float y, float w, float lineH, const std::wstring& s, const Color& c, int maxLines = 99) {
        auto lines = g.wrap(f, size, s, w, 0, maxLines);
        for (auto& l : lines) { T(f, size, x, y, l, c); y += lineH; }
        return y;
    }
    void eyebrow(const std::wstring& s) { T(F_MONO_M, 11.f, RX, 54, s, GOLD, Align::Left, 0.18f); }

    // ---------------------------------------------------------------- the left panel: the sky
    void leftPanel(double t, float dt) {
        g.vGradientRect(0, 0, LPW, H, rgb(0x0A0E2E), rgb(0x2A1B4A));
        g.glow(LPW / 2, 190, 170, rgb(0x6A7BFF), 0.30f);
        g.glow(LPW / 2, H + 40, 200, rgb(0xB0568F), 0.22f);
        for (auto& s : stars) if (s.x < LPW) star(s, t, 1.f);
        g.line(LPW - 0.5f, 0, LPW - 0.5f, H, {0.7f, 0.76f, 1.f, 0.10f}, 1.f, false);

        T(F_MONO_M, 10.5f, 32, 46, L"MERIDIAN", INK2, Align::Left, 0.22f);

        const float cx = LPW / 2, cy = 190;
        bool working = page == Page::Working, finished = page == Page::Done;
        double pa = moonPhaseAngle, limb = moonLimbPA, elong = moonElong, illum = moonIllum;
        double p = std::min(1.0, progShown);
        std::wstring label = L"TONIGHT'S MOON";
        if (mode == Mode::Install && (working || finished)) {
            double q = finished ? 1.0 : p;
            pa = 180 * (1 - q); limb = 270; elong = 180 * q; illum = (1 + std::cos(pa * 3.14159265 / 180)) / 2;
            label = finished ? L"READY" : L"THE MOON IS FILLING";
        } else if (mode == Mode::Uninstall && (working || finished)) {
            double q = finished ? 1.0 : p;
            pa = 180 * q; limb = 90; elong = 180 + 180 * q; illum = (1 + std::cos(pa * 3.14159265 / 180)) / 2;
            label = finished ? (cleaningOldFolder ? L"CLEANED UP" : L"UNTIL NEXT TIME") : L"THE MOON IS SETTING";
        }
        ensureMoon(pa, limb);
        // the dial: sixty ticks, a progress ring and a small planet going round
        for (int i = 0; i < 60; ++i) {
            float a = i * 6.f * 3.14159265f / 180.f, s = std::sin(a), c = std::cos(a);
            float r0 = (i % 5 == 0) ? 92.f : 96.f, r1 = 101.f;
            g.line(cx + s * r0, cy - c * r0, cx + s * r1, cy - c * r1, gfx::withA(INK2, (i % 5 == 0) ? 0.55f : 0.22f), (i % 5 == 0) ? 1.4f : 1.f, true);
        }
        g.strokeCircle(cx, cy, 112, {0.7f, 0.76f, 1.f, 0.12f}, 1.f);
        if (working || finished) {
            float sweep = (float)(finished ? 1.0 : p) * 359.9f;
            g.arc(cx, cy, 112, 0, sweep, gfx::withA(GOLD, 0.95f), 2.2f, true);
            float a = sweep * 3.14159265f / 180.f;
            g.glow(cx + std::sin(a) * 112, cy - std::cos(a) * 112, 12, GOLD, 0.9f);
        } else {
            float a = (float)(t * 0.22);
            float px = cx + std::sin(a) * 112, py = cy - std::cos(a) * 112;
            g.glow(px, py, 11, SKY, 0.8f);
            g.fillCircle(px, py, 2.6f, rgb(0xDDEBFF));
        }
        // the Moon
        const float ms = 150;
        g.glow(cx, cy, 120, rgb(0xCBD5FF), 0.22f);
        if (moonBmp.bmp) g.drawBitmap(moonBmp, cx, cy, ms, 0, 1.f);
        else g.fillCircle(cx, cy, ms / 2, {0.8f, 0.85f, 1.f, 0.10f});

        T(F_MONO, 10.f, cx, 338, label, INK3, Align::Center, 0.2f);
        T(F_SERIF_I, 25.f, cx, 368, inst::widen(astro::phaseName(std::fmod(elong + 360.0, 360.0))), INK, Align::Center);
        wchar_t b[48]; swprintf(b, 48, L"%d%% LIT", (int)std::lround(illum * 100));
        T(F_MONO, 10.5f, cx, 390, b, INK2, Align::Center, 0.16f);

        g.line(32, 452, LPW - 32, 452, {0.7f, 0.76f, 1.f, 0.14f}, 1.f, false);
        T(F_SERIF, 38.f, 30, 488, L"Sonnet", INK);
        std::wstring verUp = VERSION_W, cnUp = CODENAME_W;
        for (wchar_t& ch : verUp) ch = (wchar_t)towupper(ch);
        for (wchar_t& ch : cnUp) ch = (wchar_t)towupper(ch);
        T(F_MONO_M, 9.5f, 32, 510, g.ellipsize(F_MONO_M, 9.5f, std::wstring(L"EDITION  \xB7  ") + verUp + L"  \xB7  " + cnUp, LPW - 56.f, 0.08f), GOLD, Align::Left, 0.08f);
    }

    // ---------------------------------------------------------------- the song's hidden corner
    // A faint note in the top right corner of the Customise page (and of the uninstall page, which has no Customise). Click it and the song's title, artist
    // and a Mute button slide out. While the song plays, the M key mutes it too. Nothing else on screen says there is music.
    void songCorner(float dt) {
        if (song::title().empty()) return;
        const float cx = RX + RW - 12, cy = 28;
        hotspot(I_SONG, {cx - 14, cy - 14, 28, 28});
        const float h = hov[I_SONG];
        animTo(songK, songOpen ? 1.f : 0.f, dt, 10.f);
        const Color c = gfx::withA(INK2, std::min(1.f, 0.16f + 0.5f * h + 0.6f * songK));
        g.fillCircle(cx - 3.5f, cy + 5.5f, 3.4f, C(c));
        g.line(cx - 0.4f, cy + 4.8f, cx - 0.4f, cy - 6.5f, C(c), 1.5f);
        g.polyline({{cx - 0.4f, cy - 6.5f}, {cx + 4.5f, cy - 4.f}, {cx + 4.f, cy - 0.5f}}, false, C(c), 1.5f);
        if (focus == I_SONG) g.strokeCircle(cx, cy, 15, C(gfx::withA(LILAC, 0.9f)), 1.6f);
        if (songK < 0.01f) return;
        const float save = alpha; alpha = save * songK;
        const bool mt = song::muted();
        const Rect chipR{cx - 24 - 78, cy - 12, 78, 24};
        const bool mhv = songK > 0.9f ? hotspot(I_MUTE, chipR) : false;
        const uint64_t mgk = (uint64_t)I_MUTE + 100ULL;
        const glassfx::Pose mgp = glass.pose(mgk, chipR.x, chipR.y, chipR.w, chipR.h, 12.f, 1.f, mhv, false);
        const glassfx::TogglePose mtp = glass.stepToggle(mgk, mt); const float k = mtp.pos;
        g.fillRoundRect(mgp.x, mgp.y, mgp.w, mgp.h, mgp.r, C(gfx::lerp({1, 1, 1, 0.05f + 0.06f * mgp.hoverT}, gfx::withA(GOLD, 0.18f), k)));
        g.strokeRoundRect(mgp.x + 0.5f, mgp.y + 0.5f, mgp.w - 1, mgp.h - 1, mgp.r, C(gfx::lerp({0.7f, 0.76f, 0.95f, 0.24f}, gfx::withA(GOLD, 0.85f), k)), 1.f);
        drawSetupGlass(mgk, mgp, false);
        T(F_MEDIUM, 11.5f, mgp.x + mgp.w * 0.5f, mgp.y + mgp.h * 0.5f + 4.f, mt ? L"UNMUTE" : L"MUTE", gfx::lerp(INK2, GOLD, k), Align::Center, 0.1f);
        if (focus == I_MUTE) g.strokeRoundRect(mgp.x - 3, mgp.y - 3, mgp.w + 6, mgp.h + 6, 15, C(gfx::withA(LILAC, 0.9f)), 1.6f);
        std::wstring who = song::title() + L"  \x00B7  " + song::artist(); for (auto& ch : who) ch = (wchar_t)towupper(ch);
        T(F_MONO, 10.5f, chipR.x - 14, cy + 3.8f, g.ellipsize(F_MONO, 10.5f, who, chipR.x - 14 - (RX + 130), 0.12f), INK2, Align::Right, 0.12f);
        alpha = save;
    }
    // "SOUND OFF" / "SOUND ON" for a moment after pressing M while the song plays
    void songToast(float dt) {
        if (toastT <= 0) return;
        toastT -= dt;
        const float a = std::min(1.f, std::max(0.f, toastT) * 2.5f);
        const float save = alpha; alpha = a;
        T(F_MONO, 10.5f, RX + RW, 34, toast, INK2, Align::Right, 0.16f);
        alpha = save;
    }

    // ---------------------------------------------------------------- pages
    void go(Page p) {
        if (page == Page::Prefs && p != Page::Prefs && locBusy) cancelSetupLocate();
        prevPage = page; page = p; pageT = 0; hits.clear(); hover = down = focus = 0; songOpen = false;
        stopNotesScrollModes();
        glass.cancelHold();
        if (p == Page::Notes) scrollTarget = scrollShown = 0;
        if (p == Page::Error) { errScrollTarget = errScrollShown = errScrollMax = 0; }
        if (p == Page::Prefs) prefsVisited = true;
    }
    void buttonsRow(const wchar_t* secondLabel, int secondId, const wchar_t* primLabel) {
        const float y = 476, h = 44;
        button(I_PRIMARY, primLabel, {RX + RW - 150, y, 150, h}, true);
        if (secondLabel) button(secondId, secondLabel, {RX + RW - 150 - 12 - 124, y, 124, h}, false);
    }

    // a small text link with a Liquid Glass hover pill & arrow (What's new, Customise)
    void linkRow(int id, const wchar_t* label, float top) {
        const float tw = g.textWidth(F_MEDIUM, 13.f, label);
        Rect lr{RX - 8.f, top, tw + 42.f, 26.f};
        const bool hv = hotspot(id, lr);
        const uint64_t gkey = (uint64_t)id + 100ULL;
        const glassfx::Pose gp = glass.pose(gkey, lr.x, lr.y, lr.w, lr.h, 13.f, 1.f, hv, false);
        if (gp.hoverT > 0.01f || gp.hasRipple) {
            g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, C({1, 1, 1, 0.06f * gp.hoverT}));
            g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, gp.w - 1.f, gp.h - 1.f, gp.r, C(gfx::withA(GOLD, 0.38f * gp.hoverT)), 1.f);
            drawSetupGlass(gkey, gp, false);
        }
        Color lc = gfx::lerp(INK2, GOLD, gp.hoverT);
        const float ax = RX + tw + 10.f + 3.f * gp.hoverT, base = gp.y + 17.5f;
        T(F_MEDIUM, 13.f, RX, base, label, lc);
        g.line(ax, base - 4.5f, ax + 12, base - 4.5f, C(lc), 1.4f); g.polyline({{ax + 8, base - 8.5f}, {ax + 12, base - 4.5f}, {ax + 8, base - 0.5f}}, false, C(lc), 1.4f);
        if (focus == id) g.strokeRoundRect(gp.x - 2, gp.y - 2, gp.w + 4, gp.h + 4, 15, C(gfx::withA(LILAC, 0.9f)), 1.6f);
    }
    // The Uninstall button: the same thing as Settings > Apps > Uninstall, with the same "Remove Meridian?" page.
    void beginUninstall() {
        if (!ex.found) return;
        // Opened as <install folder>\uninstall.exe: that file cannot delete itself while it runs, so a copy in %TEMP% takes over (as for Settings > Apps).
        if (inst::sameInstallDir(inst::parentDir(selfPath()), ex.dir) && startTempUninstaller(selfPath(), ex.dir, false, false)) { DestroyWindow(hwnd); return; }
        mode = Mode::Uninstall; targetDir = ex.dir; deleteSettings = false; uninstallFromSetup = true; cleaningOldFolder = false; cleanupFromDone = false;
        SetWindowTextW(hwnd, L"Uninstall Meridian");
        go(Page::Welcome);
    }
    void cancelUninstall() {
        mode = Mode::Install; deleteSettings = false;
        SetWindowTextW(hwnd, L"Meridian Setup  \xB7  Sonnet Edition");
        if (cleanupFromDone) {
            cleanupFromDone = false;
            cleaningOldFolder = false;
            pendingOldDir = savedDonePendingOldDir;
            summary = savedDoneSummary;
            fullNotes = savedDoneFullNotes;
            go(Page::Done);
            return;
        }
        uninstallFromSetup = false;
        cleaningOldFolder = false;
        go(Page::Welcome);
    }

    void pageWelcome(float dt) {
        if (mode == Mode::Uninstall) {
            const bool removingActive = !cleanupFromDone && (!ex.found || inst::sameInstallDir(targetDir, ex.dir));
            cleaningOldFolder = !removingActive;
            eyebrow(removingActive ? L"UNINSTALL" : L"CLEAN UP OLD FOLDER");
            T(F_SERIF, 48.f, RX, 114, removingActive ? L"Remove" : L"Clean up", INK);
            T(F_SERIF_I, 48.f, RX, 166, removingActive ? L"Meridian?" : L"old files?", GOLD);
            const wchar_t* leadTxt = removingActive
                ? L"This takes Meridian off your PC: its program files, shortcuts and start-up entry. If you made it your screen saver, your earlier one comes back."
                : L"This removes leftover Meridian files from the previous folder below. Your active Meridian installation and settings will not be touched.";
            float y = paragraph(F_LIGHT, 13.8f, RX, 198, RW, 20, leadTxt, INK2, 3);
            // Always show the target folder using path-aware wrapping with a bounded box so long paths never collide with toggle/buttons!
            const float boxY = y + 8.f;
            float pathFs = 11.f;
            auto dirLines = wrapTextSafe(F_MONO, pathFs, targetDir, RW - 24.f);
            if (dirLines.size() > 3) {
                pathFs = 9.8f;
                dirLines = wrapTextSafe(F_MONO, pathFs, targetDir, RW - 24.f);
            }
            const size_t maxVisibleLines = removingActive ? 4u : 5u;
            if (dirLines.size() > maxVisibleLines) {
                std::vector<std::wstring> capped;
                capped.push_back(dirLines[0]);
                if (maxVisibleLines >= 4) capped.push_back(dirLines[1]);
                capped.push_back(L"\x2026");
                capped.push_back(dirLines.back());
                dirLines = std::move(capped);
            }
            const float pathLH = pathFs < 10.5f ? 14.f : 16.f;
            const float boxH = std::min(removingActive ? 92.f : 110.f, 26.f + (float)std::max<size_t>(1, dirLines.size()) * pathLH);
            g.fillRoundRect(RX, boxY, RW, boxH, 10.f, C(PANEL));
            g.strokeRoundRect(RX + 0.5f, boxY + 0.5f, RW - 1.f, boxH - 1.f, 10.f, C(LINEC), 1.f);
            T(F_MONO_M, 9.5f, RX + 12.f, boxY + 15.f, L"FOLDER TO REMOVE", GOLD, Align::Left, 0.14f);
            g.pushClip(RX + 4.f, boxY + 18.f, RW - 8.f, std::max(14.f, boxH - 22.f));
            float dy = boxY + 31.f;
            for (const auto& dl : dirLines) { T(F_MONO, pathFs, RX + 12.f, dy, dl, INK); dy += pathLH; }
            g.popClip();
            const float ty = boxY + boxH + 14.f;
            if (removingActive) {
                toggleRow(I_T_DELSET, ty, L"Also delete my settings, places and notes", L"Leave this off to keep them for next time.", deleteSettings, dt);
                T(F_MONO, 9.8f, RX, ty + 54.f, L"YOUR OWN THEME PACKS ARE NEVER TOUCHED", INK3, Align::Left, 0.10f);
            } else {
                deleteSettings = false;
                T(F_MONO, 9.8f, RX, ty + 14.f, L"ACTIVE INSTALLATION & SETTINGS ARE UNTOUCHED", INK3, Align::Left, 0.08f);
                T(F_MONO, 9.8f, RX, ty + 32.f, L"YOUR OWN THEME PACKS ARE NEVER TOUCHED", INK3, Align::Left, 0.10f);
            }
            buttonsRow(L"Cancel", I_SECOND, removingActive ? L"Uninstall" : L"Clean up");
            songCorner(dt);
            return;
        }
        const bool up = ex.found;
        eyebrow(up ? L"UPDATE" : L"WELCOME");
        if (!userName.empty()) {
            T(F_SERIF, 50.f, RX, 120, up ? L"Welcome back," : greeting, INK);
            T(F_SERIF_I, 50.f, RX, 176, g.ellipsize(F_SERIF_I, 50.f, userName + L".", RW), GOLD);
        } else T(F_SERIF, 50.f, RX, 120, up ? L"Welcome back." : L"Welcome.", INK);
        const bool same = up && !ex.version.empty() && ex.version == VERSION_W &&
                          (ex.codename.empty() || _wcsicmp(ex.codename.c_str(), CODENAME_W) == 0);
        std::wstring lead = !up ? L"Meridian is a living sky for your desktop: the real Moon, the planets, the weather, and a quiet clock that keeps watch while you are away."
            : same ? std::wstring(L"Meridian ") + VERSION_W + L" (" + CODENAME_W + L") is already on this PC. Update restores its files and keeps your settings, places and notes."
                   : std::wstring(L"Meridian ") + (ex.version.empty() ? L"is" : ex.version + L" is") + L" installed on this PC. Update upgrades to " + VERSION_W + L" (" + CODENAME_W + L") while keeping your settings, places and notes.";
        float y = paragraph(F_LIGHT, 14.5f, RX, 214, RW, 22, lead, INK2, 4);
        y = paragraph(F_LIGHT, 13.f, RX, y + 6, RW, 19, up ? L"Customise changes the folder, shortcuts, away action, location and alerts. Uninstall removes Meridian."
                                                           : L"Installs just for you with no admin rights. Next, set away sleep/shut-down, optional location and alerts.", INK3, 3);
        const float metaY = std::min(402.f, std::max(y + 14.f, 382.f));
        T(F_MONO, 10.5f, RX, metaY, up ? L"INSTALLED IN" : L"INSTALLS TO", INK3, Align::Left, 0.14f);
        T(F_MONO, 11.2f, RX + 104, metaY, g.ellipsize(F_MONO, 11.2f, opt.dir, RW - 104), INK2);
        T(F_MONO, 10.f, RX, metaY + 24.f, L"MERIDIAN  \xB7  SONNET EDITION", INK3, Align::Left, 0.10f);
        T(F_MONO, 10.f, RX, metaY + 41.f, g.ellipsize(F_MONO, 10.f, L"UNSIGNED — WINDOWS MAY ASK TO CONFIRM", RW, 0.07f), INK3, Align::Left, 0.07f);
        if (up) {                                                        // already installed: Update and Uninstall, the other two as links
            button(I_PRIMARY, L"Update", {RX + RW - 150, 476, 150, 44}, true);
            button(I_UNINSTALL, L"Uninstall", {RX + RW - 150 - 12 - 124, 476, 124, 44}, false);
            linkRow(I_LINK_CUSTOM, L"Customise", 465);
            linkRow(I_LINK_NOTES, L"What's new", 495);
        } else {
            buttonsRow(L"Customise", I_SECOND, L"Next");
            linkRow(I_LINK_NOTES, L"What's new", 485);
        }
    }

    void pageCustomise(float dt) {
        eyebrow(L"MAKE IT YOURS");
        T(F_SERIF, 40.f, RX, 108, L"Make it yours.", INK);
        T(F_LIGHT, 14.f, RX, 136, g.ellipsize(F_LIGHT, 14.f, L"You can change any of this later by running setup again.", RW), INK2);
        T(F_MONO, 10.5f, RX, 168, L"INSTALL TO", INK3, Align::Left, 0.16f);
        Rect pill{RX, 176, RW, 38};
        g.fillRoundRect(pill.x, pill.y, pill.w, pill.h, 19, C(PANEL));
        g.strokeRoundRect(pill.x + 0.5f, pill.y + 0.5f, pill.w - 1, pill.h - 1, 19, C(LINEC), 1.f);
        {   // a small folder
            float fx = pill.x + 16, fy = pill.y + 12;
            g.fillRoundRect(fx, fy, 9, 5, 1.5f, C(gfx::withA(GOLD, 0.85f)));
            g.fillRoundRect(fx, fy + 2.5f, 18, 11, 2.5f, C(gfx::withA(GOLD, 0.95f)));
        }
        T(F_MONO, 12.f, pill.x + 45, pill.y + 24, g.ellipsize(F_MONO, 12.f, opt.dir, RW - 45 - 104), INK);
        button(I_CHANGE, L"Change", {pill.x + RW - 92, pill.y + 5, 84, 28}, false);

        float y = 230;
        toggleRow(I_T_START, y, L"Start menu shortcut", L"Find Meridian in the Start menu.", opt.startMenu, dt); y += 38;
        toggleRow(I_T_DESK, y, L"Desktop shortcut", L"A Meridian icon on your desktop.", opt.desktop, dt); y += 38;
        toggleRow(I_T_RUN, y, L"Open when I sign in", L"Starts with Windows. Switch it off any time in Meridian's right-click menu.", opt.runAtLogon, dt); y += 38;
        y += 20;
        T(F_MEDIUM, 14.f, RX, y + 20, L"Extra tabs", INK);
        chip(I_T_GTA,  {RX + 124, y + 2,  178, 28}, L"GTA VI",    opt.gta,       dt);
        chip(I_T_HAL,  {RX + 314, y + 2,  178, 28}, L"Halloween", opt.halloween, dt);
        chip(I_T_XMAS, {RX + 124, y + 38, 178, 28}, L"Christmas", opt.christmas, dt);
        chip(I_T_NY,   {RX + 314, y + 38, 178, 28}, L"New Year",  opt.newyear,   dt);
        buttonsRow(L"Back", I_BACK, L"Next");
        songCorner(dt);
    }

    // ---------------------------------------------------------------- While you're away: Meridian on after no use, then the PC to sleep
    // - minus / number / plus with spacious Liquid Glass presets, zero text overlap
    void stepperRow(int idMinus, int idPlus, int chipBase, float cy, const wchar_t* label, int value, const int* presets, float sa, float dt, Rect& area) {
        (void)dt;
        if (sa <= 0.01f) { area = {0, 0, 0, 0}; return; }
        float save = alpha; alpha = save * sa;
        area = {RX, cy - 18, RW, 36};
        T(F_LIGHT, 13.f, RX, cy + 4.5f, g.ellipsize(F_LIGHT, 13.f, label, 124.f), INK2);
        auto round = [&](int id, float cx, bool plus) {
            Rect r{cx - 13, cy - 13, 26, 26};
            const bool hv = sa > 0.9f ? hotspot(id, r) : false;
            const uint64_t gkey = (uint64_t)id + 100ULL;
            const glassfx::Pose gp = glass.pose(gkey, r.x, r.y, r.w, r.h, 13.f, 1.f, hv, false);
            const float gcx = gp.x + gp.w * 0.5f, gcy = gp.y + gp.h * 0.5f;
            g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, C({1, 1, 1, 0.065f + 0.09f * gp.hoverT}));
            g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, gp.w - 1, gp.h - 1, gp.r, C(gfx::lerp({0.7f, 0.76f, 0.95f, 0.25f}, gfx::withA(GOLD, 0.80f), gp.rimBoost * 0.75f)), 1.f);
            drawSetupGlass(gkey, gp, false);
            g.line(gcx - 4.5f, gcy, gcx + 4.5f, gcy, C(INK), 1.5f);
            if (plus) g.line(gcx, gcy - 4.5f, gcx, gcy + 4.5f, C(INK), 1.5f);
            if (focus == id) g.strokeCircle(gcx, gcy, 16, C(gfx::withA(LILAC, 0.9f)), 1.6f);
        };
        round(idMinus, RX + 142, false); round(idPlus, RX + 214, true);
        wchar_t b[16]; swprintf(b, 16, L"%d", value);
        T(F_SERIF, 25.f, RX + 178, cy + 8.5f, b, INK, Align::Center);
        T(F_LIGHT, 12.f, RX + 234, cy + 4.5f, L"min", INK3);
        const float cw = 44.f, cgap = 6.f;
        const float cx0 = RX + RW - (4.f * cw + 3.f * cgap);
        const int slideSlot = (chipBase == I_CHIP0) ? (int)glassfx::SLIDE_TIMER_PRESET : (int)glassfx::SLIDE_FOCUS_PRESET;
        int actIdx = -1;
        float actX = 0.f;
        for (int i = 0; i < 4; ++i) if (value == presets[i]) { actIdx = i; actX = cx0 + i * (cw + cgap); break; }
        const glassfx::SlidePose sp = glass.stepSlide(slideSlot, actIdx >= 0, actX, cw, (float)W, (float)H);
        const bool slideArrived = actIdx >= 0 && sp.visible && sp.alpha > 0.85f && std::fabs(sp.x - actX) < 3.f;
        glassfx::Pose poses[4];
        uint64_t keys[4];
        for (int i = 0; i < 4; ++i) {
            const int id = chipBase + i;
            Rect r{cx0 + i * (cw + cgap), cy - 13, cw, 26};
            const bool hv = sa > 0.9f ? hotspot(id, r) : false;
            keys[i] = (uint64_t)id + 100ULL;
            poses[i] = glass.pose(keys[i], r.x, r.y, r.w, r.h, 13.f, 1.f, hv, false);
        }
        for (int i = 0; i < 4; ++i) {
            const bool isAct = i == actIdx && slideArrived;
            if (!isAct) {
                const glassfx::Pose& gp = poses[i];
                g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, C(gfx::lerp(PANEL, {1, 1, 1, 0.11f}, gp.hoverT)));
                g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, gp.w - 1, gp.h - 1, gp.r, C(LINEC), 1.f);
                drawSetupGlass(keys[i], gp, false);
            }
        }
        if (sp.visible && sp.alpha > 0.01f) {
            const float sy = (slideArrived && actIdx >= 0) ? poses[actIdx].y : (cy - 13.f);
            const float sh = (slideArrived && actIdx >= 0) ? poses[actIdx].h : 26.f;
            const float sx = (slideArrived && actIdx >= 0) ? poses[actIdx].x : sp.x;
            const float sw = (slideArrived && actIdx >= 0) ? poses[actIdx].w : sp.w;
            const float sr = sh * 0.5f;
            g.fillRoundRect(sx, sy, sw, sh, sr, C(gfx::withA(GOLD, 0.22f * sp.alpha)));
            g.strokeRoundRect(sx + 0.5f, sy + 0.5f, sw - 1.f, sh - 1.f, sr, C(gfx::withA(GOLD, 0.85f * sp.alpha)), 1.f);
            if (slideArrived && actIdx >= 0) drawSetupGlass(keys[actIdx], poses[actIdx], true);
        }
        for (int i = 0; i < 4; ++i) {
            const glassfx::Pose& gp = poses[i];
            const bool isAct = i == actIdx;
            wchar_t n[8]; swprintf(n, 8, L"%d", presets[i]);
            T(F_MEDIUM, 12.5f, gp.x + gp.w * 0.5f, gp.y + gp.h * 0.5f + g.capHeight(F_MEDIUM, 12.5f) * 0.5f, n,
              isAct ? GOLD : gfx::lerp(INK2, INK, gp.hoverT * 0.75f), Align::Center);
            if (focus == chipBase + i) g.strokeRoundRect(gp.x - 3, gp.y - 3, gp.w + 6, gp.h + 6, 16, C(gfx::withA(LILAC, 0.9f)), 1.6f);
        }
        alpha = save;
    }
    static std::wstring minutesText(int m) { return std::to_wstring(m) + (m == 1 ? L" minute" : L" minutes"); }

    // - the little picture of what happens when (modern frosted glass card, fits cleanly above buttonsRow)
    void timeline(float py, float dt) {
        const Rect pr{RX, py, RW, 138};
        g.fillRoundRect(pr.x, pr.y, pr.w, pr.h, 16, C(PANEL));
        g.strokeRoundRect(pr.x + 0.5f, pr.y + 0.5f, pr.w - 1, pr.h - 1, 16, C(LINEC), 1.f);
        T(F_MONO, 10.f, RX + 20, py + 20, L"HOW IT PLAYS OUT", INK3, Align::Left, 0.16f);
        const bool on = opt.saver, sl = opt.saver && opt.sleep, shut = sl && opt.sleepShutdown;
        const int n1 = opt.saverMinutes, n2 = opt.sleepMinutes, total = n1 + n2;
        const float x0 = RX + 22, x1 = RX + RW - 22, bw = x1 - x0, by = py + 47, bh = 6;
        const Color endCol = shut ? rgb(0xFF9F7A) : LILAC;
        float f1 = sl ? std::max(0.22f, std::min(0.78f, (float)n1 / (float)total)) : 0.45f;
        if (tlF < 0) tlF = f1;
        animTo(tlF, f1, dt, 9.f); animTo(tlEnd, sl ? 1.f : 0.f, dt, 9.f);
        const float px = x0 + bw * tlF;
        g.fillRoundRect(x0, by, bw, bh, 3, C({1, 1, 1, 0.08f}));
        if (on) {
            float gx = px, gw = x1 - px;
            g.fillRoundRect(x0, by, px - x0, bh, 3, C({0.7f, 0.76f, 0.95f, 0.22f}));
            g.fillRoundRect(gx, by, gw, bh, 3, C(gfx::lerp(GOLD2, shut ? rgb(0xFF9F7A) : GOLD, 0.5f)));
            g.glow(px, by + bh / 2, 15, GOLD, 0.55f * alpha);
            g.fillCircle(px, by + bh / 2, 5.5f, C(GOLD)); g.fillCircle(px, by + bh / 2, 2.2f, C(DARKINK));
            if (tlEnd > 0.01f) { float s0 = alpha; alpha = s0 * tlEnd; g.fillCircle(x1, by + bh / 2, 6.5f, C(rgb(0x1E2150))); g.strokeCircle(x1, by + bh / 2, 6.5f, C(endCol), 1.6f); alpha = s0; }
            if (tlEnd < 0.99f) { float s0 = alpha; alpha = s0 * (1 - tlEnd); g.polyline({{x1 - 7, by + bh / 2 - 5}, {x1, by + bh / 2}, {x1 - 7, by + bh / 2 + 5}}, false, C(GOLD), 1.6f); alpha = s0; }
            std::wstring a = L"MERIDIAN ON  \xB7  " + std::to_wstring(n1) + L" MIN";
            float hw = g.textWidth(F_MONO_M, 10.f, a, 0.12f) / 2, cx = std::max(x0 + hw, std::min(x1 - hw, px));
            T(F_MONO_M, 10.f, cx, by - 10, a, GOLD, Align::Center, 0.12f);
            T(F_MONO, 10.f, x0, by + 22, L"NO ONE AT THE PC", INK3, Align::Left, 0.1f);
            if (sl) {
                float s0 = alpha; alpha = s0 * tlEnd;
                const std::wstring endTxt = (shut ? L"PC SHUTS DOWN  \xB7  " : L"PC SLEEPS  \xB7  ") + std::to_wstring(total) + L" MIN IN ALL";
                T(F_MONO, 10.f, x1, by + 22, endTxt, endCol, Align::Right, 0.1f);
                alpha = s0;
            } else {
                float s0 = alpha; alpha = s0 * (1 - tlEnd);
                T(F_MONO, 10.f, x1, by + 22, L"UNTIL YOU ARE BACK", INK3, Align::Right, 0.1f);
                alpha = s0;
            }
        } else {
            T(F_MONO, 10.f, x0, by + 22, L"NOTHING HAPPENS ON ITS OWN", INK3, Align::Left, 0.1f);
        }
        std::wstring s;
        if (!on) s = L"Meridian only opens when you start it. Turn the first switch on to have it appear by itself when you are away.";
        else if (shut) s = L"Meridian turns on after " + minutesText(n1) + L" without use. If nobody is back within " + std::to_wstring(n2) + L" more (" + std::to_wstring(total) + L" in all), it closes and the PC shuts down.";
        else if (sl) s = L"Meridian turns on after " + minutesText(n1) + L" without use. If nobody is back within " + std::to_wstring(n2) + L" more (" + std::to_wstring(total) + L" in all), it closes and the PC goes to sleep.";
        else s = L"Meridian turns on after " + minutesText(n1) + L" without use and stays on until you press a key or move the mouse.";
        paragraph(F_LIGHT, 11.6f, RX + 20, py + 89, RW - 40, 15.5f, s, INK2, 3);
    }

    void pageAway(float dt) {
        eyebrow(L"WHILE YOU ARE AWAY");
        T(F_SERIF, 38.f, RX, 102, L"While you're away.", INK);
        T(F_LIGHT, 13.2f, RX, 126, g.ellipsize(F_LIGHT, 13.2f, L"Let Meridian keep watch, then sleep or shut down if nobody returns.", RW), INK2);
        float y = 140;
        toggleRow(I_T_SAVER, y, L"Turn Meridian on when I am away", L"It becomes your screen saver. Any key or click closes it.", opt.saver, dt); y += 38;
        static const int presetsA[4] = {5, 10, 15, 30}, presetsB[4] = {30, 60, 90, 120};
        float sa1 = easeOut(stepAnim), sa2 = easeOut(stepAnim2);
        if (sa1 > 0.01f) stepperRow(I_MINUS, I_PLUS, I_CHIP0, y + 18, L"After no use for", opt.saverMinutes, presetsA, sa1, dt, stepArea1); else stepArea1 = {0, 0, 0, 0};
        y += 36 * sa1;
        const wchar_t* sleepSub = !opt.saver
            ? L"Switch the first one on first: the timer starts when Meridian appears."
            : (opt.sleepShutdown ? L"Meridian closes and the PC shuts down if nobody comes back." : L"Meridian closes and the PC sleeps if nobody comes back.");
        toggleRow(I_T_SLEEP, y, L"Then sleep or shut down the PC", sleepSub, opt.sleep && opt.saver, dt, opt.saver); y += 38;
        if (sa2 > 0.01f) {
            // Compact Sleep (default) / Shut down pill row
            const float keepA = alpha;
            alpha = keepA * sa2;
            const float ay = y + 14.f;
            T(F_LIGHT, 12.2f, RX, ay + 4.f, L"When time is up", INK2);
            auto actionPill = [&](int id, float px, float pw, const wchar_t* lbl, bool active, Color accentC) {
                Rect r{px, ay - 12.f, pw, 25.f};
                const bool hv = sa2 > 0.9f ? hotspot(id, r) : false;
                const uint64_t gk = (uint64_t)id + 100ULL;
                const glassfx::Pose gp = glass.pose(gk, r.x, r.y, r.w, r.h, 12.5f, 1.f, hv, false);
                g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, C(active ? gfx::withA(accentC, 0.22f) : gfx::lerp(PANEL, {1, 1, 1, 0.11f}, gp.hoverT)));
                g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, gp.w - 1.f, gp.h - 1.f, gp.r, C(active ? gfx::withA(accentC, 0.85f) : LINEC), 1.f);
                drawSetupGlass(gk, gp, active);
                T(F_MEDIUM, 12.0f, gp.x + gp.w * 0.5f, gp.y + gp.h * 0.5f + g.capHeight(F_MEDIUM, 12.0f) * 0.5f,
                  lbl, active ? accentC : gfx::lerp(INK2, INK, gp.hoverT * 0.75f), Align::Center);
                if (focus == id) g.strokeRoundRect(gp.x - 3.f, gp.y - 3.f, gp.w + 6.f, gp.h + 6.f, 15.f, C(gfx::withA(LILAC, 0.9f)), 1.6f);
            };
            actionPill(I_ACT_SLEEP, RX + 128.f, 82.f, L"Sleep", !opt.sleepShutdown, GOLD);
            actionPill(I_ACT_SHUTDOWN, RX + 218.f, 102.f, L"Shut down", opt.sleepShutdown, rgb(0xFF9F7A));
            T(F_LIGHT, 10.8f, RX + RW, ay + 3.5f,
              opt.sleepShutdown ? L"Asks to save open apps" : L"Default",
              INK3, Align::Right);
            alpha = keepA;
            y += 30.f * sa2;
            stepperRow(I_MINUS2, I_PLUS2, I_CHIP4, y + 18, opt.sleepShutdown ? L"Shut down after" : L"Sleep after", opt.sleepMinutes, presetsB, sa2, dt, stepArea2);
        } else {
            stepArea2 = {0, 0, 0, 0};
        }
        timeline(324, dt);
        buttonsRow(L"Back", I_BACK, L"Next");
        songCorner(dt);
    }

    static int stormStepNext(int cur, int dir) {
        static const int kSteps[6] = {300, 500, 1000, 1500, 2500, 4000};
        int best = 0;
        for (int i = 0; i < 6; ++i) if (std::abs(kSteps[i] - cur) < std::abs(kSteps[best] - cur)) best = i;
        return kSteps[std::max(0, std::min(5, best + dir))];
    }

    // Opt-in Location / System GPS, Earthquake Alerts, and Named Tropical Storms + radius
    void pagePrefs(float dt) {
        eyebrow(L"LOCATION & ALERTS");
        T(F_SERIF, 38.f, RX, 104, L"Place & alerts.", INK);
        T(F_LIGHT, 13.0f, RX, 128, g.ellipsize(F_LIGHT, 13.0f, L"Optional. Everything stays on this PC; change anytime in Settings.", RW), INK2);

        // ---- Card A: Opt-in Location / Windows GPS (y = 142..246)
        {
            const Rect cr{RX, 142.f, RW, 104.f};
            g.fillRoundRect(cr.x, cr.y, cr.w, cr.h, 14.f, C(PANEL));
            g.strokeRoundRect(cr.x + 0.5f, cr.y + 0.5f, cr.w - 1.f, cr.h - 1.f, 14.f, C(LINEC), 1.f);

            // Top inline toggle: Use Windows GPS (off by default)
            const Rect gpsR{RX + 14.f, 146.f, RW - 28.f, 38.f};
            const bool gpsHv = !locBusy ? hotspot(I_T_GPS, gpsR) : false;
            const uint64_t gkey = (uint64_t)I_T_GPS + 100ULL;
            const float tx = gpsR.x + gpsR.w - 42.f, ty = gpsR.y + 8.f;
            const glassfx::Pose gp = !locBusy ? glass.pose(gkey, tx, ty, 42.f, 22.f, 11.f, 1.f, gpsHv, false)
                                              : glassfx::Pose{tx, ty, 42.f, 22.f, 11.f, 0, 0, 0, 0, 0, false};
            const glassfx::TogglePose tp = glass.stepToggle(gkey, opt.prefs.useGps);
            if (!locBusy && gp.hoverT > 0.01f) g.fillRoundRect(gpsR.x - 6.f, gpsR.y, gpsR.w + 12.f, gpsR.h, 10.f, C({1, 1, 1, 0.045f * gp.hoverT}));
            T(F_MEDIUM, 13.4f, gpsR.x, gpsR.y + 15.5f, g.ellipsize(F_MEDIUM, 13.4f, L"Use Windows GPS for location", gpsR.w - 54.f), INK);
            T(F_LIGHT, 11.0f, gpsR.x, gpsR.y + 30.5f, g.ellipsize(F_LIGHT, 11.0f, L"High-accuracy GPS / Wi-Fi (off = quick IP lookup, or skip)", gpsR.w - 54.f), INK3);
            const Color trackC = gfx::lerp({1, 1, 1, 0.12f + 0.05f * gp.hoverT}, GOLD, tp.pos);
            g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, C(trackC));
            if (tp.pos < 0.99f) g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, gp.w - 1.f, gp.h - 1.f, gp.r, C(gfx::mulA(LINEC, 1.f - tp.pos)), 1.f);
            drawSetupGlass(gkey, gp, tp.pos > 0.5f);
            const float rBase = std::max(4.f, gp.h * 0.5f - 2.5f);
            const float travel = std::max(0.f, gp.w - gp.h);
            const float kcx = gp.x + gp.h * 0.5f + travel * tp.pos, kcy = gp.y + gp.h * 0.5f;
            const float kw = std::min(gp.w - 5.f, 2.f * rBase + 5.5f * tp.stretch + 1.5f * gp.holdT);
            const float kh = std::max(6.f, 2.f * rBase - 1.4f * tp.stretch);
            const float kx = std::max(gp.x + 2.5f, std::min(gp.x + gp.w - 2.5f - kw, kcx - kw * 0.5f));
            g.fillRoundRect(kx, kcy - kh * 0.5f, kw, kh, kh * 0.5f, C(gfx::lerp(gfx::lerp(INK2, INK, gp.hoverT), DARKINK, tp.pos)));
            if (focus == I_T_GPS) g.strokeRoundRect(gpsR.x - 6.f, gpsR.y, gpsR.w + 12.f, gpsR.h, 10.f, C(gfx::withA(LILAC, 0.9f)), 1.6f);

            g.line(RX + 14.f, 187.f, RX + RW - 14.f, 187.f, C({0.6f, 0.67f, 0.88f, 0.10f}), 1.f, false);

            // Bottom row: current place status + Find location button
            const float btnW = 122.f, btnH = 34.f;
            const float statusMaxW = RW - 28.f - btnW - 14.f;
            T(F_MONO_M, 9.5f, RX + 14.f, 204.f, L"YOUR PLACE  \xB7  INSTANT WEATHER ON LAUNCH", INK3, Align::Left, 0.10f);
            if (locBusy) {
                const int dots = ((int)(nowSec() * 3.0)) % 4;
                std::wstring msg = opt.prefs.useGps ? L"Asking Windows Location" : L"Finding your place";
                for (int i = 0; i < dots; ++i) msg += L".";
                T(F_MEDIUM, 12.6f, RX + 14.f, 226.f, g.ellipsize(F_MEDIUM, 12.6f, msg, statusMaxW), GOLD);
            } else if (!locErr.empty()) {
                T(F_LIGHT, 11.4f, RX + 14.f, 226.f, g.ellipsize(F_LIGHT, 11.4f, locErr, statusMaxW), rgb(0xFF9F7A));
            } else if (opt.prefs.hasLocation && !opt.prefs.locName.empty()) {
                std::wstring place = inst::widen(opt.prefs.locName);
                if (!opt.prefs.locCountry.empty()) place += L", " + inst::widen(opt.prefs.locCountry);
                if (!opt.prefs.locSource.empty()) place += L"  \xB7  " + inst::widen(opt.prefs.locSource);
                checkMark(RX + 20.f, 222.f, GOLD);
                T(F_MEDIUM, 12.6f, RX + 34.f, 226.f, g.ellipsize(F_MEDIUM, 12.6f, place, statusMaxW - 20.f), INK);
            } else {
                T(F_LIGHT, 12.0f, RX + 14.f, 226.f, g.ellipsize(F_LIGHT, 12.0f, L"Not set yet — press Find location, or skip to set later", statusMaxW), INK3);
            }
            const std::wstring btnLabel = locBusy ? L"Cancel" : (opt.prefs.hasLocation ? L"Re-detect" : L"Find location");
            button(I_FIND_LOC, btnLabel, {RX + RW - 14.f - btnW, 198.f, btnW, btnH}, !locBusy && !opt.prefs.hasLocation);
        }

        // ---- Section B: Opt-in Earthquake Alerts (y = 258..330)
        toggleRow(I_T_QUAKE, 258.f, L"Earthquake alert service", L"Fast 60s USGS feed, filtered locally on this PC. Off by default.", opt.prefs.quakeWatch, dt);
        {
            const float keepA = alpha;
            const bool qOn = opt.prefs.quakeWatch;
            if (!qOn) alpha = keepA * 0.42f;
            const float cy = 314.f;
            T(F_LIGHT, 12.2f, RX, cy + 4.f, L"Radius (km)", INK2);
            static const int qRad[4] = {250, 500, 1000, 2000};
            const float cw = 48.f, cgap = 6.f;
            float cx = RX + 84.f;
            for (int i = 0; i < 4; ++i) {
                const int id = I_QCHIP0 + i;
                Rect r{cx, cy - 12.f, cw, 25.f};
                const bool hv = qOn ? hotspot(id, r) : false;
                const bool act = opt.prefs.quakeRadiusKm == qRad[i];
                const uint64_t gk = (uint64_t)id + 100ULL;
                const glassfx::Pose gp = qOn ? glass.pose(gk, r.x, r.y, r.w, r.h, 12.5f, 1.f, hv, false)
                                             : glassfx::Pose{r.x, r.y, r.w, r.h, 12.5f, 0, 0, 0, 0, 0, false};
                g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, C(act ? gfx::withA(GOLD, 0.20f) : gfx::lerp(PANEL, {1, 1, 1, 0.11f}, gp.hoverT)));
                g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, gp.w - 1.f, gp.h - 1.f, gp.r, C(act ? gfx::withA(GOLD, 0.80f) : LINEC), 1.f);
                if (qOn) drawSetupGlass(gk, gp, act);
                T(F_MEDIUM, 11.8f, gp.x + gp.w * 0.5f, gp.y + gp.h * 0.5f + g.capHeight(F_MEDIUM, 11.8f) * 0.5f,
                  std::to_wstring(qRad[i]), act ? GOLD : gfx::lerp(INK2, INK, gp.hoverT * 0.75f), Align::Center);
                if (qOn && focus == id) g.strokeRoundRect(gp.x - 3.f, gp.y - 3.f, gp.w + 6.f, gp.h + 6.f, 15.f, C(gfx::withA(LILAC, 0.9f)), 1.6f);
                cx += cw + cgap;
            }
            // Right-aligned WEA siren chip
            const Rect sChip{RX + RW - 114.f, cy - 13.f, 114.f, 27.f};
            if (qOn) {
                chip(I_T_QSOUND, sChip, L"Alert siren", opt.prefs.quakeSound, dt);
            } else {
                g.fillRoundRect(sChip.x, sChip.y, sChip.w, sChip.h, 13.5f, C(PANEL));
                g.strokeRoundRect(sChip.x + 0.5f, sChip.y + 0.5f, sChip.w - 1.f, sChip.h - 1.f, 13.5f, C(LINEC), 1.f);
                g.strokeCircle(sChip.x + 15.f, sChip.y + sChip.h * 0.5f, 5.5f, C(INK3), 1.3f);
                if (opt.prefs.quakeSound) g.fillCircle(sChip.x + 15.f, sChip.y + sChip.h * 0.5f, 3.0f, C(GOLD));
                T(F_MEDIUM, 12.2f, sChip.x + 28.f, sChip.y + sChip.h * 0.5f + g.capHeight(F_MEDIUM, 12.2f) * 0.5f, L"Alert siren", INK2);
            }
            alpha = keepA;
        }

        // ---- Section C: Opt-in Named Tropical Storms + Radius (y = 344..456)
        toggleRow(I_T_STORM, 344.f, L"Track named storms near me", L"Cyclone, typhoon or hurricane name, distance and direction.", opt.prefs.stormWatch, dt);
        {
            const float keepA = alpha;
            const bool sOn = opt.prefs.stormWatch;
            if (!sOn) alpha = keepA * 0.42f;
            const float cy = 404.f;
            stormStepArea = sOn ? Rect{RX, cy - 18.f, RW, 36.f} : Rect{0, 0, 0, 0};
            T(F_LIGHT, 12.2f, RX, cy + 4.f, L"Storm radius", INK2);
            auto roundBtn = [&](int id, float cx, bool plus) {
                Rect r{cx - 13.f, cy - 13.f, 26.f, 26.f};
                const bool hv = sOn ? hotspot(id, r) : false;
                const uint64_t gk = (uint64_t)id + 100ULL;
                const glassfx::Pose gp = sOn ? glass.pose(gk, r.x, r.y, r.w, r.h, 13.f, 1.f, hv, false)
                                             : glassfx::Pose{r.x, r.y, r.w, r.h, 13.f, 0, 0, 0, 0, 0, false};
                const float gcx = gp.x + gp.w * 0.5f, gcy = gp.y + gp.h * 0.5f;
                g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, C({1, 1, 1, 0.065f + 0.09f * gp.hoverT}));
                g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, gp.w - 1.f, gp.h - 1.f, gp.r, C(gfx::lerp({0.7f, 0.76f, 0.95f, 0.25f}, gfx::withA(GOLD, 0.80f), gp.rimBoost * 0.75f)), 1.f);
                if (sOn) drawSetupGlass(gk, gp, false);
                g.line(gcx - 4.5f, gcy, gcx + 4.5f, gcy, C(INK), 1.5f);
                if (plus) g.line(gcx, gcy - 4.5f, gcx, gcy + 4.5f, C(INK), 1.5f);
                if (sOn && focus == id) g.strokeCircle(gcx, gcy, 16.f, C(gfx::withA(LILAC, 0.9f)), 1.6f);
            };
            roundBtn(I_SMINUS, RX + 114.f, false);
            roundBtn(I_SPLUS, RX + 204.f, true);
            T(F_SERIF, 22.f, RX + 159.f, cy + 7.5f, std::to_wstring(opt.prefs.stormRadiusKm), INK, Align::Center);
            T(F_LIGHT, 11.5f, RX + 224.f, cy + 4.f, L"km", INK3);

            static const int sPresets[4] = {500, 1000, 1500, 2500};
            const float cw = 50.f, cgap = 6.f;
            float cx = RX + RW - (4.f * cw + 3.f * cgap);
            for (int i = 0; i < 4; ++i) {
                const int id = I_SCHIP0 + i;
                Rect r{cx, cy - 12.f, cw, 25.f};
                const bool hv = sOn ? hotspot(id, r) : false;
                const bool act = opt.prefs.stormRadiusKm == sPresets[i];
                const uint64_t gk = (uint64_t)id + 100ULL;
                const glassfx::Pose gp = sOn ? glass.pose(gk, r.x, r.y, r.w, r.h, 12.5f, 1.f, hv, false)
                                             : glassfx::Pose{r.x, r.y, r.w, r.h, 12.5f, 0, 0, 0, 0, 0, false};
                g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, C(act ? gfx::withA(GOLD, 0.20f) : gfx::lerp(PANEL, {1, 1, 1, 0.11f}, gp.hoverT)));
                g.strokeRoundRect(gp.x + 0.5f, gp.y + 0.5f, gp.w - 1.f, gp.h - 1.f, gp.r, C(act ? gfx::withA(GOLD, 0.80f) : LINEC), 1.f);
                if (sOn) drawSetupGlass(gk, gp, act);
                T(F_MEDIUM, 11.8f, gp.x + gp.w * 0.5f, gp.y + gp.h * 0.5f + g.capHeight(F_MEDIUM, 11.8f) * 0.5f,
                  std::to_wstring(sPresets[i]), act ? GOLD : gfx::lerp(INK2, INK, gp.hoverT * 0.75f), Align::Center);
                if (sOn && focus == id) g.strokeRoundRect(gp.x - 3.f, gp.y - 3.f, gp.w + 6.f, gp.h + 6.f, 15.f, C(gfx::withA(LILAC, 0.9f)), 1.6f);
                cx += cw + cgap;
            }
            alpha = keepA;
        }

        // Dynamic concise summary line above buttons
        std::wstring note;
        if (opt.prefs.quakeWatch && opt.prefs.stormWatch) {
            note = L"Watching earthquakes within " + std::to_wstring(opt.prefs.quakeRadiusKm) + L" km and named storms within " + std::to_wstring(opt.prefs.stormRadiusKm) + L" km.";
        } else if (opt.prefs.quakeWatch) {
            note = L"Watching M4.5+ earthquakes within " + std::to_wstring(opt.prefs.quakeRadiusKm) + L" km (USGS, filtered locally).";
        } else if (opt.prefs.stormWatch) {
            note = L"Watching named cyclones, typhoons and hurricanes within " + std::to_wstring(opt.prefs.stormRadiusKm) + L" km.";
        } else {
            note = L"Optional alert services stay off until you switch them on here or in Meridian Settings.";
        }
        T(F_LIGHT, 11.5f, RX, 448.f, g.ellipsize(F_LIGHT, 11.5f, note, RW), INK3);

        buttonsRow(L"Back", I_BACK, ex.found ? L"Update" : L"Install");
        songCorner(dt);
    }

    void layoutNotes() {
        const float w = RW - 42 - 20;
        if (std::fabs(nlayoutW - w) < 0.1f && !nitems.empty()) return;
        nitems.clear(); nlayoutW = w; float y = 0;
        for (auto& s : notes) {
            if (y > 0) y += 18;
            nitems.push_back({0, y, s.title, {}}); y += 28;
            for (auto& b : s.bullets) { auto lines = g.wrap(F_LIGHT, 13.f, b, w, 0, 99); nitems.push_back({1, y, b, lines}); y += lines.size() * 19.f + 9; }
        }
        notesH = y;
    }
    void pageNotes(float dt) {
        eyebrow(L"WHAT'S NEW");
        T(F_SERIF, 40.f, RX, 108, L"What's new.", INK);
        T(F_LIGHT, 13.8f, RX, 136, g.ellipsize(F_LIGHT, 13.8f, L"Newest first. Scroll with wheel, middle-click or drag the glass slider.", RW), INK2);
        layoutNotes();
        notesView = {RX, 152, RW, 304};
        g.fillRoundRect(notesView.x, notesView.y, notesView.w, notesView.h, 16, C(PANEL));
        g.strokeRoundRect(notesView.x + 0.5f, notesView.y + 0.5f, notesView.w - 1, notesView.h - 1, 16, C(LINEC), 1.f);
        scrollMax = std::max(0.f, notesH + 32 - notesView.h);
        if (midScrollActive && scrollMax > 0.f && mx >= 0.f && my >= 0.f) {
            const float dy = my - midScrollOriginY;
            if (std::fabs(dy) > 10.f) {
                const float mag = std::fabs(dy) - 10.f;
                const float spd = (dy > 0.f ? 1.f : -1.f) * std::min(1600.f, mag * 6.f + mag * mag * 0.03f);
                scrollTarget = std::max(0.f, std::min(scrollMax, scrollTarget + spd * dt));
            }
        }
        scrollTarget = std::max(0.f, std::min(scrollMax, scrollTarget));
        if (notesScrollDrag) scrollShown = scrollTarget;
        else animTo(scrollShown, scrollTarget, dt, 16.f);
        g.pushClip(notesView.x + 1, notesView.y + 2, notesView.w - 22, notesView.h - 4);
        const float top = notesView.y + 18 - scrollShown;
        for (auto& it : nitems) {
            float yy = top + it.y;
            if (yy > notesView.y + notesView.h + 10 || yy + it.lines.size() * 19.f + 30 < notesView.y - 10) continue;
            if (it.kind == 0) {
                T(F_MONO_M, 11.f, RX + 18, yy + 12, g.ellipsize(F_MONO_M, 11.f, it.text, RW - 54, 0.14f), GOLD, Align::Left, 0.14f);
                g.line(RX + 18, yy + 20, RX + RW - 28, yy + 20, C({0.6f, 0.67f, 0.88f, 0.14f}), 1.f, false);
            } else {
                g.fillCircle(RX + 21, yy + 8.5f, 2.f, C(gfx::withA(INK3, 0.9f)));
                float ly = yy + 13;
                for (auto& l : it.lines) { T(F_LIGHT, 13.f, RX + 34, ly, l, INK2); ly += 19; }
            }
        }
        g.popClip();
        if (scrollMax > 0) {
            const float bw = 9.f, bx = notesView.x + notesView.w - 15.f, by = notesView.y + 10.f, bh = notesView.h - 20.f;
            const float tb = std::max(34.f, bh * notesView.h / std::max(notesView.h, notesH + 32.f));
            const float ty = by + (bh - tb) * (scrollShown / scrollMax);
            notesBar = {bx, by, bw, bh}; notesThumbY = ty; notesThumbH = tb;
            const bool trackHv = (mx >= bx - 8 && mx <= bx + bw + 8 && my >= by && my <= by + bh) || notesScrollDrag;
            const bool thumbHv = (mx >= bx - 8 && mx <= bx + bw + 8 && my >= ty - 4 && my <= ty + tb + 4) || notesScrollDrag;
            g.fillRoundRect(bx, by, bw, bh, bw * 0.5f, C({1, 1, 1, trackHv ? 0.09f : 0.05f}));
            g.strokeRoundRect(bx + 0.5f, by + 0.5f, bw - 1.f, bh - 1.f, bw * 0.5f, C({0.7f, 0.76f, 0.95f, trackHv ? 0.28f : 0.14f}), 1.f);
            const uint64_t sbKey = 999ULL;
            const glassfx::Pose gp = glass.pose(sbKey, bx + 1.5f, ty, bw - 3.f, tb, (bw - 3.f) * 0.5f, 1.f, thumbHv, false);
            const Color tFill = notesScrollDrag ? GOLD : gfx::lerp({0.85f, 0.90f, 1.f, 0.34f}, gfx::withA(GOLD, 0.85f), gp.hoverT);
            g.fillRoundRect(gp.x, gp.y, gp.w, gp.h, gp.r, C(tFill));
            drawSetupGlass(sbKey, gp, notesScrollDrag);
        } else {
            notesBar = {0, 0, 0, 0};
        }
        if (midScrollActive) {
            const float ox = midScrollOriginX, oy = midScrollOriginY, rad = 16.f;
            g.glow(ox, oy, rad * 1.8f, GOLD, 0.24f * alpha);
            g.fillCircle(ox, oy, rad, C(rgb(0x13183A)));
            g.strokeCircle(ox, oy, rad, C(gfx::withA(GOLD, 0.85f)), 1.3f);
            g.fillCircle(ox, oy, 2.4f, C(GOLD));
            g.polyline({{ox - 4.f, oy - 6.f}, {ox, oy - 10.f}, {ox + 4.f, oy - 6.f}}, false, C(INK), 1.3f);
            g.polyline({{ox - 4.f, oy + 6.f}, {ox, oy + 10.f}, {ox + 4.f, oy + 6.f}}, false, C(INK), 1.3f);
        }
        buttonsRow(L"Back", I_BACK, mode == Mode::Uninstall ? L"Uninstall" : (ex.found ? L"Update" : L"Next"));
    }

    void pageWorking(double t) {
        const bool inst = mode == Mode::Install;
        eyebrow(inst ? L"SETTING THE SKY" : L"FOLDING THE SKY AWAY");
        double p = std::min(1.0, progShown); int pct = (int)std::floor(p * 100 + 0.5);
        wchar_t b[16]; swprintf(b, 16, L"%d", pct);
        T(F_SERIF, 116.f, RX - 4, 232, b, INK);
        float w = g.textWidth(F_SERIF, 116.f, b);
        T(F_SERIF_I, 38.f, RX + w + 4, 232, L"%", INK3);
        std::wstring text; EnterCriticalSection(&cs); for (auto& e : progLog) if (e.first <= p + 1e-6) text = e.second; LeaveCriticalSection(&cs);
        T(F_LIGHT, 15.f, RX, 282, g.ellipsize(F_LIGHT, 15.f, text, RW), INK2);
        const float by = 302, bh = 6;
        g.fillRoundRect(RX, by, RW, bh, 3, C({1, 1, 1, 0.08f}));
        float fw = std::max(bh, (float)(RW * p));
        g.fillRoundRect(RX, by, fw, bh, 3, C(gfx::lerp(GOLD2, GOLD, (float)p)));
        g.glow(RX + fw, by + bh / 2, 16, GOLD, 0.6f * alpha);
        static const wchar_t* tips[] = {
            L"Right-click Meridian's icon in the taskbar for Start with Windows and other options.",
            L"Themes are just folders. Drop one into the themes folder and Meridian notices.",
            L"The Moon in Meridian is drawn from its real phase and position in the sky, not from a picture.",
            L"Alarms and timers keep working while Meridian is minimised, and the taskbar button flashes when one goes off.",
            L"As a screen saver, any key, click or mouse move closes Meridian again.",
            L"The Halloween tab appears by itself from 1 October to 3 November, every year.",
            L"The Christmas tab appears by itself from 1 November to 10 January, every year.",
            L"The New Year Dot Matrix tab appears by itself from 1 December to 7 January, every year.",
            L"On the Galaxy theme, keep an eye on the evening sky — and your speakers. Press U if you do not feel like waiting.",
            L"Use the arrows beside the page dots — or press Tab — to glide between rotating panels and widget pages.",
        };
        if (inst) {
            int n = (int)(sizeof(tips) / sizeof(tips[0])); double ph = t / 6.5; int idx = (int)ph % n; float f = (float)(ph - std::floor(ph));
            float a = std::min(1.f, std::min(f * 5.f, (1 - f) * 5.f));
            float save = alpha; alpha = save * a;
            T(F_MONO, 10.f, RX, 372, L"DID YOU KNOW", INK3, Align::Left, 0.18f);
            paragraph(F_LIGHT, 14.5f, RX, 397, RW, 23, tips[idx], INK2, 3);
            alpha = save;
        }
    }

    std::vector<std::wstring> summary;
    std::vector<std::wstring> fullNotes;
    void buildSummary() {
        summary.clear();
        fullNotes.clear();
        doneScrollTarget = doneScrollShown = doneScrollMax = 0.f;
        doneScrollDrag = false;
        inst::InstallResult ir;
        inst::UninstallResult ur;
        std::vector<std::wstring> warns;
        EnterCriticalSection(&cs); ir = lastInstallRes; ur = lastUninstRes; warns = warnMsgs; LeaveCriticalSection(&cs);
        pendingOldDir = (mode == Mode::Install) ? ir.pendingOldDir : L"";
        if (mode == Mode::Install) {
            summary.push_back(L"Installed in " + g.ellipsize(F_LIGHT, 14.f, opt.dir, RW - 130));
            // F14: Report ONLY integrations that actually succeeded (using InstallResult directly when available).
            const bool haveStructured = ir.installed;
            const bool smOk  = haveStructured ? ir.startMenuApplied  : (opt.startMenu  && std::none_of(warns.begin(), warns.end(), [](const std::wstring& w) { return w.find(L"Start Menu") != std::wstring::npos; }));
            const bool dkOk  = haveStructured ? ir.desktopApplied    : (opt.desktop    && std::none_of(warns.begin(), warns.end(), [](const std::wstring& w) { return w.find(L"Desktop") != std::wstring::npos; }));
            const bool runOk = haveStructured ? ir.runAtLogonApplied : (opt.runAtLogon && std::none_of(warns.begin(), warns.end(), [](const std::wstring& w) { return w.find(L"Start with Windows") != std::wstring::npos; }));
            const bool svOk  = haveStructured ? ir.saverApplied      : (opt.saver      && std::none_of(warns.begin(), warns.end(), [](const std::wstring& w) { return w.find(L"screen saver") != std::wstring::npos; }));
            const bool slOk  = haveStructured ? ir.sleepApplied      : (svOk && opt.sleep && std::none_of(warns.begin(), warns.end(), [](const std::wstring& w) { return w.find(L"sleep timer") != std::wstring::npos; }));
            startMenuOk = smOk;
            if (smOk && dkOk) summary.push_back(L"Shortcuts in the Start menu and on your desktop");
            else {
                if (smOk) summary.push_back(L"A shortcut in the Start menu");
                if (dkOk) summary.push_back(L"A shortcut on your desktop");
            }
            if (runOk) summary.push_back(L"Opens by itself when you sign in");
            if (svOk) summary.push_back(L"Turns on by itself after " + minutesText(opt.saverMinutes) + L" of no use");
            if (svOk && slOk) summary.push_back((opt.sleepShutdown ? L"Then the PC shuts down after another " : L"Then the PC sleeps after another ") +
                                                minutesText(opt.sleepMinutes) + L" (" + std::to_wstring(opt.saverMinutes + opt.sleepMinutes) + L" in all)");
            {
                std::vector<std::wstring> tabs;
                if (opt.gta) tabs.push_back(L"GTA VI");
                if (opt.halloween) tabs.push_back(L"Halloween");
                if (opt.christmas) tabs.push_back(L"Christmas");
                if (opt.newyear) tabs.push_back(L"New Year");
                if (tabs.size() == 1) summary.push_back(L"An extra tab: " + tabs[0]);
                else if (tabs.size() >= 2) {
                    std::wstring joined;
                    for (size_t ti = 0; ti < tabs.size(); ++ti) {
                        if (ti > 0) joined += (ti + 1 == tabs.size()) ? L" and " : L", ";
                        joined += tabs[ti];
                    }
                    summary.push_back(L"Extra tabs: " + joined);
                }
            }
            if (opt.prefs.apply && ir.prefsApplied) {
                if (opt.prefs.hasLocation && !opt.prefs.locName.empty()) {
                    std::wstring locLabel = inst::widen(opt.prefs.locName);
                    if (!opt.prefs.locCountry.empty()) locLabel += L", " + inst::widen(opt.prefs.locCountry);
                    summary.push_back((weatherPreloaded ? L"Weather preloaded for " : L"Location set to ") + locLabel);
                } else if (opt.prefs.setUseGps && opt.prefs.useGps) {
                    summary.push_back(L"Windows GPS enabled for location");
                }
                if (opt.prefs.setQuakes && opt.prefs.quakeWatch) {
                    summary.push_back(L"Earthquake alerts on (within " + std::to_wstring(opt.prefs.quakeRadiusKm) + L" km" +
                                      (opt.prefs.quakeSound ? L", siren on)" : L")"));
                }
                if (opt.prefs.setStorms && opt.prefs.stormWatch) {
                    summary.push_back(L"Named storm tracking on (within " + std::to_wstring(opt.prefs.stormRadiusKm) + L" km)");
                }
            }
            summary.push_back(L"Added to Settings, Apps, so Windows can remove it");
            fullNotes = warns;
        } else if (cleaningOldFolder) {
            const float dirBudget = std::max(80.f, RW - 28.f - g.textWidth(F_LIGHT, 14.f, L"Leftover files in  were removed"));
            summary.push_back(L"Leftover files in " + g.ellipsize(F_LIGHT, 14.f, targetDir, dirBudget) + L" were removed");
            summary.push_back(L"Your active Meridian installation and settings stayed untouched");
            if (!ur.warning.empty()) fullNotes.push_back(ur.warning);
        } else {
            if (ur.shortcutsRemoved && ur.runRemoved) summary.push_back(L"Meridian's files, shortcuts and start-up entry are gone");
            else if (ur.shortcutsRemoved) summary.push_back(L"Meridian's program files and shortcuts are gone");
            else if (ur.runRemoved) summary.push_back(L"Meridian's program files and start-up entry are gone");
            else summary.push_back(L"Meridian's program files are gone");
            if (ex.saver && ur.saverRestored) summary.push_back(L"Your earlier screen saver is back");
            if (deleteSettings && ur.settingsDeleted) summary.push_back(L"Your settings, places and notes were deleted");
            else if (deleteSettings && !ur.settingsOwned) summary.push_back(L"Your settings were kept because another folder owns them");
            else if (deleteSettings) summary.push_back(L"Some settings could not be removed (see notes below)");
            else summary.push_back(L"Your settings are kept in " + g.ellipsize(F_LIGHT, 14.f, inst::settingsFolder(false), RW - 190));
            if (!ur.regRemoved) summary.push_back(L"Settings > Apps entry could not be removed cleanly");
            if (!ur.warning.empty()) fullNotes.push_back(ur.warning);
        }
    }
    void pageDone(float dt) {
        const bool inst = mode == Mode::Install;
        const bool oldClean = !inst && cleaningOldFolder;
        eyebrow(inst ? L"ALL SET" : (oldClean ? L"CLEANED UP" : L"GOODBYE"));
        T(F_SERIF, 50.f, RX, 116, inst ? L"Meridian is" : (oldClean ? L"Old folder" : L"Goodbye,"), INK);
        T(F_SERIF_I, 50.f, RX, 170, inst ? L"ready." : (oldClean ? L"cleared." : L"for now."), GOLD);
        const bool hasNotes = !fullNotes.empty();
        float y = 204;
        const float maxListH = hasNotes ? 105.f : ((inst || (oldClean && cleanupFromDone)) ? 182.f : 230.f);
        const float rowH = std::min(hasNotes ? 18.f : 25.f, maxListH / std::max(1.f, (float)summary.size()));
        const float fs = hasNotes ? (rowH < 15.f ? 10.6f : 12.f) : (rowH < 21.f ? 12.8f : 13.5f);
        for (auto& s : summary) {
            if (y > 204.f + maxListH + 2.f) break;
            checkMark(RX + 7, y - 4.5f, GOLD);
            T(F_LIGHT, fs, RX + 26, y, g.ellipsize(F_LIGHT, fs, s, RW - 28.f), INK2);
            y += rowH;
        }
        doneNotesView = {0, 0, 0, 0}; doneNotesBar = {0, 0, 0, 0}; doneScrollMax = 0.f;
        if (hasNotes) {
            // F13: Path-aware wrapped scrollable notes box — zero dropped warnings, smooth wheel/keyboard/slider scrolling.
            const float boxY = std::min(312.f, y + 4.f);
            const float boxH = std::max(72.f, 410.f - boxY);
            const float nFs = 11.2f, lineH = 14.2f, padX = 12.f, barSpace = 16.f;
            const float textW = RW - padX * 2.f - barSpace;
            std::vector<std::wstring> allLines;
            for (size_t i = 0; i < fullNotes.size(); ++i) {
                const std::wstring prefix = fullNotes.size() > 1 ? L"\x2022 " : L"";
                auto wl = wrapTextSafe(F_LIGHT, nFs, prefix + fullNotes[i], textW);
                allLines.insert(allLines.end(), wl.begin(), wl.end());
            }
            const float viewTop = boxY + 21.f;
            const float viewH = std::max(18.f, boxH - 27.f);
            const float contentH = (float)allLines.size() * lineH + 4.f;
            doneScrollMax = std::max(0.f, contentH - viewH);
            doneScrollTarget = std::max(0.f, std::min(doneScrollMax, doneScrollTarget));
            doneScrollShown = std::max(0.f, std::min(doneScrollMax, doneScrollShown));
            if (std::fabs(doneScrollTarget - doneScrollShown) > 0.1f) doneScrollShown += (doneScrollTarget - doneScrollShown) * std::min(1.f, dt * 16.f);
            else doneScrollShown = doneScrollTarget;

            doneNotesView = {RX, boxY, RW, boxH};
            g.fillRoundRect(RX, boxY, RW, boxH, 10.f, C({0.95f, 0.72f, 0.38f, 0.08f}));
            g.strokeRoundRect(RX + 0.5f, boxY + 0.5f, RW - 1.f, boxH - 1.f, 10.f, C(gfx::withA(GOLD, 0.42f)), 1.f);
            std::wstring hdr = L"NOTES & CLEANUP";
            if (fullNotes.size() > 1) hdr += L"  \xB7  " + std::to_wstring(fullNotes.size()) + L" ITEMS";
            if (doneScrollMax > 0.5f) hdr += L"  \xB7  SCROLL";
            T(F_MONO_M, 9.2f, RX + padX, boxY + 14.f, hdr, GOLD, Align::Left, 0.12f);

            g.pushClip(RX + 4.f, viewTop, RW - 8.f, viewH);
            float ny = viewTop + 11.f - doneScrollShown;
            for (const auto& nl : allLines) {
                if (ny + lineH >= viewTop && ny - lineH <= viewTop + viewH) {
                    T(F_LIGHT, nFs, RX + padX, ny, nl, INK);
                }
                ny += lineH;
            }
            g.popClip();

            if (doneScrollMax > 0.5f) {
                const float barX = RX + RW - 12.f, barY = viewTop + 2.f, barH = std::max(20.f, viewH - 4.f);
                doneNotesBar = {barX, barY, 6.f, barH};
                doneThumbH = std::max(20.f, barH * (viewH / std::max(viewH, contentH)));
                doneThumbY = barY + (barH - doneThumbH) * (doneScrollShown / doneScrollMax);
                g.fillRoundRect(barX, barY, 6.f, barH, 3.f, C({1, 1, 1, 0.08f}));
                const bool hv = doneScrollDrag || (mx >= barX - 8.f && mx <= barX + 14.f && my >= barY && my <= barY + barH);
                g.fillRoundRect(barX, doneThumbY, 6.f, doneThumbH, 3.f, C(gfx::withA(GOLD, hv ? 0.85f : 0.52f)));
            }
        }
        const bool showLaunch = inst || (oldClean && cleanupFromDone);
        if (showLaunch) {
            if (!hasNotes) T(F_LIGHT, 12.2f, RX, 408, g.ellipsize(F_LIGHT, 12.2f, L"In Meridian, press the comma key for settings and ? for shortcuts.", RW), INK3);
            toggleRow(I_T_LAUNCH, 418, L"Open Meridian now", startMenuOk ? L"You can always find it in the Start menu." : L"Starts the clock straight away.", launchAfter, dt);
        }
        const float by = 476;
        if (inst && !pendingOldDir.empty()) {
            button(I_CLEANUP_OLD, L"Clean up old folder", {RX + RW - 150 - 12 - 196, by, 196, 44}, false);
        }
        button(I_PRIMARY, showLaunch ? L"Finish" : L"Close", {RX + RW - 150, by, 150, 44}, true);
    }
    void pageError(float dt) {
        eyebrow(L"SOMETHING WENT WRONG");
        T(F_SERIF, 50.f, RX, 116, L"That did not", INK);
        T(F_SERIF_I, 50.f, RX, 170, L"work.", GOLD);
        std::wstring m; EnterCriticalSection(&cs); m = errMsg; LeaveCriticalSection(&cs);

        // R14: Full path-aware wrapped scrollable error box — never truncates locked-file lists or retry advice.
        errView = {0, 0, 0, 0}; errBar = {0, 0, 0, 0}; errScrollMax = 0.f;
        const float boxY = 192.f, boxH = 216.f;
        const float fs = 12.8f, lineH = 17.5f, padX = 14.f, barSpace = 16.f;
        const float textW = RW - padX * 2.f - barSpace;
        auto errLines = wrapTextSafe(F_LIGHT, fs, m, textW);
        const float viewTop = boxY + 24.f;
        const float viewH = std::max(24.f, boxH - 32.f);
        const float contentH = (float)errLines.size() * lineH + 6.f;
        errScrollMax = std::max(0.f, contentH - viewH);
        errScrollTarget = std::max(0.f, std::min(errScrollMax, errScrollTarget));
        errScrollShown = std::max(0.f, std::min(errScrollMax, errScrollShown));
        if (errScrollDrag) errScrollShown = errScrollTarget;
        else if (std::fabs(errScrollTarget - errScrollShown) > 0.1f) errScrollShown += (errScrollTarget - errScrollShown) * std::min(1.f, dt * 16.f);
        else errScrollShown = errScrollTarget;

        errView = {RX, boxY, RW, boxH};
        g.fillRoundRect(RX, boxY, RW, boxH, 12.f, C({0.95f, 0.54f, 0.44f, 0.065f}));
        g.strokeRoundRect(RX + 0.5f, boxY + 0.5f, RW - 1.f, boxH - 1.f, 12.f, C({0.95f, 0.62f, 0.48f, 0.36f}), 1.f);
        std::wstring hdr = L"ERROR DETAILS";
        if (errScrollMax > 0.5f) hdr += L"  \xB7  SCROLL";
        T(F_MONO_M, 9.5f, RX + padX, boxY + 15.f, hdr, GOLD, Align::Left, 0.12f);

        g.pushClip(RX + 4.f, viewTop, RW - 8.f, viewH);
        float ey = viewTop + 13.f - errScrollShown;
        for (const auto& ln : errLines) {
            if (ey + lineH >= viewTop && ey - lineH <= viewTop + viewH) {
                T(F_LIGHT, fs, RX + padX, ey, ln, INK);
            }
            ey += lineH;
        }
        g.popClip();

        if (errScrollMax > 0.5f) {
            const float barX = RX + RW - 12.f, barY = viewTop + 2.f, barH = std::max(20.f, viewH - 4.f);
            errBar = {barX, barY, 6.f, barH};
            errThumbH = std::max(22.f, barH * (viewH / std::max(viewH, contentH)));
            errThumbY = barY + (barH - errThumbH) * (errScrollShown / errScrollMax);
            g.fillRoundRect(barX, barY, 6.f, barH, 3.f, C({1, 1, 1, 0.08f}));
            const bool hv = errScrollDrag || (mx >= barX - 8.f && mx <= barX + 14.f && my >= barY && my <= barY + barH);
            g.fillRoundRect(barX, errThumbY, 6.f, errThumbH, 3.f, C(gfx::withA(GOLD, hv ? 0.85f : 0.52f)));
        }

        // Recovery hint is always visible below the details box and never pushed off-screen.
        paragraph(F_LIGHT, 12.6f, RX, 426.f, RW, 17.5f, L"Close any programs using files listed above and choose Try again, or Close to leave everything else unchanged.", INK3, 2);
        buttonsRow(L"Close", I_SECOND, L"Try again");
    }

    // ---------------------------------------------------------------- one frame
    float dtLast = 0.016f;
    void draw() {
        glass.beginFrame(dtLast, false);
        if (!g.begin()) return;
        const double t = nowSec() - t0;
        hits.clear();
        alpha = 1;
        g.vGradientRect(0, 0, W, H, BG0, BG1);
        g.glow(W - 100, 60, 280, rgb(0x4048B0), 0.10f);
        for (auto& s : stars) if (s.x >= LPW) star(s, t, 0.45f);
        if (page != Page::Working) {                                    // now and then a shooting star
            double u = std::fmod(t + 3.0, 13.0) / 1.0;
            if (u < 1.0) {
                float hx = (float)(W * 0.66 - u * 330), hy = (float)(34 + u * 188);
                for (int i = 0; i < 9; ++i) { float k = i / 9.f; float a = (1 - k) * (1 - k) * 0.7f * (float)std::sin(u * 3.14159);
                    g.line(hx + k * 52, hy - k * 36, hx + (k + 0.11f) * 52, hy - (k + 0.11f) * 36, gfx::withA(rgb(0xEAF0FF), a), 1.6f, true); }
            }
        }
        leftPanel(t, dtLast);
        float e = easeOut(pageT); alpha = e; g.setOffset(0, (1 - e) * 12.f);
        switch (page) {
            case Page::Welcome: pageWelcome(dtLast); break;
            case Page::Customise: pageCustomise(dtLast); break;
            case Page::Away: pageAway(dtLast); break;
            case Page::Prefs: pagePrefs(dtLast); break;
            case Page::Notes: pageNotes(dtLast); break;
            case Page::Working: pageWorking(t); break;
            case Page::Done: pageDone(dtLast); break;
            case Page::Error: pageError(dtLast); break;
        }
        g.setOffset(0, 0); alpha = 1;
        songToast(dtLast);
        glass.endFrame();
        if (!g.end() && hwnd) { g.invalidateDeviceResources(); RECT rc; GetClientRect(hwnd, &rc); g.createWindowTarget(hwnd, rc.right, rc.bottom); g.setDpi(dpi); g.freeBitmap(moonBmp); moonKey = -1; }
    }

    // ---------------------------------------------------------------- the work (on its own thread, so the window keeps moving)
    static DWORD WINAPI workerProc(LPVOID p) {
        App* a = (App*)p; bool running = false; std::wstring err; std::vector<std::wstring> warns;
        inst::InstallResult ir;
        inst::UninstallResult ur;
        auto cb = [a](double f, const std::wstring& t) { EnterCriticalSection(&a->cs); a->progTarget = f; a->progLog.push_back({f, t}); LeaveCriticalSection(&a->cs); };
        SetupOperation operation;
        bool wxPre = false;
        if (!operation.acquired()) err = operation.message();
        else if (a->mode == Mode::Install) {
            ir = inst::installEx(a->pl, a->opt, cb);
            err = ir.error; warns = ir.warnings; running = ir.stillRunning;
            if (ir.installed && ir.prefsApplied && a->opt.prefs.apply && a->opt.prefs.hasLocation && a->opt.prefs.locationUpdated) {
                cb(0.96, a->opt.prefs.locName.empty() ? L"Preloading local weather" : (L"Preloading weather for " + inst::widen(a->opt.prefs.locName)));
                wxPre = prefetchInitialWeatherCache(a->opt.prefs.locLat, a->opt.prefs.locLon);
            }
        } else {
            ur = inst::uninstallEx(a->pl, a->targetDir, a->deleteSettings, cb);
            err = ur.error; running = ur.stillRunning;
        }
        EnterCriticalSection(&a->cs); a->lastInstallRes = ir; a->lastUninstRes = ur; a->weatherPreloaded = wxPre; a->errMsg = err; a->warnMsgs = warns; a->errRunning = running; a->workDone = true; LeaveCriticalSection(&a->cs);
        return 0;
    }
    void startWork() {
        if (locBusy) cancelSetupLocate();
        if (worker) { WaitForSingleObject(worker, INFINITE); CloseHandle(worker); worker = nullptr; }
        EnterCriticalSection(&cs); progTarget = 0; progShown = 0; workStart = nowSec(); workDoneAt = 0; progLog.clear(); progLog.push_back({0.0, L"Getting ready"}); workDone = false; weatherPreloaded = false; errMsg.clear(); warnMsgs.clear(); lastInstallRes = inst::InstallResult{}; lastUninstRes = inst::UninstallResult{}; LeaveCriticalSection(&cs);
        song::start();
        go(Page::Working);
        worker = CreateThread(nullptr, 0, workerProc, this, 0, nullptr);
        if (!worker) {
            EnterCriticalSection(&cs);
            errMsg = L"Windows could not start the install task. Please try again.";
            workDone = true;
            LeaveCriticalSection(&cs);
        }
    }
    void tick() {
        pollSetupLocate();
        double t = nowSec(); float dt = (float)std::min(0.1, t - lastT); lastT = t; dtLast = std::max(0.001f, dt);
        bool anim = page == Page::Working || locBusy || pageT < 1.f || toastT > 0.f || t < activeUntil || glass.busy() || midScrollActive || notesScrollDrag || doneScrollDrag || errScrollDrag;
        for (int i = 0; i < I_COUNT; ++i) {
            float prev = hov[i]; animTo(hov[i], hover == i ? 1.f : 0.f, dt, 16.f);
            if (hov[i] != prev) anim = true;
        }
        pageT = std::min(1.f, pageT + dt / 0.40f);
        { float p1 = stepAnim, p2 = stepAnim2; animTo(stepAnim, opt.saver ? 1.f : 0.f, dt, 10.f); animTo(stepAnim2, (opt.saver && opt.sleep) ? 1.f : 0.f, dt, 10.f); if (stepAnim != p1 || stepAnim2 != p2) anim = true; }
        if (std::fabs(scrollTarget - scrollShown) > 0.1f || std::fabs(doneScrollTarget - doneScrollShown) > 0.1f || std::fabs(errScrollTarget - errScrollShown) > 0.1f) anim = true;
        if (songOpen ? songK < 0.998f : songK > 0.002f) anim = true;
        if (!moonBmp.bmp && moonsprite::ready()) anim = true;
        if (page != Page::Working && std::fmod(t - t0 + 3.0, 13.0) < 1.05) anim = true;
        if (page == Page::Working) {
            EnterCriticalSection(&cs); double target = progTarget; bool done = workDone; std::wstring err = errMsg; LeaveCriticalSection(&cs);
            // Smooth musical Moon-filling pace for the GUI wizard (silent /S never enters Page::Working; errors show immediately).
            if (done && !err.empty()) {
                if (worker) { WaitForSingleObject(worker, INFINITE); CloseHandle(worker); worker = nullptr; }
                failedOnce = true; go(Page::Error);
            } else {
                const double minDur = (mode == Mode::Install) ? 14.0 : 8.0;
                const double u = std::max(0.0, std::min(1.0, (t - workStart) / minDur));
                const double paced = u * u * (3.0 - 2.0 * u);
                const double cap = done ? 1.0 : std::min(0.94, target);
                progShown = std::max(progShown, std::min(cap, paced));
                if (done && progShown >= 0.998) {
                    progShown = 1.0;
                    if (workDoneAt <= 0.0) workDoneAt = t;
                    if (t - workDoneAt >= 0.40) {
                        if (worker) { WaitForSingleObject(worker, INFINITE); CloseHandle(worker); worker = nullptr; }
                        buildSummary(); go(Page::Done);
                    }
                }
            }
        }
        if (isStepper(down)) {                                                         // hold to repeat
            anim = true;
            if (holdStart == 0) holdStart = t;
            if (t - holdStart > 0.45 && t - holdLast > 0.06) { holdLast = t; click(down); }
        } else holdStart = 0;
        if (!IsIconic(hwnd) && (anim || (t - lastPaintAt) >= 0.055)) {
            lastPaintAt = t;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
    }

    // ---------------------------------------------------------------- input
    void setMinutes(int m) { opt.saverMinutes = std::max(inst::kAwayMin, std::min(inst::kAwayMax, m)); }
    void setSleep(int m) { opt.sleepMinutes = std::max(inst::kSleepMin, std::min(inst::kSleepMax, m)); }
    // one to nine go up by one, after that by five (the same steps as Meridian's own Settings, Away)
    static int awayUp(int v) { return v < 10 ? v + 1 : (v / 5 + 1) * 5; }
    static int awayDown(int v) { return v <= 10 ? v - 1 : ((v - 1) / 5) * 5; }
    static int sleepUp(int v) { return (v / 5 + 1) * 5; }
    static int sleepDown(int v) { return ((v - 1) / 5) * 5; }
    bool pickFolder() {
        IFileOpenDialog* d = nullptr; bool ok = false;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog, (void**)&d)) || !d) return false;
        DWORD o = 0; d->GetOptions(&o); d->SetOptions(o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        d->SetTitle(L"Choose where to install Meridian");
        if (SUCCEEDED(d->Show(hwnd))) {
            IShellItem* it = nullptr;
            if (SUCCEEDED(d->GetResult(&it)) && it) {
                PWSTR p = nullptr;
                if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p)) && p) {
                    std::wstring dir = p; CoTaskMemFree(p);
                    while (dir.size() > 3 && dir.back() == L'\\') dir.pop_back();
                    bool nonEmpty = false; WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
                    if (h != INVALID_HANDLE_VALUE) { do { if (wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L"..")) nonEmpty = true; } while (!nonEmpty && FindNextFileW(h, &fd)); FindClose(h); }
                    std::wstring nm = inst::exeName(dir);
                    const bool isDriveRoot = dir.size() == 3 && dir[1] == L':' && dir[2] == L'\\';
                    if (isDriveRoot || (nonEmpty && _wcsicmp(nm.c_str(), L"Meridian") != 0 && !inst::fileExists(dir + L"\\Meridian.exe") && !inst::pathsEqual(dir, ex.dir))) {
                        dir += (dir.back() == L'\\' ? L"Meridian" : L"\\Meridian");   // never scatter files into a drive root or folder already in use
                    }
                    if (inst::validInstallDir(dir)) { opt.dir = dir; ok = true; }
                }
                it->Release();
            }
        }
        d->Release();
        return ok;
    }
    void finish() {
        const bool canLaunch = (mode == Mode::Install || (cleaningOldFolder && cleanupFromDone)) && launchAfter && page == Page::Done;
        if (canLaunch) ShellExecuteW(hwnd, L"open", (opt.dir + L"\\Meridian.exe").c_str(), nullptr, opt.dir.c_str(), SW_SHOWNORMAL);
        DestroyWindow(hwnd);
    }
    void click(int id) {
        activeUntil = nowSec() + 0.8;
        switch (id) {
            case I_PRIMARY:
                if (page == Page::Welcome && mode == Mode::Install && !ex.found) { awayFromCustomise = false; go(Page::Away); }           // a first install asks about away & place/alerts options on the way
                else if (page == Page::Notes && mode == Mode::Install && !ex.found) { awayFromCustomise = false; go(Page::Away); }
                else if (page == Page::Customise) { awayFromCustomise = true; go(Page::Away); }
                else if (page == Page::Away) go(Page::Prefs);
                else if (page == Page::Prefs) {
                    opt.prefs.apply = true;
                    opt.prefs.setUseGps = true;
                    opt.prefs.setQuakes = true;
                    opt.prefs.setStorms = true;
                    opt.prefs.deferLocation = !opt.prefs.hasLocation;
                    startWork();
                }
                else if (page == Page::Welcome || page == Page::Notes || page == Page::Error) startWork();
                else if (page == Page::Done) finish();
                break;
            case I_SECOND:
                if (page == Page::Welcome && mode == Mode::Install) go(Page::Customise);
                else if (page == Page::Welcome && (uninstallFromSetup || cleanupFromDone)) cancelUninstall();
                else if (page == Page::Welcome || page == Page::Error) DestroyWindow(hwnd);
                break;
            case I_UNINSTALL: if (page == Page::Welcome && mode == Mode::Install) beginUninstall(); break;
            case I_CLEANUP_OLD:
                if (page == Page::Done && mode == Mode::Install && !pendingOldDir.empty()) {
                    if (!inst::dirExists(pendingOldDir) || !inst::looksInstalled(pendingOldDir)) {
                        pendingOldDir.clear();
                        toast = L"OLD FOLDER ALREADY CLEARED";
                        toastT = 2.0f;
                        break;
                    }
                    savedDonePendingOldDir = pendingOldDir;
                    savedDoneSummary = summary;
                    savedDoneFullNotes = fullNotes;
                    ex = inst::detect();
                    mode = Mode::Uninstall;
                    targetDir = pendingOldDir;
                    deleteSettings = false;
                    uninstallFromSetup = false;
                    cleaningOldFolder = true;
                    cleanupFromDone = true;
                    SetWindowTextW(hwnd, L"Clean up old Meridian folder");
                    go(Page::Welcome);
                }
                break;
            case I_LINK_CUSTOM: if (page == Page::Welcome && mode == Mode::Install) go(Page::Customise); break;
            case I_SONG: songOpen = !songOpen; break;
            case I_MUTE: song::setMuted(!song::muted()); break;
            case I_BACK:
                if (page == Page::Customise) go(Page::Welcome);
                else if (page == Page::Away) go(awayFromCustomise ? Page::Customise : Page::Welcome);
                else if (page == Page::Prefs) go(Page::Away);
                else if (page == Page::Notes) go(prevPage == Page::Customise ? Page::Customise : Page::Welcome);
                break;
            case I_LINK_NOTES: go(Page::Notes); break;
            case I_CHANGE: pickFolder(); break;
            case I_T_START: opt.startMenu = !opt.startMenu; break;
            case I_T_DESK: opt.desktop = !opt.desktop; break;
            case I_T_RUN: opt.runAtLogon = !opt.runAtLogon; break;
            case I_T_SAVER: opt.saver = !opt.saver; break;
            case I_T_GTA: opt.gta = !opt.gta; break;
            case I_T_HAL: opt.halloween = !opt.halloween; break;
            case I_T_NY: opt.newyear = !opt.newyear; break;
            case I_T_XMAS: opt.christmas = !opt.christmas; break;
            case I_T_DELSET: deleteSettings = !deleteSettings; break;
            case I_T_LAUNCH: launchAfter = !launchAfter; break;
            case I_T_SLEEP: if (opt.saver) opt.sleep = !opt.sleep; break;
            case I_ACT_SLEEP: if (opt.saver && opt.sleep) opt.sleepShutdown = false; break;
            case I_ACT_SHUTDOWN: if (opt.saver && opt.sleep) opt.sleepShutdown = true; break;
            case I_MINUS: setMinutes(awayDown(opt.saverMinutes)); break;
            case I_PLUS: setMinutes(awayUp(opt.saverMinutes)); break;
            case I_MINUS2: setSleep(sleepDown(opt.sleepMinutes)); break;
            case I_PLUS2: setSleep(sleepUp(opt.sleepMinutes)); break;
            case I_CHIP0: setMinutes(5); break; case I_CHIP1: setMinutes(10); break; case I_CHIP2: setMinutes(15); break; case I_CHIP3: setMinutes(30); break;
            case I_CHIP4: setSleep(30); break; case I_CHIP5: setSleep(60); break; case I_CHIP6: setSleep(90); break; case I_CHIP7: setSleep(120); break;
            case I_T_GPS:
                if (!locBusy) { opt.prefs.useGps = !opt.prefs.useGps; opt.prefs.setUseGps = true; opt.prefs.apply = true; locErr.clear(); }
                break;
            case I_FIND_LOC:
                startSetupLocate();
                break;
            case I_T_QUAKE:
                opt.prefs.quakeWatch = !opt.prefs.quakeWatch; opt.prefs.setQuakes = true; opt.prefs.apply = true;
                break;
            case I_T_QSOUND:
                if (opt.prefs.quakeWatch) { opt.prefs.quakeSound = !opt.prefs.quakeSound; opt.prefs.setQuakes = true; opt.prefs.apply = true; }
                break;
            case I_QCHIP0: if (opt.prefs.quakeWatch) { opt.prefs.quakeRadiusKm = 250;  opt.prefs.setQuakes = true; opt.prefs.apply = true; } break;
            case I_QCHIP1: if (opt.prefs.quakeWatch) { opt.prefs.quakeRadiusKm = 500;  opt.prefs.setQuakes = true; opt.prefs.apply = true; } break;
            case I_QCHIP2: if (opt.prefs.quakeWatch) { opt.prefs.quakeRadiusKm = 1000; opt.prefs.setQuakes = true; opt.prefs.apply = true; } break;
            case I_QCHIP3: if (opt.prefs.quakeWatch) { opt.prefs.quakeRadiusKm = 2000; opt.prefs.setQuakes = true; opt.prefs.apply = true; } break;
            case I_T_STORM:
                opt.prefs.stormWatch = !opt.prefs.stormWatch; opt.prefs.setStorms = true; opt.prefs.apply = true;
                break;
            case I_SMINUS: if (opt.prefs.stormWatch) { opt.prefs.stormRadiusKm = stormStepNext(opt.prefs.stormRadiusKm, -1); opt.prefs.setStorms = true; opt.prefs.apply = true; } break;
            case I_SPLUS:  if (opt.prefs.stormWatch) { opt.prefs.stormRadiusKm = stormStepNext(opt.prefs.stormRadiusKm, +1); opt.prefs.setStorms = true; opt.prefs.apply = true; } break;
            case I_SCHIP0: if (opt.prefs.stormWatch) { opt.prefs.stormRadiusKm = 500;  opt.prefs.setStorms = true; opt.prefs.apply = true; } break;
            case I_SCHIP1: if (opt.prefs.stormWatch) { opt.prefs.stormRadiusKm = 1000; opt.prefs.setStorms = true; opt.prefs.apply = true; } break;
            case I_SCHIP2: if (opt.prefs.stormWatch) { opt.prefs.stormRadiusKm = 1500; opt.prefs.setStorms = true; opt.prefs.apply = true; } break;
            case I_SCHIP3: if (opt.prefs.stormWatch) { opt.prefs.stormRadiusKm = 2500; opt.prefs.setStorms = true; opt.prefs.apply = true; } break;
        }
    }
    void mouseMove(int px, int py) {
        mx = px * 96.f / dpi; my = py * 96.f / dpi;
        int h = 0;
        if (page != Page::Working) for (int i = (int)hits.size() - 1; i >= 0; --i) if (hits[i].r.has(mx, my)) { h = hits[i].id; break; }
        hover = h;
    }
    void keyDown(WPARAM vk) {
        if (vk == 'M' && !song::title().empty()) {            // mute / unmute the song, on any page
            song::setMuted(!song::muted()); toast = song::muted() ? L"SOUND OFF" : L"SOUND ON"; toastT = 1.8f; return;
        }
        if (page == Page::Working) return;
        bool shift = GetKeyState(VK_SHIFT) & 0x8000;
        if (vk == VK_TAB) {
            if (hits.empty()) return;
            int idx = -1; for (size_t i = 0; i < hits.size(); ++i) if (hits[i].id == focus) idx = (int)i;
            idx = shift ? (idx <= 0 ? (int)hits.size() - 1 : idx - 1) : (idx + 1) % (int)hits.size();
            focus = hits[idx].id;
        } else if (vk == VK_SPACE || vk == VK_RETURN) {
            const int targetId = focus ? focus : (vk == VK_RETURN ? (int)I_PRIMARY : 0);
            if (targetId) {
                for (int i = (int)hits.size() - 1; i >= 0; --i) {
                    if (hits[i].id == targetId) {
                        const Rect& hr = hits[i].r;
                        glass.onPress((uint64_t)targetId + 100ULL, hr.x + hr.w * 0.5f, hr.y + hr.h * 0.5f, hr.x, hr.y, hr.w, hr.h, 1.15f, false);
                        break;
                    }
                }
                click(targetId);
            }
        }
        else if (vk == VK_ESCAPE) {
            if (midScrollActive || notesScrollDrag || doneScrollDrag || errScrollDrag) { stopNotesScrollModes(); ReleaseCapture(); return; }
            if (page == Page::Prefs && locBusy) { cancelSetupLocate(); return; }
            if (page == Page::Customise || page == Page::Away || page == Page::Prefs || page == Page::Notes) click(I_BACK);
            else if (page == Page::Welcome && (uninstallFromSetup || cleanupFromDone)) cancelUninstall();
            else DestroyWindow(hwnd);
        } else if (page == Page::Notes) {
            float vh = notesView.h;
            if (vk == VK_DOWN) scrollTarget += 44; else if (vk == VK_UP) scrollTarget -= 44;
            else if (vk == VK_NEXT) scrollTarget += vh - 40; else if (vk == VK_PRIOR) scrollTarget -= vh - 40;
            else if (vk == VK_HOME) scrollTarget = 0; else if (vk == VK_END) scrollTarget = scrollMax;
            scrollTarget = std::max(0.f, std::min(scrollMax, scrollTarget));
        } else if (page == Page::Done && doneScrollMax > 0.5f) {
            float vh = std::max(40.f, doneNotesView.h - 24.f);
            if (vk == VK_DOWN) doneScrollTarget += 28; else if (vk == VK_UP) doneScrollTarget -= 28;
            else if (vk == VK_NEXT) doneScrollTarget += vh - 16; else if (vk == VK_PRIOR) doneScrollTarget -= vh - 16;
            else if (vk == VK_HOME) doneScrollTarget = 0; else if (vk == VK_END) doneScrollTarget = doneScrollMax;
            doneScrollTarget = std::max(0.f, std::min(doneScrollMax, doneScrollTarget));
        } else if (page == Page::Error && errScrollMax > 0.5f) {
            float vh = std::max(40.f, errView.h - 32.f);
            if (vk == VK_DOWN) errScrollTarget += 28; else if (vk == VK_UP) errScrollTarget -= 28;
            else if (vk == VK_NEXT) errScrollTarget += vh - 18; else if (vk == VK_PRIOR) errScrollTarget -= vh - 18;
            else if (vk == VK_HOME) errScrollTarget = 0; else if (vk == VK_END) errScrollTarget = errScrollMax;
            errScrollTarget = std::max(0.f, std::min(errScrollMax, errScrollTarget));
        } else if (page == Page::Away && opt.saver && (vk == VK_UP || vk == VK_RIGHT || vk == VK_DOWN || vk == VK_LEFT)) {
            bool up = vk == VK_UP || vk == VK_RIGHT;
            if (inSleepGroup(focus) && opt.sleep) setSleep(up ? sleepUp(opt.sleepMinutes) : sleepDown(opt.sleepMinutes));
            else setMinutes(up ? awayUp(opt.saverMinutes) : awayDown(opt.saverMinutes));
        } else if (page == Page::Prefs && opt.prefs.stormWatch && (vk == VK_UP || vk == VK_RIGHT || vk == VK_DOWN || vk == VK_LEFT)) {
            const bool up = vk == VK_UP || vk == VK_RIGHT;
            opt.prefs.stormRadiusKm = stormStepNext(opt.prefs.stormRadiusKm, up ? +1 : -1);
            opt.prefs.setStorms = true; opt.prefs.apply = true;
        }
    }
    void wheel(int delta) {
        if (page == Page::Notes && notesView.has(mx, my)) {
            scrollTarget = std::max(0.f, std::min(scrollMax, scrollTarget - delta / 120.f * 54.f));
        } else if (page == Page::Done && doneScrollMax > 0.5f && doneNotesView.has(mx, my)) {
            doneScrollTarget = std::max(0.f, std::min(doneScrollMax, doneScrollTarget - delta / 120.f * 42.f));
        } else if (page == Page::Error && errScrollMax > 0.5f && errView.has(mx, my)) {
            errScrollTarget = std::max(0.f, std::min(errScrollMax, errScrollTarget - delta / 120.f * 42.f));
        } else if (page == Page::Prefs && opt.prefs.stormWatch && stormStepArea.h > 0 && stormStepArea.has(mx, my)) {
            opt.prefs.stormRadiusKm = stormStepNext(opt.prefs.stormRadiusKm, delta > 0 ? +1 : -1);
            opt.prefs.setStorms = true; opt.prefs.apply = true;
        }
        else if (page == Page::Away && opt.saver) {
            bool up = delta > 0;
            if (stepArea2.h > 0 && opt.sleep && (inSleepGroup(hover) || stepArea2.has(mx, my))) setSleep(up ? sleepUp(opt.sleepMinutes) : sleepDown(opt.sleepMinutes));
            else if (stepArea1.h > 0 && (hover == I_MINUS || hover == I_PLUS || (hover >= I_CHIP0 && hover <= I_CHIP3) || stepArea1.has(mx, my))) setMinutes(up ? awayUp(opt.saverMinutes) : awayDown(opt.saverMinutes));
        }
    }
};

// ====================================================================== window
static App* gApp = nullptr;
static const wchar_t* CLASS_NAME = L"MeridianSetupWnd";

static float dpiOf(HWND h) {
    typedef UINT (WINAPI *Fn)(HWND);
    static Fn fn = (Fn)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
    if (fn && h) { UINT d = fn(h); if (d) return (float)d; }
    HDC dc = GetDC(h); int d = GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(h, dc);
    return d > 0 ? (float)d : 96.f;
}
static void fitWindow(HWND hwnd, float dpi, const RECT* suggested) {
    int cw = (int)std::lround(W * dpi / 96.f), ch = (int)std::lround(H * dpi / 96.f);
    RECT r{0, 0, cw, ch}; DWORD style = (DWORD)GetWindowLongPtrW(hwnd, GWL_STYLE), ex = (DWORD)GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    typedef BOOL (WINAPI *AdjFn)(LPRECT, DWORD, BOOL, DWORD, UINT);
    static AdjFn adj = (AdjFn)GetProcAddress(GetModuleHandleW(L"user32.dll"), "AdjustWindowRectExForDpi");
    if (adj) adj(&r, style, FALSE, ex, (UINT)dpi); else AdjustWindowRectEx(&r, style, FALSE, ex);
    int ww = r.right - r.left, wh = r.bottom - r.top, x, y;
    if (suggested) { x = suggested->left; y = suggested->top; }
    else { RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0); x = wa.left + ((wa.right - wa.left) - ww) / 2; y = wa.top + ((wa.bottom - wa.top) - wh) / 2; if (y < wa.top) y = wa.top; }
    SetWindowPos(hwnd, nullptr, x, y, ww, wh, SWP_NOZORDER | SWP_NOACTIVATE);
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    App* a = gApp;
    switch (m) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(h, &ps); if (a && !IsIconic(h)) a->draw(); EndPaint(h, &ps); return 0; }
        case WM_TIMER: if (a && (!IsIconic(h) || a->page == Page::Working)) a->tick(); return 0;
        case WM_MOUSEMOVE: {
            if (a) {
                a->activeUntil = nowSec() + 0.5;
                a->mouseMove((short)LOWORD(l), (short)HIWORD(l));
                if (a->notesScrollDrag && a->scrollMax > 0.f && a->notesBar.h > a->notesThumbH) {
                    const float f = std::max(0.f, std::min(1.f, (a->my - a->notesBar.y - a->notesScrollDragOff) / std::max(1.f, a->notesBar.h - a->notesThumbH)));
                    a->scrollTarget = a->scrollShown = f * a->scrollMax;
                }
                if (a->doneScrollDrag && a->doneScrollMax > 0.f && a->doneNotesBar.h > a->doneThumbH) {
                    const float f = std::max(0.f, std::min(1.f, (a->my - a->doneNotesBar.y - a->doneScrollDragOff) / std::max(1.f, a->doneNotesBar.h - a->doneThumbH)));
                    a->doneScrollTarget = a->doneScrollShown = f * a->doneScrollMax;
                }
                if (a->errScrollDrag && a->errScrollMax > 0.f && a->errBar.h > a->errThumbH) {
                    const float f = std::max(0.f, std::min(1.f, (a->my - a->errBar.y - a->errScrollDragOff) / std::max(1.f, a->errBar.h - a->errThumbH)));
                    a->errScrollTarget = a->errScrollShown = f * a->errScrollMax;
                }
                if (a->midScrollActive && a->midScrollHold && std::fabs(a->my - a->midScrollOriginY) > 10.f) a->midScrollMoved = true;
            }
            TRACKMOUSEEVENT te{sizeof(te), TME_LEAVE, h, 0}; TrackMouseEvent(&te);
            return 0;
        }
        case WM_MOUSELEAVE: if (a) { a->activeUntil = nowSec() + 0.5; a->hover = 0; if (!a->notesScrollDrag && !a->doneScrollDrag && !a->errScrollDrag && !a->midScrollHold) { a->mx = a->my = -1; a->glass.cancelHold(); } } return 0;
        case WM_CAPTURECHANGED: if (a) { a->down = 0; a->notesScrollDrag = false; a->doneScrollDrag = false; a->errScrollDrag = false; if (a->midScrollHold) a->stopNotesScrollModes(); a->glass.cancelHold(); } return 0;
        case WM_ACTIVATE: if (LOWORD(w) == WA_INACTIVE && a) { a->down = 0; a->stopNotesScrollModes(); a->glass.cancelHold(); } break;
        case WM_MBUTTONDOWN: if (a) {
            a->activeUntil = nowSec() + 0.8;
            a->mouseMove((short)LOWORD(l), (short)HIWORD(l));
            if (a->midScrollActive) { a->stopNotesScrollModes(); ReleaseCapture(); return 0; }
            if (a->page == Page::Notes && a->scrollMax > 0.f && a->notesView.has(a->mx, a->my)) {
                a->notesScrollDrag = false;
                a->midScrollActive = true; a->midScrollHold = true; a->midScrollMoved = false;
                a->midScrollOriginX = a->mx; a->midScrollOriginY = a->my;
                SetCapture(h);
                SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
            }
        } return 0;
        case WM_MBUTTONUP: if (a && a->midScrollActive) {
            if (a->midScrollMoved) a->stopNotesScrollModes();
            else { a->midScrollHold = false; SetCursor(LoadCursorW(nullptr, IDC_SIZEALL)); }
            ReleaseCapture();
        } return 0;
        case WM_RBUTTONDOWN: if (a && a->midScrollActive) { a->stopNotesScrollModes(); ReleaseCapture(); return 0; } break;
        case WM_LBUTTONDOWN: if (a) {
            a->activeUntil = nowSec() + 0.8;
            a->mouseMove((short)LOWORD(l), (short)HIWORD(l));
            if (a->midScrollActive) { a->stopNotesScrollModes(); ReleaseCapture(); return 0; }
            // Direct live drag capture for the Liquid Glass Notes scrollbar slider
            if (a->page == Page::Notes && a->scrollMax > 0.f && a->notesBar.w > 0.f &&
                a->mx >= a->notesBar.x - 10.f && a->mx <= a->notesBar.x + a->notesBar.w + 10.f &&
                a->my >= a->notesBar.y && a->my <= a->notesBar.y + a->notesBar.h) {
                a->notesScrollDrag = true;
                if (a->my >= a->notesThumbY && a->my <= a->notesThumbY + a->notesThumbH) a->notesScrollDragOff = a->my - a->notesThumbY;
                else {
                    a->notesScrollDragOff = a->notesThumbH * 0.5f;
                    const float f = std::max(0.f, std::min(1.f, (a->my - a->notesBar.y - a->notesScrollDragOff) / std::max(1.f, a->notesBar.h - a->notesThumbH)));
                    a->scrollTarget = a->scrollShown = f * a->scrollMax;
                }
                a->glass.onPress(999ULL, a->mx, a->my, a->notesBar.x, a->notesThumbY, a->notesBar.w, a->notesThumbH, 1.f, true);
                SetCapture(h);
                return 0;
            }
            // Direct live drag capture for the Done page scrollable notices bar
            if (a->page == Page::Done && a->doneScrollMax > 0.5f && a->doneNotesBar.w > 0.f &&
                a->mx >= a->doneNotesBar.x - 10.f && a->mx <= a->doneNotesBar.x + a->doneNotesBar.w + 10.f &&
                a->my >= a->doneNotesBar.y && a->my <= a->doneNotesBar.y + a->doneNotesBar.h) {
                a->doneScrollDrag = true;
                if (a->my >= a->doneThumbY && a->my <= a->doneThumbY + a->doneThumbH) a->doneScrollDragOff = a->my - a->doneThumbY;
                else {
                    a->doneScrollDragOff = a->doneThumbH * 0.5f;
                    const float f = std::max(0.f, std::min(1.f, (a->my - a->doneNotesBar.y - a->doneScrollDragOff) / std::max(1.f, a->doneNotesBar.h - a->doneThumbH)));
                    a->doneScrollTarget = a->doneScrollShown = f * a->doneScrollMax;
                }
                SetCapture(h);
                return 0;
            }
            // Direct live drag capture for the Error page scrollable details bar (R14)
            if (a->page == Page::Error && a->errScrollMax > 0.5f && a->errBar.w > 0.f &&
                a->mx >= a->errBar.x - 10.f && a->mx <= a->errBar.x + a->errBar.w + 10.f &&
                a->my >= a->errBar.y && a->my <= a->errBar.y + a->errBar.h) {
                a->errScrollDrag = true;
                if (a->my >= a->errThumbY && a->my <= a->errThumbY + a->errThumbH) a->errScrollDragOff = a->my - a->errThumbY;
                else {
                    a->errScrollDragOff = a->errThumbH * 0.5f;
                    const float f = std::max(0.f, std::min(1.f, (a->my - a->errBar.y - a->errScrollDragOff) / std::max(1.f, a->errBar.h - a->errThumbH)));
                    a->errScrollTarget = a->errScrollShown = f * a->errScrollMax;
                }
                SetCapture(h);
                return 0;
            }
            a->down = a->hover; a->focus = 0; SetCapture(h);
            if (a->down) {
                for (int i = (int)a->hits.size() - 1; i >= 0; --i) {
                    if (a->hits[i].id == a->down) {
                        const Rect& hr = a->hits[i].r;
                        a->glass.onPress((uint64_t)a->down + 100ULL, a->mx, a->my, hr.x, hr.y, hr.w, hr.h, 1.15f, true);
                        break;
                    }
                }
            }
            if (isStepper(a->down)) a->click(a->down);
        } return 0;
        case WM_LBUTTONUP: if (a) {
            if (a->notesScrollDrag) { a->notesScrollDrag = false; a->glass.onRelease(); if (GetCapture() == h) ReleaseCapture(); InvalidateRect(h, nullptr, FALSE); return 0; }
            if (a->doneScrollDrag) { a->doneScrollDrag = false; if (GetCapture() == h) ReleaseCapture(); InvalidateRect(h, nullptr, FALSE); return 0; }
            if (a->errScrollDrag) { a->errScrollDrag = false; if (GetCapture() == h) ReleaseCapture(); InvalidateRect(h, nullptr, FALSE); return 0; }
            const int d = a->down;
            a->down = 0;
            a->glass.onRelease();
            if (GetCapture() == h) ReleaseCapture();
            a->activeUntil = nowSec() + 0.8; a->mouseMove((short)LOWORD(l), (short)HIWORD(l));
            if (d && d == a->hover && !isStepper(d)) a->click(d);
            InvalidateRect(h, nullptr, FALSE);
        } return 0;
        case WM_MOUSEWHEEL: if (a) { a->activeUntil = nowSec() + 0.8; a->wheel((short)HIWORD(w)); } return 0;
        case WM_KEYDOWN: if (a) { a->activeUntil = nowSec() + 0.8; a->keyDown(w); } return 0;
        case WM_SETCURSOR: if (LOWORD(l) == HTCLIENT && a) {
            if (a->midScrollActive) { SetCursor(LoadCursorW(nullptr, IDC_SIZEALL)); return TRUE; }
            const bool overBar = a->page == Page::Notes && a->scrollMax > 0.f && a->notesBar.w > 0.f &&
                a->mx >= a->notesBar.x - 10.f && a->mx <= a->notesBar.x + a->notesBar.w + 10.f &&
                a->my >= a->notesBar.y && a->my <= a->notesBar.y + a->notesBar.h;
            const bool overDoneBar = a->page == Page::Done && a->doneScrollMax > 0.5f && a->doneNotesBar.w > 0.f &&
                a->mx >= a->doneNotesBar.x - 10.f && a->mx <= a->doneNotesBar.x + a->doneNotesBar.w + 10.f &&
                a->my >= a->doneNotesBar.y && a->my <= a->doneNotesBar.y + a->doneNotesBar.h;
            const bool overErrBar = a->page == Page::Error && a->errScrollMax > 0.5f && a->errBar.w > 0.f &&
                a->mx >= a->errBar.x - 10.f && a->mx <= a->errBar.x + a->errBar.w + 10.f &&
                a->my >= a->errBar.y && a->my <= a->errBar.y + a->errBar.h;
            if (a->hover || a->notesScrollDrag || overBar || a->doneScrollDrag || overDoneBar || a->errScrollDrag || overErrBar) { SetCursor(LoadCursorW(nullptr, IDC_HAND)); return TRUE; }
        } break;
        case WM_DPICHANGED: if (a) {
            a->dpi = (float)HIWORD(w); fitWindow(h, a->dpi, (const RECT*)l);
            RECT rc; GetClientRect(h, &rc);
            a->g.freeBitmap(a->moonBmp); a->moonKey = -1;
            a->g.invalidateDeviceResources();
            a->g.createWindowTarget(h, rc.right, rc.bottom); a->g.setDpi(a->dpi);
        } return 0;
        case WM_CLOSE: if (a && a->page == Page::Working) return 0; DestroyWindow(h); return 0;
        case WM_DESTROY: KillTimer(h, 1); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// ====================================================================== command line
struct Args {
    bool silent = false, uninstall = false, fromTemp = false, deleteSettings = false;
    bool hasDir = false; std::wstring dir, targetDir, syncName;
    DWORD parentPid = 0;
    int saverMin = 0, sleepMin = 0;
    bool noSleep = false, run = false, noDesk = false, noStart = false, noGta = false, noHal = false, noNy = false, noXmas = false;
    bool sleepActionSet = false, shutdown = false;
    bool setUseGps = false, useGps = false;
    bool quakeWatchSet = false, quakeWatch = false, quakeSoundSet = false, quakeSound = true;
    int quakeRadiusKm = 0;
    bool stormWatchSet = false, stormWatch = false;
    int stormRadiusKm = 0;
};
static bool startsWithI(const std::wstring& s, const wchar_t* p) { size_t n = wcslen(p); return s.size() >= n && _wcsnicmp(s.c_str(), p, n) == 0; }
static Args parseArgsFromLine(const std::wstring& raw) {
    Args a;
    size_t i = 0, n = raw.size();
    auto skipWs = [&]() { while (i < n && (raw[i] == L' ' || raw[i] == L'\t')) ++i; };
    // Skip argv[0] (executable path)
    skipWs();
    if (i < n && raw[i] == L'"') {
        ++i;
        while (i < n && raw[i] != L'"') ++i;
        if (i < n) ++i;
    } else {
        while (i < n && raw[i] != L' ' && raw[i] != L'\t') ++i;
    }

    auto readSwitchToken = [&](std::wstring& out) -> bool {
        out.clear();
        skipWs();
        if (i >= n) return false;
        // Special handling for /D= (and "/D=...) so quoted trailing backslashes like /D="C:\Tools\Meridian\" /S never eat `/S`,
        // partially quoted paths like /D="%LOCALAPPDATA%"\Meridian /S assemble intact, and explicit empty `/D=` / `/D=""` sets `hasDir = true`.
        const bool leadQuote = (raw[i] == L'"');
        const size_t probe = leadQuote ? (i + 1) : i;
        if (probe + 3 <= n && _wcsnicmp(raw.c_str() + probe, L"/D=", 3) == 0) {
            i = probe + 3;
            std::wstring val;
            auto consumeContiguous = [&]() {
                bool inQ = false;
                while (i < n) {
                    const wchar_t c = raw[i];
                    if (!inQ && (c == L' ' || c == L'\t' || c == L'/')) break;
                    if (c == L'"') { inQ = !inQ; ++i; continue; }
                    val.push_back(c);
                    ++i;
                }
            };
            if (leadQuote) {
                while (i < n && raw[i] != L'"') val.push_back(raw[i++]);
                if (i < n && raw[i] == L'"') ++i;
                consumeContiguous();
            } else if (i < n && raw[i] == L'"') {
                ++i;
                while (i < n && raw[i] != L'"') val.push_back(raw[i++]);
                if (i < n && raw[i] == L'"') ++i;
                consumeContiguous();
            } else {
                while (i < n) {
                    if ((raw[i] == L' ' || raw[i] == L'\t') && i + 1 < n) {
                        size_t j = i;
                        while (j < n && (raw[j] == L' ' || raw[j] == L'\t')) ++j;
                        if (j < n && (raw[j] == L'/' || (raw[j] == L'"' && j + 1 < n && raw[j + 1] == L'/'))) break;
                    }
                    if (raw[i] == L'"') {
                        ++i;
                        while (i < n && raw[i] != L'"') val.push_back(raw[i++]);
                        if (i < n && raw[i] == L'"') ++i;
                        continue;
                    }
                    val.push_back(raw[i++]);
                }
                while (!val.empty() && (val.back() == L' ' || val.back() == L'\t')) val.pop_back();
            }
            out = L"/D=" + val;
            return true;
        }
        bool inQ = false;
        while (i < n) {
            wchar_t c = raw[i];
            if (!inQ && (c == L' ' || c == L'\t')) break;
            if (c == L'"') { inQ = !inQ; ++i; continue; }
            out.push_back(c);
            ++i;
        }
        return true;
    };

    std::wstring s;
    while (readSwitchToken(s)) {
        if (s.empty()) continue;
        if (startsWithI(s, L"/D=")) {
            a.hasDir = true;
            a.dir = s.substr(3);
            continue;
        }
        if (!_wcsicmp(s.c_str(), L"/S")) a.silent = true;
        else if (!_wcsicmp(s.c_str(), L"/uninstall")) a.uninstall = true;
        else if (!_wcsicmp(s.c_str(), L"/_from")) a.fromTemp = true;
        else if (!_wcsicmp(s.c_str(), L"/DeleteSettings")) a.deleteSettings = true;
        else if (startsWithI(s, L"/_dir=")) a.targetDir = s.substr(6);
        else if (startsWithI(s, L"/_parent=")) a.parentPid = (DWORD)wcstoul(s.c_str() + 9, nullptr, 10);
        else if (startsWithI(s, L"/_sync=")) a.syncName = s.substr(7);
        else if (startsWithI(s, L"/ScreenSaver=")) { int m = _wtoi(s.c_str() + 13); if (m >= 1) a.saverMin = m; }
        else if (startsWithI(s, L"/SleepAfter=")) { int m = _wtoi(s.c_str() + 12); if (m >= 1) a.sleepMin = m; }
        else if (!_wcsicmp(s.c_str(), L"/NoSleep")) a.noSleep = true;
        else if (!_wcsicmp(s.c_str(), L"/Shutdown")) { a.sleepActionSet = true; a.shutdown = true; }
        else if (startsWithI(s, L"/PowerAction=")) {
            const wchar_t* v = s.c_str() + 13;
            if (!_wcsicmp(v, L"shutdown") || !_wcsicmp(v, L"poweroff")) { a.sleepActionSet = true; a.shutdown = true; }
            else if (!_wcsicmp(v, L"sleep")) { a.sleepActionSet = true; a.shutdown = false; }
        }
        else if (!_wcsicmp(s.c_str(), L"/StartWithWindows")) a.run = true;
        else if (!_wcsicmp(s.c_str(), L"/NoDesktop")) a.noDesk = true;
        else if (!_wcsicmp(s.c_str(), L"/NoStartMenu")) a.noStart = true;
        else if (!_wcsicmp(s.c_str(), L"/NoGTA")) a.noGta = true;
        else if (!_wcsicmp(s.c_str(), L"/NoHalloween")) a.noHal = true;
        else if (!_wcsicmp(s.c_str(), L"/NoNewYear")) a.noNy = true;
        else if (!_wcsicmp(s.c_str(), L"/NoChristmas")) a.noXmas = true;
        else if (!_wcsicmp(s.c_str(), L"/UseGPS")) { a.setUseGps = true; a.useGps = true; }
        else if (!_wcsicmp(s.c_str(), L"/NoGPS")) { a.setUseGps = true; a.useGps = false; }
        else if (!_wcsicmp(s.c_str(), L"/Earthquakes")) { a.quakeWatchSet = true; a.quakeWatch = true; }
        else if (startsWithI(s, L"/Earthquakes=")) {
            a.quakeWatchSet = true; a.quakeWatch = true;
            int km = _wtoi(s.c_str() + 13); if (km >= 100) a.quakeRadiusKm = km;
        }
        else if (!_wcsicmp(s.c_str(), L"/NoEarthquakes")) { a.quakeWatchSet = true; a.quakeWatch = false; }
        else if (!_wcsicmp(s.c_str(), L"/NoQuakeSound")) { a.quakeSoundSet = true; a.quakeSound = false; }
        else if (!_wcsicmp(s.c_str(), L"/Storms")) { a.stormWatchSet = true; a.stormWatch = true; }
        else if (startsWithI(s, L"/Storms=")) {
            a.stormWatchSet = true; a.stormWatch = true;
            int km = _wtoi(s.c_str() + 8); if (km >= 100) a.stormRadiusKm = km;
        }
        else if (!_wcsicmp(s.c_str(), L"/NoStorms")) { a.stormWatchSet = true; a.stormWatch = false; }
    }
    return a;
}
static Args parseArgs() { return parseArgsFromLine(GetCommandLineW()); }
static std::wstring selfPath() { wchar_t b[MAX_PATH * 2]; DWORD n = GetModuleFileNameW(nullptr, b, MAX_PATH * 2); return n && n < MAX_PATH * 2 ? std::wstring(b, n) : L""; }
static void signalSilentSync(const std::wstring& syncName, DWORD rc) {
    if (syncName.empty()) return;
    if (HANDLE hm = OpenFileMappingW(FILE_MAP_WRITE, FALSE, (syncName + L"_rc").c_str())) {
        if (DWORD* p = (DWORD*)MapViewOfFile(hm, FILE_MAP_WRITE, 0, 0, sizeof(DWORD))) { *p = rc; UnmapViewOfFile(p); }
        CloseHandle(hm);
    }
    if (HANDLE he = OpenEventW(EVENT_MODIFY_STATE, FALSE, (syncName + L"_ev").c_str())) {
        SetEvent(he);
        CloseHandle(he);
    }
}
// Copies this program into %TEMP% and starts the copy as the uninstaller for `dir`.
// In silent mode (`silentRc != nullptr`), waits until the worker finishes removing the app and reports its real exit code (0/1/2/3/4/5),
// then exits so the worker can finish removing uninstall.exe and the empty folder right afterwards.
static bool startTempUninstaller(const std::wstring& self, const std::wstring& dir, bool silent, bool deleteSettings, int* silentRc) {
    if (self.empty()) return false;
    wchar_t tmp[MAX_PATH];
    const DWORD tn = GetTempPathW(MAX_PATH, tmp);
    if (tn == 0 || tn >= MAX_PATH) return false;
    wchar_t nm[80]; swprintf(nm, 80, L"meridian-uninstall-%lu-%08lx.exe", (unsigned long)GetCurrentProcessId(), (unsigned long)GetTickCount());
    std::wstring copy = std::wstring(tmp, tn) + nm;
    if (!CopyFileW(self.c_str(), copy.c_str(), FALSE)) return false;

    std::wstring cleanDir = dir;
    while (cleanDir.size() > 3 && (cleanDir.back() == L'\\' || cleanDir.back() == L'/')) cleanDir.pop_back();

    std::wstring syncName;
    HANDLE hMap = nullptr, hEv = nullptr;
    DWORD* rcPtr = nullptr;
    if (silent && silentRc) {
        syncName = L"Local\\MeridianUninst_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(GetTickCount());
        hMap = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(DWORD), (syncName + L"_rc").c_str());
        if (hMap) { rcPtr = (DWORD*)MapViewOfFile(hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(DWORD)); if (rcPtr) *rcPtr = 2; }
        hEv = CreateEventW(nullptr, TRUE, FALSE, (syncName + L"_ev").c_str());
    }

    if (silent && silentRc && (!hMap || !rcPtr || !hEv)) {
        if (rcPtr) UnmapViewOfFile(rcPtr);
        if (hMap) CloseHandle(hMap);
        if (hEv) CloseHandle(hEv);
        DeleteFileW(copy.c_str());
        *silentRc = 2;
        return false;
    }

    std::wstring cl = L"\"" + copy + L"\" /uninstall /_from \"/_dir=" + cleanDir + L"\"" + (silent ? L" /S" : L"") + (deleteSettings ? L" /DeleteSettings" : L"");
    if (!syncName.empty() && hMap && rcPtr && hEv)
        cl += L" /_parent=" + std::to_wstring(GetCurrentProcessId()) + L" /_sync=" + syncName;
    std::vector<wchar_t> c(cl.begin(), cl.end()); c.push_back(0);
    STARTUPINFOW si{}; si.cb = sizeof(si); PROCESS_INFORMATION pi{};
    if (!CreateProcessW(copy.c_str(), c.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        if (rcPtr) UnmapViewOfFile(rcPtr);
        if (hMap) CloseHandle(hMap);
        if (hEv) CloseHandle(hEv);
        DeleteFileW(copy.c_str());
        return false;
    }
    if (silent && silentRc && hEv && rcPtr) {
        HANDLE hs[2] = {hEv, pi.hProcess};
        DWORD wr = WaitForMultipleObjects(2, hs, FALSE, 120000);
        if (wr == WAIT_OBJECT_0) *silentRc = (int)*rcPtr;
        else if (wr == WAIT_OBJECT_0 + 1) { DWORD ec = 2; GetExitCodeProcess(pi.hProcess, &ec); *silentRc = (int)ec; }
        else *silentRc = 2;
    }
    if (rcPtr) UnmapViewOfFile(rcPtr);
    if (hMap) CloseHandle(hMap);
    if (hEv) CloseHandle(hEv);
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    return true;
}
static void applyArgs(const Args& a, inst::Options& o) {
    if (a.hasDir) o.dir = a.dir;
    if (a.saverMin) { o.saver = true; o.saverMinutes = std::max(inst::kAwayMin, std::min(inst::kAwayMax, a.saverMin)); }
    if (a.sleepMin) { o.saver = true; o.sleep = true; o.sleepMinutes = std::max(inst::kSleepMin, std::min(inst::kSleepMax, a.sleepMin)); }       // sleep or shut down only happens after Meridian has turned on, so it needs the screen saver
    if (a.sleepActionSet) {
        o.sleepShutdown = a.shutdown;
        if (a.shutdown && !a.noSleep && !o.sleep) { o.saver = true; o.sleep = true; }
    }
    if (a.noSleep) o.sleep = false;
    if (a.run) o.runAtLogon = true;
    if (a.noDesk) o.desktop = false;
    if (a.noStart) o.startMenu = false;
    if (a.noGta) o.gta = false;
    if (a.noHal) o.halloween = false;
    if (a.noNy) o.newyear = false;
    if (a.noXmas) o.christmas = false;
    if (a.setUseGps) { o.prefs.apply = true; o.prefs.setUseGps = true; o.prefs.useGps = a.useGps; }
    if (a.quakeWatchSet || a.quakeSoundSet || a.quakeRadiusKm >= 100) {
        o.prefs.apply = true; o.prefs.setQuakes = true;
        if (a.quakeWatchSet) o.prefs.quakeWatch = a.quakeWatch;
        if (a.quakeSoundSet) o.prefs.quakeSound = a.quakeSound;
        if (a.quakeRadiusKm >= 100) o.prefs.quakeRadiusKm = std::max(100, std::min(5000, a.quakeRadiusKm));
    }
    if (a.stormWatchSet || a.stormRadiusKm >= 100) {
        o.prefs.apply = true; o.prefs.setStorms = true;
        if (a.stormWatchSet) o.prefs.stormWatch = a.stormWatch;
        if (a.stormRadiusKm >= 100) o.prefs.stormRadiusKm = std::max(100, std::min(6000, a.stormRadiusKm));
    }
}
// the uninstaller runs from a copy in %TEMP%, so that the original uninstall.exe can be deleted with the rest of the folder
static void deleteSelfLater(const std::wstring& exe) {
    if (exe.empty()) return;
    for (wchar_t ch : exe) if (ch == L'"' || ch < 32) return;
    wchar_t sysDir[MAX_PATH];
    UINT n = GetSystemDirectoryW(sysDir, MAX_PATH);
    std::wstring cmdExe = (n > 0 && n < MAX_PATH) ? std::wstring(sysDir, n) + L"\\cmd.exe" : L"cmd.exe";
    SetEnvironmentVariableW(L"MERIDIAN_DEL", exe.c_str());
    std::wstring cmd = L"\"cmd.exe\" /D /C ping -n 3 127.0.0.1 >nul & del /F /Q \"%MERIDIAN_DEL%\"";
    STARTUPINFOW si{}; si.cb = sizeof(si); si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE; PROCESS_INFORMATION pi{};
    std::vector<wchar_t> c(cmd.begin(), cmd.end()); c.push_back(0);
    if (CreateProcessW(cmdExe.c_str(), c.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | DETACHED_PROCESS, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hProcess); CloseHandle(pi.hThread); }
}

static bool isTempUninstallerCopy(const std::wstring& self) {
    if (self.empty()) return false;
    wchar_t tmp[MAX_PATH];
    const DWORD tn = GetTempPathW(MAX_PATH, tmp);
    if (tn == 0 || tn >= MAX_PATH) return false;
    const std::wstring tempDir(tmp, tn);
    const std::wstring nm = inst::exeName(self);
    return inst::sameInstallDir(inst::parentDir(self), tempDir) &&
           nm.size() > 19 && _wcsnicmp(nm.c_str(), L"meridian-uninstall-", 19) == 0;
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Args args = parseArgs();
    const std::wstring self = selfPath();
    // Never trust unvalidated `/_from` on a non-temp binary (prevents self-deleting Meridian-Setup or bypassing ownership checks!).
    if (args.fromTemp && !isTempUninstallerCopy(self)) args.fromTemp = false;
    // RAII guard ensures `%TEMP%\meridian-uninstall-*.exe` is ALWAYS scheduled for deletion on EVERY exit path!
    struct TempSelfGuard {
        bool active;
        std::wstring path;
        ~TempSelfGuard() { if (active) deleteSelfLater(path); }
    } tempGuard{args.fromTemp, self};

    // ---- an uninstaller started from an install folder (whether double-clicked or passed /uninstall) ALWAYS binds strictly to its own folder.
    // A stale or orphaned uninstall.exe must NEVER open the update wizard or target a different registered installation.
    std::wstring selfTargetDir;
    const inst::UninstLaunchAction uAct = inst::resolveUninstallerLaunch(self, args.fromTemp, selfTargetDir);
    if (uAct == inst::UninstLaunchAction::RejectUnowned) {
        if (!args.silent) MessageBoxW(nullptr,
            (L"This uninstaller does not belong to an active Meridian installation in:\n" + selfTargetDir +
             L"\n\nTo remove Meridian, use Settings > Apps or run uninstall.exe from the current install folder.").c_str(),
            L"Meridian Setup", MB_ICONWARNING);
        signalSilentSync(args.syncName, 2);
        return 2;
    }
    if (uAct == inst::UninstLaunchAction::RunForSelfDir) {
        args.uninstall = true;
        int silentRc = args.silent ? 2 : 0;
        if (startTempUninstaller(self, selfTargetDir, args.silent, args.deleteSettings, args.silent ? &silentRc : nullptr)) return silentRc;
        if (args.silent) return 2;
        args.targetDir = selfTargetDir;                 // could not make the copy: uninstall in place (the uninstaller itself may stay behind)
    }

    // one setup at a time (the uninstaller's temporary copy is a different step, so it is not blocked by the program that started it)
    const wchar_t* mutexName = args.fromTemp ? L"Local\\MeridianSetupUninstallStep" : L"Local\\MeridianSetupRunning";
    HANDLE once = nullptr;
    {
        const ULONGLONG deadline = (args.silent && args.fromTemp) ? (GetTickCount64() + 8000ULL) : 0ULL;
        for (;;) {
            once = CreateMutexW(nullptr, FALSE, mutexName);
            const DWORD merr = GetLastError();
            if (!once || merr != ERROR_ALREADY_EXISTS) break;
            if (deadline == 0ULL || GetTickCount64() >= deadline) {
                CloseHandle(once);
                once = nullptr;
                if (!args.silent) MessageBoxW(nullptr, L"Meridian Setup is already open.", L"Meridian Setup", MB_ICONINFORMATION);
                signalSilentSync(args.syncName, 4);
                return 4;
            }
            CloseHandle(once);
            once = nullptr;
            Sleep(80);
        }
    }

    Payload pl;
    if (!pl.load(song::key())) {
        if (!args.silent) MessageBoxW(nullptr, L"This setup file is damaged. Please download it again.", L"Meridian Setup", MB_ICONERROR);
        signalSilentSync(args.syncName, 1);
        return 1;
    }

    App app; gApp = &app;
    app.pl = pl; app.fromTemp = args.fromTemp;
    app.ex = inst::detect();
    app.mode = args.uninstall ? Mode::Uninstall : Mode::Install;
    if (args.uninstall) {
        std::wstring td = !args.targetDir.empty() ? args.targetDir : (app.ex.found ? app.ex.dir : L"");
        while (td.size() > 3 && (td.back() == L'\\' || td.back() == L'/')) td.pop_back();
        app.targetDir = td;
        if (app.targetDir.empty()) {
            if (!args.silent) MessageBoxW(nullptr, L"Meridian does not seem to be installed for this user.", L"Meridian Setup", MB_ICONINFORMATION);
            signalSilentSync(args.syncName, 1);
            return 1;
        }
        app.deleteSettings = args.deleteSettings;
        app.ex.saver = app.ex.found && app.ex.saver;
    }
    app.opt.dir = app.ex.found ? app.ex.dir : inst::defaultDir();
    if (app.ex.found) { app.opt.startMenu = app.ex.startMenu; app.opt.desktop = app.ex.desktop; app.opt.runAtLogon = app.ex.runAtLogon; app.opt.saver = app.ex.saver;
                        app.opt.saverMinutes = app.ex.saverMinutes; app.opt.gta = app.ex.gta; app.opt.halloween = app.ex.halloween; app.opt.newyear = app.ex.newyear; app.opt.christmas = app.ex.christmas;
                        app.opt.sleep = app.ex.sleep; app.opt.sleepMinutes = app.ex.sleepMinutes; app.opt.sleepShutdown = app.ex.sleepShutdown; }
    inst::loadSetupPrefs(app.opt.prefs);
    applyArgs(args, app.opt);

    // ---- silent: no window at all, the exit code says how it went
    if (args.silent) {
        SetupOperation operation;
        if (!operation.acquired()) {
            const int rc = operation.busy() ? 4 : 2;
            signalSilentSync(args.syncName, rc);
            return rc;
        }
        int rc = 0;
        bool deferredCleanupReady = false;
        const bool deferSelf = args.uninstall && args.fromTemp && !args.syncName.empty();
        HANDLE hParent = (deferSelf && args.parentPid) ? OpenProcess(SYNCHRONIZE, FALSE, args.parentPid) : nullptr;
        inst::Progress none = [](double, const std::wstring&) {};
        if (args.uninstall) {
            inst::UninstallResult ur = inst::uninstallEx(pl, app.targetDir, args.deleteSettings, none, deferSelf);
            deferredCleanupReady = ur.filesRemoved;
            if (!ur.error.empty()) rc = ur.stillRunning ? 3 : 2;
            else if (!ur.warning.empty()) rc = 5;
        } else {
            inst::InstallResult ir = inst::installEx(pl, app.opt, none);
            if (!ir.error.empty()) rc = ir.stillRunning ? 3 : 2;
            else if (!ir.actionWarnings.empty()) rc = 5;    // installed, but requested integration or old-folder cleanup failed (F15)
        }
        if (deferSelf) {
            signalSilentSync(args.syncName, (DWORD)rc);      // wake the waiting caller with the real exit code
            if (deferredCleanupReady) {
                if (hParent) { WaitForSingleObject(hParent, 10000); CloseHandle(hParent); hParent = nullptr; }
                inst::finishDeferredUninstall(app.targetDir);
            }
        }
        if (hParent) CloseHandle(hParent);
        if (once) { CloseHandle(once); once = nullptr; }
        return rc;
    }

    // ---- the wizard
    if (!app.g.init()) { MessageBoxW(nullptr, L"Setup could not start Direct2D / DirectWrite. Please make sure Windows is up to date.", L"Meridian Setup", MB_ICONERROR); return 1; }
#ifdef MERIDIAN_SETUP_SHOT
    {
        std::wstring shotDir;
        int argc = 0; LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        for (int i = 1; argv && i < argc; ++i) {
            std::wstring s = argv[i];
            if (startsWithI(s, L"/shotdir=")) shotDir = s.substr(9);
        }
        if (argv) LocalFree(argv);
        if (!shotDir.empty()) {
            CreateDirectoryW(shotDir.c_str(), nullptr);
            if (!app.g.createOffscreenTarget(W, H)) { app.g.shutdown(); if (once) CloseHandle(once); CoUninitialize(); return 5; }
            app.g.setDpi(96.f);
            app.init();
            while (!moonsprite::ready()) Sleep(5);
            app.pageT = 1.f;
            app.stepAnim = 1.f;
            app.stepAnim2 = 1.f;
            auto snap = [&](const wchar_t* name) {
                app.pageT = 1.f;
                app.dtLast = 0.08f;
                for (int k = 0; k < 18; ++k) app.draw();
                app.dtLast = 0.016f;
                app.g.savePng((shotDir + L"\\" + name + L".png").c_str());
            };
            // 1. Fresh Welcome
            app.mode = Mode::Install; app.ex.found = false; app.uninstallFromSetup = false;
            app.page = Page::Welcome; app.hover = I_PRIMARY; app.mx = RX + RW - 80; app.my = 498;
            snap(L"setup_welcome");
            // 2. Existing install (Update / Uninstall)
            app.ex.found = true; app.ex.version = L"3.0.0"; app.ex.dir = L"C:\\Users\\demo\\AppData\\Local\\Programs\\Meridian";
            app.opt.dir = app.ex.dir; app.page = Page::Welcome;
            snap(L"setup_update");
            // 3. Uninstall confirmation (active folder)
            app.mode = Mode::Uninstall; app.uninstallFromSetup = true; app.targetDir = app.ex.dir;
            app.ex.saver = true; app.deleteSettings = false; app.page = Page::Welcome; app.hover = 0;
            snap(L"setup_uninstall");
            // 3b. Uninstall confirmation (cleaning up an older partially-moved folder with a 115-char space-free path — F12)
            app.targetDir = L"C:\\Users\\VeryLongAccountNameWithoutSpaces\\AppData\\Local\\Programs\\Meridian-Previous-Installation-Folder-Number-One";
            app.page = Page::Welcome;
            snap(L"setup_uninstall_old");
            app.targetDir = app.ex.dir;
            // 4. Customise
            app.mode = Mode::Install; app.ex.found = false; app.uninstallFromSetup = false;
            app.opt.dir = L"C:\\Users\\demo\\AppData\\Local\\Programs\\Meridian";
            app.opt.startMenu = true; app.opt.desktop = true; app.opt.runAtLogon = false;
            app.opt.gta = true; app.opt.halloween = true; app.opt.christmas = true; app.opt.newyear = true;
            app.page = Page::Customise;
            snap(L"setup_customise");
            // 5. Away (with Sleep default enabled)
            app.opt.saver = true; app.opt.saverMinutes = 10; app.opt.sleep = true; app.opt.sleepMinutes = 60; app.opt.sleepShutdown = false;
            app.page = Page::Away;
            snap(L"setup_away");
            // 5b. Away (with Shut down selected)
            app.opt.sleepShutdown = true;
            snap(L"setup_away_shutdown");
            app.opt.sleepShutdown = false;
            // 5c. Place & alerts (clean opt-in defaults)
            app.opt.prefs = inst::SetupPrefs{};
            app.locBusy = false; app.locErr.clear();
            app.page = Page::Prefs;
            snap(L"setup_prefs_default");
            // 5d. Place & alerts (opted-in GPS place + Earthquakes + Storms)
            app.opt.prefs.apply = true;
            app.opt.prefs.setUseGps = true; app.opt.prefs.useGps = true;
            app.opt.prefs.hasLocation = true;
            app.opt.prefs.locName = "London"; app.opt.prefs.locCountry = "GB";
            app.opt.prefs.locSource = "Windows location";
            app.opt.prefs.locLat = 51.5074; app.opt.prefs.locLon = -0.1278;
            app.opt.prefs.setQuakes = true; app.opt.prefs.quakeWatch = true; app.opt.prefs.quakeSound = true; app.opt.prefs.quakeRadiusKm = 1000;
            app.opt.prefs.setStorms = true; app.opt.prefs.stormWatch = true; app.opt.prefs.stormRadiusKm = 1500;
            snap(L"setup_prefs");
            // 6. Notes (scrolled + middle-mouse reticle)
            app.page = Page::Notes; app.draw();
            app.scrollTarget = app.scrollShown = std::min(app.scrollMax, 140.f);
            app.midScrollActive = true; app.midScrollOriginX = RX + 230.f; app.midScrollOriginY = 270.f;
            app.mx = RX + 230.f; app.my = 315.f;
            snap(L"setup_notes");
            app.stopNotesScrollModes();
            // 7. Working (progress)
            app.page = Page::Working; app.progShown = 0.62;
            EnterCriticalSection(&app.cs);
            app.progLog = {{0.0, L"Getting ready"}, {0.25, L"Installing Meridian 3.0.5.4"}, {0.62, L"Setting up Start menu and screen saver"}};
            LeaveCriticalSection(&app.cs);
            snap(L"setup_working");
            // 8. Done (with preloaded weather + alerts + Shut down summary)
            EnterCriticalSection(&app.cs);
            app.lastInstallRes = inst::InstallResult{};
            app.lastInstallRes.installed = true;
            app.lastInstallRes.startMenuApplied = true;
            app.lastInstallRes.desktopApplied = true;
            app.lastInstallRes.saverApplied = true;
            app.lastInstallRes.sleepApplied = true;
            app.lastInstallRes.prefsApplied = true;
            app.weatherPreloaded = true;
            LeaveCriticalSection(&app.cs);
            app.opt.sleepShutdown = true;
            app.page = Page::Done; app.progShown = 1.0; app.buildSummary();
            snap(L"setup_done");
            app.opt.sleepShutdown = false;
            app.opt.prefs = inst::SetupPrefs{};
            EnterCriticalSection(&app.cs); app.lastInstallRes = inst::InstallResult{}; app.weatherPreloaded = false; LeaveCriticalSection(&app.cs);
            // 8b. Done with multiple warnings + partial-move cleanup button + scrollable notes box (F02, F13)
            EnterCriticalSection(&app.cs);
            app.lastInstallRes = inst::InstallResult{};
            app.lastInstallRes.installed = true;
            app.lastInstallRes.startMenuApplied = true;
            app.lastInstallRes.desktopApplied = true;
            app.lastInstallRes.saverApplied = true;
            app.lastInstallRes.sleepApplied = true;
            app.lastInstallRes.pendingOldDir = L"C:\\Users\\demo\\AppData\\Local\\Programs\\Meridian-Old";
            app.warnMsgs = {
                L"Meridian moved to C:\\Users\\demo\\AppData\\Local\\Programs\\Meridian-New, but these old files in C:\\Users\\demo\\AppData\\Local\\Programs\\Meridian-Old could not be removed: Meridian.exe. Close any program using them and run \"C:\\Users\\demo\\AppData\\Local\\Programs\\Meridian-Old\\uninstall.exe\" /uninstall to finish cleanup.",
                L"Kept your custom themes\\gta6\\theme.json (packaged copy saved as themes\\gta6\\theme.json.meridian-new).",
                L"Kept your custom themes\\halloween\\theme.json (packaged copy saved as themes\\halloween\\theme.json.meridian-new).",
                L"Kept your custom LICENSE (packaged copy saved as LICENSE.meridian-new)."
            };
            app.lastInstallRes.warnings = app.warnMsgs;
            LeaveCriticalSection(&app.cs);
            app.buildSummary();
            snap(L"setup_done_warn");
            EnterCriticalSection(&app.cs); app.warnMsgs.clear(); app.lastInstallRes = inst::InstallResult{}; LeaveCriticalSection(&app.cs);
            // 9. Error (short)
            app.go(Page::Error);
            EnterCriticalSection(&app.cs);
            app.errMsg = L"Meridian is running and could not be closed automatically. Close Meridian from the taskbar and choose Try again, or install into a new folder.";
            LeaveCriticalSection(&app.cs);
            snap(L"setup_error");
            // 9b. Error (long multi-file locked list — R14 scrollable error details)
            app.go(Page::Error);
            EnterCriticalSection(&app.cs);
            app.errMsg = L"Could not remove all files in C:\\Users\\demo\\AppData\\Local\\Programs\\Meridian. Still locked: "
                L"Meridian.exe, Meridian.scr, uninstall.exe, README.txt, LICENSE, "
                L"licenses\\Sora-OFL.txt, licenses\\InstrumentSerif-OFL.txt, licenses\\DMMono-OFL.txt, licenses\\QuakeAlert-CC0.txt, "
                L"themes\\gta6\\theme.json, themes\\gta6\\bg_day.jpg, themes\\gta6\\bg_night.jpg, themes\\gta6\\bg_dusk.jpg, themes\\gta6\\bg_dawn.jpg, themes\\gta6\\bg_sunset.jpg, "
                L"themes\\gta6\\font_display.ttf, themes\\gta6\\font_mono.ttf, themes\\gta6\\preview.png, "
                L"themes\\halloween\\theme.json, themes\\halloween\\bg_day.jpg, themes\\halloween\\bg_night.jpg, themes\\halloween\\bg_dusk.jpg, themes\\halloween\\bg_dawn.jpg, "
                L"themes\\halloween\\font_display.ttf, themes\\halloween\\preview.png, "
                L"themes\\_template\\theme.json, themes\\_template\\README.txt, themes\\README.txt. "
                L"Close any program using them (such as Explorer preview or antivirus) and run uninstall again.";
            LeaveCriticalSection(&app.cs);
            snap(L"setup_error_long");
            // 10. Live Win32 WndProc interactive click-through verification (real SetCapture/ReleaseCapture/WM_CAPTURECHANGED!)
            {
                WNDCLASSEXW twc{}; twc.cbSize = sizeof(twc); twc.lpfnWndProc = WndProc; twc.hInstance = hInst; twc.lpszClassName = L"MeridianSetupTestWnd";
                RegisterClassExW(&twc);
                HWND th = CreateWindowExW(0, L"MeridianSetupTestWnd", L"", WS_POPUP, -32000, -32000, W, H, nullptr, nullptr, hInst, nullptr);
                if (!th) { app.g.shutdown(); if (once) CloseHandle(once); CoUninitialize(); return 10; }
                app.hwnd = th;
                app.dpi = 96.f;
                auto findHitCenter = [&](int id, int& px, int& py) -> bool {
                    app.pageT = 1.f;
                    app.draw();
                    for (int i = (int)app.hits.size() - 1; i >= 0; --i) {
                        if (app.hits[i].id == id) {
                            px = (int)std::lround(app.hits[i].r.x + app.hits[i].r.w * 0.5f);
                            py = (int)std::lround(app.hits[i].r.y + app.hits[i].r.h * 0.5f);
                            return true;
                        }
                    }
                    return false;
                };
                auto clickId = [&](int id) -> bool {
                    int px = 0, py = 0;
                    if (!findHitCenter(id, px, py)) return false;
                    LPARAM lp = MAKELPARAM(px, py);
                    SendMessageW(th, WM_MOUSEMOVE, 0, lp);
                    SendMessageW(th, WM_LBUTTONDOWN, MK_LBUTTON, lp);
                    SendMessageW(th, WM_LBUTTONUP, 0, lp);
                    return true;
                };
                int failStep = 0;
                // R14: Verify long error message overflows cleanly into scrollable view, responds to VK_END and WM_MOUSEWHEEL.
                app.pageT = 1.f; app.draw();
                if (app.errScrollMax <= 20.f) failStep = 22;
                if (!failStep) {
                    SendMessageW(th, WM_KEYDOWN, VK_END, 0);
                    if (std::fabs(app.errScrollTarget - app.errScrollMax) > 1.f) failStep = 23;
                }
                if (!failStep) {
                    const int ex = (int)std::lround(app.errView.x + app.errView.w * 0.5f);
                    const int ey = (int)std::lround(app.errView.y + app.errView.h * 0.5f);
                    SendMessageW(th, WM_MOUSEMOVE, 0, MAKELPARAM(ex, ey));
                    const float beforeW = app.errScrollTarget;
                    SendMessageW(th, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), 0);
                    if (app.errScrollTarget >= beforeW - 1.f) failStep = 24;
                }
                app.mode = Mode::Install; app.ex.found = true; app.ex.version = L"3.0.5.4"; app.ex.dir = L"C:\\MeridianNonExistentTestDir";
                app.opt.dir = app.ex.dir; app.uninstallFromSetup = false; app.cleanupFromDone = false;
                app.go(Page::Welcome);
                // Click Customise link on Update screen
                if (!clickId(I_LINK_CUSTOM) || app.page != Page::Customise) failStep = 11;
                // Click Desktop toggle on Customise screen
                if (!failStep) {
                    const bool prevDesk = app.opt.desktop;
                    if (!clickId(I_T_DESK) || app.opt.desktop == prevDesk) failStep = 12;
                }
                // Click Next -> Away -> test Sleep/Shut down pills -> Next -> Prefs -> test GPS/Quakes/Storms -> Back -> Away -> Back -> Customise -> Back -> Welcome
                if (!failStep && (!clickId(I_PRIMARY) || app.page != Page::Away)) failStep = 13;
                if (!failStep) {
                    app.opt.saver = true; app.opt.sleep = true; app.opt.sleepShutdown = false;
                    app.stepAnim = 1.f; app.stepAnim2 = 1.f;
                    if (!clickId(I_ACT_SHUTDOWN) || !app.opt.sleepShutdown) failStep = 25;
                }
                if (!failStep && (!clickId(I_ACT_SLEEP) || app.opt.sleepShutdown)) failStep = 26;
                if (!failStep && (!clickId(I_PRIMARY) || app.page != Page::Prefs)) failStep = 27;
                if (!failStep) {
                    app.opt.prefs = inst::SetupPrefs{};
                    if (!clickId(I_T_GPS) || !app.opt.prefs.useGps) failStep = 28;
                }
                if (!failStep && (!clickId(I_T_QUAKE) || !app.opt.prefs.quakeWatch)) failStep = 29;
                if (!failStep && (!clickId(I_QCHIP2) || app.opt.prefs.quakeRadiusKm != 1000)) failStep = 30;
                if (!failStep && (!clickId(I_T_QSOUND) || app.opt.prefs.quakeSound)) failStep = 31;
                if (!failStep && (!clickId(I_T_STORM) || !app.opt.prefs.stormWatch)) failStep = 32;
                if (!failStep && (!clickId(I_SPLUS) || app.opt.prefs.stormRadiusKm != 2500)) failStep = 33;
                if (!failStep && (!clickId(I_SCHIP1) || app.opt.prefs.stormRadiusKm != 1000)) failStep = 34;
                if (!failStep && (!clickId(I_BACK) || app.page != Page::Away)) failStep = 35;
                if (!failStep && (!clickId(I_BACK) || app.page != Page::Customise)) failStep = 14;
                if (!failStep && (!clickId(I_BACK) || app.page != Page::Welcome)) failStep = 15;
                // Click What's new link on Update screen -> Notes -> Back -> Welcome
                if (!failStep && (!clickId(I_LINK_NOTES) || app.page != Page::Notes)) failStep = 16;
                if (!failStep && (!clickId(I_BACK) || app.page != Page::Welcome)) failStep = 17;
                // Click Uninstall -> Cancel -> back to Install Welcome
                if (!failStep && (!clickId(I_UNINSTALL) || app.mode != Mode::Uninstall || app.page != Page::Welcome)) failStep = 18;
                if (!failStep && (!clickId(I_SECOND) || app.mode != Mode::Install || app.page != Page::Welcome)) failStep = 19;
                // External capture loss (Alt+Tab mid-press) MUST cancel pending click cleanly!
                if (!failStep) {
                    int px = 0, py = 0;
                    if (!findHitCenter(I_LINK_CUSTOM, px, py)) failStep = 20;
                    else {
                        LPARAM lp = MAKELPARAM(px, py);
                        SendMessageW(th, WM_MOUSEMOVE, 0, lp);
                        SendMessageW(th, WM_LBUTTONDOWN, MK_LBUTTON, lp);
                        SendMessageW(th, WM_CAPTURECHANGED, 0, 0);
                        SendMessageW(th, WM_LBUTTONUP, 0, lp);
                        if (app.page != Page::Welcome) failStep = 21;
                    }
                }
                app.hwnd = nullptr;
                DestroyWindow(th);
                UnregisterClassW(L"MeridianSetupTestWnd", hInst);
                if (failStep) {
                    moonsprite::shutdown(); app.g.freeBitmap(app.moonBmp); app.g.shutdown();
                    if (once) CloseHandle(once); CoUninitialize();
                    return failStep;
                }
            }
            moonsprite::shutdown();
            app.g.freeBitmap(app.moonBmp);
            app.g.shutdown();
            if (once) CloseHandle(once);
            CoUninitialize();
            return 0;
        }
    }
#endif
    WNDCLASSEXW wc{}; wc.cbSize = sizeof(wc); wc.lpfnWndProc = WndProc; wc.hInstance = hInst; wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_APP)); wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW); wc.hbrBackground = nullptr; wc.lpszClassName = CLASS_NAME;
    RegisterClassExW(&wc);
    const wchar_t* title = args.uninstall ? L"Uninstall Meridian" : L"Meridian Setup  ·  Sonnet Edition";
    song::start();                                         // the song starts with the setup window (it decodes on its own thread while the window opens)
    auto earlyCleanup = [&]() {
        app.shutdownLocate();
        song::shutdown();
        moonsprite::shutdown();
        app.g.freeBitmap(app.moonBmp);
        app.g.shutdown();
        if (once) { CloseHandle(once); once = nullptr; }
        CoUninitialize();
    };
    app.hwnd = CreateWindowExW(0, CLASS_NAME, title, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, CW_USEDEFAULT, CW_USEDEFAULT, 900, 620, nullptr, nullptr, hInst, nullptr);
    if (!app.hwnd) { earlyCleanup(); return 1; }
    app.dpi = dpiOf(app.hwnd);
    fitWindow(app.hwnd, app.dpi, nullptr);
    { BOOL dark = TRUE; DwmSetWindowAttribute(app.hwnd, 20, &dark, sizeof(dark));
      COLORREF cap = RGB(0x08, 0x0B, 0x24), txt = RGB(0xB8, 0xC2, 0xE8), bor = RGB(0x1A, 0x1E, 0x4A);
      DwmSetWindowAttribute(app.hwnd, 35, &cap, sizeof(cap)); DwmSetWindowAttribute(app.hwnd, 36, &txt, sizeof(txt)); DwmSetWindowAttribute(app.hwnd, 34, &bor, sizeof(bor)); }
    RECT rc; GetClientRect(app.hwnd, &rc);
    if (!app.g.createWindowTarget(app.hwnd, rc.right, rc.bottom)) { MessageBoxW(nullptr, L"Setup could not create its window surface.", L"Meridian Setup", MB_ICONERROR); DestroyWindow(app.hwnd); earlyCleanup(); return 1; }
    app.g.setDpi(app.dpi);
    if (args.uninstall) app.opt.saver = false;
    app.init();
    SetTimer(app.hwnd, 1, 16, nullptr);
    ShowWindow(app.hwnd, SW_SHOW); UpdateWindow(app.hwnd); SetForegroundWindow(app.hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    app.shutdownLocate();
    song::shutdown();
    moonsprite::shutdown();
    if (app.worker) { WaitForSingleObject(app.worker, INFINITE); CloseHandle(app.worker); app.worker = nullptr; }
    app.g.freeBitmap(app.moonBmp);
    app.g.shutdown();
    if (once) CloseHandle(once);
    CoUninitialize();
    return 0;
}
