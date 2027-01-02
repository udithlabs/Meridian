#include "locate.h"
#include "minijson.h"
#include <cmath>
#include <cstddef>
#include <cstdio>

#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#include <inspectable.h>
#include <asyncinfo.h>
#include <initguid.h>          // so the ids of the location service (declared in locationapi.h) get defined in this file
#include <locationapi.h>
#include "weather.h"
#endif

namespace locate {

namespace {

bool parseJson(const std::string& s, mj::Value& v) { std::string e; return mj::parse(s, v, e) && v.type == mj::Value::Object; }
std::string strOf(const mj::Value& v, const char* k) { const mj::Value* x = v.get(k); return x && x->type == mj::Value::String ? x->str : std::string(); }
bool numOf(const mj::Value& v, const char* k, double& out) { const mj::Value* x = v.get(k); if (!x || x->type != mj::Value::Number) return false; out = x->num; return true; }
bool validPos(double la, double lo) { return std::fabs(la) <= 90.0 && std::fabs(lo) <= 180.0 && !(la == 0.0 && lo == 0.0); }
// a two-letter code in capitals ("gb" -> "GB"); anything that is not two letters gives ""
std::string upper2(const std::string& s) {
    if (s.size() != 2) return std::string();
    std::string r;
    for (char c : s) { if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) return std::string(); r += (char)((c >= 'a' && c <= 'z') ? c - 32 : c); }
    return r;
}
std::string firstNonEmpty(const std::string& a, const std::string& b = "", const std::string& c = "", const std::string& d = "") {
    if (!a.empty()) return a;
    if (!b.empty()) return b;
    if (!c.empty()) return c;
    return d;
}

} // namespace

bool parseIpWho(const std::string& json, Found& out) {
    mj::Value v; if (!parseJson(json, v)) return false;
    const mj::Value* ok = v.get("success"); if (ok && ok->type == mj::Value::Bool && !ok->b) return false;
    double la, lo; if (!numOf(v, "latitude", la) || !numOf(v, "longitude", lo) || !validPos(la, lo)) return false;
    out.lat = la; out.lon = lo; out.name = firstNonEmpty(strOf(v, "city"), strOf(v, "region"), strOf(v, "country"));
    out.country = upper2(strOf(v, "country_code")); out.region = strOf(v, "region");
    return true;
}

bool parseIpApiCo(const std::string& json, Found& out) {
    mj::Value v; if (!parseJson(json, v)) return false;
    const mj::Value* er = v.get("error"); if (er && er->type == mj::Value::Bool && er->b) return false;
    double la, lo; if (!numOf(v, "latitude", la) || !numOf(v, "longitude", lo) || !validPos(la, lo)) return false;
    out.lat = la; out.lon = lo; out.name = firstNonEmpty(strOf(v, "city"), strOf(v, "region"), strOf(v, "country_name"));
    out.country = upper2(firstNonEmpty(strOf(v, "country_code"), strOf(v, "country"))); out.region = strOf(v, "region");
    return true;
}

bool parseFreeIp(const std::string& json, Found& out) {
    mj::Value v; if (!parseJson(json, v)) return false;
    double la, lo; if (!numOf(v, "latitude", la) || !numOf(v, "longitude", lo) || !validPos(la, lo)) return false;
    out.lat = la; out.lon = lo; out.name = firstNonEmpty(strOf(v, "cityName"), strOf(v, "regionName"), strOf(v, "countryName"));
    out.country = upper2(strOf(v, "countryCode")); out.region = strOf(v, "regionName");
    return true;
}

bool parseBigData(const std::string& json, std::string& name, std::string* country, std::string* region) {
    mj::Value v; if (!parseJson(json, v)) return false;
    name = firstNonEmpty(strOf(v, "city"), strOf(v, "locality"), strOf(v, "principalSubdivision"), strOf(v, "countryName"));
    if (country) *country = upper2(strOf(v, "countryCode"));
    if (region) *region = strOf(v, "principalSubdivision");
    return !name.empty();
}

bool parseNominatim(const std::string& json, std::string& name, std::string* country, std::string* region) {
    mj::Value v; if (!parseJson(json, v)) return false;
    const mj::Value* a = v.get("address");
    if (a && a->type == mj::Value::Object) {
        if (country) *country = upper2(strOf(*a, "country_code"));
        if (region) *region = firstNonEmpty(strOf(*a, "state"), strOf(*a, "region"), strOf(*a, "state_district"));
        name = firstNonEmpty(strOf(*a, "city"), strOf(*a, "town"), strOf(*a, "village"), strOf(*a, "hamlet"));
        if (name.empty()) name = firstNonEmpty(strOf(*a, "suburb"), strOf(*a, "county"), strOf(*a, "state_district"), strOf(*a, "state"));
    }
    if (name.empty()) name = strOf(v, "name");
    return !name.empty();
}

#ifdef _WIN32
namespace {

// Plain C-style WinRT COM vtable layouts for Windows.Devices.Geolocation.Geolocator (dynamically loaded from combase.dll).
// Explicit function-pointer tables avoid C++ IPA-devirtualization UB on external COM interfaces under -O2/-O3, while giving
// the exact same modern Windows 10/11 GNSS + Wi-Fi Windows Location Service stack used by browsers & Google Maps.
struct WinRtBasicGeoposition { double Latitude; double Longitude; double Altitude; };

#define WINRT_IINSPECTABLE_VTBL \
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(void*, REFIID, void**); \
    ULONG   (STDMETHODCALLTYPE *AddRef)(void*); \
    ULONG   (STDMETHODCALLTYPE *Release)(void*); \
    HRESULT (STDMETHODCALLTYPE *GetIids)(void*, ULONG*, IID**); \
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(void*, HSTRING*); \
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(void*, TrustLevel*)

struct WinRtGeopointVtbl {
    WINRT_IINSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *get_Position)(void*, WinRtBasicGeoposition*);
};
struct WinRtGeopointObj { WinRtGeopointVtbl* vtbl; };

struct WinRtGeocoordinateWithPointVtbl {
    WINRT_IINSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *get_Point)(void*, WinRtGeopointObj**);
};
struct WinRtGeocoordinateWithPointObj { WinRtGeocoordinateWithPointVtbl* vtbl; };

struct WinRtGeocoordinateVtbl {
    WINRT_IINSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *get_Latitude)(void*, DOUBLE*);
    HRESULT (STDMETHODCALLTYPE *get_Longitude)(void*, DOUBLE*);
    HRESULT (STDMETHODCALLTYPE *get_Altitude)(void*, void**);
    HRESULT (STDMETHODCALLTYPE *get_Accuracy)(void*, DOUBLE*);
};
struct WinRtGeocoordinateObj { WinRtGeocoordinateVtbl* vtbl; };

struct WinRtGeopositionVtbl {
    WINRT_IINSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *get_Coordinate)(void*, WinRtGeocoordinateObj**);
    HRESULT (STDMETHODCALLTYPE *get_CivicAddress)(void*, void**);
};
struct WinRtGeopositionObj { WinRtGeopositionVtbl* vtbl; };

struct WinRtAsyncOpGeopositionVtbl {
    WINRT_IINSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *put_Completed)(void*, void*);
    HRESULT (STDMETHODCALLTYPE *get_Completed)(void*, void**);
    HRESULT (STDMETHODCALLTYPE *GetResults)(void*, WinRtGeopositionObj**);
};
struct WinRtAsyncOpGeopositionObj { WinRtAsyncOpGeopositionVtbl* vtbl; };

struct WinRtAsyncInfoVtbl {
    WINRT_IINSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *get_Id)(void*, UINT32*);
    HRESULT (STDMETHODCALLTYPE *get_Status)(void*, AsyncStatus*);
    HRESULT (STDMETHODCALLTYPE *get_ErrorCode)(void*, HRESULT*);
    HRESULT (STDMETHODCALLTYPE *Cancel)(void*);
    HRESULT (STDMETHODCALLTYPE *Close)(void*);
};
struct WinRtAsyncInfoObj { WinRtAsyncInfoVtbl* vtbl; };

struct WinRtAsyncOpAccessVtbl {
    WINRT_IINSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *put_Completed)(void*, void*);
    HRESULT (STDMETHODCALLTYPE *get_Completed)(void*, void**);
    HRESULT (STDMETHODCALLTYPE *GetResults)(void*, INT32*);
};
struct WinRtAsyncOpAccessObj { WinRtAsyncOpAccessVtbl* vtbl; };

struct WinRtGeolocatorStaticsVtbl {
    WINRT_IINSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *RequestAccessAsync)(void*, WinRtAsyncOpAccessObj**);
};
struct WinRtGeolocatorStaticsObj { WinRtGeolocatorStaticsVtbl* vtbl; };

struct WinRtGeolocatorVtbl {
    WINRT_IINSPECTABLE_VTBL;
    HRESULT (STDMETHODCALLTYPE *get_DesiredAccuracy)(void*, INT32*);
    HRESULT (STDMETHODCALLTYPE *put_DesiredAccuracy)(void*, INT32);
    HRESULT (STDMETHODCALLTYPE *get_MovementThreshold)(void*, DOUBLE*);
    HRESULT (STDMETHODCALLTYPE *put_MovementThreshold)(void*, DOUBLE);
    HRESULT (STDMETHODCALLTYPE *get_ReportInterval)(void*, UINT32*);
    HRESULT (STDMETHODCALLTYPE *put_ReportInterval)(void*, UINT32);
    HRESULT (STDMETHODCALLTYPE *get_LocationStatus)(void*, INT32*);
    HRESULT (STDMETHODCALLTYPE *GetGeopositionAsync)(void*, WinRtAsyncOpGeopositionObj**);
};
struct WinRtGeolocatorObj { WinRtGeolocatorVtbl* vtbl; };

#undef WINRT_IINSPECTABLE_VTBL

static const IID kIID_IAsyncInfo              = {0x00000036, 0x0000, 0x0000, {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};
static const IID kIID_IGeolocator             = {0xA9C3BF62, 0x4524, 0x4989, {0x8A, 0xA9, 0xDE, 0x01, 0x9D, 0x2E, 0x55, 0x1F}};
static const IID kIID_IGeolocatorStatics      = {0x9A8E7571, 0x2DF5, 0x4591, {0x9F, 0x87, 0xEB, 0x5F, 0xD8, 0x94, 0xE9, 0xB7}};
static const IID kIID_IGeocoordinateWithPoint = {0xFEEA0525, 0xD22C, 0x4D46, {0xB5, 0x27, 0x0B, 0x96, 0x06, 0x6F, 0xC7, 0xDB}};

static_assert(offsetof(WinRtGeolocatorVtbl, put_DesiredAccuracy) == 7 * sizeof(void*), "IGeolocator slot 7");
static_assert(offsetof(WinRtGeolocatorVtbl, GetGeopositionAsync) == 13 * sizeof(void*), "IGeolocator slot 13");
static_assert(offsetof(WinRtGeolocatorStaticsVtbl, RequestAccessAsync) == 6 * sizeof(void*), "IGeolocatorStatics slot 6");
static_assert(offsetof(WinRtGeocoordinateVtbl, get_Accuracy) == 9 * sizeof(void*), "IGeocoordinate slot 9");
static_assert(offsetof(WinRtAsyncInfoVtbl, get_Status) == 7 * sizeof(void*), "IAsyncInfo slot 7");

static bool isReqCancelled(const std::atomic<bool>* cancelFlag) {
    return weather::cancelled() || (cancelFlag && cancelFlag->load(std::memory_order_acquire));
}

// Safely load combase.dll from System32 without caching stale GetLastError() across calls or permanently caching transient failures.
static HMODULE loadCombaseDll(DWORD& errOut) {
    errOut = 0;
    static std::atomic<HMODULE> cached{nullptr};
    static std::atomic<bool> permanentlyMissing{false};
    if (HMODULE h = cached.load(std::memory_order_acquire)) return h;
    if (permanentlyMissing.load(std::memory_order_acquire)) { errOut = ERROR_MOD_NOT_FOUND; return nullptr; }

    HMODULE h = LoadLibraryExW(L"combase.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    DWORD err = h ? 0 : GetLastError();
    if (!h && err == ERROR_INVALID_PARAMETER) {
        // Fallback for unpatched Windows 7 lacking KB2533623 (LOAD_LIBRARY_SEARCH_SYSTEM32).
        wchar_t sysDir[MAX_PATH]{};
        const UINT n = GetSystemDirectoryW(sysDir, MAX_PATH);
        if (n > 0 && n < MAX_PATH) {
            const std::wstring full = std::wstring(sysDir, n) + L"\\combase.dll";
            h = LoadLibraryW(full.c_str());
            err = h ? 0 : GetLastError();
        }
    }
    if (h) {
        HMODULE expected = nullptr;
        if (!cached.compare_exchange_strong(expected, h, std::memory_order_acq_rel)) {
            FreeLibrary(h);
            return expected;
        }
        return h;
    }
    errOut = err;
    if (err == ERROR_MOD_NOT_FOUND || err == ERROR_FILE_NOT_FOUND) {
        permanentlyMissing.store(true, std::memory_order_release);
    }
    return nullptr;
}

// Foreground UI-thread first-use consent check via Windows.Devices.Geolocation.Geolocator::RequestAccessAsync().
// F09: Return Unavailable ONLY when the host genuinely lacks WinRT Geolocation APIs; map initialization/allocation/runtime errors to Unspecified.
// Aud3 #3: Re-entrancy guarded, immediately cancellable via `isCancelled`, and calls `onModalTick` so UI rendering never freezes!
GpsAccess requestSystemGpsAccessImpl(std::string& detailOut,
                                     const std::function<bool()>& isCancelled,
                                     const std::function<void()>& onModalTick) {
    detailOut.clear();
    static std::atomic<bool> gConsentBusy{false};
    if (gConsentBusy.exchange(true, std::memory_order_acq_rel)) {
        detailOut = "A Windows location permission request is already in progress";
        return GpsAccess::Unspecified;
    }
    struct BusyGuard {
        ~BusyGuard() { gConsentBusy.store(false, std::memory_order_release); }
    } busyGuard;

    DWORD loadErr = 0;
    HMODULE combase = loadCombaseDll(loadErr);
    if (!combase) {
        if (loadErr == ERROR_MOD_NOT_FOUND || loadErr == ERROR_FILE_NOT_FOUND) return GpsAccess::Unavailable;
        char buf[96]; std::snprintf(buf, sizeof buf, "Could not load Windows Runtime (error %lu)", (unsigned long)loadErr);
        detailOut = buf;
        return GpsAccess::Unspecified;
    }

    using RoInitFn        = HRESULT (WINAPI*)(INT32);
    using RoUninitFn      = void (WINAPI*)();
    using RoGetFactoryFn  = HRESULT (WINAPI*)(HSTRING, REFIID, void**);
    using CreateStrFn     = HRESULT (WINAPI*)(LPCWSTR, UINT32, HSTRING*);
    using DeleteStrFn     = HRESULT (WINAPI*)(HSTRING);

    const auto pRoInit       = reinterpret_cast<RoInitFn>(reinterpret_cast<void*>(GetProcAddress(combase, "RoInitialize")));
    const auto pRoUninit     = reinterpret_cast<RoUninitFn>(reinterpret_cast<void*>(GetProcAddress(combase, "RoUninitialize")));
    const auto pRoGetFactory = reinterpret_cast<RoGetFactoryFn>(reinterpret_cast<void*>(GetProcAddress(combase, "RoGetActivationFactory")));
    const auto pCreateStr    = reinterpret_cast<CreateStrFn>(reinterpret_cast<void*>(GetProcAddress(combase, "WindowsCreateString")));
    const auto pDeleteStr    = reinterpret_cast<DeleteStrFn>(reinterpret_cast<void*>(GetProcAddress(combase, "WindowsDeleteString")));
    if (!pRoInit || !pRoUninit || !pRoGetFactory || !pCreateStr || !pDeleteStr) return GpsAccess::Unavailable;

    const HRESULT roHr = pRoInit(0 /* RO_INIT_SINGLETHREADED */);
    const bool roUninit = SUCCEEDED(roHr);
    if (FAILED(roHr) && roHr != RPC_E_CHANGED_MODE) {
        return locate::classifyWinRtPreflightHr(roHr, detailOut);
    }

    GpsAccess result = GpsAccess::Unspecified;
    static constexpr wchar_t kClassName[] = L"Windows.Devices.Geolocation.Geolocator";
    HSTRING hClass = nullptr;
    const HRESULT strHr = pCreateStr(kClassName, (UINT32)(sizeof(kClassName) / sizeof(wchar_t) - 1), &hClass);
    if (FAILED(strHr) || !hClass) {
        result = locate::classifyWinRtPreflightHr(FAILED(strHr) ? strHr : E_OUTOFMEMORY, detailOut);
    } else {
        WinRtGeolocatorStaticsObj* statics = nullptr;
        const HRESULT hr = pRoGetFactory(hClass, kIID_IGeolocatorStatics, reinterpret_cast<void**>(&statics));
        pDeleteStr(hClass);
        if (FAILED(hr) || !statics) {
            result = locate::classifyWinRtPreflightHr(FAILED(hr) ? hr : E_NOINTERFACE, detailOut);
        } else {
            // Once IGeolocatorStatics is available on this OS, any non-Allowed outcome is an explicit permission failure (not Unavailable).
            result = GpsAccess::Unspecified;
            detailOut = "Windows location permission request failed";
            WinRtAsyncOpAccessObj* op = nullptr;
            const HRESULT reqHr = statics->vtbl->RequestAccessAsync(statics, &op);
            if (reqHr == E_ACCESSDENIED) {
                result = GpsAccess::Denied;
                detailOut = "Windows Location access is denied for desktop apps";
            } else if (SUCCEEDED(reqHr) && op) {
                WinRtAsyncInfoObj* info = nullptr;
                if (SUCCEEDED(op->vtbl->QueryInterface(op, kIID_IAsyncInfo, reinterpret_cast<void**>(&info))) && info) {
                    const ULONGLONG t0 = GetTickCount64();
                    AsyncStatus st = Started;
                    bool timedOut = false, cancelled = false;
                    for (;;) {
                        if (weather::cancelled() || (isCancelled && isCancelled())) { cancelled = true; info->vtbl->Cancel(info); break; }
                        if (FAILED(info->vtbl->get_Status(info, &st))) break;
                        if (st != Started) break;
                        if (GetTickCount64() - t0 > 15000) { timedOut = true; info->vtbl->Cancel(info); break; }
                        // Pump UI messages so any Windows first-use location consent dialog and Meridian's UI stay responsive.
                        MSG msg;
                        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                            if (msg.message == WM_QUIT) { PostQuitMessage((int)msg.wParam); cancelled = true; info->vtbl->Cancel(info); break; }
                            TranslateMessage(&msg); DispatchMessageW(&msg);
                            if (weather::cancelled() || (isCancelled && isCancelled())) { cancelled = true; info->vtbl->Cancel(info); break; }
                        }
                        if (cancelled) break;
                        if (onModalTick) onModalTick();
                        MsgWaitForMultipleObjects(0, nullptr, FALSE, 30, QS_ALLINPUT);
                    }
                    if (st == Completed) {
                        INT32 access = 0; // 0=Unspecified, 1=Allowed, 2=Denied
                        if (SUCCEEDED(op->vtbl->GetResults(op, &access))) {
                            if (access == 1) {
                                result = GpsAccess::Allowed;
                                detailOut.clear();
                            } else if (access == 2) {
                                result = GpsAccess::Denied;
                                detailOut = "Windows Location access is denied for desktop apps";
                            } else {
                                result = GpsAccess::Unspecified;
                                detailOut = "Windows returned an unspecified location permission error";
                            }
                        }
                    } else if (st == Error) {
                        HRESULT errHr = S_OK;
                        if (SUCCEEDED(info->vtbl->get_ErrorCode(info, &errHr)) && errHr == E_ACCESSDENIED) {
                            result = GpsAccess::Denied;
                            detailOut = "Windows Location access is denied for desktop apps";
                        } else {
                            result = GpsAccess::Unspecified;
                            detailOut = "Windows location permission request failed";
                        }
                    } else if (timedOut) {
                        result = GpsAccess::Unspecified;
                        detailOut = "Windows location permission prompt timed out";
                    } else if (cancelled) {
                        result = GpsAccess::Unspecified;
                        detailOut = "Windows location permission prompt was cancelled";
                    } else {
                        result = GpsAccess::Unspecified;
                        detailOut = "Windows location permission prompt did not complete";
                    }
                    info->vtbl->Close(info);
                    info->vtbl->Release(info);
                }
                op->vtbl->Release(op);
            }
            statics->vtbl->Release(statics);
        }
    }
    if (roUninit) pRoUninit();
    return result;
}

// Modern Windows 10/11 WinRT Geolocator (PositionAccuracy::High = 1). Uses GNSS + Wi-Fi triangulation + Windows Location Service.
bool winrtLocation(double& lat, double& lon, double& accM, std::string& why, bool& denied, const std::atomic<bool>* cancelFlag) {
    denied = false;
    if (isReqCancelled(cancelFlag)) { why = "cancelled"; return false; }
    DWORD loadErr = 0;
    HMODULE combase = loadCombaseDll(loadErr);
    if (!combase) { why = "Windows Runtime location is unavailable"; return false; }

    using RoInitFn     = HRESULT (WINAPI*)(INT32);
    using RoUninitFn   = void (WINAPI*)();
    using RoActivateFn = HRESULT (WINAPI*)(HSTRING, IInspectable**);
    using CreateStrFn  = HRESULT (WINAPI*)(LPCWSTR, UINT32, HSTRING*);
    using DeleteStrFn  = HRESULT (WINAPI*)(HSTRING);

    const auto pRoInit     = reinterpret_cast<RoInitFn>(reinterpret_cast<void*>(GetProcAddress(combase, "RoInitialize")));
    const auto pRoUninit   = reinterpret_cast<RoUninitFn>(reinterpret_cast<void*>(GetProcAddress(combase, "RoUninitialize")));
    const auto pRoActivate = reinterpret_cast<RoActivateFn>(reinterpret_cast<void*>(GetProcAddress(combase, "RoActivateInstance")));
    const auto pCreateStr  = reinterpret_cast<CreateStrFn>(reinterpret_cast<void*>(GetProcAddress(combase, "WindowsCreateString")));
    const auto pDeleteStr  = reinterpret_cast<DeleteStrFn>(reinterpret_cast<void*>(GetProcAddress(combase, "WindowsDeleteString")));
    if (!pRoInit || !pRoUninit || !pRoActivate || !pCreateStr || !pDeleteStr) {
        why = "Windows Runtime location is unavailable";
        return false;
    }

    const HRESULT roHr = pRoInit(1 /* RO_INIT_MULTITHREADED */);
    const bool roUninit = SUCCEEDED(roHr);
    if (FAILED(roHr) && roHr != RPC_E_CHANGED_MODE) {
        why = "could not initialize Windows Runtime location";
        return false;
    }

    bool ok = false;
    static constexpr wchar_t kClassName[] = L"Windows.Devices.Geolocation.Geolocator";
    HSTRING hClass = nullptr;
    if (SUCCEEDED(pCreateStr(kClassName, (UINT32)(sizeof(kClassName) / sizeof(wchar_t) - 1), &hClass)) && hClass) {
        IInspectable* insp = nullptr;
        HRESULT hr = pRoActivate(hClass, &insp);
        pDeleteStr(hClass);
        if (SUCCEEDED(hr) && insp) {
            WinRtGeolocatorObj* geoloc = nullptr;
            if (SUCCEEDED(insp->QueryInterface(kIID_IGeolocator, reinterpret_cast<void**>(&geoloc))) && geoloc) {
                geoloc->vtbl->put_DesiredAccuracy(geoloc, 1 /* PositionAccuracy::High */);
                INT32 locStatus = 0;
                if (SUCCEEDED(geoloc->vtbl->get_LocationStatus(geoloc, &locStatus)) && locStatus == 3 /* PositionStatus::Disabled */) {
                    denied = true;
                    why = "Windows Location access is turned off for desktop apps";
                } else {
                    WinRtAsyncOpGeopositionObj* op = nullptr;
                    hr = geoloc->vtbl->GetGeopositionAsync(geoloc, &op);
                    if (hr == E_ACCESSDENIED) {
                        denied = true;
                        why = "Windows is not letting desktop apps access your system GPS / location";
                    } else if (SUCCEEDED(hr) && op) {
                        WinRtAsyncInfoObj* info = nullptr;
                        if (SUCCEEDED(op->vtbl->QueryInterface(op, kIID_IAsyncInfo, reinterpret_cast<void**>(&info))) && info) {
                            const ULONGLONG t0 = GetTickCount64();
                            AsyncStatus st = Started;
                            for (;;) {
                                if (isReqCancelled(cancelFlag)) { info->vtbl->Cancel(info); why = "cancelled"; break; }
                                if (FAILED(info->vtbl->get_Status(info, &st))) { why = "Windows location query failed"; break; }
                                if (st != Started) break;
                                if (GetTickCount64() - t0 > 18000) { info->vtbl->Cancel(info); why = "Windows GPS did not respond in time"; break; }
                                Sleep(50);
                            }
                            if (st == Completed && !isReqCancelled(cancelFlag)) {
                                WinRtGeopositionObj* pos = nullptr;
                                if (SUCCEEDED(op->vtbl->GetResults(op, &pos)) && pos) {
                                    WinRtGeocoordinateObj* coord = nullptr;
                                    if (SUCCEEDED(pos->vtbl->get_Coordinate(pos, &coord)) && coord) {
                                        double la = 0.0, lo = 0.0, acc = -1.0;
                                        bool gotPos = false;
                                        WinRtGeocoordinateWithPointObj* wp = nullptr;
                                        if (SUCCEEDED(coord->vtbl->QueryInterface(coord, kIID_IGeocoordinateWithPoint, reinterpret_cast<void**>(&wp))) && wp) {
                                            WinRtGeopointObj* pt = nullptr;
                                            if (SUCCEEDED(wp->vtbl->get_Point(wp, &pt)) && pt) {
                                                WinRtBasicGeoposition bg{};
                                                if (SUCCEEDED(pt->vtbl->get_Position(pt, &bg)) && validPos(bg.Latitude, bg.Longitude)) {
                                                    la = bg.Latitude; lo = bg.Longitude; gotPos = true;
                                                }
                                                pt->vtbl->Release(pt);
                                            }
                                            wp->vtbl->Release(wp);
                                        }
                                        if (!gotPos) {
                                            DOUBLE dla = 0.0, dlo = 0.0;
                                            if (SUCCEEDED(coord->vtbl->get_Latitude(coord, &dla)) && SUCCEEDED(coord->vtbl->get_Longitude(coord, &dlo)) && validPos(dla, dlo)) {
                                                la = dla; lo = dlo; gotPos = true;
                                            }
                                        }
                                        DOUBLE dacc = -1.0;
                                        if (SUCCEEDED(coord->vtbl->get_Accuracy(coord, &dacc)) && std::isfinite(dacc) && dacc >= 0.0 && dacc < 1e7) acc = dacc;
                                        if (gotPos) { lat = la; lon = lo; accM = acc; ok = true; }
                                        else why = "Windows GPS returned an invalid coordinate";
                                        coord->vtbl->Release(coord);
                                    }
                                    pos->vtbl->Release(pos);
                                } else {
                                    why = "could not read Windows GPS result";
                                }
                            } else if (st == Error) {
                                HRESULT errHr = E_FAIL;
                                info->vtbl->get_ErrorCode(info, &errHr);
                                if (errHr == E_ACCESSDENIED) {
                                    denied = true;
                                    why = "Windows is not letting desktop apps access your system GPS / location";
                                } else {
                                    why = "Windows Location Service could not obtain a GPS/Wi-Fi fix";
                                }
                            } else if (st == Canceled && why.empty()) {
                                why = "Windows GPS lookup was cancelled";
                            }
                            info->vtbl->Close(info);
                            info->vtbl->Release(info);
                        }
                        op->vtbl->Release(op);
                    } else {
                        why = "could not start Windows GPS lookup";
                    }
                }
                geoloc->vtbl->Release(geoloc);
            } else {
                why = "Windows Runtime Geolocator interface is unavailable";
            }
            insp->Release();
        } else {
            why = "could not activate Windows Runtime Geolocator";
        }
    }

    if (roUninit) pRoUninit();
    return ok;
}

// Legacy COM ILocation fallback (Windows 7/8/10/11 classic Location API): GPS or Wi-Fi with High Accuracy.
bool legacyWindowsLocation(double& lat, double& lon, double& accM, std::string& why, bool& denied, const std::atomic<bool>* cancelFlag) {
    denied = false;
    if (isReqCancelled(cancelFlag)) { why = "cancelled"; return false; }
    const HRESULT ci = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool uninit = SUCCEEDED(ci);                                  // RPC_E_CHANGED_MODE: someone else set it up; use it, do not undo it
    bool ok = false;
    ILocation* loc = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_Location, nullptr, CLSCTX_INPROC_SERVER, IID_ILocation, (void**)&loc);
    if (FAILED(hr) || !loc) { why = "this PC has no Windows location service"; if (uninit) CoUninitialize(); return false; }
    IID types[1] = {IID_ILatLongReport};
    loc->RequestPermissions(nullptr, types, 1, FALSE);                   // asks Windows to allow this app, where it still shows a prompt
    loc->SetDesiredAccuracy(IID_ILatLongReport, LOCATION_DESIRED_ACCURACY_HIGH);
    const ULONGLONG t0 = GetTickCount64();
    for (;;) {
        if (isReqCancelled(cancelFlag)) { why = "cancelled"; break; }
        LOCATION_REPORT_STATUS status = REPORT_INITIALIZING;
        if (FAILED(loc->GetReportStatus(IID_ILatLongReport, &status))) { why = "Windows location status failed"; break; }
        if (status == REPORT_ACCESS_DENIED) { denied = true; why = "Windows is not letting desktop apps use your location"; break; }
        if (status == REPORT_NOT_SUPPORTED) { why = "this PC has no GPS or Wi-Fi to find its position with"; break; }
        if (status == REPORT_ERROR) { why = "Windows location service reported an error"; break; }
        ILocationReport* rep = nullptr;
        hr = loc->GetReport(IID_ILatLongReport, &rep);
        if (SUCCEEDED(hr) && rep) {
            ILatLongReport* ll = nullptr;
            if (SUCCEEDED(rep->QueryInterface(IID_ILatLongReport, (void**)&ll)) && ll) {
                DOUBLE la = 0, lo = 0, er = 0;
                if (SUCCEEDED(ll->GetLatitude(&la)) && SUCCEEDED(ll->GetLongitude(&lo)) && validPos(la, lo)) {
                    if (FAILED(ll->GetErrorRadius(&er)) || !std::isfinite(er) || er < 0.0 || er >= 1e7) er = -1.0;
                    lat = la; lon = lo; accM = er; ok = true;
                }
                ll->Release();
            }
            rep->Release();
            if (ok) break;
        }
        if (GetTickCount64() - t0 > 15000) { why = "Windows did not answer in time"; break; }
        for (int i = 0; i < 6 && !isReqCancelled(cancelFlag); ++i) Sleep(50);
    }
    loc->Release();
    if (uninit) CoUninitialize();
    return ok;
}

bool get(const wchar_t* host, const std::string& path, const std::string& ua, std::string& body, const std::atomic<bool>* cancelFlag) {
    if (isReqCancelled(cancelFlag)) return false;
    std::string e;
    return weather::httpGet(host, path, true, ua, body, e, cancelFlag);
}

std::string fmt1(const char* f, double a, double b) { char buf[160]; snprintf(buf, sizeof buf, f, a, b); return buf; }

// the name of the town at a position, and its country and region.
// BigDataCloud's free client-side reverse-geocoding endpoint is restricted by policy to the calling device's own GPS/Wi-Fi fix,
// so only query it when `allowBigDataCloud` is true (never for IP-derived coordinates).
std::string placeName(double lat, double lon, const std::string& ua, std::string& country, std::string& region, const std::atomic<bool>* cancelFlag, bool allowBigDataCloud) {
    if (isReqCancelled(cancelFlag)) return std::string();
    std::string body, name;
    if (allowBigDataCloud && get(L"api.bigdatacloud.net", fmt1("/data/reverse-geocode-client?latitude=%.3f&longitude=%.3f&localityLanguage=en", lat, lon), ua, body, cancelFlag) && parseBigData(body, name, &country, &region)) return name;
    if (isReqCancelled(cancelFlag)) return std::string();
    body.clear();
    if (get(L"nominatim.openstreetmap.org", fmt1("/reverse?format=jsonv2&zoom=12&lat=%.3f&lon=%.3f", lat, lon), ua, body, cancelFlag) && parseNominatim(body, name, &country, &region)) return name;
    return std::string();
}

} // namespace

GpsAccess classifyWinRtPreflightHr(HRESULT hr, std::string& detailOut) {
    if (hr == REGDB_E_CLASSNOTREG || hr == E_NOINTERFACE || hr == CLASS_E_CLASSNOTAVAILABLE || hr == TYPE_E_ELEMENTNOTFOUND) {
        detailOut.clear();
        return GpsAccess::Unavailable;
    }
    char buf[96];
    std::snprintf(buf, sizeof buf, "Windows Runtime location preflight failed (0x%08lX)", (unsigned long)hr);
    detailOut = buf;
    return GpsAccess::Unspecified;
}

GpsAccess requestSystemGpsAccess(std::string& detailOut,
                                 const std::function<bool()>& isCancelled,
                                 const std::function<void()>& onModalTick) {
    return requestSystemGpsAccessImpl(detailOut, isCancelled, onModalTick);
}

Found findEx(const std::string& ua, GpsMode mode, const std::atomic<bool>* cancelFlag) {
    Found r;
    if (isReqCancelled(cancelFlag)) { r.err = "Location lookup cancelled."; return r; }
    if (mode != GpsMode::NetworkIp) {
        // Opt-in true System GPS / Wi-Fi location. Never silently falls back to an inaccurate ISP IP hub.
        double lat = 0, lon = 0, acc = -1; std::string why; bool denied = false;
        const bool tryWinRt = (mode == GpsMode::SystemGpsWinRt);
        if (tryWinRt && winrtLocation(lat, lon, acc, why, denied, cancelFlag)) {
            r.ok = true; r.lat = lat; r.lon = lon; r.accuracyM = acc; r.source = "System GPS";
        } else if (!denied && !isReqCancelled(cancelFlag) && legacyWindowsLocation(lat, lon, acc, why, denied, cancelFlag)) {
            r.ok = true; r.lat = lat; r.lon = lon; r.accuracyM = acc; r.source = "System GPS";
        } else {
            if (isReqCancelled(cancelFlag)) {
                r.err = "Location lookup cancelled.";
            } else if (denied) {
                r.err = "System GPS is blocked: " + why + ". Click OPEN WINDOWS LOCATION SETTINGS below, turn on Location services and 'Let desktop apps access your location', or turn off Use system GPS.";
            } else {
                r.err = "System GPS failed: " + why + ". Check Windows Location settings, turn off Use system GPS for network lookup, or enter your place by hand.";
            }
            return r;
        }
    } else {
        // Default privacy mode: network IP lookup ONLY (never queries Windows Location / GPS sensors).
        std::string body; Found f;
        if ((get(L"ipwho.is", "/", ua, body, cancelFlag) && parseIpWho(body, f)) ||
            (!isReqCancelled(cancelFlag) && (body.clear(), get(L"ipapi.co", "/json/", ua, body, cancelFlag) && parseIpApiCo(body, f))) ||
            (!isReqCancelled(cancelFlag) && (body.clear(), get(L"freeipapi.com", "/api/json", ua, body, cancelFlag) && parseFreeIp(body, f)))) {
            r = f; r.ok = true; r.source = "IP address"; r.accuracyM = -1;
        } else {
            r.err = isReqCancelled(cancelFlag) ? "Location lookup cancelled."
                  : "Could not find your location via network lookup. Check your internet connection, turn on Use system GPS above, or enter your place by hand.";
            return r;
        }
    }
    if (isReqCancelled(cancelFlag)) { r.ok = false; r.err = "Location lookup cancelled."; return r; }
    std::string cc, reg;
    const bool allowBigDataCloud = (mode != GpsMode::NetworkIp);
    const std::string n = placeName(r.lat, r.lon, ua, cc, reg, cancelFlag, allowBigDataCloud);
    if (isReqCancelled(cancelFlag)) { r.ok = false; r.err = "Location lookup cancelled."; return r; }
    if (!cc.empty()) {
        if (cc != r.country) r.region = reg;                // country changed: never retain a stale region from the old country
        else if (!reg.empty()) r.region = reg;
        r.country = cc;
    }
    if (!n.empty()) r.name = n;                  // the town name from the coordinates beats the one from the IP provider (it knows the real spot)
    if (r.name.empty()) r.name = "My location";
    return r;
}

Found find(const std::string& ua, bool useSystemGps) {
    return findEx(ua, useSystemGps ? GpsMode::SystemGpsWinRt : GpsMode::NetworkIp, nullptr);
}
#endif

} // namespace locate
