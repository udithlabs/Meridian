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
    return LoadLibraryExA(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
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
