# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

Inx Pro is C++ (gnu++2a) Arduino/ESP-IDF firmware for ESP32-S3 e-paper readers: the Seeed reTerminal Sticky, the Xteink X4 Pro, the Murphy M4 and the BOOX/Onyx Picco (all SPI-controller 800x480 panels), plus an experimental port to the LilyGo T5 S3 E-Paper Pro / Pro Lite (raw-parallel ED047TC1, 960x540). It is built with PlatformIO. It started as a fork of CrossPoint but no longer pulls changes from it, so the simulator and some macros still use `CROSSPOINT_*` names.

Hardware access goes through the `freeink-sdk` git submodule. Leave it unmodified (don't hand-edit it). If the folder is empty, run `git submodule update --init --recursive`.

## This fork

This repository (`philodevo/inx-pro`) is a fork of upstream `obijuankenobiii/inx-pro`, kept for the owner's BOOX Picco. Its `main` is upstream's `main` plus a few fork-only commits, and it is the only branch that matters.

- **Automatic sync and releases.** `.github/workflows/sync-release.yml` ("Sync & Release") runs daily, on every push to `main`, and on demand. It merges upstream `main` into `main`. If firmware files changed since the last release, it builds the `picco` env and publishes `picco.bin` and `picco-merged.bin` as the latest GitHub release. Changes that only touch Markdown, `docs/`, `.github/`, `LICENSE` or `test/` don't release. A merge conflict fails the run (the owner gets an email). Resolve it by merging `upstream/main` into `main` by hand and pushing. GitHub's token can't push changes to `.github/workflows/`, so a sync where upstream edited its workflows also fails; use "Sync fork" on GitHub once.
- **Four-part versions.** Releases are tagged `<upstream version>.<build>`, for example `1.3.4.5`. The workflow writes the build number to the gitignored `src/system/ForkBuild.generated.h`. `src/system/ForkVersion.h` turns it into `INX_FULL_VERSION`, which is shown in Device Info and on the Update screen and is compared by `OtaUpdater::isUpdateNewer()` across all four parts. Local builds report build 0. Don't edit `[inx] version` or push version tags by hand: the version line stays identical to upstream's so syncs never conflict, and upstream's tag-driven `release.yml` is left byte-identical and stays idle (tags made by the workflow don't trigger it). To force a release, run the workflow with "force".
- **On-device updates.** `src/network/OtaUpdater.cpp` reads this fork's `releases/latest`, not upstream's, and each device picks its own asset (`picco.bin` here; there is no fallback to another board's image). In-app OTA needs the dual-slot `picco` layout. The BOOX recovery layout has a single app slot, so OTA can't install there.
- **Keep the fork's diff small.** Every line changed in an upstream file can conflict on a future sync. Prefer new files, build-time inputs and small hooks over rewriting shared code.
- **Contributing upstream.** Upstream PRs come from a separate branch based on `upstream/main`, never from `main`, so fork-only commits (updater URL, workflows, versioning) don't leak in. The Picco slider lock went upstream this way (`obijuankenobiii/inx-pro#38`).
- **CI.** Upstream's `ci.yml` only runs on pushes to `master` and on PRs, so it doesn't run on this fork's `main`. The release workflow's `picco` build is the fork's real build check. Still run the checks below locally.

## Commands

```sh
pio run -e sticky                     # default env (default_envs = sticky)
pio run -e x4pro
pio run -e murphy_m4
pio run -e picco                      # BOOX Picco, dual-OTA layout (what the fork releases)
pio run -e picco-recovery             # BOOX Picco, BOOX Tiles recovery layout (single app slot)
pio run -e t5s3
pio run -e sticky -t upload
pio run -e x4pro -t flashall --upload-port /dev/...   # full image: bootloader + partitions + OTA + app
pio run -e x4pro -t upload --upload-port /dev/...     # app only
pio run -e picco -t flashall --upload-port /dev/...   # Picco full image (Inx must be awake: USB is off in deep sleep)
pio device monitor -e sticky
python3 scripts/debugging_monitor.py [port]           # needs pyserial colorama matplotlib

# Native simulators (need SDL2). The SD card is mapped to the folder in CROSSPOINT_SIM_SD.
CROSSPOINT_SIM_SD=./fs_ pio run -e simulator -t run_simulator       # full device UI
CROSSPOINT_SIM_SD=./fs_ pio run -e simulator_web -t run_simulator   # web dashboard only, http://127.0.0.1:8080/
```

Upstream CI (`.github/workflows/ci.yml`) runs these checks. Run them before you consider a change done:

```sh
pio check --fail-on-defect low --fail-on-defect medium --fail-on-defect high   # cppcheck
bin/clang-format-fix          # formats every tracked C/C++ file; -g formats only modified files. CI uses clang-format 21.
pio run
```

PR titles must follow Conventional Commits (`feat:`, `fix:`, `chore:` …). A semantic-PR check enforces this.

Several upstream files aren't clang-format clean, and cppcheck already reports defects in code nobody has touched. `bin/clang-format-fix -g` reformats whole files, so in this fork format only the lines you changed:

```sh
git clang-format --binary "$(which clang-format)" --diff HEAD   # preview; drop --diff to apply
```

### Tests

The only automated test is a standalone hyphenation evaluation. It builds with the host `c++`, not PlatformIO:

```sh
test/run_hyphenation_eval.sh [args]   # compiles into build/hyphenation_eval/ and runs it
```

## Architecture

### Several targets, one codebase

`platformio.ini` puts all shared settings in `[s3_common]`. Each device env overrides only the board, flash size, partition table, `-DFREEINK_DEVICE_STICKY` / `-DFREEINK_DEVICE_X4PRO` / `-DFREEINK_DEVICE_MURPHY_M4` / `-DFREEINK_DEVICE_PICCO` / `-DFREEINK_DEVICE_LILYGO`, USB/serial setup, and a few extra libraries:
- **HAL selection:** `lib/hal_sticky`, `lib/hal_x4pro`, `lib/hal_murphy_m4`, `lib/hal_picco` and `lib/hal_t5s3` export the same `HalDisplay.h` / `HalGPIO.h` interface. Each env uses `lib_ignore` to hide the others, so only one is ever visible. A new HAL must be added to every other env's `lib_ignore`. `lib/hal_ssd1677_window` is a shared windowed-greyscale helper, not a HAL.
- **Per-device sources:** `src/system/TouchOrientation{Sticky,X4Pro,Picco,T5S3}.cpp` are excluded in common and re-added per env (Murphy M4 reuses the X4 Pro one). Every board except the Sticky also excludes `VoiceNoteActivity.cpp` because it has no microphone. The per-device image tone tables live in each HAL's `ImageToneMap.cpp`.
- **Device code in shared files:** use the device macros, the `FREEINK_CAP_*` capability macros from freeink-sdk's `BoardConfig.h`, or app-level feature flags set in the env's `build_flags`, such as `INX_HAS_FRONTLIGHT`. Prefer a feature flag over `FREEINK_DEVICE_X4PRO` when the code is about a feature rather than the X4 Pro's panel. The `FREEINK_DEVICE_X4PRO ? 20 : 15`-style layout offsets are X4 Pro bezel-specific. Sticky-only peripherals are the mic, IMU, and temp/humidity sensor. X4 Pro-only peripherals are the frontlight and its SDMMC SD card. The X4 Pro uses 1-bit SDMMC, not SPI, so it needs `USE_BLOCK_DEVICE_INTERFACE`.
- **Serial:** log through the `INX_SERIAL` macro, not hard-coded `Serial`/`Serial0`. Read the USB comments in `platformio.ini` before changing `ARDUINO_USB_*`. Some settings there were tried and reverted because they made the X4 Pro unflashable or broke the Sticky mic.
- **Flash size:** the X4 Pro, T5 S3 and `picco` app partitions are 7.87 MB (Picco builds are about 5.0 MB). Watch binary growth.
- **T5 S3 display:** freeink-sdk's `LgfxEpdDriver` wraps LovyanGFX from M5GFX. M5GFX bundles miniz deflate symbols that clash with `lib/miniz`, so `scripts/m5gfx_miniz_prefix.py` renames them for M5GFX sources only. Grey levels are an overlay on the last black-and-white push, which is why the T5 tone codes differ from the other boards (see `lib/hal_t5s3/ImageToneMap.cpp`).
- **Panel size:** `HalDisplay::DISPLAY_WIDTH` / `DISPLAY_HEIGHT` are the SDK's legacy 800x480 constants. Use `renderer.getPanelWidth()` / `getPanelHeight()` or the display's runtime getters instead.
- **Simulator:** `src/simulator/` holds the shims for the native envs (`-DSIMULATOR`, `SimulatorCompat.h`). The `simulator_web` env compiles only an explicit allow-list of sources.

### BOOX / Onyx Picco

- **Hardware:** ESP32-S3R8 with 16 MB flash and 8 MB PSRAM in DIO mode (`dio_opi`). SSD1677/SSD2677 800x480 panel used in portrait, TMA525C touch at I2C 0x24, two-channel I2C warm/cool frontlight, IMU (flick page turns), RTC, ADC battery with an SGM41562 charger, and a 4-bit SDMMC card (`USE_BLOCK_DEVICE_INTERFACE`). Buttons: power/wake GPIO2 (active low), Up GPIO21, Down GPIO9. Side slide switch on GPIO6: LOW (slider down) reads as "on". Pins come from `BoardConfig::ACTIVE`, recovered from the retail firmware.
- **Two layouts:** `picco` (`partitions_picco.csv`) has two 7.87 MB OTA slots, so in-app updates work. `picco-recovery` (`partitions_picco_recovery.csv`) matches the BOOX Tiles web flasher: a factory `safeboot` slot, one app slot at `0xE0000`, and `-DINX_PICCO_RECOVERY_LAYOUT=1`. Its merged image leaves `safeboot` empty, so a BOOX "Full flash" with it can remove the BOOX Recovery screen. The owner's device is on `picco`. The BOOX Tiles page (Full flash with `picco-merged.bin`) still works as a USB flasher while Inx is awake.
- **Display:** `lib/hal_picco/PiccoDisplay` drives FreeInkDisplay directly with its own SSD2677 driver copy, LUTs and windowed greyscale; it doesn't share the Sticky's refresh policy. `serviceIdle()` (main loop) powers the panel off after 1.5 s idle. Panel operations go through `PanelOp`, a non-blocking handshake that stops the power-off from landing in the middle of a refresh issued by an activity's own render task. Keep new panel operations inside a `PanelOp`. `displayWindow()` is not a real window here: the driver has none, so it refreshes the whole panel from the write buffer, which after a sleep image still holds the previous page. To add something to an image, use `GfxRenderer::setFrameStamp()`.
- **Deep sleep:** the I2C peripherals have no rail of their own and keep running through deep sleep unless told otherwise. `DeviceRuntime::startDeepSleep()` puts the frontlight driver in standby (without saving the light state), and `HalGPIO::sleepI2cPeripherals()` confirms the frontlight standby, resets and re-inits the TMA525C before its sleep command, and soft-resets then powers down the IMU, before the rails drop. The panel is hardware-reset before its deep-sleep command. The resets exist because standby drain came back days after a power cut. Add any new always-powered peripheral there. `src/system/PowerLog.cpp` (fork-only) appends a `BOOT` and a `SLEEP` line with battery voltage, wake source and sleep-relevant state to `/.system/power-log.txt`, for diagnosing standby drain; `prep=` on a `BOOT` line holds the previous sleep's `HalGPIO::SLEEP_PREP_*` bits.
- **Slide switch:** the "Toggle" setting (`SystemSetting::piccoToggleMode`) chooses Light, Power, Dark mode, Flick to turn, or Light + Lock (`PICCO_TOGGLE_LOCK`). The handlers live in `lib/DeviceRuntime/DeviceRuntime.cpp`. Light + Lock is the frontlight switch while awake. When the device sleeps with the slider down, `HalGPIO::startSliderLockDeepSleep()` disarms the power button, the sleep screen shows an unlock hint, and the slider is watched instead: ext0 on GPIO6 while locked, or one ext1 any-low source on power plus slider while unlocked. A slider-only wake is finished by `DeviceRuntime::earlyBoot()` → `HalGPIO::handleSliderLockWake()`, the first call in `setup()`. It repeats the full sleep preparation (`sleepI2cPeripherals()` and the rails), re-arms the wake source and sleeps again before the display, SD or frontlight start, using an `RTC_DATA_ATTR` marker. Don't skip that preparation: the owner's power log showed 1-2 % drain per hour after every slider-only wake without it, and under 0.5 % otherwise. A power press during it boots normally. Never refresh the display there. The BOOX Recovery screen (Power + Up) needs a power-button wake, so it only works with the slider up.
- **Button control (fork-only):** `-DINX_BUTTON_SELECT=1` (both Picco envs) makes a short power press act as `Button::Confirm` when "Power Button" is `PAGE_REFRESH`, which the Picco labels "Select"; it no longer refreshes, in menus or as the reader's default power action. Holding Up injects Back (`injectHeldUpBack()` in `main.cpp`) outside books. Screens that only understand taps register their rows in `src/system/ButtonFocus.*` while drawing; `UiPage::focusInput()` moves the highlight and replays a tap on select. On Home and Library select opens the navigation menu. It was added when a strip of the owner's touch panel stopped responding, so give new list screens rows too.
- **Touch diagnostics (fork-only):** a horizontal strip of the owner's panel went dead in December 2026 and came back by itself; the cause is unknown. `HalGPIO` counts touches per 1/20th of the screen height, and the power log records them on `TOUCH` lines (`start` at boot, `strips=` top to bottom at sleep). Log counts only, never positions or order: those could reveal text typed on the on-screen keyboard. Settings → Actions → Recalibrate touch (`TouchCheckActivity`) resets and re-inits the TMA525C with the glass clear, then shows which strips respond; closing it when nothing responded restarts the device. Don't send the controller suspend/baseline/resume (0x03, 0x29, 0x04) or IDAC calibration (0x28) commands: the first three left touch dead until the next wake (1.3.4.15), and 0x28 may persist.
- **AirDrop (experimental, fork-only):** `picco` builds `-DINX_HAS_AIRDROP=1`, which adds Device → File Transfer → AirDrop (`src/activity/network/AirDropActivity.cpp`). The receiver is vendored in `vendor/esp32drop` (ESP32Drop via the CrossPoint Reader port, switched to the framework's mbedTLS) and linked only through the `picco` env's `lib_deps`. It takes over the radio, so Wi-Fi and Bluetooth stop while it runs. Files go to `/AirDrop` or to a folder picked on the waiting screen (stored in `/.system/airdrop-folder.txt`). Host tests: `python3 test/airdrop/run.py`. See `docs/airdrop.md`.
- **Page-turn buttons:** "Reverse page buttons" is the existing `SystemSetting::sideButtonLayout`. TXT/XTC/PDF/image readers and library paging use it through `Button::PageBack` / `PageForward`. The EPUB reader's `ReaderButtonBindings` swaps its previous-side and next-side action slots to match, and `ButtonMappingActivity` labels each row with the physical button it currently controls.

### Build-time code generation

`scripts/build_html.py` is a `pre:` script. It minifies `src/network/html/*.html` and embeds `data/js/*.js` into PROGMEM headers named `*.generated.h`. These headers are gitignored. Edit the source HTML/JS files, never the generated headers. `scripts/build_factory.py` writes `.pio/build/<env>/firmware.factory.bin`.

Other generators:
- `scripts/generate_hyphenation_trie.py` produces `lib/Epub/Epub/hyphenation/generated/hyph-*.trie.h`. The format is described in `docs/hyphenation-trie-format.md`.
- `fontcon/fontconvert.py` and `scripts/regenerate_bundled_fonts.py` generate the bundled fonts.

### Activities (UI)

Every screen subclasses `Activity` (`src/activity/Activity.h`) and implements `onEnter`, `loop`, and `onExit`. `ActivityWithSubactivity` hosts nested screens. `src/main.cpp` owns the global `GfxRenderer`, `MappedInputManager`, and a single `currentActivity`. Navigation happens through `onGoTo*` / `open*` callback functions that call `switchTo<T>(...)`.

`switchTo` **defers** the switch when it is called from inside an activity's `loop()`. It stores the arguments and runs the switch at the end of `main.cpp`'s `loop()`, so the caller is never deleted while its own code is still running. New navigation should go through `switchTo` and must not delete activities directly.

Activities are grouped by role:
- `page/`: home, library, settings, and stats tabs.
- `reader/`: EPUB, TXT, XTC, PDF, and image readers. The EPUB reader is split into many `*Ui` / feature files under `reader/Epub/`.
- `settings/`, `network/`, `system/`: boot and sleep screens are in `system/`.

### Libraries (`lib/`)

- `Epub`: EPUB support. The OPF, NCX/NAV, and CSS parsers use the vendored `expat`. `ChapterHtmlSlimParser` lays out HTML into `Page`s. Each spine item becomes a `Section` that is cached to SD.
- Other formats: `Txt`, `Xtc`, `Pdf`, `Mobi`.
- Rendering: `GfxRenderer` and `EpdFont`.
- Image decoding: JPEG/PNG to BMP converters, `picojpeg`, `toojpeg`, and stb.
- Archives: `ZipFile`, `miniz`, `uzlib`, `InflateReader`.
- `Serialization`: binary cache files.
- `KOReaderSync`, `OpdsParser`, and `lua` (plugins).

### State and SD-card cache

`src/state/` holds the persisted settings and per-book data: `SystemSetting`, `ReaderSetting`, `BookProgress`, `Statistics`, and `RecentBooks`.

Firmware caches heavy work on the SD card instead of in RAM:
- `/.metadata/`: EPUB metadata, layout sections, progress, and annotations.
- `/.metadata/xtc/`: XTC data.
- `/.system/cache/`: display and image cache.
- `/.system/`: settings.

Large buffers go in the 8 MB octal PSRAM (see `PsramAllocator.h`; framebuffers use `FREEINK_FB_PSRAM`). SD access from multiple tasks is guarded by `util/SdIoMutex`.

If you change a cached binary format, check the documented layouts and version numbers in `docs/file-formats.md` (for example `book.bin` v3), and bump the version so stale caches are rebuilt.

### Web server

`src/network/LocalServer.cpp` serves the file manager and settings UI. `docs/webserver-endpoints.md` documents the endpoints.

## Conventions

- Formatting follows `.clang-format`. Files start with a Doxygen `@file` / `@brief` banner (`scripts/add_doxygen_file_banners.py`), and comments are mostly Doxygen style.
- The version string lives in `[inx] version` in `platformio.ini` and reaches the code as `INX_VERSION`. In this fork, show or compare `INX_FULL_VERSION` (`src/system/ForkVersion.h`), which adds the release build number. Leave the `[inx] version` line to upstream (see "This fork").
