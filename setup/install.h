// What the setup does to the computer: copy the files, make the shortcuts, write the registry entries, and undo all of it again.
// No window code in here, so the same functions serve the wizard, the silent mode (/S) and the uninstaller.
#pragma once
#include <windows.h>
#include <functional>
#include <string>
#include <vector>
#include "payload.h"

namespace inst {

struct IniPatch {
    std::string section, key, value;
};

struct SetupPrefs {
    bool apply = false;             // true iff user configured Location & Alerts in Setup (or passed opt-in CLI switches)
    bool setUseGps = false;         // patch [location] use_gps
    bool useGps = false;            // opt-in Windows GPS/Wi-Fi location (off by default)
    bool hasLocation = false;       // user found their place in Setup
    bool locationUpdated = false;   // true iff user explicitly detected/re-detected location during this Setup run (B03)
    bool deferLocation = false;     // true iff user skipped location in Setup ("skip to set later") -> suppresses first-launch IP lookup (B11)
    std::string locName;            // short place name (e.g. "London")
    std::string locCountry;         // two-letter ISO country code (e.g. "GB")
    std::string locRegion;          // state / nation (e.g. "England")
    std::string locSource;          // "Windows location" or "IP address"
    double locLat = 0.0, locLon = 0.0;
    double locAccM = -1.0;
    double locFoundAt = 0.0;
    bool setQuakes = false;         // patch [earthquakes]
    bool quakeWatch = false;        // opt-in USGS earthquake alerts (off by default)
    bool quakeSound = true;         // WEA emergency alert siren (on by default when quakeWatch enabled)
    int quakeRadiusKm = 500;        // 250 / 500 / 1000 / 2000 km
    bool setStorms = false;         // patch [storms]
    bool stormWatch = false;        // opt-in named tropical storm watch (off by default)
    int stormRadiusKm = 1500;       // 300 / 500 / 1000 / 1500 / 2500 / 4000 km
};

struct Options {
    std::wstring dir;
    bool startMenu = true, desktop = true, runAtLogon = false, saver = false, gta = false, halloween = true, newyear = true, christmas = false;
    int saverMinutes = 10;          // Meridian turns on after this many minutes of no use (1-60); needs `saver`
    bool sleep = false;             // then sleep or shut down the PC ...
    int sleepMinutes = 60;          // ... after Meridian has been on this many more minutes (20-120); needs `saver`
    bool sleepShutdown = false;     // false = Sleep (default), true = Shut down (graceful non-forced)
    SetupPrefs prefs;               // optional opt-in Location/GPS, Earthquake Alerts & Storm Watch choices
};

constexpr int kAwayMin = 1, kAwayMax = 60, kSleepMin = 20, kSleepMax = 120;

// What is on the computer already (an older Meridian, from this setup or from the 2.6.x one).
struct Existing {
    bool found = false;
    bool hasPendingTx = false;
    std::wstring dir, version, codename;
    bool startMenu = false, desktop = false, runAtLogon = false, saver = false, gta = false, halloween = false, newyear = false, christmas = false;
    int saverMinutes = 10;
    bool sleep = false;
    int sleepMinutes = 60;
    bool sleepShutdown = false;     // false = Sleep (default), true = Shut down
};

using Progress = std::function<void(double fraction, const std::wstring& text)>;

enum class RegReadStatus { Ok, Missing, Error };

// Optional registry / shell hooks (all callbacks default to real HKCU Win32 calls when null; injectable in offline tests).
struct RegOps {
    std::function<bool(const wchar_t* key, const wchar_t* name, std::wstring& out, DWORD* typeOut)> getStr;
    std::function<RegReadStatus(const wchar_t* key, const wchar_t* name, std::wstring& out, DWORD* typeOut)> getStrStatus;
    std::function<bool(const wchar_t* key, const wchar_t* name, DWORD& out)> getDword;
    std::function<RegReadStatus(const wchar_t* key, const wchar_t* name, DWORD& out)> getDwordStatus;
    std::function<bool(const wchar_t* key, const wchar_t* name, const std::wstring& v, DWORD type)> setStr;
    std::function<bool(const wchar_t* key, const wchar_t* name, DWORD v)> setDword;
    std::function<void(const wchar_t* key, const wchar_t* name)> delValue;
    std::function<void(const wchar_t* key)> delTree;
    std::function<bool(const wchar_t* key)> delTreeOk;
    std::function<bool(const wchar_t* key)> keyExists;
    std::vector<std::wstring> settingsDirsOverride; // optional isolated settings folders for offline tests
    bool skipShell = false;         // when true (tests), skips creating/removing real Desktop/Start Menu .lnk & rundll32 refresh
    bool skipCloseCheck = false;    // when true (tests), skips probing live MeridianWnd / killing user's running clock
    std::function<void(const std::wstring& dir)> afterFilesSwappedHook; // optional test hook fired right after files swap and before registration
    std::function<void(const std::wstring& dir)> afterRegistrationHook; // optional test hook fired right after registration commits and before journal finalize
    std::function<void(const std::wstring& dir)> beforeFinalManifestHook; // optional test hook fired right before shrinking manifest after post-commit removals
};

enum class UninstLaunchAction {
    NotUninstaller,                 // regular Meridian-Setup launch (or already delegated /_from temp copy)
    RunForSelfDir,                  // uninstall.exe launched from a verified owned folder -> target parentDir(self)
    RejectUnowned                   // uninstall.exe launched from an unowned/retired/portable folder -> stop immediately
};

// Unified outcome returned by `installEx()` for both the interactive wizard and silent (`/S`) mode.
struct InstallResult {
    std::wstring error;                     // non-empty on fatal failure (installation did not complete / rolled back)
    bool stillRunning = false;              // fatal failure was solely because Meridian in target dir would not close
    bool installed = false;                 // files + Windows registration committed successfully
    bool startMenuApplied = false;
    bool desktopApplied = false;
    bool runAtLogonApplied = false;
    bool saverApplied = false;
    bool sleepApplied = false;
    bool prefsApplied = false;
    std::wstring pendingOldDir;             // non-empty when a move left locked files behind in this old folder
    std::vector<std::wstring> warnings;     // all non-fatal notes/warnings (actionable cleanup/failures ordered FIRST)
    std::vector<std::wstring> actionWarnings; // non-fatal operational failures (failed integrations, incomplete retirement, retryable journal/manifest)
};

// Unified outcome returned by `uninstallEx()` distinguishing fatal failure from non-fatal post-removal notices.
struct UninstallResult {
    std::wstring error;                     // non-empty on fatal failure (files could not be removed)
    bool stillRunning = false;              // fatal failure was solely because Meridian in target dir would not close
    bool filesRemoved = false;              // app files and local ownership markers were removed cleanly (safe to finish deferred uninstall.exe delete)
    bool shortcutsRemoved = true;           // true iff Start Menu & Desktop shortcut cleanup succeeded
    bool runRemoved = true;                 // true iff Start with Windows cleanup succeeded
    bool saverRestored = true;              // true iff screen saver restoration succeeded
    bool regRemoved = true;                 // true iff Installed Apps / app registration cleanup succeeded
    bool settingsOwned = false;             // true iff this install owned shared settings
    bool settingsDeleted = false;           // true iff user requested deleteSettings AND all requested settings files were actually deleted
    std::wstring warning;                   // non-fatal notice after removal (e.g., shared settings retained or desktop restore warning)
};

std::wstring defaultDir();                                  // %LOCALAPPDATA%\Programs\Meridian
Existing detect(const RegOps* ops = nullptr);
// Is this folder a Meridian install owned by Setup (active registry match, receipt, manifest, or pending tx)?
bool looksInstalled(const std::wstring& dir, const RegOps* ops = nullptr);
// True iff both paths identify the same directory (resolving trailing slashes, 8.3 short paths, and junctions/volume IDs).
bool sameInstallDir(const std::wstring& a, const std::wstring& b);
// Determines how an `uninstall.exe` launch (whether double-clicked or invoked with `/uninstall`) must be routed.
UninstLaunchAction resolveUninstallerLaunch(const std::wstring& selfExePath, bool fromTemp,
                                            std::wstring& targetDirOut, const RegOps* ops = nullptr);
// Returns true iff a running process image belongs to `targetDir` (used to avoid closing a clock running from another folder).
bool processMatchesInstallDir(const std::wstring& procExePath, const std::wstring& targetDir);

// Structured install entry point serving both the GUI wizard and silent (`/S`) mode with full per-integration outcomes.
InstallResult installEx(const Payload& pl, const Options& o, const Progress& pr, const RegOps* ops = nullptr);

// Compatibility wrapper around `installEx()`.
// When `warnings != nullptr`, returns fatal `error` and populates `warnings`.
// When `warnings == nullptr` (silent callers), returns fatal `error`, or joined `actionWarnings` if any requested integration or cleanup failed.
std::wstring install(const Payload& pl, const Options& o, const Progress& pr,
                     bool* stillRunning = nullptr, std::vector<std::wstring>* warnings = nullptr,
                     const RegOps* ops = nullptr);
// Structured uninstall entry point so deferred silent uninstalls always clean up uninstall.exe once `filesRemoved == true`.
UninstallResult uninstallEx(const Payload& pl, const std::wstring& dir, bool deleteSettings, const Progress& pr,
                            bool deferSelfUninstall = false, const RegOps* ops = nullptr);
// When deferSelfUninstall is true, leaves <dir>\uninstall.exe in place so the parent silent uninstaller can receive the real exit code first;
// call finishDeferredUninstall(dir) after the parent process exits.
std::wstring uninstall(const Payload& pl, const std::wstring& dir, bool deleteSettings, const Progress& pr,
                       bool* stillRunning = nullptr, bool deferSelfUninstall = false,
                       const RegOps* ops = nullptr);
void finishDeferredUninstall(const std::wstring& dir);
// Recovers any interrupted or partially rolled-back installation recorded in `<dir>\.meridian-tx.log`.
// Consults `LastInstallOpId` in registration (via `ops` or real HKCU) so an already-committed operation converges forward instead of rolling back!
std::wstring recoverPendingTransaction(const std::wstring& dir, const RegOps* ops = nullptr);
// Removes owned staging/backup directories explicitly listed in `<dir>\.meridian-tx.log` and deletes the log (used by uninstall).
void cleanupOwnedTxAt(const std::wstring& dir);
// Transactional file swap with persistent journal, verified backup/restore rollback, and retryable lock recovery.
std::wstring commitStagedFiles(const std::wstring& dir, const std::wstring& stageDir, const std::vector<std::wstring>& relFiles);
// Writes required Windows registration entries and verifies every write before retiring any previous install folder.
std::wstring registerAndRetireMove(const Payload& pl, const std::wstring& dir, const std::wstring& prevDir, DWORD estSizeKb,
                                   const RegOps* ops = nullptr, std::vector<std::wstring>* warnings = nullptr);

struct SetupWeatherConfig {
    bool provEnabled[8] = {true, true, true, true, true, true, true, true}; // indexed by weather::PV_COUNT
    std::string contact;
    std::string weatherApiKey;
    std::string openWeatherKey;
    bool activeIsSavedPlace = false;        // true when [location] showing resolves to a saved [places] city
    double activePlaceLat = 0.0, activePlaceLon = 0.0;
};
using SetupWeatherFetchFn = std::function<bool(int pid, double lat, double lon, const std::string& contact,
                                               std::string& body, std::string& airBody, std::string& err, const std::string& apiKey)>;
using SetupAirFetchFn = std::function<bool(double lat, double lon, std::string& airBody, std::string& err,
                                           const std::string& weatherApiKey, const std::string& openWeatherKey)>;
bool loadSetupWeatherConfig(SetupWeatherConfig& out, const RegOps* ops = nullptr);
bool prefetchWeatherForSetup(double lat, double lon, const RegOps* ops = nullptr,
                             const SetupWeatherFetchFn& fetchFn = nullptr,
                             const SetupAirFetchFn& airFn = nullptr);

std::wstring settingsFolder(bool local);                    // %APPDATA%\Meridian or %LOCALAPPDATA%\Meridian
std::string patchIniText(const std::string& existing, const std::vector<IniPatch>& patches);
bool loadSetupPrefs(SetupPrefs& out, const RegOps* ops = nullptr);
bool saveSetupPrefs(const SetupPrefs& prefs, const RegOps* ops = nullptr);
bool writeAtomicCacheFile(const std::wstring& dir, const wchar_t* leafName, const std::string& body);
std::wstring widen(const std::string& utf8);
std::wstring exeName(const std::wstring& path);
bool pathsEqual(const std::wstring& a, const std::wstring& b);
bool dirExists(const std::wstring& p);
bool fileExists(const std::wstring& p);
std::wstring parentDir(const std::wstring& p);
bool isMeridianRunning();

} // namespace inst
