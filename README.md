# Meridian — 3.0.5.4 "Atlas" (Sonnet Edition)

**A quiet, always-on clock, live sky map, 3D solar system orrery, weather studio, and focus sanctuary for Windows.**

Meridian is a native, single-file Windows desktop clock and screen saver written in C++17 with Direct2D and DirectWrite — no browser engine, no Electron runtime, and zero external DLL dependencies.

![Meridian Sky Face](docs/screenshots/sky.png)

---

## Highlights in 3.0.5.4 "Atlas"

- **World Tab — Live Orbital & Cartographic Earth Monitor (Key `5`, `Settings → World`)**
  - Replaces the standalone Widgets face (Sky's rotating widgets panel stays intact) with an architectural **Natural Earth 1:50m** vector world map featuring interior topographic contours, country borders, major lakes, floating top-left clock, rotating calm Earth highlight, and a sleek bottom telemetry strip designed cleanly around the bottom-center dock puller pill.
  - Individually toggle **5 live satellites** (*ISS* in +XVV attitude with unbroken edge-to-edge golden orbital track, *Tiangong*, *Hubble*, *NOAA-20*, *Terra* via CelesTrak GP + J2-perturbed Keplerian propagator with instant offline fallback), **People in space** count & **next local ISS orbital pass** (with optional **ISS flyover chime**), active **tropical cyclones/storms**, compact **global M4.5+ USGS seismic ripple rings**, **NOAA Kp & OVATION emerald-violet polar aurora halos**, opt-in **NASA VIIRS Black Marble** night-lights backdrop, and **10 offline calm layers** (*Where the day is breaking* seamless sunrise/sunset terminator & night city lights, local-language *Dawn greetings* traveling west, *Midnight sun & polar night* caps, *Days growing longer* solstice caption, real *Eclipse shadow*, night *Shooting stars*, *Tide strength & Moon* ring, *On this day, pinned* location marker, *Seasonal migration trails*, and a 5s-in/5s-out *Breathing ring* around the clock) — all configurable under **`Settings → World`** (`[world]` in `settings.ini`).
- **Switchable Focus Tab (`Focus Studio` or `Incense Focus`) & Dedicated `Settings → Focus` Page (Key `6`)**
  - Lets you pick either the classic **Focus Studio** (medallion ring, live clock, weather card, and 15 ambient backdrops) or the brand-new obsidian **Incense Focus** blind-focus mode inside **Settings → Focus** (mutually exclusive, with your session duration synced).
  - **Incense Focus** offers quick presets (`30s–60m`), `−`/`+` steppers, and an inline **Custom** timer input (`MM:SS`, `HH:MM:SS`, or plain minutes), softly fades the timer out when lit, burns a horizontal incense stick from left to right leaving organic ash, drives **131,072 GPU curl-noise smoke particles** (adapted from `zlollo/realistic-webgl-smoke` and `ashima/webgl-noise`, MIT — see `licenses/RealisticWebGLSmoke-MIT.txt`) with strictly left-mouse drag-only wake interaction, lets you **hold `Space`** to softly peek remaining time & % burned (`R` resets), and finishes with a gentle synthesized meditation bell.

## Highlights from 3.0.5.3 "Beacon"
- **Year-Round ASCII Tab & Dedicated `Settings → ASCII` Page (Key `7`)**
  - Introduces a brand-new built-in architectural Obsidian & Gold typographic **ASCII** clock face with giant cursor-reactive RGB chromatic hover numerals, 5 silky 60 FPS digit transitions (*Sonnet* default with right-to-left staggered carry ripple & glowing scan seam, *Vertical Roll*, *Liquid Wave*, *Blur Dissolve*, *Clean Cipher*), 4 selectable ASCII typefaces (*DM Mono*, *Sora Medium*, *Sora Light*, and monoline *Vector SDF* with embossed highlights), 3 color harmonies (*Abyssal Pearl*, *Champagne Amber*, *Aurora Mint*), optional interactive ASCII sharks ocean backdrop, a **Debloat** toggle in Settings to hide all three bottom tiles and center the clock, a centered date-only top badge, and a live `12H | 24H` toggle synced globally.
  - Pairs a remodeled 11-country **LED Landmark World Clock** card (`192×60` animated country landmark dioramas paired with switchable no-seconds **Digital** `5×9` micro-LED or **Analog** `23×23` pixel-watch faces, automatically hiding the duplicate time to showcase full panoramic artwork on your own local timezone), a live-integrated **16-condition cursor-reactive ASCII Weather & AQI card** (*Sunny*, *Clear Night*, *Partly Cloudy*, *Partly Night*, *Overcast*, *Fog / Mist*, *Light Drizzle*, *Rain Showers*, *Heavy Rain*, *Sleet*, *Hail*, *Snowfall*, *Blizzard*, *Thunderstorm*, *Windy / Gales*, *Aurora Borealis* — driven directly by Meridian's live weather, AQI, wind gusts, and NOAA Kp aurora), and a live astronomical **Global Day / Night** solar terminator + Current Midnight meridian map — all configurable in **Settings → ASCII** (`[ascii]` in `settings.ini`) and resize-safe across desktop, narrow, and portrait windows.
- **Seasonal New Year Architectural ASCII Tab & Bundled Christmas Theme Pack**
  - Upgrades the seasonal **New Year** countdown tab (`1 Dec – 7 Jan`) with the same sleek typographic ASCII numerals, interactive hover wake, **ASCII sharks & schooling fish ocean simulation** (ported from `stackedlol/ascii-sharks`, MIT), explicit **LOCAL** (system time) vs. **UTC** (live DST-aware time of whichever country is selected on the map) toggle, crisp `5×9` LED + pixel-art live clock, 48-segment year progress bar, astronomical Day/Night solar terminator + Current Midnight meridian map, and an overhauled full-screen **Expanded Global Map** (`Esc` collapses) featuring a responsive 2-row narrow/square dock, `CITY TIME` readout, collision-guarded UTC ruler, Day/Night/Midnight legend, and 11 remade `192×60` 255-color RLE LED landmark artworks plus Jan 1 fireworks.
  - Bundles the **Christmas · Winter Nocturne** seasonal theme pack (`1 Nov – 10 Jan`) directly inside `Meridian-Setup-3.0.5.3.exe` and the portable ZIP — featuring 12 Advent starlight nights, progressive alpine village decorations, 3-layer parallax snowfall, aurora borealis, and a 14-zone **Santa World Tracker** map (selectable in Setup's *Make it yours* page or via `/NoChristmas`).
- **16 Curated Color Palettes & 6 Minimalist Clock Fonts (`Settings → Themes`)**
  - Adds a live **Liquid Glass visual swatch gallery** inside **Settings → Themes** alongside all 11 classic sky themes (`27` built-in themes total), introducing **16 brand-new smooth 3-stop color palettes** with contrast-tuned typography colors: **7 Light & Glass** (*Serene Mist*, *Mint Breeze*, *Arctic Bloom*, *Aurora Blend*, *Matcha Latte*, *Rose Gold*, *Ivory Taupe*) and **9 Dark & Vivid** (*Aurora Night*, *Peacock*, *Forest Glow*, *Abyss*, *Midnight Bloom*, *Afterglow*, *Neon Tokyo*, *Cherry Cola*, *Steel Slate*).
  - Adds a **Clock Font** switcher (`Sora`, `Outfit`, `Plus Jakarta Sans`, `Space Grotesk`, `Instrument Serif`, and `DM Mono`) with instant live preview, plus an exclusive modern minimalist Japanese-inspired display typeface (**Viaoda Libre**, SIL OFL 1.1) activated automatically for **Neon Tokyo**.
- **Flat Liquid Glass Live Timer Widget & Quiet Weather Card**
  - Whenever you start a countdown timer, run the stopwatch, or arm an alarm, a flat hairline-bordered **Liquid Glass** info card automatically appears on both the **Sky** and **Quiet** faces — showing strictly whichever item(s) are active (`1`, `2`, or all `3` side-by-side) with live remaining/elapsed time, progress rings, hover sheen, and tactile click ripples without navigating away, paired right next to a minimalist **clock icon button** that rises the bottom menu selector and physically glides across to the Timer tab. Completely hidden when nothing is set.
  - **Quiet** also adds a matching Focus-style flat **Liquid Glass Weather & AQI card** centered cleanly beneath the date with volume-preserving jiggle physics, hover sheen, and click ripples.
- **Setup `Place & alerts` Onboarding + Instant Preloaded Weather**
  - Adds a dedicated opt-in **Place & alerts** wizard step right inside `Meridian-Setup-3.0.5.3.exe`: find your place via opt-in Windows GPS/Wi-Fi (or IP lookup) and preload local weather & air quality into cache during install so Meridian opens directly onto live weather with zero first-run setup; opt in to the **Earthquake alert service** (radius + WEA siren); and opt in to **Named tropical storm tracking** with your chosen radius (`300–4000 km`).
- **Away Idle Action: Sleep (Default) or Graceful Shut Down**
  - Both Setup's **While you're away** page and **Settings → Away** now let you choose either **Sleep** (default) or a graceful **Shut down** (Windows still prompts for unsaved work) when nobody returns after the idle timer expires, alongside `/Shutdown` and `/PowerAction=sleep|shutdown` silent installer switches.
- **Authentic Earthquake Emergency Alert Sound (CC0 Public Domain WEA)**
  - Replaces the melodic ringtone alarm with a real Cell Broadcast / Wireless Emergency Alert (ShakeAlert / WEA / EU-Alert) attention tone (FCC 47 CFR § 10.520 dual-tone 853 Hz + 960 Hz cadence), decoded in-memory from embedded M4A via Windows Media Foundation with an exact dual-tone synthesizer fallback and bundled CC0 license (`licenses/QuakeAlert-CC0.txt`).
- **Engineering-Review Installer ACID, Crash Recovery & Migration Hardening**
  - Distinguishes registry read errors from missing keys during recovery (never rolling back a committed install on transient access denial); writes empty V2 manifests before removing `uninstall.exe` so locked-file retries never fall back to legacy ownership; persists crash-durable `.meridian-reg-undo` snapshots before direct fallback registry writes; and resumes interrupted folder moves across retries.
  - Automatically migrates V1-manifest `Meridian.scr` copies during upgrades without touching third-party savers; uses compact `.m-s-`/`.m-b-` staging/backup prefixes with accurate per-selection path preflight for 140+ character install paths; verifies settings and `Uninstall` key deletion accurately before reporting success; matches screen savers strictly by resolved path; and never deletes user-created `.old`/`.new` files.
- **Scrollable Setup Error UI, Unobstructed Seismic Alerts, Smooth Windowing, Date-Line & WAQI Hardening**
  - Setup's Error page renders a full wrapped scrollable details box (mouse wheel, keyboard, and draggable scrollbar) above always-visible recovery advice; real urgent earthquakes render and remain dismissible directly on top of the Help overlay; windowed dragging and resizing glide natively without VSync stalls or CPU bitmap rebuilds (`WM_ENTERSIZEMOVE`/`WM_EXITSIZEMOVE`) while automatically healing oversized non-maximized window bounds; minimizing Meridian cleanly releases `Keep the screen awake` so the Windows screen saver activates reliably; `wttr.in` disambiguates Pacific date-line offsets (such as Samoa UTC+13); WAQI checks `time.iso`/`time.s` without fabricating fresh timestamps on undated readings; and background earthquake/space-weather pollers hold shared state safely across detached teardown.

## Core Features from 3.0.0 "Aurora"

- **Museum-Grade Aurora Borealis & Live NOAA Space Weather**
  - Three depth-layered 3D perspective serpentine aurora curtains rendered with vertical magnetic-field ray striations (oxygen-emerald lower rims, seafoam-teal shafts, violet-amethyst crowns, and rose-magenta nitrogen fold fringes).
  - Live non-blocking **NOAA SWPC Planetary Kp-Index** worker automatically triggers real aurora at night during geomagnetic storms, displays a live `KP` storm badge on Sky and in **Settings → Quiet**, previews via the **`AURORA`** chip, and joins **Focus Studio** as its 15th studio backdrop.
- **Modern 3D Fisheye Crystal Sky Dome**
  - Remade into a convex 3D optical hemisphere with an orthogonal bowed great-circle fisheye grid and foreshortened altitude parallels (`15°–75°`) so the entire 360° horizon stays visible at once — complete horizon-to-horizon Sun & Moon arcs with rise/set rim beacons, below-horizon refraction glows, layered solar corona, cached Fresnel crystal lens sheen, precision zenith reticle, and a clean double-step optical bezel.
- **3D Horological Planetarium Solar System Orrery**
  - Switch seamlessly on **Sky** between the **3D Fisheye Sky Dome** and a 3D perspective-tilted **Heliocentric Solar System Orrery** (`O` key or `SKY | ORRERY` sliding pill) featuring a cached celestial vault, **520-rock Main Asteroid Belt**, icy **Kuiper Belt** dust halo, radiant solar corona, depth-sorted directionally sun-lit 3D spheres for **Mercury through Neptune**, banded **Jupiter with 4 live Galilean moons**, **Saturn's split back/front Cassini-division rings**, and **Earth's tilted orbiting Moon** — also available as a **Solar System** widget (`5`).
- **Photorealistic Volumetric fBm Clouds**
  - Replaces smooth oval puffs with multi-octave domain-warped fractal Brownian motion clouds with Beer-Lambert directional self-shadowing and silver-lining edge scattering — painting wispy cirrus, ragged convective cumulus, and sweeping nocturnal stratocumulus decks across **Quiet**, **Overcast**, and **Focus Studio**.
- **Wet-Horizon Clock Reflections on Quiet**
  - During **Rain**, **Drizzle**, **Storm**, **Sleet**, or **Hail**, rain-slicked water reflections mirror the live Quiet clock digits in soft 34-strip wave-rippled shimmer beneath the date line (toggleable anytime in **Settings → Quiet**).
- **Sculpted Volumetric Clouds, Cinematic Atmospheric Fog & Four New Artistic Weather Effects**
  - **Remade Volumetric Clouds** — Three sky-altitude archetypes painted with smooth directional elliptical gradients (zero polka-dot artifacts): sweeping feathered **cirrus wisps**, asymmetric cauliflower **cumulus towers**, and dramatic **stratocumulus decks** sorted cleanly back-to-front across all 11 built-in themes.
  - **Remade Cinematic Atmospheric Fog** — Four-tone layered valley mist with diffused upper-sky glow, sculpted rolling mist banks, counter-drifting thermal depth strata, slow curling gossamer mist tendrils, and floating dew-light micro-motes.
  - **Drizzle, Sleet, Hail & Gale** — Auto-trigger from live WMO weather codes & gusts, fall cleanly behind the Sky map (precipitation), preview in **Settings → Quiet**, and join **Focus Studio**'s Ambience Orb (now **15 studio backdrops**, including **Aurora**, **Midnight**, and **Stars**).
  - **Galaxy Theme & Artistic Midnight Theme** — The deep-space cosmos theme (Milky Way, emission nebulae, Andromeda, ringed Saturn, meteors, comet & `U`-key UFO visitor) is named **Galaxy**, paired with the handcrafted Prussian-velvet & moonlit champagne-gold **Midnight** theme.
- **Liquid Glass Tactile UI Everywhere, Artistic Blizzard & Deep-Space Cosmos**
  - Every button across **Timer**, **Focus Studio**, the **bottom navigation dock**, rotating panel arrows, Month Calendar arrows, and **Settings** (including liquid-droplet gliding toggles and frosted `−`/`+` steppers) responds with spring-eased hover bloom, cursor-tracking specular glass sheen, tactile press-and-hold squish, elastic liquid-jelly rebound, and expanding caustic click ripples — plus **gliding active pills** across segmented rows and touch-reactive Focus Studio cards & Sky AQI badge.
  - **Artistic Blizzard / Harsh Snowstorm** — four organic blowing-snow variants across three parallax depths, billowing whiteout squall curtains, curling frosted spindrift wind ribbons, racing ground snowdrifts, and fast foreground wisps.
  - **Remade Deep-Space Cosmos (`Galaxy` & Focus `STARS`)** — sculpted Milky Way with Great Dark Rift, organic multi-cloud emission nebulae, ~1,400 spectral O–M stars with 4-point diffraction starbursts, Pleiades cluster, feathered spiral Andromeda + companion dwarf galaxy, tilted banded Saturn with Cassini Division & moons, crescent ice-giant, 44 living jewel stars, and weather-immune dual meteor streams & comets in Focus `STARS`.
  - Runs at full display refresh rate during interaction and settles completely back to **1 FPS idle** with zero background CPU/GPU cost.

- **Seven Distinct Faces (`1`–`7`)**
  - **Sky (`1`)** — Big display clock, live astronomical sky dome **or** 3D Solar System Orrery (`O`), rotating Today / Events / Holidays / World Clocks panel, live weather & AQI badge, and NOAA geomagnetic storm indicator.
  - **Quiet (`2`)** — Minimalist full-screen typography with live weather & aurora drawn artistically behind the clock (aurora, photorealistic volumetric fBm clouds, cinematic fog, wind, gale, drizzle, rain, sleet, hail, snowfall, blizzard, thunder, tornado, sun flare, named tropical storm watch, and wet-horizon clock reflections).
  - **Timer (`3`)** — Clean countdown timer, stopwatch with laps, and desk alarm.
  - **Almanac (`4`)** — Detailed Sun & Moon telemetry, exact morning & evening **Golden Hour** and **Blue Hour** spans, planetary visibility, and 7-day forecast.
  - **World (`5`)** — High-detail 1:50m Natural Earth topographic orbital monitor with individually toggleable satellites (ISS, Tiangong, Hubble, NOAA-20, Terra), crew count & next pass, storms, seismic rings, NOAA OVATION aurora, sunrise greetings, polar caps, tides, migrations, and breathing ring in **Settings → World** (all 15 widgets remain available on Sky's rotating panel).
  - **Focus Studio (`6`)** — Dedicated lo-fi focus sanctuary with its own independent Pomodoro timer (`25m` default), smaller live clock & weather corner cards, frosted focus medallion with breathing halo, and a **collapsible floating Ambience & Theme orb** (`Off · Live · Drizzle · Rain · Storm · Hail · Sleet · Snow · Blizzard · Gale · Clouds · Fog · Midnight · Stars · Aurora`) that expands smoothly on hover.
  - **ASCII (`7`)** — Year-round architectural Obsidian & Gold typographic ASCII live clock with cursor-reactive RGB chromatic hover wake, 5 digit transitions (including `Sonnet`), 4 typefaces (including `Vector SDF`), optional ASCII sharks backdrop, `Debloat` toggle, 11-country LED landmark World Clock with switchable no-seconds `Digital`/`Analog` pixel faces (full artwork on local TZ), 16-condition cursor-reactive live ASCII Weather & AQI card, and live Global Day/Night solar terminator map — customizable in **Settings → ASCII**.

![Meridian Quiet Aurora Borealis](docs/screenshots/aurora-quiet.png)
![Meridian 3D Solar System Orrery](docs/screenshots/orrery-sky.png)
![Meridian Focus Studio Volumetric Clouds](docs/screenshots/focus-clouds.png)
![Meridian Focus Studio Orb Expanded](docs/screenshots/focus-menu.png)

- **42-Constellation Artistic Sky Atlas, Layered Snowfall & Shooting-Star Physics**
  - Natural compass Sky Map orientation (`N` up, `E` right, `S` down, `W` left), true dark cosmic Midnight/Galaxy/Night/Ember dome palettes, and **42 accurate J2000 constellations** across both hemispheres with real spectral star colors, trimmed filigree lines, and diamond glints — appearing strictly at night by default (even on dark themes), with an optional daytime toggle in **Settings → Sky Map**.
  - Calm three-depth snowfall behind both the Quiet and Sky faces (plus a `SNOW` preview chip in **Settings → Quiet**).
  - Galaxy meteors ignite from a pinpoint, flare with warm-to-white color temperature and shedding sparks, and stream in a weekly alternating 6-week directional loop.
- **Daylight Saving Time (DST Zones Only)**
  - Automatic 2 AM DST transitions, per-hour DST-accurate forecasts, subtle `DST` header tag only when DST is active, 48-hour clock-change Today notices, and Windows Dynamic DST across World Clock cities — leaving non-DST zones completely untouched.
- **Resilient Weather & Multi-Source Air Quality**
  - **8 weather providers** tried in fallback order: **Open-Meteo**, **MET Norway**, **wttr.in**, **7Timer**, **Bright Sky (DWD)**, **NWS / NOAA**, plus optional free-key **WeatherAPI.com** and **OpenWeatherMap** in **Settings → Weather**.
  - Independent **4-tier Air Quality pipeline** (**Open-Meteo Air Quality → WeatherAPI.com → OpenWeatherMap → WAQI nearby station**) with a color-coded air-waves emblem badge on Sky and Focus.
  - Hardened WinHTTP networking with generous timeouts, forecast/AQI staggering, and automatic TLS 1.2 + HTTP/1.1 fallback recovery.
- **Eleven Built-In Themes + Custom Theme Packs**
  - `Auto`, `Day`, `Sunlit`, `Sunlit II`, `Dawn`, `Sunset`, `Dusk`, `Night`, `Midnight`, `Galaxy`, and `Ember` (plus optional red-night bedtime mode and drop-in JSON/art Theme Packs in `themes/`).
- **Screen Saver Mode & Privacy-First Defaults**
  - Includes `Install-ScreenSaver.bat` / `Remove-ScreenSaver.bat` and a full standalone Windows installer (`Meridian-Setup-3.0.5.4.exe`).
  - Defaults cleanly to the Prime Meridian (Greenwich) with Celsius & km/h units. Earthquake Alerts and System GPS are strictly opt-in (off by default). Optional API keys are stored in `settings.ini` and sent over HTTPS to their respective providers. MET Norway and NWS receive the optional contact.

---

## Download & Install (Windows)

Grab the latest binaries from the [**Releases**](../../releases) page:

| File | Description |
| :--- | :--- |
| **`Meridian-Setup-3.0.5.4.exe`** | Recommended Windows installer with Liquid Glass UI, Start Menu shortcut, Away Sleep/Shut down, Place & alerts onboarding with preloaded weather, and transactional rollback-safe upgrades. |
| **`Meridian-3.0.5.4.zip`** | Portable ZIP — unzip anywhere and run `Meridian.exe`. |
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
| `Space` / `R` | Start/pause or reset on Timer & Focus |
| `,` | Open Settings |
| `F1` or `?` | Show all shortcuts |
| `Esc` | Close overlay, dismiss alert, or exit fullscreen |

---

## Building from Source

Meridian compiles to a static, dependency-free 64-bit Windows executable with **MinGW-w64** (`g++` C++17) and **Python 3** (for packing the setup wizard).

### Windows (MSYS2 MINGW64 or w64devkit)
```bat
:: Build Meridian.exe (release)
set MERIDIAN_WERROR=1
build.bat

:: Build Meridian-Setup-3.0.5.4.exe (installer)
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

Pushing this repository to GitHub automatically runs [`.github/workflows/build.yml`](.github/workflows/build.yml):
1. **`portable-tests`** — Runs all 21 C++ unit tests on Ubuntu with AddressSanitizer and UndefinedBehaviorSanitizer.
2. **`cross-build`** — Cross-compiles release `Meridian.exe`, dev `Meridian-dev.exe`, and `Meridian-Setup-3.0.5.4.exe` with `-Werror` and verifies no dev flags leak into the release binary.
3. **`windows-build`** — Compiles natively on `windows-latest` with MSYS2 MinGW-w64 (`build.bat` & `setup\build-setup.bat`) and runs the Windows integration test suite.
4. **`wine-smoke`** — Renders every face, theme, and Settings tab off-screen under Wine.

---

## Licenses & Credits

- Bundled open-source fonts (`Sora`, `Outfit`, `Plus Jakarta Sans`, `Space Grotesk`, `Viaoda Libre`, `Instrument Serif`, `DM Mono`) are licensed under the SIL Open Font License 1.1, and the embedded Wireless Emergency Alert earthquake tone is dedicated to the public domain under CC0 1.0 — see [`licenses/`](licenses/).
- Full documentation and complete version history from 1.x through 3.0.5.4 "Atlas" are in [`README.txt`](README.txt).
