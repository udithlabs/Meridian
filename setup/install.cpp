#include "install.h"
#include "pathcheck.h"
#include "../src/weather.h"
#include "../src/saver.h"
#include <shlobj.h>
#include <shobjidl.h>
#include <knownfolders.h>
#include <ktmw32.h>
#include <tlhelp32.h>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <cstdio>
#include <set>
#include <vector>
#include <algorithm>

namespace inst {

// ------------------------------------------------------------------ the places and names (the same ones the 2.6.x setup and Install-ScreenSaver.bat use)
static const wchar_t* UNINSTALL_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Meridian";
static const wchar_t* RUN_KEY       = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t* DESKTOP_KEY   = L"Control Panel\\Desktop";
static const wchar_t* BACKUP_KEY    = L"Software\\Meridian\\ScreenSaverBackup";
static const wchar_t* APP_KEY       = L"Software\\Meridian";
static const wchar_t* SAVER_KEY     = L"Software\\Meridian\\Saver";      // SleepAfterMinutes lives here; Meridian reads it when it runs as the screen saver
static const char* APP_VERSION      = "3.0.5.7";
static const wchar_t* APP_CODENAME  = L"Zenith";

// ------------------------------------------------------------------ small helpers
static std::string narrow(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return "";
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}
std::wstring widen(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}
bool pathsEqual(const std::wstring& a, const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(), (int)a.size(), b.c_str(), (int)b.size(), TRUE) == CSTR_EQUAL;
}
bool fileExists(const std::wstring& p) { DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
bool dirExists(const std::wstring& p) { DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
enum class DirectoryMatch { same, different, unknown };

struct DirIdentity {
    bool has128 = false;
    FILE_ID_INFO id128{};
    bool has64 = false;
    DWORD vol64 = 0, hi64 = 0, lo64 = 0;
    std::wstring finalPath;
};

static std::wstring trimSlash(std::wstring s) { while (s.size() > 3 && (s.back() == L'\\' || s.back() == L'/')) s.pop_back(); return s; }

static bool getDirIdentity(const std::wstring& path, DirIdentity& out) {
    out = DirIdentity{};
    HANDLE h = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    FILE_ID_INFO id{};
    const FILE_ID_128 zero{};
    if (GetFileInformationByHandleEx(h, FileIdInfo, &id, sizeof id) &&
        id.VolumeSerialNumber != 0 &&
        memcmp(&id.FileId, &zero, sizeof zero) != 0) {
        out.has128 = true;
        out.id128 = id;
    }
    BY_HANDLE_FILE_INFORMATION fi{};
    if (GetFileInformationByHandle(h, &fi) && fi.dwVolumeSerialNumber != 0 &&
        (fi.nFileIndexHigh != 0 || fi.nFileIndexLow != 0)) {
        out.has64 = true;
        out.vol64 = fi.dwVolumeSerialNumber;
        out.hi64 = fi.nFileIndexHigh;
        out.lo64 = fi.nFileIndexLow;
    }
    DWORD need = GetFinalPathNameByHandleW(h, nullptr, 0, VOLUME_NAME_DOS);
    if (need > 0 && need < 32768) {
        std::wstring buf(need, L'\0');
        DWORD got = GetFinalPathNameByHandleW(h, &buf[0], need, VOLUME_NAME_DOS);
        if (got > 0 && got < need) {
            buf.resize(got);
            out.finalPath = trimSlash(buf);
        }
    }
    CloseHandle(h);
    return out.has128 || out.has64 || !out.finalPath.empty();
}

static DirectoryMatch compareDirectories(const std::wstring& aIn, const std::wstring& bIn) {
    const std::wstring a = trimSlash(aIn), b = trimSlash(bIn);
    if (pathsEqual(a, b)) return DirectoryMatch::same;
    DirIdentity left, right;
    if (!getDirIdentity(a, left) || !getDirIdentity(b, right)) return DirectoryMatch::unknown;
    if (left.has128 && right.has128) {
        return left.id128.VolumeSerialNumber == right.id128.VolumeSerialNumber &&
               memcmp(&left.id128.FileId, &right.id128.FileId, sizeof left.id128.FileId) == 0
            ? DirectoryMatch::same : DirectoryMatch::different;
    }
    if (left.has64 && right.has64) {
        return left.vol64 == right.vol64 && left.hi64 == right.hi64 && left.lo64 == right.lo64
            ? DirectoryMatch::same : DirectoryMatch::different;
    }
    if (!left.finalPath.empty() && !right.finalPath.empty()) {
        return pathsEqual(left.finalPath, right.finalPath) ? DirectoryMatch::same : DirectoryMatch::different;
    }
    return DirectoryMatch::unknown;
}

bool sameInstallDir(const std::wstring& a, const std::wstring& b) {
    if (a.empty() || b.empty()) return false;
    return compareDirectories(a, b) == DirectoryMatch::same;
}

static std::wstring canonicalFilePath(const std::wstring& p) {
    if (p.empty()) return L"";
    wchar_t full[4096]{};
    DWORD n = GetFullPathNameW(p.c_str(), 4096, full, nullptr);
    std::wstring s = (n > 0 && n < 4096) ? std::wstring(full, n) : p;
    wchar_t lng[4096]{};
    DWORD ln = GetLongPathNameW(s.c_str(), lng, 4096);
    if (ln > 0 && ln < 4096) s.assign(lng, ln);
    return trimSlash(s);
}

static bool sameFilePath(const std::wstring& a, const std::wstring& b) {
    if (a.empty() || b.empty()) return false;
    if (pathsEqual(a, b)) return true;
    const std::wstring ca = canonicalFilePath(a), cb = canonicalFilePath(b);
    if (pathsEqual(ca, cb)) return true;
    HANDLE ha = CreateFileW(ca.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (ha == INVALID_HANDLE_VALUE) return false;
    HANDLE hb = CreateFileW(cb.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hb == INVALID_HANDLE_VALUE) { CloseHandle(ha); return false; }
    bool same = false;
    FILE_ID_INFO ida{}, idb{};
    const FILE_ID_128 zero{};
    const bool has128A = GetFileInformationByHandleEx(ha, FileIdInfo, &ida, sizeof ida) != FALSE &&
                         ida.VolumeSerialNumber != 0 && memcmp(&ida.FileId, &zero, sizeof zero) != 0;
    const bool has128B = GetFileInformationByHandleEx(hb, FileIdInfo, &idb, sizeof idb) != FALSE &&
                         idb.VolumeSerialNumber != 0 && memcmp(&idb.FileId, &zero, sizeof zero) != 0;
    if (has128A && has128B) {
        same = ida.VolumeSerialNumber == idb.VolumeSerialNumber &&
               memcmp(&ida.FileId, &idb.FileId, sizeof ida.FileId) == 0;
    } else {
        BY_HANDLE_FILE_INFORMATION fa{}, fb{};
        const bool has64A = GetFileInformationByHandle(ha, &fa) != FALSE && fa.dwVolumeSerialNumber != 0 &&
                            (fa.nFileIndexHigh != 0 || fa.nFileIndexLow != 0);
        const bool has64B = GetFileInformationByHandle(hb, &fb) != FALSE && fb.dwVolumeSerialNumber != 0 &&
                            (fb.nFileIndexHigh != 0 || fb.nFileIndexLow != 0);
        if (has64A && has64B) {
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
                return trimSlash(buf);
            };
            const std::wstring pa = finalOf(ha), pb = finalOf(hb);
            if (!pa.empty() && !pb.empty()) same = pathsEqual(pa, pb);
        }
    }
    CloseHandle(ha);
    CloseHandle(hb);
    return same;
}

static std::wstring unquotePath(std::wstring s) {
    while (!s.empty() && (s.front() == L' ' || s.front() == L'\t')) s.erase(0, 1);
    while (!s.empty() && (s.back() == L' ' || s.back() == L'\t')) s.pop_back();
    if (s.size() >= 2 && s.front() == L'"' && s.back() == L'"') s = s.substr(1, s.size() - 2);
    return s;
}

std::wstring exeName(const std::wstring& p) { size_t i = p.find_last_of(L"\\/"); return i == std::wstring::npos ? p : p.substr(i + 1); }
std::wstring parentDir(const std::wstring& p) {
    size_t i = p.find_last_of(L"\\/");
    if (i == std::wstring::npos) return L"";
    if (i == 2 && p[1] == L':') return p.substr(0, 3); // preserve drive root "C:\" instead of drive-relative "C:"
    return p.substr(0, i);
}
static std::wstring envVar(const wchar_t* n) {
    wchar_t buf[MAX_PATH * 2]; DWORD k = GetEnvironmentVariableW(n, buf, MAX_PATH * 2);
    return k > 0 && k < MAX_PATH * 2 ? std::wstring(buf, k) : L"";
}
std::wstring defaultDir() {
    std::wstring b = envVar(L"LOCALAPPDATA");
    if (b.empty()) b = envVar(L"USERPROFILE") + L"\\AppData\\Local";
    return b + L"\\Programs\\Meridian";
}
std::wstring settingsFolder(bool local) {
    std::wstring b = envVar(local ? L"LOCALAPPDATA" : L"APPDATA");
    return b.empty() ? L"" : b + L"\\Meridian";
}
static std::wstring knownFolder(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr; std::wstring r;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p)) && p) r = p;
    if (p) CoTaskMemFree(p);
    return r;
}
static std::wstring lastErrorText(DWORD e) {
    switch (e) {
        case ERROR_ACCESS_DENIED: return L"Windows did not allow it (access denied)";
        case ERROR_SHARING_VIOLATION: return L"another program is using the file";
        case ERROR_DISK_FULL: case ERROR_HANDLE_DISK_FULL: return L"the disk is full";
        case ERROR_PATH_NOT_FOUND: return L"the folder could not be created";
        default: { wchar_t b[48]; swprintf(b, 48, L"Windows error %lu", (unsigned long)e); return b; }
    }
}

bool processMatchesInstallDir(const std::wstring& procExePath, const std::wstring& targetDir) {
    const std::wstring pDir = trimSlash(parentDir(procExePath));
    const std::wstring tDir = trimSlash(targetDir);
    if (pDir.empty() || tDir.empty()) return false;
    return compareDirectories(pDir, tDir) == DirectoryMatch::same;
}

// ------------------------------------------------------------------ registry (with optional offline test hooks)
static RegReadStatus regGetStatus(const wchar_t* key, const wchar_t* name, std::wstring& out, DWORD* typeOut = nullptr, const RegOps* ops = nullptr) {
    out.clear();
    if (ops && ops->getStrStatus) return ops->getStrStatus(key, name, out, typeOut);
    if (ops && ops->getStr) {
        SetLastError(ERROR_SUCCESS);
        if (ops->getStr(key, name, out, typeOut)) return RegReadStatus::Ok;
        const DWORD le = GetLastError();
        if (le != ERROR_SUCCESS && le != ERROR_FILE_NOT_FOUND && le != ERROR_PATH_NOT_FOUND) return RegReadStatus::Error;
        return RegReadStatus::Missing;
    }
    HKEY k = nullptr;
    const LONG openR = RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_QUERY_VALUE, &k);
    if (openR == ERROR_FILE_NOT_FOUND || openR == ERROR_PATH_NOT_FOUND) return RegReadStatus::Missing;
    if (openR != ERROR_SUCCESS) return RegReadStatus::Error;
    wchar_t buf[2048]; DWORD sz = sizeof(buf) - 2, type = 0;
    const LONG r = RegQueryValueExW(k, name, nullptr, &type, (LPBYTE)buf, &sz);
    RegCloseKey(k);
    if (r == ERROR_FILE_NOT_FOUND || r == ERROR_PATH_NOT_FOUND) return RegReadStatus::Missing;
    if (r != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) return RegReadStatus::Error;
    buf[sz / 2] = 0; out = buf;
    if (typeOut) *typeOut = type;
    return RegReadStatus::Ok;
}
static bool regGet(const wchar_t* key, const wchar_t* name, std::wstring& out, DWORD* typeOut = nullptr, const RegOps* ops = nullptr) {
    return regGetStatus(key, name, out, typeOut, ops) == RegReadStatus::Ok;
}
static bool regSet(const wchar_t* key, const wchar_t* name, const std::wstring& v, DWORD type = REG_SZ, const RegOps* ops = nullptr) {
    if (ops && ops->setStr) return ops->setStr(key, name, v, type);
    HKEY k; if (RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) return false;
    LONG r = RegSetValueExW(k, name, 0, type == REG_EXPAND_SZ ? REG_EXPAND_SZ : REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * 2));
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}
static RegReadStatus regGetDwordStatus(const wchar_t* key, const wchar_t* name, DWORD& out, const RegOps* ops = nullptr) {
    out = 0;
    if (ops && ops->getDwordStatus) return ops->getDwordStatus(key, name, out);
    if (ops && ops->getDword) {
        SetLastError(ERROR_SUCCESS);
        if (ops->getDword(key, name, out)) return RegReadStatus::Ok;
        const DWORD le = GetLastError();
        if (le != ERROR_SUCCESS && le != ERROR_FILE_NOT_FOUND && le != ERROR_PATH_NOT_FOUND) return RegReadStatus::Error;
        return RegReadStatus::Missing;
    }
    HKEY k = nullptr;
    const LONG openR = RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_QUERY_VALUE, &k);
    if (openR == ERROR_FILE_NOT_FOUND || openR == ERROR_PATH_NOT_FOUND) return RegReadStatus::Missing;
    if (openR != ERROR_SUCCESS) return RegReadStatus::Error;
    DWORD v = 0, sz = 4, type = 0;
    const LONG r = RegQueryValueExW(k, name, nullptr, &type, (LPBYTE)&v, &sz);
    RegCloseKey(k);
    if (r == ERROR_FILE_NOT_FOUND || r == ERROR_PATH_NOT_FOUND) return RegReadStatus::Missing;
    if (r != ERROR_SUCCESS || type != REG_DWORD) return RegReadStatus::Error;
    out = v;
    return RegReadStatus::Ok;
}
static bool regGetDword(const wchar_t* key, const wchar_t* name, DWORD& out, const RegOps* ops = nullptr) {
    return regGetDwordStatus(key, name, out, ops) == RegReadStatus::Ok;
}
static bool regSetDword(const wchar_t* key, const wchar_t* name, DWORD v, const RegOps* ops = nullptr) {
    if (ops && ops->setDword) return ops->setDword(key, name, v);
    HKEY k; if (RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) return false;
    LONG r = RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE*)&v, 4);
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}
static bool regDelValue(const wchar_t* key, const wchar_t* name, const RegOps* ops = nullptr) {
    if (ops && ops->delValue) {
        ops->delValue(key, name);
        std::wstring chk;
        DWORD dchk = 0;
        return regGetStatus(key, name, chk, nullptr, ops) == RegReadStatus::Missing &&
               regGetDwordStatus(key, name, dchk, ops) == RegReadStatus::Missing;
    }
    HKEY k;
    LONG openR = RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_SET_VALUE, &k);
    if (openR == ERROR_FILE_NOT_FOUND || openR == ERROR_PATH_NOT_FOUND) return true;
    if (openR != ERROR_SUCCESS) return false;
    LONG r = RegDeleteValueW(k, name);
    RegCloseKey(k);
    return r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND;
}

// B01: Atomic idle power action + timeout persistence using single-DWORD `IdlePolicy` (with legacy mirror sync & rollback).
static bool readSetupIdlePolicy(bool& sleepOut, int& minutesOut, bool& shutOut, const RegOps* ops = nullptr) {
    sleepOut = false;
    minutesOut = 60;
    shutOut = false;
    DWORD pol = 0;
    const RegReadStatus pSt = regGetDwordStatus(SAVER_KEY, L"IdlePolicy", pol, ops);
    if (pSt == RegReadStatus::Error) return false;
    if (pSt == RegReadStatus::Ok) {
        int m = 0;
        saver::IdleAction act = saver::IdleAction::Sleep;
        if (!saver::decodeIdlePolicy(pol, m, act)) return false;
        if (m > 0) {
            sleepOut = true;
            minutesOut = m;
            shutOut = (act == saver::IdleAction::Shutdown);
        }
        return true;
    }
    // Legacy fallback ONLY when IdlePolicy is missing: verify both values; disarm fail-safe on error or corrupt value.
    DWORD sl = 0, actMode = 0;
    const RegReadStatus mSt = regGetDwordStatus(SAVER_KEY, L"SleepAfterMinutes", sl, ops);
    const RegReadStatus aSt = regGetDwordStatus(SAVER_KEY, L"IdleAction", actMode, ops);
    if (mSt == RegReadStatus::Error || aSt == RegReadStatus::Error) return false;
    if (mSt == RegReadStatus::Missing || sl == 0) return true;
    if (aSt == RegReadStatus::Ok && actMode != 0u && actMode != 1u) return false;
    sleepOut = true;
    minutesOut = std::max(kSleepMin, std::min(kSleepMax, (int)sl));
    shutOut = (aSt == RegReadStatus::Ok && actMode == 1u);
    return true;
}

static bool writeSetupIdlePolicy(bool enable, int minutes, bool shutdown, const RegOps* ops = nullptr) {
    DWORD prevPol = 0, prevMin = 0, prevAct = 0;
    const RegReadStatus pSt = regGetDwordStatus(SAVER_KEY, L"IdlePolicy", prevPol, ops);
    const RegReadStatus mSt = regGetDwordStatus(SAVER_KEY, L"SleepAfterMinutes", prevMin, ops);
    const RegReadStatus aSt = regGetDwordStatus(SAVER_KEY, L"IdleAction", prevAct, ops);

    if (!enable) {
        // Disarm IdlePolicy atomically first so an interrupted or rejected legacy deletion can never leave an early shutdown armed.
        const bool hadAny = (pSt != RegReadStatus::Missing) || (mSt != RegReadStatus::Missing) || (aSt != RegReadStatus::Missing);
        if (hadAny && !regSetDword(SAVER_KEY, L"IdlePolicy", saver::encodeIdlePolicy(0, saver::IdleAction::Sleep), ops)) {
            return false;
        }
        const bool dMin = regDelValue(SAVER_KEY, L"SleepAfterMinutes", ops);
        const bool dAct = regDelValue(SAVER_KEY, L"IdleAction", ops);
        if (!dMin || !dAct) return false; // IdlePolicy stays disarmed on disk!
        return regDelValue(SAVER_KEY, L"IdlePolicy", ops);
    }

    const int clamped = std::max(kSleepMin, std::min(kSleepMax, minutes));
    const saver::IdleAction act = shutdown ? saver::IdleAction::Shutdown : saver::IdleAction::Sleep;
    const DWORD nextPol = saver::encodeIdlePolicy(clamped, act);
    if (!regSetDword(SAVER_KEY, L"IdlePolicy", nextPol, ops)) return false;

    const bool okMin = regSetDword(SAVER_KEY, L"SleepAfterMinutes", (DWORD)clamped, ops);
    const bool okAct = okMin && regSetDword(SAVER_KEY, L"IdleAction", shutdown ? 1u : 0u, ops);
    if (okMin && okAct) return true;

    // Roll back to complete prior pair (or safely disarm IdlePolicy if restoration fails).
    bool polRestored = false;
    if (pSt == RegReadStatus::Ok) polRestored = regSetDword(SAVER_KEY, L"IdlePolicy", prevPol, ops);
    else if (pSt == RegReadStatus::Missing) polRestored = regDelValue(SAVER_KEY, L"IdlePolicy", ops);
    if (!polRestored) (void)regSetDword(SAVER_KEY, L"IdlePolicy", saver::encodeIdlePolicy(0, saver::IdleAction::Sleep), ops);
    if (mSt == RegReadStatus::Ok) (void)regSetDword(SAVER_KEY, L"SleepAfterMinutes", prevMin, ops);
    else if (mSt == RegReadStatus::Missing) (void)regDelValue(SAVER_KEY, L"SleepAfterMinutes", ops);
    if (aSt == RegReadStatus::Ok) (void)regSetDword(SAVER_KEY, L"IdleAction", prevAct, ops);
    else if (aSt == RegReadStatus::Missing) (void)regDelValue(SAVER_KEY, L"IdleAction", ops);
    return false;
}
static bool regKeyStillHasKnownValues(const wchar_t* key, const RegOps* ops) {
    if (ops && ops->keyExists) return ops->keyExists(key);
    std::wstring tmp;
    if (_wcsicmp(key, UNINSTALL_KEY) == 0) {
        return regGetStatus(key, L"InstallLocation", tmp, nullptr, ops) != RegReadStatus::Missing ||
               regGetStatus(key, L"UninstallString", tmp, nullptr, ops) != RegReadStatus::Missing ||
               regGetStatus(key, L"DisplayName", tmp, nullptr, ops) != RegReadStatus::Missing;
    }
    if (_wcsicmp(key, APP_KEY) == 0) {
        DWORD dtmp = 0;
        return regGetStatus(key, L"InstallDir", tmp, nullptr, ops) != RegReadStatus::Missing ||
               regGetStatus(key, L"LastInstallOpId", tmp, nullptr, ops) != RegReadStatus::Missing ||
               regGetStatus(key, L"DisplayCodename", tmp, nullptr, ops) != RegReadStatus::Missing ||
               regGetDwordStatus(key, L"PackNewYear", dtmp, ops) != RegReadStatus::Missing ||
               regGetDwordStatus(key, L"PackChristmas", dtmp, ops) != RegReadStatus::Missing;
    }
    return false;
}
static bool regDelTree(const wchar_t* key, const RegOps* ops = nullptr) {
    if (ops && ops->delTreeOk) return ops->delTreeOk(key);
    if (ops && ops->delTree) {
        ops->delTree(key);
        return !regKeyStillHasKnownValues(key, ops);
    }
    const LONG r = RegDeleteTreeW(HKEY_CURRENT_USER, key);
    return r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND || r == ERROR_PATH_NOT_FOUND;
}
static bool dirRegisteredAsInstall(const std::wstring& dir, const RegOps* ops);

// ------------------------------------------------------------------ files
static bool isCloudReparseTag(DWORD tag) {
    return (tag & 0xFFFF0FFFu) == 0x9000001Au; // IO_REPARSE_TAG_CLOUD* (OneDrive / Cloud Files placeholders, not directory redirections)
}
static bool hasBlockingReparseAttr(const std::wstring& path, DWORD attr, bool allowCloudAncestor) {
    if (!(attr & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    if (!allowCloudAncestor) return true;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(path.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return true; // fail closed when tag cannot be inspected
    FindClose(h);
    return !isCloudReparseTag(fd.dwReserved0);
}
// Rejects any junction, symbolic link, mount point, or non-directory at the install/settings root itself
// or along any existing ancestor component leading to it (preventing installs/removals from following links outside the selected folder).
static bool safeRootDir(const std::wstring& rootIn) {
    std::wstring root = trimSlash(rootIn);
    for (auto& c : root) if (c == L'/') c = L'\\';
    if (root.empty()) return false;
    size_t start = 0;
    if (root.size() >= 3 && ((root[0] >= L'A' && root[0] <= L'Z') || (root[0] >= L'a' && root[0] <= L'z')) && root[1] == L':' && root[2] == L'\\') {
        start = 3;
    } else if (root.size() >= 5 && root[0] == L'\\' && root[1] == L'\\' && root[2] != L'\\' && root[2] != L'?' && root[2] != L'.') {
        const size_t s1 = root.find(L'\\', 2);
        if (s1 == std::wstring::npos) return false;
        const size_t s2 = root.find(L'\\', s1 + 1);
        if (s2 == std::wstring::npos) return false;
        start = s2 + 1;
    } else {
        return false;
    }
    size_t pos = start;
    while (pos <= root.size()) {
        const size_t next = root.find(L'\\', pos);
        const bool isLeaf = (next == std::wstring::npos);
        const std::wstring cur = isLeaf ? root : root.substr(0, next);
        if (cur.size() > start) {
            const DWORD attr = GetFileAttributesW(cur.c_str());
            if (attr == INVALID_FILE_ATTRIBUTES) {
                const DWORD err = GetLastError();
                if (err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND) return false;
            } else {
                if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) return false;
                if (hasBlockingReparseAttr(cur, attr, /*allowCloudAncestor=*/!isLeaf)) return false;
            }
        }
        if (isLeaf) break;
        pos = next + 1;
    }
    return true;
}
static void clearReadOnly(const std::wstring& p) { SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL); }
static bool makeDirs(const std::wstring& d) {
    if (!safeRootDir(d)) return false;
    if (dirExists(d)) return safeRootDir(d);
    int r = SHCreateDirectoryExW(nullptr, d.c_str(), nullptr);
    if (!(r == ERROR_SUCCESS || r == ERROR_ALREADY_EXISTS || dirExists(d))) return false;
    return dirExists(d) && safeRootDir(d);
}
static bool deleteFile(const std::wstring& p) {
    const std::wstring par = parentDir(p);
    if (!par.empty() && !safeRootDir(par)) { SetLastError(ERROR_ACCESS_DENIED); return false; }
    const DWORD attr = GetFileAttributesW(p.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) {
        const DWORD err = GetLastError();
        return err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND;
    }
    if (attr & FILE_ATTRIBUTE_DIRECTORY) { SetLastError(ERROR_DIRECTORY); return false; }
    if ((attr & FILE_ATTRIBUTE_READONLY) && !(attr & FILE_ATTRIBUTE_REPARSE_POINT)) clearReadOnly(p);
    if (DeleteFileW(p.c_str())) return true;
    Sleep(150);
    if (!par.empty() && !safeRootDir(par)) { SetLastError(ERROR_ACCESS_DENIED); return false; }
    return DeleteFileW(p.c_str()) != 0;
}
static bool readWhole(const std::wstring& p, std::vector<uint8_t>& out) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0 || sz.QuadPart > (256LL << 20)) { CloseHandle(h); return false; }
    out.assign((size_t)sz.QuadPart, 0); size_t done = 0; bool ok = true;
    while (done < out.size()) { DWORD g = 0; if (!ReadFile(h, out.data() + done, (DWORD)std::min<size_t>(out.size() - done, 1 << 20), &g, nullptr) || !g) { ok = false; break; } done += g; }
    CloseHandle(h);
    return ok;
}
static bool deleteTree(const std::wstring& dir) {
    const DWORD attr = GetFileAttributesW(dir.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) {
        const DWORD err = GetLastError();
        return err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND;
    }
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) return false;
    if (attr & FILE_ATTRIBUTE_REPARSE_POINT) {
        return RemoveDirectoryW(dir.c_str()) != FALSE;
    }
    bool allOk = true;
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            std::wstring n = fd.cFileName;
            if (n == L"." || n == L"..") continue;
            std::wstring p = dir + L"\\" + n;
            const bool isDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            const bool isReparse = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
            if (isDir && !isReparse) { if (!deleteTree(p)) allOk = false; }
            else if (isDir && isReparse) { if (!RemoveDirectoryW(p.c_str())) allOk = false; }
            else { if (!deleteFile(p)) allOk = false; }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (!RemoveDirectoryW(dir.c_str())) allOk = false;
    return allOk && !dirExists(dir);
}
// Neither the selected root nor any component below it may redirect writes or removals via a junction or symbolic link.
static bool safeChildPath(const std::wstring& root, const std::wstring& relative) {
    if (relative.empty() || !safeRootDir(root)) return false;
    std::wstring path = trimSlash(root);
    size_t start = 0;
    for (;;) {
        const size_t stop = relative.find_first_of(L"\\/", start);
        const std::wstring part = relative.substr(start, stop == std::wstring::npos ? stop : stop - start);
        if (part.empty() || part == L"." || part == L".." || part.find(L':') != std::wstring::npos) return false;
        path += L"\\" + part;
        const DWORD attr = GetFileAttributesW(path.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES) {
            const DWORD err = GetLastError();
            if (err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND) return false;
        } else if ((attr & FILE_ATTRIBUTE_REPARSE_POINT) || (stop != std::wstring::npos && !(attr & FILE_ATTRIBUTE_DIRECTORY))) {
            return false;
        }
        if (stop == std::wstring::npos) return true;
        start = stop + 1;
    }
}

static std::wstring writeNewFile(const std::wstring& path, const void* data, size_t n) {
    if (!makeDirs(parentDir(path))) return L"I could not create the folder " + parentDir(path) + L".";
    const DWORD preAttr = GetFileAttributesW(path.c_str());
    if (preAttr != INVALID_FILE_ATTRIBUTES && (preAttr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) {
        return L"Could not stage " + exeName(path) + L": target is a folder or symbolic link.";
    }
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (h == INVALID_HANDLE_VALUE) return L"Could not stage " + exeName(path) + L": " + lastErrorText(GetLastError()) + L".";
    size_t done = 0; bool ok = true; DWORD err = 0;
    while (done < n) {
        DWORD w = 0;
        if (!WriteFile(h, (const uint8_t*)data + done, (DWORD)std::min<size_t>(n - done, 1 << 20), &w, nullptr) || !w) { ok = false; err = GetLastError(); break; }
        done += w;
    }
    if (ok && !FlushFileBuffers(h)) { ok = false; err = GetLastError(); }
    CloseHandle(h);
    if (!ok) { DeleteFileW(path.c_str()); return L"Could not finish staging " + exeName(path) + L": " + lastErrorText(err) + L"."; }
    return L"";
}

static constexpr wchar_t OWNER_FILE[]     = L".meridian-install-id";
static constexpr char OWNER_TEXT[]        = "Meridian installation receipt V1\n";
static constexpr wchar_t MANIFEST_FILE[]  = L".meridian-manifest";
static constexpr wchar_t TX_LOG_NAME[]    = L".meridian-tx.log";
static constexpr wchar_t SIDECAR_SUFFIX[] = L".meridian-new";

struct ManifestEntry {
    int group = 0;
    uint32_t size = 0;
    uint32_t crc = 0;
    std::wstring rel;
};

static bool endsWithI(const std::wstring& s, const wchar_t* suf) {
    const size_t sl = wcslen(suf);
    return s.size() >= sl && _wcsicmp(s.c_str() + s.size() - sl, suf) == 0;
}

enum class HashStatus { Ok, Missing, ReparseOrDir, TooLarge, Blocked };
enum class FileOwnership { Missing, Owned, UserOwned, Blocked };
enum class ManifestStatus { Ok, Missing, BlockedOrCorrupt };

static HashStatus hashRegularFileStatus(const std::wstring& path, uint32_t& sizeOut, uint32_t& crcOut, DWORD* lastErrOut = nullptr) {
    if (lastErrOut) *lastErrOut = 0;
    const DWORD attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) {
        const DWORD err = GetLastError();
        if (lastErrOut) *lastErrOut = err;
        return (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) ? HashStatus::Missing : HashStatus::Blocked;
    }
    if (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) return HashStatus::ReparseOrDir;
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        if (lastErrOut) *lastErrOut = err;
        return (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) ? HashStatus::Missing : HashStatus::Blocked;
    }
    BY_HANDLE_FILE_INFORMATION fi{};
    if (!GetFileInformationByHandle(h, &fi)) {
        const DWORD err = GetLastError();
        CloseHandle(h);
        if (lastErrOut) *lastErrOut = err;
        return HashStatus::Blocked;
    }
    if (fi.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) {
        CloseHandle(h);
        return HashStatus::ReparseOrDir;
    }
    if (fi.nFileSizeHigh != 0) {
        CloseHandle(h);
        return HashStatus::TooLarge; // >4 GiB regular file cannot match any 32-bit manifest/payload entry -> UserOwned
    }
    uint32_t total = 0, runningCrc = 0;
    std::vector<uint8_t> chunk(65536);
    bool ok = true;
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(h, chunk.data(), (DWORD)chunk.size(), &got, nullptr)) {
            if (lastErrOut) *lastErrOut = GetLastError();
            ok = false;
            break;
        }
        if (got == 0) break;
        runningCrc = crc::crc32(chunk.data(), got, runningCrc);
        total += got;
    }
    CloseHandle(h);
    if (!ok || total != fi.nFileSizeLow) return HashStatus::Blocked;
    sizeOut = total;
    crcOut = runningCrc;
    return HashStatus::Ok;
}

static bool hasInstallReceipt(const std::wstring& dir) {
    const std::wstring path = dir + L"\\" + OWNER_FILE;
    if (!safeChildPath(dir, OWNER_FILE)) return false;
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    char bytes[sizeof OWNER_TEXT]{};
    DWORD got = 0;
    const bool ok = ReadFile(h, bytes, sizeof bytes, &got, nullptr) && got == sizeof OWNER_TEXT - 1 &&
                    memcmp(bytes, OWNER_TEXT, got) == 0;
    CloseHandle(h);
    return ok;
}

static bool hasAnyReceiptArtifact(const std::wstring& dir) {
    if (!safeChildPath(dir, OWNER_FILE)) return false;
    const std::wstring path = dir + L"\\" + OWNER_FILE;
    const DWORD attr = GetFileAttributesW(path.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES) {
        return (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == 0;
    }
    const DWORD err = GetLastError();
    return err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND;
}

static bool hasPendingTransaction(const std::wstring& dir) {
    if (dir.empty() || !dirExists(dir)) return false;
    const std::wstring log = dir + L"\\" + TX_LOG_NAME;
    const DWORD attr = GetFileAttributesW(log.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES) return true;
    const DWORD err = GetLastError();
    return err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND;
}

// H1 + R05: Strictly distinguish missing manifest from locked/corrupt/reparse manifest, and preserve V1 vs V2 header version!
static ManifestStatus readInstallManifest(const std::wstring& dir, std::vector<ManifestEntry>& out, int* versionOut = nullptr) {
    out.clear();
    if (versionOut) *versionOut = 0;
    if (!safeChildPath(dir, MANIFEST_FILE)) return ManifestStatus::BlockedOrCorrupt;
    const std::wstring path = dir + L"\\" + MANIFEST_FILE;
    const DWORD attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) {
        const DWORD err = GetLastError();
        return (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) ? ManifestStatus::Missing : ManifestStatus::BlockedOrCorrupt;
    }
    if (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) return ManifestStatus::BlockedOrCorrupt;
    std::vector<uint8_t> raw;
    if (!readWhole(path, raw)) return ManifestStatus::BlockedOrCorrupt;
    std::string text(raw.begin(), raw.end());
    size_t pos = 0;
    auto nextLine = [&](std::string& line) {
        const size_t end = text.find('\n', pos);
        if (end == std::string::npos) return false;
        line = text.substr(pos, end - pos);
        pos = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        return true;
    };
    std::string line;
    if (!nextLine(line)) return ManifestStatus::BlockedOrCorrupt;
    int ver = 0;
    if (line == "MERIDIAN_MANIFEST_V1") ver = 1;
    else if (line == "MERIDIAN_MANIFEST_V2") ver = 2;
    else return ManifestStatus::BlockedOrCorrupt;
    if (versionOut) *versionOut = ver;
    while (pos < text.size()) {
        if (!nextLine(line)) return ManifestStatus::BlockedOrCorrupt;
        if (line == "END " + std::to_string(out.size())) return pos == text.size() ? ManifestStatus::Ok : ManifestStatus::BlockedOrCorrupt;
        if (line.rfind("FILE ", 0) != 0) return ManifestStatus::BlockedOrCorrupt;
        // FILE <group> <size> <crc_hex> <rel>
        size_t p1 = line.find(' ', 5);
        size_t p2 = p1 == std::string::npos ? std::string::npos : line.find(' ', p1 + 1);
        size_t p3 = p2 == std::string::npos ? std::string::npos : line.find(' ', p2 + 1);
        if (p1 == std::string::npos || p2 == std::string::npos || p3 == std::string::npos) return ManifestStatus::BlockedOrCorrupt;
        int grp = -1; unsigned long sz = 0, crcVal = 0;
        if (std::sscanf(line.c_str() + 5, "%d %lu %lx", &grp, &sz, &crcVal) != 3 || grp < 0 || grp > 255) return ManifestStatus::BlockedOrCorrupt;
        std::string rel = line.substr(p3 + 1);
        std::replace(rel.begin(), rel.end(), '\\', '/');
        if (!Payload::validRelPath(rel)) return ManifestStatus::BlockedOrCorrupt;
        std::wstring wrel = widen(rel);
        std::replace(wrel.begin(), wrel.end(), L'/', L'\\');
        out.push_back({grp, (uint32_t)sz, (uint32_t)crcVal, wrel});
    }
    return ManifestStatus::BlockedOrCorrupt;
}

static bool hasAnyManifestArtifact(const std::wstring& dir) {
    std::vector<ManifestEntry> entries;
    return readInstallManifest(dir, entries) != ManifestStatus::Missing;
}

static std::string formatInstallManifest(const std::vector<ManifestEntry>& entries) {
    std::string body = "MERIDIAN_MANIFEST_V2\n";
    for (const auto& e : entries) {
        std::string rel = narrow(e.rel);
        std::replace(rel.begin(), rel.end(), '\\', '/');
        char hdr[96];
        std::snprintf(hdr, sizeof hdr, "FILE %d %u %08x ", e.group, (unsigned)e.size, (unsigned)e.crc);
        body += hdr + rel + "\n";
    }
    body += "END " + std::to_string(entries.size()) + "\n";
    return body;
}

static const ManifestEntry* findManifestEntry(const std::vector<ManifestEntry>& manifest, const std::wstring& rel) {
    for (const auto& m : manifest) if (pathsEqual(m.rel, rel)) return &m;
    return nullptr;
}

// Paths unconditionally shipped in pre-manifest releases (2.6.x through 3.0.5 Quartz).
// Newly claimed core paths (such as root LICENSE) and optional Meridian.scr are NOT legacy core paths.
static bool isLegacyCorePath(const std::wstring& rel) {
    return pathsEqual(rel, L"Meridian.exe") ||
           pathsEqual(rel, L"README.txt") ||
           pathsEqual(rel, L"Install-ScreenSaver.bat") ||
           pathsEqual(rel, L"Remove-ScreenSaver.bat") ||
           (_wcsnicmp(rel.c_str(), L"licenses\\", 9) == 0);
}

// Authoritative ownership classification shared across install/repair, pack deselection, move retirement, and uninstall.
// When `hasManifest == true`, the existing manifest IS authoritative:
//   - A path absent from `manifest` is UserOwned (never deleted by deselection/retirement/uninstall, even if its bytes match a stock file!).
//   - Exception on selected repair (`allowAdoptedSidecar == true`): if `manifest` tracks `<rel>.meridian-new` whose exact size+CRC matches
//     the current bytes of `<rel>`, the user accepted Setup's offered update -> Owned (allowing clean adoption & sidecar cleanup!).
// When `hasManifest == false` (legacy pre-manifest install): classic core files are Owned; optional packs, LICENSE, and Meridian.scr are Owned
// ONLY if their bytes match the shipped payload / installed Meridian.exe.
static FileOwnership classifyFileOwnership(const std::wstring& dir, const std::wstring& rel, int group,
                                           const PayloadEntry* legacyMatch,
                                           const std::vector<ManifestEntry>& manifest, bool hasManifest,
                                           bool allowAdoptedSidecar = false,
                                           DWORD* lastErrOut = nullptr,
                                           uint32_t* diskSizeOut = nullptr, uint32_t* diskCrcOut = nullptr) {
    if (lastErrOut) *lastErrOut = 0;
    if (!safeChildPath(dir, rel)) return FileOwnership::Blocked;
    const std::wstring full = dir + L"\\" + rel;
    uint32_t diskSize = 0, diskCrc = 0;
    const HashStatus hs = hashRegularFileStatus(full, diskSize, diskCrc, lastErrOut);
    if (hs == HashStatus::Missing) return FileOwnership::Missing;
    if (hs == HashStatus::TooLarge) return FileOwnership::UserOwned;
    if (hs != HashStatus::Ok) return FileOwnership::Blocked;
    if (diskSizeOut) *diskSizeOut = diskSize;
    if (diskCrcOut) *diskCrcOut = diskCrc;

    if (hasManifest) {
        if (const ManifestEntry* m = findManifestEntry(manifest, rel)) {
            if (m->size == diskSize && m->crc == diskCrc) return FileOwnership::Owned;
            // L1: Only the main Meridian.exe binary is repaired/retired across CRC differences; edited docs/scripts/packs belong to the user!
            if (pathsEqual(rel, L"Meridian.exe")) return FileOwnership::Owned;
            return FileOwnership::UserOwned;
        }
        // If the user explicitly copied our tracked `<rel>.meridian-new` over `<rel>`, recognize the adopted update on selected repair.
        if (allowAdoptedSidecar) {
            if (const ManifestEntry* sc = findManifestEntry(manifest, rel + SIDECAR_SUFFIX)) {
                if (sc->size == diskSize && sc->crc == diskCrc) return FileOwnership::Owned;
            }
        }
        return FileOwnership::UserOwned;
    }

    // Legacy installation without a manifest:
    if (group == 0 && isLegacyCorePath(rel)) return FileOwnership::Owned;
    if (pathsEqual(rel, L"Meridian.scr")) {
        // Legacy generated saver is always an exact byte copy of the folder's Meridian.exe (or incoming Meridian.exe).
        uint32_t exeSz = 0, exeCrc = 0;
        if (hashRegularFileStatus(dir + L"\\Meridian.exe", exeSz, exeCrc) == HashStatus::Ok &&
            diskSize == exeSz && diskCrc == exeCrc) return FileOwnership::Owned;
    }
    if (legacyMatch && diskSize == legacyMatch->size && diskCrc == legacyMatch->crc) return FileOwnership::Owned;
    return FileOwnership::UserOwned;
}

namespace {

static const wchar_t* REGUNDO_FILE = L".meridian-reg-undo";
static const wchar_t* UNINST_STATE_FILE = L".meridian-uninstall-state";
static const wchar_t* SAVER_OWNER_FILE = L".meridian-saver-owner";

struct TxEntry {
    std::wstring rel;
    bool hadOld = false;
};

struct TxPostInfo {
    bool hasPrevDir = false;
    std::wstring prevDir;
    bool hasPost = false;
    bool startMenu = false, desktop = false, runAtLogon = false, saver = false, sleep = false, sleepShutdown = false;
    int saverMin = 10, sleepMin = 60;
};

struct TxRecord {
    std::wstring stageName;     // single folder name inside `dir` (".m-s-..." or legacy ".meridian-stage-...") or empty
    std::wstring bakName;       // single folder name inside `dir` (".m-b-..." or legacy ".meridian-backup-...") or empty when COMMITTED
    std::wstring state;         // COMMITTING | ROLLING_BACK | COMMITTED
    std::wstring opId;          // unique operation ID also written to HKCU\Software\Meridian\LastInstallOpId inside KTM tx (F01)
    std::wstring regUndoName;   // optional ".meridian-reg-undo" persisted before direct-write registration fallback (R03)
    bool hadAppDir = false;     // true iff APP_KEY\InstallDir was readable before this op (R01)
    bool prevSameDir = false;   // true iff this op updated the already-registered dir in place (R01)
    TxPostInfo post;            // durable post-commit move / integration recovery record (R04)
    bool isV1 = false;          // true when parsed from legacy 3.0.0 uncounted journal format
    std::vector<TxEntry> entries;
};

static bool isOwnedTxFolderName(const std::wstring& name, const wchar_t* prefix) {
    if (name.empty() || name.find(L'\\') != std::wstring::npos || name.find(L'/') != std::wstring::npos ||
        name.find(L':') != std::wstring::npos || name.find(L"..") != std::wstring::npos) return false;
    const size_t plen = wcslen(prefix);
    return name.size() > plen && _wcsnicmp(name.c_str(), prefix, plen) == 0;
}

static bool isOwnedStageName(const std::wstring& name) {
    return isOwnedTxFolderName(name, L".m-s-") || isOwnedTxFolderName(name, L".meridian-stage-");
}

static bool isOwnedBackupName(const std::wstring& name) {
    return isOwnedTxFolderName(name, L".m-b-") || isOwnedTxFolderName(name, L".meridian-backup-");
}

static std::wstring makeShortTxDir(const std::wstring& dir, const wchar_t* prefix, std::wstring& leafOut) {
    static std::atomic<unsigned long long> seq{0};
    for (int attempt = 0; attempt < 64; ++attempt) {
        const unsigned long long n = ++seq;
        const uint32_t tag = (uint32_t)(GetCurrentProcessId() ^ (GetTickCount64() & 0xFFFFFFFFULL) ^ (n * 2654435761ULL));
        wchar_t buf[32];
        std::swprintf(buf, 32, L"%ls%08x", prefix, (unsigned)tag);
        std::wstring full = dir + L"\\" + buf;
        if (CreateDirectoryW(full.c_str(), nullptr)) {
            leafOut = buf;
            return full;
        }
        if (GetLastError() != ERROR_ALREADY_EXISTS) break;
    }
    leafOut.clear();
    return L"";
}

static bool validOpId(const std::wstring& s) {
    if (s.empty() || s.size() > 96) return false;
    for (wchar_t c : s) {
        if (!((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'-' || c == L'_')) return false;
    }
    return true;
}

static std::wstring nextOperationId() {
    static std::atomic<unsigned long long> seq{0};
    return L"op-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()) + L"-" + std::to_wstring(++seq);
}

static bool hasMeridianTxHeader(const std::wstring& path) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    char hdr[32]{};
    DWORD got = 0;
    const bool ok = ReadFile(h, hdr, sizeof hdr - 1, &got, nullptr) != FALSE;
    CloseHandle(h);
    if (!ok || got < 15) return false;
    std::string s(hdr, got);
    return s.rfind("MERIDIAN_TX_V1\n", 0) == 0 || s.rfind("MERIDIAN_TX_V1\r\n", 0) == 0 ||
           s.rfind("MERIDIAN_TX_V2\n", 0) == 0 || s.rfind("MERIDIAN_TX_V2\r\n", 0) == 0;
}

// Safely write an internal control file inside `dir` using a unique CREATE_NEW temp file with reparse protection.
static bool writeAtomicControlFile(const std::wstring& dir, const wchar_t* leafName, const std::string& body) {
    if (!safeChildPath(dir, leafName)) return false;
    const std::wstring dstPath = dir + L"\\" + leafName;
    const DWORD dstAttr = GetFileAttributesW(dstPath.c_str());
    if (dstAttr != INVALID_FILE_ATTRIBUTES && (dstAttr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return false;

    static std::atomic<unsigned long long> tmpSeq{0};
    HANDLE h = INVALID_HANDLE_VALUE;
    std::wstring tmpPath;
    for (int attempt = 0; attempt < 32 && h == INVALID_HANDLE_VALUE; ++attempt) {
        const std::wstring tmpLeaf = std::wstring(leafName) + L".tmp." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(++tmpSeq);
        if (!safeChildPath(dir, tmpLeaf)) return false;
        tmpPath = dir + L"\\" + tmpLeaf;
        h = CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (h == INVALID_HANDLE_VALUE && GetLastError() != ERROR_FILE_EXISTS) return false;
    }
    if (h == INVALID_HANDLE_VALUE) return false;

    size_t done = 0; bool ok = true;
    while (done < body.size()) {
        DWORD w = 0;
        if (!WriteFile(h, body.data() + done, (DWORD)(body.size() - done), &w, nullptr) || !w) { ok = false; break; }
        done += w;
    }
    if (ok && !FlushFileBuffers(h)) ok = false;
    CloseHandle(h);
    if (!ok) { DeleteFileW(tmpPath.c_str()); return false; }
    if (dstAttr != INVALID_FILE_ATTRIBUTES && (dstAttr & FILE_ATTRIBUTE_READONLY)) clearReadOnly(dstPath);
    bool moved = false;
    for (int tries = 0; tries < 3 && !moved; ++tries) {
        if (MoveFileExW(tmpPath.c_str(), dstPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { moved = true; break; }
        const DWORD err = GetLastError();
        if (err != ERROR_SHARING_VIOLATION && err != ERROR_ACCESS_DENIED) break;
        Sleep(80);
    }
    if (!moved) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    return true;
}

static bool writeTxRecord(const std::wstring& dir, const TxRecord& rec) {
    std::string body = "MERIDIAN_TX_V2\n";
    body += "STAGE " + narrow(rec.stageName) + "\n";
    body += "BACKUP " + narrow(rec.bakName) + "\n";
    body += "STATE " + narrow(rec.state) + "\n";
    if (!rec.opId.empty()) body += "OP " + narrow(rec.opId) + "\n";
    if (!rec.regUndoName.empty()) body += "REGUNDO " + narrow(rec.regUndoName) + "\n";
    if (rec.hadAppDir || rec.prevSameDir) {
        body += std::string("META ") + (rec.hadAppDir ? "1 " : "0 ") + (rec.prevSameDir ? "1\n" : "0\n");
    }
    if (rec.post.hasPrevDir && !rec.post.prevDir.empty()) {
        body += "PREVDIR " + narrow(rec.post.prevDir) + "\n";
    }
    if (rec.post.hasPost) {
        char pbuf[112];
        std::snprintf(pbuf, sizeof pbuf, "POST %d %d %d %d %d %d %d %d\n",
                      rec.post.startMenu ? 1 : 0, rec.post.desktop ? 1 : 0, rec.post.runAtLogon ? 1 : 0,
                      rec.post.saver ? 1 : 0, rec.post.saverMin, rec.post.sleep ? 1 : 0, rec.post.sleepMin,
                      rec.post.sleepShutdown ? 1 : 0);
        body += pbuf;
    }
    for (const auto& e : rec.entries) {
        body += std::string("FILE ") + (e.hadOld ? "1 " : "0 ") + narrow(e.rel) + "\n";
    }
    body += "END " + std::to_string(rec.entries.size()) + "\n";
    return writeAtomicControlFile(dir, TX_LOG_NAME, body);
}

// R03: Crash-durable registry undo snapshot for direct-write fallback when KTM is unavailable (or when RegOps hooks are active).
static std::string hexEncodeBytes(const std::vector<BYTE>& data) {
    if (data.empty()) return "-";
    static const char* kHex = "0123456789abcdef";
    std::string out; out.reserve(data.size() * 2);
    for (BYTE b : data) { out.push_back(kHex[(b >> 4) & 0xF]); out.push_back(kHex[b & 0xF]); }
    return out;
}

static bool hexDecodeBytes(const std::string& s, std::vector<BYTE>& out) {
    out.clear();
    if (s == "-") return true;
    if (s.size() % 2 != 0) return false;
    auto nib = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    out.reserve(s.size() / 2);
    for (size_t i = 0; i < s.size(); i += 2) {
        int hi = nib(s[i]), lo = nib(s[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out.push_back((BYTE)((hi << 4) | lo));
    }
    return true;
}

static bool writeRegUndoSnapshot(const std::wstring& dir, const RegOps* ops) {
    struct Spec { int keyId; const wchar_t* name; bool isDword; };
    static const Spec kSpecs[] = {
        {0, L"InstallDir", false}, {0, L"DisplayCodename", false}, {0, L"PackNewYear", true}, {0, L"PackChristmas", true}, {0, L"LastInstallOpId", false},
        {1, L"DisplayName", false}, {1, L"DisplayVersion", false}, {1, L"Publisher", false},
        {1, L"DisplayIcon", false}, {1, L"InstallLocation", false}, {1, L"UninstallString", false},
        {1, L"QuietUninstallString", false}, {1, L"Comments", false},
        {1, L"NoModify", true}, {1, L"NoRepair", true}, {1, L"EstimatedSize", true}
    };
    const wchar_t* keys[2] = {APP_KEY, UNINSTALL_KEY};
    const bool useHook = ops && (ops->getStr || ops->getStrStatus || ops->getDword);
    std::string body = "MERIDIAN_REGUNDO_V1\n";
    for (int ki = 0; ki < 2; ++ki) {
        bool existed = false;
        if (useHook) {
            if (ops->keyExists) existed = ops->keyExists(keys[ki]);
            else existed = regKeyStillHasKnownValues(keys[ki], ops);
        } else {
            HKEY k = nullptr;
            LONG r = RegOpenKeyExW(HKEY_CURRENT_USER, keys[ki], 0, KEY_QUERY_VALUE, &k);
            if (r == ERROR_SUCCESS) { existed = true; RegCloseKey(k); }
            else if (r != ERROR_FILE_NOT_FOUND && r != ERROR_PATH_NOT_FOUND) return false;
        }
        body += "KEY " + std::to_string(ki) + " " + (existed ? "1\n" : "0\n");
    }
    size_t valCount = 0;
    for (const auto& sp : kSpecs) {
        bool existed = false;
        DWORD ty = sp.isDword ? REG_DWORD : REG_SZ;
        std::vector<BYTE> data;
        if (useHook) {
            if (sp.isDword) {
                DWORD dv = 0;
                if (regGetDword(keys[sp.keyId], sp.name, dv, ops)) {
                    existed = true; ty = REG_DWORD;
                    data.resize(4); std::memcpy(data.data(), &dv, 4);
                }
            } else {
                std::wstring sv; DWORD st = REG_SZ;
                const RegReadStatus rs = regGetStatus(keys[sp.keyId], sp.name, sv, &st, ops);
                if (rs == RegReadStatus::Error) return false;
                if (rs == RegReadStatus::Ok) {
                    existed = true; ty = st;
                    data.resize((sv.size() + 1) * sizeof(wchar_t));
                    std::memcpy(data.data(), sv.c_str(), data.size());
                }
            }
        } else {
            HKEY k = nullptr;
            LONG r = RegOpenKeyExW(HKEY_CURRENT_USER, keys[sp.keyId], 0, KEY_QUERY_VALUE, &k);
            if (r == ERROR_SUCCESS) {
                DWORD cb = 0;
                LONG q1 = RegQueryValueExW(k, sp.name, nullptr, &ty, nullptr, &cb);
                if (q1 == ERROR_SUCCESS) {
                    data.resize(cb);
                    if (cb == 0 || RegQueryValueExW(k, sp.name, nullptr, &ty, data.data(), &cb) == ERROR_SUCCESS) {
                        existed = true;
                    } else {
                        RegCloseKey(k); return false;
                    }
                } else if (q1 != ERROR_FILE_NOT_FOUND && q1 != ERROR_PATH_NOT_FOUND) {
                    RegCloseKey(k); return false;
                }
                RegCloseKey(k);
            } else if (r != ERROR_FILE_NOT_FOUND && r != ERROR_PATH_NOT_FOUND) {
                return false;
            }
        }
        body += "VAL " + std::to_string(sp.keyId) + " " + narrow(sp.name) + " " + (existed ? "1 " : "0 ") +
                std::to_string((unsigned)ty) + " " + hexEncodeBytes(data) + "\n";
        ++valCount;
    }
    body += "END " + std::to_string(valCount) + "\n";
    return writeAtomicControlFile(dir, REGUNDO_FILE, body);
}

static bool restoreRegUndoSnapshot(const std::wstring& dir, const std::wstring& undoLeaf, const RegOps* ops) {
    if (undoLeaf != REGUNDO_FILE || !safeChildPath(dir, undoLeaf)) return false;
    const std::wstring path = dir + L"\\" + undoLeaf;
    const DWORD attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) {
        const DWORD err = GetLastError();
        return err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND;
    }
    if (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    std::vector<uint8_t> raw;
    if (!readWhole(path, raw)) return false;
    std::string text(raw.begin(), raw.end());
    size_t pos = 0;
    auto nextLine = [&](std::string& line) {
        const size_t end = text.find('\n', pos);
        if (end == std::string::npos) return false;
        line = text.substr(pos, end - pos);
        pos = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        return true;
    };
    std::string line;
    if (!nextLine(line) || line != "MERIDIAN_REGUNDO_V1") return false;
    bool keyExisted[2] = {true, true};
    struct ValRec { int keyId; std::wstring name; bool existed; DWORD type; std::vector<BYTE> data; };
    std::vector<ValRec> vals;
    bool sawEnd = false;
    while (pos < text.size()) {
        if (!nextLine(line)) return false;
        if (line == "END " + std::to_string(vals.size())) { sawEnd = (pos == text.size()); break; }
        if (line.rfind("KEY ", 0) == 0) {
            int ki = -1, ex = -1;
            if (std::sscanf(line.c_str() + 4, "%d %d", &ki, &ex) != 2 || (ki != 0 && ki != 1) || (ex != 0 && ex != 1)) return false;
            keyExisted[ki] = (ex == 1);
            continue;
        }
        if (line.rfind("VAL ", 0) == 0) {
            size_t p1 = line.find(' ', 4);
            size_t p2 = p1 == std::string::npos ? std::string::npos : line.find(' ', p1 + 1);
            size_t p3 = p2 == std::string::npos ? std::string::npos : line.find(' ', p2 + 1);
            size_t p4 = p3 == std::string::npos ? std::string::npos : line.find(' ', p3 + 1);
            if (p1 == std::string::npos || p2 == std::string::npos || p3 == std::string::npos || p4 == std::string::npos) return false;
            int ki = std::atoi(line.substr(4, p1 - 4).c_str());
            std::wstring nm = widen(line.substr(p1 + 1, p2 - p1 - 1));
            int ex = std::atoi(line.substr(p2 + 1, p3 - p2 - 1).c_str());
            DWORD ty = (DWORD)std::strtoul(line.substr(p3 + 1, p4 - p3 - 1).c_str(), nullptr, 10);
            std::vector<BYTE> data;
            if ((ki != 0 && ki != 1) || nm.empty() || (ex != 0 && ex != 1) || !hexDecodeBytes(line.substr(p4 + 1), data)) return false;
            vals.push_back({ki, std::move(nm), ex == 1, ty, std::move(data)});
            continue;
        }
        return false;
    }
    if (!sawEnd) return false;

    const wchar_t* keys[2] = {APP_KEY, UNINSTALL_KEY};
    const bool useHook = ops && (ops->setStr || ops->setDword || ops->getStr || ops->getStrStatus || ops->getDword);
    bool ok = true;
    for (const auto& v : vals) {
        if (v.existed) {
            if (useHook) {
                if (v.type == REG_DWORD && v.data.size() >= 4) {
                    DWORD dv = 0; std::memcpy(&dv, v.data.data(), 4);
                    DWORD cur = 0;
                    if (regGetDword(keys[v.keyId], v.name.c_str(), cur, ops) && cur == dv) continue;
                    ok &= regSetDword(keys[v.keyId], v.name.c_str(), dv, ops);
                } else {
                    std::wstring ws;
                    if (v.data.size() >= 2) {
                        size_t nch = v.data.size() / sizeof(wchar_t);
                        ws.assign(reinterpret_cast<const wchar_t*>(v.data.data()), nch);
                        while (!ws.empty() && ws.back() == L'\0') ws.pop_back();
                    }
                    std::wstring cur; DWORD curTy = REG_SZ;
                    if (regGetStatus(keys[v.keyId], v.name.c_str(), cur, &curTy, ops) == RegReadStatus::Ok &&
                        cur == ws && curTy == v.type) continue;
                    ok &= regSet(keys[v.keyId], v.name.c_str(), ws, v.type, ops);
                }
            } else {
                // Skip write if the current registry value already matches the snapshot byte-for-byte
                HKEY rk = nullptr;
                if (RegOpenKeyExW(HKEY_CURRENT_USER, keys[v.keyId], 0, KEY_QUERY_VALUE, &rk) == ERROR_SUCCESS) {
                    DWORD curTy = 0, cb = 0;
                    if (RegQueryValueExW(rk, v.name.c_str(), nullptr, &curTy, nullptr, &cb) == ERROR_SUCCESS &&
                        curTy == v.type && cb == v.data.size()) {
                        std::vector<BYTE> curData(cb);
                        if (cb == 0 || (RegQueryValueExW(rk, v.name.c_str(), nullptr, &curTy, curData.data(), &cb) == ERROR_SUCCESS && curData == v.data)) {
                            RegCloseKey(rk);
                            continue;
                        }
                    }
                    RegCloseKey(rk);
                }
                HKEY k = nullptr;
                if (RegCreateKeyExW(HKEY_CURRENT_USER, keys[v.keyId], 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) == ERROR_SUCCESS) {
                    ok &= (RegSetValueExW(k, v.name.c_str(), 0, v.type, v.data.empty() ? nullptr : v.data.data(), (DWORD)v.data.size()) == ERROR_SUCCESS);
                    RegCloseKey(k);
                } else {
                    ok = false;
                }
            }
        } else {
            if (useHook) {
                std::wstring tmp; DWORD dv = 0;
                const bool existsNow = (regGetStatus(keys[v.keyId], v.name.c_str(), tmp, nullptr, ops) == RegReadStatus::Ok) ||
                                       regGetDword(keys[v.keyId], v.name.c_str(), dv, ops);
                if (!existsNow) continue;
            } else {
                HKEY rk = nullptr;
                LONG r = RegOpenKeyExW(HKEY_CURRENT_USER, keys[v.keyId], 0, KEY_QUERY_VALUE, &rk);
                if (r == ERROR_FILE_NOT_FOUND || r == ERROR_PATH_NOT_FOUND) continue;
                if (r == ERROR_SUCCESS) {
                    LONG q = RegQueryValueExW(rk, v.name.c_str(), nullptr, nullptr, nullptr, nullptr);
                    RegCloseKey(rk);
                    if (q == ERROR_FILE_NOT_FOUND || q == ERROR_PATH_NOT_FOUND) continue;
                }
            }
            ok &= regDelValue(keys[v.keyId], v.name.c_str(), ops);
        }
    }
    for (int ki = 1; ki >= 0; --ki) {
        if (!keyExisted[ki]) {
            bool existsNow = true;
            if (useHook) {
                existsNow = ops->keyExists ? ops->keyExists(keys[ki]) : regKeyStillHasKnownValues(keys[ki], ops);
            } else {
                HKEY rk = nullptr;
                LONG r = RegOpenKeyExW(HKEY_CURRENT_USER, keys[ki], 0, KEY_QUERY_VALUE, &rk);
                if (r == ERROR_SUCCESS) RegCloseKey(rk);
                else if (r == ERROR_FILE_NOT_FOUND || r == ERROR_PATH_NOT_FOUND) existsNow = false;
            }
            if (existsNow) ok &= regDelTree(keys[ki], ops);
        }
    }
    return ok;
}

static void collectRegularFiles(const std::wstring& root, const std::wstring& relPrefix, std::vector<std::wstring>& out) {
    const std::wstring cur = relPrefix.empty() ? root : (root + L"\\" + relPrefix);
    const DWORD curAttr = GetFileAttributesW(cur.c_str());
    if (curAttr == INVALID_FILE_ATTRIBUTES || !(curAttr & FILE_ATTRIBUTE_DIRECTORY) || (curAttr & FILE_ATTRIBUTE_REPARSE_POINT)) return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((cur + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        const std::wstring rel = relPrefix.empty() ? std::wstring(fd.cFileName) : (relPrefix + L"\\" + fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            out.push_back(rel);
        } else if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            collectRegularFiles(root, rel, out);
        } else {
            out.push_back(rel);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static bool backupHasUnlistedFiles(const std::wstring& dir, const std::wstring& bakName, const std::vector<TxEntry>& entries) {
    if (!isOwnedBackupName(bakName)) return false;
    const std::wstring bakDir = dir + L"\\" + bakName;
    if (!dirExists(bakDir)) return false;
    std::vector<std::wstring> found;
    collectRegularFiles(bakDir, L"", found);
    for (const auto& f : found) {
        bool accounted = false;
        for (const auto& e : entries) {
            if (e.hadOld && pathsEqual(e.rel, f)) { accounted = true; break; }
        }
        if (!accounted) return true;
    }
    return false;
}

static bool backupHasAnyFiles(const std::wstring& bakDir) {
    if (bakDir.empty() || !dirExists(bakDir)) return false;
    std::vector<std::wstring> found;
    collectRegularFiles(bakDir, L"", found);
    return !found.empty();
}

static bool readTxRecord(const std::wstring& dir, TxRecord& out) {
    if (!safeChildPath(dir, TX_LOG_NAME)) return false;
    const std::wstring txPath = dir + L"\\" + TX_LOG_NAME;
    const DWORD attr = GetFileAttributesW(txPath.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return false;
    std::vector<uint8_t> raw;
    if (!readWhole(txPath, raw)) return false;
    std::string text(raw.begin(), raw.end());
    out = TxRecord{};
    size_t pos = 0;
    auto nextLine = [&](std::string& line) {
        const size_t end = text.find('\n', pos);
        if (end == std::string::npos) return false;
        line = text.substr(pos, end - pos);
        pos = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        return true;
    };
    std::string line;
    if (!nextLine(line)) return false;
    const bool counted = line == "MERIDIAN_TX_V2";
    if (!counted && line != "MERIDIAN_TX_V1") return false;
    out.isV1 = !counted;
    if (!nextLine(line) || line.rfind("STAGE ", 0) != 0) return false;
    out.stageName = widen(line.substr(6));
    if (!out.stageName.empty() && !isOwnedStageName(out.stageName)) return false;
    if (!nextLine(line) || line.rfind("BACKUP ", 0) != 0) return false;
    out.bakName = widen(line.substr(7));
    if (!nextLine(line) || line.rfind("STATE ", 0) != 0) return false;
    out.state = widen(line.substr(6));
    if (out.state != L"COMMITTED" && out.state != L"COMMITTING" && out.state != L"ROLLING_BACK") return false;
    if (!out.bakName.empty() ? !isOwnedBackupName(out.bakName) : (out.state != L"COMMITTED")) return false;
    bool seenFile = false;
    while (pos < text.size()) {
        if (!nextLine(line)) return false;
        if (counted && !seenFile && out.opId.empty() && line.rfind("OP ", 0) == 0) {
            out.opId = widen(line.substr(3));
            if (!validOpId(out.opId)) return false;
            continue;
        }
        if (counted && !seenFile && out.regUndoName.empty() && line.rfind("REGUNDO ", 0) == 0) {
            out.regUndoName = widen(line.substr(8));
            if (out.regUndoName != REGUNDO_FILE) return false;
            continue;
        }
        if (counted && !seenFile && line.rfind("META ", 0) == 0) {
            int ha = -1, ps = -1;
            if (std::sscanf(line.c_str() + 5, "%d %d", &ha, &ps) != 2 || (ha != 0 && ha != 1) || (ps != 0 && ps != 1)) return false;
            out.hadAppDir = (ha == 1);
            out.prevSameDir = (ps == 1);
            continue;
        }
        if (counted && !seenFile && !out.post.hasPrevDir && line.rfind("PREVDIR ", 0) == 0) {
            std::wstring pd = widen(line.substr(8));
            if (!validInstallDir(pd)) return false;
            out.post.hasPrevDir = true;
            out.post.prevDir = trimSlash(pd);
            continue;
        }
        if (counted && !seenFile && !out.post.hasPost && line.rfind("POST ", 0) == 0) {
            int sm = 0, dk = 0, rn = 0, sv = 0, svm = 10, sl = 0, slm = 60, ssd = 0;
            const int n = std::sscanf(line.c_str() + 5, "%d %d %d %d %d %d %d %d", &sm, &dk, &rn, &sv, &svm, &sl, &slm, &ssd);
            if (n != 7 && n != 8) return false;
            out.post.hasPost = true;
            out.post.startMenu = sm != 0; out.post.desktop = dk != 0; out.post.runAtLogon = rn != 0;
            out.post.saver = sv != 0; out.post.saverMin = svm; out.post.sleep = sl != 0; out.post.sleepMin = slm;
            out.post.sleepShutdown = (n == 8 && ssd != 0);
            continue;
        }
        if (counted && line == "END " + std::to_string(out.entries.size())) return pos == text.size();
        if (line.size() <= 7 || line.rfind("FILE ", 0) != 0 ||
            (line[5] != '0' && line[5] != '1') || line[6] != ' ') return false;
        seenFile = true;
        std::string rel = line.substr(7);
        std::replace(rel.begin(), rel.end(), '\\', '/');
        if (!Payload::validRelPath(rel)) return false;
        std::wstring path = widen(rel);
        std::replace(path.begin(), path.end(), L'/', L'\\');
        out.entries.push_back({path, line[5] == '1'});
    }
    if (counted) return false;
    if (out.state != L"COMMITTED" && backupHasUnlistedFiles(dir, out.bakName, out.entries)) return false;
    return true;
}

static bool cleanupOwnedTxFolders(const std::wstring& dir, const TxRecord& rec, bool cleanBackup, bool cleanStage) {
    bool ok = true;
    if (cleanBackup && isOwnedBackupName(rec.bakName)) {
        if (!deleteTree(dir + L"\\" + rec.bakName)) ok = false;
    }
    if (cleanStage && isOwnedStageName(rec.stageName)) {
        if (!deleteTree(dir + L"\\" + rec.stageName)) ok = false;
    }
    return ok;
}

static std::wstring joinFileList(const std::vector<std::wstring>& files) {
    std::wstring out;
    for (size_t i = 0; i < files.size(); ++i) {
        if (i) out += L", ";
        out += files[i];
    }
    return out;
}

static bool rollbackTxRecord(const std::wstring& dir, TxRecord& rec, std::vector<std::wstring>& unresolvedOut,
                             bool deferSelfUninstall = false) {
    unresolvedOut.clear();
    const std::wstring bakDir = isOwnedBackupName(rec.bakName) ? (dir + L"\\" + rec.bakName) : L"";
    if (rec.isV1 && backupHasUnlistedFiles(dir, rec.bakName, rec.entries)) {
        unresolvedOut.push_back(rec.bakName);
        return false;
    }
    rec.state = L"ROLLING_BACK";
    (void)writeTxRecord(dir, rec);

    std::vector<TxEntry> remainingRev;
    for (size_t i = rec.entries.size(); i-- > 0;) {
        const TxEntry& e = rec.entries[i];
        const std::wstring dst = dir + L"\\" + e.rel;
        if (e.hadOld) {
            if (bakDir.empty()) continue;
            const std::wstring bak = bakDir + L"\\" + e.rel;
            const DWORD attr = GetFileAttributesW(bak.c_str());
            if (attr == INVALID_FILE_ATTRIBUTES) {
                const DWORD err = GetLastError();
                if ((err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) && fileExists(dst)) continue;
                remainingRev.push_back(e);
                unresolvedOut.push_back(e.rel);
                continue;
            }
            makeDirs(parentDir(dst));
            SetFileAttributesW(dst.c_str(), FILE_ATTRIBUTE_NORMAL);
            SetFileAttributesW(bak.c_str(), FILE_ATTRIBUTE_NORMAL);
            bool restored = false;
            for (int tries = 0; tries < 3 && !restored; ++tries) {
                if (MoveFileExW(bak.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING)) { restored = true; break; }
                DWORD err = GetLastError();
                if (err != ERROR_SHARING_VIOLATION && err != ERROR_ACCESS_DENIED) break;
                Sleep(80);
            }
            if (!restored) {
                remainingRev.push_back(e);
                unresolvedOut.push_back(e.rel);
            }
        } else {
            // Silent deferred uninstall keeps `uninstall.exe` on disk until the parent silent uninstaller exits.
            if (deferSelfUninstall && pathsEqual(e.rel, L"uninstall.exe")) continue;
            if (!deleteFile(dst)) {
                remainingRev.push_back(e);
                unresolvedOut.push_back(e.rel);
            } else {
                std::wstring p = parentDir(dst);
                while (p.size() > dir.size()) { if (!RemoveDirectoryW(p.c_str())) break; p = parentDir(p); }
            }
        }
    }

    if (unresolvedOut.empty()) {
        if (backupHasAnyFiles(bakDir)) {
            unresolvedOut.push_back(rec.bakName);
            return false;
        }
        // H3: Persist empty entry list BEFORE removing backups/journal so a locked journal never replays stale FILE entries!
        rec.entries.clear();
        rec.state = L"ROLLING_BACK";
        if (!writeTxRecord(dir, rec)) {
            unresolvedOut.push_back(TX_LOG_NAME);
            return false;
        }
        if (!cleanupOwnedTxFolders(dir, rec, true, true)) {
            unresolvedOut.push_back(rec.bakName);
            return false;
        }
        if (!deleteFile(dir + L"\\" + TX_LOG_NAME)) {
            unresolvedOut.push_back(TX_LOG_NAME);
            return false;
        }
        return true;
    }

    std::reverse(remainingRev.begin(), remainingRev.end());
    std::reverse(unresolvedOut.begin(), unresolvedOut.end());
    rec.entries = remainingRev;
    rec.state = L"ROLLING_BACK";
    (void)writeTxRecord(dir, rec);
    return false;
}

static std::wstring commitStagedFilesImpl(const std::wstring& dirIn, const std::wstring& stageDirIn,
                                          const std::vector<std::wstring>& relFiles, bool finalizeNow,
                                          const std::wstring& opId, const RegOps* ops, TxRecord* recOut = nullptr,
                                          const TxPostInfo* postInfo = nullptr, bool hadAppDir = false, bool prevSameDir = false) {
    const std::wstring dir = trimSlash(dirIn);
    const std::wstring stageDir = trimSlash(stageDirIn);
    if (finalizeNow) {
        std::wstring pendingErr = recoverPendingTransaction(dir, ops);
        if (!pendingErr.empty()) return pendingErr;
    }

    std::wstring bakName;
    const std::wstring bakDir = makeShortTxDir(dir, L".m-b-", bakName);
    if (bakDir.empty()) return L"Cannot create a new backup folder in " + dir + L".";
    TxRecord rec;
    if (pathsEqual(trimSlash(parentDir(stageDir)), dir) && isOwnedStageName(exeName(stageDir))) {
        rec.stageName = exeName(stageDir);
    }
    rec.bakName = bakName;
    rec.state = L"COMMITTING";
    rec.opId = opId;
    rec.hadAppDir = hadAppDir;
    rec.prevSameDir = prevSameDir;
    if (postInfo) rec.post = *postInfo;
    rec.entries.reserve(relFiles.size());
    if (!writeTxRecord(dir, rec)) {
        RemoveDirectoryW(bakDir.c_str());
        return L"Could not write the installation transaction record inside " + dir + L". Your previous installation was left untouched.";
    }

    auto failWithRollback = [&](const std::wstring& leadMsg) -> std::wstring {
        std::vector<std::wstring> unresolved;
        if (rollbackTxRecord(dir, rec, unresolved)) {
            return leadMsg + L" Your previous installation was left untouched.";
        }
        return leadMsg + L" Rollback could not restore locked file(s): " + joinFileList(unresolved) +
               L". Original copies were preserved in " + rec.bakName + L"; close any program using them and run Setup again to complete recovery.";
    };

    for (const std::wstring& rel : relFiles) {
        if (!safeChildPath(dir, rel) || !safeChildPath(stageDir, rel) || !safeChildPath(bakDir, rel))
            return failWithRollback(L"Cannot safely replace a linked or inaccessible payload path.");
        const std::wstring staged = stageDir + L"\\" + rel;
        const std::wstring target = dir + L"\\" + rel;
        const std::wstring backup = bakDir + L"\\" + rel;
        // H8: Refuse leaf directory targets BEFORE logging into rec.entries so rollback never wedges on ERROR_DIRECTORY!
        if (dirExists(target)) {
            return failWithRollback(L"An existing folder blocks installing " + rel + L". Remove or rename that folder and try again.");
        }
        if (!makeDirs(parentDir(target))) {
            return failWithRollback(L"I could not create the folder " + parentDir(target) + L".");
        }
        if (!safeChildPath(dir, rel) || !safeChildPath(stageDir, rel) || !safeChildPath(bakDir, rel)) {
            return failWithRollback(L"Cannot safely replace a linked or inaccessible payload path.");
        }
        const bool hadOld = fileExists(target);
        rec.entries.push_back({rel, hadOld});
        if (!writeTxRecord(dir, rec)) {
            rec.entries.pop_back();
            return failWithRollback(L"Could not update the installation transaction record for " + exeName(target) + L".");
        }
        if (hadOld) {
            if (!makeDirs(parentDir(backup))) {
                return failWithRollback(L"Could not prepare backup for " + exeName(target) + L".");
            }
            if (!safeChildPath(dir, rel) || !safeChildPath(bakDir, rel)) {
                return failWithRollback(L"Cannot safely back up a linked or inaccessible payload path.");
            }
            SetFileAttributesW(target.c_str(), FILE_ATTRIBUTE_NORMAL);
            bool moved = false; DWORD err = 0;
            for (int tries = 0; tries < 3 && !moved; ++tries) {
                if (MoveFileExW(target.c_str(), backup.c_str(), MOVEFILE_REPLACE_EXISTING)) { moved = true; break; }
                err = GetLastError();
                if (err != ERROR_SHARING_VIOLATION && err != ERROR_ACCESS_DENIED) break;
                Sleep(80);
            }
            if (!moved) {
                return failWithRollback(L"Could not replace " + exeName(target) + L": " + lastErrorText(err) + L". Close any program using it and try again.");
            }
        }
        if (!safeChildPath(dir, rel) || !safeChildPath(stageDir, rel)) {
            return failWithRollback(L"Cannot safely place a linked or inaccessible payload path.");
        }
        bool placed = false; DWORD placeErr = 0;
        for (int tries = 0; tries < 3 && !placed; ++tries) {
            if (MoveFileExW(staged.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING)) { placed = true; break; }
            placeErr = GetLastError();
            if (placeErr != ERROR_SHARING_VIOLATION && placeErr != ERROR_ACCESS_DENIED) break;
            Sleep(80);
        }
        if (!placed) {
            return failWithRollback(L"Could not put " + exeName(target) + L" in place: " + lastErrorText(placeErr) + L".");
        }
    }

    if (finalizeNow) {
        rec.state = L"COMMITTED";
        if (!writeTxRecord(dir, rec)) {
            return failWithRollback(L"Could not record the completed installation.");
        }
        if (!cleanupOwnedTxFolders(dir, rec, true, false)) {
            return L"Files were installed in " + dir + L", but temporary backup files could not be removed yet. Close any program inspecting them and run Setup again.";
        }
        if (!deleteFile(dir + L"\\" + TX_LOG_NAME)) {
            return L"Files were installed in " + dir + L", but the completed transaction journal could not be removed. Close any program inspecting it and run Setup again.";
        }
    } else if (recOut) {
        *recOut = rec;
    }
    return L"";
}

// Finalizes a transaction AFTER Windows registration has durably committed `rec.opId`.
// Checks COMMITTED marker write, regundo/backup/stage cleanup, AND (when `deleteJournalNow`) journal removal (B15).
static std::wstring finalizeDeferredTx(const std::wstring& dir, TxRecord& rec, bool deleteJournalNow = true) {
    rec.state = L"COMMITTED";
    const bool marked = writeTxRecord(dir, rec);
    if (!marked) {
        return L"Meridian was installed and registered in " + dir +
               L", but its transaction journal (.meridian-tx.log) is locked and could not be finalized. Close any program inspecting it and run Update to clear temporary backup files.";
    }
    if (!rec.regUndoName.empty()) {
        if (!deleteFile(dir + L"\\" + rec.regUndoName)) {
            (void)writeTxRecord(dir, rec); // Keep regUndoName durably recorded in COMMITTED journal (B15).
            return L"Meridian was installed and registered in " + dir +
                   L", but temporary registration recovery file (" + rec.regUndoName +
                   L") is locked. Close any program inspecting it and run Update to clear it.";
        }
        rec.regUndoName.clear();
    }
    if (!cleanupOwnedTxFolders(dir, rec, true, true)) {
        (void)writeTxRecord(dir, rec);
        return L"Meridian was installed and registered in " + dir +
               L", but temporary backup files in " + rec.bakName + L" are locked. Close any program inspecting them and run Update to clear them.";
    }
    rec.bakName.clear();
    rec.stageName.clear();
    rec.entries.clear();
    if (!deleteJournalNow) {
        // Keep PREVDIR/POST durably in the journal while Phase 3 & Phase 4 run (R04/B04).
        (void)writeTxRecord(dir, rec);
        return L"";
    }
    if (!deleteFile(dir + L"\\" + TX_LOG_NAME)) {
        return L"Meridian was installed and registered in " + dir +
               L", but its completed transaction journal (.meridian-tx.log) could not be deleted. Close any program inspecting it and run Update to clear it.";
    }
    return L"";
}

static std::wstring rollbackDeferredTx(const std::wstring& dir, TxRecord& rec, const std::wstring& leadMsg, const RegOps* ops = nullptr) {
    if (!rec.regUndoName.empty()) {
        if (!restoreRegUndoSnapshot(dir, rec.regUndoName, ops)) {
            return leadMsg + L" Previous Windows registration values could not be restored yet; restore registry access and run Setup again to finish recovery.";
        }
        if (!deleteFile(dir + L"\\" + rec.regUndoName)) {
            return leadMsg + L" Previous Windows registration values were restored, but temporary recovery file (" + rec.regUndoName +
                   L") is locked. Close any program inspecting it and run Setup again to finish recovery.";
        }
        rec.regUndoName.clear();
    }
    std::vector<std::wstring> unresolved;
    if (rollbackTxRecord(dir, rec, unresolved)) {
        return leadMsg + L" Files were rolled back so your previous state stays consistent.";
    }
    return leadMsg + L" Rollback could not restore locked file(s): " + joinFileList(unresolved) +
           L". Original copies remain preserved in " + rec.bakName + L"; close any program using them and run Setup again to finish recovery.";
}

} // namespace

static bool hasSaverOwnerHeader(const std::wstring& path) {
    const DWORD attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return false;
    std::vector<uint8_t> raw;
    if (!readWhole(path, raw) || raw.size() < 18) return false;
    return std::memcmp(raw.data(), "MERIDIAN_SAVER_V1\n", 18) == 0;
}

// Recognizes a Meridian.scr generated inside a Setup-installed folder by the app's own Settings > Away toggle (via .meridian-saver-owner).
static bool isAppOwnedSaver(const std::wstring& dir, uint32_t* sizeOut = nullptr, uint32_t* crcOut = nullptr) {
    if (!safeChildPath(dir, L"Meridian.scr") || !safeChildPath(dir, SAVER_OWNER_FILE)) return false;
    const std::wstring markPath = dir + L"\\" + SAVER_OWNER_FILE;
    const DWORD attr = GetFileAttributesW(markPath.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return false;
    std::vector<uint8_t> raw;
    if (!readWhole(markPath, raw)) return false;
    const std::string txt(raw.begin(), raw.end());
    unsigned long fsz = 0, fcrc = 0;
    if (std::sscanf(txt.c_str(), "MERIDIAN_SAVER_V1\n%lu %lx", &fsz, &fcrc) != 2) return false;
    uint32_t scrSz = 0, scrCrc = 0;
    if (hashRegularFileStatus(dir + L"\\Meridian.scr", scrSz, scrCrc) != HashStatus::Ok) return false;
    if ((unsigned long)scrSz != fsz || (unsigned long)scrCrc != fcrc) return false;
    if (sizeOut) *sizeOut = scrSz;
    if (crcOut) *crcOut = scrCrc;
    return true;
}

struct UninstallState {
    bool valid = false;
    bool ownedShared = false;
    bool deleteSettings = false;
};

static bool readUninstallState(const std::wstring& dir, UninstallState& out) {
    out = UninstallState{};
    if (!safeChildPath(dir, UNINST_STATE_FILE)) return false;
    const std::wstring p = dir + L"\\" + UNINST_STATE_FILE;
    const DWORD attr = GetFileAttributesW(p.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return false;
    std::vector<uint8_t> raw;
    if (!readWhole(p, raw)) return false;
    const std::string s(raw.begin(), raw.end());
    int own = -1, del = -1;
    if (std::sscanf(s.c_str(), "MERIDIAN_UNINSTALL_V1\nOWNED_SHARED %d\nDELETE_SETTINGS %d", &own, &del) != 2) return false;
    if ((own != 0 && own != 1) || (del != 0 && del != 1)) return false;
    out.valid = true;
    out.ownedShared = (own == 1);
    out.deleteSettings = (del == 1);
    return true;
}

static bool writeUninstallState(const std::wstring& dir, bool ownedShared, bool deleteSettings) {
    char buf[96];
    std::snprintf(buf, sizeof buf, "MERIDIAN_UNINSTALL_V1\nOWNED_SHARED %d\nDELETE_SETTINGS %d\n",
                  ownedShared ? 1 : 0, deleteSettings ? 1 : 0);
    return writeAtomicControlFile(dir, UNINST_STATE_FILE, std::string(buf));
}

void cleanupOwnedTxAt(const std::wstring& dirIn) {
    const std::wstring dir = trimSlash(dirIn);
    if (dir.empty() || !dirExists(dir)) return;
    if (!safeChildPath(dir, TX_LOG_NAME)) return;
    TxRecord rec;
    if (readTxRecord(dir, rec)) {
        bool undoOk = true;
        if (!rec.regUndoName.empty()) undoOk = deleteFile(dir + L"\\" + rec.regUndoName);
        if (undoOk && cleanupOwnedTxFolders(dir, rec, true, true)) {
            deleteFile(dir + L"\\" + TX_LOG_NAME);
        }
    }
    if (safeChildPath(dir, REGUNDO_FILE)) deleteFile(dir + L"\\" + REGUNDO_FILE);
    if (safeChildPath(dir, UNINST_STATE_FILE)) deleteFile(dir + L"\\" + UNINST_STATE_FILE);
    if (safeChildPath(dir, L".meridian-tx.log.tmp")) {
        const std::wstring legTmp = dir + L"\\.meridian-tx.log.tmp";
        const DWORD attr = GetFileAttributesW(legTmp.c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && !(attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
            hasMeridianTxHeader(legTmp)) {
            deleteFile(legTmp);
        }
    }
}

static bool prevMoveStillNeedsCleanup(const std::wstring& prevDir, const RegOps* ops) {
    if (prevDir.empty()) return false;
    if (dirExists(prevDir)) return true;
    std::wstring curRun, curScr;
    regGet(RUN_KEY, L"Meridian", curRun, nullptr, ops);
    regGet(DESKTOP_KEY, L"SCRNSAVE.EXE", curScr, nullptr, ops);
    return sameFilePath(unquotePath(curRun), prevDir + L"\\Meridian.exe") ||
           sameFilePath(curScr, prevDir + L"\\Meridian.scr");
}

static std::wstring recoverPendingTransactionImpl(const std::wstring& dirIn, const RegOps* ops, bool deferSelfUninstall,
                                                  TxPostInfo* postOut = nullptr, bool keepPendingPostJournal = false) {
    if (postOut) *postOut = TxPostInfo{};
    const std::wstring dir = trimSlash(dirIn);
    if (dir.empty() || !dirExists(dir)) return L"";
    if (!safeRootDir(dir)) {
        return L"Cannot recover inside a linked folder (junction or symbolic link): " + dir + L".";
    }
    TxRecord rec;
    if (!readTxRecord(dir, rec)) {
        const std::wstring log = dir + L"\\" + TX_LOG_NAME;
        if (GetFileAttributesW(log.c_str()) == INVALID_FILE_ATTRIBUTES) {
            const DWORD err = GetLastError();
            if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) return L"";
        }
        return L"Cannot read a complete recovery journal. Keep the journal and backup files in " + dir + L" for recovery.";
    }
    for (const auto& entry : rec.entries) {
        if (!safeChildPath(dir, entry.rel) || (!rec.bakName.empty() && !safeChildPath(dir, rec.bakName + L"\\" + entry.rel)))
            return L"Recovery needs a regular file path below " + dir + L". Check the folder and retry.";
    }
    // R01 + F01 + H2: Distinguish missing, different, and unreadable registration values.
    // NEVER roll back or erase a committed install when registration cannot be read!
    bool committedInReg = false;
    if (rec.state == L"COMMITTING" && !rec.opId.empty()) {
        std::wstring uDir, aDir, regOp;
        const RegReadStatus uSt = regGetStatus(UNINSTALL_KEY, L"InstallLocation", uDir, nullptr, ops);
        const RegReadStatus aSt = regGetStatus(APP_KEY, L"InstallDir", aDir, nullptr, ops);
        const RegReadStatus opSt = regGetStatus(APP_KEY, L"LastInstallOpId", regOp, nullptr, ops);
        if (uSt == RegReadStatus::Error || aSt == RegReadStatus::Error || opSt == RegReadStatus::Error) {
            return L"Cannot verify Windows registration for " + dir +
                   L". Original files, journal and backups were preserved; restore registry access and run Setup again.";
        }
        const bool uMatches = (uSt == RegReadStatus::Ok && !uDir.empty() && compareDirectories(trimSlash(uDir), dir) == DirectoryMatch::same);
        const bool aMatches = (aSt == RegReadStatus::Ok && !aDir.empty() && compareDirectories(trimSlash(aDir), dir) == DirectoryMatch::same);
        if (opSt == RegReadStatus::Ok && regOp == rec.opId && (uMatches || aMatches)) {
            committedInReg = true;
        } else if (uMatches && aSt == RegReadStatus::Missing && opSt == RegReadStatus::Missing &&
                   (!rec.prevSameDir || rec.hadAppDir)) {
            // Indeterminate: Installed Apps names this folder while APP_KEY is inaccessible/missing despite prior/expected APP_KEY!
            return L"Cannot verify Windows registration for " + dir +
                   L". Original files, journal and backups were preserved; restore registry access and run Setup again.";
        }
    }
    if (rec.state == L"COMMITTED" || committedInReg) {
        // B15: Check deletion result on regUndoName; if locked, preserve it in COMMITTED journal and return retriable error!
        if (!rec.regUndoName.empty()) {
            if (!deleteFile(dir + L"\\" + rec.regUndoName)) {
                rec.state = L"COMMITTED";
                (void)writeTxRecord(dir, rec);
                return L"Cannot remove temporary registration recovery file (" + rec.regUndoName + L") in " + dir +
                       L". Close any program inspecting it and retry.";
            }
            rec.regUndoName.clear();
        }
        if (!cleanupOwnedTxFolders(dir, rec, true, true)) {
            rec.state = L"COMMITTED";
            (void)writeTxRecord(dir, rec);
            return L"Cannot remove completed temporary backup files in " + dir + L". Close any program inspecting them and retry.";
        }
        if (postOut && (rec.post.hasPrevDir || rec.post.hasPost)) {
            *postOut = rec.post;
        }
        // B04 + R04: Keep PREVDIR/POST durably in the COMMITTED journal when:
        //  (a) installEx is running preflight checks (keepPendingPostJournal == true) so a manifest/path failure never drops PREVDIR/POST, OR
        //  (b) standalone recovery runs while the old moved folder or its integrations still need finishing!
        const bool prevPending = rec.post.hasPrevDir && prevMoveStillNeedsCleanup(rec.post.prevDir, ops);
        if ((keepPendingPostJournal && (rec.post.hasPrevDir || rec.post.hasPost)) || (!keepPendingPostJournal && prevPending)) {
            rec.state = L"COMMITTED";
            rec.bakName.clear();
            rec.stageName.clear();
            rec.entries.clear();
            if (!writeTxRecord(dir, rec))
                return L"Cannot update the recovery journal in " + dir + L". Close any program using it and retry.";
            return L"";
        }
        if (!deleteFile(dir + L"\\" + TX_LOG_NAME))
            return L"Cannot clear the completed journal in " + dir + L". Close any program using it and retry.";
        return L"";
    }
    // R03: Restore persisted fallback registration snapshot BEFORE rolling back files so Windows never points at deleted binaries!
    if (!rec.regUndoName.empty()) {
        if (!restoreRegUndoSnapshot(dir, rec.regUndoName, ops)) {
            return L"A previous installation was interrupted during registration and Windows refused to restore the prior registration values. Restore registry access and run Setup again.";
        }
        if (!deleteFile(dir + L"\\" + rec.regUndoName)) {
            return L"Cannot clear the registration recovery file in " + dir + L". Close any program using it and retry.";
        }
        rec.regUndoName.clear();
    }
    std::vector<std::wstring> unresolved;
    if (rollbackTxRecord(dir, rec, unresolved, deferSelfUninstall)) return L"";
    return L"A previous installation was interrupted and could not finish restoring: " + joinFileList(unresolved) +
           L". Your original files are preserved in " + rec.bakName + L". Close any program using those files and run Setup again to finish recovery.";
}

std::wstring recoverPendingTransaction(const std::wstring& dirIn, const RegOps* ops) {
    return recoverPendingTransactionImpl(dirIn, ops, false);
}

std::wstring commitStagedFiles(const std::wstring& dirIn, const std::wstring& stageDirIn, const std::vector<std::wstring>& relFiles) {
    return commitStagedFilesImpl(dirIn, stageDirIn, relFiles, /*finalizeNow=*/true, L"", nullptr, nullptr);
}
static std::wstring winPath(const std::string& rel) { std::wstring w = widen(rel); for (auto& c : w) if (c == L'/') c = L'\\'; return w; }

// ------------------------------------------------------------------ Meridian itself
bool isMeridianRunning() { return FindWindowW(L"MeridianWnd", nullptr) != nullptr; }

// F11 + H6: Close ONLY Meridian processes whose executable image resides in `targetDir`.
// Handles elevated processes cleanly, deduplicates PIDs, uses a shared deadline, and verifies via Toolhelp snapshot
// so windowless / screensaver `/c` / `/p` instances in `targetDir` cannot slip through while other folders stay untouched.
enum class QueryPidStatus { Ok, Gone, AccessDenied };

static QueryPidStatus queryPidImagePath(DWORD pid, std::wstring& out) {
    out.clear();
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return GetLastError() == ERROR_ACCESS_DENIED ? QueryPidStatus::AccessDenied : QueryPidStatus::Gone;
    std::wstring buf(4096, L'\0');
    DWORD len = (DWORD)buf.size();
    const bool ok = QueryFullProcessImageNameW(proc, 0, &buf[0], &len) != FALSE && len > 0;
    const DWORD err = ok ? 0 : GetLastError();
    CloseHandle(proc);
    if (ok) { buf.resize(len); out = std::move(buf); return QueryPidStatus::Ok; }
    return err == ERROR_ACCESS_DENIED ? QueryPidStatus::AccessDenied : QueryPidStatus::Gone;
}

static bool isRunningImageLocked(const std::wstring& path) {
    if (!fileExists(path)) return false;
    HANDLE h = CreateFileW(path.c_str(), FILE_WRITE_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) { CloseHandle(h); return false; }
    return GetLastError() == ERROR_SHARING_VIOLATION;
}

static bool isMeridianProcessImageName(const wchar_t* exe) {
    if (!exe || !*exe) return false;
    if (_wcsicmp(exe, L"Meridian.exe") == 0 || _wcsicmp(exe, L"Meridian.scr") == 0) return true;
    const size_t len = wcslen(exe);
    if (len >= 11 && _wcsnicmp(exe, L"MERIDI~", 7) == 0) {
        const wchar_t* ext = exe + len - 4;
        if (_wcsicmp(ext, L".exe") == 0 || _wcsicmp(ext, L".scr") == 0) return true;
    }
    return false;
}

static bool closeMeridianInDir(const std::wstring& targetDir, const RegOps* ops = nullptr) {
    if (ops && ops->skipCloseCheck) return true;
    const std::wstring tDir = trimSlash(targetDir);
    if (tDir.empty() || !dirExists(tDir)) return true;

    struct EnumCtx {
        std::wstring targetDir;
        std::vector<std::pair<HWND, DWORD>> hwnds;
        std::set<DWORD> matchedPids;
        bool anyAccessDenied = false;
    } ctx{tDir, {}, {}, false};

    EnumWindows([](HWND w, LPARAM lp) -> BOOL {
        wchar_t cls[64]{};
        if (!GetClassNameW(w, cls, 64) || wcscmp(cls, L"MeridianWnd") != 0) return TRUE;
        auto* c = reinterpret_cast<EnumCtx*>(lp);
        DWORD pid = 0; GetWindowThreadProcessId(w, &pid);
        if (!pid) return TRUE;
        std::wstring img;
        const QueryPidStatus qs = queryPidImagePath(pid, img);
        if (qs == QueryPidStatus::AccessDenied) { c->anyAccessDenied = true; return TRUE; }
        if (qs != QueryPidStatus::Ok || !processMatchesInstallDir(img, c->targetDir)) return TRUE;
        c->hwnds.push_back({w, pid});
        c->matchedPids.insert(pid);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));

    bool allGone = true;
    std::vector<HANDLE> waitProcs;
    for (DWORD pid : ctx.matchedPids) {
        HANDLE syncH = OpenProcess(SYNCHRONIZE, FALSE, pid);
        if (!syncH) {
            if (GetLastError() == ERROR_ACCESS_DENIED) allGone = false; // elevated Meridian in targetDir!
        } else {
            waitProcs.push_back(syncH);
        }
    }
    for (const auto& hp : ctx.hwnds) {
        if (!PostMessageW(hp.first, WM_CLOSE, 0, 0) && GetLastError() == ERROR_ACCESS_DENIED) allGone = false;
    }

    if (!waitProcs.empty()) {
        const ULONGLONG deadline = GetTickCount64() + 10000ULL;
        for (HANDLE proc : waitProcs) {
            const ULONGLONG now = GetTickCount64();
            const DWORD rem = now < deadline ? (DWORD)(deadline - now) : 0u;
            if (WaitForSingleObject(proc, rem) != WAIT_OBJECT_0) allGone = false;
            CloseHandle(proc);
        }
        if (allGone) Sleep(180);
    }

    if (!allGone) return false;

    // Final Toolhelp snapshot verification: catch windowless / `/c` / `/p` / 8.3 `MERIDI~1.SCR` / elevated Meridian in targetDir
    bool anyDenied = ctx.anyAccessDenied;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{}; pe.dwSize = sizeof pe;
        const DWORD selfPid = GetCurrentProcessId();
        if (Process32FirstW(snap, &pe)) {
            do {
                if (pe.th32ProcessID == 0 || pe.th32ProcessID == selfPid) continue;
                if (!isMeridianProcessImageName(pe.szExeFile)) continue;
                std::wstring img;
                const QueryPidStatus qs = queryPidImagePath(pe.th32ProcessID, img);
                if (qs == QueryPidStatus::AccessDenied) { anyDenied = true; continue; }
                if (qs == QueryPidStatus::Ok && processMatchesInstallDir(img, tDir)) {
                    allGone = false;
                    break;
                }
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
    }
    if (allGone && anyDenied) {
        // Elevated Meridian process rejected PROCESS_QUERY_LIMITED_INFORMATION: probe whether targetDir's own PE image is mapped!
        if (isRunningImageLocked(tDir + L"\\Meridian.exe") || isRunningImageLocked(tDir + L"\\Meridian.scr")) {
            allGone = false;
        }
    }
    return allGone;
}

// ------------------------------------------------------------------ shortcuts
static std::wstring linkPath(bool desktop) {
    std::wstring base = knownFolder(desktop ? FOLDERID_Desktop : FOLDERID_Programs);
    return base.empty() ? L"" : base + L"\\Meridian.lnk";
}
static bool makeLink(const std::wstring& lnk, const std::wstring& target, const std::wstring& workDir) {
    IShellLinkW* sl = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&sl)) || !sl) return false;
    sl->SetPath(target.c_str()); sl->SetWorkingDirectory(workDir.c_str()); sl->SetIconLocation(target.c_str(), 0);
    sl->SetDescription(L"Meridian - always-on sky clock");
    IPersistFile* pf = nullptr; bool ok = false;
    if (SUCCEEDED(sl->QueryInterface(IID_IPersistFile, (void**)&pf)) && pf) { ok = SUCCEEDED(pf->Save(lnk.c_str(), TRUE)); pf->Release(); }
    sl->Release();
    return ok;
}
static std::wstring linkTarget(const std::wstring& lnk) {
    std::wstring out; IShellLinkW* sl = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&sl)) || !sl) return out;
    IPersistFile* pf = nullptr;
    if (SUCCEEDED(sl->QueryInterface(IID_IPersistFile, (void**)&pf)) && pf) {
        if (SUCCEEDED(pf->Load(lnk.c_str(), STGM_READ))) { wchar_t b[MAX_PATH * 2]; if (SUCCEEDED(sl->GetPath(b, MAX_PATH * 2, nullptr, SLGP_RAWPATH))) out = b; }
        pf->Release();
    }
    sl->Release();
    return out;
}
static bool removeLinkIfOurs(bool desktop, const std::wstring& exe) {
    std::wstring l = linkPath(desktop);
    if (l.empty() || !fileExists(l)) return true;
    if (!sameFilePath(linkTarget(l), exe)) return true;
    return deleteFile(l);
}

// ------------------------------------------------------------------ screen saver
static void refreshScreenSaver(const RegOps* ops = nullptr) {
    if (ops && ops->skipShell) return;
    wchar_t sysDir[MAX_PATH];
    const UINT sn = GetSystemDirectoryW(sysDir, MAX_PATH);
    if (sn == 0 || sn >= MAX_PATH) return;
    const std::wstring app = std::wstring(sysDir, sn) + L"\\rundll32.exe";
    wchar_t cmd[] = L"rundll32.exe user32.dll,UpdatePerUserSystemParameters 1, True";
    STARTUPINFOW si{}; si.cb = sizeof(si); si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(app.c_str(), cmd, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 10000);
        CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    }
}
// R09: Strictly compare full resolved file identity against current or prior installation (never basename alone!).
static bool isMeridianSaverPath(const std::wstring& scrPath, const std::wstring& dir, const std::wstring& prevDir = L"") {
    if (scrPath.empty()) return false;
    if (sameFilePath(scrPath, dir + L"\\Meridian.scr")) return true;
    if (!prevDir.empty() && sameFilePath(scrPath, prevDir + L"\\Meridian.scr")) return true;
    return false;
}

// R05: Recognize a Meridian.scr genuinely generated by 3.0.5/3.0.5.1 (V1 manifest did not list Meridian.scr):
// requires exact byte+CRC match against installed Meridian.exe AND active SCRNSAVE.EXE pointing to dir\Meridian.scr!
static bool isV1OwnedSaver(const std::wstring& dir, const RegOps* ops, uint32_t* sizeOut = nullptr, uint32_t* crcOut = nullptr) {
    if (!safeChildPath(dir, L"Meridian.scr") || !safeChildPath(dir, L"Meridian.exe")) return false;
    uint32_t scrSz = 0, scrCrc = 0, exeSz = 0, exeCrc = 0;
    if (hashRegularFileStatus(dir + L"\\Meridian.scr", scrSz, scrCrc) != HashStatus::Ok) return false;
    if (hashRegularFileStatus(dir + L"\\Meridian.exe", exeSz, exeCrc) != HashStatus::Ok) return false;
    if (scrSz != exeSz || scrCrc != exeCrc) return false;
    std::wstring curScr;
    if (!regGet(DESKTOP_KEY, L"SCRNSAVE.EXE", curScr, nullptr, ops)) return false;
    if (!sameFilePath(curScr, dir + L"\\Meridian.scr")) return false;
    if (sizeOut) *sizeOut = scrSz;
    if (crcOut) *crcOut = scrCrc;
    return true;
}
// F14 + M3: Check EVERY backup & desktop registry write; handle 8.3 short paths (`MERIDI~1.SCR`); preserve BACKUP_KEY if rollback fails!
static bool setScreenSaver(const std::wstring& dir, int minutes, const RegOps* ops = nullptr, const std::wstring& prevDir = L"") {
    std::wstring scr = dir + L"\\Meridian.scr", cur; DWORD curType = REG_SZ;
    const bool hadCur = regGet(DESKTOP_KEY, L"SCRNSAVE.EXE", cur, &curType, ops);
    std::wstring prevAct, prevWait;
    const bool hadAct = regGet(DESKTOP_KEY, L"ScreenSaveActive", prevAct, nullptr, ops);
    const bool hadWait = regGet(DESKTOP_KEY, L"ScreenSaveTimeOut", prevWait, nullptr, ops);

    const bool savingPrior = !isMeridianSaverPath(cur, dir, prevDir);
    if (savingPrior) {
        regDelTree(BACKUP_KEY, ops);
        bool bkOk = regSet(BACKUP_KEY, L"Saved", L"1", REG_SZ, ops);
        if (bkOk && !cur.empty()) {
            bkOk = regSet(BACKUP_KEY, L"Scr", cur, REG_SZ, ops) &&
                   regSet(BACKUP_KEY, L"ScrType", curType == REG_EXPAND_SZ ? L"REG_EXPAND_SZ" : L"REG_SZ", REG_SZ, ops);
        }
        if (bkOk && !prevAct.empty()) bkOk = regSet(BACKUP_KEY, L"Active", prevAct, REG_SZ, ops);
        if (bkOk && !prevWait.empty()) bkOk = regSet(BACKUP_KEY, L"Wait", prevWait, REG_SZ, ops);
        if (!bkOk) {
            regDelTree(BACKUP_KEY, ops);
            return false;
        }
    }

    const std::wstring timeoutStr = std::to_wstring(std::max(kAwayMin, std::min(kAwayMax, minutes)) * 60);
    const bool ok = regSet(DESKTOP_KEY, L"SCRNSAVE.EXE", scr, REG_SZ, ops) &&
                    regSet(DESKTOP_KEY, L"ScreenSaveActive", L"1", REG_SZ, ops) &&
                    regSet(DESKTOP_KEY, L"ScreenSaveTimeOut", timeoutStr, REG_SZ, ops);
    if (!ok) {
        // Restore previous desktop keys cleanly on partial failure; keep BACKUP_KEY intact if restore itself fails!
        bool restored = true;
        if (hadCur && !cur.empty()) restored &= regSet(DESKTOP_KEY, L"SCRNSAVE.EXE", cur, curType == REG_EXPAND_SZ ? REG_EXPAND_SZ : REG_SZ, ops);
        else restored &= regDelValue(DESKTOP_KEY, L"SCRNSAVE.EXE", ops);
        if (hadAct) restored &= regSet(DESKTOP_KEY, L"ScreenSaveActive", prevAct, REG_SZ, ops);
        else restored &= regDelValue(DESKTOP_KEY, L"ScreenSaveActive", ops);
        if (hadWait) restored &= regSet(DESKTOP_KEY, L"ScreenSaveTimeOut", prevWait, REG_SZ, ops);
        else restored &= regDelValue(DESKTOP_KEY, L"ScreenSaveTimeOut", ops);
        if (savingPrior && restored) regDelTree(BACKUP_KEY, ops);
        return false;
    }
    if (!ops || !ops->skipShell) {
        const UINT sec = (UINT)(std::max(kAwayMin, std::min(kAwayMax, minutes)) * 60);
        SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, TRUE, nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
        SystemParametersInfoW(SPI_SETSCREENSAVETIMEOUT, sec, nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    }
    refreshScreenSaver(ops);
    return true;
}
static bool restoreScreenSaver(const std::wstring& dir, const RegOps* ops = nullptr) {
    std::wstring cur; regGet(DESKTOP_KEY, L"SCRNSAVE.EXE", cur, nullptr, ops);
    if (!sameFilePath(cur, dir + L"\\Meridian.scr")) return true;
    std::wstring saved, scr, scrType, act, wait;
    regGet(BACKUP_KEY, L"Saved", saved, nullptr, ops);
    bool ok = true;
    if (saved == L"1") {
        regGet(BACKUP_KEY, L"Scr", scr, nullptr, ops);
        regGet(BACKUP_KEY, L"ScrType", scrType, nullptr, ops);
        regGet(BACKUP_KEY, L"Active", act, nullptr, ops);
        regGet(BACKUP_KEY, L"Wait", wait, nullptr, ops);
        if (!scr.empty()) ok &= regSet(DESKTOP_KEY, L"SCRNSAVE.EXE", scr, scrType == L"REG_EXPAND_SZ" ? REG_EXPAND_SZ : REG_SZ, ops);
        else ok &= regDelValue(DESKTOP_KEY, L"SCRNSAVE.EXE", ops);
        ok &= regSet(DESKTOP_KEY, L"ScreenSaveActive", act.empty() ? L"0" : act, REG_SZ, ops);
        if (!wait.empty()) ok &= regSet(DESKTOP_KEY, L"ScreenSaveTimeOut", wait, REG_SZ, ops);
    } else {
        ok &= regDelValue(DESKTOP_KEY, L"SCRNSAVE.EXE", ops);
        ok &= regSet(DESKTOP_KEY, L"ScreenSaveActive", L"0", REG_SZ, ops);
    }
    if (ok) {
        if (!ops || !ops->skipShell) {
            const BOOL restoreAct = (saved == L"1" && !scr.empty() && act != L"0") ? TRUE : FALSE;
            SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, (UINT)restoreAct, nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
            if (saved == L"1" && !wait.empty()) {
                const int wSec = _wtoi(wait.c_str());
                if (wSec > 0) SystemParametersInfoW(SPI_SETSCREENSAVETIMEOUT, (UINT)wSec, nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
            }
        }
        refreshScreenSaver(ops);
        regDelTree(BACKUP_KEY, ops);
    }
    return ok;
}

// ------------------------------------------------------------------ what is there now
Existing detect(const RegOps* ops) {
    Existing x;
    std::wstring dir;
    if (!regGet(UNINSTALL_KEY, L"InstallLocation", dir, nullptr, ops) || dir.empty()) regGet(APP_KEY, L"InstallDir", dir, nullptr, ops);
    dir = trimSlash(dir);
    if (dir.empty() || !dirExists(dir)) return x;
    const bool pendingTx = hasPendingTransaction(dir);
    if (!fileExists(dir + L"\\Meridian.exe") && !pendingTx && !hasInstallReceipt(dir) && !hasAnyManifestArtifact(dir)) return x;
    x.found = true; x.dir = dir; x.hasPendingTx = pendingTx;
    regGet(UNINSTALL_KEY, L"DisplayVersion", x.version, nullptr, ops);
    regGet(APP_KEY, L"DisplayCodename", x.codename, nullptr, ops);
    std::wstring run; regGet(RUN_KEY, L"Meridian", run, nullptr, ops);
    x.runAtLogon = sameFilePath(unquotePath(run), dir + L"\\Meridian.exe");
    std::wstring scr, wait, act; regGet(DESKTOP_KEY, L"SCRNSAVE.EXE", scr, nullptr, ops);
    regGet(DESKTOP_KEY, L"ScreenSaveActive", act, nullptr, ops);
    if (act != L"0" && sameFilePath(scr, dir + L"\\Meridian.scr")) {
        x.saver = true;
        regGet(DESKTOP_KEY, L"ScreenSaveTimeOut", wait, nullptr, ops);
        int m = _wtoi(wait.c_str()) / 60;
        x.saverMinutes = std::max(kAwayMin, std::min(kAwayMax, m ? m : 10));
        bool slOn = false, slShut = false;
        int slMin = 60;
        if (readSetupIdlePolicy(slOn, slMin, slShut, ops) && slOn) {
            x.sleep = true;
            x.sleepMinutes = slMin;
            x.sleepShutdown = slShut;
        }
    }
    if (!ops || !ops->skipShell) {
        std::wstring sm = linkPath(false), dk = linkPath(true);
        x.startMenu = !sm.empty() && fileExists(sm);
        x.desktop = !dk.empty() && fileExists(dk);
    }
    // B05: If an interrupted move/update already committed files + registration before Phase 3 integrations ran,
    // resume the recorded POST choices (runAtLogon, saver, sleep, sleepShutdown, shortcuts) as Setup's defaults!
    if (pendingTx) {
        TxRecord txRec;
        if (readTxRecord(dir, txRec) && txRec.post.hasPost) {
            std::wstring regOp;
            const bool regMatches = !txRec.opId.empty() &&
                                    regGetStatus(APP_KEY, L"LastInstallOpId", regOp, nullptr, ops) == RegReadStatus::Ok &&
                                    regOp == txRec.opId;
            if (txRec.state == L"COMMITTED" || (txRec.state == L"COMMITTING" && regMatches)) {
                x.startMenu = txRec.post.startMenu;
                x.desktop = txRec.post.desktop;
                x.runAtLogon = txRec.post.runAtLogon;
                x.saver = txRec.post.saver;
                x.saverMinutes = std::max(kAwayMin, std::min(kAwayMax, txRec.post.saverMin));
                x.sleep = txRec.post.sleep;
                x.sleepMinutes = std::max(kSleepMin, std::min(kSleepMax, txRec.post.sleepMin));
                x.sleepShutdown = txRec.post.sleepShutdown;
            }
        }
    }
    std::vector<ManifestEntry> manifest;
    if (readInstallManifest(dir, manifest) == ManifestStatus::Ok) {
        for (const auto& m : manifest) {
            if (m.group == 1) x.gta = true;
            if (m.group == 2) x.halloween = true;
            if (m.group == 3) x.newyear = true;
            if (m.group == 4) x.christmas = true;
        }
    } else {
        x.gta = dirExists(dir + L"\\themes\\gta6");
        x.halloween = dirExists(dir + L"\\themes\\halloween");
        x.newyear = dirExists(dir + L"\\themes\\newyear");
        x.christmas = dirExists(dir + L"\\themes\\christmas");
    }
    // Upgrades from versions released before New Year existed have neither group 3 nor a recorded PackNewYear choice:
    // default newyear = true on upgrade unless the user explicitly opted out (PackNewYear == 0).
    if (!x.newyear) {
        DWORD nyPref = 1;
        const RegReadStatus nySt = regGetDwordStatus(APP_KEY, L"PackNewYear", nyPref, ops);
        if (nySt == RegReadStatus::Missing || (nySt == RegReadStatus::Ok && nyPref != 0)) x.newyear = true;
    }
    // Upgrades from versions released before Christmas was bundled have neither group 4 nor a recorded PackChristmas choice:
    // default christmas = true on upgrade unless the user explicitly opted out (PackChristmas == 0).
    if (!x.christmas) {
        DWORD xmPref = 1;
        const RegReadStatus xmSt = regGetDwordStatus(APP_KEY, L"PackChristmas", xmPref, ops);
        if (xmSt == RegReadStatus::Missing || (xmSt == RegReadStatus::Ok && xmPref != 0)) x.christmas = true;
    }
    return x;
}

static bool dirRegisteredAsInstall(const std::wstring& dir, const RegOps* ops) {
    std::wstring rec;
    if (regGet(UNINSTALL_KEY, L"InstallLocation", rec, nullptr, ops) && !rec.empty() &&
        compareDirectories(trimSlash(rec), dir) == DirectoryMatch::same) return true;
    if (regGet(APP_KEY, L"InstallDir", rec, nullptr, ops) && !rec.empty() &&
        compareDirectories(trimSlash(rec), dir) == DirectoryMatch::same) return true;
    return false;
}

bool looksInstalled(const std::wstring& dirIn, const RegOps* ops) {
    const std::wstring dir = trimSlash(dirIn);
    if (dir.empty() || !dirExists(dir)) return false;
    return dirRegisteredAsInstall(dir, ops) || hasInstallReceipt(dir) || hasAnyManifestArtifact(dir) || hasPendingTransaction(dir);
}

UninstLaunchAction resolveUninstallerLaunch(const std::wstring& selfExePath, bool fromTemp,
                                            std::wstring& targetDirOut, const RegOps* ops) {
    targetDirOut.clear();
    if (fromTemp || _wcsicmp(exeName(selfExePath).c_str(), L"uninstall.exe") != 0) {
        return UninstLaunchAction::NotUninstaller;
    }
    std::wstring dir = trimSlash(parentDir(selfExePath));
    targetDirOut = dir;
    std::wstring checkDir = dir;
    if (!validInstallDir(checkDir)) return UninstLaunchAction::RejectUnowned;
    return looksInstalled(dir, ops) ? UninstLaunchAction::RunForSelfDir : UninstLaunchAction::RejectUnowned;
}

// ------------------------------------------------------------------ install helpers
struct CoGuard { bool on; CoGuard() { on = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)); } ~CoGuard() { if (on) CoUninitialize(); } };

static bool included(const PayloadEntry& e, const Options& o) { return e.group == 0 || (e.group == 1 && o.gta) || (e.group == 2 && o.halloween) || (e.group == 3 && o.newyear) || (e.group == 4 && o.christmas); }

static const PayloadEntry* findPayloadEntry(const Payload& pl, const std::wstring& rel) {
    for (const auto& e : pl.e) {
        if (pathsEqual(winPath(e.path), rel)) return &e;
    }
    return nullptr;
}

static bool hasManifestRel(const std::vector<ManifestEntry>& v, const std::wstring& rel) {
    for (const auto& m : v) if (pathsEqual(m.rel, rel)) return true;
    return false;
}

struct PendingRemoval {
    ManifestEntry entry;
    const PayloadEntry* legacyMatch = nullptr;
};

// Deletes planned owned removals after the commit has persisted their manifest entries.
// Any blocked/locked file remains in `stillOwnedOut` so the durable manifest never forgets ownership (F06).
static void executePendingRemovals(const std::wstring& dir, const std::vector<PendingRemoval>& removals,
                                   const std::vector<ManifestEntry>& prevManifest, bool hasPrevManifest,
                                   std::vector<std::wstring>& deletedRelsOut,
                                   std::vector<std::wstring>& blockedRelsOut) {
    deletedRelsOut.clear();
    blockedRelsOut.clear();
    std::vector<std::wstring> dirs;
    for (const auto& r : removals) {
        DWORD err = 0;
        const FileOwnership own = classifyFileOwnership(dir, r.entry.rel, r.entry.group, r.legacyMatch,
                                                        prevManifest, hasPrevManifest, false, &err);
        if (own == FileOwnership::Missing) {
            deletedRelsOut.push_back(r.entry.rel);
            continue;
        }
        if (own == FileOwnership::UserOwned) {
            // User modified or supplied this file -> preserve untouched and drop Setup's ownership claim.
            deletedRelsOut.push_back(r.entry.rel);
            continue;
        }
        if (own == FileOwnership::Blocked) {
            blockedRelsOut.push_back(r.entry.rel);
            continue;
        }
        const std::wstring p = dir + L"\\" + r.entry.rel;
        if (!deleteFile(p)) {
            blockedRelsOut.push_back(r.entry.rel);
            continue;
        }
        deletedRelsOut.push_back(r.entry.rel);
        dirs.push_back(parentDir(p));
    }
    std::sort(dirs.begin(), dirs.end(), [](const std::wstring& a, const std::wstring& b) { return a.size() > b.size(); });
    for (auto& d : dirs) { std::wstring p = d; while (p.size() > dir.size() + 1) { if (!RemoveDirectoryW(p.c_str())) break; p = parentDir(p); } }
}

static std::wstring retireOldInstall(const Payload& pl, const std::wstring& oldDir, std::vector<std::wstring>& leftBehindOut,
                                     const RegOps* ops = nullptr, bool* oldUninstSafeOut = nullptr) {
    leftBehindOut.clear();
    if (oldUninstSafeOut) *oldUninstSafeOut = true;
    if (oldDir.empty() || !dirExists(oldDir)) return L"";
    if (!safeRootDir(oldDir)) {
        return L"Cannot safely retire a linked previous install folder (junction or symbolic link): " + oldDir + L".";
    }
    const std::wstring recErr = recoverPendingTransaction(oldDir, ops);
    if (!recErr.empty()) return recErr;
    std::vector<ManifestEntry> manifest;
    int manifestVer = 0;
    const ManifestStatus ms = readInstallManifest(oldDir, manifest, &manifestVer);
    if (ms == ManifestStatus::BlockedOrCorrupt) {
        return L"Could not read the install manifest (.meridian-manifest) in " + oldDir + L". Close any program using it and try again.";
    }
    const bool hasManifest = (ms == ManifestStatus::Ok);
    if (hasManifest && !findManifestEntry(manifest, L"Meridian.scr")) {
        uint32_t sSz = 0, sCrc = 0;
        if ((manifestVer == 1 && isV1OwnedSaver(oldDir, ops, &sSz, &sCrc)) || isAppOwnedSaver(oldDir, &sSz, &sCrc)) {
            manifest.push_back({0, sSz, sCrc, L"Meridian.scr"});
        }
    }

    struct Target { std::wstring rel; int group; const PayloadEntry* pe; };
    std::vector<Target> targets;
    auto addTarget = [&](const std::wstring& rel, int group, const PayloadEntry* pe) {
        for (const auto& t : targets) if (pathsEqual(t.rel, rel)) return;
        targets.push_back({rel, group, pe});
    };
    if (hasManifest) {
        // Authoritative: retire strictly using the old installation's manifest (includes Meridian.scr & sidecars iff Setup owned them).
        for (const auto& m : manifest) addTarget(m.rel, m.group, findPayloadEntry(pl, m.rel));
    } else {
        for (const auto& e : pl.e) addTarget(winPath(e.path), (int)e.group, &e);
        // Legacy no-manifest install: include Meridian.scr ONLY if classifyFileOwnership verifies it matches Meridian.exe!
        addTarget(L"Meridian.scr", 0, findPayloadEntry(pl, L"Meridian.exe"));
    }

    // Check Meridian.scr BEFORE deleting Meridian.exe in legacy no-manifest installs so byte comparison works!
    std::stable_sort(targets.begin(), targets.end(), [](const Target& a, const Target& b) {
        return pathsEqual(a.rel, L"Meridian.scr") && !pathsEqual(b.rel, L"Meridian.scr");
    });

    std::vector<std::wstring> dirs;
    std::vector<ManifestEntry> remainingOwned;
    bool scrFailedLegacy = false;
    bool anyUnverifiedLegacy = false;
    for (const auto& t : targets) {
        if (!safeChildPath(oldDir, t.rel)) {
            leftBehindOut.push_back(t.rel);
            if (!hasManifest) anyUnverifiedLegacy = true;
            continue;
        }
        uint32_t dSz = 0, dCrc = 0;
        const FileOwnership own = classifyFileOwnership(oldDir, t.rel, t.group, t.pe, manifest, hasManifest, false, nullptr, &dSz, &dCrc);
        if (own == FileOwnership::Missing || own == FileOwnership::UserOwned) continue;
        auto keepEntry = [&]() {
            if (const ManifestEntry* orig = hasManifest ? findManifestEntry(manifest, t.rel) : nullptr) {
                remainingOwned.push_back(*orig);
            } else {
                remainingOwned.push_back({t.group, dSz, dCrc, t.rel});
            }
        };
        // H4: In legacy mode, keep Meridian.exe on disk if Meridian.scr was locked so a retry can still verify Meridian.scr!
        if (!hasManifest && scrFailedLegacy && pathsEqual(t.rel, L"Meridian.exe")) {
            leftBehindOut.push_back(t.rel);
            keepEntry();
            continue;
        }
        if (own == FileOwnership::Blocked) {
            leftBehindOut.push_back(t.rel);
            if (hasManifest) keepEntry();
            else anyUnverifiedLegacy = true;
            if (!hasManifest && pathsEqual(t.rel, L"Meridian.scr")) scrFailedLegacy = true;
            continue;
        }
        std::wstring p = oldDir + L"\\" + t.rel;
        if (!deleteFile(p)) {
            leftBehindOut.push_back(t.rel);
            keepEntry();
            if (!hasManifest && pathsEqual(t.rel, L"Meridian.scr")) scrFailedLegacy = true;
        } else {
            dirs.push_back(parentDir(p));
        }
    }

    bool oldUninstSafe = hasManifest;
    auto refreshLegacyUninstaller = [&]() {
        if (hasManifest || !safeChildPath(oldDir, L"uninstall.exe")) return;
        wchar_t me[MAX_PATH * 2]; DWORD n = GetModuleFileNameW(nullptr, me, MAX_PATH * 2);
        std::vector<uint8_t> self;
        if (n > 0 && n < MAX_PATH * 2 && readWhole(me, self)) {
            oldUninstSafe = writeAtomicControlFile(oldDir, L"uninstall.exe", std::string((const char*)self.data(), self.size()));
        }
    };

    if (!leftBehindOut.empty()) {
        // H5 + M5: Persist manifest ONLY when sizes/CRCs are verified (never write 0/00000000 for blocked legacy files!);
        // always keep OWNER_FILE stamped so partial moves stay verified-owned for cleanup & never touch newDir!
        if (!remainingOwned.empty() && (hasManifest || !anyUnverifiedLegacy)) {
            (void)writeAtomicControlFile(oldDir, MANIFEST_FILE, formatInstallManifest(remainingOwned));
        }
        if (!hasInstallReceipt(oldDir)) {
            (void)writeAtomicControlFile(oldDir, OWNER_FILE, std::string(OWNER_TEXT, sizeof OWNER_TEXT - 1));
        }
        refreshLegacyUninstaller();
    } else {
        // R02: Keep a valid empty manifest through uninstall.exe removal so a locked uninstall.exe NEVER degrades retry to legacy rules!
        bool emptyManifestOk = true;
        if (hasManifest) {
            emptyManifestOk = writeAtomicControlFile(oldDir, MANIFEST_FILE, formatInstallManifest({}));
            if (!emptyManifestOk) leftBehindOut.push_back(MANIFEST_FILE);
        }
        if (emptyManifestOk) {
            if (!deleteFile(oldDir + L"\\uninstall.exe")) {
                leftBehindOut.push_back(L"uninstall.exe");
                if (!hasInstallReceipt(oldDir)) {
                    (void)writeAtomicControlFile(oldDir, OWNER_FILE, std::string(OWNER_TEXT, sizeof OWNER_TEXT - 1));
                }
                if (!hasManifest) oldUninstSafe = false; // legacy uninstall.exe is still locked on disk!
            } else {
                if (hasAnyManifestArtifact(oldDir) && !deleteFile(oldDir + L"\\" + MANIFEST_FILE)) {
                    leftBehindOut.push_back(MANIFEST_FILE);
                } else if (hasAnyReceiptArtifact(oldDir) && !deleteFile(oldDir + L"\\" + OWNER_FILE)) {
                    leftBehindOut.push_back(OWNER_FILE);
                } else {
                    if (safeChildPath(oldDir, SAVER_OWNER_FILE) && hasSaverOwnerHeader(oldDir + L"\\" + SAVER_OWNER_FILE)) {
                        (void)deleteFile(oldDir + L"\\" + SAVER_OWNER_FILE);
                    }
                    cleanupOwnedTxAt(oldDir);
                }
            }
        }
    }
    if (oldUninstSafeOut) *oldUninstSafeOut = oldUninstSafe;
    std::sort(dirs.begin(), dirs.end(), [](const std::wstring& a, const std::wstring& b) { return a.size() > b.size(); });
    for (auto& d : dirs) { std::wstring p = d; while (p.size() > oldDir.size()) { if (!RemoveDirectoryW(p.c_str())) break; p = parentDir(p); } }
    RemoveDirectoryW((oldDir + L"\\themes").c_str());
    RemoveDirectoryW(oldDir.c_str());
    return L"";
}

class RegistrationTransaction {
public:
    explicit RegistrationTransaction(bool enabled, std::function<bool()> onBeforeDirectWrite = {})
        : onBeforeDirectWrite_(std::move(onBeforeDirectWrite)) {
        if (enabled) {
            handle_ = CreateTransaction(nullptr, nullptr, 0, 0, 0, 0, nullptr);
            if (handle_ == INVALID_HANDLE_VALUE) {
                const DWORD err = GetLastError();
                if (err == ERROR_CALL_NOT_IMPLEMENTED || err == ERROR_NOT_SUPPORTED) fallbackDirect_ = true;
            }
        }
    }
    ~RegistrationTransaction() {
        if (handle_ != INVALID_HANDLE_VALUE) {
            if (!committed_) RollbackTransaction(handle_);
            CloseHandle(handle_);
        }
        if (fallbackDirect_ && !committed_) {
            for (size_t i = saved_.size(); i-- > 0;) {
                const SavedVal& sv = saved_[i];
                HKEY reg = nullptr;
                if (RegOpenKeyExW(HKEY_CURRENT_USER, sv.key.c_str(), 0, KEY_SET_VALUE, &reg) == ERROR_SUCCESS) {
                    if (sv.existed) RegSetValueExW(reg, sv.name.c_str(), 0, sv.type, sv.data.empty() ? nullptr : sv.data.data(), (DWORD)sv.data.size());
                    else RegDeleteValueW(reg, sv.name.c_str());
                    RegCloseKey(reg);
                }
            }
        }
    }
    RegistrationTransaction(const RegistrationTransaction&) = delete;
    RegistrationTransaction& operator=(const RegistrationTransaction&) = delete;
    bool write(const wchar_t* key, const wchar_t* name, DWORD type, const void* value, DWORD size) {
        if (handle_ != INVALID_HANDLE_VALUE) {
            HKEY reg = nullptr;
            const LSTATUS kr = RegCreateKeyTransactedW(HKEY_CURRENT_USER, key, 0, nullptr, 0, KEY_SET_VALUE, nullptr,
                                                       &reg, nullptr, handle_, nullptr);
            if (kr != ERROR_SUCCESS) {
                if (!anyTransactedWrite_ && (kr == ERROR_CALL_NOT_IMPLEMENTED || kr == ERROR_NOT_SUPPORTED)) {
                    RollbackTransaction(handle_);
                    CloseHandle(handle_);
                    handle_ = INVALID_HANDLE_VALUE;
                    fallbackDirect_ = true;
                } else {
                    return false;
                }
            } else {
                const LSTATUS result = RegSetValueExW(reg, name, 0, type, static_cast<const BYTE*>(value), size);
                RegCloseKey(reg);
                if (result == ERROR_SUCCESS) { anyTransactedWrite_ = true; return true; }
                return false;
            }
        }
        if (fallbackDirect_) {
            if (!durableUndoPrepared_) {
                if (onBeforeDirectWrite_ && !onBeforeDirectWrite_()) return false;
                durableUndoPrepared_ = true;
            }
            snapshotOnce(key, name);
            HKEY reg = nullptr;
            if (RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &reg, nullptr) != ERROR_SUCCESS) return false;
            const LSTATUS result = RegSetValueExW(reg, name, 0, type, static_cast<const BYTE*>(value), size);
            RegCloseKey(reg);
            return result == ERROR_SUCCESS;
        }
        return false;
    }
    bool commit() {
        if (handle_ != INVALID_HANDLE_VALUE) {
            committed_ = CommitTransaction(handle_) != FALSE;
            return committed_;
        }
        if (fallbackDirect_) {
            committed_ = true;
            return true;
        }
        return false;
    }
private:
    struct SavedVal {
        std::wstring key, name;
        bool existed = false;
        DWORD type = 0;
        std::vector<BYTE> data;
    };
    void snapshotOnce(const wchar_t* key, const wchar_t* name) {
        for (const auto& s : saved_) {
            if (_wcsicmp(s.key.c_str(), key) == 0 && _wcsicmp(s.name.c_str(), name) == 0) return;
        }
        SavedVal sv; sv.key = key; sv.name = name;
        HKEY reg = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_QUERY_VALUE, &reg) == ERROR_SUCCESS) {
            DWORD ty = 0, cb = 0;
            if (RegQueryValueExW(reg, name, nullptr, &ty, nullptr, &cb) == ERROR_SUCCESS) {
                sv.existed = true; sv.type = ty;
                sv.data.resize(cb);
                if (cb > 0 && RegQueryValueExW(reg, name, nullptr, &ty, sv.data.data(), &cb) != ERROR_SUCCESS) {
                    sv.existed = false; sv.data.clear();
                }
            }
            RegCloseKey(reg);
        }
        saved_.push_back(std::move(sv));
    }
    std::function<bool()> onBeforeDirectWrite_;
    HANDLE handle_ = INVALID_HANDLE_VALUE;
    bool fallbackDirect_ = false;
    bool durableUndoPrepared_ = false;
    bool committed_ = false;
    bool anyTransactedWrite_ = false;
    std::vector<SavedVal> saved_;
};

static bool writeRegistrationEntries(const std::wstring& dir, DWORD estSizeKb, const std::wstring& opId, const RegOps* ops,
                                     TxRecord* activeTx = nullptr, int packNewYear = -1, int packChristmas = -1) {
    const std::wstring exe = dir + L"\\Meridian.exe";
    const bool useHook = ops && (ops->setStr || ops->setDword);
    auto prepareDurableUndo = [&]() -> bool {
        if (!activeTx) return true;
        if (!writeRegUndoSnapshot(dir, ops)) return false;
        activeTx->regUndoName = REGUNDO_FILE;
        if (!writeTxRecord(dir, *activeTx)) {
            deleteFile(dir + L"\\" + REGUNDO_FILE);
            activeTx->regUndoName.clear();
            return false;
        }
        return true;
    };
    // R03: For RegOps hooks (no KTM), persist crash-durable registry undo BEFORE the very first registry write!
    if (useHook && !prepareDurableUndo()) return false;
    RegistrationTransaction transaction(!useHook, prepareDurableUndo);
    auto setS = [&](const wchar_t* key, const wchar_t* name, const std::wstring& v, DWORD type = REG_SZ) -> bool {
        if (useHook) return ops->setStr && ops->setStr(key, name, v, type);
        return transaction.write(key, name, type, v.c_str(), static_cast<DWORD>((v.size() + 1) * sizeof(wchar_t)));
    };
    auto setD = [&](const wchar_t* key, const wchar_t* name, DWORD v) -> bool {
        if (useHook) return ops->setDword && ops->setDword(key, name, v);
        return transaction.write(key, name, REG_DWORD, &v, sizeof v);
    };

    // H2: Always write `LastInstallOpId` VERY LAST (after ALL UNINSTALL_KEY + APP_KEY values) so partial failure never stamps commit!
    return setS(APP_KEY, L"InstallDir", dir) &&
           setS(APP_KEY, L"DisplayCodename", APP_CODENAME) &&
           (packNewYear < 0 || setD(APP_KEY, L"PackNewYear", (DWORD)(packNewYear ? 1 : 0))) &&
           (packChristmas < 0 || setD(APP_KEY, L"PackChristmas", (DWORD)(packChristmas ? 1 : 0))) &&
           setS(UNINSTALL_KEY, L"DisplayName", L"Meridian") &&
           setS(UNINSTALL_KEY, L"DisplayVersion", widen(APP_VERSION)) &&
           setS(UNINSTALL_KEY, L"Publisher", L"Meridian") &&
           setS(UNINSTALL_KEY, L"DisplayIcon", exe) &&
           setS(UNINSTALL_KEY, L"InstallLocation", dir) &&
           setS(UNINSTALL_KEY, L"UninstallString", L"\"" + dir + L"\\uninstall.exe\" /uninstall") &&
           setS(UNINSTALL_KEY, L"QuietUninstallString", L"\"" + dir + L"\\uninstall.exe\" /uninstall /S") &&
           setS(UNINSTALL_KEY, L"Comments", L"Meridian " + widen(APP_VERSION) + L" (" + std::wstring(APP_CODENAME) + L") - Sonnet Edition") &&
           setD(UNINSTALL_KEY, L"NoModify", 1) &&
           setD(UNINSTALL_KEY, L"NoRepair", 1) &&
           setD(UNINSTALL_KEY, L"EstimatedSize", estSizeKb) &&
           (opId.empty() || setS(APP_KEY, L"LastInstallOpId", opId)) &&
           (useHook || transaction.commit());
}

// F02: Quote the old executable with `/uninstall` ONLY when oldDir\uninstall.exe is verified self-dir-bound;
// never direct users to execute an unrefreshed legacy pre-3.0.5 uninstaller that would target newDir!
static std::wstring formatMoveWarning(const std::wstring& newDir, const std::wstring& oldDir,
                                      const std::vector<std::wstring>& leftBehind, bool oldUninstSafe = true) {
    if (oldUninstSafe) {
        return L"Meridian moved to " + newDir + L", but these old files in " + oldDir +
               L" could not be removed: " + joinFileList(leftBehind) +
               L". Close any program using them and run \"" + oldDir + L"\\uninstall.exe\" /uninstall to finish cleanup.";
    }
    return L"Meridian moved to " + newDir + L", but these old files in " + oldDir +
           L" could not be removed: " + joinFileList(leftBehind) +
           L". Close any program using them and click Clean up old folder (or delete the leftover files in " + oldDir + L") to finish cleanup.";
}

std::wstring registerAndRetireMove(const Payload& pl, const std::wstring& dirIn, const std::wstring& prevDirIn, DWORD estSizeKb,
                                   const RegOps* ops, std::vector<std::wstring>* warnings) {
    const std::wstring dir = trimSlash(dirIn);
    const std::wstring prevDir = trimSlash(prevDirIn);
    if (!safeRootDir(dir)) return L"Cannot register a linked install folder (junction or symbolic link). Choose a regular folder instead.";
    const DirectoryMatch match = prevDir.empty() ? DirectoryMatch::same : compareDirectories(dir, prevDir);
    if (match == DirectoryMatch::unknown) return L"Cannot identify both install folders. The previous files have been retained.";
    if (match == DirectoryMatch::different) {
        if (!safeRootDir(prevDir)) return L"Cannot safely retire a linked previous install folder (junction or symbolic link).";
        const std::wstring prevRecErr = recoverPendingTransaction(prevDir, ops);
        if (!prevRecErr.empty()) return prevRecErr;
        std::vector<ManifestEntry> prevMan;
        const ManifestStatus pms = readInstallManifest(prevDir, prevMan);
        if (pms == ManifestStatus::BlockedOrCorrupt) {
            return L"Could not read the install manifest in " + prevDir + L". Close any program using it and try again.";
        }
        if (pms == ManifestStatus::Ok) {
            for (const auto& m : prevMan) if (!safeChildPath(prevDir, m.rel))
                return L"Cannot safely retire a linked or inaccessible path in the previous install folder.";
        } else {
            for (const auto& entry : pl.e) if (!safeChildPath(prevDir, winPath(entry.path)))
                return L"Cannot safely retire a linked or inaccessible path in the previous install folder.";
        }
    }

    if (!writeRegistrationEntries(dir, estSizeKb, L"", ops)) {
        if (match == DirectoryMatch::different) {
            return L"Could not update Windows registration for the new folder (" + dir + L"). Your previous installation in " + prevDir + L" was kept untouched.";
        }
        return L"Windows denied writing the app registration entries for " + dir + L". Check your permissions and try again.";
    }

    if (match == DirectoryMatch::different) {
        std::vector<std::wstring> leftBehind;
        bool oldUninstSafe = true;
        const std::wstring retireErr = retireOldInstall(pl, prevDir, leftBehind, ops, &oldUninstSafe);
        if (!retireErr.empty()) return retireErr;
        if (!leftBehind.empty()) {
            const std::wstring msg = formatMoveWarning(dir, prevDir, leftBehind, oldUninstSafe);
            if (warnings) warnings->push_back(msg);
            else return msg;
        }
    }
    return L"";
}

InstallResult installEx(const Payload& pl, const Options& o, const Progress& pr, const RegOps* ops) {
    InstallResult res;
    CoGuard co;
    std::wstring dir = trimSlash(o.dir);
    if (!validInstallDir(dir)) {
        res.error = L"That is not a folder path I can use. Choose a full folder path like C:\\Users\\you\\Meridian (a drive letter, a colon and a backslash, with nothing like C:folder or ..\\ in it).";
        return res;
    }
    dir = trimSlash(dir);
    if (dir.size() > 210) {
        res.error = L"That folder path is too long. Choose a shorter one.";
        return res;
    }
    if (!safeRootDir(dir)) {
        res.error = L"Setup cannot install into a linked folder (junction or symbolic link). Choose a regular folder instead.";
        return res;
    }
    const Existing prev = detect(ops);
    pr(0.01, L"Getting ready");
    if (!closeMeridianInDir(dir, ops) || (prev.found && !sameInstallDir(prev.dir, dir) && !closeMeridianInDir(prev.dir, ops))) {
        res.stillRunning = true;
        res.error = L"Meridian is still running. Close it (right-click its icon in the taskbar, then Close window) and try again.";
        return res;
    }
    if (!makeDirs(dir)) { res.error = L"I could not create " + dir + L". Choose a folder inside your own user folder, or run setup as administrator."; return res; }
    const DirectoryMatch match = prev.found ? compareDirectories(dir, prev.dir) : DirectoryMatch::different;
    if (match == DirectoryMatch::unknown) { res.error = L"Cannot verify the identity of the old and new install folders. Check access and retry."; return res; }
    for (const wchar_t* ctrl : {OWNER_FILE, MANIFEST_FILE, TX_LOG_NAME, REGUNDO_FILE, UNINST_STATE_FILE, SAVER_OWNER_FILE, L".meridian-tx.log.tmp", L".meridian-manifest.tmp"}) {
        if (!safeChildPath(dir, ctrl)) { res.error = L"Setup cannot safely access internal control file " + std::wstring(ctrl) + L". Check the selected folder for links or access restrictions."; return res; }
    }
    bool movedDir = prev.found && match == DirectoryMatch::different;
    std::wstring effectivePrevDir = movedDir ? prev.dir : L"";
    TxPostInfo recoveredPost;
    bool hadDurableRecoveredMove = false;
    {
        // B04: Keep any COMMITTED journal with PREVDIR/POST durably on disk across preflight checks so a second failure never loses prevDir!
        std::wstring recErr = recoverPendingTransactionImpl(dir, ops, false, &recoveredPost, /*keepPendingPostJournal=*/true);
        if (!recErr.empty()) { res.error = recErr; return res; }
        // R04: If an interrupted move had already committed registration in `dir`, resume retiring `recoveredPost.prevDir` and clearing its integrations!
        if (!movedDir && recoveredPost.hasPrevDir && !recoveredPost.prevDir.empty() &&
            compareDirectories(dir, recoveredPost.prevDir) == DirectoryMatch::different) {
            if (prevMoveStillNeedsCleanup(recoveredPost.prevDir, ops)) {
                if (!closeMeridianInDir(recoveredPost.prevDir, ops)) {
                    res.stillRunning = true;
                    res.error = L"Meridian is still running from the previous folder. Close it and try again.";
                    return res;
                }
                movedDir = true;
                effectivePrevDir = recoveredPost.prevDir;
                hadDurableRecoveredMove = true;
            }
        }
        if (movedDir) {
            std::wstring prevRecErr = recoverPendingTransaction(effectivePrevDir, ops);
            if (!prevRecErr.empty()) { res.error = prevRecErr; return res; }
        }
    }
    const bool updatingHere = looksInstalled(dir, ops);
    std::vector<ManifestEntry> prevManifest;
    int prevManifestVer = 0;
    bool hasPrevManifest = false;
    if (updatingHere) {
        const ManifestStatus pms = readInstallManifest(dir, prevManifest, &prevManifestVer);
        if (pms == ManifestStatus::BlockedOrCorrupt) {
            res.error = L"Could not read the install manifest (.meridian-manifest) in " + dir + L". Close any program using it and try again.";
            return res;
        }
        hasPrevManifest = (pms == ManifestStatus::Ok);
        // R05 + B02: Recognize a Meridian.scr generated by 3.0.5/3.0.5.1 (V1 manifest) OR by the app's Settings > Away (.meridian-saver-owner)!
        if (hasPrevManifest && !findManifestEntry(prevManifest, L"Meridian.scr")) {
            uint32_t sSz = 0, sCrc = 0;
            if ((prevManifestVer == 1 && isV1OwnedSaver(dir, ops, &sSz, &sCrc)) || isAppOwnedSaver(dir, &sSz, &sCrc)) {
                prevManifest.push_back({0, sSz, sCrc, L"Meridian.scr"});
            }
        }
    }
    // R06 + B08: Preflight ONLY the paths this operation actually generates (using compact 13-char `.m-s-`/`.m-b-` names).
    // Never add a blanket `.meridian-new` budget to unmodified files on repair; sidecars are length-checked per modified file below!
    constexpr size_t kTxDirOverhead = 1 + 13 + 1; // "\.m-s-xxxxxxxx\"
    {
        size_t maxGenPath = dir.size() + 1 + 36; // control files + temp suffixes
        for (const auto& entry : pl.e) {
            if (!included(entry, o)) continue;
            const size_t relLen = winPath(entry.path).size();
            maxGenPath = std::max(maxGenPath, dir.size() + kTxDirOverhead + relLen);
        }
        for (const auto& m : prevManifest) {
            maxGenPath = std::max(maxGenPath, dir.size() + kTxDirOverhead + m.rel.size());
        }
        if (maxGenPath > 255) {
            res.error = L"That folder path is too long. Choose a shorter one.";
            return res;
        }
    }
    // M4: Check safeChildPath strictly on in-scope paths (selected payload entries + existing manifest entries), never unselected optional packs!
    for (const auto& entry : pl.e) {
        if (!included(entry, o)) continue;
        const auto rel = winPath(entry.path);
        if (!safeChildPath(dir, rel)) {
            res.error = L"Setup cannot safely access the payload path " + rel + L". Check the selected folder for links or access restrictions.";
            return res;
        }
    }
    for (const auto& m : prevManifest) {
        if (!safeChildPath(dir, m.rel)) {
            res.error = L"Setup cannot safely access the installed path " + m.rel + L". Check the selected folder for links or access restrictions.";
            return res;
        }
    }
    if (movedDir && dirExists(effectivePrevDir)) {
        if (!safeRootDir(effectivePrevDir)) {
            res.error = L"Setup cannot safely retire the previous linked install folder (" + effectivePrevDir + L").";
            return res;
        }
        std::vector<ManifestEntry> oldMan;
        const ManifestStatus oms = readInstallManifest(effectivePrevDir, oldMan);
        if (oms == ManifestStatus::BlockedOrCorrupt) {
            res.error = L"Could not read the install manifest (.meridian-manifest) in " + effectivePrevDir + L". Close any program using it and try again.";
            return res;
        }
        if (oms == ManifestStatus::Ok) {
            for (const auto& m : oldMan) {
                if (!safeChildPath(effectivePrevDir, m.rel)) {
                    res.error = L"Setup cannot safely access " + m.rel + L" in the previous folder. Check for links or access restrictions.";
                    return res;
                }
            }
        } else {
            for (const auto& entry : pl.e) {
                const auto rel = winPath(entry.path);
                if (!safeChildPath(effectivePrevDir, rel)) {
                    res.error = L"Setup cannot safely access " + rel + L" in the previous folder. Check for links or access restrictions.";
                    return res;
                }
            }
        }
    }
    if (!updatingHere) {
        std::vector<std::wstring> reserved = {OWNER_FILE, MANIFEST_FILE, L".meridian-manifest.tmp",
            TX_LOG_NAME, REGUNDO_FILE, UNINST_STATE_FILE, SAVER_OWNER_FILE, L".meridian-tx.log.tmp", L"Meridian.scr", L"uninstall.exe",
            L"Meridian.exe.old", L"Meridian.scr.old", L"uninstall.exe.old",
            L"Meridian.exe.new", L"Meridian.scr.new", L"uninstall.exe.new"};
        for (const auto& entry : pl.e) if (included(entry, o)) reserved.push_back(winPath(entry.path));
        for (const auto& name : reserved) {
            const std::wstring path = dir + L"\\" + name;
            if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
                res.error = L"An existing file or folder would be replaced: " + path + L". Choose a different install folder.";
                return res;
            }
            const DWORD err = GetLastError();
            if (err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND) {
                res.error = L"Cannot check the destination " + path + L": " + lastErrorText(err) + L".";
                return res;
            }
        }
    }

    std::wstring stageLeaf;
    const std::wstring stageDir = makeShortTxDir(dir, L".m-s-", stageLeaf);
    if (stageDir.empty()) { res.error = L"Could not create temporary staging folder inside " + dir + L"."; return res; }

    double total = 0, done = 0;
    for (auto& e : pl.e) if (included(e, o)) total += (double)e.size + 4096;
    total = std::max(1.0, total);
    std::vector<uint8_t> exeData, buf;
    std::vector<std::wstring> relFiles;
    std::vector<ManifestEntry> activeManifest;
    std::vector<std::wstring> infoWarns;

    for (auto& e : pl.e) {
        if (!included(e, o)) continue;
        std::wstring rel = winPath(e.path);
        pr(0.04 + 0.56 * done / total, L"Unpacking " + exeName(rel));
        if (!Payload::unpack(e, buf)) { deleteTree(stageDir); res.error = L"The setup file is damaged (" + exeName(rel) + L" would not unpack). Download it again."; return res; }
        if (e.path == "Meridian.exe") exeData = buf;

        if (updatingHere) {
            DWORD chkErr = 0;
            uint32_t diskSz = 0, diskCrc = 0;
            const FileOwnership own = classifyFileOwnership(dir, rel, (int)e.group, &e, prevManifest, hasPrevManifest,
                                                            /*allowAdoptedSidecar=*/true, &chkErr, &diskSz, &diskCrc);
            if (own == FileOwnership::Blocked) {
                deleteTree(stageDir);
                res.error = L"Could not inspect " + rel + L": " + lastErrorText(chkErr ? chkErr : ERROR_SHARING_VIOLATION) + L". Close any program using it and try again.";
                return res;
            }
            if (own == FileOwnership::UserOwned) {
                const uint32_t newCrc = crc::crc32(buf.data(), buf.size());
                const bool sameBytes = diskSz == (uint32_t)buf.size() && diskCrc == newCrc;
                const std::wstring sidecarRel = rel + SIDECAR_SUFFIX;
                bool wroteSidecar = false;
                const bool sidecarFits = (dir.size() + kTxDirOverhead + sidecarRel.size() <= 255);
                if (!sameBytes && sidecarFits && safeChildPath(dir, sidecarRel)) {
                    const FileOwnership scOwn = classifyFileOwnership(dir, sidecarRel, (int)e.group, nullptr, prevManifest, hasPrevManifest);
                    if (scOwn == FileOwnership::Missing || scOwn == FileOwnership::Owned) {
                        std::wstring err = writeNewFile(stageDir + L"\\" + sidecarRel, buf.data(), buf.size());
                        if (!err.empty()) { deleteTree(stageDir); res.error = err; return res; }
                        relFiles.push_back(sidecarRel);
                        activeManifest.push_back({(int)e.group, (uint32_t)buf.size(), newCrc, sidecarRel});
                        wroteSidecar = true;
                    } else if (scOwn == FileOwnership::Blocked) {
                        // L2: Keep locked previously tracked sidecar in activeManifest rather than misrouting it to obsolete removal!
                        if (const ManifestEntry* origSc = findManifestEntry(prevManifest, sidecarRel)) {
                            activeManifest.push_back(*origSc);
                        }
                        res.actionWarnings.push_back(L"Could not refresh packaged copy " + sidecarRel + L" because it is currently locked.");
                    }
                }
                infoWarns.push_back(wroteSidecar
                    ? (L"Kept your custom " + rel + L" (packaged copy saved as " + sidecarRel + L").")
                    : (L"Kept your custom " + rel + L" untouched."));
                done += (double)e.size + 4096;
                continue;
            }
        }

        std::wstring err = writeNewFile(stageDir + L"\\" + rel, buf.data(), buf.size());
        if (!err.empty()) { deleteTree(stageDir); res.error = err; return res; }
        relFiles.push_back(rel);
        activeManifest.push_back({(int)e.group, (uint32_t)buf.size(), crc::crc32(buf.data(), buf.size()), rel});
        done += (double)e.size + 4096;
    }
    if (exeData.empty()) { deleteTree(stageDir); res.error = L"The setup file does not contain Meridian.exe."; return res; }

    pr(0.64, L"Staging the uninstaller");
    size_t extraBytes = 0;
    {
        wchar_t me[MAX_PATH * 2]; DWORD n = GetModuleFileNameW(nullptr, me, MAX_PATH * 2);
        std::vector<uint8_t> self;
        if (!n || n >= MAX_PATH * 2 || !readWhole(me, self)) {
            deleteTree(stageDir);
            res.error = L"Could not copy the uninstaller to " + dir + L".";
            return res;
        }
        std::wstring err = writeNewFile(stageDir + L"\\uninstall.exe", self.data(), self.size());
        if (!err.empty()) { deleteTree(stageDir); res.error = err; return res; }
        relFiles.push_back(L"uninstall.exe");
        extraBytes += self.size();
    }

    // F05: Track Meridian.scr in the manifest when Setup creates it; never overwrite an independent Meridian.scr.
    bool saverFileReady = false;
    if (o.saver) {
        bool canWriteSaver = true;
        if (updatingHere) {
            DWORD chkErr = 0;
            const FileOwnership scrOwn = classifyFileOwnership(dir, L"Meridian.scr", 0, findPayloadEntry(pl, L"Meridian.exe"),
                                                               prevManifest, hasPrevManifest, false, &chkErr);
            if (scrOwn == FileOwnership::Blocked) {
                deleteTree(stageDir);
                res.error = L"Could not inspect Meridian.scr: " + lastErrorText(chkErr ? chkErr : ERROR_SHARING_VIOLATION) + L". Close any program using it and try again.";
                return res;
            }
            if (scrOwn == FileOwnership::UserOwned) {
                canWriteSaver = false;
                res.actionWarnings.push_back(L"Kept an independent Meridian.scr in " + dir + L", so the Meridian screen saver was not enabled.");
            }
        }
        if (canWriteSaver) {
            std::wstring err = writeNewFile(stageDir + L"\\Meridian.scr", exeData.data(), exeData.size());
            if (!err.empty()) { deleteTree(stageDir); res.error = err; return res; }
            relFiles.push_back(L"Meridian.scr");
            activeManifest.push_back({0, (uint32_t)exeData.size(), crc::crc32(exeData.data(), exeData.size()), L"Meridian.scr"});
            extraBytes += exeData.size();
            saverFileReady = true;
        }
    }

    // F04, F05, F06, F07, H4, M2: Build the verified pending-removal plan BEFORE Phase 2 swaps Meridian.exe, and KEEP all
    // verified pending removals in `stagedManifest` so even if deletion or post-removal manifest shrink fails, ownership is NEVER forgotten!
    std::vector<PendingRemoval> pendingRemovals;
    auto queueRemoval = [&](const ManifestEntry& me, const PayloadEntry* legacyMatch) {
        for (const auto& prm : pendingRemovals) if (pathsEqual(prm.entry.rel, me.rel)) return;
        pendingRemovals.push_back({me, legacyMatch});
    };
    if (updatingHere) {
        if (hasPrevManifest) {
            for (const auto& m : prevManifest) {
                if (hasManifestRel(activeManifest, m.rel)) continue;
                const bool uncheckedPack = (m.group == 1 && !o.gta) || (m.group == 2 && !o.halloween) || (m.group == 3 && !o.newyear) || (m.group == 4 && !o.christmas);
                const bool disabledSaver = !o.saver && pathsEqual(m.rel, L"Meridian.scr");
                const bool obsoleteSidecar = endsWithI(m.rel, SIDECAR_SUFFIX);
                const bool versionRetired = !findPayloadEntry(pl, m.rel) && !pathsEqual(m.rel, L"Meridian.scr");
                if (uncheckedPack || disabledSaver || obsoleteSidecar || versionRetired) {
                    queueRemoval(m, nullptr);
                }
            }
        } else {
            // H4: Legacy pre-manifest upgrade — verify ownership on disk BEFORE Phase 2 overwrites Meridian.exe,
            // recording ONLY actually owned/blocked legacy files with their verified on-disk size+CRC into stagedManifest!
            for (const auto& e : pl.e) {
                if ((e.group == 1 && !o.gta) || (e.group == 2 && !o.halloween) || (e.group == 3 && !o.newyear) || (e.group == 4 && !o.christmas)) {
                    const std::wstring rel = winPath(e.path);
                    uint32_t dSz = 0, dCrc = 0;
                    const FileOwnership own = classifyFileOwnership(dir, rel, (int)e.group, &e, prevManifest, false, false, nullptr, &dSz, &dCrc);
                    if (own == FileOwnership::Owned || own == FileOwnership::Blocked) {
                        queueRemoval({(int)e.group, own == FileOwnership::Owned ? dSz : e.size, own == FileOwnership::Owned ? dCrc : e.crc, rel}, &e);
                    }
                }
            }
            if (!o.saver) {
                const PayloadEntry* peExe = findPayloadEntry(pl, L"Meridian.exe");
                uint32_t dSz = 0, dCrc = 0;
                const FileOwnership scrOwn = classifyFileOwnership(dir, L"Meridian.scr", 0, peExe, prevManifest, false, false, nullptr, &dSz, &dCrc);
                if (scrOwn == FileOwnership::Owned || scrOwn == FileOwnership::Blocked) {
                    uint32_t recSz = dSz, recCrc = dCrc;
                    if (scrOwn == FileOwnership::Blocked) {
                        uint32_t oldExeSz = 0, oldExeCrc = 0;
                        if (hashRegularFileStatus(dir + L"\\Meridian.exe", oldExeSz, oldExeCrc) == HashStatus::Ok) {
                            recSz = oldExeSz; recCrc = oldExeCrc;
                        } else if (peExe) {
                            recSz = peExe->size; recCrc = peExe->crc;
                        }
                    }
                    queueRemoval({0, recSz, recCrc, L"Meridian.scr"}, peExe);
                }
            }
        }
    }

    std::vector<ManifestEntry> stagedManifest = activeManifest;
    for (const auto& r : pendingRemovals) {
        if (!hasManifestRel(stagedManifest, r.entry.rel)) stagedManifest.push_back(r.entry);
    }

    const std::wstring receiptError = writeNewFile(stageDir + L"\\" + OWNER_FILE, OWNER_TEXT, sizeof OWNER_TEXT - 1);
    if (!receiptError.empty()) { deleteTree(stageDir); res.error = receiptError; return res; }
    relFiles.push_back(OWNER_FILE);

    const std::string manifestText = formatInstallManifest(stagedManifest);
    const std::wstring manifestError = writeNewFile(stageDir + L"\\" + MANIFEST_FILE, manifestText.data(), manifestText.size());
    if (!manifestError.empty()) { deleteTree(stageDir); res.error = manifestError; return res; }
    relFiles.push_back(MANIFEST_FILE);

    // Phase 2: transactional file swap with unique `opId`, durable move/integration intent (R04), and prior APP_KEY metadata (R01).
    pr(0.72, L"Installing files");
    const std::wstring opId = nextOperationId();
    std::wstring existingAppDir;
    const bool hadAppDirBefore = regGetStatus(APP_KEY, L"InstallDir", existingAppDir, nullptr, ops) == RegReadStatus::Ok;
    const bool prevSameDir = prev.found && match == DirectoryMatch::same;
    TxPostInfo txPost;
    if (movedDir && !effectivePrevDir.empty()) {
        txPost.hasPrevDir = true;
        txPost.prevDir = effectivePrevDir;
    }
    txPost.hasPost = true;
    txPost.startMenu = o.startMenu; txPost.desktop = o.desktop; txPost.runAtLogon = o.runAtLogon;
    txPost.saver = o.saver; txPost.saverMin = o.saverMinutes; txPost.sleep = o.sleep; txPost.sleepMin = o.sleepMinutes;
    txPost.sleepShutdown = o.sleepShutdown;

    auto restoreDurableRecoveredMove = [&]() {
        if (!hadDurableRecoveredMove) return;
        TxRecord keep;
        keep.state = L"COMMITTED";
        keep.post = recoveredPost;
        (void)writeTxRecord(dir, keep);
    };

    TxRecord activeTx;
    {
        std::wstring err = commitStagedFilesImpl(dir, stageDir, relFiles, /*finalizeNow=*/false, opId, ops, &activeTx,
                                                 &txPost, hadAppDirBefore, prevSameDir);
        deleteTree(stageDir);
        if (!err.empty()) { restoreDurableRecoveredMove(); res.error = err; return res; }
    }
    if (ops && ops->afterFilesSwappedHook) ops->afterFilesSwappedHook(dir);

    pr(0.77, L"Telling Windows about Meridian");
    const DWORD estSizeKb = (DWORD)((total + (double)extraBytes) / 1024.0) + 1;
    if (!writeRegistrationEntries(dir, estSizeKb, opId, ops, &activeTx, o.newyear ? 1 : 0, o.christmas ? 1 : 0)) {
        const std::wstring lead = movedDir
            ? (L"Could not update Windows registration for the new folder (" + dir + L"). Your previous installation in " + effectivePrevDir + L" was kept untouched.")
            : (L"Windows denied writing the app registration entries for " + dir + L".");
        res.error = rollbackDeferredTx(dir, activeTx, lead, ops);
        restoreDurableRecoveredMove();
        return res;
    }
    res.installed = true;
    if (safeChildPath(dir, UNINST_STATE_FILE)) (void)deleteFile(dir + L"\\" + UNINST_STATE_FILE);
    if (ops && ops->afterRegistrationHook) ops->afterRegistrationHook(dir);

    // F01 + R04 + B15: Clean backups/regundo now, but keep PREVDIR durably in the COMMITTED journal until Phase 3 & Phase 4 complete!
    const std::wstring finWarn = finalizeDeferredTx(dir, activeTx, /*deleteJournalNow=*/!movedDir);
    if (!finWarn.empty()) res.actionWarnings.push_back(finWarn);

    // Phase 3 (Integrations FIRST — while effectivePrevDir & any outgoing Meridian.scr still exist on disk for 8.3/junction identity matching
    // and so Windows releases SCRNSAVE.EXE before Phase 4 removes old files!).
    const std::wstring exe = dir + L"\\Meridian.exe";
    const std::wstring prevExe = movedDir ? effectivePrevDir + L"\\Meridian.exe" : L"";
    pr(0.80, o.saver ? L"Setting up the screen saver" : L"Tidying up the screen saver");
    if (o.saver) {
        if (saverFileReady) {
            if (setScreenSaver(dir, o.saverMinutes, ops, movedDir ? effectivePrevDir : L"")) {
                res.saverApplied = true;
                if (o.sleep) {
                    if (writeSetupIdlePolicy(true, o.sleepMinutes, o.sleepShutdown, ops)) {
                        res.sleepApplied = true;
                    } else {
                        res.actionWarnings.push_back(o.sleepShutdown
                            ? L"Windows rejected saving the idle shut-down timer setting."
                            : L"Windows rejected saving the sleep timer setting.");
                    }
                } else {
                    if (!writeSetupIdlePolicy(false, 0, false, ops)) {
                        res.actionWarnings.push_back(L"Windows rejected clearing the previous sleep or shut-down timer setting.");
                    }
                }
            } else {
                res.actionWarnings.push_back(L"Windows rejected enabling the screen saver in Control Panel settings.");
            }
        }
        // M3: On a move where new-folder saver was not applied, restore effectivePrevDir saver so SCRNSAVE.EXE does not point at deleted prevDir\Meridian.scr!
        if (!res.saverApplied && movedDir) {
            if (!restoreScreenSaver(effectivePrevDir, ops)) {
                res.actionWarnings.push_back(L"Windows rejected restoring your earlier screen saver after moving folders.");
            }
        }
    } else {
        if (!restoreScreenSaver(dir, ops) || (movedDir && !restoreScreenSaver(effectivePrevDir, ops))) {
            res.actionWarnings.push_back(L"Windows rejected restoring your earlier screen saver setting.");
        }
        if (!writeSetupIdlePolicy(false, 0, false, ops)) {
            res.actionWarnings.push_back(L"Windows rejected clearing the sleep or shut-down timer setting.");
        }
    }

    pr(0.88, L"Making shortcuts");
    if (!ops || !ops->skipShell) {
        std::wstring sm = linkPath(false), dk = linkPath(true);
        if (o.startMenu) {
            if (!sm.empty() && makeLink(sm, exe, dir)) res.startMenuApplied = true;
            else res.actionWarnings.push_back(L"Start Menu shortcut could not be created.");
        } else {
            if (!removeLinkIfOurs(false, exe) || (movedDir && !removeLinkIfOurs(false, prevExe))) {
                res.actionWarnings.push_back(L"Could not remove the Start Menu shortcut.");
            }
        }
        if (o.desktop) {
            if (!dk.empty() && makeLink(dk, exe, dir)) res.desktopApplied = true;
            else res.actionWarnings.push_back(L"Desktop shortcut could not be created.");
        } else {
            if (!removeLinkIfOurs(true, exe) || (movedDir && !removeLinkIfOurs(true, prevExe))) {
                res.actionWarnings.push_back(L"Could not remove the Desktop shortcut.");
            }
        }
    } else {
        res.startMenuApplied = o.startMenu;
        res.desktopApplied = o.desktop;
    }
    if (o.runAtLogon) {
        if (regSet(RUN_KEY, L"Meridian", L"\"" + exe + L"\"", REG_SZ, ops)) {
            res.runAtLogonApplied = true;
        } else {
            res.actionWarnings.push_back(L"Start with Windows registration could not be updated.");
        }
    } else {
        std::wstring cur; regGet(RUN_KEY, L"Meridian", cur, nullptr, ops);
        const std::wstring curPath = unquotePath(cur);
        if (sameFilePath(curPath, exe) || (movedDir && sameFilePath(curPath, prevExe))) {
            if (!regDelValue(RUN_KEY, L"Meridian", ops)) {
                res.actionWarnings.push_back(L"Could not clear the Start with Windows registration.");
            }
        }
    }
    if (o.prefs.apply) {
        if (saveSetupPrefs(o.prefs, ops)) {
            res.prefsApplied = true;
        } else {
            res.actionWarnings.push_back(L"Could not save your location and alert preferences to settings.ini.");
        }
    }

    // Phase 4: post-commit retirement of moved old folder and queued owned removals (after integrations switched away from old paths!).
    if (movedDir) {
        std::vector<std::wstring> leftBehind;
        bool oldUninstSafe = true;
        const std::wstring retireErr = retireOldInstall(pl, effectivePrevDir, leftBehind, ops, &oldUninstSafe);
        if (!retireErr.empty()) {
            res.pendingOldDir = effectivePrevDir;
            res.actionWarnings.push_back(retireErr);
        } else if (!leftBehind.empty()) {
            res.pendingOldDir = effectivePrevDir;
            res.actionWarnings.push_back(formatMoveWarning(dir, effectivePrevDir, leftBehind, oldUninstSafe));
        }
        // Now that move integrations & retirement have run (and any leftovers are stamped + surfaced), clear the COMMITTED journal.
        if (finWarn.empty() && !deleteFile(dir + L"\\" + TX_LOG_NAME)) {
            res.actionWarnings.push_back(L"Meridian was installed and registered in " + dir +
                                         L", but its completed transaction journal (.meridian-tx.log) could not be deleted. Close any program inspecting it and run Update to clear it.");
        }
    }

    if (!pendingRemovals.empty()) {
        std::vector<std::wstring> deletedRels, blockedRels;
        // H4: Use `stagedManifest` authoritatively (`hasPrevManifest = true`) so verified legacy Meridian.scr deletes cleanly even after Meridian.exe was upgraded!
        executePendingRemovals(dir, pendingRemovals, stagedManifest, true, deletedRels, blockedRels);
        if (!blockedRels.empty()) {
            res.actionWarnings.push_back(L"Could not remove locked file(s): " + joinFileList(blockedRels) +
                                         L". They remain tracked so running Update or Uninstall again once unlocked will remove them.");
        }
        // Only shrink the durable manifest to drop entries confirmed removed (keeping any blocked files durably tracked!).
        std::vector<ManifestEntry> finalManifest = activeManifest;
        for (const auto& r : pendingRemovals) {
            bool wasDeleted = false;
            for (const auto& d : deletedRels) if (pathsEqual(d, r.entry.rel)) { wasDeleted = true; break; }
            if (!wasDeleted && !hasManifestRel(finalManifest, r.entry.rel)) finalManifest.push_back(r.entry);
        }
        if (ops && ops->beforeFinalManifestHook) ops->beforeFinalManifestHook(dir);
        if (!deletedRels.empty()) {
            if (!writeAtomicControlFile(dir, MANIFEST_FILE, formatInstallManifest(finalManifest))) {
                res.actionWarnings.push_back(L"Could not refresh the install manifest after cleanup; tracked files remain safely recorded for the next run.");
            }
        }
    }

    // Order actionable warnings (move cleanup, failed integrations, locked files) FIRST before informational custom-file notes (F13).
    res.warnings = res.actionWarnings;
    res.warnings.insert(res.warnings.end(), infoWarns.begin(), infoWarns.end());

    if (!ops || !ops->skipShell) SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    pr(1.0, L"Done");
    return res;
}

std::wstring install(const Payload& pl, const Options& o, const Progress& pr, bool* stillRunning,
                     std::vector<std::wstring>* warnings, const RegOps* ops) {
    InstallResult res = installEx(pl, o, pr, ops);
    if (stillRunning) *stillRunning = res.stillRunning;
    if (warnings) {
        *warnings = std::move(res.warnings);
        return res.error;
    }
    if (!res.error.empty()) return res.error;
    // F15: Silent callers (`warnings == nullptr`) receive any failed requested integration or incomplete cleanup!
    if (!res.actionWarnings.empty()) {
        std::wstring joined;
        for (size_t i = 0; i < res.actionWarnings.size(); ++i) {
            if (i) joined += L" ";
            joined += res.actionWarnings[i];
        }
        return joined;
    }
    return L"";
}

// ------------------------------------------------------------------ uninstall
void finishDeferredUninstall(const std::wstring& dirIn) {
    const std::wstring dir = trimSlash(dirIn);
    if (dir.empty()) return;
    std::wstring p = dir + L"\\uninstall.exe";
    for (int t = 0; t < 20 && fileExists(p); ++t) { if (deleteFile(p)) break; Sleep(150); }
    // R02 + B06: Remove empty manifest, uninstall receipt, and owner receipt ONLY AFTER uninstall.exe is gone!
    if (!fileExists(p)) {
        if (hasAnyManifestArtifact(dir)) (void)deleteFile(dir + L"\\" + MANIFEST_FILE);
        if (hasAnyReceiptArtifact(dir)) (void)deleteFile(dir + L"\\" + OWNER_FILE);
        if (safeChildPath(dir, UNINST_STATE_FILE)) (void)deleteFile(dir + L"\\" + UNINST_STATE_FILE);
        if (safeChildPath(dir, SAVER_OWNER_FILE) && hasSaverOwnerHeader(dir + L"\\" + SAVER_OWNER_FILE)) (void)deleteFile(dir + L"\\" + SAVER_OWNER_FILE);
        cleanupOwnedTxAt(dir);
    }
    RemoveDirectoryW((dir + L"\\themes").c_str());
    RemoveDirectoryW(dir.c_str());
}

UninstallResult uninstallEx(const Payload& pl, const std::wstring& dirIn, bool deleteSettings, const Progress& pr,
                            bool deferSelfUninstall, const RegOps* ops) {
    UninstallResult ures;
    CoGuard co;
    std::wstring dir = trimSlash(dirIn), exe = dir + L"\\Meridian.exe";
    if (!validInstallDir(dir)) {
        ures.error = L"The folder Windows has on record for Meridian (" + dirIn + L") does not look like a real folder path, so nothing was removed.";
        return ures;
    }
    dir = trimSlash(dir); exe = dir + L"\\Meridian.exe";
    if (!safeRootDir(dir)) {
        ures.error = L"Setup cannot safely uninstall from a linked folder (junction or symbolic link): " + dir + L".";
        return ures;
    }
    const bool hadPendingTx = hasPendingTransaction(dir);
    const std::wstring recovery = recoverPendingTransactionImpl(dir, ops, deferSelfUninstall);
    if (!recovery.empty()) { ures.error = recovery; return ures; }

    // B07: Distinguish missing, different owner, and unreadable/ambiguous registration!
    // Never skip Installed Apps cleanup or delete uninstall.exe when ownership cannot be established.
    std::wstring uLoc, uCmd, aDir;
    const RegReadStatus uLocSt = regGetStatus(UNINSTALL_KEY, L"InstallLocation", uLoc, nullptr, ops);
    const RegReadStatus uCmdSt = regGetStatus(UNINSTALL_KEY, L"UninstallString", uCmd, nullptr, ops);
    const RegReadStatus aDirSt = regGetStatus(APP_KEY, L"InstallDir", aDir, nullptr, ops);
    if (uLocSt == RegReadStatus::Error || uCmdSt == RegReadStatus::Error || aDirSt == RegReadStatus::Error) {
        ures.regRemoved = false;
        ures.error = L"Cannot verify Windows registration for " + dir +
                     L". Keep uninstall.exe in place, restore registry access, and try uninstalling again.";
        return ures;
    }
    auto matchRegDir = [&](RegReadStatus st, const std::wstring& val, bool& sameOut, bool& otherOut) -> bool {
        sameOut = false; otherOut = false;
        if (st != RegReadStatus::Ok || val.empty()) return true;
        const std::wstring trimmed = trimSlash(val);
        const DirectoryMatch dm = compareDirectories(trimmed, dir);
        if (dm == DirectoryMatch::same) { sameOut = true; return true; }
        if (dm == DirectoryMatch::different) { otherOut = true; return true; }
        // DirectoryMatch::unknown: if the registered folder does not exist on disk it cannot be `dir`;
        // if it DOES exist and identity could not be verified, fail closed!
        if (!dirExists(trimmed)) { otherOut = true; return true; }
        return false;
    };
    bool ownsUninst = false, uninstOther = false;
    bool ownsApp = false, appOther = false;
    if (!matchRegDir(uLocSt, uLoc, ownsUninst, uninstOther) ||
        !matchRegDir(aDirSt, aDir, ownsApp, appOther)) {
        ures.regRemoved = false;
        ures.error = L"Cannot verify which folder Windows has registered for Meridian. Keep uninstall.exe in place, check folder access, and try uninstalling again.";
        return ures;
    }
    if (!ownsUninst && !uninstOther && uCmdSt == RegReadStatus::Ok && !uCmd.empty()) {
        std::wstring cmdExe = unquotePath(uCmd);
        const size_t sp = cmdExe.find(L" /");
        if (sp != std::wstring::npos) cmdExe = unquotePath(cmdExe.substr(0, sp));
        if (sameFilePath(cmdExe, dir + L"\\uninstall.exe")) ownsUninst = true;
    }

    // B06: Restore durable shared-settings ownership across retries when Pass 1 already removed UNINSTALL_KEY
    // before hitting a lock on uninstall.exe — provided no other installation has claimed shared state!
    UninstallState prevUninstState;
    (void)readUninstallState(dir, prevUninstState);
    bool ownsShared = ownsUninst && ownsApp;
    if (!ownsShared && prevUninstState.valid && prevUninstState.ownedShared &&
        !uninstOther && !appOther && (ownsApp || aDirSt == RegReadStatus::Missing)) {
        ownsShared = true;
    }
    ures.settingsOwned = ownsShared;
    std::vector<ManifestEntry> manifest;
    int manifestVer = 0;
    const ManifestStatus ms = readInstallManifest(dir, manifest, &manifestVer);
    if (ms == ManifestStatus::BlockedOrCorrupt) {
        ures.error = L"Could not read the install manifest (.meridian-manifest) in " + dir + L". Close any program using it and try again.";
        return ures;
    }
    const bool hasManifest = (ms == ManifestStatus::Ok);
    if (hasManifest && !findManifestEntry(manifest, L"Meridian.scr")) {
        uint32_t sSz = 0, sCrc = 0;
        if ((manifestVer == 1 && isV1OwnedSaver(dir, ops, &sSz, &sCrc)) || isAppOwnedSaver(dir, &sSz, &sCrc)) {
            manifest.push_back({0, sSz, sCrc, L"Meridian.scr"});
        }
    }
    const bool hasLocalOwner = ownsUninst || ownsApp || hasInstallReceipt(dir) || hasManifest;
    if (!hasLocalOwner) {
        // M1: If recovery cleanly rolled back an aborted uncommitted fresh install leaving nothing behind, finish cleanly!
        if (hadPendingTx && !fileExists(dir + L"\\Meridian.exe") && (deferSelfUninstall || !fileExists(dir + L"\\uninstall.exe"))) {
            RemoveDirectoryW((dir + L"\\themes").c_str());
            if (!deferSelfUninstall) RemoveDirectoryW(dir.c_str());
            ures.filesRemoved = true;
            pr(1.0, L"Done");
            return ures;
        }
        ures.error = L"This folder (" + dir + L") could not be verified as a Meridian installation owned by Setup, so nothing was removed.";
        return ures;
    }
    pr(0.02, L"Closing Meridian");
    // F11 + H6: Close ONLY Meridian processes running from THIS target directory!
    if (!closeMeridianInDir(dir, ops)) {
        ures.stillRunning = true;
        ures.error = L"Meridian is still running from this folder. Close it (right-click its icon in the taskbar, then Close window) and try again.";
        return ures;
    }

    struct Target { std::wstring rel; int group; const PayloadEntry* pe; };
    std::vector<Target> targets;
    auto addTarget = [&](const std::wstring& rel, int group, const PayloadEntry* pe) {
        for (const auto& t : targets) if (pathsEqual(t.rel, rel)) return;
        targets.push_back({rel, group, pe});
    };
    if (hasManifest) {
        for (const auto& m : manifest) addTarget(m.rel, m.group, findPayloadEntry(pl, m.rel));
    } else {
        for (const auto& e : pl.e) addTarget(winPath(e.path), (int)e.group, &e);
        addTarget(L"Meridian.scr", 0, findPayloadEntry(pl, L"Meridian.exe"));
    }
    // M4: Check safeChildPath strictly on resolved targets, never unselected optional packs!
    for (const auto& t : targets) {
        if (!safeChildPath(dir, t.rel)) {
            ures.error = L"Cannot safely remove a linked or inaccessible path (" + t.rel + L"). Check the install folder and retry.";
            return ures;
        }
    }

    auto appendWarn = [&](const std::wstring& w) {
        if (w.empty()) return;
        if (!ures.warning.empty()) ures.warning += L" ";
        ures.warning += w;
    };

    pr(0.15, L"Putting your screen saver back");
    if (!restoreScreenSaver(dir, ops)) {
        ures.saverRestored = false;
        appendWarn(L"Windows rejected restoring your earlier screen saver setting.");
    }
    pr(0.30, L"Removing shortcuts");
    if (!ops || !ops->skipShell) {
        if (!removeLinkIfOurs(false, exe)) { ures.shortcutsRemoved = false; appendWarn(L"Could not remove the Start Menu shortcut."); }
        if (!removeLinkIfOurs(true, exe)) { ures.shortcutsRemoved = false; appendWarn(L"Could not remove the Desktop shortcut."); }
    }
    {
        std::wstring cur; regGet(RUN_KEY, L"Meridian", cur, nullptr, ops);
        if (sameFilePath(unquotePath(cur), exe)) {
            if (!regDelValue(RUN_KEY, L"Meridian", ops)) { ures.runRemoved = false; appendWarn(L"Could not remove the Start with Windows registration."); }
        }
    }

    // Check Meridian.scr before deleting Meridian.exe so legacy byte verification can inspect Meridian.exe first.
    std::stable_sort(targets.begin(), targets.end(), [](const Target& a, const Target& b) {
        return pathsEqual(a.rel, L"Meridian.scr") && !pathsEqual(b.rel, L"Meridian.scr");
    });

    std::vector<std::wstring> dirs;
    std::vector<std::wstring> blocked;
    std::vector<ManifestEntry> remainingManifest;
    std::wstring problem;
    bool scrFailedLegacy = false;
    double n = (double)targets.size() + 3, i = 0;
    for (const auto& t : targets) {
        std::wstring p = dir + L"\\" + t.rel;
        pr(0.35 + 0.45 * (i++ / n), L"Removing " + exeName(p));
        DWORD chkErr = 0;
        uint32_t dSz = 0, dCrc = 0;
        const FileOwnership own = classifyFileOwnership(dir, t.rel, t.group, t.pe, manifest, hasManifest, false, &chkErr, &dSz, &dCrc);
        if (own == FileOwnership::Missing || own == FileOwnership::UserOwned) continue;
        auto keepBlockedEntry = [&]() {
            if (const ManifestEntry* orig = hasManifest ? findManifestEntry(manifest, t.rel) : nullptr) {
                remainingManifest.push_back(*orig);
            } else {
                remainingManifest.push_back({t.group, dSz, dCrc, t.rel});
            }
        };
        // H4: In legacy mode, do not delete Meridian.exe if Meridian.scr failed to delete in the same pass!
        if (!hasManifest && scrFailedLegacy && pathsEqual(t.rel, L"Meridian.exe")) {
            blocked.push_back(t.rel);
            keepBlockedEntry();
            continue;
        }
        if (own == FileOwnership::Blocked) {
            blocked.push_back(t.rel);
            keepBlockedEntry();
            if (!hasManifest && pathsEqual(t.rel, L"Meridian.scr")) scrFailedLegacy = true;
            if (problem.empty()) problem = L"Could not verify or remove " + t.rel + L": " + lastErrorText(chkErr ? chkErr : ERROR_SHARING_VIOLATION) + L".";
            continue;
        }
        bool deleted = false; DWORD err = 0;
        const int maxTries = pathsEqual(t.rel, L"Meridian.scr") ? 12 : 1;
        for (int tr = 0; tr < maxTries; ++tr) {
            if (deleteFile(p)) { deleted = true; break; }
            err = GetLastError();
            if (tr + 1 < maxTries) Sleep(250);
        }
        if (!deleted) {
            blocked.push_back(t.rel);
            keepBlockedEntry();
            if (!hasManifest && pathsEqual(t.rel, L"Meridian.scr")) scrFailedLegacy = true;
            if (problem.empty()) problem = L"Could not remove " + t.rel + L": " + lastErrorText(err) + L".";
            continue;
        }
        dirs.push_back(parentDir(p));
    }

    // M5: If partial failure occurred, shrink `.meridian-manifest` to keep ONLY remaining blocked entries!
    if (!problem.empty()) {
        if (hasManifest && !remainingManifest.empty()) {
            (void)writeAtomicControlFile(dir, MANIFEST_FILE, formatInstallManifest(remainingManifest));
        }
        std::sort(dirs.begin(), dirs.end(), [](const std::wstring& a, const std::wstring& b) { return a.size() > b.size(); });
        for (auto& d : dirs) { std::wstring p = d; while (p.size() > dir.size()) { if (!RemoveDirectoryW(p.c_str())) break; p = parentDir(p); } }
        if (blocked.size() > 1) {
            problem = L"Could not remove locked file(s): " + joinFileList(blocked) + L".";
        }
        pr(1.0, L"Done");
        ures.error = problem + L" Close any program using them and try again.";
        return ures;
    }

    // R02: Keep a valid empty manifest (END 0) through Installed Apps removal AND uninstall.exe deletion so retrying a modern uninstall
    // NEVER falls back to legacy ownership rules (protecting edited README.txt and independently added stock themes)!
    if (hasManifest && !writeAtomicControlFile(dir, MANIFEST_FILE, formatInstallManifest({}))) {
        ures.error = L"Could not update " + std::wstring(MANIFEST_FILE) + L": " + lastErrorText(GetLastError()) + L". Close any program using it and try again.";
        pr(1.0, L"Done");
        return ures;
    }

    // B06: Record verified shared-settings ownership and requested settings deletion durably BEFORE removing UNINSTALL_KEY,
    // so if uninstall.exe is locked and retried later, the retry still completes settings deletion and APP_KEY cleanup!
    if (ownsShared || ownsUninst) {
        if (!writeUninstallState(dir, ownsShared, deleteSettings)) {
            ures.regRemoved = false;
            ures.error = L"Could not update uninstall state in " + dir + L". Close any program using it and try again.";
            pr(1.0, L"Done");
            return ures;
        }
    }

    // R08 + B07: Remove Installed Apps registration BEFORE deleting uninstall.exe so a denied key deletion NEVER leaves Windows pointing at a missing executable!
    if (ownsUninst && !regDelTree(UNINSTALL_KEY, ops)) {
        ures.regRemoved = false;
        ures.error = L"Meridian's program files were removed, but Windows refused to remove the Installed Apps entry. Keep uninstall.exe and try again once registry permissions allow.";
        pr(1.0, L"Done");
        return ures;
    }

    if (!deferSelfUninstall) {
        std::wstring p = dir + L"\\uninstall.exe"; DWORD err = 0;
        for (int t = 0; t < 12 && fileExists(p); ++t) { if (deleteFile(p)) break; err = GetLastError(); Sleep(250); }
        if (fileExists(p)) {
            if (!hasInstallReceipt(dir)) {
                (void)writeAtomicControlFile(dir, OWNER_FILE, std::string(OWNER_TEXT, sizeof OWNER_TEXT - 1));
            }
            ures.error = L"Could not remove uninstall.exe: " + lastErrorText(err) + L". Close any program using it and try again.";
            pr(1.0, L"Done");
            return ures;
        }
        if (hasAnyManifestArtifact(dir) && !deleteFile(dir + L"\\" + MANIFEST_FILE)) {
            ures.error = L"Could not remove " + std::wstring(MANIFEST_FILE) + L": " + lastErrorText(GetLastError()) + L". Close any program using it and try again.";
            pr(1.0, L"Done");
            return ures;
        }
        if (hasAnyReceiptArtifact(dir) && !deleteFile(dir + L"\\" + OWNER_FILE)) {
            ures.error = L"Could not remove " + std::wstring(OWNER_FILE) + L": " + lastErrorText(GetLastError()) + L". Close any program using it and try again.";
            pr(1.0, L"Done");
            return ures;
        }
        if (safeChildPath(dir, UNINST_STATE_FILE)) (void)deleteFile(dir + L"\\" + UNINST_STATE_FILE);
        if (safeChildPath(dir, SAVER_OWNER_FILE) && hasSaverOwnerHeader(dir + L"\\" + SAVER_OWNER_FILE)) (void)deleteFile(dir + L"\\" + SAVER_OWNER_FILE);
        cleanupOwnedTxAt(dir);
    }
    std::sort(dirs.begin(), dirs.end(), [](const std::wstring& a, const std::wstring& b) { return a.size() > b.size(); });
    for (auto& d : dirs) { std::wstring p = d; while (p.size() > dir.size()) { if (!RemoveDirectoryW(p.c_str())) break; p = parentDir(p); } }
    RemoveDirectoryW((dir + L"\\themes").c_str());
    if (!deferSelfUninstall) RemoveDirectoryW(dir.c_str());

    ures.filesRemoved = true;
    pr(0.88, deleteSettings ? L"Removing your settings" : L"Cleaning up");
    // R07: Verify every requested settings deletion BEFORE marking `settingsDeleted = true`!
    if (deleteSettings && ownsShared) {
        std::vector<std::wstring> settingsDirs;
        if (ops && !ops->settingsDirsOverride.empty()) {
            settingsDirs = ops->settingsDirsOverride;
        } else if (!ops || !ops->skipShell) {
            settingsDirs.push_back(settingsFolder(false));
            settingsDirs.push_back(settingsFolder(true));
        } else {
            ures.settingsDeleted = true;
        }
        if (!settingsDirs.empty()) {
            bool allCleared = true;
            std::vector<std::wstring> failedSettings;
            for (const std::wstring& f : settingsDirs) {
                if (f.empty() || !dirExists(f)) continue;
                const DWORD attr = GetFileAttributesW(f.c_str());
                if (attr == INVALID_FILE_ATTRIBUTES) {
                    const DWORD err = GetLastError();
                    if (err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND) {
                        allCleared = false;
                        failedSettings.push_back(f);
                    }
                    continue;
                }
                if (attr & FILE_ATTRIBUTE_REPARSE_POINT) {
                    allCleared = false;
                    failedSettings.push_back(f);
                    continue;
                }
                WIN32_FIND_DATAW fd;
                HANDLE h = FindFirstFileW((f + L"\\*").c_str(), &fd);
                if (h == INVALID_HANDLE_VALUE) {
                    const DWORD err = GetLastError();
                    if (err != ERROR_FILE_NOT_FOUND && err != ERROR_NO_MORE_FILES) {
                        allCleared = false;
                        failedSettings.push_back(f);
                    }
                    continue;
                }
                bool keptThemes = false;
                do {
                    std::wstring nm = fd.cFileName;
                    if (nm == L"." || nm == L"..") continue;
                    std::wstring p = f + L"\\" + nm;
                    const bool isDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                    const bool isReparse = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
                    if (isDir) {
                        if (_wcsicmp(nm.c_str(), L"themes") == 0) {
                            keptThemes = true;
                        } else {
                            const bool ok = isReparse ? (RemoveDirectoryW(p.c_str()) != FALSE) : deleteTree(p);
                            if (!ok) { allCleared = false; failedSettings.push_back(p); }
                        }
                    } else {
                        if (!deleteFile(p)) { allCleared = false; failedSettings.push_back(p); }
                    }
                } while (FindNextFileW(h, &fd));
                FindClose(h);
                if (!keptThemes) {
                    if (!RemoveDirectoryW(f.c_str()) && dirExists(f)) {
                        allCleared = false;
                        if (failedSettings.empty()) failedSettings.push_back(f);
                    }
                }
            }
            ures.settingsDeleted = allCleared;
            if (!allCleared) {
                appendWarn(L"Some settings could not be removed: " + joinFileList(failedSettings) +
                           L". Close any program using them and remove the remaining file(s) manually or retry uninstall.");
            }
        }
    }
    if (ownsShared) {
        if (ures.saverRestored) {
            if (!regDelTree(APP_KEY, ops)) {
                ures.regRemoved = false;
                appendWarn(L"Windows refused to remove the Software\\Meridian registry key.");
            }
        } else {
            bool ok = true;
            ok &= regDelTree(SAVER_KEY, ops);
            ok &= regDelValue(APP_KEY, L"InstallDir", ops);
            ok &= regDelValue(APP_KEY, L"DisplayCodename", ops);
            ok &= regDelValue(APP_KEY, L"PackNewYear", ops);
            ok &= regDelValue(APP_KEY, L"PackChristmas", ops);
            ok &= regDelValue(APP_KEY, L"LastInstallOpId", ops);
            if (!ok) {
                ures.regRemoved = false;
                appendWarn(L"Windows refused to clear part of Meridian's registry entry.");
            }
        }
    }
    if (!ops || !ops->skipShell) SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    pr(1.0, L"Done");
    if (deleteSettings && !ownsShared) {
        appendWarn(L"App files were removed. Shared settings were retained because this folder could not be verified as their owner.");
    }
    return ures;
}

std::wstring uninstall(const Payload& pl, const std::wstring& dir, bool deleteSettings, const Progress& pr,
                       bool* stillRunning, bool deferSelfUninstall, const RegOps* ops) {
    UninstallResult r = uninstallEx(pl, dir, deleteSettings, pr, deferSelfUninstall, ops);
    if (stillRunning) *stillRunning = r.stillRunning;
    return !r.error.empty() ? r.error : r.warning;
}

// ------------------------------------------------------------------ lossless settings.ini preferences & atomic cache write
namespace {

std::string iniCleanVal(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (char ch : s) if (ch != '\r' && ch != '\n' && ch != '\0') o.push_back(ch);
    return o;
}

std::string iniTrim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

std::string iniLower(std::string s) {
    for (char& ch : s) if (ch >= 'A' && ch <= 'Z') ch = (char)(ch + 32);
    return s;
}

bool iniParseSectionHeader(const std::string& line, std::string& secOut) {
    std::string t = iniTrim(line);
    if (t.size() >= 3 && (unsigned char)t[0] == 0xEF && (unsigned char)t[1] == 0xBB && (unsigned char)t[2] == 0xBF) {
        t = iniTrim(t.substr(3));
    }
    if (t.size() < 3 || t.front() != '[' || t.back() != ']') return false;
    secOut = iniLower(iniTrim(t.substr(1, t.size() - 2)));
    return !secOut.empty();
}

bool iniParseKeyVal(const std::string& line, std::string& keyOut, std::string& valOut) {
    std::string t = iniTrim(line);
    if (t.empty() || t[0] == ';' || t[0] == '#' || t[0] == '[') return false;
    const size_t eq = t.find('=');
    if (eq == std::string::npos || eq == 0) return false;
    keyOut = iniLower(iniTrim(t.substr(0, eq)));
    valOut = iniTrim(t.substr(eq + 1));
    return !keyOut.empty();
}

bool iniParseBool(const std::string& v, bool def) {
    const std::string l = iniLower(iniTrim(v));
    if (l == "1" || l == "true" || l == "yes" || l == "on") return true;
    if (l == "0" || l == "false" || l == "no" || l == "off") return false;
    return def;
}

bool iniParseDouble(const std::string& v, double& out) {
    const std::string t = iniTrim(v);
    if (t.empty()) return false;
    char* ep = nullptr;
    const double d = std::strtod(t.c_str(), &ep);
    if (!ep || ep == t.c_str() || !std::isfinite(d)) return false;
    out = d;
    return true;
}

std::wstring prefsSettingsDir(const RegOps* ops) {
    if (ops && !ops->settingsDirsOverride.empty() && !ops->settingsDirsOverride[0].empty()) {
        return trimSlash(ops->settingsDirsOverride[0]);
    }
    return trimSlash(settingsFolder(false));
}

} // namespace

std::string patchIniText(const std::string& existing, const std::vector<IniPatch>& patches) {
    std::vector<std::string> lines;
    {
        size_t pos = 0;
        while (pos < existing.size()) {
            size_t end = existing.find('\n', pos);
            if (end == std::string::npos) end = existing.size();
            std::string ln = existing.substr(pos, end - pos);
            if (!ln.empty() && ln.back() == '\r') ln.pop_back();
            lines.push_back(std::move(ln));
            pos = (end < existing.size()) ? (end + 1) : existing.size();
        }
    }

    for (const auto& p : patches) {
        const std::string wantSec = iniLower(iniTrim(p.section));
        const std::string wantKey = iniLower(iniTrim(p.key));
        if (wantSec.empty() || wantKey.empty()) continue;
        const std::string newLine = wantKey + "=" + iniCleanVal(p.value);

        // B09: Scan ALL repeated occurrences of `[wantSec]` across the entire file so later duplicate sections can NEVER undo a patch!
        std::string curSec;
        size_t lastSecStart = std::string::npos;
        size_t lastSecLastContent = std::string::npos;
        size_t lastSecEnd = lines.size();
        bool inTargetSec = false;
        std::vector<size_t> matchIdxs;

        for (size_t i = 0; i < lines.size(); ++i) {
            std::string hdr;
            if (iniParseSectionHeader(lines[i], hdr)) {
                if (inTargetSec) {
                    lastSecEnd = i;
                    inTargetSec = false;
                }
                curSec = hdr;
                if (curSec == wantSec) {
                    lastSecStart = i;
                    lastSecLastContent = i;
                    lastSecEnd = lines.size();
                    inTargetSec = true;
                }
                continue;
            }
            if (inTargetSec) {
                if (!iniTrim(lines[i]).empty()) lastSecLastContent = i;
                std::string k, v;
                if (iniParseKeyVal(lines[i], k, v) && k == wantKey) {
                    matchIdxs.push_back(i);
                }
            }
        }

        if (!matchIdxs.empty()) {
            // Update the effective LAST occurrence and remove all earlier duplicates across every matching section.
            lines[matchIdxs.back()] = newLine;
            for (size_t j = matchIdxs.size() - 1; j > 0; --j) {
                lines.erase(lines.begin() + (ptrdiff_t)matchIdxs[j - 1]);
            }
        } else if (lastSecStart != std::string::npos) {
            const size_t ins = std::min(lastSecEnd, lastSecLastContent + 1);
            lines.insert(lines.begin() + (ptrdiff_t)ins, newLine);
        } else {
            if (!lines.empty() && !iniTrim(lines.back()).empty()) lines.push_back("");
            lines.push_back("[" + wantSec + "]");
            lines.push_back(newLine);
        }
    }

    std::string out;
    for (const auto& ln : lines) { out += ln; out.push_back('\n'); }
    return out;
}

static void parseSetupPrefsText(const std::string& text, SetupPrefs& out) {
    out = SetupPrefs{};
    std::string curSec;
    bool sawLocatedKey = false, locatedVal = true;
    bool hasLat = false, hasLon = false;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        std::string ln = text.substr(pos, end - pos);
        if (!ln.empty() && ln.back() == '\r') ln.pop_back();
        pos = (end < text.size()) ? (end + 1) : text.size();

        std::string hdr;
        if (iniParseSectionHeader(ln, hdr)) { curSec = hdr; continue; }
        std::string k, v;
        if (!iniParseKeyVal(ln, k, v)) continue;

        if (curSec == "location") {
            double num = 0.0;
            if (k == "use_gps") out.useGps = iniParseBool(v, out.useGps);
            else if (k == "located") { sawLocatedKey = true; locatedVal = iniParseBool(v, true); }
            else if (k == "defer_auto_locate") out.deferLocation = iniParseBool(v, out.deferLocation);
            else if (k == "name") out.locName = iniCleanVal(v);
            else if (k == "country") out.locCountry = iniCleanVal(v);
            else if (k == "region") out.locRegion = iniCleanVal(v);
            else if (k == "source") out.locSource = iniCleanVal(v);
            else if (k == "lat" && iniParseDouble(v, num) && std::fabs(num) <= 89.0) { out.locLat = num; hasLat = true; }
            else if (k == "lon" && iniParseDouble(v, num) && std::fabs(num) <= 180.0) { out.locLon = num; hasLon = true; }
            else if (k == "accuracy_m" && iniParseDouble(v, num)) out.locAccM = num;
            else if (k == "found_at" && iniParseDouble(v, num)) out.locFoundAt = num;
        } else if (curSec == "earthquakes") {
            double num = 0.0;
            if (k == "watch") out.quakeWatch = iniParseBool(v, out.quakeWatch);
            else if (k == "sound") out.quakeSound = iniParseBool(v, out.quakeSound);
            else if (k == "radius_km" && iniParseDouble(v, num)) {
                out.quakeRadiusKm = (int)std::max(100.0, std::min(5000.0, std::lround(num) * 1.0));
            }
        } else if (curSec == "storms") {
            double num = 0.0;
            if (k == "watch") out.stormWatch = iniParseBool(v, out.stormWatch);
            else if (k == "radius_km" && iniParseDouble(v, num)) {
                out.stormRadiusKm = (int)std::max(100.0, std::min(6000.0, std::lround(num) * 1.0));
            }
        }
    }
    const bool locPresent = hasLat && hasLon && (sawLocatedKey ? locatedVal : !out.locName.empty());
    out.hasLocation = locPresent;
    out.locationUpdated = false;
    out.apply = false;
}

bool loadSetupPrefs(SetupPrefs& out, const RegOps* ops) {
    out = SetupPrefs{};
    const std::wstring sdir = prefsSettingsDir(ops);
    if (sdir.empty() || !dirExists(sdir) || !safeChildPath(sdir, L"settings.ini")) return false;
    const std::wstring path = sdir + L"\\settings.ini";
    const DWORD attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return false;
    std::vector<uint8_t> raw;
    if (!readWhole(path, raw)) return false;

    const std::string text(raw.begin(), raw.end());
    parseSetupPrefsText(text, out);
    return true;
}

bool saveSetupPrefs(const SetupPrefs& prefs, const RegOps* ops) {
    if (!prefs.apply) return true;
    const std::wstring sdir = prefsSettingsDir(ops);
    if (sdir.empty()) return false;
    if (!makeDirs(sdir) || !safeChildPath(sdir, L"settings.ini")) return false;
    const std::wstring path = sdir + L"\\settings.ini";

    bool fileExistsBefore = false;
    std::string existing;
    const DWORD attr = GetFileAttributesW(path.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES) {
        if (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) return false;
        std::vector<uint8_t> raw;
        if (!readWhole(path, raw)) return false; // Never clobber an unreadable/locked settings.ini!
        existing.assign(raw.begin(), raw.end());
        fileExistsBefore = true;
    } else {
        const DWORD err = GetLastError();
        if (err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND) return false;
    }

    std::vector<IniPatch> patches;
    if (!fileExistsBefore) {
        patches.push_back({"meridian", "settings_version", "1"});
        patches.push_back({"meridian", "written_by", APP_VERSION});
    }

    const bool validLoc = prefs.hasLocation &&
                          std::isfinite(prefs.locLat) && std::isfinite(prefs.locLon) &&
                          std::fabs(prefs.locLat) <= 89.0 && std::fabs(prefs.locLon) <= 180.0;
    if (validLoc) {
        char buf[64];
        patches.push_back({"location", "name", prefs.locName});
        std::snprintf(buf, sizeof buf, "%.4f", prefs.locLat);
        patches.push_back({"location", "lat", buf});
        std::snprintf(buf, sizeof buf, "%.4f", prefs.locLon);
        patches.push_back({"location", "lon", buf});
        patches.push_back({"location", "located", "1"});
        patches.push_back({"location", "defer_auto_locate", "0"});
        patches.push_back({"location", "source", prefs.locSource});
        std::snprintf(buf, sizeof buf, "%.0f", std::isfinite(prefs.locAccM) ? prefs.locAccM : -1.0);
        patches.push_back({"location", "accuracy_m", buf});
        std::snprintf(buf, sizeof buf, "%.0f", std::isfinite(prefs.locFoundAt) ? prefs.locFoundAt : 0.0);
        patches.push_back({"location", "found_at", buf});
        patches.push_back({"location", "country", prefs.locCountry});
        patches.push_back({"location", "region", prefs.locRegion});
        if (prefs.setUseGps) patches.push_back({"location", "use_gps", prefs.useGps ? "1" : "0"});
    } else {
        if (!fileExistsBefore) {
            // B11: Preserve located=0 (home not yet confirmed) AND persist defer_auto_locate=1 so skipping location in Setup
            // genuinely defers first-launch IP geolocation until the user presses Find my location in Settings > Place!
            patches.push_back({"location", "located", "0"});
            patches.push_back({"location", "defer_auto_locate", "1"});
        } else if (prefs.deferLocation) {
            patches.push_back({"location", "defer_auto_locate", "1"});
        }
        if (prefs.setUseGps) patches.push_back({"location", "use_gps", prefs.useGps ? "1" : "0"});
    }

    const int qr = std::max(100, std::min(5000, prefs.quakeRadiusKm));
    if (prefs.setQuakes) {
        patches.push_back({"earthquakes", "watch", prefs.quakeWatch ? "1" : "0"});
        patches.push_back({"earthquakes", "sound", prefs.quakeSound ? "1" : "0"});
        patches.push_back({"earthquakes", "radius_km", std::to_string(qr)});
    }
    const int sr = std::max(100, std::min(6000, prefs.stormRadiusKm));
    if (prefs.setStorms) {
        patches.push_back({"storms", "watch", prefs.stormWatch ? "1" : "0"});
        patches.push_back({"storms", "radius_km", std::to_string(sr)});
    }

    if (patches.empty()) return true;
    const std::string updated = patchIniText(existing, patches);

    // B09: Verify the written preferences through the production reader before committing to disk!
    SetupPrefs verify;
    parseSetupPrefsText(updated, verify);
    if (prefs.setQuakes && (verify.quakeWatch != prefs.quakeWatch || verify.quakeSound != prefs.quakeSound || verify.quakeRadiusKm != qr)) return false;
    if (prefs.setStorms && (verify.stormWatch != prefs.stormWatch || verify.stormRadiusKm != sr)) return false;
    if (prefs.setUseGps && verify.useGps != prefs.useGps) return false;
    if (validLoc && !verify.hasLocation) return false;

    return writeAtomicControlFile(sdir, L"settings.ini", updated);
}

bool loadSetupWeatherConfig(SetupWeatherConfig& out, const RegOps* ops) {
    out = SetupWeatherConfig{};
    const std::wstring sdir = prefsSettingsDir(ops);
    if (sdir.empty() || !dirExists(sdir) || !safeChildPath(sdir, L"settings.ini")) return false;
    const std::wstring path = sdir + L"\\settings.ini";
    const DWORD attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return false;
    std::vector<uint8_t> raw;
    if (!readWhole(path, raw)) return false;

    struct SavedPlace { std::string name; double lat = 0.0, lon = 0.0; };
    std::vector<SavedPlace> places;
    std::string showing, showingCoords;
    const std::string text(raw.begin(), raw.end());
    std::string curSec;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        std::string ln = text.substr(pos, end - pos);
        if (!ln.empty() && ln.back() == '\r') ln.pop_back();
        pos = (end < text.size()) ? (end + 1) : text.size();

        std::string hdr;
        if (iniParseSectionHeader(ln, hdr)) { curSec = hdr; continue; }
        std::string t = iniTrim(ln);
        if (t.empty() || t[0] == ';' || t[0] == '#' || t[0] == '[') continue;
        const size_t eq = t.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        const std::string rawKey = iniTrim(t.substr(0, eq));
        const std::string k = iniLower(rawKey);
        const std::string v = iniTrim(t.substr(eq + 1));

        if (curSec == "weather") {
            if (k == "contact") out.contact = iniCleanVal(v);
            else if (k == "weatherapi_key") out.weatherApiKey = iniCleanVal(v);
            else if (k == "openweather_key") out.openWeatherKey = iniCleanVal(v);
            else {
                for (int pid = 0; pid < weather::PV_COUNT && pid < 8; ++pid) {
                    if (k == weather::providerId(pid)) {
                        out.provEnabled[pid] = iniParseBool(v, out.provEnabled[pid]);
                        break;
                    }
                }
            }
        } else if (curSec == "location") {
            if (k == "showing") showing = iniCleanVal(v);
            else if (k == "showing_coords") showingCoords = iniCleanVal(v);
        } else if (curSec == "places") {
            if (places.size() < 200) {
                const size_t bar = v.find('|');
                const std::string coords = (bar == std::string::npos) ? v : v.substr(0, bar);
                double la = 0.0, lo = 0.0;
                if (std::sscanf(coords.c_str(), "%lf , %lf", &la, &lo) == 2 && std::fabs(la) <= 89.0 && std::fabs(lo) <= 180.0) {
                    places.push_back({rawKey, la, lo});
                }
            }
        }
    }

    // Mirror src/settings_io.h active-place resolution so Setup knows if the app will reopen on a saved city (B12).
    double sla = 0.0, slo = 0.0;
    const bool hasCoords = !showingCoords.empty() && std::sscanf(showingCoords.c_str(), "%lf , %lf", &sla, &slo) == 2;
    int placeIdx = -1;
    if (hasCoords) {
        for (size_t i = 0; i < places.size(); ++i)
            if ((showing.empty() || places[i].name == showing) &&
                std::fabs(places[i].lat - sla) < 0.001 && std::fabs(places[i].lon - slo) < 0.001) { placeIdx = (int)i; break; }
        if (placeIdx < 0)
            for (size_t i = 0; i < places.size(); ++i)
                if (std::fabs(places[i].lat - sla) < 0.001 && std::fabs(places[i].lon - slo) < 0.001) { placeIdx = (int)i; break; }
    }
    if (placeIdx < 0 && !showing.empty()) {
        for (size_t i = 0; i < places.size(); ++i)
            if (places[i].name == showing) { placeIdx = (int)i; break; }
    }
    if (placeIdx >= 0) {
        out.activeIsSavedPlace = true;
        out.activePlaceLat = places[(size_t)placeIdx].lat;
        out.activePlaceLon = places[(size_t)placeIdx].lon;
    }
    return true;
}

static int setupLocalUtcOffsetSec() {
    DYNAMIC_TIME_ZONE_INFORMATION tz{};
    const DWORD mode = GetDynamicTimeZoneInformation(&tz);
    if (mode == TIME_ZONE_ID_INVALID) return 0;
    LONG biasMin = tz.Bias;
    if (mode == TIME_ZONE_ID_DAYLIGHT) biasMin += tz.DaylightBias;
    else if (mode == TIME_ZONE_ID_STANDARD) biasMin += tz.StandardBias;
    return (int)(-biasMin * 60);
}

bool prefetchWeatherForSetup(double lat, double lon, const RegOps* ops,
                             const SetupWeatherFetchFn& fetchFn,
                             const SetupAirFetchFn& airFn) {
    if (!std::isfinite(lat) || !std::isfinite(lon) || std::fabs(lat) > 89.0 || std::fabs(lon) > 180.0) return false;
    std::wstring localDir;
    if (ops && ops->settingsDirsOverride.size() >= 2 && !ops->settingsDirsOverride[1].empty()) {
        localDir = trimSlash(ops->settingsDirsOverride[1]);
    } else if (ops && !ops->settingsDirsOverride.empty() && !ops->settingsDirsOverride[0].empty()) {
        localDir = trimSlash(ops->settingsDirsOverride[0]);
    } else {
        localDir = trimSlash(settingsFolder(true));
    }
    if (localDir.empty()) return false;

    // B03: Respect the exact user-enabled provider list, contact, and API keys from settings.ini!
    SetupWeatherConfig cfg;
    (void)loadSetupWeatherConfig(cfg, ops);

    // B12: If the app will reopen on a DIFFERENT active saved city (e.g., Tokyo), never clobber forecast.json/air.json!
    // Store home's preloaded cache in forecast_home.json/air_home.json so both Tokyo and Home stay available offline.
    const bool keepActiveCityCache = cfg.activeIsSavedPlace &&
                                     (std::fabs(cfg.activePlaceLat - lat) > 0.01 || std::fabs(cfg.activePlaceLon - lon) > 0.01);
    const wchar_t* const wxLeaf = keepActiveCityCache ? L"forecast_home.json" : L"forecast.json";
    const wchar_t* const airLeaf = keepActiveCityCache ? L"air_home.json" : L"air.json";

    const double nowT = (double)std::time(nullptr);
    const int tzOff = setupLocalUtcOffsetSec();
    for (int pid = 0; pid < weather::PV_COUNT && pid < 8; ++pid) {
        if (!cfg.provEnabled[pid]) continue;
        if (weather::cancelled()) return false;
        std::string apiKey;
        if (pid == weather::PV_WEATHERAPI) apiKey = cfg.weatherApiKey;
        else if (pid == weather::PV_OPENWEATHER) apiKey = cfg.openWeatherKey;
        if (weather::providerNeedsKey(pid) && apiKey.empty()) continue;

        std::string body, airBody, err;
        const bool fetched = fetchFn
            ? fetchFn(pid, lat, lon, cfg.contact, body, airBody, err, apiKey)
            : weather::fetchProvider(pid, lat, lon, cfg.contact, body, airBody, err, apiKey);
        if (!fetched) continue;

        weather::Data d;
        d.fetched = nowT;
        d.utcOffset = tzOff;
        d.hasUtcOffset = true;
        if (!weather::parseProvider(pid, body, lat, lon, d, err)) continue;
        d.fetched = (double)std::time(nullptr);

        char hdr[64];
        std::snprintf(hdr, sizeof hdr, "%d %.4f,%.4f\n", pid, lat, lon);
        const bool savedWx = writeAtomicCacheFile(localDir, wxLeaf, std::string(hdr) + body);
        if (savedWx && !keepActiveCityCache) {
            if (safeChildPath(localDir, L"forecast_home.json")) (void)deleteFile(localDir + L"\\forecast_home.json");
            if (safeChildPath(localDir, L"air_home.json")) (void)deleteFile(localDir + L"\\air_home.json");
        }
        if (!d.hasAir && !airBody.empty()) {
            std::string aerr;
            if (weather::parseAir(airBody, d, aerr, lat, lon, d.fetched) && weather::airFresh(d, d.fetched)) {
                (void)writeAtomicCacheFile(localDir, airLeaf,
                    weather::formatAirCache(lat, lon, d.fetched, weather::formatAirJson(d)));
            }
        }
        if (!d.hasAir && !weather::cancelled()) {
            std::string abody, aerr;
            const bool gotAir = airFn
                ? airFn(lat, lon, abody, aerr, cfg.weatherApiKey, cfg.openWeatherKey)
                : weather::fetchAir(lat, lon, abody, aerr, cfg.weatherApiKey, cfg.openWeatherKey);
            if (gotAir && weather::parseAir(abody, d, aerr, lat, lon, d.fetched) && weather::airFresh(d, d.fetched)) {
                (void)writeAtomicCacheFile(localDir, airLeaf,
                    weather::formatAirCache(lat, lon, d.fetched, weather::formatAirJson(d)));
            }
        }
        return savedWx;
    }
    return false;
}

bool writeAtomicCacheFile(const std::wstring& dirIn, const wchar_t* leafName, const std::string& body) {
    const std::wstring dir = trimSlash(dirIn);
    if (dir.empty() || !leafName || !*leafName) return false;
    if (!makeDirs(dir)) return false;
    return writeAtomicControlFile(dir, leafName, body);
}

} // namespace inst
