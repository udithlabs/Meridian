<div align="center">

# Meridian — 3.0.5.7 "Zenith" (Sonnet Edition)

**A quiet, always-on clock, live orbital world monitor, 3D sky & solar system planetarium, weather studio, and focus sanctuary for Windows.**

[![Platform](https://img.shields.io/badge/platform-Windows%2010%20%2F%2011%20(x64)-1a2233?style=flat-square&logo=windows)](../../releases)
[![Stack](https://img.shields.io/badge/native%20x64-Direct2D%20%2F%20OpenGL%20%2F%20C%2B%2B17-1a2233?style=flat-square)](src/)
[![Dependencies](https://img.shields.io/badge/bundled%20DLLs-zero-1e3a2f?style=flat-square)](build.bat)
[![License: GPL v3](https://img.shields.io/badge/license-GPLv3-1e3a2f?style=flat-square)](LICENSE)
[![Release](https://img.shields.io/badge/version-3.0.5.7%20%22Zenith%22-c89d54?style=flat-square)](../../releases)

*Single-file native Windows executable · No Electron · No browser engine · Zero bundled DLLs (built-in System32 OS APIs only) · Settles to 1 FPS at rest*

<br>

![Meridian World Monitor — Greenwich UTC+00:00](docs/screenshots/world.png)

<sub><i>All screenshots captured at the Prime Meridian (Greenwich · 51.48°N, 0.00°E · UTC+00:00) with live weather (7°C Overcast · US AQI 33) on Meridian's Midnight &amp; Night themes.</i></sub>

</div>

---

## Visual Tour

### World Monitor — Fullscreen & Windowed Observatory
An architectural **Natural Earth 1:50m** topographic vector atlas with live day/night Rayleigh twilight, continent & ocean typography, live orbital tracks, polar aurora halos, edge-to-edge polar fill on `16:9` / `16:10` / `3:2` displays, and a dedicated framed **Observatory Deck** when snapped or windowed.

<table>
  <tr>
    <td width="58%" align="center">
      <img src="docs/screenshots/world.png" alt="Meridian World Face Fullscreen" />
      <br /><sub><b>World (Fullscreen)</b> — Live ISS, Tiangong &amp; Hubble tracks, Rayleigh terminator &amp; NOAA aurora</sub>
    </td>
    <td width="42%" align="center">
      <img src="docs/screenshots/world-windowed.png" alt="Meridian World Face Windowed" />
      <br /><sub><b>World (Windowed)</b> — Aspect-locked atlas plate with live 3-card telemetry deck</sub>
    </td>
  </tr>
</table>

### Sky Dome & 3D Solar System Orrery
Switch seamlessly between a convex **3D Fisheye Crystal Sky Dome** (42 J2000 constellations, live Sun/Moon horizon arcs, meteor radiants) and a 3D perspective-tilted **Heliocentric Solar System Orrery** (`O` key or `SKY | ORRERY` pill).

<table>
  <tr>
    <td width="50%" align="center">
      <img src="docs/screenshots/sky.png" alt="Meridian Sky Dome on Midnight Theme" />
      <br /><sub><b>Sky Dome (Midnight)</b> — 42 constellations, live Greenwich weather curve &amp; US AQI badge</sub>
    </td>
    <td width="50%" align="center">
      <img src="docs/screenshots/orrery-sky.png" alt="Meridian 3D Solar System Orrery on Night Theme" />
      <br /><sub><b>3D Solar System Orrery (Night)</b> — Mercury to Neptune, Cassini rings &amp; 520-rock asteroid belt</sub>
    </td>
  </tr>
</table>

### Quiet Aurora & Architectural ASCII
Minimalist atmospheric typography on **Quiet** with museum-grade multi-curtain Aurora Borealis, paired with the year-round Obsidian & Gold **ASCII** live clock with cursor-reactive RGB digits, 11-country LED landmark World Clock, and live ASCII weather.

<table>
  <tr>
    <td width="50%" align="center">
      <img src="docs/screenshots/aurora-quiet.png" alt="Meridian Quiet Aurora Borealis on Midnight Theme" />
      <br /><sub><b>Quiet (Midnight · Aurora)</b> — Multi-curtain geomagnetic aurora &amp; Liquid Glass weather pill</sub>
    </td>
    <td width="50%" align="center">
      <img src="docs/screenshots/ascii.png" alt="Meridian ASCII Tab" />
      <br /><sub><b>ASCII</b> — Reactive typographic clock, sharks ocean, Dubai LED landmark &amp; live terminator</sub>
    </td>
  </tr>
</table>

### Dual Focus Modes — Focus Studio & Incense Focus
Choose your focus sanctuary in **Settings → Focus**: classic **Focus Studio** with photorealistic nocturnal volumetric clouds and 15 ambient backdrops, or obsidian **Incense Focus** with a burning incense stick and 131,072 GPU curl-noise smoke particles.

<table>
  <tr>
    <td width="50%" align="center">
      <img src="docs/screenshots/focus-clouds.png" alt="Meridian Focus Studio Volumetric Clouds on Midnight Theme" />
      <br /><sub><b>Focus Studio (Midnight)</b> — Nocturnal volumetric fBm clouds, medallion timer &amp; live weather</sub>
    </td>
    <td width="50%" align="center">
      <img src="docs/screenshots/incense-focus.png" alt="Meridian Incense Focus GPU Smoke" />
      <br /><sub><b>Incense Focus</b> — Blind focus mode with curling GPU smoke &amp; drag-only wake interaction</sub>
    </td>
  </tr>
</table>

---

## What's New in 3.0.5.7 "Zenith"

- **World Map Interactive Observatory Dossier & Collapsible Feed Drawer (`World` Tab, Key `5`)** — Hover or click any earthquake, tropical storm, satellite, or *On This Day* pin to inspect a floating flat-hairline **Observatory Dossier** card with targeting reticle (showing severity tier, epicenter place, origin time & age, depth classification, distance & bearing from your location, coordinates, PAGER alert, tsunami status, storm winds/distance/alert, and orbital telemetry — click to pin; `Esc`, `×`, or map click dismisses). A quiet top-right summary pill expands into a 4-tab **World Feed Drawer** (`ALL`, `QUAKES`, `STORMS`, `EVENTS`) covering up to 16 M4.5+ earthquakes, active storms, upcoming sky events, and *On This Day* entries, paired with magnitude-tiered region tags (`M6.0 · INDONESIA`) and an enriched windowed `LIVE EARTH` telemetry card.
- **Weather & Geolocation Accuracy** — NWS scales rain, shower, snow, and thunderstorm codes and precipitation amounts by `probabilityOfPrecipitation` (keeping low-chance forecasts dry); Bright Sky UTC (`+00:00`) samples bucket daily highs and lows in your local timezone (including half-hour zones like `UTC+05:30`); 7Timer reports true hourly mm/hr rainfall instead of dividing by 3; `wttr.in` reads `max(chanceofrain, chanceofsnow)`; removed the broken WAQI demo-token AQI call (3 clean AQI tiers: Open-Meteo, WeatherAPI, OpenWeatherMap); and IP geolocation skips BigDataCloud's GPS-only reverse-geocode endpoint.
- **Theme Safety, Settings Preservation & Away Backup Resilience** — Theme packs with ANSI / non-UTF-8 paths now emit a pack warning cleanly instead of throwing out of `fs::u8path`, and the hot-reload file scanner raises its budget from 1,000 to 16,000 entries; hand-edited invalid `[places]` and `[events]` lines in `settings.ini` are preserved verbatim across saves while numeric settings clamp safely on load; Away screensaver hashing checks `ReadFile` failures explicitly; and turning Away on from a moved or new folder while Windows points at an older `Meridian.scr` preserves your original pre-Meridian screen saver backup.
- **Runtime, Network & Installer Hardening** — All WinHTTP callers enforce monotonic overall request deadlines against trickle-slow servers; the crash handler reserves emergency stack space via `SetThreadStackGuarantee`; storm timestamp parsing uses width-bounded `sscanf`; file timestamp helpers guard against pre-1970 unsigned underflow; Setup compares paths with locale-independent `CompareStringOrdinal`; and dead code & `ARCHITECTURE.md` service inventory are cleaned up.

### Previous Highlights (3.0.5.6 "Perihelion")

- **Smooth 60 FPS Animations Across All Tabs** — Fixed 32-bit float precision truncation on large Unix timestamps (`~1.8e9 s`, which previously froze trigonometric and scrolling animations for ~2 minutes between jumps) via double-precision phase wrapping (`util::phase`) across the ASCII weather widget, World map, LED landmark artwork, New Year countdown & Expanded Global Map, and Sky animations.
- **Live East-to-West New Year Wave Map (`New Year` Tab & Expanded Global Map)** — Automatically switches both the mini map and Expanded Global Map into a celebratory champagne-gold (`IN 2027`) vs. sapphire-blue (`WAITING`) wave mode from `Dec 31 10:00 UTC` through `Jan 7` with twinkling LED sparks, gold-lit city pins, monotonic `1/24` → `24/24` zone counting, an inline `DAY / NIGHT | 2027 WAVE` toggle (`W`), and a pre-rollout `PREVIEW WAVE` sweep (`V`) that hides automatically once rollout begins.
- **System32-Only DLL Loading & Delay-Loaded OS Imports** — Hardened `Meridian.exe`, `Meridian-Setup`, and Incense Focus OpenGL loading against DLL search-order planting: `WinMain` locks `SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32)` immediately, `opengl32.dll` loads strictly from `System32`, and all non-KnownDLL OS imports (`d2d1`, `dwmapi`, `DWrite`, `ktmw32`, `WINHTTP`, `WINMM`) are delay-loaded through a System32-only notify hook — while keeping both executables standalone single-file binaries with zero bundled DLLs.
- **Honest Stale-Orbit & Live Crew Telemetry, Sleep-Safe Alarms & 2028+ Holiday Notice** — World tab detects orbit data older than 14 days, labels its age (`APPROX · Xd OLD`), hides drifted pass countdowns, skips stale ISS flyover chimes, and displays the people-in-orbit count only when the live feed succeeds; wall-clock alarms expiring more than 10 minutes late (e.g. after sleep) show a calm `ALARM · MISSED` notice instead of ringing hours late; and `Settings → Holidays` clearly notes which 5 Sri Lankan lunar/festival dates are omitted in 2028+ estimates until gazetted or added in `holidays.txt`.

### Previous Highlights (3.0.5.5 "Solstice")

- **Location-Based Astronomical, Lunar & Earth Events + Unlimited Pagination (`Settings → Sky Events`)**
  - **Only visible from my location** now defaults to **ON**, filtering eclipses, meteor showers, and planetary events to your hemisphere and region while annotating geographic visibility (*e.g. "Visible in: Europe, Africa"*).
  - Expands to **19 IMO annual meteor showers**, adds **Supermoon / Micromoon / Calendar & Seasonal Blue Moon / Black Moon** (with Sky Dome Moon halo & chip), **Venus Greatest Brilliancy**, and **Blood Moon** labels, stops holidays/Poya from suppressing lunar events, sorts upcoming events ahead of recent past ones, and paginates **Today** and **Sky Events** across unlimited `<` `>` pages (`1 / N`, `2 / N`, …).
  - Enriches **Today** & **World** with hemisphere-aware solstices/equinoxes (+1-day *"Shortest/Longest day tomorrow"* notices), Earth **Perihelion & Aphelion**, **Equilux**, **Earliest/Latest Sunrise & Sunset**, **Zero Shadow Day (Lāhainā Noon)**, **Midnight Sun / Polar Night**, **King Tide**, and annual global sky days (*Earth Hour*, *International Dark Sky Week*, *Astronomy Day*, *NASA Observe the Moon Night*).
- **Calm 3-Hour Default Polling + Opt-In Live Switches (`Settings → Weather`, `World`)**
  - Earthquakes and Tropical Storms now poll calmly every **3 hours** by default when enabled, with opt-in **Live** switches (both **OFF by default**) for **60-second** live seismic alerts and **30-minute** live storm tracking — and **zero network requests** when disabled.
- **Security, DST & Resilience Hardening + GNU GPLv3**
  - **Native Screen Saver CLI:** `Install-ScreenSaver.bat` and `Remove-ScreenSaver.bat` delegate directly to native Win32 Registry handlers in `Meridian.exe` (`--install-screensaver` / `--remove-screensaver`), eliminating `cmd.exe` registry expansion and verifying `Meridian.scr` ownership before deletion.
  - **DST & Clock-Step Precision:** Weather forecasts and daily bucketing across Open-Meteo, Bright Sky, and NWS resolve per-sample UTC offsets across DST transitions; `Today` uses exact 23h/24h/25h civil midnights; wall-clock alarms re-arm cleanly on manual clock steps without skipping NTP boundary ticks; `WM_TIMECHANGE` wakes Meridian immediately; and World polling rejects truncated WinHTTP streams and uses monotonic schedules.
  - **Hardened Installer & License:** Setup rejects NTFS junctions/symlinks at the install root or ancestor folders (preserving OneDrive cloud-file ancestors), revalidates targets before directory creates/moves/deletes, bundles the streamlined **Halloween** and **New Year** seasonal packs, and ships under the **GNU General Public License v3.0 (GPLv3)**.

### Core Highlights (Atlas & Beacon)

- **World Tab — Live Orbital & Cartographic Earth Monitor (Key `5`, `Settings → World`)**
  - Replaces the standalone Widgets face (Sky's rotating widgets panel remains intact) with a high-detail **Natural Earth 1:50m** vector atlas featuring 3-tier coastal bathymetry, 6-tier topographic elevation contours, country borders, major lakes, adaptive Day/Night continent & ocean labels, bold typography, edge-to-edge polar latitude expansion on `16:10` and `3:2` screens, and a dedicated aspect-locked **Observatory Deck** when windowed.
  - **Live Space & Earth Telemetry:** Individually toggle **5 live satellites** (*ISS*, *Tiangong*, *Hubble*, *NOAA-20*, *Terra* via CelesTrak GP + J2-perturbed Keplerian propagation with instant offline fallback), **People in space** count & **next local ISS pass** (with optional flyover chime), **NOAA Kp & OVATION** emerald-violet polar aurora halos, and opt-in **NASA VIIRS Black Marble** night lights.
  - **Unified Storms & Earthquakes:** Toggling **Earthquakes** or **Tropical Storms** in `Settings → World` shares Meridian's single global earthquake (`USGS`) and storm (`GDACS / NASA EONET`) engines — strictly **off by default** with **zero network requests when disabled**. When enabled, World plots global M4.5+ 24-hour seismic ripple rings while urgent alert banners & sirens stay scoped to recent local quakes (≤ 20 min).
  - **9 Offline Astronomical & Calm Layers:** Seamless Rayleigh day/night solar terminator & night city lights, *Midnight sun & polar night* caps, *Solstice daylight tracker*, real *Eclipse shadow*, night *Shooting stars*, *Tide strength & Moon* ring, *On this day, pinned* historical location marker, *Seasonal migration trails*, and a slow 5s-in / 5s-out *Breathing ring* around the clock.
- **Switchable Focus Tab (`Focus Studio` or `Incense Focus`) & `Settings → Focus` (Key `6`)**
  - Pick either **Focus Studio** (Pomodoro medallion, corner clock & weather cards, and 15 ambient backdrops) or obsidian **Incense Focus** inside `Settings → Focus` with synced session durations.
  - **Incense Focus** includes quick presets (`30s–60m`), `−`/`+` steppers, inline **Custom** duration entry (`MM:SS`, `HH:MM:SS`, or minutes), fading blind-focus immersion, a left-to-right burning incense stick with organic ash, **131,072 GPU curl-noise smoke particles** with strictly left-mouse drag-only wake interaction, hold-`Space` soft peek (`R` resets), and a synthesized meditation bell on finish.
- **Year-Round ASCII Tab & Seasonal Packs (`Settings → ASCII`, Key `7`)**
  - Architectural Obsidian & Gold typographic ASCII live clock with cursor-reactive RGB chromatic hover digits, 5 smooth 60 FPS transitions (*Sonnet* default, *Vertical Roll*, *Liquid Wave*, *Blur Dissolve*, *Clean Cipher*), 4 typefaces (*DM Mono*, *Sora Medium*, *Sora Light*, *Vector SDF*), 3 color harmonies (*Abyssal Pearl*, *Champagne Amber*, *Aurora Mint*), optional interactive ASCII sharks ocean backdrop, and a **Debloat** toggle that hides the bottom deck to center the clock.
  - Pairs an 11-country **LED Landmark World Clock** (animated `192×60` landmark dioramas with switchable no-seconds **Digital** or **Analog** pixel faces; automatically hides the duplicate clock to show full panoramic artwork for your local timezone), a **16-condition cursor-reactive live ASCII Weather & AQI card**, and a live **Global Day / Night** solar terminator + midnight meridian map.
  - Includes the seasonal **New Year** architectural ASCII countdown (`1 Dec – 7 Jan`, full-screen Expanded Global Map with `Esc` collapse) and **Halloween** (`1 Oct – 3 Nov`) theme packs directly inside Setup and the portable ZIP.

---

## Seven Faces (`1`–`7`)

| Key | Face | Highlights |
| :-: | :--- | :--- |
| `1` | **Sky** | Display clock, **3D Fisheye Sky Dome** ↔ **3D Solar System Orrery** (`O`), rotating Today / Events / Holidays / World Clocks / Widgets panel, live weather curve, AQI emblem, and NOAA Kp storm badge. |
| `2` | **Quiet** | Minimalist full-screen typography over live artistic weather & aurora (Aurora Borealis, photorealistic fBm volumetric clouds, cinematic fog, drizzle, rain, sleet, hail, snow, blizzard, gale, thunder, wet-horizon clock reflections) + flat Liquid Glass weather & active timer cards. |
| `3` | **Timer** | Countdown timer, stopwatch with laps, and desk alarm — active items also surface automatically as a flat Liquid Glass card on Sky & Quiet. |
| `4` | **Almanac** | Detailed Sun & Moon telemetry, exact morning/evening **Golden Hour** & **Blue Hour** windows, planetary visibility, and 7-day forecast. |
| `5` | **World** | 1:50m Natural Earth topographic orbital monitor with 5 live satellites, NOAA aurora, unified storms/quakes, 9 offline calm layers, and responsive windowed Observatory Deck. |
| `6` | **Focus** | Switchable in `Settings → Focus`: **Focus Studio** (15 ambient backdrops + Pomodoro medallion) or obsidian **Incense Focus** (blind focus + GPU curl-noise smoke). |
| `7` | **ASCII** | Obsidian & Gold reactive ASCII clock, optional sharks ocean, 11-country LED landmark World Clock, live 16-condition ASCII weather & AQI, and solar terminator map. |

---

## Themes, Weather & Privacy-First Engineering

- **27 Built-In Themes + 6 Clock Fonts + Theme Packs (`Settings → Themes`)**
  - **11 Classic Sky Themes:** `Auto`, `Day`, `Sunlit`, `Sunlit II`, `Dawn`, `Sunset`, `Dusk`, `Night`, `Midnight`, `Galaxy`, and `Ember` (plus optional red-night bedtime mode).
  - **16 Curated 3-Stop Palettes:** 7 Light & Glass (*Serene Mist*, *Mint Breeze*, *Arctic Bloom*, *Aurora Blend*, *Matcha Latte*, *Rose Gold*, *Ivory Taupe*) and 9 Dark & Vivid (*Aurora Night*, *Peacock*, *Forest Glow*, *Abyss*, *Midnight Bloom*, *Afterglow*, *Neon Tokyo*, *Cherry Cola*, *Steel Slate*).
  - **6 Minimalist Clock Fonts:** `Sora`, `Outfit`, `Plus Jakarta Sans`, `Space Grotesk`, `Instrument Serif`, and `DM Mono` (plus `Viaoda Libre` for Neon Tokyo), alongside drop-in JSON/art Theme Packs in `themes/`.
- **Resilient 8-Provider Weather & 3-Tier Air Quality**
  - Automatic fallback across **Open-Meteo**, **MET Norway**, **wttr.in**, **7Timer**, **Bright Sky (DWD)**, **NWS / NOAA**, plus optional free-key **WeatherAPI.com** and **OpenWeatherMap**, paired with a 3-tier AQI pipeline (*Open-Meteo Air Quality → WeatherAPI → OpenWeatherMap*).
  - Dynamic **DST** support for DST-observing zones (2 AM transitions, per-hour DST forecasts, Windows Dynamic DST across World Clocks).
- **Liquid Glass Tactile UI & Low-Power Idle**
  - Spring-eased hover bloom, specular sheen, tactile press squish, elastic rebound, caustic click ripples, and gliding active pills across buttons, sliders, dock, and Settings — running at full refresh rate during motion and settling back to **1 FPS** at rest.
- **Privacy-First Defaults & Screen Saver Mode**
  - Defaults cleanly to **Greenwich (`UTC+00:00`)** with Celsius & km/h units. System GPS, Earthquake Alerts (with embedded CC0 FCC WEA dual-tone alert audio), and Tropical Storm tracking are strictly opt-in and make **zero requests when disabled**.
  - Includes a transactional Windows installer (`Meridian-Setup-3.0.5.7.exe`) with opt-in **Place & alerts** weather preloading, **Away** idle Sleep or graceful Shut down, and native Win32 Windows Screen Saver integration (`Install-ScreenSaver.bat` / `Remove-ScreenSaver.bat`).

---

## Download & Install (Windows)

Grab the latest release from the [**Releases**](../../releases) page:

| File | Description |
| :--- | :--- |
| **`Meridian-Setup-3.0.5.7.exe`** | Recommended Windows installer with Liquid Glass UI, Start Menu shortcut, Place & alerts onboarding, Away Sleep/Shut down, bundled Halloween & New Year packs, and rollback-safe upgrades. |
| **`Meridian-3.0.5.7.zip`** | Portable ZIP — extract anywhere and run `Meridian.exe`. |
| **`Meridian.exe`** | Standalone single-file executable (Windows 10 / 11, 64-bit). |

---

## Keyboard Shortcuts

| Key | Action |
| :--- | :--- |
| `1` – `7` | Switch face (`Sky`, `Quiet`, `Timer`, `Almanac`, `World`, `Focus`, `ASCII`) |
| `T` / `Shift+T` | Next / previous theme |
| `O` | Toggle Sky Dome ↔ Live 3D Solar System Orrery (on Sky) |
| `F` or `F11` | Toggle fullscreen |
| `P` | Toggle keep on top |
| `Space` / `R` | Start/pause or reset on Timer & Focus (hold `Space` to peek in Incense Focus) |
| `,` | Open Settings |
| `F1` or `?` | Show all shortcuts |
| `Esc` | Close overlay, collapse map, dismiss alert, or exit fullscreen |

---

## Building from Source

Meridian is a native Windows application (currently built with **C++17**, **GLSL 3.30** shaders, and **Python 3** build/packaging scripts — and **not restricted to C++17**: contributors may use Rust, Zig, C, GLSL/HLSL, Python, or other languages where safer, cleaner, or more efficient, as long as shipped binaries remain standalone single-file `.exe`s with zero bundled third-party DLLs). Core builds require **MinGW-w64** (`g++`, `windres`, `dlltool`) and **Python 3** (for packing the setup wizard).

### Windows (MSYS2 MINGW64 or w64devkit)
```bat
:: Build Meridian.exe (release)
set MERIDIAN_WERROR=1
build.bat

:: Build Meridian-Setup-3.0.5.7.exe (installer)
cd setup
build-setup.bat
```

### Linux Cross-Compile (Ubuntu / Debian)
```bash
sudo apt-get install -y mingw-w64 python3

# Build release Meridian.exe
MERIDIAN_WERROR=1 ./build.sh

# Build Windows installer
MERIDIAN_WERROR=1 ./setup/build.sh

# Run portable unit test suite (ASan + UBSan)
bash tests/run_all.sh
```

> **Development build:** Set `MERIDIAN_DEV=1` before running `build.bat` or `./build.sh` to build `build-dev/Meridian-dev.exe` with off-screen screenshot (`--shot`) and benchmark (`--bench`) switches without overwriting release `Meridian.exe`.

---

## Continuous Integration

Pushing to GitHub automatically runs [`.github/workflows/build.yml`](.github/workflows/build.yml):
1. **`portable-tests`** — Runs all 21 C++ unit tests on Ubuntu with AddressSanitizer and UndefinedBehaviorSanitizer.
2. **`cross-build`** — Cross-compiles release `Meridian.exe`, dev `Meridian-dev.exe`, and `Meridian-Setup-3.0.5.7.exe` with `-Werror` and verifies no dev flags leak into the release binary.
3. **`windows-build`** — Compiles natively on `windows-latest` with MSYS2 MinGW-w64 (`build.bat` & `setup\build-setup.bat`) and runs the Windows integration test suite.
4. **`wine-smoke`** — Renders every face, theme, and Settings tab off-screen under Wine.

---

## Licenses & Credits

- **Meridian Application & Installer (GNU GPLv3):** Copyright © 2026 Meridian Contributors. Licensed under the [**GNU General Public License v3.0**](LICENSE) (GPL-3.0-or-later).
- **Fonts (SIL OFL 1.1):** `Sora`, `Outfit`, `Plus Jakarta Sans`, `Space Grotesk`, `Viaoda Libre`, `Instrument Serif`, and `DM Mono`.
- **Map Data (Public Domain):** Natural Earth 1:50m coastlines, borders, lakes, and bathymetry/topography.
- **Visual Simulations (MIT):** GPU curl-noise smoke adapted from `zlollo/realistic-webgl-smoke` / `ashima/webgl-noise`; ASCII sharks simulation ported from `stackedlol/ascii-sharks`.
- **Emergency Alert Audio (CC0 1.0):** Embedded Wireless Emergency Alert (WEA) dual-tone attention signal.
- All third-party license texts are bundled in [`licenses/`](licenses/), and the full manual & version history from 1.x through 3.0.5.7 "Zenith" live in [`README.txt`](README.txt).
