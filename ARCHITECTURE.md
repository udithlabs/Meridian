# Meridian Architecture Index

## 1. Overview & Tech Stack
- **App:** Meridian `3.0.5.6` "Perihelion" (Sonnet Edition) — native Windows always-on sky clock, screensaver (`.scr`), and single-file setup installer.
- **Core Stack:** C++17, Win32, Direct2D, DirectWrite, WIC, OpenGL 3.3 / GLSL (System32-strict `opengl32.dll` load for Incense Focus), WinHTTP, Windows Media Foundation (System32-strict load), `winmm` (`waveOut`), `ktmw32` (installer). Non-KnownDLL system imports (`d2d1`, `dwmapi`, `DWrite`, `ktmw32`, `WINHTTP`, `WINMM`) are delay-loaded via `src/delay/*.def` + `src/dll_guard.h`.
- **Language Policy:** Not restricted to C++17 — other languages (e.g., Rust, Zig, C, GLSL/HLSL, Python, Go, JS/TS) are explicitly permitted whenever more efficient, safer, or cleaner for a module, tool, asset pipeline, or new feature, while preserving Meridian's zero-bundled-DLL standalone Windows delivery (e.g., via static libraries / C-ABI FFI, compiled shaders, or build-time generation).
- **Toolchain:** MinGW-w64 `g++ 13.2.0` (`-std=c++17 -O2 -static -mwindows`, 0 bundled DLLs), `windres`, `dlltool`, and Python `3.13.7` (installer packing & offline theme generators).

## 2. Commands & Config Paths
- **App Release Build:** `cmd /c "set MERIDIAN_WERROR=1 && build.bat"` (POSIX cross-build: `./build.sh`). Output: `Meridian.exe`.
- **Dev Build & Headless Shot/Bench:** `set MERIDIAN_DEV=1` then `build.bat` -> `build-dev/Meridian-dev.exe --shot out.png --size 1920x1080 --tz +5:30 --time "2026-12-13 15:35:00" --pack newyear` (or `--bench`). Never ship `build-dev/`.
- **Installer Build:** `cmd /c "setup\build-setup.bat"` (runs `setup/pack.py`, packs 44 files -> `setup/Meridian-Setup-3.0.5.6.exe`; POSIX: `setup/build.sh`).
- **Tests & Audits:** Portable unit suite (21 tests, Linux/macOS & Windows MinGW): `bash tests/run_all.sh`. Windows audit suite (12 groups): compile & run `tests/audit_300_test.cpp` with `build/*.o`. Wine smoke: `tests/smoke_wine.sh`.
- **Screensaver Scripts:** `Install-ScreenSaver.bat`, `Remove-ScreenSaver.bat` (installs/removes `Meridian.scr` copy).
- **Key Config/Manifest/Build Paths:** `src/app.h` (version/enums/state), `src/app.rc` & `src/resource.h` (RCDATA/VERSIONINFO), `assets/app.manifest`, `setup/setup.rc`, `setup/resource.h`, `setup/setup.manifest`, `setup/payload.h`, `build.bat`, `build.sh`, `setup/build-setup.bat`, `setup/pack.py`, `.github/workflows/build.yml`, `themes/{newyear,halloween,_template}/theme.json`.

## 3. Source File Index
- `src/main.cpp` (2654): `WinMain`, WndProc, `onKeyDown`/input, settings hooks, worker threads, dev `runShot`/`--bench`.
- `src/app.h` (707) / `src/app.cpp` (628): `App`, `Settings`, `Face`/`ThemeMode`/`WidgetId` enums, caches, palette selection, timers.
- `src/settings_io.h` (788): `settings.ini` load/save, session recovery, saved-place timezone resolution, unknown-key preservation.
- `src/gfx.h` (256) / `src/gfx.cpp` (1481): Direct2D/DirectWrite/WIC renderer (`gfx::Gfx`, `Palette`, `rasterizeGlyphMask`).
- `src/scene.h` (96) / `src/scene.cpp` (741): Shared scene API + `App::render`, `renderSky`, `renderQuiet`, `renderDock`, `renderOverlays`.
- `src/scene_common.cpp` (1997): Shared UI (`drawButton`, `drawSlidingButtons`, `drawDome`, `drawOrrery`, `drawLiveTimerWidget`, weather/today blocks).
- `src/scene_quiet.cpp` (3118): Quiet/Sky weather fx (`drawQuietFx`, `drawSunFlare`, `drawSkyRain`, `drawFocusBackdrop`, wet reflection).
- `src/scene_ascii_engine.h` (2230): Shared typographic ASCII clock (`TypoAsciiEngine`, 4 transitions, RGB hover wake), `MiniAsciiClock`, `drawCompactPixelClock`, `drawPixelAnalogClock`, solar Day/Night terminator, and 16-mode WMO-mapped reactive `AsciiWeatherWidget`.
- `src/scene_ascii.cpp` (608): Built-in year-round `FACE_ASCII` tab (`App::renderAscii`, `asciiRelease`, 11-country LED landmark World Clock + compact pixel time + live weather + static solar map).
- `src/scene_dotmatrix.cpp` (1197): Seasonal New Year architectural ASCII tab, Expanded Global Map, and single-TU 11-country LED landmark renderer (`drawDotMatrixNewYear`, `drawAsciiWorldLandmark`, `landmarkCountry*`).
- `src/scene_dotmatrix_art.h` (316) / `src/scene_dotmatrix_art_data.h` (4334, generated): 144x64 LED world map & 11-country 192x60 255-color RLE landmark art + live water shimmer/stars/fireworks (`dm_art::COUNTRIES`, `renderLandmarkDotMatrix`).
- `src/scene_dotmatrix_ocean.h` (1763): Native ASCII sharks & schooling fish ocean (`dm_ocean::OceanBackdrop::stepAndRender`).
- `src/scene_settings.cpp` (2825): Immediate-mode 15-tab Settings overlay (`App::renderSettings`, `tabAscii`, `tabFocus`, `tabWorld`, `settingsKey`, About changelog).
- `src/scene_space.cpp` (1127): Midnight/Galaxy deep sky, nebulae, meteors, comet & Sunlit II rays (`drawSpace`, `drawSpaceFront`, `spaceBusyNow`).
- `src/scene_widgets.cpp` (996) / `src/scene_world.h` (720) / `src/world_data.h` (910): 15 Sky-panel widget tiles + built-in `FACE_WORLD` 1:50m topographic world map (`App::renderWorld`, `worldRelease`, J2 satellite propagator, CelesTrak/Crew/NOAA OVATION/USGS/NASA GIBS poller, offline astronomical catalogs).
- `src/scene_faces.cpp` (859) / `src/scene_focus_incense.h` (680): Timer, Focus (Studio + Incense GPU smoke) & Almanac faces (`App::renderTimer`, `renderFocus`, `renderFocusIncense`, `renderAlmanac`).
- `src/scene_theme.cpp` (782): External theme-pack layer & extra-tab renderer (`drawThemeBackdrop`, `drawThemeFace`).
- `src/scene_events.cpp` (565): Dome sky-event visuals (meteors, conjunctions, eclipses), chips & hover card.
- `src/scene_panel.cpp` (444): Sky-face rotating panel (Today/Events/Holidays/World/Pinned) & holiday hover card.
- `src/astro.h` (141) / `src/astro.cpp` (999): Portable astronomy (`astro::Geo`, Meeus Sun/Moon, planets, stars, phases, rise/set).
- `src/weather.h` (119) / `src/weather.cpp` (1889): Multi-provider weather/AQI WinHTTP fetcher & parsers (`weather::*`).
- `src/themes.h` (211) / `src/themes.cpp` (950): Theme-pack discovery, JSON loader, image/font asset cache (`themes::Pack`).
- `src/saver.h` (129) / `src/saver.cpp` (885): Screensaver modes (`/s`, `/c`, `/p`), away sleep/shutdown, multi-monitor cover (`saver::*`).
- `src/holidays.h` (99) / `src/holidays.cpp` (628) / `src/holidays_uk.h` (113) / `src/holidays_us.h` (91): SL/UK/US holidays (`holiday::*`).
- `src/locate.h` (53) / `src/locate.cpp` (629) / `src/locate_flow.h` (233): WinRT GPS + IP/Nominatim geolocation & request coordinator (`locate::*`, `locflow::Locator`).
- `src/skyevents.h` (52) / `src/skyevents.cpp` (597): Meteor showers, oppositions, parades, eclipses (`skyev::Event`).
- `src/today.h` (49) / `src/today.cpp` (435): "What's special today" observances & storm lines (`today::TodayItem`).
- `src/moonsprite.h` (24) / `src/moonsprite.cpp` (370): Procedural CPU relief-shaded Moon sprite (`moonsprite::render`).
- `src/storms.h` (48) / `src/storms.cpp` (359): GDACS / NASA EONET tropical cyclone poller & parser (`storms::Data`).
- `src/robust.h` (44) / `src/robust.cpp` (326): Atomic writes, single-instance lock, crash minidumps, monitor restore (`robust::*`).
- `src/expr.h` (64) / `src/expr.cpp` (278): Theme-pack formula compiler/evaluator (`expr::VarTable`, `Program`).
- `src/spacewx.h` (199) / `src/spacewx.cpp` (266): NOAA SWPC planetary Kp aurora poller (`spacewx::Poller`).
- `src/quakes.h` (204) / `src/quakes.cpp` (194): Opt-in USGS GeoJSON quake poller & local Haversine filter (`quakes::Poller`).
- `src/glassfx.h` (440) / `src/dockanim.h` (159) / `src/reveal.h` (62): Button/card spring-ripple physics, dock morph, saver reveal math.
- `src/textedit.h` (259) / `src/textesc.h` (23) / `src/util.h` (249) / `src/minijson.h` (159): UTF-8 field editor, note escaping, INI/time helpers, strict JSON parser.
- `src/daily.h` (51) / `src/clockguard.h` (37) / `src/resource.h` (18) / `src/dll_guard.h` (49) / `src/delay/*.def`: Once-a-day schedule, wall-clock step guard, RCDATA IDs, System32-only DLL search & delay-load notify hook + `.def` tables.
- `setup/setup_main.cpp` (2772): Direct2D installer/uninstaller wizard (`WinMain`, `SetupOperation`, 8 `Page` states).
- `setup/install.h` (194) / `setup/install.cpp` (3950): File install, shortcuts, registry, transactional rollback, silent `/S` (`inst::*`).
- `setup/payload.h` (188) / `setup/inflate.h` (166) / `setup/pathcheck.h` (50) / `setup/resource.h` (13): `MPK1` unpacker, RFC 1951 inflate/CRC32, path check, IDs.
- `setup/minimp3.h` (1874): Vendored CC0 single-header MP3 decoder.
- `setup/pack.py` (80): `payload.bin` + `notes.txt` packer.
- `tests/` (33 code/script files, 12 sample JSONs): `tests/audit_300_test.cpp` (4886, 12 audit groups), 21 unit/regression tests (`tests/run_all.sh`), CLI probes (`*_cli.cpp`), `tests/compare_astro.py`.
- `themes/*/_source/`: Offline art/code generators (`themes/newyear/_source/pack_led_art.cpp`, `README.txt`; `themes/halloween/_source/make_art.py`).

## 4. UI, Artwork & Assets Map
- **Faces (Built-In + Pack Tabs):** Sky (`App::renderSky`, `src/scene.cpp`), Quiet (`App::renderQuiet`, `src/scene.cpp` + `drawQuietFx`, `src/scene_quiet.cpp`), Timer (`App::renderTimer`, `src/scene_faces.cpp`), Almanac (`App::renderAlmanac`, `src/scene_faces.cpp`), World (`App::renderWorld`, `src/scene_world.h` + `src/world_data.h`), Focus (`App::renderFocus`, `src/scene_faces.cpp` + `src/scene_focus_incense.h` + `drawFocusBackdrop`, `src/scene_quiet.cpp`), ASCII (`App::renderAscii`, `src/scene_ascii.cpp` + `src/scene_ascii_engine.h`), Pack Faces (`drawThemeFace`, `src/scene_theme.cpp`; New Year tab & Expanded Global Map in `src/scene_dotmatrix.cpp` + `src/scene_dotmatrix_art.h` + `src/scene_dotmatrix_ocean.h`).
- **Navigation & Overlays:** Floating Dock (`App::renderDock`, `src/scene.cpp` + `src/dockanim.h`), Overlays/Alerts (`App::renderOverlays`, `src/scene.cpp`), Live Timer Mini-Widget (`drawLiveTimerWidget`, `src/scene_common.cpp`), Sky Rotating Panel (`src/scene_panel.cpp`), Tactile Buttons/Cards (`drawButton`/`drawSlidingButtons`, `src/scene_common.cpp` + `src/glassfx.h`), Sky Dome/Orrery/Event Cards (`src/scene_common.cpp`, `src/scene_events.cpp`).
- **15 Settings Tabs (`src/scene_settings.cpp`, `TAB_NAMES` L53):** `WIDGETS`, `ELEMENTS`, `THEMES`, `ROTATION`, `SKY MAP`, `QUIET`, `SKY EVENTS`, `WEATHER`, `PLACE`, `HOLIDAYS`, `AWAY`, `ASCII`, `FOCUS`, `WORLD`, `ABOUT`.
- **Built-In Palettes & Fonts:** 11 classic + 16 curated palettes (`ThemeMode`, `src/app.h` L41-55; palette math in `src/app.cpp` / `src/gfx.cpp`); 6 clock fonts (`ClockFontStyle`, `src/app.h` L57-61 + Neon Tokyo `Viaoda Libre`).
- **Procedural Artwork:** Relief-shaded Moon (`src/moonsprite.cpp`), Midnight/Galaxy deep sky (`src/scene_space.cpp`), Sunlit II rays & Quiet weather (`src/scene_quiet.cpp`), 11-country LED landmarks & 144x64 world map (`src/scene_dotmatrix_art.h`), ASCII sharks ocean (`src/scene_dotmatrix_ocean.h`).
- **Installer UI:** 8 pages (`Welcome`, `Customise`, `Away`, `Prefs`, `Notes`, `Working`, `Done`, `Error`) + Moon progress (`setup/setup_main.cpp`).
- **Static Assets (`assets/`, embedded via `src/app.rc`):** `app.ico`, `app.manifest`, `icon_preview.png`, `quake_alarm.m4a` (WEA alert tone), `world_map_50m.bin` (Natural Earth 1:50m coastlines, lakes, country borders, 6-tier topographic contours), and `assets/fonts/`: `Sora-{ExtraLight,Light,Medium}.ttf`, `InstrumentSerif-{Regular,Italic}.ttf`, `DMMono-{Regular,Medium}.ttf`, `Outfit-ExtraLight.ttf`, `PlusJakartaSans-ExtraLight.ttf`, `SpaceGrotesk-Light.ttf`, `ViaodaLibre-Regular.ttf`.
- **Theme Pack Assets (`themes/`, loaded by `src/themes.cpp`):**
  - `themes/newyear/`: `theme.json` (triggers native `src/scene_dotmatrix.cpp` LED tab).
  - `themes/halloween/`: `theme.json`, `art/{bat,bolt,cat,cloud,eyes,ghost_a,ghost_b,ghost_c,graves,hand,hills_far,hills_near,house,moon,pumpkin_a,pumpkin_b,pumpkin_c,spider,tree_a,tree_b,web,witch}.png`, `fonts/{Creepster-Regular,SpecialElite-Regular}.ttf`.
  - `themes/_template/`: `theme.json` (starter template); `themes/README.txt`.
- **Other Static Paths:** `LICENSE` (GNU GPLv3), `licenses/*.txt` (third-party OFL, MIT, CC0, Public Domain notices).

## 5. State, Settings & Data Flow
- **In-Memory State:** `app::App` & `app::Settings` (`src/app.h`), plus per-scene caches (`DotMatrixState` in `src/scene_dotmatrix.cpp`, `dockanim::State`, `glassfx` maps, `themes::Pack` list).
- **Persisted Storage (`%APPDATA%\Meridian\`):** `settings.ini` (`src/settings_io.h` via `robust::*` atomic writes), cached `forecast.json`, `air.json`, optional `holidays.txt`, logs (`weather.log`, `crash.log`, `crash/`), user theme packs (`%APPDATA%\Meridian\themes\`).
- **External APIs (WinHTTP, background threads):** Weather/AQI (`api.open-meteo.com`, `air-quality-api.open-meteo.com`, `api.met.no`, `wttr.in`, `www.7timer.info`, `api.weather.gov`, `api.weatherapi.com`, `api.openweathermap.org`, `api.waqi.info`); Storms (`www.gdacs.org`, `eonet.gsfc.nasa.gov`); Opt-in Quakes (`earthquake.usgs.gov`, local Haversine filter); Space Weather (`services.swpc.noaa.gov`); Geolocation (WinRT GPS, `nominatim.openstreetmap.org`, `freeipapi.com`).
- **Module Data Flow:**
  1. `src/main.cpp` initializes `robust` + `saver` mode, loads `settings.ini` (`src/settings_io.h`), scans `themes/` (`src/themes.cpp`), and creates the `gfx::Gfx` Direct2D device.
  2. Input (`WndProc`, `onKeyDown`, pointer clicks) mutates `App` state, `App::canvasClickSeq`, `textedit::State`, or fires immediate-mode hit/action callbacks registered last frame.
  3. Background pollers (`weather`, `storms`, `quakes`, `spacewx`, `locflow::Locator`) fetch JSON off-thread, parse with `minijson.h`, and publish snapshots atomically to `App`.
  4. Pure astronomy/calendar modules (`astro`, `skyevents`, `holidays`, `today`, `moonsprite`) compute ephemeris, events, and moon sprites deterministically from `Settings::geo` and clock time.
  5. `App::render` (`src/scene.cpp`) selects palette/backdrop (`scene_space`, `scene_quiet`, `scene_theme`), dispatches active face (`scene_*`), draws dock/overlays/Settings, and presents via `gfx::Gfx`.
  6. `setup/pack.py` bundles `Meridian.exe`, `README.txt`, `LICENSE`, `licenses/`, `themes/` (44 files) + `src/scene_settings.cpp` changelog into `setup/setup.rc` for `setup/setup_main.cpp` + `setup/install.cpp`.

## 6. Bloat Watchlist (>600 Lines)
- `tests/audit_300_test.cpp` (4886): Split 12 audit groups into per-subsystem test TUs linked to a shared harness.
- `src/scene_dotmatrix_art_data.h` (4334, generated): Pre-baked 192x60 RLE LED arrays emitted by `themes/newyear/_source/pack_led_art.cpp` (do not hand-edit).
- `setup/install.cpp` (3950): Separate payload/file transaction IO, shortcut/registry writers, and screensaver/away setup.
- `src/scene_quiet.cpp` (3118): Split clouds/rain/storm effects, focus backdrops, and wet-horizon reflection into separate files.
- `setup/setup_main.cpp` (2772): Split wizard page renderers from `WinMain`/window message plumbing.
- `src/main.cpp` (2654): Extract `--shot`/`--bench` CLI runner, input dispatch, and background worker lifecycle.
- `src/scene_settings.cpp` (2577): Extract per-tab drawers (13 tabs) and release-notes table into dedicated headers/TUs.
- `src/scene_ascii_engine.h` (2230): Split `TypoAsciiEngine`, `AsciiWeatherWidget`, and solar-map helpers into focused headers.
- `src/scene_common.cpp` (1997): Split tactile button/glass primitives, sky dome/orrery, and weather/today blocks.
- `src/weather.cpp` (1889): Split WinHTTP transport from per-provider JSON parsers.
- `setup/minimp3.h` (1874): Vendored CC0 single-header decoder (leave intact; avoid editing).
- `src/scene_dotmatrix_ocean.h` (1763): Split species tables/glyph art from simulation/render loop.
- `src/gfx.cpp` (1481): Split Direct2D device/font resource loading from geometry/text/glyph-mask drawing.
- `src/scene_dotmatrix.cpp` (1197): Separate countdown view from Expanded Global Map & showcase card rendering.
- `src/scene_space.cpp` (1127): Separate Midnight/Galaxy starfield cache from Sunlit II rays and animated sky objects.
- `src/astro.cpp` (999): Split Meeus lunar tables (`astro_moon.cpp`) from solar/planetary/star ephemeris.
- `src/scene_widgets.cpp` (995): Move individual widget tile painters into category files.
- `src/themes.cpp` (950): Separate JSON schema parser (`Loader`) from filesystem watcher & bitmap/font cache.
- `src/saver.cpp` (885): Split `.scr` CLI/preview host from away-timer power management.
- `src/scene_faces.cpp` (854): Split into `scene_timer.cpp`, `scene_focus.cpp`, and `scene_almanac.cpp`.
- `src/settings_io.h` (788): Move implementation into `settings_io.cpp`; split timezone mapping from INI serialization.
- `src/scene_theme.cpp` (782): Split expression frame setup from individual layer-kind renderers.
- `src/scene.cpp` (741): Extract Sky/Quiet face composition from dock & overlay framing.
- `src/app.h` (707) / `src/app.cpp` (628): Split palette tables and `Settings` struct from `App` runtime state.
- `src/locate.cpp` (629): Split WinRT COM geolocation from HTTP/Nominatim/IP fallback parsers.
- `src/holidays.cpp` (628): Extract Sri Lanka calendar tables into `holidays_sl.h` matching UK/US.
- `src/scene_ascii.cpp` (608): Extract individual bottom instrument cards into helper functions if new modules are added.
