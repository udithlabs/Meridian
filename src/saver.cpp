// Meridian as a Windows screen saver: see saver.h.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <reason.h>
#include <shellapi.h>
#include <cwctype>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>
#include "saver.h"

namespace saver {

namespace {

const UINT_PTR kTimerId = 0x5AFE;          // the quarter-second input check
const ULONGLONG kGraceMs = 700;            // input in the first moments is ignored (the click or key that started a test run)
const ULONGLONG kBaselineMs = 1000;        // the "last input" time is noted this long after the start
const int kMoveSlop = 6;                   // pixels the pointer may wander before it counts as the user
const ULONGLONG kHardStopMs = 1300;        // after the keyboard or mouse is used the saver is gone within this time, whatever the picture or the graphics driver is doing

HWND g_clock = nullptr;
ULONGLONG g_start = 0;
std::atomic<LONG> g_pointerX{0}, g_pointerY{0};
bool g_haveBaseline = false;
DWORD g_lastInput = 0;
bool g_closing = false;

// sleep or shut down: how long the saver may stay on the screen before the idle power action runs (0 = never), and when it came on
// (the PC's own clock, which does not run while the PC sleeps, so a nap taken by Windows does not use up the time)
ULONGLONG g_sleepMs = 0, g_startUnbiased = 0;
IdleAction g_idleAction = IdleAction::Sleep;
bool g_sleepNow = false;

ULONGLONG unbiasedMs() {
    ULONGLONG t = 0;
    QueryUnbiasedInterruptTime(&t);                 // 100 ns units
    return t / 10000;
}

const wchar_t* const kDesktopKey = L"Control Panel\\Desktop";
const wchar_t* const kBackupKey = L"Software\\Meridian\\ScreenSaverBackup";
const wchar_t* const kSaverKey = L"Software\\Meridian\\Saver";
const wchar_t* const kSaverOwnerFile = L".meridian-saver-owner";
const wchar_t* const kManifestFile = L".meridian-manifest";

RegReadStatus regGetStrStatus(const wchar_t* key, const wchar_t* name, std::wstring& out, DWORD* typeOut = nullptr, const TestEnv* env = nullptr) {
    out.clear();
    if (env && env->getStr) return env->getStr(key, name, out, typeOut);
    HKEY k = nullptr;
    const LONG openR = RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_QUERY_VALUE, &k);
    if (openR == ERROR_FILE_NOT_FOUND || openR == ERROR_PATH_NOT_FOUND) return RegReadStatus::Missing;
    if (openR != ERROR_SUCCESS) return RegReadStatus::Error;
    wchar_t buf[2048];
    DWORD sz = sizeof buf - 2, type = 0;
    const LONG r = RegQueryValueExW(k, name, nullptr, &type, (LPBYTE)buf, &sz);
    RegCloseKey(k);
    if (r == ERROR_FILE_NOT_FOUND || r == ERROR_PATH_NOT_FOUND) return RegReadStatus::Missing;
    if (r != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) return RegReadStatus::Error;
    buf[sz / 2] = 0;
    out = buf;
    if (typeOut) *typeOut = type;                  // REG_SZ or REG_EXPAND_SZ; the text comes back as stored (a %SystemRoot% in it is not expanded)
    return RegReadStatus::Ok;
}
bool regGetStr(const wchar_t* key, const wchar_t* name, std::wstring& out, DWORD* typeOut = nullptr, const TestEnv* env = nullptr) {
    return regGetStrStatus(key, name, out, typeOut, env) == RegReadStatus::Ok;
}
RegReadStatus regGetDwordStatus(const wchar_t* key, const wchar_t* name, DWORD& out, const TestEnv* env = nullptr) {
    out = 0;
    if (env && env->getDword) return env->getDword(key, name, out);
    HKEY k = nullptr;
    const LONG openR = RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_QUERY_VALUE, &k);
    if (openR == ERROR_FILE_NOT_FOUND || openR == ERROR_PATH_NOT_FOUND) return RegReadStatus::Missing;
    if (openR != ERROR_SUCCESS) return RegReadStatus::Error;
    DWORD v = 0, sz = sizeof v, type = 0;
    const LONG r = RegQueryValueExW(k, name, nullptr, &type, (LPBYTE)&v, &sz);
    RegCloseKey(k);
    if (r == ERROR_FILE_NOT_FOUND || r == ERROR_PATH_NOT_FOUND) return RegReadStatus::Missing;
    if (r != ERROR_SUCCESS || type != REG_DWORD) return RegReadStatus::Error;
    out = v;
    return RegReadStatus::Ok;
}
bool regSetStr(const wchar_t* key, const wchar_t* name, const std::wstring& v, DWORD type = REG_SZ, const TestEnv* env = nullptr) {
    if (env && env->setStr) return env->setStr(key, name, v, type);
    HKEY k = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) return false;
    const LONG r = RegSetValueExW(k, name, 0, type == REG_EXPAND_SZ ? REG_EXPAND_SZ : REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}
bool regSetDword(const wchar_t* key, const wchar_t* name, DWORD v, const TestEnv* env = nullptr) {
    if (env && env->setDword) return env->setDword(key, name, v);
    HKEY k = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) return false;
    const LONG r = RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE*)&v, sizeof v);
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}
bool regDelValue(const wchar_t* key, const wchar_t* name, const TestEnv* env = nullptr) {
    if (env && env->delValue) return env->delValue(key, name);
    HKEY k = nullptr;
    const LONG openR = RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_SET_VALUE, &k);
    if (openR == ERROR_FILE_NOT_FOUND || openR == ERROR_PATH_NOT_FOUND) return true;
    if (openR != ERROR_SUCCESS) return false;
    const LONG r = RegDeleteValueW(k, name);
    RegCloseKey(k);
    return r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND;
}
bool regDelTree(const wchar_t* key, const TestEnv* env = nullptr) {
    if (env && env->delTree) return env->delTree(key);
    const LONG r = RegDeleteTreeW(HKEY_CURRENT_USER, key);
    return r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND || r == ERROR_PATH_NOT_FOUND;
}

// Reads the idle power action + timeout atomically from `IdlePolicy` (with legacy migration fallback ONLY when `IdlePolicy` is missing).
// Fail-safe: any read error or corrupt value disarms the timer (0 minutes, Sleep) so an unintended early shutdown can never run (B01).
bool readIdlePolicy(int& minutesOut, IdleAction& actionOut, const TestEnv* env = nullptr) {
    minutesOut = 0;
    actionOut = IdleAction::Sleep;
    DWORD pol = 0;
    const RegReadStatus pSt = regGetDwordStatus(kSaverKey, L"IdlePolicy", pol, env);
    if (pSt == RegReadStatus::Error) return false;
    if (pSt == RegReadStatus::Ok) {
        if (!decodeIdlePolicy(pol, minutesOut, actionOut)) {
            minutesOut = 0;
            actionOut = IdleAction::Sleep;
            return false;
        }
        return true;
    }
    // Legacy fallback (pre-IdlePolicy): verify BOTH values cleanly; fail safe disarmed on any read error or unknown action.
    DWORD minVal = 0, actVal = 0;
    const RegReadStatus mSt = regGetDwordStatus(kSaverKey, L"SleepAfterMinutes", minVal, env);
    const RegReadStatus aSt = regGetDwordStatus(kSaverKey, L"IdleAction", actVal, env);
    if (mSt == RegReadStatus::Error || aSt == RegReadStatus::Error) return false;
    if (mSt == RegReadStatus::Missing || minVal == 0) return true;
    if (aSt == RegReadStatus::Ok && actVal != 0u && actVal != 1u) return false;
    minutesOut = (int)std::max<DWORD>(kSleepMinMinutes, std::min<DWORD>(kSleepMaxMinutes, minVal));
    actionOut = (aSt == RegReadStatus::Ok && actVal == 1u) ? IdleAction::Shutdown : IdleAction::Sleep;
    return true;
}

std::wstring exeFile(const TestEnv* env = nullptr) {
    if (env && !env->exePathOverride.empty()) return env->exePathOverride;
    wchar_t b[MAX_PATH * 2];
    const DWORD n = GetModuleFileNameW(nullptr, b, (DWORD)(sizeof b / sizeof b[0]));
    return n == 0 || n >= sizeof b / sizeof b[0] ? L"" : std::wstring(b, n);
}
std::wstring exeFolder(const TestEnv* env = nullptr) {
    const std::wstring p = exeFile(env);
    const size_t i = p.find_last_of(L"\\/");
    return i == std::wstring::npos ? L"" : p.substr(0, i);
}

std::wstring unquoteAndExpand(std::wstring s) {
    while (!s.empty() && (s.front() == L' ' || s.front() == L'\t')) s.erase(0, 1);
    while (!s.empty() && (s.back() == L' ' || s.back() == L'\t')) s.pop_back();
    if (s.size() >= 2 && s.front() == L'"' && s.back() == L'"') s = s.substr(1, s.size() - 2);
    if (s.find(L'%') != std::wstring::npos) {
        wchar_t buf[MAX_PATH * 4];
        const DWORD n = ExpandEnvironmentStringsW(s.c_str(), buf, (DWORD)(sizeof buf / sizeof buf[0]));
        if (n > 0 && n < sizeof buf / sizeof buf[0]) s.assign(buf, n - 1);
    }
    return s;
}

std::wstring fullPathNorm(const std::wstring& p) {
    if (p.empty()) return L"";
    wchar_t buf[MAX_PATH * 4];
    const DWORD n = GetFullPathNameW(p.c_str(), (DWORD)(sizeof buf / sizeof buf[0]), buf, nullptr);
    std::wstring r = (n > 0 && n < sizeof buf / sizeof buf[0]) ? std::wstring(buf, n) : p;
    while (r.size() > 3 && (r.back() == L'\\' || r.back() == L'/')) r.pop_back();
    return r;
}

// Resolved file identity comparison (handles quotes, %ENV%, 8.3 short paths, and junctions) — matches setup/install.cpp (B10).
bool sameFilePath(const std::wstring& aIn, const std::wstring& bIn) {
    const std::wstring a = unquoteAndExpand(aIn), b = unquoteAndExpand(bIn);
    if (a.empty() || b.empty()) return false;
    if (_wcsicmp(fullPathNorm(a).c_str(), fullPathNorm(b).c_str()) == 0) return true;
    HANDLE ha = CreateFileW(a.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    HANDLE hb = CreateFileW(b.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (ha == INVALID_HANDLE_VALUE || hb == INVALID_HANDLE_VALUE) {
        if (ha != INVALID_HANDLE_VALUE) CloseHandle(ha);
        if (hb != INVALID_HANDLE_VALUE) CloseHandle(hb);
        return false;
    }
    bool same = false;
    BY_HANDLE_FILE_INFORMATION fa{}, fb{};
    if (GetFileInformationByHandle(ha, &fa) && GetFileInformationByHandle(hb, &fb) &&
        fa.dwVolumeSerialNumber != 0 && fb.dwVolumeSerialNumber != 0 &&
        (fa.nFileIndexHigh != 0 || fa.nFileIndexLow != 0) &&
        (fb.nFileIndexHigh != 0 || fb.nFileIndexLow != 0)) {
        same = fa.dwVolumeSerialNumber == fb.dwVolumeSerialNumber &&
               fa.nFileIndexHigh == fb.nFileIndexHigh && fa.nFileIndexLow == fb.nFileIndexLow;
    } else {
        auto finalOf = [](HANDLE h) -> std::wstring {
            DWORD need = GetFinalPathNameByHandleW(h, nullptr, 0, VOLUME_NAME_DOS);
            if (need == 0 || need >= 32768) return L"";
            std::wstring buf(need, L'\0');
            DWORD got = GetFinalPathNameByHandleW(h, &buf[0], need, VOLUME_NAME_DOS);
            if (got == 0 || got >= need) return L"";
            buf.resize(got);
            while (buf.size() > 3 && (buf.back() == L'\\' || buf.back() == L'/')) buf.pop_back();
            return buf;
        };
        const std::wstring pa = finalOf(ha), pb = finalOf(hb);
        if (!pa.empty() && !pb.empty()) same = _wcsicmp(pa.c_str(), pb.c_str()) == 0;
    }
    CloseHandle(ha);
    CloseHandle(hb);
    return same;
}

uint32_t crc32Update(uint32_t crc, const uint8_t* data, size_t len) {
    static uint32_t tbl[256];
    static bool init = false;
    if (!init) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            tbl[i] = c;
        }
        init = true;
    }
    uint32_t c = crc ^ 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) c = tbl[(c ^ data[i]) & 0xFFu] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

enum class HashRes { Ok, Missing, Blocked };
HashRes hashRegularFile(const std::wstring& path, uint32_t& sizeOut, uint32_t& crcOut, DWORD* errOut = nullptr) {
    sizeOut = 0; crcOut = 0;
    const DWORD attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) {
        const DWORD e = GetLastError();
        if (errOut) *errOut = e;
        return (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) ? HashRes::Missing : HashRes::Blocked;
    }
    if (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) {
        if (errOut) *errOut = ERROR_ACCESS_DENIED;
        return HashRes::Blocked;
    }
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        if (errOut) *errOut = GetLastError();
        return HashRes::Blocked;
    }
    uint8_t buf[16384];
    DWORD got = 0;
    uint64_t total = 0;
    uint32_t crc = 0;
    bool ok = true;
    DWORD readErr = 0;
    for (;;) {
        got = 0;
        if (!ReadFile(h, buf, sizeof buf, &got, nullptr)) {
            ok = false;
            readErr = GetLastError();
            break;
        }
        if (got == 0) break;
        total += got;
        if (total > 0xFFFFFFFFull) { ok = false; readErr = ERROR_FILE_TOO_LARGE; break; }
        crc = crc32Update(crc, buf, got);
    }
    CloseHandle(h);
    if (!ok) { if (errOut) *errOut = readErr; return HashRes::Blocked; }
    sizeOut = (uint32_t)total;
    crcOut = crc;
    return HashRes::Ok;
}

bool readSmallTextFile(const std::wstring& path, std::string& out) {
    out.clear();
    const DWORD attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return false;
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 || sz.QuadPart > 1024 * 1024) { CloseHandle(h); return false; }
    out.resize((size_t)sz.QuadPart);
    DWORD got = 0;
    const bool ok = sz.QuadPart == 0 || (ReadFile(h, &out[0], (DWORD)sz.QuadPart, &got, nullptr) != FALSE && got == (DWORD)sz.QuadPart);
    CloseHandle(h);
    if (!ok) out.clear();
    return ok;
}

bool matchesSaverOwnerFile(const std::wstring& dir, uint32_t sz, uint32_t crc) {
    std::string txt;
    if (!readSmallTextFile(dir + L"\\" + kSaverOwnerFile, txt)) return false;
    unsigned long fsz = 0, fcrc = 0;
    return std::sscanf(txt.c_str(), "MERIDIAN_SAVER_V1\n%lu %lx", &fsz, &fcrc) == 2 &&
           fsz == (unsigned long)sz && fcrc == (unsigned long)crc;
}

bool matchesInstallManifest(const std::wstring& dir, uint32_t sz, uint32_t crc) {
    std::string txt;
    if (!readSmallTextFile(dir + L"\\" + kManifestFile, txt)) return false;
    size_t pos = 0;
    while (pos < txt.size()) {
        size_t end = txt.find('\n', pos);
        if (end == std::string::npos) end = txt.size();
        std::string ln = txt.substr(pos, end - pos);
        if (!ln.empty() && ln.back() == '\r') ln.pop_back();
        pos = end < txt.size() ? end + 1 : txt.size();
        int grp = 0; unsigned long fsz = 0, fcrc = 0; int used = 0;
        if (std::sscanf(ln.c_str(), "FILE %d %lu %lx %n", &grp, &fsz, &fcrc, &used) == 3 && used > 0) {
            const std::string rel = ln.substr((size_t)used);
            if (_stricmp(rel.c_str(), "Meridian.scr") == 0 && fsz == (unsigned long)sz && fcrc == (unsigned long)crc) return true;
        }
    }
    return false;
}

bool writeUniqueAtomicFile(const std::wstring& dir, const wchar_t* leafName, const uint8_t* data, size_t len, DWORD* errOut = nullptr) {
    const std::wstring dst = dir + L"\\" + leafName;
    const DWORD dstAttr = GetFileAttributesW(dst.c_str());
    if (dstAttr != INVALID_FILE_ATTRIBUTES && (dstAttr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) {
        if (errOut) *errOut = ERROR_ACCESS_DENIED;
        return false;
    }
    static std::atomic<unsigned long long> seq{0};
    HANDLE h = INVALID_HANDLE_VALUE;
    std::wstring tmp;
    DWORD err = 0;
    for (int attempt = 0; attempt < 32 && h == INVALID_HANDLE_VALUE; ++attempt) {
        tmp = dir + L"\\.meridian-s-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(++seq) + L".tmp";
        h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            err = GetLastError();
            if (err != ERROR_FILE_EXISTS) { if (errOut) *errOut = err; return false; }
        }
    }
    if (h == INVALID_HANDLE_VALUE) { if (errOut) *errOut = err; return false; }
    size_t done = 0; bool ok = true;
    while (done < len) {
        DWORD w = 0;
        if (!WriteFile(h, data + done, (DWORD)(len - done), &w, nullptr) || !w) { err = GetLastError(); ok = false; break; }
        done += w;
    }
    if (ok && !FlushFileBuffers(h)) { err = GetLastError(); ok = false; }
    CloseHandle(h);
    if (!ok) { DeleteFileW(tmp.c_str()); if (errOut) *errOut = err; return false; }
    if (dstAttr != INVALID_FILE_ATTRIBUTES && (dstAttr & FILE_ATTRIBUTE_READONLY)) SetFileAttributesW(dst.c_str(), FILE_ATTRIBUTE_NORMAL);
    bool moved = false;
    for (int tries = 0; tries < 3 && !moved; ++tries) {
        if (MoveFileExW(tmp.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { moved = true; break; }
        err = GetLastError();
        if (err != ERROR_SHARING_VIOLATION && err != ERROR_ACCESS_DENIED) break;
        Sleep(80);
    }
    if (!moved) { DeleteFileW(tmp.c_str()); if (errOut) *errOut = err; return false; }
    return true;
}

// Windows reads SCRNSAVE.EXE again when it is told the user's settings changed (what Install-ScreenSaver.bat does with rundll32). Not waited for.
void refreshWindowsSaver(const TestEnv* env = nullptr) {
    if (env && env->skipShell) return;
    wchar_t sysDir[MAX_PATH];
    const UINT sn = GetSystemDirectoryW(sysDir, MAX_PATH);
    if (sn == 0 || sn >= MAX_PATH) return;
    const std::wstring app = std::wstring(sysDir, sn) + L"\\rundll32.exe";
    wchar_t cmd[] = L"rundll32.exe user32.dll,UpdatePerUserSystemParameters 1, True";
    STARTUPINFOW si;
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof pi);
    if (CreateProcessW(app.c_str(), cmd, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
}

// Reject a reparse point (junction or symbolic link) on the folder itself before writing or deleting Meridian.scr.
bool isSafeSaverDir(const std::wstring& dir) {
    if (dir.empty()) return false;
    const DWORD attr = GetFileAttributesW(dir.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) return false;
    return (attr & FILE_ATTRIBUTE_DIRECTORY) != 0 && (attr & FILE_ATTRIBUTE_REPARSE_POINT) == 0;
}

// Windows only starts files called .scr: make Meridian.scr (a copy of this exe) beside it, verifying ownership before replacing any
// existing Meridian.scr and using an exclusive unique staging file so user files like Meridian.scr.new are never touched (B02).
bool makeScr(const std::wstring& dir, const std::wstring& exe, const std::wstring& scr, std::wstring* problem) {
    if (!isSafeSaverDir(dir)) {
        if (problem) *problem = L"Meridian cannot install the screen saver into a linked folder (junction or symbolic link). Move Meridian into a regular folder first.";
        return false;
    }
    uint32_t exeSz = 0, exeCrc = 0;
    DWORD exeErr = 0;
    if (hashRegularFile(exe, exeSz, exeCrc, &exeErr) != HashRes::Ok) {
        if (problem) *problem = L"Meridian could not read its own executable to prepare Meridian.scr.";
        return false;
    }

    uint32_t scrSz = 0, scrCrc = 0;
    DWORD scrErr = 0;
    const HashRes hr = hashRegularFile(scr, scrSz, scrCrc, &scrErr);
    if (hr == HashRes::Blocked) {
        if (problem) *problem = L"Meridian could not inspect the existing Meridian.scr in this folder. Close any program using it and try again.";
        return false;
    }
    if (hr == HashRes::Ok) {
        const bool sameAsExe = (scrSz == exeSz && scrCrc == exeCrc);
        const bool owned = sameAsExe || matchesInstallManifest(dir, scrSz, scrCrc) || matchesSaverOwnerFile(dir, scrSz, scrCrc);
        if (!owned) {
            if (problem) *problem = L"An existing Meridian.scr in this folder does not belong to Meridian, so it was kept untouched. Move Meridian into its own folder to use Away.";
            return false;
        }
        if (sameAsExe) {
            char mark[64];
            std::snprintf(mark, sizeof mark, "MERIDIAN_SAVER_V1\n%lu %08lx\n", (unsigned long)exeSz, (unsigned long)exeCrc);
            (void)writeUniqueAtomicFile(dir, kSaverOwnerFile, reinterpret_cast<const uint8_t*>(mark), std::strlen(mark));
            return true;
        }
    }

    // Read exe bytes and write via exclusive CREATE_NEW temp file (never Meridian.scr.new).
    HANDLE he = CreateFileW(exe.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (he == INVALID_HANDLE_VALUE) {
        if (problem) *problem = L"Meridian could not read its own executable to create Meridian.scr.";
        return false;
    }
    std::vector<uint8_t> bytes(exeSz);
    DWORD got = 0;
    size_t readOff = 0;
    bool readOk = true;
    while (readOff < bytes.size()) {
        if (!ReadFile(he, bytes.data() + readOff, (DWORD)(bytes.size() - readOff), &got, nullptr) || !got) { readOk = false; break; }
        readOff += got;
    }
    CloseHandle(he);
    if (!readOk || readOff != bytes.size()) {
        if (problem) *problem = L"Meridian could not read its own executable to create Meridian.scr.";
        return false;
    }

    DWORD wErr = 0;
    if (!writeUniqueAtomicFile(dir, L"Meridian.scr", bytes.data(), bytes.size(), &wErr)) {
        if (problem) *problem = wErr == ERROR_ACCESS_DENIED ? L"Meridian could not write Meridian.scr next to Meridian.exe (access denied). Move the Meridian folder somewhere you can write to."
                                                            : L"Meridian could not write Meridian.scr next to Meridian.exe.";
        return false;
    }
    char mark[64];
    std::snprintf(mark, sizeof mark, "MERIDIAN_SAVER_V1\n%lu %08lx\n", (unsigned long)exeSz, (unsigned long)exeCrc);
    (void)writeUniqueAtomicFile(dir, kSaverOwnerFile, reinterpret_cast<const uint8_t*>(mark), std::strlen(mark));
    return true;
}

void performIdlePowerAction(IdleAction action) {
#ifdef MERIDIAN_DEV
    if (const char* log = std::getenv("MERIDIAN_TEST_SLEEP_LOG")) {     // test builds: write a line instead of really sleeping or shutting down
        if (FILE* f = std::fopen(log, "a")) {
            std::fprintf(f, "%s\n", action == IdleAction::Shutdown ? "SHUTDOWN" : "SLEEP");
            std::fclose(f);
        }
        return;
    }
#endif
    HANDLE token = nullptr;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {      // (normally already allowed for the user; harmless otherwise)
        TOKEN_PRIVILEGES tp;
        ZeroMemory(&tp, sizeof tp);
        if (LookupPrivilegeValueW(nullptr, L"SeShutdownPrivilege", &tp.Privileges[0].Luid)) {
            tp.PrivilegeCount = 1;
            tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
            AdjustTokenPrivileges(token, FALSE, &tp, 0, nullptr, nullptr);
        }
        CloseHandle(token);
    }
    if (action == IdleAction::Shutdown) {
        // Graceful, non-forced shutdown: Windows gives open apps with unsaved work its normal chance to save.
        ExitWindowsEx(EWX_SHUTDOWN | EWX_POWEROFF, SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_MINOR_OTHER | SHTDN_REASON_FLAG_PLANNED);
        return;
    }
    typedef BOOLEAN(WINAPI * SetSuspendStateFn)(BOOLEAN hibernate, BOOLEAN force, BOOLEAN disableWakeEvent);
    if (HMODULE m = LoadLibraryExW(L"powrprof.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        if (auto fn = (SetSuspendStateFn)(void*)GetProcAddress(m, "SetSuspendState")) fn(FALSE, FALSE, FALSE);   // FALSE: sleep, not hibernate; returns when the PC wakes up
        FreeLibrary(m);
    }
}

DWORD lastInputTick() {
    LASTINPUTINFO li;
    ZeroMemory(&li, sizeof li);
    li.cbSize = sizeof li;
    return GetLastInputInfo(&li) ? li.dwTime : 0;
}

// The last line of defence. It watches the keyboard and mouse itself (GetLastInputInfo, no window and no message involved), on a thread of its own,
// so it works even when the main thread is stuck: waiting for a graphics driver that is still waking up, a frame that never finishes, or a
// shutdown that hangs. Windows keeps the screen on a bare grey desktop until the saver has ended, so a saver that lingers is the grey wait a
// person sees. TerminateProcess skips every clean-up (nothing in the saver needs one) and cannot be held up by anything.
static bool pointerWithinSlop(POINT& prev) {
    POINT p;
    if (!GetCursorPos(&p)) return false;
    const bool moved = (p.x != prev.x || p.y != prev.y);
    prev = p;
    const int dx = p.x - (int)g_pointerX.load(std::memory_order_relaxed);
    const int dy = p.y - (int)g_pointerY.load(std::memory_order_relaxed);
    return moved && dx * dx + dy * dy <= kMoveSlop * kMoveSlop;
}

DWORD WINAPI watchdogProc(LPVOID) {
    DWORD base = 0;
    bool haveBase = false;
    ULONGLONG seen = 0;
    POINT prevP{g_pointerX.load(std::memory_order_relaxed), g_pointerY.load(std::memory_order_relaxed)};
    for (;;) {
        Sleep(30);
        const ULONGLONG now = GetTickCount64();
        if (now - g_start < kBaselineMs) { GetCursorPos(&prevP); continue; }
        const DWORD li = lastInputTick();
        if (!haveBase) { base = li; haveBase = true; GetCursorPos(&prevP); continue; }
        if (seen == 0) {
            if (li != base) {
                // ignore tiny sub-slop optical mouse tremor so it never triggers TerminateProcess
                if (pointerWithinSlop(prevP)) { base = li; continue; }
                seen = now;
            }
            continue;
        }
        if (now - seen >= kHardStopMs) TerminateProcess(GetCurrentProcess(), 0);
    }
    return 0;
}

// the same test for the clock window and for the black windows on the other monitors
bool inputMessage(UINT msg, WPARAM wp, LPARAM lp) {
    const bool grace = GetTickCount64() - g_start < kGraceMs;
    switch (msg) {
        case WM_KEYDOWN: case WM_SYSKEYDOWN:
            if (grace || (lp & (1 << 30))) return false;               // a key still held down from the one that started it
            return true;
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_XBUTTONDOWN:
        case WM_LBUTTONDBLCLK: case WM_RBUTTONDBLCLK: case WM_MBUTTONDBLCLK:
        case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL: case 0x0246 /* WM_POINTERDOWN */:
            return !grace;
        case WM_MOUSEMOVE: {
            POINT p;
            if (!GetCursorPos(&p)) return false;
            if (grace) {
                g_pointerX.store(p.x, std::memory_order_relaxed);
                g_pointerY.store(p.y, std::memory_order_relaxed);
                return false;                                          // follow the pointer until things have settled
            }
            const int dx = p.x - (int)g_pointerX.load(std::memory_order_relaxed);
            const int dy = p.y - (int)g_pointerY.load(std::memory_order_relaxed);
            return dx * dx + dy * dy > kMoveSlop * kMoveSlop;          // Windows sends a stray move when a window appears: that is not the user
        }
        case WM_TIMER: {
            if (wp != kTimerId) return false;
            if (GetTickCount64() - g_start < kBaselineMs) return false;
            static POINT timerPrevP = {0, 0};
            if (!g_haveBaseline) { g_lastInput = lastInputTick(); GetCursorPos(&timerPrevP); g_haveBaseline = true; return false; }
            const DWORD li = lastInputTick();
            if (li == g_lastInput) return false;
            if (pointerWithinSlop(timerPrevP)) { g_lastInput = li; return false; }
            return true;                                               // somebody used the keyboard or mouse (even if focus is elsewhere)
        }
        default: return false;
    }
}

LRESULT CALLBACK coverProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_SETCURSOR) { SetCursor(nullptr); return TRUE; }
    if (msg == WM_ERASEBKGND) { RECT r; GetClientRect(hwnd, &r); FillRect((HDC)wp, &r, (HBRUSH)GetStockObject(BLACK_BRUSH)); return 1; }
    if (msg == WM_SYSCOMMAND && (wp & 0xFFF0) == SC_SCREENSAVE) return 0;
    if (inputMessage(msg, wp, lp) && g_clock && !g_closing) { g_closing = true; PostMessageW(g_clock, kLeaveMessage, 0, 0); return 0; }      // the clock window fades out, then goes
    return DefWindowProcW(hwnd, msg, wp, lp);
}

struct Cover { HINSTANCE inst; HMONITOR main; };

BOOL CALLBACK coverMonitor(HMONITOR mon, HDC, LPRECT, LPARAM lp) {
    const Cover* c = (const Cover*)lp;
    if (mon == c->main) return TRUE;
    MONITORINFO mi;
    ZeroMemory(&mi, sizeof mi);
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoW(mon, &mi)) return TRUE;
    HWND w = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"MeridianSaverCover", L"", WS_POPUP,
                             mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                             nullptr, nullptr, c->inst, nullptr);
    if (w) ShowWindow(w, SW_SHOWNOACTIVATE);
    return TRUE;
}

// "/p:1234", "/p 1234", "-c", "/S" ...: the letter after the slash or dash, in lower case, and the number after it (if any)
bool readSwitch(const std::wstring& arg, wchar_t& letter, std::wstring& tail) {
    size_t i = 0;
    if (arg.empty() || (arg[0] != L'/' && arg[0] != L'-')) return false;
    while (i < arg.size() && (arg[i] == L'/' || arg[i] == L'-')) ++i;
    if (i >= arg.size()) return false;
    std::wstring word;
    while (i < arg.size() && arg[i] != L':') word.push_back((wchar_t)std::towlower(arg[i++]));
    if (i < arg.size() && arg[i] == L':') ++i;
    tail = arg.substr(i);
    if (word == L"screensaver" || word == L"saver") { letter = L's'; return true; }      // handy for a shortcut of your own
    if (word.size() != 1) return false;
    letter = word[0];
    return true;
}

} // namespace

Mode modeFromCommandLine(HWND* parent) {
    if (parent) *parent = nullptr;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return Mode::Normal;
    Mode mode = Mode::Normal;
    if (argc >= 2) {
        wchar_t letter = 0;
        std::wstring tail;
        if (readSwitch(argv[1], letter, tail)) {
            if (letter == L's') mode = Mode::Run;
            else if (letter == L'p') mode = Mode::Preview;
            else if (letter == L'c') {
                mode = Mode::Configure;
                if (tail.empty() && argc >= 3) tail = argv[2];
                if (!tail.empty() && parent) *parent = (HWND)(ULONG_PTR)_wcstoui64(tail.c_str(), nullptr, 10);
            } else if (letter == L'a') mode = Mode::Nothing;
        }
    }
    LocalFree(argv);
    if (parent && *parent && !IsWindow(*parent)) *parent = nullptr;
    return mode;
}

bool oneAtATime() {
    HANDLE h = CreateMutexW(nullptr, FALSE, L"Local\\Meridian.ScreenSaver");
    if (!h) return true;                                               // cannot tell: show it
    if (GetLastError() == ERROR_ALREADY_EXISTS) { CloseHandle(h); return false; }
    return true;                                                       // the handle stays open until the process ends
}

void begin(HINSTANCE inst, HWND clock) {
    g_clock = clock;
    g_start = GetTickCount64();
    POINT p0{0, 0};
    if (GetCursorPos(&p0)) {
        g_pointerX.store(p0.x, std::memory_order_relaxed);
        g_pointerY.store(p0.y, std::memory_order_relaxed);
    }
    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = coverProc;
    wc.hInstance = inst;
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = L"MeridianSaverCover";
    RegisterClassExW(&wc);
    Cover c{inst, MonitorFromWindow(clock, MONITOR_DEFAULTTOPRIMARY)};
    EnumDisplayMonitors(nullptr, nullptr, coverMonitor, (LPARAM)&c);
    SetTimer(clock, kTimerId, 250, nullptr);
    if (HANDLE t = CreateThread(nullptr, 0, watchdogProc, nullptr, 0, nullptr)) CloseHandle(t);
    g_startUnbiased = unbiasedMs();
    int sm = 0;
    IdleAction ia = IdleAction::Sleep;
    readIdlePolicy(sm, ia);
    g_sleepMs = (ULONGLONG)sm * 60000ull;
    g_idleAction = ia;
#ifdef MERIDIAN_DEV
    if (const char* t = std::getenv("MERIDIAN_TEST_SLEEP_SECONDS")) g_sleepMs = (ULONGLONG)std::max(0, std::atoi(t)) * 1000ull;     // tests: seconds instead of minutes
    if (const char* a = std::getenv("MERIDIAN_TEST_IDLE_ACTION")) {
        if (_stricmp(a, "shutdown") == 0) g_idleAction = IdleAction::Shutdown;
        else if (_stricmp(a, "sleep") == 0) g_idleAction = IdleAction::Sleep;
    }
#endif
}

bool sleepTick(WPARAM timerId) {
    if (timerId != kTimerId || g_sleepMs == 0 || g_closing) return false;
    if (unbiasedMs() - g_startUnbiased < g_sleepMs) return false;
    g_closing = true;
    g_sleepNow = true;
    return true;
}

bool hasIdleTimer() {
    return g_sleepMs > 0;
}

void finish() {
    if (!g_sleepNow) return;
    g_sleepNow = false;
    performIdlePowerAction(g_idleAction);
}

bool isInput(UINT msg, WPARAM wp, LPARAM lp) {
    if (g_closing) return false;
    if (!inputMessage(msg, wp, lp)) return false;
    g_closing = true;
    return true;
}

void configure(HWND parent) {
    const int pick = MessageBoxW(parent,
        L"The Meridian screen saver shows Meridian just as you left it: the same tab, theme, place and weather.\n\n"
        L"To change any of that, open Meridian, change it there and close it again. How long Windows waits before starting the screen "
        L"saver is set in Windows (Settings > Personalization > Lock screen > Screen saver settings).\n\n"
        L"Open Meridian now?",
        L"Meridian screen saver", MB_OKCANCEL | MB_ICONINFORMATION);
    if (pick != IDOK) return;
    std::wstring target = exeFolder() + L"\\Meridian.exe";
    if (GetFileAttributesW(target.c_str()) == INVALID_FILE_ATTRIBUTES) {
        wchar_t exe[MAX_PATH * 2];
        const DWORD n = GetModuleFileNameW(nullptr, exe, (DWORD)(sizeof exe / sizeof exe[0]));
        if (n == 0 || n >= sizeof exe / sizeof exe[0]) return;
        target.assign(exe, n);
    }
    std::wstring cmd = L"\"" + target + L"\"";                         // launch Meridian.exe (not Meridian.scr) so Start-with-Windows and Away work cleanly
    STARTUPINFOW si;
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof pi);
    if (CreateProcessW(target.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
}

Away readAway(const TestEnv* env) {
    Away a;
    const std::wstring dir = exeFolder(env);
    const std::wstring scr = dir.empty() ? L"" : (dir + L"\\Meridian.scr");
    std::wstring cur, act, wait;
    regGetStr(kDesktopKey, L"SCRNSAVE.EXE", cur, nullptr, env);
    regGetStr(kDesktopKey, L"ScreenSaveActive", act, nullptr, env);
    regGetStr(kDesktopKey, L"ScreenSaveTimeOut", wait, nullptr, env);
    a.on = !scr.empty() && !cur.empty() && sameFilePath(cur, scr) && act != L"0";
    const int m = _wtoi(wait.c_str()) / 60;
    if (m >= 1) a.minutes = m;
    readIdlePolicy(a.sleepMinutes, a.idleAction, env);
    return a;
}

void setAwayMinutes(int minutes, const TestEnv* env) {
    minutes = std::max(kAwayMinMinutes, std::min(kAwayMaxMinutes, minutes));
    if (env && env->skipShell) {
        regSetStr(kDesktopKey, L"ScreenSaveTimeOut", std::to_wstring(minutes * 60), REG_SZ, env);
        return;
    }
    if (!SystemParametersInfoW(SPI_SETSCREENSAVETIMEOUT, (UINT)(minutes * 60), nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE))
        regSetStr(kDesktopKey, L"ScreenSaveTimeOut", std::to_wstring(minutes * 60), REG_SZ, env);
}

bool setIdlePolicy(int minutes, IdleAction action, const TestEnv* env) {
    // Snapshot prior values so any partial write failure restores the exact previous pair (never a torn action+timeout) (B01).
    DWORD prevPol = 0, prevMin = 0, prevAct = 0;
    const RegReadStatus pSt = regGetDwordStatus(kSaverKey, L"IdlePolicy", prevPol, env);
    const RegReadStatus mSt = regGetDwordStatus(kSaverKey, L"SleepAfterMinutes", prevMin, env);
    const RegReadStatus aSt = regGetDwordStatus(kSaverKey, L"IdleAction", prevAct, env);

    if (minutes <= 0) {
        // Atomically disarm IdlePolicy first so the saver can never observe a stale armed action/timeout.
        if (!regSetDword(kSaverKey, L"IdlePolicy", encodeIdlePolicy(0, IdleAction::Sleep), env)) return false;
        const bool dMin = regDelValue(kSaverKey, L"SleepAfterMinutes", env);
        const bool dAct = regDelValue(kSaverKey, L"IdleAction", env);
        if (!dMin || !dAct) return false; // IdlePolicy remains safely disarmed on disk!
        return regDelValue(kSaverKey, L"IdlePolicy", env);
    }

    const int clamped = std::max(kSleepMinMinutes, std::min(kSleepMaxMinutes, minutes));
    const DWORD nextPol = encodeIdlePolicy(clamped, action);
    if (!regSetDword(kSaverKey, L"IdlePolicy", nextPol, env)) return false;

    const bool okMin = regSetDword(kSaverKey, L"SleepAfterMinutes", (DWORD)clamped, env);
    const bool okAct = okMin && regSetDword(kSaverKey, L"IdleAction", action == IdleAction::Shutdown ? 1u : 0u, env);
    if (okMin && okAct) return true;

    // Roll back to the complete prior pair (or safely disarm IdlePolicy if restoration itself fails).
    bool polRestored = false;
    if (pSt == RegReadStatus::Ok) polRestored = regSetDword(kSaverKey, L"IdlePolicy", prevPol, env);
    else if (pSt == RegReadStatus::Missing) polRestored = regDelValue(kSaverKey, L"IdlePolicy", env);
    if (!polRestored) (void)regSetDword(kSaverKey, L"IdlePolicy", encodeIdlePolicy(0, IdleAction::Sleep), env);
    if (mSt == RegReadStatus::Ok) (void)regSetDword(kSaverKey, L"SleepAfterMinutes", prevMin, env);
    else if (mSt == RegReadStatus::Missing) (void)regDelValue(kSaverKey, L"SleepAfterMinutes", env);
    if (aSt == RegReadStatus::Ok) (void)regSetDword(kSaverKey, L"IdleAction", prevAct, env);
    else if (aSt == RegReadStatus::Missing) (void)regDelValue(kSaverKey, L"IdleAction", env);
    return false;
}

void setSleepAfter(int minutes) {
    int curMin = 0; IdleAction curAct = IdleAction::Sleep;
    readIdlePolicy(curMin, curAct);
    (void)setIdlePolicy(minutes, curAct);
}

void setIdleAction(IdleAction action) {
    int curMin = 0; IdleAction curAct = IdleAction::Sleep;
    readIdlePolicy(curMin, curAct);
    if (curMin <= 0) return;
    (void)setIdlePolicy(curMin, action);
}

bool setAway(bool on, int minutes, std::wstring* problem, const TestEnv* env) {
    const std::wstring exe = exeFile(env), dir = exeFolder(env), scr = dir.empty() ? L"" : (dir + L"\\Meridian.scr");
    if (dir.empty() || exe.empty()) { if (problem) *problem = L"Meridian could not find its own folder."; return false; }
    std::wstring cur, prevAct, prevWait;
    DWORD curType = REG_SZ;
    const RegReadStatus curSt = regGetStrStatus(kDesktopKey, L"SCRNSAVE.EXE", cur, &curType, env);
    if (curSt == RegReadStatus::Error) {
        if (problem) *problem = L"Windows denied reading the current screen saver setting.";
        return false;
    }
    const bool hadCur = (curSt == RegReadStatus::Ok);
    const bool hadAct = regGetStr(kDesktopKey, L"ScreenSaveActive", prevAct, nullptr, env);
    const bool hadWait = regGetStr(kDesktopKey, L"ScreenSaveTimeOut", prevWait, nullptr, env);

    if (on) {
        if (!makeScr(dir, exe, scr, problem)) return false;
        // Preserve an existing pre-Meridian backup when enabling Away from a newer/moved Meridian folder while Windows
        // still points SCRNSAVE.EXE at an older Meridian installation's Meridian.scr (either owned by Meridian or removed).
        auto isPriorMeridianInstallScr = [&]() -> bool {
            std::wstring saved;
            if (!regGetStr(kBackupKey, L"Saved", saved, nullptr, env) || saved != L"1") return false;
            const std::wstring curExp = unquoteAndExpand(cur);
            if (curExp.empty()) return false;
            const size_t sl = curExp.find_last_of(L"\\/");
            const std::wstring leaf = (sl == std::wstring::npos) ? curExp : curExp.substr(sl + 1);
            if (_wcsicmp(leaf.c_str(), L"Meridian.scr") != 0) return false;
            const DWORD attr = GetFileAttributesW(curExp.c_str());
            if (attr == INVALID_FILE_ATTRIBUTES) {
                const DWORD e = GetLastError();
                return e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND;
            }
            if ((attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) || sl == std::wstring::npos) return false;
            const std::wstring oldDir = curExp.substr(0, sl);
            uint32_t scrSz = 0, scrCrc = 0;
            if (hashRegularFile(curExp, scrSz, scrCrc) != HashRes::Ok) return false;
            uint32_t exeSz = 0, exeCrc = 0;
            const bool sameAsOldExe = (hashRegularFile(oldDir + L"\\Meridian.exe", exeSz, exeCrc) == HashRes::Ok && exeSz == scrSz && exeCrc == scrCrc);
            return sameAsOldExe || matchesInstallManifest(oldDir, scrSz, scrCrc) || matchesSaverOwnerFile(oldDir, scrSz, scrCrc);
        };
        // B10: Compare full resolved file identity (never basename alone) so an external unowned Meridian.scr is still backed up and restored!
        const bool savingPrior = !sameFilePath(cur, scr) && !isPriorMeridianInstallScr();
        if (savingPrior) {
            regDelTree(kBackupKey, env);
            bool bkOk = regSetStr(kBackupKey, L"Saved", L"1", REG_SZ, env);
            if (bkOk && !cur.empty()) {
                bkOk = regSetStr(kBackupKey, L"Scr", cur, REG_SZ, env) &&
                       regSetStr(kBackupKey, L"ScrType", curType == REG_EXPAND_SZ ? L"REG_EXPAND_SZ" : L"REG_SZ", REG_SZ, env);
            }
            if (bkOk && !prevAct.empty()) bkOk = regSetStr(kBackupKey, L"Active", prevAct, REG_SZ, env);
            if (bkOk && !prevWait.empty()) bkOk = regSetStr(kBackupKey, L"Wait", prevWait, REG_SZ, env);
            if (!bkOk) {
                regDelTree(kBackupKey, env);
                if (problem) *problem = L"Windows rejected saving your previous screen saver backup.";
                return false;
            }
        }
        const std::wstring timeoutStr = std::to_wstring(std::max(kAwayMinMinutes, std::min(kAwayMaxMinutes, minutes)) * 60);
        const bool ok = regSetStr(kDesktopKey, L"SCRNSAVE.EXE", scr, REG_SZ, env) &&
                        regSetStr(kDesktopKey, L"ScreenSaveActive", L"1", REG_SZ, env) &&
                        regSetStr(kDesktopKey, L"ScreenSaveTimeOut", timeoutStr, REG_SZ, env);
        if (!ok) {
            bool restored = true;
            if (hadCur && !cur.empty()) restored &= regSetStr(kDesktopKey, L"SCRNSAVE.EXE", cur, curType == REG_EXPAND_SZ ? REG_EXPAND_SZ : REG_SZ, env);
            else restored &= regDelValue(kDesktopKey, L"SCRNSAVE.EXE", env);
            if (hadAct) restored &= regSetStr(kDesktopKey, L"ScreenSaveActive", prevAct, REG_SZ, env);
            else restored &= regDelValue(kDesktopKey, L"ScreenSaveActive", env);
            if (hadWait) restored &= regSetStr(kDesktopKey, L"ScreenSaveTimeOut", prevWait, REG_SZ, env);
            else restored &= regDelValue(kDesktopKey, L"ScreenSaveTimeOut", env);
            if (savingPrior && restored) regDelTree(kBackupKey, env);
            if (problem) *problem = L"Windows rejected enabling the Meridian screen saver.";
            return false;
        }
        if (!env || !env->skipShell) {
            SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, TRUE, nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
            SystemParametersInfoW(SPI_SETSCREENSAVETIMEOUT, (UINT)(std::max(kAwayMinMinutes, std::min(kAwayMaxMinutes, minutes)) * 60), nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
        }
        refreshWindowsSaver(env);
        return true;
    }

    if (sameFilePath(cur, scr)) {                          // only while Windows still points at THIS copy of Meridian.scr
        std::wstring saved, was, wasType, act, wait;
        regGetStr(kBackupKey, L"Saved", saved, nullptr, env);
        bool ok = true;
        if (saved == L"1") {
            regGetStr(kBackupKey, L"Scr", was, nullptr, env);
            regGetStr(kBackupKey, L"ScrType", wasType, nullptr, env);
            regGetStr(kBackupKey, L"Active", act, nullptr, env);
            regGetStr(kBackupKey, L"Wait", wait, nullptr, env);
            if (!was.empty()) ok &= regSetStr(kDesktopKey, L"SCRNSAVE.EXE", was, wasType == L"REG_EXPAND_SZ" ? REG_EXPAND_SZ : REG_SZ, env);
            else ok &= regDelValue(kDesktopKey, L"SCRNSAVE.EXE", env);
            ok &= regSetStr(kDesktopKey, L"ScreenSaveActive", act.empty() ? L"0" : act, REG_SZ, env);
            if (!wait.empty()) ok &= regSetStr(kDesktopKey, L"ScreenSaveTimeOut", wait, REG_SZ, env);
        } else {
            ok &= regDelValue(kDesktopKey, L"SCRNSAVE.EXE", env);
            ok &= regSetStr(kDesktopKey, L"ScreenSaveActive", L"0", REG_SZ, env);
        }
        if (!ok) {
            if (problem) *problem = L"Windows rejected restoring your earlier screen saver setting.";
            return false;
        }
        if (!env || !env->skipShell) {
            const BOOL restoreAct = (saved == L"1" && !was.empty() && act != L"0") ? TRUE : FALSE;
            SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, (UINT)restoreAct, nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
            if (saved == L"1" && !wait.empty()) {
                const int wSec = _wtoi(wait.c_str());
                if (wSec > 0) SystemParametersInfoW(SPI_SETSCREENSAVETIMEOUT, (UINT)wSec, nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
            }
        }
        refreshWindowsSaver(env);
        regDelTree(kBackupKey, env);
    }
    return true;
}

static void removeOwnedSaverFiles(const std::wstring& dir, const std::wstring& exe, const std::wstring& scr) {
    if (!isSafeSaverDir(dir)) return;
    uint32_t exeSz = 0, exeCrc = 0;
    const bool haveExe = (hashRegularFile(exe, exeSz, exeCrc) == HashRes::Ok);
    uint32_t scrSz = 0, scrCrc = 0;
    const HashRes hr = hashRegularFile(scr, scrSz, scrCrc);
    if (hr == HashRes::Ok) {
        const bool owned = (haveExe && scrSz == exeSz && scrCrc == exeCrc) ||
                           matchesInstallManifest(dir, scrSz, scrCrc) ||
                           matchesSaverOwnerFile(dir, scrSz, scrCrc);
        if (owned) DeleteFileW(scr.c_str());
    }
    const std::wstring ownerPath = dir + L"\\" + kSaverOwnerFile;
    std::string txt;
    if (readSmallTextFile(ownerPath, txt) && txt.rfind("MERIDIAN_SAVER_V1\n", 0) == 0) {
        DeleteFileW(ownerPath.c_str());
    }
}

CliResult cliInstall(const wchar_t* minutesArg, const TestEnv* env) {
    CliResult r;
    int minutes = 5;
    if (minutesArg && *minutesArg) {
        std::wstring s(minutesArg);
        while (!s.empty() && (s.front() == L' ' || s.front() == L'\t')) s.erase(0, 1);
        while (!s.empty() && (s.back() == L' ' || s.back() == L'\t')) s.pop_back();
        if (!s.empty()) {
            bool allDigits = true;
            for (wchar_t c : s) if (c < L'0' || c > L'9') { allDigits = false; break; }
            if (!allDigits) {
                r.notice = L"That is not a number of minutes, so 5 is used.";
                minutes = 5;
            } else {
                size_t nz = 0;
                while (nz + 1 < s.size() && s[nz] == L'0') ++nz;
                const std::wstring trimmed = s.substr(nz);
                unsigned long long val = 0;
                for (wchar_t c : trimmed) {
                    val = val * 10ull + (unsigned long long)(c - L'0');
                    if (val > 999ull) break;
                }
                if (val < (unsigned long long)kAwayMinMinutes) {
                    r.notice = L"That is not a number of minutes, so 5 is used.";
                    minutes = 5;
                } else if (val > (unsigned long long)kAwayMaxMinutes) {
                    r.notice = L"The wait can be 1 to 60 minutes, so 60 is used.";
                    minutes = kAwayMaxMinutes;
                } else {
                    minutes = (int)val;
                }
            }
        }
    }
    r.minutes = minutes;
    std::wstring problem;
    if (!setAway(true, minutes, &problem, env)) {
        r.ok = false;
        r.message = problem.empty() ? L"Windows would not take the setting. You can still pick it by hand: right-click Meridian.scr and choose Install." : problem;
        return r;
    }
    r.ok = true;
    r.wasOurs = true;
    r.message = L"Done. Windows will start the Meridian screen saver after " + std::to_wstring(minutes) + L" minutes without keyboard or mouse use.";
    return r;
}

CliResult cliRemove(const TestEnv* env) {
    CliResult r;
    const std::wstring exe = exeFile(env), dir = exeFolder(env), scr = dir.empty() ? L"" : (dir + L"\\Meridian.scr");
    if (dir.empty() || exe.empty()) {
        r.ok = false;
        r.message = L"Meridian could not find its own folder.";
        return r;
    }
    std::wstring cur;
    const RegReadStatus curSt = regGetStrStatus(kDesktopKey, L"SCRNSAVE.EXE", cur, nullptr, env);
    if (curSt == RegReadStatus::Error) {
        r.ok = false;
        r.message = L"Windows denied reading the current screen saver setting.";
        return r;
    }
    if (curSt != RegReadStatus::Ok || !sameFilePath(cur, scr)) {
        r.ok = true;
        r.wasOurs = false;
        r.message = L"Windows is not set to use this Meridian screen saver, so no setting was changed.";
        return r;
    }
    std::wstring saved;
    regGetStr(kBackupKey, L"Saved", saved, nullptr, env);
    const bool hadBackup = (saved == L"1");

    std::wstring problem;
    if (!setAway(false, 0, &problem, env)) {
        r.ok = false;
        r.wasOurs = true;
        r.message = problem.empty() ? L"Windows rejected restoring your earlier screen saver setting." : problem;
        return r;
    }
    (void)setIdlePolicy(0, IdleAction::Sleep, env);
    removeOwnedSaverFiles(dir, exe, scr);
    r.ok = true;
    r.wasOurs = true;
    r.restoredBackup = hadBackup;
    r.message = hadBackup
        ? L"Windows no longer starts the Meridian screen saver, and your earlier screen saver settings are back."
        : L"Windows no longer starts the Meridian screen saver. To use another one: Settings, Personalization, Lock screen, Screen saver settings.";
    return r;
}

} // namespace saver
