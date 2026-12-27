// Hardens Windows DLL loading against search-order hijacking (e.g. a planted DLL in Downloads beside Setup.exe).
// Include once in each executable entry TU (src/main.cpp, setup/setup_main.cpp) and pair with delay-load import
// libraries for all non-KnownDLL system libraries (d2d1, dwmapi, dwrite, ktmw32, winhttp, winmm).
#pragma once
#include <windows.h>
#include <delayimp.h>

namespace dllguard {

inline void lockSystemDllSearch() {
    if (!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        // Fallback on unpatched systems lacking KB2533623: at minimum strip CWD from the search order.
        SetDllDirectoryW(L"");
    }
}

inline HMODULE loadSystemDllA(const char* name) {
    if (!name || !*name) return nullptr;
    HMODULE h = LoadLibraryExA(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!h && GetLastError() == ERROR_INVALID_PARAMETER) {
        char sysDir[MAX_PATH]{};
        const UINT n = GetSystemDirectoryA(sysDir, MAX_PATH);
        const int nameLen = lstrlenA(name);
        if (n > 0 && n < MAX_PATH && nameLen > 0 && (int)n + 1 + nameLen < MAX_PATH * 2) {
            char full[MAX_PATH * 2]{};
            lstrcpynA(full, sysDir, (int)n + 1);
            full[n] = '\\';
            lstrcpynA(full + n + 1, name, MAX_PATH * 2 - (int)n - 1);
            h = LoadLibraryA(full);
        }
    }
    return h;
}

inline FARPROC WINAPI delayLoadNotifyHook(unsigned dliNotify, PDelayLoadInfo pdli) {
    if (dliNotify == dliNotePreLoadLibrary && pdli && pdli->szDll) {
        lockSystemDllSearch();
        return reinterpret_cast<FARPROC>(loadSystemDllA(pdli->szDll));
    }
    return nullptr;
}

} // namespace dllguard

// Overrides mingw-w64's default LoadLibraryA inside __delayLoadHelper2 so every delay-loaded
// system DLL resolves strictly from System32 even if triggered before WinMain runs.
extern "C" {
PfnDliHook __pfnDliNotifyHook2 = &dllguard::delayLoadNotifyHook;
}
