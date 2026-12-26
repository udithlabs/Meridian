// Shared scene helpers (implemented in scene_common.cpp, used by scene.cpp / scene_faces.cpp).
#pragma once
#include "app.h"

namespace app {

inline std::wstring Ws(const std::string& s) { return util::widen(s); }

struct ClockParts { std::wstring hm, sec, ampm; };
ClockParts clockParts(const App& a);
std::string tempStr(const App& a, double celsius);             // "28°"
std::string clockStr(const App& a, double t);                  // "5:58 AM" / "17:58"
std::string clockStrDay(const App& a, double t);               // same, prefixed with the weekday when not today

gfx::Color tint(const gfx::Palette& P, const gfx::Color& c);   // pull a fixed colour toward ember when the red theme is on

struct SkyCol { gfx::Color zen, hor; };
SkyCol skyColors(double sunAlt, float cloud);

void addHit(App& a, float x, float y, float w, float h, int id);
void drawGlassEffects(Ctx& c, uint64_t key, const glassfx::Pose& gp, bool active, bool cardStyle = false);
void drawButton(Ctx& c, float x, float y, float w, float h, const std::wstring& label, bool active, int hitId, gfx::FontId font = gfx::F_MONO_M, float size = 15.f, uint64_t glassKey = 0, bool allowHover = true);
struct SegItem { std::wstring label; float x, w; bool active; int hitId; uint64_t glassKey; };
void drawSlidingButtons(Ctx& c, int slideSlot, float y, float h, const std::vector<SegItem>& items, gfx::FontId font, float size, bool allowHover = true);

// sky face parts
gfx::Pt domeProject(float cx, float cy, float R, double alt, double az);
void drawDome(Ctx& c, float cx, float cy, float R, bool labels);
void drawOrrery(Ctx& c, float cx, float cy, float R, bool labels, bool compact = false);
void orreryRelease(gfx::Gfx& g);
void drawDayBand(Ctx& c, float x, float y, float w, float h);
void drawHourly(Ctx& c, float x, float y, float w, float h);
void drawWeatherBlock(Ctx& c, float x, float y, float w, float h);
void drawTodayList(Ctx& c, float x, float y, float w, float h, int page = 0, int totalPages = 1);
void drawSunMoonLines(Ctx& c, float x, float y, float w);
// Floating Liquid Glass mini-widget on Sky & Quiet (renders only active Timer / Stopwatch / Alarm items; returns height or 0)
float drawLiveTimerWidget(Ctx& c, float x, float y, float maxW, bool centered);

// weather behind the clock on the Quiet face (scene_quiet.cpp)
void drawQuietFx(Ctx& c);
void drawSunFlare(Ctx& c);
void drawScenery(Ctx& c);                                // behind the Quiet and Sky faces: the theme's own scenery (Midnight sky, Sunlit II rays) and the sun flare
void drawSpace(Ctx& c);                                  // Midnight: stars, nebula, planet, meteors, comet
void drawSunRays(Ctx& c);                                // Sunlit II: rays of sunlight and wisps of cloud
void drawSpaceFront(Ctx& c);                             // Midnight: the saucer, in front of everything, once a day
bool spaceBusyNow(const App& a, double now);             // a meteor, the comet or the saucer is on screen right now (the frame loop draws fast frames)
double spaceNextStart(const App& a, double now);         // when the next one starts (unix seconds), so a short meteor is never missed between slow frames
void spaceRelease(gfx::Gfx& g);
void drawSkyRain(Ctx& c);                                // rain & snow behind everything on the Sky face (Settings > Quiet > Rain & snow on the Sky tab)
void drawFocusBackdrop(Ctx& c);                          // Focus tab ambient weather / starry / midnight backdrop
void drawSpaceBackdropOnly(Ctx& c);                      // Galaxy deep sky & subtle meteors (no saucer), used by Focus tab Stars mode
void drawMidnightBackdropOnly(Ctx& c, float weatherDim = 0.f, bool explicitMode = false); // Midnight Prussian-velvet lunar airglow & zenith stars, used by Midnight theme & Focus tab Midnight mode
void drawQuietFront(Ctx& c, float midY, float clockH);   // the one cloud (and gentle snow/rain) that drifts in front of the time (drawn after the text)
void drawQuietWetReflection(Ctx& c, float x0, float baseY, float capH, float em, const std::wstring& hm, float dateBottomY); // wet-horizon mirrored clock reflection on Quiet
std::string quietFxDescribe(const App& a);

// theme packs (scene_theme.cpp): the scene behind the faces, and the extra tabs a pack brings. mul fades the scene (0..1)
void drawThemeBackdrop(Ctx& c, themes::Pack& p, bool full, float mul);
void drawThemeFace(Ctx& c, themes::Pack& p, themes::Face& face);
// hardware-accurate discrete LED dot-matrix New Year countdown renderer (scene_dotmatrix.cpp)
void drawDotMatrixNewYear(Ctx& c, const themes::Pack& pk, float opacity);
void dotmatrixRelease(gfx::Gfx& g);
void asciiRelease(gfx::Gfx& g);

// widgets (scene_widgets.cpp)
void drawWidgetTile(Ctx& c, int id, float x, float y, float w, float h);

// the rotating panel and its parts (scene_panel.cpp)
void drawSkyPanel(Ctx& c, float x, float y, float w, float h);
// the rotor shared by the Sky panel and the Widgets face
bool rotorUpdate(App& a, Rotor& r, const std::vector<int>& list, int secs, bool pointerOver);
void rotorDraw(Ctx& c, Rotor& r, float travel, const std::function<void(Ctx&, int)>& draw);
void rotorDots(Ctx& c, Rotor& r, const std::vector<int>& list, int secs, float x, float cy, int align);
void drawEventsPanel(Ctx& c, float x, float y, float w, float h, int page = 0, int totalPages = 1);
void drawHolidayPanel(Ctx& c, float x, float y, float w, float h, bool head = true, int maxRows = 3);
void drawInfoRow(Ctx& c, float x, float yy, float w, const gfx::Color& col, const std::string& tag, const std::string& note, const std::string& title, const std::string& detail);
void drawWorldClocks(Ctx& c, float x, float y, float w, float h);       // scene_widgets.cpp
void holidaysBeginFrame(App& a);                                        // resolves holiday hover from last frame's targets
void addHolidayHit(App& a, float x, float y, float w, float h, int ymdKey);
gfx::Color holidayColor(const gfx::Palette& P, int group);
void drawHolidayTooltip(Ctx& c);
int ymdKey(int y, int m, int d);

// sky events (scene_events.cpp)
void eventsBeginFrame(App& a);                                          // resolves hover from last frame's targets
void drawEventsBelow(Ctx& c, float cx, float cy, float R, bool labels); // meteors, shadow, links: under the Sun and Moon
void drawEventsAbove(Ctx& c, float cx, float cy, float R, bool labels, float moonSize, float sunX, float sunY, bool sunUp); // rings, labels, insets
void drawEventChips(Ctx& c, float x, float y, float w);                 // one row of small pills
void drawEventTooltip(Ctx& c);                                          // hover card, drawn last
std::string eventText(const App& a, const std::string& tokens);
std::string eventKindLabel(int kind);
gfx::Color eventKindColor(int kind);
std::string eventWhenShort(const App& a, const skyev::Event& e);
void addEventRowHit(App& a, float x, float y, float w, float h, int idx);
bool eventNamesPlanet(const App& a, int planetId);                       // a conjunction label already names this planet         // expands {t:..}, {d:..}, {dt:..}

// Shared 11-country LED landmark showcase & 72x32 mini-map mask (scene_dotmatrix.cpp)
bool worldLandMini72x32(int col72, int row32);
int landmarkCountryCount();
const char* landmarkCountryCode3(int idx);
const char* landmarkCountryIso2(int idx);
const char* landmarkCountryName(int idx);
const char* landmarkCountryChipName(int idx);
const char* landmarkCityName(int idx);
int landmarkCountryLiveTzSec(int idx, double unixSec);
void drawAsciiWorldLandmark(gfx::Gfx& g, float x, float y, float w, float h, int countryIdx, double now, float emb, float op = 1.f);
void asciiWorldLandmarkRelease(gfx::Gfx& g);

// ASCII tab metadata helpers for Settings > ASCII (scene_ascii.cpp)
int asciiWorldCityCount();
const char* asciiWorldCityName(int idx);
int asciiWxPreviewCount();
const char* asciiWxPreviewShortName(int idx);

// Incense Focus tab renderer & interaction helpers (scene_focus_incense.h via scene_faces.cpp)
void renderFocusIncense(App& a, gfx::Gfx& g, int w, int h);
bool incenseParseCustomDuration(const std::wstring& s, int& outSeconds);
bool incenseCommitCustom(App& a);
void incenseLight(App& a);
void incensePushDrag(const App& a, float x0, float y0, float x1, float y1, int w, int h);
bool incenseHasActiveSmoke();
bool incenseNeedsAnim(const App& a);
void incensePlayChime(bool softIgnite);

} // namespace app
