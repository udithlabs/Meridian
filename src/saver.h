// Meridian as a Windows screen saver.
//
// Windows starts a screen saver by running a ".scr" file with a switch: "/s" to show it, "/c" to configure it, "/p <window>" to
// draw the tiny preview in the Screen Saver Settings box. Meridian.scr is simply a copy of Meridian.exe (Install-ScreenSaver.bat
// makes it), so this file is the only place that knows about any of that. The normal app never gets here: with no switch, nothing
// in this file runs, and Meridian behaves exactly as it always did.
//
// In saver mode the clock is shown as you left it (same tab, theme, place), full screen on the main monitor, with the pointer
// hidden and any other monitor blacked out. Any key, click, wheel turn or real mouse movement closes it. It never writes your
// settings, and keeps the display & PC awake by default until you return or its Away sleep/shutdown timer fires (opt-in override in Settings > Away).
#pragma once
#include <windows.h>
#include <functional>
#include <string>

namespace saver {

enum class Mode {
    Normal,       // no switch: the ordinary Meridian window
    Run,          // /s : show the screen saver
    Preview,      // /p : the little preview box (left blank on purpose; nothing to leak if Windows forgets to close it)
    Configure,    // /c : "Settings..." button
    Nothing,      // /a (old "change password" switch)
};

// Reads the command line. For /c the owner window Windows passed (if any) is returned in *parent.
Mode modeFromCommandLine(HWND* parent);

// false when a Meridian screen saver is already on the screen (Windows asks for one at a time)
bool oneAtATime();

// Call once the clock window exists and covers the main monitor: remembers where the pointer is, blacks out the other monitors
// and starts a quarter-second timer on 'clock' (WM_TIMER) that notices keyboard or mouse use even when focus went elsewhere.
void begin(HINSTANCE inst, HWND clock);

// Is this message the user wanting the screen back? (Also true for the timer tick when Windows says there was input.)
bool isInput(UINT msg, WPARAM wp, LPARAM lp);

// Posted to the clock window by the black windows on the other monitors when they see the keyboard or mouse used: "start fading out" (the same as isInput
// turning true on the clock window itself).
constexpr UINT kLeaveMessage = 0x8000 + 0x5A;       // WM_APP + 0x5A

// "Settings..." in Screen Saver Settings: say where the settings live, then open Meridian itself.
void configure(HWND parent);

// ---- sleep or shut down: the screen saver can put the PC to sleep (default) or shut it down when nobody comes back
// If a timer is set (below), the saver counts the minutes it has been on the screen. Nobody can have used the PC in that time (any use
// closes the saver), so when the time is up it hides itself and the PC sleeps or shuts down according to the chosen IdleAction.
// The count does not run while the PC is asleep.
//   sleepTick():  call for every WM_TIMER the saver window gets; true when the time is up (the caller then closes the window as usual)
//   finish():     call once the saver window is gone, just before the process ends; this is where the PC actually sleeps or shuts down
bool sleepTick(WPARAM timerId);
bool hasIdleTimer();
void finish();

// ---- the "Away" options, as the setup and Settings > Away set them
// "Turn Meridian on when the PC is not used" is Windows' own screen saver, set to Meridian.scr (a copy of Meridian.exe next to it) with a
// wait of 1 to 60 minutes; "then sleep or shut down" is 20 to 120 more minutes. Windows keeps the first in its Control Panel\Desktop
// registry key; the second is kept atomically in HKEY_CURRENT_USER\Software\Meridian\Saver\IdlePolicy (with legacy mirror values
// SleepAfterMinutes and IdleAction kept in sync for backward compatibility).
const int kAwayMinMinutes = 1, kAwayMaxMinutes = 60;
const int kSleepMinMinutes = 20, kSleepMaxMinutes = 120;

enum class IdleAction {
    Sleep = 0,          // default: put the PC to sleep
    Shutdown = 1,       // graceful non-forced Windows shut down (open apps still get a chance to save)
};

// Atomic single-DWORD IdlePolicy encoding shared with setup/install.cpp:
//   bits 31..16 = 0x4D50 ("MP" v1 magic), bit 15 = armed, bit 14 = action (0=Sleep, 1=Shutdown), bits 0..13 = minutes (0 or 20..120).
constexpr DWORD kIdlePolicyMagicMask = 0xFFFF0000u;
constexpr DWORD kIdlePolicyMagicV1   = 0x4D500000u;
constexpr DWORD kIdlePolicyArmedBit  = 0x00008000u;
constexpr DWORD kIdlePolicyShutBit   = 0x00004000u;
constexpr DWORD kIdlePolicyMinMask   = 0x00003FFFu;

inline DWORD encodeIdlePolicy(int minutes, IdleAction action) {
    if (minutes <= 0) return kIdlePolicyMagicV1;
    const DWORD m = (DWORD)(minutes < kSleepMinMinutes ? kSleepMinMinutes : (minutes > kSleepMaxMinutes ? kSleepMaxMinutes : minutes));
    return kIdlePolicyMagicV1 | kIdlePolicyArmedBit | (action == IdleAction::Shutdown ? kIdlePolicyShutBit : 0u) | (m & kIdlePolicyMinMask);
}

inline bool decodeIdlePolicy(DWORD raw, int& minutesOut, IdleAction& actionOut) {
    if ((raw & kIdlePolicyMagicMask) != kIdlePolicyMagicV1) return false;
    const bool armed = (raw & kIdlePolicyArmedBit) != 0u;
    const bool shut = (raw & kIdlePolicyShutBit) != 0u;
    const int m = (int)(raw & kIdlePolicyMinMask);
    if (!armed) {
        if (m != 0 || shut) return false;
        minutesOut = 0;
        actionOut = IdleAction::Sleep;
        return true;
    }
    if (m < kSleepMinMinutes || m > kSleepMaxMinutes) return false;
    minutesOut = m;
    actionOut = shut ? IdleAction::Shutdown : IdleAction::Sleep;
    return true;
}

enum class RegReadStatus { Ok, Missing, Error };

// Optional offline test hooks (null callbacks default to real HKCU / current executable paths).
struct TestEnv {
    std::wstring exePathOverride;
    bool skipShell = false;
    std::function<RegReadStatus(const wchar_t* key, const wchar_t* name, std::wstring& out, DWORD* typeOut)> getStr;
    std::function<RegReadStatus(const wchar_t* key, const wchar_t* name, DWORD& out)> getDword;
    std::function<bool(const wchar_t* key, const wchar_t* name, const std::wstring& v, DWORD type)> setStr;
    std::function<bool(const wchar_t* key, const wchar_t* name, DWORD v)> setDword;
    std::function<bool(const wchar_t* key, const wchar_t* name)> delValue;
    std::function<bool(const wchar_t* key)> delTree;
};

struct Away {
    bool on = false;                        // Windows' screen saver is this Meridian (Meridian.scr beside this Meridian.exe) and switched on
    int minutes = 10;                       // how long Windows waits first (as it is set in Windows)
    int sleepMinutes = 0;                   // how long Meridian has been on when the PC sleeps or shuts down; 0 = never
    IdleAction idleAction = IdleAction::Sleep; // Sleep (default) or Shutdown
};
Away readAway(const TestEnv* env = nullptr);
// Same steps as Install-ScreenSaver.bat / Remove-ScreenSaver.bat (verifies file ownership, preserves unowned Meridian.scr and .scr.new,
// compares resolved full paths so same-name savers in other folders are backed up and restored). On false, *problem says why.
bool setAway(bool on, int minutes, std::wstring* problem, const TestEnv* env = nullptr);
void setAwayMinutes(int minutes, const TestEnv* env = nullptr); // only the wait: applies at once, no restart of anything
bool setIdlePolicy(int minutes, IdleAction action, const TestEnv* env = nullptr); // atomic action + timeout write (minutes <= 0 disarms)
void setSleepAfter(int minutes);            // 0 = off (delegates atomically to setIdlePolicy)
void setIdleAction(IdleAction action);      // Sleep (default) or Shutdown (delegates atomically to setIdlePolicy)

struct CliResult {
    bool ok = false;
    int minutes = 5;                        // effective wait minutes (for install)
    bool wasOurs = false;                   // true when remove undid a Meridian registration
    bool restoredBackup = false;            // true when remove restored a saved prior screen saver
    std::wstring notice;                    // non-fatal note (e.g., invalid minutes defaulted to 5)
    std::wstring message;                   // primary outcome or error message
};
// Native Win32 registry & file handlers invoked by Install-ScreenSaver.bat / Remove-ScreenSaver.bat
// so registry values are never expanded into cmd.exe command lines.
CliResult cliInstall(const wchar_t* minutesArg, const TestEnv* env = nullptr);
CliResult cliRemove(const TestEnv* env = nullptr);

} // namespace saver
