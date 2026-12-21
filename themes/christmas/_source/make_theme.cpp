// Meridian Christmas Theme ("Winter Nocturne") — Theme Manifest & Map-Split Generator
// Reads ../art/world.json (splits USA/Canada East-West along -102 lon for authentic timezone sweep)
// Reads marks.json (animated chalet hearth, lantern, and Grand Christmas Tree fairy lights)
// Writes ../theme.json with full Countdown View, Santa World Tracker Map, and Global Backdrop.
// Build: g++ -std=c++17 -O2 -o make_theme.exe make_theme.cpp
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

// ---------------------------------------------------------------- Minimal JSON reader (just enough for world.json & marks.json)
struct JVal {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    double num = 0; bool b = false; std::string str;
    std::vector<JVal> arr;
    std::vector<std::pair<std::string, JVal>> obj;
    const JVal* get(const std::string& k) const {
        for (auto& kv : obj) if (kv.first == k) return &kv.second;
        return nullptr;
    }
};
struct JParser {
    const std::string& s; size_t i = 0;
    void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i; }
    std::string parseStr() {
        ++i; std::string o;
        while (i < s.size() && s[i] != '"') {
            if (s[i] == '\\' && i + 1 < s.size()) { ++i; char c = s[i]; o += (c == 'n' ? '\n' : c == 't' ? '\t' : c); }
            else o += s[i];
            ++i;
        }
        if (i < s.size()) ++i;
        return o;
    }
    JVal parse() {
        ws();
        JVal v;
        if (i >= s.size()) return v;
        char c = s[i];
        if (c == '"') { v.type = JVal::Str; v.str = parseStr(); return v; }
        if (c == '[') {
            v.type = JVal::Arr; ++i; ws();
            if (i < s.size() && s[i] == ']') { ++i; return v; }
            while (i < s.size()) {
                v.arr.push_back(parse()); ws();
                if (i < s.size() && s[i] == ',') { ++i; continue; }
                if (i < s.size() && s[i] == ']') { ++i; break; }
                break;
            }
            return v;
        }
        if (c == '{') {
            v.type = JVal::Obj; ++i; ws();
            if (i < s.size() && s[i] == '}') { ++i; return v; }
            while (i < s.size()) {
                ws(); std::string k = parseStr(); ws(); if (i < s.size() && s[i] == ':') ++i;
                v.obj.push_back({k, parse()}); ws();
                if (i < s.size() && s[i] == ',') { ++i; continue; }
                if (i < s.size() && s[i] == '}') { ++i; break; }
                break;
            }
            return v;
        }
        if (s.compare(i, 4, "true") == 0) { v.type = JVal::Bool; v.b = true; i += 4; return v; }
        if (s.compare(i, 5, "false") == 0) { v.type = JVal::Bool; v.b = false; i += 5; return v; }
        if (s.compare(i, 4, "null") == 0) { v.type = JVal::Null; i += 4; return v; }
        v.type = JVal::Num;
        char* end = nullptr;
        v.num = std::strtod(s.c_str() + i, &end);
        i = (size_t)(end - s.c_str());
        return v;
    }
};

static std::string readAll(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream ss; ss << f.rdbuf();
    return ss.str();
}

// ---------------------------------------------------------------- Geometry helpers for map analysis & US/CA split
struct Pt { double x, y; };
static double ringArea(const std::vector<Pt>& r) {
    double s = 0; size_t n = r.size();
    for (size_t i = 0; i < n; ++i) {
        size_t j = (i + 1) % n;
        s += r[i].x * r[j].y - r[j].x * r[i].y;
    }
    return std::fabs(s) * 0.5;
}
static std::vector<Pt> clipX(const std::vector<Pt>& r, double x0, bool keepBelow) {
    std::vector<Pt> out; size_t n = r.size();
    for (size_t i = 0; i < n; ++i) {
        Pt a = r[i], b = r[(i + 1) % n];
        bool ina = keepBelow ? (a.x <= x0) : (a.x >= x0);
        bool inb = keepBelow ? (b.x <= x0) : (b.x >= x0);
        if (ina) out.push_back(a);
        if (ina != inb) {
            double t = (x0 - a.x) / (b.x - a.x);
            out.push_back({x0, a.y + (b.y - a.y) * t});
        }
    }
    return out;
}

struct MapGroup { std::string id, name; bool open = false; std::vector<std::vector<Pt>> rings; };

static std::string jEsc(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '\\') o += "\\\\";
        else if (c == '"') o += "\\\"";
        else if (c == '\n') o += "\\n";
        else o += c;
    }
    return o + "\"";
}
static std::string f4(double v) {
    char buf[64]; std::snprintf(buf, sizeof buf, "%.4f", v);
    std::string s = buf;
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    if (s == "-0") s = "0";
    return s;
}
static std::string utcText(double h) {
    if (h == 0.0) return "UTC+0";
    char buf[32];
    double a = std::fabs(h);
    if (std::fabs(a - std::floor(a)) > 0.01) std::snprintf(buf, sizeof buf, "UTC%s%d:30", h >= 0 ? "+" : "-", (int)a);
    else std::snprintf(buf, sizeof buf, "UTC%s%d", h >= 0 ? "+" : "-", (int)a);
    return buf;
}

static constexpr double LAT_TOP = 83.6, LAT_BOT = -56.0;
static Pt unitProj(double lon, double lat) {
    return {(lon + 180.0) / 360.0, (LAT_TOP - lat) / (LAT_TOP - LAT_BOT)};
}

// ---------------------------------------------------------------- The 14 Global Christmas Arrival Waves (East -> West)
struct Wave {
    std::string code, shortName, fullName;
    std::vector<std::string> ids;
    std::string cities, tzName;
    double utc;
    double pinLon, pinLat;
    double chipX, chipY;
    char chipSide; // 't' or 'b'
    std::string santaCity;
};

static const std::vector<Wave> WAVES = {
    {"NZ/FJ",  "NEW ZEALAND",     "NEW ZEALAND  ·  FIJI  ·  SAMOA",         {"554", "242"},
     "Auckland, Wellington, Suva, Apia",                 "NZDT",       13.0,  174.8, -36.8,  0.955,  1.055, 't', "AUCKLAND · NEW ZEALAND"},
    {"AUS",    "AUSTRALIA",       "AUSTRALIA",                               {"036"},
     "Sydney, Melbourne, Brisbane, Hobart",              "AEDT",       11.0,  151.2, -33.9,  0.825,  1.055, 't', "SYDNEY · AUSTRALIA"},
    {"JPN/KR", "JAPAN & KOREA",   "JAPAN  ·  SOUTH KOREA",                  {"392", "410"},
     "Tokyo, Osaka, Sapporo, Seoul",                     "JST / KST",   9.0,  139.7,  35.7,  0.935,  0.460, 't', "TOKYO · JAPAN"},
    {"CN/SG",  "EAST ASIA",       "CHINA  ·  SINGAPORE  ·  PHILIPPINES",    {"156", "702", "608", "458", "158"},
     "Beijing, Shanghai, Singapore, Manila, Taipei",     "CST / SGT",   8.0,  114.2,  22.3,  0.875, -0.055, 'b', "SINGAPORE & BEIJING"},
    {"TH/ID",  "SE ASIA",         "THAILAND  ·  VIETNAM  ·  INDONESIA",     {"764", "704", "360"},
     "Bangkok, Hanoi, Jakarta, Bali",                    "ICT / WIB",   7.0,  100.5,  13.75, 0.695,  1.055, 't', "BANGKOK · THAILAND"},
    {"IN/LK",  "INDIA & LANKA",   "INDIA  ·  SRI LANKA  ·  NEPAL",          {"356", "144", "524"},
     "New Delhi, Mumbai, Colombo, Kathmandu",            "IST",         5.5,   78.9,  21.0,  0.565,  1.055, 't', "NEW DELHI & COLOMBO"},
    {"UAE",    "GULF & OMAN",     "UAE  ·  OMAN  ·  CAUCASUS",              {"784", "512", "031"},
     "Dubai, Abu Dhabi, Muscat, Baku",                   "GST",         4.0,   55.3,  25.2,  0.435,  1.055, 't', "DUBAI · UAE"},
    {"TR/RU",  "MOSCOW & GULF",   "TURKEY  ·  SAUDI  ·  MOSCOW  ·  KENYA",  {"792", "682", "643", "404"},
     "Istanbul, Riyadh, Moscow, Nairobi",                "TRT / MSK",   3.0,   37.6,  55.7,  0.745, -0.055, 'b', "MOSCOW & ISTANBUL"},
    {"E.EU",   "EASTERN EUROPE",  "LAPLAND  ·  E. EUROPE  ·  EGYPT  ·  SA", {"246", "300", "642", "804", "818", "710", "100", "233", "428", "440", "196"},
     "Rovaniemi, Helsinki, Athens, Cairo, Cape Town",    "EET",         2.0,   25.7,  66.5,  0.615, -0.055, 'b', "ROVANIEMI · LAPLAND"},
    {"C.EU",   "CENTRAL EUROPE",  "CENTRAL  &  WESTERN EUROPE",             {"276", "250", "380", "724", "756", "040", "528", "056", "616", "203", "752", "578", "208", "348", "191", "703", "705", "442"},
     "Zurich, Paris, Berlin, Rome, Madrid, Stockholm",   "CET",         1.0,    8.5,  47.4,  0.485, -0.055, 'b', "ZURICH & PARIS"},
    {"UK/PT",  "UK & ATLANTIC",   "UK  ·  IRELAND  ·  PORTUGAL  ·  ICELAND",{"826", "372", "620", "352"},
     "London, Edinburgh, Dublin, Lisbon, Reykjavik",     "GMT",         0.0,   -0.13, 51.5,  0.355, -0.055, 'b', "LONDON · UNITED KINGDOM"},
    {"S.AM",   "SOUTH AMERICA",   "BRAZIL  ·  ARGENTINA  ·  CHILE",         {"076", "032", "152", "858", "600"},
     "Rio de Janeiro, Sao Paulo, Buenos Aires, Santiago","BRT / ART",  -3.0,  -43.2, -22.9,  0.305,  1.055, 't', "RIO DE JANEIRO · BRAZIL"},
    {"US.E",   "EAST AMERICAS",   "EASTERN US  ·  CANADA  ·  ANDES",        {"840", "124", "170", "604", "218", "192"},
     "New York, Toronto, Montreal, Bogota, Lima",        "EST",        -5.0,  -74.0,  40.7,  0.220, -0.055, 'b', "NEW YORK · USA"},
    {"US.W",   "WEST AMERICAS",   "WEST COAST  ·  MEXICO  ·  PACIFIC",      {"840w", "124w", "484", "188", "320", "558", "222", "340"},
     "Los Angeles, Vancouver, Mexico City, Honolulu",    "PST / CST",  -8.0, -118.2,  34.0,  0.175,  1.055, 't', "LOS ANGELES & MEXICO"},
};

// Custom timezone overrides for countries whose political timezone differs from geographic center
static const std::map<std::string, double> TZ_OF = {
    {"643", 3}, {"643b", 4}, {"643c", 5.5}, {"643d", 7}, {"643e", 8}, {"643f", 9}, {"643g", 11}, {"643h", 13},
    {"840", -5}, {"124", -5}, {"840w", -8}, {"124w", -8},
    {"156", 8}, {"496", 8}, {"608", 8}, {"096", 8}, {"398", 5.5}, {"860", 5}, {"795", 5}, {"762", 5},
    {"417", 6}, {"004", 4.5}, {"364", 3.5}, {"524", 5.5}, {"064", 6}, {"050", 6}, {"104", 6.5},
    {"598", 10}, {"242", 13}, {"090", 11}, {"548", 11}, {"540", 11},
    {"068", -4}, {"862", -4}, {"328", -4}, {"214", -4}, {"192", -5}, {"388", -5}, {"332", -5}, {"044", -5}, {"304", -3},
    {"012", 1}, {"504", 1}, {"788", 1}, {"434", 2}, {"818", 2}, {"710", 2}
};

// Palette tokens (Winter Nocturne)
static const std::string GOLD    = "#F6D78E";
static const std::string GOLD2   = "#D49B3E";
static const std::string CRIMSON = "#E03143";
static const std::string CRIM2   = "#9E192A";
static const std::string AURORA  = "#6CE8D5";
static const std::string ICE     = "#A8D8F8";
static const std::string IVORY   = "#FAF4E8";
static const std::string CHAMP   = "#DFCFAE";
static const std::string MIST    = "#93B0CA";
static const std::string PLATE   = "#091426";
static const std::string SLATE   = "#4B7096";

// Helper to build a clean sum-of-indicators selector (nesting depth 2 — never hits MAX_NEST!)
static std::string selSum(const std::string& key, const std::vector<std::string>& vals, int startIdx = 0) {
    std::string o;
    for (size_t i = 0; i < vals.size(); ++i) {
        if (i > 0) o += " + ";
        o += "(" + key + " == " + std::to_string((int)i + startIdx) + ")*" + vals[i];
    }
    return o;
}

static std::string arrStr(const std::vector<std::string>& vs) {
    std::string o = "[";
    for (size_t i = 0; i < vs.size(); ++i) { if (i) o += ", "; o += jEsc(vs[i]); }
    return o + "]";
}

struct MarkItem { std::string kind; double x, y; std::string color; double rate; };

int main(int argc, char** argv) {
    std::string worldPath = "..\\art\\world.json";
    std::string marksPath = "marks.json";
    std::string outPath   = "..\\theme.json";
    if (argc >= 2) worldPath = argv[1];
    if (argc >= 3) marksPath = argv[2];
    if (argc >= 4) outPath   = argv[3];

    // ---- 1. Load world.json & split USA (840) + Canada (124) along lon = -102 (x = 0.2167) if not already split
    std::string wRaw = readAll(worldPath);
    if (wRaw.empty()) { std::fprintf(stderr, "Cannot read %s\n", worldPath.c_str()); return 1; }
    JParser jp{wRaw};
    JVal wRoot = jp.parse();
    double aspect = wRoot.get("aspect") ? wRoot.get("aspect")->num : 2.9;
    std::vector<MapGroup> groups;
    bool alreadySplit = false;
    bool hasRoute = false;
    if (const JVal* gs = wRoot.get("groups")) {
        for (const auto& g : gs->arr) {
            MapGroup mg;
            if (auto* v = g.get("id")) mg.id = v->str;
            if (auto* v = g.get("name")) mg.name = v->str;
            if (auto* v = g.get("open")) mg.open = v->b;
            if (mg.id == "840w") alreadySplit = true;
            if (mg.id == "_route") hasRoute = true;
            if (auto* rs = g.get("rings")) {
                for (const auto& r : rs->arr) {
                    std::vector<Pt> pts;
                    for (size_t k = 0; k + 1 < r.arr.size(); k += 2) pts.push_back({r.arr[k].num, r.arr[k + 1].num});
                    if (!pts.empty()) mg.rings.push_back(std::move(pts));
                }
            }
            groups.push_back(std::move(mg));
        }
    }
    // Build curved great-circle flight route arcs once
    std::vector<Pt> route;
    route.push_back(unitProj(176.0, 79.0)); // 0: North Pole Launch (East)
    for (int i = 0; i < (int)WAVES.size(); ++i) route.push_back(unitProj(WAVES[i].pinLon, WAVES[i].pinLat)); // 1..14
    route.push_back(unitProj(-162.0, 79.0)); // 15: North Pole Return (West)

    if (!alreadySplit || !hasRoute) {
        if (!alreadySplit) {
            const double xCut = (-102.0 + 180.0) / 360.0; // 0.216667
            std::vector<MapGroup> next;
            for (const auto& g : groups) {
                if (g.id == "840" || g.id == "124") {
                    MapGroup east{g.id, g.name, false, {}}, west{g.id + "w", g.name, false, {}};
                    for (const auto& r : g.rings) {
                        auto re = clipX(r, xCut, false);
                        auto rw = clipX(r, xCut, true);
                        if (re.size() >= 3 && ringArea(re) > 1e-7) east.rings.push_back(std::move(re));
                        if (rw.size() >= 3 && ringArea(rw) > 1e-7) west.rings.push_back(std::move(rw));
                    }
                    if (!east.rings.empty()) next.push_back(std::move(east));
                    if (!west.rings.empty()) next.push_back(std::move(west));
                } else next.push_back(g);
            }
            groups = std::move(next);
        }
        if (!hasRoute) {
            // Embed smooth curved flight-arc segments as an open "_route" group (1 cached sprite layer instead of 15 lines!)
            MapGroup rg{"_route", "Santa Flight Route", true, {}};
            for (size_t k = 0; k + 1 < route.size(); ++k) {
                Pt a = route[k], b = route[k + 1];
                std::vector<Pt> arc;
                for (int s = 0; s <= 18; ++s) {
                    double u = (double)s / 18.0;
                    double x = a.x + (b.x - a.x) * u;
                    double y = a.y + (b.y - a.y) * u - 0.068 * std::sin(u * 3.14159265358979323846);
                    arc.push_back({x, std::max(0.005, std::min(0.995, y))});
                }
                rg.rings.push_back(std::move(arc));
            }
            groups.push_back(std::move(rg));
        }
        // Write enhanced world.json back into our new theme folder (never touches original Meridian-Sonnet-3.0.0!)
        std::ofstream wf(worldPath, std::ios::binary);
        wf << "{\"aspect\":" << f4(aspect) << ",\"note\":\"Natural Earth country shapes (public domain) with East/West North America, Russia timezone strips, and Santa curved flight route\",\"groups\":[";
        for (size_t gi = 0; gi < groups.size(); ++gi) {
            const auto& g = groups[gi];
            if (gi) wf << ",";
            wf << "{\"id\":" << jEsc(g.id);
            if (!g.name.empty()) wf << ",\"name\":" << jEsc(g.name);
            if (g.open) wf << ",\"open\":true";
            wf << ",\"rings\":[";
            for (size_t ri = 0; ri < g.rings.size(); ++ri) {
                if (ri) wf << ",";
                wf << "[";
                for (size_t pi = 0; pi < g.rings[ri].size(); ++pi) {
                    if (pi) wf << ",";
                    wf << f4(g.rings[ri][pi].x) << "," << f4(g.rings[ri][pi].y);
                }
                wf << "]";
            }
            wf << "]}";
        }
        wf << "]}";
        std::printf("Updated %s with timezone strips & curved Santa flight route (%zu groups)\n", worldPath.c_str(), groups.size());
    }

    // ---- 2. Assign EVERY country on Earth to one of the 14 Christmas Arrival Waves
    std::map<std::string, std::vector<const MapGroup*>> byId;
    for (const auto& g : groups) byId[g.id].push_back(&g);

    const int N = (int)WAVES.size();
    std::vector<std::vector<std::string>> FULL(N);
    std::set<std::string> named;
    for (int i = 0; i < N; ++i) {
        FULL[i] = WAVES[i].ids;
        for (const auto& id : WAVES[i].ids) named.insert(id);
    }
    for (const auto& kv : byId) {
        const std::string& gid = kv.first;
        if (gid.empty() || gid[0] == '_' || named.count(gid)) continue;
        double off = 0.0;
        auto it = TZ_OF.find(gid);
        if (it != TZ_OF.end()) off = it->second;
        else {
            double bestA = -1.0, bx = 0.5;
            for (const auto* g : kv.second) for (const auto& r : g->rings) {
                double a = ringArea(r);
                if (a > bestA) {
                    bestA = a; double sx = 0; for (auto& p : r) sx += p.x;
                    bx = sx / r.size();
                }
            }
            off = std::round((bx * 360.0 - 180.0) / 7.5) / 2.0;
        }
        int bestK = 0; double bestD = 1e9;
        for (int i = 0; i < N; ++i) {
            double d = std::fabs(WAVES[i].utc - off);
            if (d < bestD - 1e-6) { bestD = d; bestK = i; }
        }
        FULL[bestK].push_back(gid);
    }

    // Compute east-to-west lit arrival front FR[0..14]
    std::vector<double> FR = {1.0};
    for (int i = 0; i < N; ++i) {
        double lo = 1.0;
        for (const auto& gid : FULL[i]) {
            double bestA = -1.0; const std::vector<Pt>* br = nullptr;
            for (const auto* g : byId[gid]) for (const auto& r : g->rings) {
                double a = ringArea(r);
                if (a > bestA) { bestA = a; br = &r; }
            }
            if (br && !br->empty()) {
                double sx = 0, minx = 1.0;
                for (auto& p : *br) { sx += p.x; minx = std::min(minx, p.x); }
                if (sx / br->size() > 0.04) lo = std::min(lo, minx);
            }
        }
        FR.push_back(std::min(FR.back(), lo));
    }
    FR.back() = 0.0;

    // ---- 3. Load village marks.json
    std::vector<MarkItem> marks;
    std::string mRaw = readAll(marksPath);
    if (!mRaw.empty()) {
        JParser mp{mRaw};
        JVal mv = mp.parse();
        for (const auto& m : mv.arr) {
            MarkItem it;
            if (auto* v = m.get("kind")) it.kind = v->str;
            if (auto* v = m.get("x")) it.x = v->num;
            if (auto* v = m.get("y")) it.y = v->num;
            if (auto* v = m.get("color")) it.color = v->str;
            if (auto* v = m.get("rate")) it.rate = v->num;
            marks.push_back(it);
        }
    }

    // (route already built above for _route map curves!)

    // ---- 5. Emit theme.json
    std::vector<std::string> layers;
    int maxExprLen = 0;
    auto checkExpr = [&](const std::string& e) { if ((int)e.size() > maxExprLen) maxExprLen = (int)e.size(); };
    auto addL = [&](const std::string& jsonObj) { layers.push_back("        " + jsonObj); };

    // Helper for per-wave text choices
    auto perWaveText = [&](auto fn, const std::string& key = "focusW") -> std::string {
        std::string o = "[";
        for (int i = 1; i <= N; ++i) {
            if (i > 1) o += ", ";
            o += fn(i, WAVES[i - 1], key);
        }
        return o + "]";
    };

    // ============================================================================================================
    //  BUILD MAIN FACE LAYERS
    // ============================================================================================================
    // ---- SKY, DEEP VELVET NIGHT BLACK + LOW VILLAGE LAND GLOW, STARS, AURORA, MOON, BLAZING NORTH STAR
    // Normal crisp starry midnight-black sky so the Star of Bethlehem, stars & keepsakes shine with dramatic contrast!
    addL("{\"type\":\"gradient\",\"y0\":0,\"y1\":\"horizon\",\"colors\":[\"#02040A\",\"#040814\",\"#071020\",\"#0C182C\",\"#15253A\"],\"at\":[0,0.34,0.68,0.90,1]}");
    // Low-hugging warm festive light spilling ONLY upward from the brightly illuminated village land (upper sky stays pure night black!)
    addL("{\"type\":\"gradient\",\"when\":\"warmProg > 0.01\",\"y0\":\"horizon - 0.16\",\"y1\":\"horizon\",\"colors\":[\"#00000000\",\"#42282036\",\"#D69A5878\"],\"at\":[0,0.52,1],\"opacity\":\"warmProg*light\"}");
    addL("{\"type\":\"stars\",\"count\":115,\"seed\":12,\"y0\":0,\"y1\":\"horizon*0.76\",\"size\":0.0008,\"size2\":0.0022,\"colors\":[\"#FAF4E8\",\"#F6D78E\",\"#A8E6FF\"],\"opacity\":\"light*0.95\"}");
    // Flowing Northern Lights curtains (crisp emerald-cyan ribbons dancing over deep black night sky!)
    addL("{\"type\":\"image\",\"src\":\"art/aurora_a.png\",\"x\":\"0.5 + 0.035*sin(t*0.09)\",\"y\":\"0.23 + 0.015*sin(t*0.13)\",\"w\":1.12,\"h\":\"portrait ? 0.36 : 0.44\",\"opacity\":\"light*(0.46 + 0.14*warmProg + 0.14*sin(t*0.21))\"}");
    addL("{\"type\":\"image\",\"src\":\"art/aurora_b.png\",\"x\":\"0.5 - 0.04*sin(t*0.07 + 1.4)\",\"y\":\"0.20 + 0.014*cos(t*0.11)\",\"w\":1.14,\"h\":\"portrait ? 0.34 : 0.42\",\"opacity\":\"light*(0.34 + 0.10*warmProg + 0.12*sin(t*0.17 + 2.1))\"}");
    // Low land-hugging warm village glow (brightens the Alps base, village snow & town square without brightening the night sky!)
    addL("{\"type\":\"glow\",\"x\":0.5,\"y\":\"horizon\",\"rx\":0.72,\"ry\":0.14,\"color\":\"#2B7A88\",\"opacity\":\"0.20*light\"}");
    addL("{\"type\":\"glow\",\"x\":0.5,\"y\":\"horizon + 0.015\",\"rx\":\"0.48 + 0.54*warmProg\",\"ry\":\"0.10 + 0.08*warmProg\",\"color\":\"#FFE092\",\"opacity\":\"(0.24 + 0.48*warmProg)*light\"}");
    // Winter Solstice Full Moon nestled gracefully in upper-right sky (balanced cleanly away from text!)
    addL("{\"type\":\"glow\",\"x\":\"moonX\",\"y\":\"moonY\",\"rx\":\"2.4*moonR*H/W\",\"ry\":\"2.4*moonR\",\"color\":\"#A8D8F8\",\"opacity\":\"0.26*light\"}");
    addL("{\"type\":\"glow\",\"x\":\"moonX\",\"y\":\"moonY\",\"rx\":\"1.45*moonR*H/W\",\"ry\":\"1.45*moonR\",\"color\":\"#FFF3D8\",\"opacity\":\"0.34*light\"}");
    addL("{\"type\":\"image\",\"src\":\"art/moon.png\",\"x\":\"moonX\",\"y\":\"moonY\",\"h\":\"2*moonR\",\"opacity\":\"0.94*light\"}");
    // Radiant North Star / Star of Bethlehem — grows progressively larger, brighter & more celestial every day until blazing glory on Christmas Day!
    addL("{\"type\":\"glow\",\"x\":\"starX\",\"y\":\"starY\",\"rx\":\"(0.025 + 0.105*starProg + 0.025*isXmasDay)*H/W\",\"ry\":\"0.025 + 0.105*starProg + 0.025*isXmasDay\",\"color\":\"#F6D38B\",\"opacity\":\"light*(0.06 + 0.44*starProg + 0.14*isXmasDay)*(0.90 + 0.10*sin(t*1.4))\"}");
    addL("{\"type\":\"glow\",\"x\":\"starX\",\"y\":\"starY\",\"rx\":\"(0.010 + 0.042*starProg*starProg + 0.015*isXmasDay)*H/W\",\"ry\":\"0.010 + 0.042*starProg*starProg + 0.015*isXmasDay\",\"color\":\"#FFF8DF\",\"opacity\":\"light*(0.10 + 0.64*starProg*starProg + 0.18*isXmasDay)*(0.88 + 0.12*sin(t*2.1))\"}");
    addL("{\"type\":\"image\",\"src\":\"art/north_star.png\",\"x\":\"starX\",\"y\":\"starY\",\"h\":\"starH*(0.94 + 0.06*sin(t*1.6))\",\"opacity\":\"light*(0.52 + 0.48*starProg)*(0.88 + 0.12*sin(t*1.9))\"}");
    addL("{\"type\":\"image\",\"src\":\"art/north_star.png\",\"when\":\"starProg > 0.18\",\"x\":\"starX\",\"y\":\"starY\",\"h\":\"starH*0.72\",\"rotate\":\"45 + 6*sin(t*0.55)\",\"pivot\":\"center\",\"opacity\":\"light*smoothstep(0.18, 1, starProg)*(0.48 + 0.24*isXmasDay)*(0.84 + 0.16*cos(t*2.2))\"}");

    // ---- FAR SNOW-CAPPED SWISS ALPS
    addL("{\"type\":\"image\",\"src\":\"art/alps_far.png\",\"x\":0.5,\"y\":\"horizon + 0.006\",\"anchor\":\"bottom-center\",\"w\":\"aw\",\"opacity\":\"0.95*light\"}");

    // ---- FROZEN MOONLIT ALPINE FJORD -> GRADUALLY FREEZING INTO A CRYSTALLINE ICE SKATING POND WITH LIVE SKATING KIDS!
    addL("{\"type\":\"gradient\",\"y0\":\"horizon\",\"y1\":1,\"colors\":[\"#16324A\",\"#0C1C30\",\"#050C18\"],\"at\":[0,0.45,1]}");
    addL("{\"type\":\"image\",\"src\":\"art/village_mid.png\",\"x\":0.5,\"y\":\"vilB\",\"anchor\":\"bottom-center\",\"w\":\"vw\",\"rotate\":180,\"flip\":true,\"opacity\":\"0.20*light\"}");
    addL("{\"type\":\"image\",\"src\":\"art/deco_stage1.png\",\"when\":\"deco1 > 0.01\",\"x\":0.5,\"y\":\"vilB\",\"anchor\":\"bottom-center\",\"w\":\"vw\",\"rotate\":180,\"flip\":true,\"opacity\":\"0.22*deco1*light\"}");
    addL("{\"type\":\"image\",\"src\":\"art/deco_stage4_xmas.png\",\"when\":\"deco4 > 0.01\",\"x\":0.5,\"y\":\"vilB\",\"anchor\":\"bottom-center\",\"w\":\"vw\",\"rotate\":180,\"flip\":true,\"opacity\":\"0.38*deco4*light\"}");
    addL("{\"type\":\"streaks\",\"x\":0.5,\"y0\":\"horizon + 0.008\",\"y1\":\"horizon + 0.72*(1 - horizon)\",\"count\":18,\"w\":0.11,\"w2\":0.045,\"color\":\"#F6D78E\",\"color2\":\"#6CE8D5\",\"speed\":0.65,\"sway\":0.008,\"opacity\":\"0.62*light\"}");
    addL("{\"type\":\"streaks\",\"x\":\"0.5 + 0.267*vw\",\"y0\":\"horizon + 0.012\",\"y1\":\"horizon + 0.65*(1 - horizon)\",\"count\":10,\"w\":0.032,\"w2\":0.016,\"color\":\"#FFE094\",\"color2\":\"#E03143\",\"speed\":0.8,\"sway\":0.005,\"opacity\":\"(0.28 + 0.45*deco2)*light\"}");
    addL("{\"type\":\"streaks\",\"when\":\"deco3 > 0.01\",\"x\":0.5,\"y0\":\"horizon + 0.010\",\"y1\":\"horizon + 0.74*(1 - horizon)\",\"count\":16,\"w\":0.38,\"w2\":0.18,\"color\":\"#FF425C\",\"color2\":\"#34EB92\",\"speed\":0.74,\"sway\":0.010,\"opacity\":\"0.36*deco3*light\"}");
    // Gradually freezing crystal alpine ice rink sheet (crystalline cracks, carved skate swirls, frost sheen!)
    addL("{\"type\":\"image\",\"src\":\"art/lake_ice.png\",\"when\":\"iceProg > 0.01\",\"x\":0.5,\"y\":\"vilB - 0.004\",\"anchor\":\"top-center\",\"w\":\"vw\",\"h\":\"1 - vilB + 0.004\",\"opacity\":\"iceProg*light*0.92\"}");
    // Live animated kids gliding & twirling across the frozen lake (gradually more kids join as ice thickens!)
    addL("{\"type\":\"image\",\"src\":\"art/skater_01.png\",\"when\":\"iceProg > 0.28 && cdOn\",\"x\":\"0.43 + 0.13*sin(t*0.24)\",\"y\":\"horizon + 0.088 + 0.014*sin(t*0.48)\",\"anchor\":\"bottom-center\",\"h\":\"portrait ? 0.050 : 0.068\",\"rotate\":\"6.5*cos(t*0.24)\",\"opacity\":\"smoothstep(0.28, 0.55, iceProg)*light*cdA\"}");
    addL("{\"type\":\"image\",\"src\":\"art/skater_02.png\",\"when\":\"iceProg > 0.45 && cdOn\",\"x\":\"0.59 + 0.12*cos(t*0.28 + 1.1)\",\"y\":\"horizon + 0.106 + 0.013*sin(t*0.56)\",\"anchor\":\"bottom-center\",\"h\":\"portrait ? 0.052 : 0.072\",\"rotate\":\"8.5*sin(t*0.95)\",\"opacity\":\"smoothstep(0.45, 0.72, iceProg)*light*cdA\"}");
    addL("{\"type\":\"image\",\"src\":\"art/skater_03.png\",\"when\":\"iceProg > 0.62 && cdOn\",\"x\":\"0.50 + 0.15*sin(t*0.19 + 2.5)\",\"y\":\"horizon + 0.076 + 0.011*cos(t*0.38)\",\"anchor\":\"bottom-center\",\"h\":\"portrait ? 0.050 : 0.066\",\"rotate\":\"4.5*cos(t*0.19 + 2.5)\",\"opacity\":\"smoothstep(0.62, 0.88, iceProg)*light*cdA\"}");
    addL("{\"type\":\"image\",\"src\":\"art/skater_04.png\",\"when\":\"iceProg > 0.76 && cdOn\",\"x\":\"0.48 + 0.17*sin(t*0.16 + 4.3)\",\"y\":\"horizon + 0.126 + 0.009*sin(t*0.32)\",\"anchor\":\"bottom-center\",\"h\":\"portrait ? 0.056 : 0.076\",\"rotate\":\"3.5*cos(t*0.16 + 4.3)\",\"opacity\":\"smoothstep(0.76, 1.0, iceProg)*light*cdA\"}");

    // Progressive festive land glows illuminating the village snow, chalets & frozen lake (strictly hugging the land!)
    addL("{\"type\":\"glow\",\"when\":\"deco4 > 0.01\",\"x\":0.22,\"y\":\"horizon + 0.01\",\"rx\":0.32,\"ry\":0.09,\"color\":\"#FF5268\",\"opacity\":\"0.26*deco4*light\"}");
    addL("{\"type\":\"glow\",\"when\":\"deco4 > 0.01\",\"x\":0.78,\"y\":\"horizon + 0.01\",\"rx\":0.32,\"ry\":0.09,\"color\":\"#3CE896\",\"opacity\":\"0.24*deco4*light\"}");

    // ---- MIDGROUND STORYBOOK ALPINE VILLAGE + 4 PROGRESSIVE DECORATION STAGES + 3 PROGRESSIVE HAPPY VILLAGER CROWDS + HERO LIGHTS!
    addL("{\"type\":\"image\",\"src\":\"art/village_mid.png\",\"x\":0.5,\"y\":\"vilB\",\"anchor\":\"bottom-center\",\"w\":\"vw\"}");
    addL("{\"type\":\"image\",\"src\":\"art/deco_stage1.png\",\"when\":\"deco1 > 0.01\",\"x\":0.5,\"y\":\"vilB\",\"anchor\":\"bottom-center\",\"w\":\"vw\",\"opacity\":\"deco1*light\"}");
    addL("{\"type\":\"image\",\"src\":\"art/deco_stage2.png\",\"when\":\"deco2 > 0.01\",\"x\":0.5,\"y\":\"vilB\",\"anchor\":\"bottom-center\",\"w\":\"vw\",\"opacity\":\"deco2*light\"}");
    addL("{\"type\":\"image\",\"src\":\"art/deco_stage3.png\",\"when\":\"deco3 > 0.01\",\"x\":0.5,\"y\":\"vilB\",\"anchor\":\"bottom-center\",\"w\":\"vw\",\"opacity\":\"deco3*light\"}");
    addL("{\"type\":\"image\",\"src\":\"art/deco_stage4_xmas.png\",\"when\":\"deco4 > 0.01\",\"x\":0.5,\"y\":\"vilB\",\"anchor\":\"bottom-center\",\"w\":\"vw\",\"opacity\":\"deco4*light\"}");
    addL("{\"type\":\"image\",\"src\":\"art/people_stage1.png\",\"when\":\"ppl1 > 0.01\",\"x\":0.5,\"y\":\"vilB\",\"anchor\":\"bottom-center\",\"w\":\"vw\",\"opacity\":\"ppl1*light\"}");
    addL("{\"type\":\"image\",\"src\":\"art/people_stage2.png\",\"when\":\"ppl2 > 0.01\",\"x\":0.5,\"y\":\"vilB\",\"anchor\":\"bottom-center\",\"w\":\"vw\",\"opacity\":\"ppl2*light\"}");
    addL("{\"type\":\"image\",\"src\":\"art/people_stage3_xmas.png\",\"when\":\"ppl3 > 0.01\",\"x\":0.5,\"y\":\"vilB\",\"anchor\":\"bottom-center\",\"w\":\"vw\",\"opacity\":\"ppl3*light\"}");
    for (size_t i = 0; i < marks.size(); ++i) {
        const auto& m = marks[i];
        std::string mx = "0.5 + " + f4(m.x - 0.5) + "*vw";
        std::string my = "vilB - " + f4(1.0 - m.y) + "*vh";
        std::string ph = f4(1.27 * (double)i);
        if (m.kind == "hearth") {
            addL("{\"type\":\"glow\",\"x\":" + jEsc(mx) + ",\"y\":" + jEsc(my) + ",\"r\":0.012,\"color\":" + jEsc(m.color) +
                 ",\"opacity\":\"light*(0.24 + 0.14*sin(t*" + f4(2.1 * m.rate) + " + " + ph + ") + 0.06*sin(t*7.3 + " + ph + "))\"}");
        } else if (m.kind == "lamp") {
            addL("{\"type\":\"glow\",\"x\":" + jEsc(mx) + ",\"y\":" + jEsc(my) + ",\"r\":0.013,\"color\":" + jEsc(m.color) +
                 ",\"opacity\":\"light*(0.34 + 0.12*sin(t*" + f4(1.6 * m.rate) + " + " + ph + "))\"}");
        } else if (m.kind == "tree") {
            addL("{\"type\":\"glow\",\"when\":\"deco2 > 0.02\",\"x\":" + jEsc(mx) + ",\"y\":" + jEsc(my) + ",\"r\":0.009,\"color\":" + jEsc(m.color) +
                 ",\"opacity\":\"deco2*light*(0.24 + 0.56*pow(max(0, sin(t*" + f4(1.9 * m.rate) + " + " + ph + ")), 3))\"}");
        } else if (m.kind == "treestar") {
            addL("{\"type\":\"glow\",\"when\":\"deco1 > 0.02\",\"x\":" + jEsc(mx) + ",\"y\":" + jEsc(my) + ",\"r\":\"0.024 + 0.014*deco4\",\"color\":" + jEsc(m.color) +
                 ",\"opacity\":\"deco1*light*(0.54 + 0.34*sin(t*2.4 + " + ph + "))\"}");
        } else if (m.kind == "star") {
            addL("{\"type\":\"glow\",\"x\":" + jEsc(mx) + ",\"y\":" + jEsc(my) + ",\"r\":\"0.022 + 0.012*deco4\",\"color\":" + jEsc(m.color) +
                 ",\"opacity\":\"light*(0.52 + 0.34*sin(t*2.4 + " + ph + "))\"}");
        }
    }

    // ---- FAR SNOWFALL (behind sleigh banner & text) — seamless vertically-tiling 2-copy loop!
    addL("{\"type\":\"image\",\"src\":\"art/snow_far.png\",\"x\":\"0.5 + 0.025*sin(t*0.22)\",\"y\":\"mod(t*0.024, 1)\",\"anchor\":\"top-center\",\"w\":1.12,\"h\":1.0,\"opacity\":\"0.78*light*cdA\"}");
    addL("{\"type\":\"image\",\"src\":\"art/snow_far.png\",\"x\":\"0.5 + 0.025*sin(t*0.22)\",\"y\":\"mod(t*0.024, 1) - 1\",\"anchor\":\"top-center\",\"w\":1.12,\"h\":1.0,\"opacity\":\"0.78*light*cdA\"}");

    // ---- SANTA'S SLEIGH & REINDEER BANNER gliding smoothly in a dedicated clear sky corridor right above the Alpine village!
    addL("{\"type\":\"banner\",\"y\":\"portrait ? 0.728 : 0.724\","
         "\"h\":\"portrait ? 0.032 : 0.038\",\"size\":\"portrait ? 0.0165 : 0.020\",\"font\":\"monoMedium\","
         "\"plane\":\"art/sleigh_banner.png\",\"planeH\":\"portrait ? 0.064 : 0.084\","
         "\"period\":38,\"fly\":23,\"fill\":\"#0B182CEB\",\"edge\":\"#F6D78E\",\"ink\":\"#FAF4E8\",\"opacity\":\"cdA\","
         "\"text\":["
         "{\"when\":\"doneN > 0 && xmas_done == 0\",\"text\":[\"{doneN} OF 14 TIME ZONES ARE ALREADY IN CHRISTMAS\",\"SANTA IS AIRBORNE · CHECK THE SANTA MAP\",\"CHRISTMAS IS SWEEPING WESTWARD\",\"LISTEN FOR SLEIGH BELLS ON THE ROOF\"]},"
         "{\"when\":\"isXmasDay\",\"text\":[\"MERRY CHRISTMAS TO ALL, AND TO ALL A GOOD NIGHT\",\"PEACE ON EARTH · JOY TO THE WORLD\",\"ALL PRESENTS DELIVERED ACROSS 14 ZONES\",\"WARM FIRES · BRIGHT STARS · MERRY CHRISTMAS\"]},"
         "{\"when\":\"afterXmas\",\"text\":[\"SEASON'S GREETINGS · HAPPY HOLIDAYS\",\"WARMEST WISHES FOR THE NEW YEAR\",\"THE SLEIGH RESTS AT THE NORTH POLE\",\"UNTIL NEXT WINTER SOLSTICE\"]},"
         "{\"when\":\"xmas_daysf > 21\",\"text\":[\"WINTER SOLSTICE APPROACHING\",\"THE NORTH POLE WORKSHOP IS IN FULL SWING\",\"CHECK THE SANTA MAP FOR GLOBAL ARRIVAL TIMES\",\"THE MOST WONDERFUL TIME OF THE YEAR\"]},"
         "{\"when\":\"xmas_daysf > 7\",\"text\":[\"DECK THE HALLS · CHRISTMAS DRAWS NEAR\",\"REINDEER FLIGHT CHECKS UNDERWAY\",\"ADVENT STARLIGHT GROWING BRIGHTER EACH NIGHT\",\"HOT COCOA · CRISP SNOW · SILENT NIGHT\"]},"
         "{\"when\":\"xmas_daysf > 1\",\"text\":[\"FINAL SLEEPS BEFORE CHRISTMAS\",\"SANTA IS CHECKING THE LIST TWICE\",\"SLEIGH POLISHED · RUDOLPH READY\",\"CHRISTMAS EVE IS JUST AROUND THE CORNER\"]},"
         "{\"text\":[\"TONIGHT IS CHRISTMAS EVE · SANTA LAUNCHES SOON\",\"LEAVE OUT MILK AND COOKIES · LISTEN FOR BELLS\",\"ONE SLEEP LEFT · WATCH THE SANTA MAP LIVE\",\"MIDNIGHT APPROACHES AROUND THE WORLD\"]}"
         "]}");

    // ---- FOREGROUND SNOW-LADEN EVERGREEN PINES + 2-STAGE PROGRESSIVE CHRISTMAS DECORATIONS (swaying in exact sync!)
    addL("{\"type\":\"image\",\"src\":\"art/pines_left.png\",\"x\":\"portrait ? 0.02 : 0.055\",\"y\":1.02,\"anchor\":\"bottom-center\",\"h\":\"0.56*pf\",\"rotate\":\"1.0*sin(t*0.36) + 0.35*sin(t*0.92)\",\"opacity\":\"light\"}");
    addL("{\"type\":\"image\",\"src\":\"art/pines_deco1_left.png\",\"when\":\"pineD1 > 0.01\",\"x\":\"portrait ? 0.02 : 0.055\",\"y\":1.02,\"anchor\":\"bottom-center\",\"h\":\"0.56*pf\",\"rotate\":\"1.0*sin(t*0.36) + 0.35*sin(t*0.92)\",\"opacity\":\"pineD1*light\"}");
    addL("{\"type\":\"image\",\"src\":\"art/pines_deco2_left.png\",\"when\":\"pineD2 > 0.01\",\"x\":\"portrait ? 0.02 : 0.055\",\"y\":1.02,\"anchor\":\"bottom-center\",\"h\":\"0.56*pf\",\"rotate\":\"1.0*sin(t*0.36) + 0.35*sin(t*0.92)\",\"opacity\":\"pineD2*light\"}");
    addL("{\"type\":\"image\",\"src\":\"art/pines_right.png\",\"x\":\"portrait ? 0.98 : 0.945\",\"y\":1.02,\"anchor\":\"bottom-center\",\"h\":\"0.54*pf\",\"rotate\":\"1.0*sin(t*0.41 + 2.4) + 0.35*sin(t*0.98 + 1.1)\",\"opacity\":\"light\"}");
    addL("{\"type\":\"image\",\"src\":\"art/pines_deco1_right.png\",\"when\":\"pineD1 > 0.01\",\"x\":\"portrait ? 0.98 : 0.945\",\"y\":1.02,\"anchor\":\"bottom-center\",\"h\":\"0.54*pf\",\"rotate\":\"1.0*sin(t*0.41 + 2.4) + 0.35*sin(t*0.98 + 1.1)\",\"opacity\":\"pineD1*light\"}");
    addL("{\"type\":\"image\",\"src\":\"art/pines_deco2_right.png\",\"when\":\"pineD2 > 0.01\",\"x\":\"portrait ? 0.98 : 0.945\",\"y\":1.02,\"anchor\":\"bottom-center\",\"h\":\"0.54*pf\",\"rotate\":\"1.0*sin(t*0.41 + 2.4) + 0.35*sin(t*0.98 + 1.1)\",\"opacity\":\"pineD2*light\"}");

    // ---- MID, NEAR & CRYSTALLINE SNOWFLAKE PARALLAX FALL (soft winter snow gradually transforms into glistening 6-fold crystal snowflakes!)
    addL("{\"type\":\"image\",\"src\":\"art/snow_mid.png\",\"x\":\"0.5 + 0.038*sin(t*0.31 + 0.9)\",\"y\":\"mod(t*0.046 + 0.3, 1)\",\"anchor\":\"top-center\",\"w\":1.12,\"h\":1.0,\"opacity\":\"(0.82 - 0.32*crystSnow)*light*cdA\"}");
    addL("{\"type\":\"image\",\"src\":\"art/snow_mid.png\",\"x\":\"0.5 + 0.038*sin(t*0.31 + 0.9)\",\"y\":\"mod(t*0.046 + 0.3, 1) - 1\",\"anchor\":\"top-center\",\"w\":1.12,\"h\":1.0,\"opacity\":\"(0.82 - 0.32*crystSnow)*light*cdA\"}");
    addL("{\"type\":\"image\",\"src\":\"art/snow_near.png\",\"x\":\"0.5 + 0.048*sin(t*0.44 + 2.1)\",\"y\":\"mod(t*0.072 + 0.6, 1)\",\"anchor\":\"top-center\",\"w\":1.14,\"h\":1.0,\"opacity\":\"(0.68 - 0.24*crystSnow)*light*cdA\"}");
    addL("{\"type\":\"image\",\"src\":\"art/snow_near.png\",\"x\":\"0.5 + 0.048*sin(t*0.44 + 2.1)\",\"y\":\"mod(t*0.072 + 0.6, 1) - 1\",\"anchor\":\"top-center\",\"w\":1.14,\"h\":1.0,\"opacity\":\"(0.68 - 0.24*crystSnow)*light*cdA\"}");
    addL("{\"type\":\"image\",\"src\":\"art/snow_crystals.png\",\"when\":\"crystSnow > 0.01 && cdOn\",\"x\":\"0.5 + 0.032*sin(t*0.26 + 0.5)\",\"y\":\"mod(t*0.034 + 0.15, 1)\",\"anchor\":\"top-center\",\"h\":\"max(1.0, 1.12*W/(1.7778*H))\",\"opacity\":\"0.92*crystSnow*light*cdA\"}");
    addL("{\"type\":\"image\",\"src\":\"art/snow_crystals.png\",\"when\":\"crystSnow > 0.01 && cdOn\",\"x\":\"0.5 + 0.032*sin(t*0.26 + 0.5)\",\"y\":\"mod(t*0.034 + 0.15, 1) - max(1.0, 1.12*W/(1.7778*H))\",\"anchor\":\"top-center\",\"h\":\"max(1.0, 1.12*W/(1.7778*H))\",\"opacity\":\"0.92*crystSnow*light*cdA\"}");

    // ---- CHRISTMAS DAY CELEBRATION: luxury Alpine sky starbursts (framing above village & below flank cards!), warm festive edge glows & celebration shimmer
    addL("{\"type\":\"image\",\"src\":\"art/xmas_sparkles.png\",\"when\":\"isXmasDay && cdOn\",\"x\":0.5,\"y\":\"portrait ? 0.54 : 0.52\",\"w\":\"portrait ? 1.18 : 1.0\",\"opacity\":\"cdA*light*(0.78 + 0.22*sin(t*2.1))\"}");
    addL("{\"type\":\"glow\",\"x\":0,\"y\":0.5,\"rx\":0.28,\"ry\":0.65,\"color\":\"#E03143\",\"opacity\":\"0.22*(0.6 + 0.4*sin(t*2.4))*isXmasDay*cdA\"}");
    addL("{\"type\":\"glow\",\"x\":1,\"y\":0.5,\"rx\":0.28,\"ry\":0.65,\"color\":\"#F6D78E\",\"opacity\":\"0.24*(0.6 + 0.4*cos(t*2.4))*isXmasDay*cdA\"}");
    addL("{\"type\":\"confetti\",\"when\":\"isXmasDay && cdOn\",\"count\":52,\"colors\":[\"#F6D78E\",\"#E03143\",\"#FAF4E8\",\"#6CE8D5\",\"#34EB92\"],\"speed\":0.65,\"size\":0.0075,\"opacity\":\"cdA*0.85\"}");

    // Weather shade & bottom vignette
    addL("{\"type\":\"shade\",\"alpha\":\"0.44*gloom + 0.22*haze\",\"alpha2\":\"0.28*haze\"}");
    addL("{\"type\":\"gradient\",\"y0\":0.89,\"y1\":1,\"colors\":[\"#040A1600\",\"#040A16B8\"]}");

    // ---- MAP VIEW BACKDROP DIMMER (smoothly crossfades behind the Santa World Tracker!)
    addL("{\"type\":\"rect\",\"when\":\"mapOn\",\"x\":0,\"y\":0,\"w\":1,\"h\":1,\"color\":\"#050C1A\",\"opacity\":\"vm*0.88\"}");
    addL("{\"type\":\"glow\",\"when\":\"mapOn\",\"x\":0.5,\"y\":0.25,\"rx\":0.62,\"ry\":0.28,\"color\":\"#1B5E68\",\"opacity\":\"vm*0.24\"}");

    // ============================================================================================================
    //  TOP HEADER BAR & VIEW SWITCHER PILL (both views)
    // ============================================================================================================
    addL("{\"type\":\"text\",\"text\":\"CHRISTMAS  ·  WINTER NOCTURNE\",\"x\":0.05,\"y\":0.074,\"size\":\"min(0.023, 0.025*W/H)\",\"align\":\"left\",\"color\":" + jEsc(GOLD) + ",\"tracking\":0.28,\"maxw\":\"portrait ? 0.55 : pillX - 0.065\",\"opacity\":0.96,\"font\":\"monoMedium\"}");
    addL("{\"type\":\"text\",\"text\":\"NOW  {time}\",\"x\":0.95,\"y\":0.074,\"size\":\"min(0.023, 0.025*W/H)\",\"align\":\"right\",\"color\":" + jEsc(IVORY) + ",\"tracking\":0.20,\"opacity\":0.86,\"font\":\"monoMedium\"}");

    // View switcher pill: COUNTDOWN | SANTA MAP · {utc}
    addL("{\"type\":\"rect\",\"x\":\"pillX\",\"y\":\"pillY\",\"w\":\"pillW\",\"h\":\"pillH\",\"radius\":\"pillH/2\",\"color\":\"#091426/0.78\"}");
    addL("{\"type\":\"rect\",\"x\":\"pillX + 0.0025\",\"y\":\"pillY + 0.0035\",\"w\":\"seg0 - 0.0025\",\"h\":\"pillH - 0.007\",\"radius\":\"(pillH - 0.007)/2\",\"color\":" + jEsc(GOLD) + ",\"opacity\":\"cdA\"}");
    addL("{\"type\":\"rect\",\"x\":\"pillX + seg0\",\"y\":\"pillY + 0.0035\",\"w\":\"pillW - seg0 - 0.0025\",\"h\":\"pillH - 0.007\",\"radius\":\"(pillH - 0.007)/2\",\"color\":" + jEsc(CRIMSON) + ",\"opacity\":\"vm\"}");
    addL("{\"type\":\"rect\",\"x\":\"pillX\",\"y\":\"pillY\",\"w\":\"pillW\",\"h\":\"pillH\",\"radius\":\"pillH/2\",\"thick\":0.0012,\"color\":\"#F6D78E/0.78\"}");
    // Pill text (dark ink on lit gold Countdown, ivory on lit crimson Santa Map)
    addL("{\"type\":\"text\",\"text\":\"COUNTDOWN\",\"x\":\"pillX + seg0/2\",\"y\":\"pillY + pillH/2 + fs*0.36\",\"size\":\"fs\",\"color\":\"#081222\",\"tracking\":0.16,\"maxw\":\"seg0*0.9\",\"opacity\":\"cdA\",\"font\":\"monoMedium\"}");
    addL("{\"type\":\"text\",\"text\":\"COUNTDOWN\",\"x\":\"pillX + seg0/2\",\"y\":\"pillY + pillH/2 + fs*0.36\",\"size\":\"fs\",\"color\":" + jEsc(IVORY) + ",\"tracking\":0.16,\"maxw\":\"seg0*0.9\",\"opacity\":\"vm\",\"font\":\"monoMedium\"}");
    addL("{\"type\":\"text\",\"text\":\"SANTA MAP  ·  {utc}\",\"x\":\"pillX + seg0 + (pillW - seg0)/2\",\"y\":\"pillY + pillH/2 + fs*0.36\",\"size\":\"fs\",\"color\":" + jEsc(IVORY) + ",\"tracking\":0.15,\"maxw\":\"(pillW - seg0)*0.92\",\"opacity\":0.98,\"font\":\"monoMedium\"}");
    addL("{\"type\":\"button\",\"x\":\"pillX\",\"y\":\"pillY\",\"w\":\"seg0\",\"h\":\"pillH\",\"radius\":\"pillH/2\",\"set\":\"view\",\"to\":0,\"color\":\"#FFFFFF/0.08\"}");
    addL("{\"type\":\"button\",\"x\":\"pillX + seg0\",\"y\":\"pillY\",\"w\":\"pillW - seg0\",\"h\":\"pillH\",\"radius\":\"pillH/2\",\"set\":\"view\",\"to\":1,\"color\":\"#FFFFFF/0.08\"}");
    addL("{\"type\":\"button\",\"x\":0,\"y\":0,\"w\":0,\"h\":0,\"set\":\"view\",\"to\":\"1 - view\",\"key\":\"tab\"}");
    addL("{\"type\":\"button\",\"x\":0,\"y\":0,\"w\":0,\"h\":0,\"set\":\"view\",\"to\":\"1 - view\",\"key\":\"space\"}");

    // ============================================================================================================
    //  VIEW 1: LUXURY CHRISTMAS COUNTDOWN
    // ============================================================================================================
    // 12 Bespoke Christmas Keepsake Ornaments hanging on a Pine-and-Gold Advent Garland (Stocking, Gingerbread Man, Candy Cane, Wreath, Bells, Gift, Snowman, Bauble, Tree, Mitten, Cocoa, Crown Star!)
    addL("{\"type\":\"image\",\"src\":\"art/advent_garland.png\",\"when\":\"cdOn\",\"x\":0.5,\"y\":\"ornY\",\"w\":\"ornSpan\",\"opacity\":\"cdA*(0.58 + 0.42*deco1)\"}");
    for (int k = 1; k <= 12; ++k) {
        char fn[32]; std::snprintf(fn, sizeof fn, "art/orn_%02d.png", k);
        std::string ox = "0.5 + " + f4((double)k - 6.5) + "*ornGap";
        std::string ph = f4((double)k * 0.78);
        std::string gc = (k % 3 == 1) ? "#FFE088" : ((k % 3 == 2) ? "#FF465C" : "#6CE8D5");
        std::string sk = std::to_string(k);
        std::string skm = std::to_string(k - 1);
        // Warm festive halo glowing behind each lit Christmas keepsake
        addL("{\"type\":\"glow\",\"when\":\"cdOn && (isXmasDay || advLit >= " + sk + ")\",\"x\":" + jEsc(ox) + ",\"y\":\"ornY + ornSz*0.48\",\"r\":\"ornSz*0.64\",\"color\":" + jEsc(gc) +
             ",\"opacity\":\"cdA*(isXmasDay ? 0.44 + 0.14*sin(t*2.6 + " + ph + ") : 0.30 + 0.08*sin(t*1.8 + " + ph + "))\"}");
        // Hanging keepsake ornament — pivots gently from its top-center brass eyelet on the garland!
        addL("{\"type\":\"image\",\"src\":" + jEsc(fn) + ",\"when\":\"cdOn\",\"x\":" + jEsc(ox) + ",\"y\":\"ornY - 0.003\",\"anchor\":\"top-center\",\"h\":\"ornSz\","
             "\"rotate\":\"(isXmasDay || advLit >= " + sk + ") ? (isXmasDay ? 5.8 : 3.2)*sin(t*1.4 + " + ph + ") : 0\","
             "\"opacity\":\"cdA*(isXmasDay || advLit >= " + sk + " ? 1 : (advLit == " + skm + " && nextStar ? 0.32 + 0.68*starFrac : 0.30))\"}");
    }
    addL("{\"type\":\"text\",\"when\":\"cdOn\",\"x\":0.5,\"y\":\"ornY + ornSz + (portrait ? 0.017 : 0.019)\",\"size\":\"fs\",\"color\":" + jEsc(CHAMP) + ",\"tracking\":0.24,\"maxw\":0.62,\"opacity\":\"cdA*0.88\",\"upper\":true,\"font\":\"monoMedium\",\"text\":["
         "{\"when\":\"isXmasDay\",\"text\":\"MERRY CHRISTMAS  ·  ALL TWELVE KEEPSAKES AGLOW\"},"
         "{\"when\":\"afterXmas\",\"text\":\"TWELVE DAYS OF CHRISTMAS  ·  SEASON'S GREETINGS\"},"
         "{\"when\":\"xmas_days >= 24\",\"text\":\"TWELVE CHRISTMAS KEEPSAKES  ·  FIRST LIGHTS 1 DEC\"},"
         "{\"when\":\"xmas_days == 0\",\"text\":\"CHRISTMAS EVE  ·  FINAL KEEPSAKE AT MIDNIGHT\"},"
         "{\"text\":\"ADVENT KEEPSAKES  ·  {advLit} OF 12 LIT\"}"
         "]}");

    // Delicate dark backdrop halo behind the big hero digits so gold serif reads like jewellery over aurora & snow
    addL("{\"type\":\"glow\",\"when\":\"cdOn\",\"x\":0.5,\"y\":\"numY - numCap*0.42\",\"rx\":0.24,\"ry\":0.22,\"color\":\"#040B1C\",\"opacity\":\"0.48*cdA\"}");

    // GIANT HERO COUNTDOWN NUMBER (Editorial Luxury Serif — InstrumentSerif-Regular!)
    addL("{\"type\":\"text\",\"when\":\"cdOn\",\"digits\":true,\"font\":\"display\",\"cap\":\"numCap\",\"x\":0.5,\"y\":\"numY\",\"maxw\":\"portrait ? 0.86 : 0.415\","
         "\"color\":\"#FFF8E6\",\"color2\":" + jEsc(GOLD2) + ",\"tracking\":0.03,\"neon\":" + jEsc(GOLD) + ",\"neonStrength\":\"0.78*cdA\",\"opacity\":\"cdA\","
         "\"text\":[{\"when\":\"isXmasDay\",\"text\":\"MERRY\"},{\"when\":\"xmas_done == 0 && xmas_days == 0\",\"text\":\"EVE\"},{\"text\":\"{xmas_days:2}\"}]}");

    // Hero Label + Holly Crest Divider
    addL("{\"type\":\"text\",\"when\":\"cdOn\",\"x\":0.5,\"y\":\"numY + 0.056\",\"size\":\"portrait ? 0.024 : 0.027\",\"tracking\":0.44,\"color\":" + jEsc(IVORY) + ",\"opacity\":\"cdA*0.95\",\"upper\":true,\"font\":\"monoMedium\","
         "\"text\":[{\"when\":\"isXmasDay\",\"text\":\"CHRISTMAS DAY\"},{\"when\":\"afterXmas && xmas_days == 1\",\"text\":\"DAY SINCE CHRISTMAS\"},{\"when\":\"afterXmas\",\"text\":\"DAYS SINCE CHRISTMAS\"},"
         "{\"when\":\"xmas_days == 0\",\"text\":\"CHRISTMAS EVE  ·  MIDNIGHT TONIGHT\"},{\"when\":\"xmas_days == 1\",\"text\":\"DAY TO CHRISTMAS\"},{\"text\":\"DAYS TO CHRISTMAS\"}]}");

    addL("{\"type\":\"image\",\"when\":\"cdOn\",\"src\":\"art/holly_crest.png\",\"x\":0.5,\"y\":\"numY + 0.089\",\"h\":\"portrait ? 0.036 : 0.044\",\"opacity\":\"cdA*0.92\"}");

    // HH:MM:SS Precision Horological Clock
    addL("{\"type\":\"text\",\"when\":\"cdOn\",\"digits\":true,\"font\":\"display\",\"cap\":\"hmsCap\",\"x\":0.5,\"y\":\"hmsY\","
         "\"color\":" + jEsc(IVORY) + ",\"color2\":\"#DCEEFF\",\"gap\":0.48,\"tracking\":0.04,\"maxw\":0.78,\"neon\":" + jEsc(AURORA) + ",\"neonStrength\":\"0.52*cdA\",\"opacity\":\"cdA\","
         "\"text\":[{\"when\":\"isXmasDay\",\"text\":\"{xmasEnd_hrs:2}:{xmasEnd_min:2}:{xmasEnd_sec:2}\"},{\"text\":\"{xmas_hrs:2}:{xmas_min:2}:{xmas_sec:2}\"}]}");
    addL("{\"type\":\"text\",\"when\":\"cdOn\",\"x\":0.5,\"y\":\"hmsY + 0.038\",\"size\":0.0155,\"maxw\":0.9,\"tracking\":0.34,\"color\":\"#DFCFAE/0.78\",\"opacity\":\"cdA\",\"font\":\"monoMedium\","
         "\"text\":[{\"when\":\"isXmasDay\",\"text\":\"REMAINING IN CHRISTMAS DAY\"},{\"when\":\"afterXmas\",\"text\":\"HOURS  ·  MINUTES  ·  SECONDS SINCE CHRISTMAS\"},{\"text\":\"HOURS  ·  MINUTES  ·  SECONDS\"}]}");

    // Bottom editorial date banner
    addL("{\"type\":\"text\",\"when\":\"cdOn\",\"x\":0.5,\"y\":0.966,\"size\":0.0195,\"upper\":true,\"maxw\":0.92,\"tracking\":0.24,\"color\":" + jEsc(IVORY) + ",\"opacity\":\"cdA*0.88\",\"font\":\"monoMedium\","
         "\"text\":[{\"when\":\"isXmasDay\",\"text\":\"MERRY CHRISTMAS  ·  {xmas_when}  ·  NORTHERN SOLSTICE\"},{\"text\":\"{xmas_when}  ·  GLOBAL ARRIVAL ACROSS 14 TIME ZONES\"}]}");

    // Top-left clickable Global Arrival status pill (landscape)
    {
        std::string stTxt = "[{\"when\":\"doneN == 14\",\"text\":\"WORLD CHRISTMAS COMPLETE  ·  ALL 14 / 14 ZONES CELEBRATING\"},"
                            "{\"when\":\"doneN == 0\",\"text\":\"SANTA TRACKER  ·  FIRST ARRIVAL {w1_dow} {w1_short} {w1_clock}\"}";
        for (int i = 1; i <= N; ++i) {
            stTxt += ",{\"when\":\"autoW == " + std::to_string(i) + "\",\"text\":\"CHRISTMAS LIVE  ·  {doneN}/14 ZONES  ·  NEXT " + WAVES[i - 1].shortName + " {w" + std::to_string(i) + "_clock}\"}";
        }
        stTxt += "]";
        addL("{\"type\":\"rect\",\"when\":\"cdOn && !portrait\",\"x\":0.05,\"y\":0.098,\"w\":0.218,\"h\":0.027,\"radius\":0.0135,\"color\":\"#091426/0.62\",\"opacity\":\"cdA\"}");
        addL("{\"type\":\"rect\",\"when\":\"cdOn && !portrait\",\"x\":0.05,\"y\":0.098,\"w\":0.218,\"h\":0.027,\"radius\":0.0135,\"thick\":0.0011,\"color\":\"#F6D78E/0.65\",\"opacity\":\"cdA\"}");
        addL("{\"type\":\"text\",\"when\":\"cdOn && !portrait\",\"x\":0.062,\"y\":0.116,\"size\":\"fs\",\"align\":\"left\",\"color\":" + jEsc(GOLD) + ",\"tracking\":0.09,\"maxw\":0.194,\"opacity\":\"cdA\",\"upper\":true,\"font\":\"monoMedium\",\"text\":" + stTxt + "}");
        addL("{\"type\":\"button\",\"when\":\"cdOn && !portrait\",\"x\":0.05,\"y\":0.098,\"w\":0.218,\"h\":0.027,\"radius\":0.0135,\"set\":\"view\",\"to\":1,\"color\":\"#FFFFFF/0.06\",\"color2\":" + jEsc(GOLD) + "}");
    }

    // ---- LEFT FLANK GLASS CARD: NEXT CHRISTMAS ARRIVAL (landscape)
    const double CY = 0.215, CHT = 0.205, CW = 0.218;
    addL("{\"type\":\"rect\",\"when\":\"cdOn && !portrait\",\"x\":0.05,\"y\":" + f4(CY) + ",\"w\":" + f4(CW) + ",\"h\":" + f4(CHT) + ",\"radius\":0.010,\"color\":\"#091426/0.62\",\"opacity\":\"cdA\"}");
    addL("{\"type\":\"rect\",\"when\":\"cdOn && !portrait\",\"x\":0.05,\"y\":" + f4(CY) + ",\"w\":" + f4(CW) + ",\"h\":" + f4(CHT) + ",\"radius\":0.010,\"thick\":0.0011,\"color\":\"#F6D78E/0.46\",\"opacity\":\"cdA\"}");
    addL("{\"type\":\"text\",\"text\":\"NEXT ARRIVAL\",\"x\":0.062,\"y\":" + f4(CY + 0.028) + ",\"size\":\"fs\",\"when\":\"cdOn && !portrait\",\"align\":\"left\",\"color\":" + jEsc(AURORA) + ",\"tracking\":0.28,\"opacity\":\"cdA\",\"font\":\"monoMedium\"}");
    addL("{\"type\":\"text\",\"text\":[{\"when\":\"doneN == 14\",\"text\":\"ALL 14 LIVE\"},{\"text\":\"ZONE {autoW} OF 14\"}],\"x\":" + f4(0.05 + CW - 0.012) + ",\"y\":" + f4(CY + 0.028) + ",\"size\":\"fs\",\"when\":\"cdOn && !portrait\",\"align\":\"right\",\"color\":" + jEsc(CHAMP) + ",\"tracking\":0.18,\"opacity\":\"cdA\",\"font\":\"monoMedium\"}");
    {
        std::string regTxt = "[{\"when\":\"doneN == 14\",\"text\":\"WORLDWIDE\"}";
        for (int i = 1; i <= N; ++i) regTxt += ",{\"when\":\"autoW == " + std::to_string(i) + "\",\"text\":" + jEsc(WAVES[i - 1].shortName) + "}";
        regTxt += "]";
        addL("{\"type\":\"text\",\"when\":\"cdOn && !portrait\",\"font\":\"medium\",\"x\":0.062,\"y\":" + f4(CY + 0.082) + ",\"size\":0.026,\"align\":\"left\",\"color\":" + jEsc(GOLD) + ",\"maxw\":0.194,\"opacity\":\"cdA\",\"text\":" + regTxt + "}");

        std::string clkTxt = "[{\"when\":\"doneN == 14\",\"text\":\"MERRY CHRISTMAS EVERYWHERE\"}";
        for (int i = 1; i <= N; ++i) clkTxt += ",{\"when\":\"autoW == " + std::to_string(i) + "\",\"text\":\"{w" + std::to_string(i) + "_dow} {w" + std::to_string(i) + "_short}  ·  {w" + std::to_string(i) + "_clock}\"}";
        clkTxt += "]";
        addL("{\"type\":\"text\",\"when\":\"cdOn && !portrait\",\"font\":\"monoMedium\",\"x\":0.062,\"y\":" + f4(CY + 0.118) + ",\"size\":\"fm\",\"align\":\"left\",\"color\":" + jEsc(IVORY) + ",\"tracking\":0.09,\"maxw\":0.194,\"opacity\":\"cdA\",\"upper\":true,\"text\":" + clkTxt + "}");

        std::string etaTxt = "[{\"when\":\"doneN == 14\",\"text\":\"SANTA RETURNS TO NORTH POLE\"}";
        for (int i = 1; i <= N; ++i) {
            std::string si = std::to_string(i);
            etaTxt += ",{\"when\":\"autoW == " + si + " && w" + si + "_days > 0\",\"text\":\"IN {w" + si + "_days}D {w" + si + "_hrs:2}H {w" + si + "_min:2}M\"}";
            etaTxt += ",{\"when\":\"autoW == " + si + "\",\"text\":\"IN {w" + si + "_hrs:2}H {w" + si + "_min:2}M {w" + si + "_sec:2}S\"}";
        }
        etaTxt += "]";
        addL("{\"type\":\"text\",\"when\":\"cdOn && !portrait\",\"font\":\"monoMedium\",\"x\":0.062,\"y\":" + f4(CY + 0.152) + ",\"size\":\"fm\",\"align\":\"left\",\"color\":" + jEsc(AURORA) + ",\"tracking\":0.11,\"maxw\":0.194,\"opacity\":\"cdA\",\"text\":" + etaTxt + "}");
    }
    addL("{\"type\":\"rect\",\"when\":\"cdOn && !portrait\",\"x\":0.062,\"y\":" + f4(CY + 0.176) + ",\"w\":0.194,\"h\":0.006,\"radius\":0.003,\"color\":\"#FFFFFF/0.14\",\"opacity\":\"cdA\"}");
    addL("{\"type\":\"rect\",\"when\":\"cdOn && !portrait && doneN > 0\",\"x\":0.062,\"y\":" + f4(CY + 0.176) + ",\"w\":\"0.194*doneN/14\",\"h\":0.006,\"radius\":0.003,\"color\":" + jEsc(CRIMSON) + ",\"opacity\":\"cdA\"}");
    addL("{\"type\":\"button\",\"when\":\"cdOn && !portrait\",\"x\":0.05,\"y\":" + f4(CY) + ",\"w\":" + f4(CW) + ",\"h\":" + f4(CHT) + ",\"radius\":0.010,\"set\":\"view\",\"to\":1,\"color\":\"#FFFFFF/0.05\",\"color2\":" + jEsc(GOLD) + "}");

    // ---- RIGHT FLANK GLASS CARD: LIVE MINI SANTA WORLD TRACKER (landscape)
    const double MX0 = 0.732, MMX = MX0 + 0.012, MMY = CY + 0.044, MMW = 0.194;
    addL("{\"type\":\"rect\",\"when\":\"cdOn && !portrait\",\"x\":" + f4(MX0) + ",\"y\":" + f4(CY) + ",\"w\":" + f4(CW) + ",\"h\":" + f4(CHT) + ",\"radius\":0.010,\"color\":\"#091426/0.62\",\"opacity\":\"cdA\"}");
    addL("{\"type\":\"rect\",\"when\":\"cdOn && !portrait\",\"x\":" + f4(MX0) + ",\"y\":" + f4(CY) + ",\"w\":" + f4(CW) + ",\"h\":" + f4(CHT) + ",\"radius\":0.010,\"thick\":0.0011,\"color\":\"#E03143/0.55\",\"opacity\":\"cdA\"}");
    addL("{\"type\":\"text\",\"text\":\"SANTA TRACKER\",\"x\":" + f4(MMX) + ",\"y\":" + f4(CY + 0.028) + ",\"size\":\"fs\",\"when\":\"cdOn && !portrait\",\"align\":\"left\",\"color\":" + jEsc(GOLD) + ",\"tracking\":0.26,\"opacity\":\"cdA\",\"font\":\"monoMedium\"}");
    addL("{\"type\":\"text\",\"text\":\"{doneN} / 14 LIVE\",\"x\":" + f4(MX0 + CW - 0.012) + ",\"y\":" + f4(CY + 0.028) + ",\"size\":\"fs\",\"when\":\"cdOn && !portrait\",\"align\":\"right\",\"color\":" + jEsc(IVORY) + ",\"tracking\":0.18,\"opacity\":\"cdA\",\"font\":\"monoMedium\"}");
    addL("{\"type\":\"map\",\"src\":\"art/world.json\",\"when\":\"cdOn && !portrait\",\"x\":" + f4(MMX) + ",\"y\":" + f4(MMY) + ",\"w\":" + f4(MMW) + ",\"countries\":[\"_bands\"],\"color\":\"#FFFFFF/0.04\",\"opacity\":\"cdA\"}");
    addL("{\"type\":\"map\",\"src\":\"art/world.json\",\"when\":\"cdOn && !portrait\",\"x\":" + f4(MMX) + ",\"y\":" + f4(MMY) + ",\"w\":" + f4(MMW) + ",\"countries\":[\"*\"],\"color\":\"#1B3B5E/0.95\",\"color2\":\"#7BAFD6/0.45\",\"thick\":0.0006,\"opacity\":\"cdA\"}");
    // Arrived sheen on mini-map
    addL("{\"type\":\"rect\",\"when\":\"cdOn && !portrait && doneN > 0\",\"x\":\"" + f4(MMX) + " + frX*" + f4(MMW) + "\",\"y\":" + f4(MMY) + ",\"w\":\"(1 - frX)*" + f4(MMW) + "\",\"h\":\"" + f4(MMW) + "*W/(2.9*H)\",\"color\":\"#E03143/0.15\",\"opacity\":\"cdA\"}");
    for (int i = 1; i <= N; ++i) {
        std::string si = std::to_string(i);
        addL("{\"type\":\"map\",\"src\":\"art/world.json\",\"when\":\"cdOn && !portrait && w" + si + "_done\",\"x\":" + f4(MMX) + ",\"y\":" + f4(MMY) + ",\"w\":" + f4(MMW) + ",\"countries\":" + arrStr(FULL[i - 1]) + ",\"color\":\"#E03143/0.82\",\"color2\":" + jEsc(GOLD) + ",\"thick\":0.0008,\"glow\":0.005,\"opacity\":\"cdA*w" + si + "_done\"}");
    }
    for (int i = 1; i <= N; ++i) {
        std::string si = std::to_string(i);
        addL("{\"type\":\"map\",\"src\":\"art/world.json\",\"when\":\"cdOn && !portrait && autoW == " + si + " && w" + si + "_done == 0\",\"x\":" + f4(MMX) + ",\"y\":" + f4(MMY) + ",\"w\":" + f4(MMW) + ",\"countries\":" + arrStr(FULL[i - 1]) + ",\"color\":\"#F6D78E/0.42\",\"color2\":" + jEsc(GOLD) + ",\"thick\":0.0009,\"glow\":0.005,\"opacity\":\"cdA*pulse\"}");
    }
    // Live midnight line & miniature gliding Santa sleigh on the mini-map!
    addL("{\"type\":\"line\",\"when\":\"cdOn && !portrait\",\"x\":\"" + f4(MMX) + " + midX*" + f4(MMW) + "\",\"y\":" + f4(MMY) + ",\"x2\":\"" + f4(MMX) + " + midX*" + f4(MMW) + "\",\"y2\":\"" + f4(MMY) + " + " + f4(MMW) + "*W/(2.9*H)\",\"color\":\"#F6D78E/0.78\",\"thick\":0.001,\"opacity\":\"cdA\"}");
    addL("{\"type\":\"glow\",\"when\":\"cdOn && !portrait\",\"x\":\"" + f4(MMX) + " + santaU*" + f4(MMW) + "\",\"y\":\"" + f4(MMY) + " + santaV*" + f4(MMW) + "*W/(2.9*H)\",\"r\":0.013,\"color\":" + jEsc(GOLD) + ",\"opacity\":\"cdA*0.72\"}");
    addL("{\"type\":\"image\",\"src\":\"art/santa_map.png\",\"when\":\"cdOn && !portrait\",\"x\":\"" + f4(MMX) + " + santaU*" + f4(MMW) + "\",\"y\":\"" + f4(MMY) + " + santaV*" + f4(MMW) + "*W/(2.9*H)\",\"h\":0.015,\"rotate\":\"santaRot\",\"pivot\":\"center\",\"opacity\":\"cdA\"}");
    addL("{\"type\":\"text\",\"when\":\"cdOn && !portrait\",\"x\":" + f4(MX0 + CW * 0.5) + ",\"y\":" + f4(CY + CHT - 0.014) + ",\"size\":\"fxs\",\"color\":" + jEsc(CHAMP) + ",\"tracking\":0.12,\"maxw\":0.194,\"opacity\":\"cdA*0.92\",\"upper\":true,\"font\":\"monoMedium\",\"text\":\"CLICK TO OPEN SANTA WORLD MAP\"}");
    addL("{\"type\":\"button\",\"when\":\"cdOn && !portrait\",\"x\":" + f4(MX0) + ",\"y\":" + f4(CY) + ",\"w\":" + f4(CW) + ",\"h\":" + f4(CHT) + ",\"radius\":0.010,\"set\":\"view\",\"to\":1,\"color\":\"#FFFFFF/0.05\",\"color2\":" + jEsc(CRIMSON) + "}");

    // ============================================================================================================
    //  VIEW 2: INTERACTIVE SANTA WORLD TRACKER & CHRISTMAS ARRIVAL MAP
    // ============================================================================================================
    const std::string M = "mapOn";
    const std::string LANDS = "mapOn && !portrait";

    // Main map card frame
    addL("{\"type\":\"rect\",\"when\":\"mapOn\",\"x\":0.04,\"y\":\"mpY\",\"w\":0.92,\"h\":\"mpH\",\"radius\":0.012,\"color\":\"#071224/0.78\",\"opacity\":\"vm\"}");
    addL("{\"type\":\"rect\",\"when\":\"mapOn\",\"x\":0.04,\"y\":\"mpY\",\"w\":0.92,\"h\":\"mpH\",\"radius\":0.012,\"thick\":0.0012,\"color\":\"#F6D78E/0.38\",\"opacity\":\"vm\"}");

    // Base world map: time-zone bands, subtle lat/lon grid, equator, midnight sapphire continents
    addL("{\"type\":\"map\",\"src\":\"art/world.json\",\"when\":\"mapOn\",\"x\":\"mapX\",\"y\":\"mapY\",\"w\":\"mapW\",\"countries\":[\"_bands\"],\"color\":\"#FFFFFF/0.032\",\"opacity\":\"vm\"}");
    addL("{\"type\":\"map\",\"src\":\"art/world.json\",\"when\":\"mapOn\",\"x\":\"mapX\",\"y\":\"mapY\",\"w\":\"mapW\",\"countries\":[\"_grid\"],\"color2\":\"#6B94BD/0.22\",\"thick\":0.0006,\"opacity\":\"vm\"}");
    addL("{\"type\":\"map\",\"src\":\"art/world.json\",\"when\":\"mapOn\",\"x\":\"mapX\",\"y\":\"mapY\",\"w\":\"mapW\",\"countries\":[\"_equator\"],\"color2\":\"#F6D78E/0.22\",\"thick\":0.0008,\"opacity\":\"vm\"}");
    addL("{\"type\":\"map\",\"src\":\"art/world.json\",\"when\":\"mapOn\",\"x\":\"mapX\",\"y\":\"mapY\",\"w\":\"mapW\",\"countries\":[\"*\"],\"color\":\"#173354/0.96\",\"color2\":\"#6A9BC6/0.52\",\"thick\":0.0009,\"opacity\":\"vm\"}");

    // Sweeping Christmas Arrived zone sheen (real-time east-to-west progression!)
    addL("{\"type\":\"rect\",\"when\":\"mapOn && doneN > 0\",\"x\":\"mapX + frX*mapW\",\"y\":\"mapY\",\"w\":\"(1 - frX)*mapW\",\"h\":\"mapH\",\"color\":\"#E03143/0.11\",\"opacity\":\"vm*(1 + 0.30*(doneN == 14)*pulse)\"}");
    addL("{\"type\":\"glow\",\"when\":\"mapOn && doneN > 0 && doneN < 14\",\"x\":\"mapX + frX*mapW\",\"y\":\"mapY + mapH/2\",\"rx\":0.008,\"ry\":\"mapH*0.52\",\"color\":" + jEsc(GOLD) + ",\"opacity\":\"vm*0.36\"}");
    addL("{\"type\":\"rect\",\"when\":\"mapOn && doneN == 14\",\"x\":0.04,\"y\":\"mpY\",\"w\":0.92,\"h\":\"mpH\",\"radius\":0.012,\"thick\":0.0022,\"color\":" + jEsc(GOLD) + ",\"opacity\":\"vm*(0.55 + 0.45*pulse)\"}");

    // Subtle golden stardust wake east of Santa during high-speed Flight Tour preview!
    addL("{\"type\":\"rect\",\"when\":\"mapOn && sim && doneN == 0\",\"x\":\"mapX + clamp(santaU, 0, 1)*mapW\",\"y\":\"mapY\",\"w\":\"(1 - clamp(santaU, 0, 1))*mapW\",\"h\":\"mapH\",\"color\":\"#F6D78E/0.055\",\"opacity\":\"vm\"}");

    // Highlighted country groups per wave:
    //   Crimson + Gold outline = Christmas HAS ARRIVED (real time!)
    //   Warm Gold pulsing      = Next Christmas arrival wave!
    //   Aurora Mint glowing    = Focused / hovered / pinned wave in panel below!
    for (int i = 1; i <= N; ++i) {
        std::string si = std::to_string(i);
        addL("{\"type\":\"map\",\"src\":\"art/world.json\",\"when\":\"mapOn && w" + si + "_done\",\"x\":\"mapX\",\"y\":\"mapY\",\"w\":\"mapW\",\"countries\":" + arrStr(FULL[i - 1]) + ",\"color\":\"#D62839/0.72\",\"color2\":" + jEsc(GOLD) + ",\"thick\":0.0012,\"glow\":0.010,\"opacity\":\"vm*w" + si + "_done\"}");
    }
    for (int i = 1; i <= N; ++i) {
        std::string si = std::to_string(i);
        addL("{\"type\":\"map\",\"src\":\"art/world.json\",\"when\":\"mapOn && autoW == " + si + " && w" + si + "_done == 0\",\"x\":\"mapX\",\"y\":\"mapY\",\"w\":\"mapW\",\"countries\":" + arrStr(FULL[i - 1]) + ",\"color\":\"#F6D78E/0.30\",\"color2\":" + jEsc(GOLD) + ",\"thick\":0.0014,\"glow\":0.009,\"opacity\":\"vm*pulse\"}");
    }
    for (int i = 1; i <= N; ++i) {
        std::string si = std::to_string(i);
        addL("{\"type\":\"map\",\"src\":\"art/world.json\",\"when\":\"mapOn && focusW == " + si + "\",\"x\":\"mapX\",\"y\":\"mapY\",\"w\":\"mapW\",\"countries\":" + arrStr(FULL[i - 1]) + ",\"color\":\"#6CE8D5/0.28\",\"color2\":" + jEsc(AURORA) + ",\"thick\":0.0018,\"glow\":0.011,\"opacity\":\"vm*(0.72 + 0.28*sin(t*4))\"}");
    }

    // ---- SANTA'S CURVED GREAT-CIRCLE HIGH-SPEED FLIGHT ROUTE (single cached map sprite!)
    addL("{\"type\":\"map\",\"src\":\"art/world.json\",\"when\":\"mapOn && santaFlying\",\"x\":\"mapX\",\"y\":\"mapY\",\"w\":\"mapW\",\"countries\":[\"_route\"],\"color2\":\"#F6D78E/0.34\",\"thick\":0.0010,\"opacity\":\"vm\"}");

    // ---- LIVE GOLDEN MIDNIGHT ARRIVAL LINE (sweeping continuously west at 15 deg/hour!)
    addL("{\"type\":\"glow\",\"when\":\"mapOn\",\"x\":\"mapX + midX*mapW\",\"y\":\"mapY + mapH/2\",\"rx\":0.005,\"ry\":\"mapH*0.55\",\"color\":" + jEsc(GOLD) + ",\"opacity\":\"vm*0.54\"}");
    addL("{\"type\":\"line\",\"when\":\"mapOn\",\"x\":\"mapX + midX*mapW\",\"y\":\"mapY\",\"x2\":\"mapX + midX*mapW\",\"y2\":\"mapY + mapH\",\"color\":\"#F6D78E/0.94\",\"thick\":0.0017,\"opacity\":\"vm\"}");
    addL("{\"type\":\"rect\",\"when\":\"mapOn && midX < 0.76\",\"x\":\"mapX + midX*mapW + 0.004\",\"y\":\"mapY + 0.025*mapH\",\"w\":\"portrait ? 0.150 : 0.096\",\"h\":\"portrait ? 0.015 : 0.019\",\"radius\":0.008,\"color\":\"#071224/0.84\",\"opacity\":\"vm\"}");
    addL("{\"type\":\"rect\",\"when\":\"mapOn && midX >= 0.76\",\"x\":\"mapX + midX*mapW - (portrait ? 0.154 : 0.100)\",\"y\":\"mapY + 0.025*mapH\",\"w\":\"portrait ? 0.150 : 0.096\",\"h\":\"portrait ? 0.015 : 0.019\",\"radius\":0.008,\"color\":\"#071224/0.84\",\"opacity\":\"vm\"}");
    addL("{\"type\":\"text\",\"when\":\"mapOn && midX < 0.76\",\"x\":\"mapX + midX*mapW + 0.009\",\"y\":\"mapY + 0.025*mapH + (portrait ? 0.011 : 0.0135)\",\"size\":\"fxs\",\"align\":\"left\",\"color\":" + jEsc(GOLD) + ",\"tracking\":0.12,\"maxw\":\"portrait ? 0.140 : 0.088\",\"opacity\":\"vm*0.96\",\"font\":\"monoMedium\",\"text\":[{\"when\":\"doneN > 0 && doneN < 14\",\"text\":\"CHRISTMAS MIDNIGHT\"},{\"text\":\"LOCAL MIDNIGHT\"}]}");
    addL("{\"type\":\"text\",\"when\":\"mapOn && midX >= 0.76\",\"x\":\"mapX + midX*mapW - 0.009\",\"y\":\"mapY + 0.025*mapH + (portrait ? 0.011 : 0.0135)\",\"size\":\"fxs\",\"align\":\"right\",\"color\":" + jEsc(GOLD) + ",\"tracking\":0.12,\"maxw\":\"portrait ? 0.140 : 0.088\",\"opacity\":\"vm*0.96\",\"font\":\"monoMedium\",\"text\":[{\"when\":\"doneN > 0 && doneN < 14\",\"text\":\"CHRISTMAS MIDNIGHT\"},{\"text\":\"LOCAL MIDNIGHT\"}]}");

    // YOU timezone marker (frosted dark capsule so it stays crystal-clear even when Midnight Line crosses it!) & UTC scale
    addL("{\"type\":\"line\",\"when\":\"mapOn\",\"x\":\"mapX + youX*mapW\",\"y\":\"mapY + 0.938*mapH\",\"x2\":\"mapX + youX*mapW\",\"y2\":\"mapY + mapH\",\"color\":" + jEsc(AURORA) + ",\"thick\":0.0018,\"opacity\":\"vm\"}");
    addL("{\"type\":\"rect\",\"when\":\"mapOn\",\"x\":\"mapX + youX*mapW - 0.044\",\"y\":\"mapY + 0.862*mapH\",\"w\":0.088,\"h\":\"portrait ? 0.015 : 0.020\",\"radius\":0.009,\"color\":\"#071224/0.86\",\"opacity\":\"vm\"}");
    addL("{\"type\":\"rect\",\"when\":\"mapOn\",\"x\":\"mapX + youX*mapW - 0.044\",\"y\":\"mapY + 0.862*mapH\",\"w\":0.088,\"h\":\"portrait ? 0.015 : 0.020\",\"radius\":0.009,\"thick\":0.0009,\"color\":\"#6CE8D5/0.75\",\"opacity\":\"vm\"}");
    addL("{\"type\":\"text\",\"when\":\"mapOn\",\"x\":\"mapX + youX*mapW\",\"y\":\"mapY + 0.862*mapH + (portrait ? 0.011 : 0.014)\",\"size\":\"fxs\",\"color\":" + jEsc(AURORA) + ",\"tracking\":0.12,\"maxw\":0.082,\"opacity\":\"vm\",\"font\":\"monoMedium\",\"text\":\"YOU · {utc}\"}");
    for (int h : {-8, -4, 0, 4, 8, 12}) {
        std::string lbl = (h == 0) ? "UTC" : (h > 0 ? "UTC+" + std::to_string(h) : "UTC" + std::to_string(h));
        addL("{\"type\":\"text\",\"when\":\"mapOn\",\"x\":\"mapX + " + f4((h * 15.0 + 180.0) / 360.0) + "*mapW\",\"y\":\"mapY + 0.985*mapH\",\"size\":\"fxs\",\"color\":" + jEsc(IVORY) + ",\"tracking\":0.09,\"opacity\":\"vm*0.48\",\"font\":\"monoMedium\",\"text\":" + jEsc(lbl) + "}");
    }

    // ---- THE 14 REGION PINS, LEADER LINES, PRESENT DROPS & CHIPS!
    for (int i = 1; i <= N; ++i) {
        const auto& w = WAVES[i - 1];
        std::string si = std::to_string(i);
        Pt p = unitProj(w.pinLon, w.pinLat);
        std::string px = "mapX + " + f4(p.x) + "*mapW";
        std::string py = "mapY + " + f4(p.y) + "*mapH";
        std::string ccx = "mapX + " + f4(w.chipX) + "*mapW";
        std::string ccy = "mapY + " + f4(w.chipY) + "*mapH";
        std::string ay = ccy + (w.chipSide == 'b' ? " + chipH/2" : " - chipH/2");

        // Leader line (slate -> crimson when arrived -> aurora when focused)
        addL("{\"type\":\"line\",\"when\":\"mapOn\",\"x\":" + jEsc(ccx) + ",\"y\":" + jEsc(ay) + ",\"x2\":" + jEsc(px) + ",\"y2\":" + jEsc(py) + ",\"color\":\"#5E88B0/0.46\",\"thick\":0.0008,\"opacity\":\"vm\"}");
        addL("{\"type\":\"line\",\"when\":\"mapOn && w" + si + "_done\",\"x\":" + jEsc(ccx) + ",\"y\":" + jEsc(ay) + ",\"x2\":" + jEsc(px) + ",\"y2\":" + jEsc(py) + ",\"color\":\"#E03143/0.88\",\"thick\":0.0011,\"opacity\":\"vm\"}");
        addL("{\"type\":\"line\",\"when\":\"mapOn && focusW == " + si + "\",\"x\":" + jEsc(ccx) + ",\"y\":" + jEsc(ay) + ",\"x2\":" + jEsc(px) + ",\"y2\":" + jEsc(py) + ",\"color\":" + jEsc(AURORA) + ",\"thick\":0.0015,\"opacity\":\"vm\"}");

        // Pin dot (silver -> crimson when arrived -> pulsing gold radar ring when next!)
        addL("{\"type\":\"circle\",\"when\":\"mapOn\",\"x\":" + jEsc(px) + ",\"y\":" + jEsc(py) + ",\"r\":0.0036,\"color\":" + jEsc(ICE) + ",\"opacity\":\"vm*0.85\"}");
        addL("{\"type\":\"circle\",\"when\":\"mapOn && w" + si + "_done\",\"x\":" + jEsc(px) + ",\"y\":" + jEsc(py) + ",\"r\":0.0048,\"color\":" + jEsc(CRIMSON) + ",\"opacity\":\"vm\"}");
        addL("{\"type\":\"circle\",\"when\":\"mapOn && autoW == " + si + " && w" + si + "_done == 0\",\"x\":" + jEsc(px) + ",\"y\":" + jEsc(py) + ",\"r\":\"0.006 + 0.008*fract(t*0.85)\",\"thick\":0.0011,\"color\":" + jEsc(GOLD) + ",\"opacity\":\"vm*(1 - fract(t*0.85))\"}");

        // LIVE PRESENT DROP ON THIS COUNTRY!
        //   (1) Expanding golden-crimson burst ring the instant Santa rockets into stop i (sIdx == i && su < 0.45)!
        addL("{\"type\":\"circle\",\"when\":\"mapOn && santaFlying && sIdx == " + si + " && su < 0.45\",\"x\":" + jEsc(px) + ",\"y\":" + jEsc(py) + ",\"r\":\"0.005 + 0.026*(su/0.45)\",\"thick\":0.0015,\"color\":" + jEsc(GOLD) + ",\"opacity\":\"vm*(1 - su/0.45)\"}");
        //   (2) Glowing wrapped gift box falling right onto the country pin & staying delivered for the rest of the sweep (or permanently once Christmas arrives!)
        addL("{\"type\":\"image\",\"src\":\"art/gift_box.png\",\"when\":\"mapOn && (w" + si + "_done || (santaFlying && sIdx >= " + si + "))\",\"x\":" + jEsc(px) + ",\"y\":\"" + py + " - 0.016*(sIdx == " + si + ")*(1 - smoothstep(0, 0.25, su))\",\"h\":\"portrait ? 0.017 : 0.021\",\"opacity\":\"vm\"}");

        // Region chip pill around map perimeter
        addL("{\"type\":\"rect\",\"when\":\"mapOn\",\"x\":" + jEsc(ccx + " - chipW/2") + ",\"y\":" + jEsc(ccy + " - chipH/2") + ",\"w\":\"chipW\",\"h\":\"chipH\",\"radius\":\"chipH/2\",\"color\":\"#091426/0.94\",\"opacity\":\"vm\"}");
        addL("{\"type\":\"rect\",\"when\":\"mapOn\",\"x\":" + jEsc(ccx + " - chipW/2") + ",\"y\":" + jEsc(ccy + " - chipH/2") + ",\"w\":\"chipW\",\"h\":\"chipH\",\"radius\":\"chipH/2\",\"thick\":0.0009,\"color\":\"#6A9BC6/0.68\",\"opacity\":\"vm\"}");
        addL("{\"type\":\"rect\",\"when\":\"mapOn && w" + si + "_done\",\"x\":" + jEsc(ccx + " - chipW/2") + ",\"y\":" + jEsc(ccy + " - chipH/2") + ",\"w\":\"chipW\",\"h\":\"chipH\",\"radius\":\"chipH/2\",\"thick\":0.0013,\"color\":" + jEsc(CRIMSON) + ",\"opacity\":\"vm\"}");
        addL("{\"type\":\"rect\",\"when\":\"mapOn && autoW == " + si + " && w" + si + "_done == 0\",\"x\":" + jEsc(ccx + " - chipW/2") + ",\"y\":" + jEsc(ccy + " - chipH/2") + ",\"w\":\"chipW\",\"h\":\"chipH\",\"radius\":\"chipH/2\",\"thick\":0.0013,\"color\":" + jEsc(GOLD) + ",\"opacity\":\"vm*pulse\"}");
        addL("{\"type\":\"rect\",\"when\":\"mapOn && focusW == " + si + "\",\"x\":" + jEsc(ccx + " - chipW/2") + ",\"y\":" + jEsc(ccy + " - chipH/2") + ",\"w\":\"chipW\",\"h\":\"chipH\",\"radius\":\"chipH/2\",\"thick\":0.0018,\"color\":" + jEsc(AURORA) + ",\"opacity\":\"vm\"}");
        addL("{\"type\":\"text\",\"when\":\"mapOn\",\"x\":" + jEsc(ccx) + ",\"y\":" + jEsc(ccy + " + fs*0.35") + ",\"size\":\"fxs\",\"color\":" + jEsc(IVORY) + ",\"tracking\":0.05,\"maxw\":\"chipW*0.90\",\"opacity\":\"vm\",\"font\":\"monoMedium\",\"text\":" + jEsc(w.code + " · {w" + si + "_clock}") + "}");
    }

    // ---- SANTA'S HIGH-SPEED SLEIGH & LUMINOUS 4-STAGE GOLDEN STARDUST COMET TRAIL ON THE WORLD MAP!
    // Drawn ON TOP of the map & pins so Santa clearly rockets at high speed across countries!
    for (int tr = 4; tr >= 1; --tr) {
        double lag = tr * 0.082;
        std::string suLag = "max(0, su - " + f4(lag) + ")";
        std::string seLag = "smoothstep(0, 1, " + suLag + ")";
        std::string tx = "mapX + mix(sAx, sBx, " + seLag + ")*mapW";
        std::string ty = "mapY + (mix(sAy, sBy, " + seLag + ") - 0.068*sin(" + seLag + "*pi))*mapH";
        double opScale = 0.96 * (1.0 - tr / 5.2);
        double rr = 0.0072 * (1.0 - tr / 6.0);
        addL("{\"type\":\"glow\",\"when\":\"mapOn && santaFlying && su > " + f4(lag) + "\",\"x\":" + jEsc(tx) + ",\"y\":" + jEsc(ty) + ",\"r\":" + f4(rr * 2.9) + ",\"color\":" + jEsc(tr % 2 == 0 ? AURORA : GOLD) + ",\"opacity\":\"vm*" + f4(opScale * 0.86) + "\"}");
        addL("{\"type\":\"circle\",\"when\":\"mapOn && santaFlying && su > " + f4(lag) + "\",\"x\":" + jEsc(tx) + ",\"y\":" + jEsc(ty) + ",\"r\":" + f4(rr * 0.62) + ",\"color\":\"#FFFDF2\",\"opacity\":\"vm*" + f4(opScale) + "\"}");
    }
    // High-speed luminous motion streak immediately behind Santa's runners
    {
        std::string seBack = "smoothstep(0, 1, max(0, su - 0.14))";
        addL("{\"type\":\"line\",\"when\":\"mapOn && santaFlying && su > 0.04\",\"x\":\"mapX + santaU*mapW\",\"y\":\"mapY + santaV*mapH\","
             "\"x2\":\"mapX + mix(sAx, sBx, " + seBack + ")*mapW\",\"y2\":\"mapY + (mix(sAy, sBy, " + seBack + ") - 0.068*sin(" + seBack + "*pi))*mapH\","
             "\"color\":\"#FFE498/0.75\",\"thick\":0.0020,\"opacity\":\"vm\"}");
    }
    // Santa's glowing magic aura + crisp Santa Sleigh & Reindeer icon tilting dynamically along the flight arc!
    addL("{\"type\":\"glow\",\"when\":\"mapOn\",\"x\":\"mapX + santaU*mapW\",\"y\":\"mapY + santaV*mapH\",\"r\":0.030,\"color\":" + jEsc(GOLD) + ",\"opacity\":\"vm*(0.46 + 0.14*sin(t*6))\"}");
    addL("{\"type\":\"image\",\"src\":\"art/santa_map.png\",\"when\":\"mapOn\",\"x\":\"mapX + santaU*mapW\",\"y\":\"mapY + santaV*mapH\",\"h\":\"portrait ? 0.028 : 0.040\",\"rotate\":\"santaRot\",\"pivot\":\"center\",\"opacity\":\"vm\"}");

    // ---- TELEMETRY INSPECTOR PANEL (below the map)
    addL("{\"type\":\"rect\",\"when\":\"mapOn\",\"x\":0.04,\"y\":\"ipY\",\"w\":0.92,\"h\":\"ipH\",\"radius\":0.010,\"color\":\"#091426/0.78\",\"opacity\":\"vm\"}");
    addL("{\"type\":\"rect\",\"when\":\"mapOn\",\"x\":0.04,\"y\":\"ipY\",\"w\":0.92,\"h\":\"ipH\",\"radius\":0.010,\"thick\":0.0012,\"color\":\"#6CE8D5/0.46\",\"opacity\":\"vm\"}");
    addL("{\"type\":\"rect\",\"when\":\"mapOn\",\"x\":0.04,\"y\":\"ipY\",\"w\":0.0035,\"h\":\"ipH\",\"radius\":0.002,\"color\":" + jEsc(GOLD) + ",\"opacity\":\"vm\"}");
    addL("{\"type\":\"text\",\"when\":\"mapOn\",\"x\":0.058,\"y\":\"ipY + (portrait ? 0.024 : 0.030)\",\"size\":\"fs\",\"align\":\"left\",\"color\":" + jEsc(AURORA) + ",\"tracking\":0.20,\"maxw\":\"portrait ? 0.62 : 0.52\",\"opacity\":\"vm\",\"font\":\"monoMedium\",\"text\":" +
         perWaveText([](int i, const Wave& w, const std::string& k) {
             return "{\"when\":\"" + k + " == " + std::to_string(i) + "\",\"text\":\"ZONE " + std::to_string(i) + " OF 14  ·  " + w.tzName + "  ·  " + utcText(w.utc) + "\"}";
         }) + "}");
    addL("{\"type\":\"text\",\"when\":\"mapOn\",\"font\":\"medium\",\"x\":0.058,\"y\":\"ipY + (portrait ? 0.056 : 0.072)\",\"size\":\"portrait ? 0.020 : 0.028\",\"align\":\"left\",\"color\":" + jEsc(IVORY) + ",\"maxw\":\"portrait ? 0.62 : 0.52\",\"opacity\":\"vm\",\"text\":" +
         perWaveText([](int i, const Wave& w, const std::string& k) {
             return "{\"when\":\"" + k + " == " + std::to_string(i) + "\",\"text\":" + jEsc(w.fullName) + "}";
         }) + "}");
    addL("{\"type\":\"text\",\"when\":\"mapOn\",\"x\":0.058,\"y\":\"ipY + (portrait ? 0.078 : 0.102)\",\"size\":\"fm\",\"align\":\"left\",\"color\":" + jEsc(CHAMP) + ",\"tracking\":0.05,\"maxw\":\"portrait ? 0.62 : 0.52\",\"opacity\":\"vm\",\"font\":\"monoMedium\",\"text\":" +
         perWaveText([](int i, const Wave& w, const std::string& k) {
             return "{\"when\":\"" + k + " == " + std::to_string(i) + "\",\"text\":" + jEsc(w.cities) + "}";
         }) + "}");
    // Portrait arrival readout inside inspector (shows HHh MMm when < 1 day left!)
    {
        std::string pEta = "[";
        for (int i = 1; i <= N; ++i) {
            std::string si = std::to_string(i);
            if (i > 1) pEta += ", ";
            pEta += "{\"when\":\"focusW == " + si + " && w" + si + "_days > 0\",\"text\":\"{w" + si + "_dow} {w" + si + "_short} · {w" + si + "_clock} · IN {w" + si + "_days}D {w" + si + "_hrs:2}H\"}, ";
            pEta += "{\"when\":\"focusW == " + si + "\",\"text\":\"{w" + si + "_dow} {w" + si + "_short} · {w" + si + "_clock} · IN {w" + si + "_hrs:2}H {w" + si + "_min:2}M\"}";
        }
        pEta += "]";
        addL("{\"type\":\"text\",\"when\":\"mapOn && portrait && fdone == 0\",\"x\":0.058,\"y\":\"ipY + 0.098\",\"size\":\"fs\",\"align\":\"left\",\"color\":" + jEsc(GOLD) + ",\"tracking\":0.09,\"maxw\":0.62,\"opacity\":\"vm\",\"upper\":true,\"font\":\"monoMedium\",\"text\":" + pEta + "}");
    }
    addL("{\"type\":\"text\",\"when\":\"mapOn && portrait && fdone\",\"x\":0.058,\"y\":\"ipY + 0.098\",\"size\":\"fs\",\"align\":\"left\",\"color\":" + jEsc(CRIMSON) + ",\"tracking\":0.09,\"maxw\":0.62,\"opacity\":\"vm\",\"upper\":true,\"font\":\"monoMedium\",\"text\":" +
         perWaveText([](int i, const Wave&, const std::string& k) {
             std::string si = std::to_string(i);
             return "{\"when\":\"" + k + " == " + si + "\",\"text\":\"CHRISTMAS ARRIVED · {w" + si + "_dow} {w" + si + "_clock}\"}";
         }) + "}");

    // Landscape right side of inspector panel: exact arrival countdown & local clock time!
    {
        std::string etaW = "[";
        for (int i = 1; i <= N; ++i) {
            std::string si = std::to_string(i);
            if (i > 1) etaW += ", ";
            etaW += "{\"when\":\"focusW == " + si + " && w" + si + "_days > 0\",\"text\":\"CHRISTMAS IN {w" + si + "_days}D {w" + si + "_hrs:2}H {w" + si + "_min:2}M\"}, ";
            etaW += "{\"when\":\"focusW == " + si + "\",\"text\":\"CHRISTMAS IN {w" + si + "_hrs:2}H {w" + si + "_min:2}M {w" + si + "_sec:2}S\"}";
        }
        etaW += "]";
        addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait && fdone == 0\",\"x\":0.848,\"y\":\"ipY + 0.030\",\"size\":\"fm\",\"align\":\"right\",\"color\":" + jEsc(ICE) + ",\"tracking\":0.12,\"maxw\":0.28,\"opacity\":\"vm\",\"font\":\"monoMedium\",\"text\":" + etaW + "}");

        std::string agoW = "[";
        for (int i = 1; i <= N; ++i) {
            std::string si = std::to_string(i);
            if (i > 1) agoW += ", ";
            agoW += "{\"when\":\"focusW == " + si + " && w" + si + "_days > 0\",\"text\":\"CHRISTMAS FOR {w" + si + "_days}D {w" + si + "_hrs}H\"}, ";
            agoW += "{\"when\":\"focusW == " + si + "\",\"text\":\"CHRISTMAS FOR {w" + si + "_hrs}H {w" + si + "_min:2}M\"}";
        }
        agoW += "]";
        addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait && fdone\",\"x\":0.848,\"y\":\"ipY + 0.030\",\"size\":\"fm\",\"align\":\"right\",\"color\":" + jEsc(CRIMSON) + ",\"tracking\":0.12,\"maxw\":0.28,\"opacity\":\"vm\",\"font\":\"monoMedium\",\"text\":" + agoW + "}");

        addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait\",\"font\":\"medium\",\"x\":0.848,\"y\":\"ipY + 0.073\",\"size\":0.027,\"align\":\"right\",\"color\":" + jEsc(GOLD) + ",\"maxw\":0.30,\"opacity\":\"vm\",\"upper\":true,\"text\":" +
             perWaveText([](int i, const Wave&, const std::string& k) {
                 std::string si = std::to_string(i);
                 return "{\"when\":\"" + k + " == " + si + "\",\"text\":\"{w" + si + "_dow} {w" + si + "_short}  ·  {w" + si + "_clock}\"}";
             }) + "}");
        addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait\",\"x\":0.848,\"y\":\"ipY + 0.102\",\"size\":\"fm\",\"align\":\"right\",\"color\":" + jEsc(CHAMP) + ",\"tracking\":0.05,\"maxw\":0.30,\"opacity\":\"vm\",\"font\":\"monoMedium\",\"text\":\"Region local:  25 Dec  ·  12:00 AM\"}");
    }
    // Status badge + < > stepper buttons
    for (auto& st : std::vector<std::tuple<std::string, std::string, std::string>>{
            {"fnext", "NEXT UP", GOLD}, {"fdone", "ARRIVED", CRIMSON}, {"(1 - fnext)*(1 - fdone)", "AWAITING", ICE}}) {
        addL("{\"type\":\"rect\",\"when\":\"mapOn && !portrait && " + std::get<0>(st) + "\",\"x\":\"0.945 - 2.7*arrD - 0.034\",\"y\":\"ipY + 0.012\",\"w\":0.068,\"h\":0.022,\"radius\":0.011,\"thick\":0.0011,\"color\":" + jEsc(std::get<2>(st)) + ",\"opacity\":\"vm\"}");
        addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait && " + std::get<0>(st) + "\",\"x\":\"0.945 - 2.7*arrD\",\"y\":\"ipY + 0.027\",\"size\":\"fxs\",\"color\":" + jEsc(std::get<2>(st)) + ",\"tracking\":0.15,\"opacity\":\"vm\",\"font\":\"monoMedium\",\"text\":" + jEsc(std::get<1>(st)) + "}");
    }
    for (auto& bt : std::vector<std::tuple<std::string, int, std::string, std::string>>{
            {"0.945 - 4.1*arrD", -1, "clamp(selW - 1, 1, 14)", "up"},
            {"0.945 - 1.3*arrD",  1, "clamp(selW + 1, 1, 14)", "down"}}) {
        std::string cxa = std::get<0>(bt), cya = "ipY + 0.0745";
        int dirn = std::get<1>(bt);
        addL("{\"type\":\"circle\",\"when\":\"mapOn\",\"x\":" + jEsc(cxa) + ",\"y\":" + jEsc(cya) + ",\"r\":0.0165,\"thick\":0.0012,\"color\":" + jEsc(AURORA) + ",\"opacity\":\"vm*0.85\"}");
        addL("{\"type\":\"line\",\"when\":\"mapOn\",\"x\":\"" + cxa + " + " + std::to_string(dirn) + "*0.0045*H/W\",\"y\":" + jEsc(cya) + ",\"x2\":\"" + cxa + " - " + std::to_string(dirn) + "*0.0045*H/W\",\"y2\":\"" + cya + " - 0.0075\",\"color\":" + jEsc(AURORA) + ",\"thick\":0.0014,\"opacity\":\"vm\"}");
        addL("{\"type\":\"line\",\"when\":\"mapOn\",\"x\":\"" + cxa + " + " + std::to_string(dirn) + "*0.0045*H/W\",\"y\":" + jEsc(cya) + ",\"x2\":\"" + cxa + " - " + std::to_string(dirn) + "*0.0045*H/W\",\"y2\":\"" + cya + " + 0.0075\",\"color\":" + jEsc(AURORA) + ",\"thick\":0.0014,\"opacity\":\"vm\"}");
        addL("{\"type\":\"button\",\"when\":\"mapOn\",\"x\":\"" + cxa + " - arrD\",\"y\":\"" + cya + " - 0.0165\",\"w\":\"2*arrD\",\"h\":0.033,\"radius\":0.0165,\"set\":\"sel\",\"to\":" + jEsc(std::get<2>(bt)) + ",\"key\":" + jEsc(std::get<3>(bt)) + ",\"color\":\"#6CE8D5/0.18\"}");
    }

    // ---- THE 14 INTERACTIVE REGION CARDS (2 rows x 7 cols in landscape, 7 rows x 2 cols in portrait!)
    for (int i = 1; i <= N; ++i) {
        const auto& w = WAVES[i - 1];
        std::string si = std::to_string(i);
        std::string cx = "cx" + si, cy = "cy" + si;
        std::string done = "w" + si + "_done";
        std::string nxtc = "autoW == " + si + " && w" + si + "_done == 0";
        std::string focc = "focusW == " + si;

        addL("{\"type\":\"rect\",\"when\":\"mapOn\",\"x\":" + jEsc(cx) + ",\"y\":" + jEsc(cy) + ",\"w\":\"cardW\",\"h\":\"cardH\",\"radius\":0.007,\"color\":\"#091426/0.76\",\"opacity\":\"vm\"}");
        addL("{\"type\":\"rect\",\"when\":\"mapOn && " + done + "\",\"x\":" + jEsc(cx) + ",\"y\":" + jEsc(cy) + ",\"w\":\"cardW\",\"h\":\"cardH\",\"radius\":0.007,\"color\":\"#D62839/0.22\",\"opacity\":\"vm\"}");
        addL("{\"type\":\"rect\",\"when\":\"mapOn\",\"x\":" + jEsc(cx) + ",\"y\":" + jEsc(cy) + ",\"w\":\"cardW\",\"h\":\"cardH\",\"radius\":0.007,\"thick\":0.001,\"color\":\"#5E88B0/0.48\",\"opacity\":\"vm\"}");
        addL("{\"type\":\"rect\",\"when\":\"mapOn && " + done + "\",\"x\":" + jEsc(cx) + ",\"y\":" + jEsc(cy) + ",\"w\":\"cardW\",\"h\":\"cardH\",\"radius\":0.007,\"thick\":0.0013,\"color\":" + jEsc(CRIMSON) + ",\"opacity\":\"vm\"}");
        addL("{\"type\":\"rect\",\"when\":\"mapOn && " + nxtc + "\",\"x\":" + jEsc(cx) + ",\"y\":" + jEsc(cy) + ",\"w\":\"cardW\",\"h\":\"cardH\",\"radius\":0.007,\"thick\":0.0014,\"color\":" + jEsc(GOLD) + ",\"opacity\":\"vm*pulse\"}");
        addL("{\"type\":\"rect\",\"when\":\"mapOn && " + focc + "\",\"x\":" + jEsc(cx) + ",\"y\":" + jEsc(cy) + ",\"w\":\"cardW\",\"h\":\"cardH\",\"radius\":0.007,\"thick\":0.002,\"color\":" + jEsc(AURORA) + ",\"opacity\":\"vm\"}");
        addL("{\"type\":\"text\",\"when\":\"mapOn\",\"x\":\"" + cx + " + 0.009\",\"y\":\"" + cy + " + (portrait ? 0.031 : 0.026)\",\"size\":\"fm\",\"align\":\"left\",\"color\":" + jEsc(IVORY) + ",\"tracking\":0.09,\"maxw\":\"cardW*0.62\",\"opacity\":\"vm\",\"font\":\"monoMedium\",\"text\":" + jEsc(si + " · " + w.code) + "}");
        addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait && " + done + "\",\"x\":\"" + cx + " + cardW - 0.008\",\"y\":\"" + cy + " + 0.026\",\"size\":\"fxs\",\"align\":\"right\",\"color\":" + jEsc(CRIMSON) + ",\"tracking\":0.16,\"opacity\":\"vm\",\"font\":\"monoMedium\",\"text\":\"LIVE\"}");
        addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait && " + nxtc + "\",\"x\":\"" + cx + " + cardW - 0.008\",\"y\":\"" + cy + " + 0.026\",\"size\":\"fxs\",\"align\":\"right\",\"color\":" + jEsc(GOLD) + ",\"tracking\":0.16,\"opacity\":\"vm*(0.6 + 0.4*pulse)\",\"font\":\"monoMedium\",\"text\":\"NEXT\"}");
        addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait\",\"x\":\"" + cx + " + 0.009\",\"y\":\"" + cy + " + 0.056\",\"size\":\"fm*1.16\",\"align\":\"left\",\"color\":" + jEsc(GOLD) + ",\"tracking\":0.05,\"opacity\":\"vm\",\"font\":\"monoMedium\",\"text\":\"{w" + si + "_clock}\"}");
        addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait\",\"x\":\"" + cx + " + 0.009\",\"y\":\"" + cy + " + 0.077\",\"size\":\"fxs\",\"align\":\"left\",\"color\":" + jEsc(MIST) + ",\"tracking\":0.08,\"maxw\":\"cardW*0.90\",\"opacity\":\"vm\",\"upper\":true,\"font\":\"monoMedium\",\"text\":\"{w" + si + "_dow} {w" + si + "_short} · " + utcText(w.utc) + "\"}");
        addL("{\"type\":\"text\",\"when\":\"mapOn && portrait\",\"x\":\"" + cx + " + cardW - 0.009\",\"y\":\"" + cy + " + 0.031\",\"size\":\"fs\",\"align\":\"right\",\"color\":" + jEsc(GOLD) + ",\"tracking\":0.07,\"maxw\":\"cardW*0.5\",\"opacity\":\"vm\",\"upper\":true,\"font\":\"monoMedium\",\"text\":\"{w" + si + "_clock} · {w" + si + "_short}\"}");
        addL("{\"type\":\"button\",\"when\":\"mapOn\",\"x\":" + jEsc(cx) + ",\"y\":" + jEsc(cy) + ",\"w\":\"cardW\",\"h\":\"cardH\",\"radius\":0.007,\"set\":\"sel\",\"to\":\"sel == " + si + " ? 0 : " + si + "\",\"hover\":\"hov\",\"hoverTo\":" + si + ",\"color\":\"#FFFFFF/0.07\"}");
    }

    // ---- LEFT & RIGHT MAP SIDEBARS (landscape): Legend, High-Speed Santa Flight Toggle & Live Telemetry!
    // Left sidebar: Color Legend + Santa Flight Mode Toggle Button!
    addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait\",\"x\":0.056,\"y\":\"mpY + 0.034\",\"size\":\"fs\",\"align\":\"left\",\"color\":" + jEsc(GOLD) + ",\"tracking\":0.24,\"opacity\":\"vm\",\"font\":\"monoMedium\",\"text\":\"ARRIVAL KEY\"}");
    std::vector<std::pair<std::string, std::string>> leg = {{CRIMSON, "CHRISTMAS LIVE"}, {GOLD, "NEXT ZONE"}, {ICE, "AWAITING"}, {AURORA, "INSPECTED"}};
    for (size_t k = 0; k < leg.size(); ++k) {
        std::string yy = "mpY + " + f4(0.072 + 0.027 * k);
        addL("{\"type\":\"circle\",\"when\":\"mapOn && !portrait\",\"x\":0.062,\"y\":" + jEsc(yy) + ",\"r\":0.0046,\"color\":" + jEsc(leg[k].first) + ",\"opacity\":\"vm\"}");
        addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait\",\"x\":0.072,\"y\":\"" + yy + " + fs*0.35\",\"size\":\"fxs\",\"align\":\"left\",\"color\":" + jEsc(IVORY) + ",\"tracking\":0.13,\"maxw\":0.095,\"opacity\":\"vm*0.92\",\"font\":\"monoMedium\",\"text\":" + jEsc(leg[k].second) + "}");
    }
    {
        std::string yy = "mpY + " + f4(0.072 + 0.027 * 4);
        addL("{\"type\":\"line\",\"when\":\"mapOn && !portrait\",\"x\":0.062,\"y\":\"" + yy + " - 0.008\",\"x2\":0.062,\"y2\":\"" + yy + " + 0.008\",\"color\":" + jEsc(GOLD) + ",\"thick\":0.0016,\"opacity\":\"vm\"}");
        addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait\",\"x\":0.072,\"y\":\"" + yy + " + fs*0.35\",\"size\":\"fxs\",\"align\":\"left\",\"color\":" + jEsc(IVORY) + ",\"tracking\":0.13,\"maxw\":0.095,\"opacity\":\"vm*0.92\",\"font\":\"monoMedium\",\"text\":\"MIDNIGHT LINE\"}");
    }
    // Clickable SANTA FLIGHT TOGGLE PILL in left sidebar (switch between High-Speed Global Tour & Pure Live Arrival!)
    addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait\",\"x\":0.056,\"y\":\"mpY + 0.232\",\"size\":\"fxs\",\"align\":\"left\",\"color\":" + jEsc(AURORA) + ",\"tracking\":0.20,\"opacity\":\"vm\",\"font\":\"monoMedium\",\"text\":\"SANTA RADAR\"}");
    addL("{\"type\":\"rect\",\"when\":\"mapOn && !portrait\",\"x\":0.056,\"y\":\"mpY + 0.244\",\"w\":0.108,\"h\":0.030,\"radius\":0.015,\"color\":\"#0F233D/0.92\",\"opacity\":\"vm\"}");
    addL("{\"type\":\"rect\",\"when\":\"mapOn && !portrait && sim\",\"x\":0.056,\"y\":\"mpY + 0.244\",\"w\":0.108,\"h\":0.030,\"radius\":0.015,\"color\":\"#D62839/0.86\",\"opacity\":\"vm\"}");
    addL("{\"type\":\"rect\",\"when\":\"mapOn && !portrait\",\"x\":0.056,\"y\":\"mpY + 0.244\",\"w\":0.108,\"h\":0.030,\"radius\":0.015,\"thick\":0.0012,\"color\":" + jEsc(GOLD) + ",\"opacity\":\"vm*0.88\"}");
    addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait\",\"x\":0.110,\"y\":\"mpY + 0.263\",\"size\":\"fxs\",\"color\":" + jEsc(IVORY) + ",\"tracking\":0.12,\"maxw\":0.098,\"opacity\":\"vm\",\"font\":\"monoMedium\",\"text\":[{\"when\":\"sim\",\"text\":\"FLIGHT: HIGH-SPEED\"},{\"text\":\"FLIGHT: LIVE ONLY\"}]}");
    addL("{\"type\":\"button\",\"when\":\"mapOn && !portrait\",\"x\":0.056,\"y\":\"mpY + 0.244\",\"w\":0.108,\"h\":0.030,\"radius\":0.015,\"set\":\"sim\",\"to\":\"1 - sim\",\"color\":\"#FFFFFF/0.12\"}");

    // Keyboard & hover hints at bottom of left sidebar
    std::vector<std::string> hints = {"HOVER TO INSPECT · CLICK PIN", "UP/DOWN STEP · TAB RETURN"};
    for (size_t k = 0; k < hints.size(); ++k) {
        addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait\",\"x\":0.056,\"y\":\"mpY + mpH - " + f4(0.056 - 0.022 * k) + "\",\"size\":\"fxs\",\"align\":\"left\",\"color\":" + jEsc(MIST) + ",\"tracking\":0.07,\"maxw\":0.114,\"opacity\":\"vm*0.86\",\"font\":\"monoMedium\",\"text\":" + jEsc(hints[k]) + "}");
    }

    // Right sidebar: Zones Celebrating, Santa Live Speed & Current Drop Target!
    addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait\",\"x\":0.946,\"y\":\"mpY + 0.034\",\"size\":\"fs\",\"align\":\"right\",\"color\":" + jEsc(GOLD) + ",\"tracking\":0.24,\"opacity\":\"vm\",\"font\":\"monoMedium\",\"text\":\"IN CHRISTMAS\"}");
    addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait\",\"font\":\"display\",\"x\":0.946,\"y\":\"mpY + 0.112\",\"size\":0.068,\"align\":\"right\",\"color\":\"#FFF8E6\",\"color2\":" + jEsc(GOLD2) + ",\"maxw\":0.112,\"neon\":" + jEsc(GOLD) + ",\"neonStrength\":\"vm*0.65\",\"opacity\":\"vm\",\"text\":\"{doneN}/14\"}");
    addL("{\"type\":\"rect\",\"when\":\"mapOn && !portrait\",\"x\":0.834,\"y\":\"mpY + 0.128\",\"w\":0.112,\"h\":0.007,\"radius\":0.0035,\"color\":\"#FFFFFF/0.14\",\"opacity\":\"vm\"}");
    addL("{\"type\":\"rect\",\"when\":\"mapOn && !portrait && doneN > 0\",\"x\":0.834,\"y\":\"mpY + 0.128\",\"w\":\"0.112*doneN/14\",\"h\":0.007,\"radius\":0.0035,\"color\":" + jEsc(CRIMSON) + ",\"opacity\":\"vm\"}");

    // Live Santa Telemetry readout (High-Speed Next Drop Target + Speed!)
    addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait\",\"x\":0.946,\"y\":\"mpY + 0.172\",\"size\":\"fxs\",\"align\":\"right\",\"color\":" + jEsc(AURORA) + ",\"tracking\":0.22,\"opacity\":\"vm\",\"font\":\"monoMedium\",\"text\":[{\"when\":\"santaFlying\",\"text\":\"EN ROUTE TO\"},{\"text\":\"SANTA STATUS\"}]}");
    {
        std::string sTgt = "[{\"when\":\"santaFlying == 0 && doneN == 14\",\"text\":\"MISSION COMPLETE\"},"
                           "{\"when\":\"santaFlying == 0\",\"text\":\"NORTH POLE BASE\"}";
        for (int i = 0; i < N; ++i) {
            sTgt += ",{\"when\":\"sIdx == " + std::to_string(i) + "\",\"text\":" + jEsc(WAVES[i].shortName) + "}";
        }
        sTgt += ",{\"text\":\"NORTH POLE\"}]";
        addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait\",\"font\":\"medium\",\"x\":0.946,\"y\":\"mpY + 0.204\",\"size\":0.0195,\"align\":\"right\",\"color\":" + jEsc(IVORY) + ",\"maxw\":0.114,\"opacity\":\"vm\",\"text\":" + sTgt + "}");
    }
    addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait\",\"x\":0.946,\"y\":\"mpY + 0.229\",\"size\":\"fxs\",\"align\":\"right\",\"color\":" + jEsc(GOLD) + ",\"tracking\":0.10,\"maxw\":0.114,\"opacity\":\"vm\",\"font\":\"monoMedium\",\"text\":[{\"when\":\"santaFlying\",\"text\":\"{santaMach} KM/H · {sDrops}/14\"},{\"text\":\"AWAITING LAUNCH\"}]}");
    // Compact portrait flight toggle pill tucked cleanly in top-right of the inspector panel above < > (zero map overlap!)
    addL("{\"type\":\"rect\",\"when\":\"mapOn && portrait\",\"x\":0.735,\"y\":\"ipY + 0.013\",\"w\":0.205,\"h\":0.022,\"radius\":0.011,\"color\":\"#0F233D/0.92\",\"opacity\":\"vm\"}");
    addL("{\"type\":\"rect\",\"when\":\"mapOn && portrait && sim\",\"x\":0.735,\"y\":\"ipY + 0.013\",\"w\":0.205,\"h\":0.022,\"radius\":0.011,\"color\":\"#D62839/0.86\",\"opacity\":\"vm\"}");
    addL("{\"type\":\"rect\",\"when\":\"mapOn && portrait\",\"x\":0.735,\"y\":\"ipY + 0.013\",\"w\":0.205,\"h\":0.022,\"radius\":0.011,\"thick\":0.0010,\"color\":" + jEsc(GOLD) + ",\"opacity\":\"vm*0.85\"}");
    addL("{\"type\":\"text\",\"when\":\"mapOn && portrait\",\"x\":0.8375,\"y\":\"ipY + 0.0275\",\"size\":\"fxs\",\"color\":" + jEsc(IVORY) + ",\"tracking\":0.08,\"maxw\":0.19,\"opacity\":\"vm\",\"font\":\"monoMedium\",\"text\":[{\"when\":\"sim\",\"text\":\"SANTA: HIGH-SPEED\"},{\"text\":\"SANTA: LIVE ONLY\"}]}");
    addL("{\"type\":\"button\",\"when\":\"mapOn && portrait\",\"x\":0.735,\"y\":\"ipY + 0.013\",\"w\":0.205,\"h\":0.022,\"radius\":0.011,\"set\":\"sim\",\"to\":\"1 - sim\",\"color\":\"#FFFFFF/0.12\"}");

    // Next Christmas Arrival wave block in lower-right sidebar
    addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait\",\"x\":0.946,\"y\":\"mpY + 0.282\",\"size\":\"fxs\",\"align\":\"right\",\"color\":" + jEsc(AURORA) + ",\"tracking\":0.22,\"opacity\":\"vm\",\"font\":\"monoMedium\",\"text\":\"NEXT CHRISTMAS\"}");
    {
        std::string nxtCode = "[{\"when\":\"doneN == 14\",\"text\":\"ALL 14 LIVE\"}";
        std::string nxtClk  = "[{\"when\":\"doneN == 14\",\"text\":\"MERRY CHRISTMAS\"}";
        std::string nxtEta  = "[{\"when\":\"doneN == 14\",\"text\":\"WORLDWIDE\"}";
        for (int i = 1; i <= N; ++i) {
            std::string si = std::to_string(i);
            nxtCode += ",{\"when\":\"autoW == " + si + "\",\"text\":" + jEsc(WAVES[i - 1].code) + "}";
            nxtClk  += ",{\"when\":\"autoW == " + si + "\",\"text\":\"{w" + si + "_dow} {w" + si + "_clock}\"}";
            nxtEta  += ",{\"when\":\"autoW == " + si + " && w" + si + "_days > 0\",\"text\":\"IN {w" + si + "_days}D {w" + si + "_hrs:2}H\"}";
            nxtEta  += ",{\"when\":\"autoW == " + si + "\",\"text\":\"IN {w" + si + "_hrs:2}H {w" + si + "_min:2}M\"}";
        }
        nxtCode += "]"; nxtClk += "]"; nxtEta += "]";
        addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait\",\"font\":\"medium\",\"x\":0.946,\"y\":\"mpY + 0.314\",\"size\":0.022,\"align\":\"right\",\"color\":" + jEsc(IVORY) + ",\"maxw\":0.112,\"opacity\":\"vm\",\"text\":" + nxtCode + "}");
        addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait\",\"x\":0.946,\"y\":\"mpY + 0.340\",\"size\":\"fxs\",\"align\":\"right\",\"color\":" + jEsc(CHAMP) + ",\"tracking\":0.08,\"maxw\":0.112,\"opacity\":\"vm\",\"upper\":true,\"font\":\"monoMedium\",\"text\":" + nxtClk + "}");
        addL("{\"type\":\"text\",\"when\":\"mapOn && !portrait\",\"x\":0.946,\"y\":\"mpY + 0.362\",\"size\":\"fxs\",\"align\":\"right\",\"color\":" + jEsc(GOLD) + ",\"tracking\":0.09,\"maxw\":0.112,\"opacity\":\"vm\",\"font\":\"monoMedium\",\"text\":" + nxtEta + "}");
    }

    // Map footer
    addL("{\"type\":\"text\",\"when\":\"mapOn\",\"x\":0.5,\"y\":\"portrait ? 0.985 : 0.978\",\"size\":\"portrait ? 0.0095 : 0.0155\",\"maxw\":0.92,\"tracking\":0.20,\"color\":" + jEsc(CHAMP) + ",\"opacity\":\"vm*0.86\",\"upper\":true,\"font\":\"monoMedium\",\"text\":\"25 DECEMBER  ·  CHRISTMAS ARRIVES AROUND THE WORLD AT LOCAL MIDNIGHT  ·  ALL TIMES IN {utc}\"}");

    // ---- 6. Build vars vector & check limits
    std::vector<std::string> doneTerms, frToTerms, frFromTerms, lastPastTerms, fdoneTerms;
    for (int i = 1; i <= N; ++i) doneTerms.push_back("w" + std::to_string(i) + "_done");
    for (int i = 0; i <= N; ++i) frToTerms.push_back(f4(FR[i]));
    frFromTerms.push_back(f4(FR[0]));
    for (int i = 0; i < N; ++i) frFromTerms.push_back(f4(FR[i]));
    lastPastTerms.push_back("99999");
    for (int i = 1; i <= N; ++i) lastPastTerms.push_back("w" + std::to_string(i) + "_past");

    std::string wDoneSum;
    for (int i = 0; i < N; ++i) { if (i) wDoneSum += " + "; wDoneSum += doneTerms[i]; }
    std::string fdoneExpr;
    for (int i = 1; i <= N; ++i) { if (i > 1) fdoneExpr += " + "; fdoneExpr += "(focusW == " + std::to_string(i) + ")*w" + std::to_string(i) + "_done"; }

    // Santa high-speed route coordinate selectors (sum of indicators -> nesting depth 2!)
    std::vector<std::string> rAx, rAy, rBx, rBy;
    for (int k = 0; k < N + 1; ++k) {
        rAx.push_back(f4(route[k].x));     rAy.push_back(f4(route[k].y));
        rBx.push_back(f4(route[k + 1].x)); rBy.push_back(f4(route[k + 1].y));
    }

    struct VarDef { std::string k, e, note; };
    std::vector<VarDef> vars = {
        {"pf",         "portrait ? 0.62 : 1",                                       "foreground pines scale"},
        {"horizon",    "portrait ? 0.82 : 0.815",                                   "where the frozen lake meets the alpine valley"},
        {"top",        "portrait ? 0.068 : 0",                                      "extra top clearance in portrait"},
        {"isXmasDay",  "xmas_done && !xmasEnd_done",                                "1 on 25 December (Christmas Day)"},
        {"afterXmas",  "xmasEnd_done",                                              "1 from 26 December onward"},
        {"moonR",      "portrait ? min(0.036, 0.078*W/H) : 0.041",                  "solstice moon radius"},
        {"moonX",      "portrait ? 0.885 : 0.728",                                  "moon horizontal position (clear of cards & keepsakes)"},
        {"moonY",      "portrait ? 0.162 : 0.136",                                  "moon vertical position"},
        {"starProg",   "xmas_done ? 1 : clamp((30 - xmas_daysf) / 30, 0, 1)",       "North Star progressive brightness 0..1 across season"},
        {"starX",      "portrait ? 0.105 : 0.296",                                  "North Star horizontal position (clear of cards, pill & keepsakes)"},
        {"starY",      "portrait ? 0.174 : 0.180",                                  "North Star vertical position"},
        {"starH",      "(portrait ? 0.048 : 0.066) + (portrait ? 0.070 : 0.145)*starProg + (portrait ? 0.016 : 0.026)*isXmasDay", "North Star growing height"},
        {"ornY",       "portrait ? 0.194 : 0.112",                                  "Advent Christmas keepsakes garland vertical height"},
        {"ornSz",      "portrait ? 0.036 : 0.044",                                  "keepsake ornament sprite height"},
        {"ornGap",     "portrait ? 0.054 : 0.0278",                                 "horizontal spacing between the 12 Christmas keepsakes"},
        {"ornSpan",    "12.185 * ornGap",                                           "garland width aligning 12 clasps to ornament hangers"},
        {"deco1",      "xmas_done ? 1 : smoothstep(28, 17, xmas_daysf)",            "Stage 1 decorations: golden fairy lights & bridge swags"},
        {"deco2",      "xmas_done ? 1 : smoothstep(20, 10, xmas_daysf)",            "Stage 2 decorations: market stalls, snowman & garlands"},
        {"deco3",      "xmas_done ? 1 : smoothstep(13, 3.5, xmas_daysf)",           "Stage 3 decorations: gift piles, icicles & tree baubles"},
        {"deco4",      "xmas_done ? 1 : 0.72*smoothstep(5.0, 0, xmas_daysf)",       "Stage 4 finale: colourful village rising on Eve & bursting 100% on Christmas Day"},
        {"pineD1",     "xmas_done ? 1 : smoothstep(24, 12, xmas_daysf)",            "foreground pines Stage 1: warm champagne lights & garland"},
        {"pineD2",     "xmas_done ? 1 : smoothstep(14, 1.0, xmas_daysf)",           "foreground pines Stage 2: colourful baubles, bows & topper"},
        {"warmProg",   "xmas_done ? 1 : smoothstep(25, 0, xmas_daysf)",             "sky colour shift: cold arctic blue -> bright luminous festive night"},
        {"crystSnow",  "xmas_done ? 1 : smoothstep(20, 2, xmas_daysf)",             "snow transformation: powder dots -> sparkling 6-fold crystal snowflakes"},
        {"iceProg",    "xmas_done ? 1 : smoothstep(22, 6, xmas_daysf)",             "fjord freezing into solid crystalline ice skating pond"},
        {"ppl1",       "xmas_done ? 1 : smoothstep(24, 14, xmas_daysf)",            "Stage 1 villagers: hanging lights, carrying pine tree, bridge stroll"},
        {"ppl2",       "xmas_done ? 1 : smoothstep(16, 6, xmas_daysf)",             "Stage 2 villagers: market vendors/shoppers, carolers, gift bearers"},
        {"ppl3",       "xmas_done ? 1 : smoothstep(7, 0, xmas_daysf)",              "Stage 3 finale crowds: bustling happy families & skaters across village"},
        {"numCap",     "portrait ? 0.190 : 0.238",                                  "hero countdown number height"},
        {"numY",       "(portrait ? 0.195 : 0.184) + top + numCap + 0.008",         "hero number baseline"},
        {"hmsCap",     "min(0.068, 0.092*W/H)",                                     "HH:MM:SS clock height"},
        {"hmsY",       "numY + 0.116 + hmsCap + 0.012",                             "HH:MM:SS baseline (leaves clean corridor for sleigh banner!)"},
        {"advLit",     "xmas_done ? 12 : clamp(floor((24 - xmas_daysf) / 2), 0, 12)", "Advent stars lit (1 every 2 days Dec 1-24)"},
        {"nextStar",   "(xmas_done == 0 && xmas_daysf < 24 && advLit < 12) ? 1 : 0", "1 while next Advent star is filling"},
        {"starFrac",   "fract(max(0, 24 - xmas_daysf) / 2)",                        "fill fraction of the current 48h star"},
        {"vm",         "view ? smoothstep(0, 0.5, view_t) : 1 - smoothstep(0, 0.5, view_t)", "0 countdown .. 1 Santa map crossfade"},
        {"cdA",        "1 - vm",                                                    "countdown view opacity"},
        {"mapOn",      "vm > 0.01",                                                 "1 while Santa map is visible"},
        {"cdOn",       "vm < 0.99",                                                 "1 while countdown view is visible"},
        {"doneN",      wDoneSum,                                                    "time zones already celebrating Christmas"},
        {"frTo",       selSum("doneN", frToTerms, 0),                               "westward edge of arrived Christmas zones"},
        {"frFrom",     selSum("doneN", frFromTerms, 0),                             "previous edge before latest wave"},
        {"lastPast",   selSum("doneN", lastPastTerms, 0),                           "seconds since latest zone entered Christmas"},
        {"frX",        "frFrom + (frTo - frFrom) * smoothstep(0, 4, lastPast)",     "smoothly gliding Christmas arrival frontier"},
        {"autoW",      "min(14, doneN + 1)",                                        "next time zone to reach Christmas midnight"},
        {"selW",       "sel > 0 ? sel : autoW",                                     "pinned zone or auto-following next zone"},
        {"focusW",     "hov > 0 ? hov : selW",                                      "zone shown in inspector panel"},
        {"pulse",      "0.62 + 0.38*sin(t*3.2)",                                    "gentle beacon pulse"},
        // Map frame & coordinates
        {"mapW",       "portrait ? 0.86 : min(0.68, 0.39*2.9*H/W)",                 "world map width (aspect 2.9)"},
        {"mapH",       "mapW * W / (2.9 * H)",                                      "world map height"},
        {"mapX",       "0.5 - mapW/2",                                              ""},
        {"mapY",       "portrait ? 0.205 : 0.180",                                  ""},
        {"arrD",       "0.0165 * H / W",                                            "stepper arrow button radius in width units"},
        {"chipW",      "0.116 * mapW",                                              "region chip pill width"},
        {"chipH",      "portrait ? 0.016 : 0.025",                                  "region chip pill height"},
        {"midX",       "mod(0.5 - mod(hour - tzHours, 24) / 24, 1)",                "live global midnight line sweeping west"},
        {"youX",       "mod(0.5 + tzHours / 24, 1)",                                "your clock's longitude on the map"},
        // High-speed Santa flight engine (15 country hops, 2.2s/hop = 33s global tour; locks to live wave when sim=0)
        {"santaFlying","sim || (doneN > 0 && doneN < 14)",                          "1 while Santa is flying high-speed across the map"},
        {"spRaw",      "mod(t / 2.2, 15)",                                          "continuous hop index 0..15 across the globe"},
        {"sIdx",       "sim ? floor(spRaw) : (doneN > 0 && doneN < 14 ? doneN : 0)","current flight leg (0..14)"},
        {"su",         "sim ? fract(spRaw) : (doneN > 0 && doneN < 14 ? fract(t / 2.2) : 0)", "progress 0..1 along current leg"},
        {"se",         "smoothstep(0, 1, su)",                                      "eased flight progress"},
        {"sAx",        selSum("sIdx", rAx, 0),                                      "current leg start X"},
        {"sAy",        selSum("sIdx", rAy, 0),                                      "current leg start Y"},
        {"sBx",        selSum("sIdx", rBx, 0),                                      "current leg end X"},
        {"sBy",        selSum("sIdx", rBy, 0),                                      "current leg end Y"},
        {"santaU",     "santaFlying ? mix(sAx, sBx, se) : 0.568",                   "Santa sleigh map X (Rovaniemi/North Pole when docked)"},
        {"santaV",     "santaFlying ? (mix(sAy, sBy, se) - 0.068*sin(se*pi)) : 0.115", "Santa sleigh map Y with ballistic flight arc"},
        {"santaDy",    "(sBy - sAy) - 0.068*pi*cos(se*pi)",                         "instantaneous vertical flight slope"},
        {"santaRot",   "santaFlying ? clamp(santaDy * 24, -22, 22) : 0",            "dynamic sleigh pitch angle along arc"},
        {"santaMach",  "round(10800 + 2400*sin(se*pi) + 320*sin(t*4.7))",           "live Santa groundspeed in km/h"},
        {"sDrops",     "clamp(sIdx, 0, 14)",                                        "stops dropped during current sweep"},
        // Alpine panorama sizing
        {"aw",         "portrait ? 2.1 : max(1.04, 1.85*H/W)",                      "Alps panorama width"},
        {"vw",         "portrait ? 2.2 : max(1.04, 1.80*H/W)",                      "village panorama width"},
        {"vh",         "vw * W / (5.3333 * H)",                                     "village panorama height (3840x720 = 5.3333:1)"},
        {"vilB",       "horizon + 0.012",                                           "village snow shoreline baseline"},
        // Responsive typography & view pill
        {"fxs",        "min(0.0092, 0.0100*W/H)",                                   "smallest label size"},
        {"fs",         "min(0.0112, 0.0122*W/H)",                                   "small label size"},
        {"fm",         "min(0.0132, 0.0145*W/H)",                                   "medium label size"},
        {"pillW",      "portrait ? 0.74 : 0.258",                                   "top view switcher pill width"},
        {"pillX",      "0.5 - pillW/2",                                             ""},
        {"seg0",       "portrait ? 0.29 : 0.106",                                   ""},
        {"pillY",      "portrait ? 0.102 : 0.048",                                  ""},
        {"pillH",      "portrait ? 0.032 : 0.042",                                  ""},
        // Map view frames & 14 cards grid
        {"mpY",        "mapY - (portrait ? 0.030 : 0.052)",                         ""},
        {"mpH",        "mapH + (portrait ? 0.060 : 0.104)",                         ""},
        {"ipY",        "mpY + mpH + 0.012",                                         ""},
        {"ipH",        "portrait ? 0.105 : 0.118",                                  ""},
        {"cardCols",   "portrait ? 2 : 7",                                          ""},
        {"cardGX",     "portrait ? 0.010 : 0.0075",                                 ""},
        {"cardGY",     "portrait ? 0.006 : 0.008",                                  ""},
        {"cardW",      "(0.92 - (cardCols - 1)*cardGX) / cardCols",                 ""},
        {"cardH",      "portrait ? 0.052 : 0.086",                                  ""},
        {"cardX0",     "0.04",                                                      ""},
        {"cardY0",     "ipY + ipH + (portrait ? 0.010 : 0.012)",                    ""},
        {"fdone",      fdoneExpr,                                                   "1 if inspected zone is already in Christmas"},
        {"fnext",      "(focusW == autoW) * (1 - fdone)",                           "1 if inspected zone is next up"},
    };
    for (int i = 1; i <= N; ++i) {
        vars.push_back({"cx" + std::to_string(i), "cardX0 + mod(" + std::to_string(i - 1) + ", cardCols)*(cardW + cardGX)", ""});
        vars.push_back({"cy" + std::to_string(i), "cardY0 + floor(" + std::to_string(i - 1) + " / cardCols)*(cardH + cardGY)", ""});
    }
    for (const auto& v : vars) checkExpr(v.e);

    // ---- 7. Write theme.json cleanly!
    std::ofstream out(outPath, std::ios::binary);
    out <<
"// ============================================================================================================\n"
"//  CHRISTMAS · WINTER NOCTURNE  —  a Meridian theme pack\n"
"// ============================================================================================================\n"
"//  A luxury midnight Nordic-Alpine Christmas countdown & live global Santa World Tracker.\n"
"//  Two interactive views (click the top pill or press Tab / Space to switch):\n"
"//    1. COUNTDOWN:  12 Advent starlight nights, editorial gilded serif countdown, aurora borealis,\n"
"//                   3-layer parallax snowfall, moonlit Swiss Alps & village with animated hearths &\n"
"//                   Grand Town Square Christmas Tree, Santa's sleigh banner, and live mini-tracker.\n"
"//    2. SANTA MAP:  All 14 global Christmas arrival time zones (East -> West), live sweeping Local\n"
"//                   Midnight line, real-time country arrival lighting, AND high-speed Santa sleigh\n"
"//                   rocketing country-to-country dropping wrapped presents with golden stardust trails.\n"
"//\n"
"//  Yearly schedule: appears automatically 1 November through 10 January every year.\n"
"//  To keep it visible year-round, remove \"yearly\", \"starts\", \"expires\" and add a year to the dates.\n"
"// ============================================================================================================\n"
"{\n"
"  \"id\": \"christmas\",\n"
"  \"name\": \"Christmas · Winter Nocturne\",\n"
"  \"author\": \"Made for Meridian\",\n"
"  \"version\": 2,\n"
"  \"description\": \"Midnight alpine Christmas countdown with progressive village decorations, brightening North Star, 12 Christmas keepsake ornaments, aurora, snowfall, and a 14-zone Santa World Tracker map.\",\n"
"\n"
"  \"global\": true,\n"
"  \"yearly\": true,\n"
"  \"starts\": \"11-01\",\n"
"  \"expires\": \"01-10\",\n"
"\n"
"  \"base\": \"midnight\",\n"
"  \"palette\": {\n"
"    \"bgTop\":      \"#040B1C\",\n"
"    \"bgBottom\":   \"#132C44\",\n"
"    \"ink\":        \"#FAF4E8\",\n"
"    \"ink2\":       \"#DFCFAE\",\n"
"    \"ink3\":       \"#93B0CA\",\n"
"    \"line\":       \"#F6D78E38\",\n"
"    \"accent\":     \"#F6D78E\",\n"
"    \"accent2\":    \"#6CE8D5\",\n"
"    \"panel\":      \"#FFFFFF14\",\n"
"    \"plate\":      \"#091426\",\n"
"    \"starVis\":    0.85,\n"
"    \"skyTop\":     \"#040C1E\",\n"
"    \"skyHorizon\": \"#193A52\",\n"
"    \"neon\":       0.75,\n"
"    \"dark\":       true,\n"
"    \"neonColor\":  \"#F6D78E\"\n"
"  },\n"
"\n"
"  \"fonts\": {\n"
"    \"display\":     \"fonts/InstrumentSerif-Regular.ttf\",\n"
"    \"serif\":       \"fonts/InstrumentSerif-Regular.ttf\",\n"
"    \"serifItalic\": \"fonts/InstrumentSerif-Italic.ttf\",\n"
"    \"medium\":      \"fonts/Sora-Medium.ttf\",\n"
"    \"monoMedium\":  \"fonts/DMMono-Medium.ttf\"\n"
"  },\n"
"\n"
"  \"countdowns\": {\n"
"    \"xmas\":    \"12-25 00:00\",\n"
"    \"xmasEnd\": \"12-26 00:00\",\n";

    for (int i = 1; i <= N; ++i) {
        const auto& w = WAVES[i - 1];
        out << "    \"w" << i << "\": { \"at\": \"12-25 00:00\", \"utc\": " << f4(w.utc) << " }"
            << (i < N ? "," : " ") << "       // " << w.code << " (" << w.tzName << ", " << utcText(w.utc) << ")\n";
    }
    out << "  },\n\n"
           "  \"state\": { \"view\": 0, \"sel\": 0, \"sim\": 1 },\n"
           "  \"hover\": { \"hov\": 0 },\n\n"
           "  \"vars\": {\n";

    for (size_t i = 0; i < vars.size(); ++i) {
        out << "    " << jEsc(vars[i].k) << ": " << jEsc(vars[i].e) << (i + 1 < vars.size() ? "," : "");
        if (!vars[i].note.empty()) out << " // " << vars[i].note;
        out << "\n";
    }
    out << "  },\n\n";

    // Global backdrop (used only if user selects Christmas · Winter Nocturne as their global theme in Settings > Themes!)
    out <<
"  \"backdrop\": {\n"
"    \"fps\": 18,\n"
"    \"layers\": [\n"
"      {\"type\":\"gradient\",\"y0\":0,\"y1\":1,\"colors\":[\"#040B1C\",\"#091B34\",\"#143048\",\"#091426\"],\"at\":[0,0.42,0.78,1]},\n"
"      {\"type\":\"stars\",\"count\":90,\"seed\":12,\"y0\":0,\"y1\":0.72,\"colors\":[\"#FAF4E8\",\"#F6D78E\",\"#A8E6FF\"],\"opacity\":\"light*0.85\"},\n"
"      {\"type\":\"image\",\"src\":\"art/aurora_a.png\",\"x\":\"0.5 + 0.03*sin(t*0.08)\",\"y\":0.24,\"w\":1.12,\"h\":0.42,\"opacity\":\"light*(0.40 + 0.14*sin(t*0.18))\"},\n"
"      {\"type\":\"image\",\"src\":\"art/alps_far.png\",\"x\":0.5,\"y\":0.96,\"anchor\":\"bottom-center\",\"w\":\"max(1.04, 1.85*H/W)\",\"opacity\":\"0.62*light\"},\n"
"      {\"type\":\"image\",\"src\":\"art/snow_far.png\",\"x\":\"0.5 + 0.02*sin(t*0.2)\",\"y\":\"mod(t*0.020, 1)\",\"anchor\":\"top-center\",\"w\":1.12,\"h\":1.0,\"opacity\":\"0.55*light\"},\n"
"      {\"type\":\"image\",\"src\":\"art/snow_far.png\",\"x\":\"0.5 + 0.02*sin(t*0.2)\",\"y\":\"mod(t*0.020, 1) - 1\",\"anchor\":\"top-center\",\"w\":1.12,\"h\":1.0,\"opacity\":\"0.55*light\"},\n"
"      {\"type\":\"shade\",\"alpha\":\"0.44*gloom + 0.20*haze\",\"alpha2\":\"0.26*haze\"}\n"
"    ]\n"
"  },\n"
"  \"backdropLite\": {\n"
"    \"fps\": 12,\n"
"    \"layers\": [\n"
"      {\"type\":\"gradient\",\"y0\":0,\"y1\":1,\"colors\":[\"#040B1C\",\"#08172E\",\"#112A42\"],\"at\":[0,0.52,1]},\n"
"      {\"type\":\"stars\",\"count\":55,\"seed\":12,\"y0\":0,\"y1\":0.70,\"colors\":[\"#FAF4E8\",\"#F6D78E\"],\"opacity\":\"light*0.55\"},\n"
"      {\"type\":\"image\",\"src\":\"art/aurora_a.png\",\"x\":0.5,\"y\":0.22,\"w\":1.10,\"h\":0.38,\"opacity\":\"light*0.24\"},\n"
"      {\"type\":\"shade\",\"alpha\":\"0.44*gloom + 0.20*haze\",\"alpha2\":\"0.26*haze\"}\n"
"    ]\n"
"  },\n\n"
"  \"faces\": [\n"
"    {\n"
"      \"id\": \"christmas\",\n"
"      \"name\": \"Christmas\",\n"
"      \"fps\": 24,\n"
"      \"layers\": [\n";

    for (size_t i = 0; i < layers.size(); ++i) {
        out << layers[i] << (i + 1 < layers.size() ? "," : "") << "\n";
    }
    out << "      ]\n    }\n  ]\n}\n";
    out.close();

    std::printf("Wrote %s\n", outPath.c_str());
    std::printf("  vars=%zu (limit 200), layers=%zu (limit 700), maxExprLen=%d (limit 2000)\n",
                vars.size(), layers.size(), maxExprLen);
    return 0;
}
