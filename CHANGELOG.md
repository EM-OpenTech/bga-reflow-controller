# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

---

## [Unreleased]

### Fixed

* **output:** Closed Core 1 preemption TOCTOU race between `OutputManager::setSsrTop()`/`setSsrBottom()` and `setInhibit()`/`setSimulationMode()` using `SsrCriticalGuard` (`portMUX_TYPE`), and cleared latched SSR states on `setInhibit(true)`.
* **output:** Hardened `OutputSystemConfig::validate()` against out-of-range GPIOs (`< GPIO_NUM_0` / `>= GPIO_NUM_MAX`) and conflicting simultaneous pull-up/pull-down configuration.
* **output:** Added `BuzzerCriticalGuard` synchronization and `esp_timer_start_once()` error handling in `BuzzerPlayer` to prevent race conditions or stuck-ON buzzer states.
* **MAX31856 (`components/sensor`):** Fixed `ESP_LOGE` format-string mismatches in `verifyConfig()` and `uint32_t` format casts in `begin()`.
* **MAX31856 (`components/sensor`):** Added atomic `_config` rollback on SPI/verification failure in `applyConfig()`, prevented faulted ADC samples from polluting `FilterChain` during fault-streak deglitching, and reset `_faultStreak` / `_faultLogged` on POR recovery.
* **Filter (`components/sensor`):** Replaced the `25.0f` fallback in `FilterChain::reset(NaN)` with an uninitialized `reset()`.
* **Lock-Free `SsrModulator` Core-1 Preemption Safety (`components/output/include/output/ssr_modulator.hpp`, `components/output/ssr_modulator.cpp`, `tools/host_test/test_concurrency_tsan.cpp`, `AGENTS.md`)**:
  * **Eliminated Core-1 Preemption Torn Reads:** Converted `_requestedMainsFreqHz`, `_targetPermille`, `_requestedPowerPercent`, and `_state` to `std::atomic` (`acquire`/`release`) and kept internal 64-bit slot timestamps (`_slotDurationUs`, `_lastSlotUs`) and `_accumulator` strictly single-writer owned by `ssr_modulator_task` (Priority 8) vs. `control_task` (Priority 7).
  * **TSan Stress & Architectural Rule:** Added a concurrent `ssrModulatorThread` stress test to `test_concurrency_tsan.cpp` (`0 Data Races`) and documented the mandatory `Intra-Core Preemption Safety` invariant in `AGENTS.md`.

### Changed

* **output:** Renamed `DZC_FULL_SCALE` / `DZC_PHASE_STAGGER_HALF` to `DZC_FULL_SCALE_PERMILLE` / `DZC_PHASE_STAGGER_HALF_PERMILLE` and `setPower(float percent)` to `setPower(float powerPercent)`.
* **output:** Added `freertos` to `REQUIRES` in `components/output/CMakeLists.txt` and unified `std::memory_order_relaxed` stores in `OutputManager`.
* **output:** Extracted `BuzzerPlayer::advanceStepLocked()` to eliminate step-logic duplication between `advanceStep()` and `update()`.
* **Sensor & Filter (`components/sensor`):** Extracted hardware-agnostic type legends (`max31856_types.hpp`, `filter_types.hpp`) with explicit defaults, parameter ranges, and `isValid()` validators.
* **Sensor & Filter (`components/sensor`):** Unified C++ unit naming (`temperatureC`, `rawTemperatureC`, `coldJunctionC`, `*FaultTempC`, `cjOffsetC`, `tcOffsetC`), set `EMA_DEFAULT_ENABLED = false`, and added `FilterChain::applyConfig()`.
* **Sensor (`components/sensor`):** Updated `README.md` with parameter reference, tuning decision matrix, and corrected ESP32-S3-WROOM-1 N16R8 PSRAM pin notes.

* **Removed `sTune` & `PidAutotuner` Pending `pid_engine` Integration (`components/pid`, `components/fsm`, `main`, `components/web`, `tools`, `.gitignore`, `AGENTS.md`, `THIRD-PARTY-NOTICES.md`)**:
  * **Removed `sTune` & `PidAutotuner` Wrapper:** Deleted `pid_autotuner.hpp`, `src/pid_autotuner.cpp`, and `test_autotuner.cpp`; removed `sTune-2.4.0_Library` from `components/pid/CMakeLists.txt`, `run_host_tests.py`, `run_tsan_test.py`, `run_clang_tidy.py`, `AGENTS.md`, and `THIRD-PARTY-NOTICES.md`, and untracked `components/sTune-2.4.0_Library` via `.gitignore`.
  * **FSM & Control Loop Placeholder (`reflow_fsm.hpp/.cpp`, `control_task.cpp`, `control_routes.cpp`, `test_fsm.cpp`):** Kept `ReflowState::AUTOTUNE`, command queue, and WebSocket telemetry contracts intact while disabling autotune execution (`ReflowFSM::startAutotune()` logs and returns `false`; `control_task.cpp` reports inactive autotune telemetry) until the upcoming `pid_engine` autotuner is integrated.

* **Merged `filter` Component into `sensor` & Cleaned Third-Party Notices (`components/sensor`, `main`, `tools`, `THIRD-PARTY-NOTICES.md`)**:
  * **Consolidated Signal Conditioning into `components/sensor`:** Moved `filter_chain.hpp`, `filter_chain.cpp`, and `test_filter.cpp` 1:1 from `components/filter` into `components/sensor`, registered `filter_chain.cpp` in `components/sensor/CMakeLists.txt`, and removed the standalone `filter` component and `REQUIRES` entries across `components/sensor`, `main/CMakeLists.txt`, `run_host_tests.py`, and `run_tsan_test.py`.
  * **Third-Party License Notice Cleanup (`THIRD-PARTY-NOTICES.md`):** Removed the obsolete `QuickPID` entry and renumbered the remaining third-party notices (1–8).

* **Replaced `QuickPID` with Custom `PidBasicCore` Engine (`components/pid`, `tools`, `AGENTS.md`)**:
  * **Deterministic 2-DOF Parallel PID Core (`pid_types.hpp`, `pid_basic_core.hpp`, `src/pid_basic_core.cpp`, `README-Pid-Core.md`):** Added an allocation-free 2-DOF Parallel PID engine (`ISA TR5.9-2023`) featuring bumpless parameter/mode transfers (`Off`, `Manual`, `Auto`), selectable Backward Euler / Tustin integration, PT1 derivative filtering, Clamping / Back-Calculation anti-windup, and `NaN`/`dt` safety guards.
  * **Rebuilt `PIDController` Facade (`pid_controller.hpp`, `src/pid_controller.cpp`, `CMakeLists.txt`):** Removed the `QuickPID-3.1.9_Library` dependency from `components/pid` and test runners, configuring `PidBasicCore` with `Tustin` integration, `Clamping` anti-windup, `setpointWeightP = 1.0f`, `setpointWeightD = 0.0f`, `DEFAULT_PID_DT_SEC` (`config::Timing::CONTROL_LOOP_PERIOD_MS` = `200 ms`), `DEFAULT_PID_DFILTER_TAU_SEC = 2 * dt`, and explicit `setOff()`.
  * **Unit Tests & Governance (`test_pid.cpp`, `test_pid_basic_core.cpp`, `host_main.cpp`, `AGENTS.md`):** Integrated `PidBasicCore` analytical unit tests into the Unity host suite (`252 Tests, 0 Failures` under ASan/UBSan), removed legacy `QuickPID` unit tests, added `test_pid_off_mode`, `test_pid_invalid_output_limits`, and `test_pid_basic_core_invalid_config_tunings_and_inf`, and added §10 (*Planning, Method Selection & Architectural Decision Protocol*) to `AGENTS.md`.

* **Header Action Locking & Simplified Mains Frequency Labels (`assets/index.html`, `assets/lang/de.js`, `assets/css/03_header.css`, `assets/js/07_fsm.js`, `assets/js/14_app.js`)**:
  * **Disconnected-State Header Guards:** Locked `#nav-btn-manual` (`i` button) and `#btn-download-diagnostics` when `!isConnectionLive()` via `updateHeaderActionLocking()`, click/fetch guards, `.is-disabled`/`.is-busy` styling, and localized disconnected tooltips.
  * **Cleaner Mains Frequency Options:** Simplified `#set-mains-freq` options to `50 Hz (EU)` / `60 Hz (US)` under the `Mains Frequency (DZC)` / `Netzfrequenz (DZC)` label.
* **Removed `OutputManager::setChannelPolarity()` (`components/output/include/output/output_manager.hpp`, `components/output/output_manager.cpp`, `components/output/README.md`, `components/output/test/test_output.cpp`)**:
  * Removed unused runtime polarity mutation (`setChannelPolarity()`), retaining static `OutputChannelConfig::activeHigh` board configuration and updating `test_output.cpp` (`249 Tests, 0 Failures`).
* **DZC Naming & Health Snapshot Cleanup (`components/debug`, `main`, `components/config`, `components/pid`, `components/safety`, `components/sensor`, `tools/host_test/host_main.cpp`)**:
  * Renamed `HealthSnapshot::burstfireStackBytes` to `ssrModulatorStackBytes` and updated remaining `BurstFire` references in comments, logs, and documentation to `SsrModulator` / DZC.

### Added

* **output:** Added hardware-agnostic [`output_types.hpp`](components/output/include/output/output_types.hpp) module legend (`OutputChannelId`, `OutputStateSnapshot`, `SsrModulatorConfig`, `BuzzerPattern`, `BuzzerStep`, and unit-suffixed limits).
* **output:** Added lock- and log-free `OutputManager::emergencyShutdown()` for panic/shutdown hooks and atomic `OutputManager::getSnapshot()` for consistent telemetry.
* **output:** Added pattern priority protection (`TIMEOUT_ALERT` > `REFLOW_DONE`/`PREHEAT_DONE` > `CLICK`) in `BuzzerPlayer`.
* **output:** Expanded `test_output.cpp` to 25 unit tests covering edge cases, `emergencyShutdown()`, `getSnapshot()`, buzzer priority, and `0.1%` permille resolution.
* **output:** Updated `components/output/README.md` with Parameter Reference, Configuration Decision Matrix, and complete API documentation.

* **First-Boot Welcome Modal (`assets/js/11_tab_settings.js`, `assets/js/02_i18n.js`, `assets/lang/de.js`, `assets/css/07_modal.css`)**:
  * **Pre-Security Welcome Prompt:** Added localized first-boot welcome dialog (`showWelcomeModal()`) displayed before the default Wi-Fi password security notice (`checkWifiSecurity()`), including GitHub feedback/contribution links (`EM-OpenTech/bga-reflow-controller`) and `white-space: pre-line` line-break rendering in `.modal-body`.

* **Unified Custom Select Dropdowns, `/manual.html` Docs Stub & Chart/HUD Polish (`assets`, `components/web`, `tools/check_frontend.py`, `tools/host_test/host_main.cpp`)**:
  * **Unified Non-Searchable Custom Selects (`03_utils.js`, `14_app.js`, `05_tabs.css`):** Extended `enhanceScrollableSelect()` with `{ searchable: false }` for all remaining `<select>` elements, filtered hidden placeholder options from dropdown lists, fixed `.scroll-select-option` active/highlighted specificity for Light-Theme contrast, allowed `overflow: visible` on open `details.sg` accordions, and restored compact height on `.chart-profile-tag` triggers.
  * **Embedded Documentation Endpoint (`/manual.html`):** Added round header info button (`#nav-btn-manual`) next to the Backup tab (`index.html`, `03_header.css`, `de.js`), created themed Work-in-Progress page `assets/manual.html` embedded as `manual.html.gz` (`components/web/CMakeLists.txt`, `static_file_server.cpp` serving `/manual.html` and `/manual`), and added host mock symbols in `host_main.cpp`.
  * **Chart, HUD & Gzip Budget Polish (`04_chart.css`, `06_chart.js`, `check_frontend.py`):** Fixed `.chart-autotune-track` Light-Theme visibility using `var(--track-bg)`, scaled `.hud-pid-tag` to `0.72rem` on `>=2560px` displays, set PV line tension to `0.1`, and raised the frontend gzipped payload budget to `170 KB`.

### Changed

* **Pure Full-Wave DZC SSR Modulation (`output::SsrModulator`, `ssr_modulator_task`, `components/config`, `components/storage`, `components/web`, `main`, `assets`)**:
  * **Replaced `BurstFire` (TPO) with `SsrModulator` (DZC / Bresenham 1st-Order PDM):** Removed `burst_fire.hpp/.cpp` and `burstfire_task.hpp/.cpp`; introduced `ssr_modulator.hpp/.cpp` (`0.1 %` / `0..1000` permille resolution) and `ssr_modulator_task.hpp/.cpp` (`100 Hz` / `10 ms` Core 1 loop via `vTaskDelayUntil`, `esp_timer_get_time()` microsecond slot tracking).
  * **50 Hz / 60 Hz Full-Wave Slot Switching & Phase Staggering:** Replaced `topBurstWindowMs` / `bottomBurstWindowMs` (`MIN_BURST_WINDOW_MS`, `MAX_BURST_WINDOW_MS`) with `mainsFrequencyHz` (`50 Hz` $\rightarrow$ `40 ms` / 2 full cycles, `60 Hz` $\rightarrow$ `50 ms` / 3 full cycles) and `50 %` Top/Bottom phase staggering (`0` vs. `500` permille) across `MachineSettings`, `JsonSerializer`, `/api/status`, `/api/settings`, and Web UI (`set-mains-freq`).
  * **Deterministic Unit Tests & TSan Coverage:** Replaced `BurstFire` tests in `test_output.cpp` with deterministic Bresenham distribution (`50 %`, `25 %`, `1 %`), `50 Hz`/`60 Hz` slot timing, phase staggering, and `NaN`/`Inf`/zero-cutoff safety tests (`249 Tests, 0 Failures` under ASan/UBSan; `0 Data Races` under TSan).

### Added

* **Searchable Scrollable Profile Dropdowns, Theme `color-scheme` & Global Keyboard Navigation (`assets`, `components/output/test`)**:
  * **Scrollable & Searchable Profile Selectors (`03_utils.js`, `05_tabs.css`, `de.js`, `14_app.js`):** Wrapped `#chart-profile-select` and `#profile-select` with `enhanceScrollableSelect()` displaying up to 8 visible items with live search filtering, `ArrowUp`/`ArrowDown`/`Enter`/`Escape` keyboard support, and synchronized `.value`/`.disabled`/`label[for]` bindings (`164.98 KB / 165 KB` gzipped).
  * **Global Keyboard Navigation & Theme `color-scheme` (`14_app.js`, `01_variables.css`):** Added `initGlobalKeyboardNavigation()` for modals (`ArrowLeft`/`ArrowRight`, `Enter`, `Escape`), tabs (`ArrowLeft`/`ArrowRight`), and form/accordion focus traversal (`ArrowUp`/`ArrowDown`), plus `color-scheme: dark`/`light` on theme roots for native OS controls.
  * **32-Bit Unity Assertion Fix (`test_output.cpp`):** Switched `test_ssr_modulator_mains_frequency` from `TEST_ASSERT_EQUAL_UINT64` to `TEST_ASSERT_EQUAL_UINT32` for ESP-IDF 32-bit Unity compatibility.

* **Modular Signal Conditioning & Sensor Calibration (`components/filter`, `components/sensor`, `components/config`, `components/storage`, `components/web`, `main`, `assets`)**:
  * **Decoupled `filter` Component (`filter_chain.hpp/.cpp`):** Extracted `EmaFilter` from `MAX31856` and added a toggleable `MedianFilter` (`medianFilterEnabled`, `medianWindowSize` = 3 or 5 samples) orchestrated by `FilterChain` in deterministic order (`+TC Offset` $\rightarrow$ `MedianFilter` $\rightarrow$ `EmaFilter`).
  * **Per-Channel Thermocouple Calibration & Type Selection:** Added `topTcOffset` / `bottomTcOffset` ($\pm 20.0\,^\circ\text{C}$, step $0.1\,^\circ\text{C}$) and runtime-configurable `topTcType` / `bottomTcType` (`K, J, N, E, T` in `IDLE` via `MAX31856::applyConfig()` without reboot) across `MachineSettings`, LittleFS JSON persistence, `/api/status` limits, `/api/settings`, and Web UI (*Sensors & Signal Filter*).
  * **Extended POST Diagnostics & Unit Tests:** Added TC type, CJ/TC offsets, and Median/EMA status (`ON`/`OFF` + parameters) to `logPostReport()` and added `test_filter.cpp` (`run_filter_tests()`; `249 Tests, 0 Failures` under ASan/UBSan).

* **Permanent Post-Mortem Crash Logger & Chunked Diagnostics Bundle (`components/debug`, `main`, `components/web`, `assets`)**:
  * **Renamed & Integrated `crash_log`:** Renamed `dev_log` to `crash_log` and permanently wired `debug::init()` into `AppController::begin()` (after LittleFS mount) and `debug::append()` into `WebServer` `customLogHook`.
  * **2-File Crash Rotation & Health Snapshot:** Rotates `/littlefs/logs/last_crash.txt` $\rightarrow$ `prev_crash.txt` on reboot after a crash, records UTC timestamps when RTC/NTP is synced, and captures periodic pre-crash heap/stack headroom snapshots (`web_task`, every 5 s) in `__NOINIT_ATTR` RAM.
  * **Low-RAM Chunked `GET /api/diagnostics` & `GET /api/crashlog`:** Added `diagnostic_bundle` streaming `firmware` (`uptime`, `appElfSha256`), deduplicated `status`, `settings`, chronological `liveCliLog` + `crashLogs` line arrays, and Base64-encoded flash `coredump` (when present) in small chunks.
  * **Web UI Integration:** Added compact Diagnostics download button inside the status-log dropdown (`#status-log-dropdown`) with `Modal.confirm` prompt and localized DE/EN strings.
  * **Unit & Edge-Case Tests:** Added `test_crash_and_diagnostics.cpp` (`246 Tests, 0 Failures` under ASan/UBSan).

### Changed

* **FSM & UI `DONE` State Locking (`components/fsm`, `assets`)**: Disallowed profile and parameter modifications in `ReflowState::DONE` across backend (`isModificationAllowed`) and frontend (`isModificationBlocked`, `isChartProfileBlocked`).
* **Chart & UI Polish (`assets`, `tools/check_frontend.py`)**: Clamped initial chart timeline offset (`<= 5 s` $\rightarrow$ `0m`), themed OTA progress bar with CSS variables for Light/Dark modes, refined strip checkbox borders, and raised frontend gzip budget to `165 KB`.
* **sTune Slope Deduplication (`components/sTune-2.4.0_Library/sTune.cpp`)**: Delegated sliding tangent calculation to `sTan::slope()` with `std::isfinite` guard.

---

## [1.0.0-beta.6] - 2026-11-28

### Added

* **PWA Web App Manifest (`assets/manifest.json`, `assets/index.html`, `components/web/CMakeLists.txt`, `components/web/src/static_file_server.cpp`, `tools/host_test/host_main.cpp`)**:
  * **Standalone Home-Screen Support:** Added offline-first `manifest.json` with embedded inline SVG icon and Apple/Android standalone meta tags while maintaining the `< 160 KB` gzipped Flash ROM budget (`159.97 KB`).

* **Dynamic Schema Version Synchronization (`components/web/src/system_routes.cpp`, `assets/js/07_fsm.js`)**:
  * **Single Source of Truth via `GET /api/status`:** Added `schemaVersions` (`MACHINE_SETTINGS`, `REFLOW_PROFILE`, `PID_LIBRARY`) to `/api/status` and synced `SCHEMA_VERSIONS` dynamically on startup alongside `limits` and `resolutions`.

* **Cross-Layer Consistency & Completeness Check (`AGENTS.md`)**:
  * **End-to-End Verification Rule:** Codified mandatory cross-layer verification across C++ modules, REST/WebSocket serialization, frontend consumers, host mocks, build files, and documentation.

* **USB-OTG Virtual Ethernet Dashboard & CDC-NCM Network Stack (`components/web`, `main`, `sdkconfig.defaults`, `dependencies.lock`)**:
  * **Plug-and-Play Browser Access over USB-C:** Added `web::UsbNetwork` singleton managing TinyUSB CDC-NCM network interfaces, allowing direct web dashboard access at `http://192.168.5.1` or `http://reflow.local` without requiring Wi-Fi.
  * **Cross-Platform Host Support:** Integrated CDC-NCM (native on Windows 10/11, macOS, Linux, iOS, and modern Android) with single-configuration USB descriptors and zero external driver installation.
  * **Dedicated USB-OTG Subnet & DHCP Server:** Configured dedicated `esp_netif` interface with IP `192.168.5.1/24` and built-in DHCP server providing host machines with leases (e.g. `192.168.5.2`) in parallel with Wi-Fi SoftAP (`192.168.4.1/24`).
  * **Seamless AppController Integration:** Auto-started during system boot in `AppController::begin()` alongside `WebServer` and `WifiManager`.
  * **Unit Test Coverage:** Added unit test #22 (`test_web_usb_network_lifecycle`) in `test_web.cpp` testing initialization, start/stop lifecycle, singleton idempotency, and IP query.

* **Dynamic Rolling 3-Hour X-Axis Chart Window (`assets/js/06_chart.js`, `assets/app.js`)**:
  * **Real-Time Rolling Viewport:** Implemented dynamic rolling timeline window for the live Chart.js cockpit chart, adjusting min/max scales during long-running profiles or soak stages up to 3 hours (10,800 s) while keeping live telemetry smoothly centered.

* **Mathematical Correctness & Peer-Review Standards in Coding Guidelines (`AGENTS.md`)**:
  * **Formal Verification Protocols:** Mandated literature cross-verification and citation standards for mathematical equations (sensor calibration, regression, exponential filters, PID autotuning).
  * **Dimensional Conversion Invariant:** Enforced mandatory conversion formulas between standard ISA time constants and parallel PID gains ($K_i = K_p / T_i$, $K_d = K_p \cdot T_d$).
  * **Asymptote & Div-by-Zero Guards:** Enforced threshold checks ($|\text{den}| > \varepsilon$) and domain validations ($x \ge 0$ for sqrt, $x > 0$ for log).

* **Soak Duration & Long-Run Stress Integration Test (`main/test/test_main_integration.cpp`)**:
  * **3-Hour Continuous Soak Simulation:** Added `test_main_soak_duration_simulation` executing 10,800 simulated seconds (3 hours) and 21,600 atomic 2 Hz telemetry snapshot queries without memory allocation or leaks.
  * **Milestone Invariant Verification:** Verified strict buffer capacity caps (`MAX_HISTORY_POINTS = 10,800`) and validated state consistency at critical time milestones ($t = 60\text{ s}$, $t = 240\text{ s}$ [previous TWDT starvation point], $t = 1,800\text{ s}$, $t = 3,600\text{ s}$, $t = 7,200\text{ s}$, and $t = 10,800\text{ s}$).

* **Static Architecture & Kconfig Guards (`tools/check_code_style.py`)**:
  * **SystemContextData Vector-Free AST Guard:** Enforced static analysis rule verifying that `SystemContextData` never holds dynamic heap containers (such as `std::vector`), preventing latent deep-copy performance regressions.
  * **Kconfig Invariant Scanner:** Automated checks for critical `sdkconfig.defaults` settings (`CONFIG_ESP_TASK_WDT_PANIC=y`, `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=16384`, `CONFIG_ESP32S3_DATA_CACHE_LINE_64B=y`, and `CONFIG_ESP32S3_INSTRUCTION_CACHE_LINE_32B=y`).

* **Enhanced Core Dump Inspector & Flash Erase CLI (`tools/coredump_reader.py`)**:
  * **Automatic C++ Symbol Demangling & PC Resolution:** Added direct ELF symbol resolution using `nm` and `espcoredump.py` to map raw program counters directly to C++ source function signatures and backtraces.
  * **Colored ANSI Terminal Output:** High-visibility color rendering of FreeRTOS task contexts, stack pointer offsets, and crash diagnostics.
  * **Partition Flash Eraser (`--erase`):** Added 1-command CLI option to wipe the ESP32-S3 coredump flash partition over USB serial without requiring full flash reflashing.

* **Preheat-Done Hold Safety Timeout (`components/config`, `components/storage`, `components/fsm`, `components/web`, `assets`)**:
  * **Configurable Holding Timeout Limit:** Added `preheatHoldTimeoutMin` (range $0\text{--}180\text{ min}$, default $0\text{ min}$ / disabled, $0 = \text{disabled}$) to `MachineSettings`, serialized to `/littlefs/config/settings.json` and REST API `/api/settings`.
  * **Automatic FSM Safety Intervention:** When holding in `preheatDone` exceeds the configured duration, the FSM triggers an audible buzzer notification and transitions automatically into `COOLING` to protect PCBs from thermal degradation, prevent flux burn-off, and eliminate unattended heater hazards.
  * **Temperature Limits Settings UI:** Added input control in the Settings tab under *Thermal Limits & Safety Watchdog* with range validation, localized tooltips, and tabular validation engine refactoring.

* **Canonical State Predicates & SSOT FSM Architecture in C++ Backend (`components/fsm`, `components/web`)**:
  * **Canonical `constexpr` State Predicates:** Defined ODR-safe, zero-cost state helper functions in namespace `fsm`: `canStartPreheat()`, `canStartReflow()`, `canStartAutotune()`, `canSkipStep()`, `canEnterBackup()`, `isProcessActive()`, and `isModificationAllowed()`. Strictly restricted `canStartPreheat()` to `IDLE` state, disallowing new preheat starts during active `COOLING`.
  * **Clean Dispatcher Pattern for Step Skipping:** Refactored `ReflowFSM::skipStep()` into an explicit `switch (_state)` delegating to focused private helpers `skipBottomPreheatStep()` and `skipTopReflowStep()`. Activated `canSkipStep()` during `COOLING` to allow operators to gracefully terminate cooling early, immediately turning off the cooling fan and advancing directly into `DONE`. Refined `canSkipStep(state, preheatDone)` to automatically inhibit step skipping when preheating has completed all steps and is holding.
  * **Unified `ReflowFSM` Member Methods:** Bound semantic methods directly to `ReflowFSM` (`canStartPreheat()`, `canStartReflow()`, `canStartAutotune()`, `canSkipStep()`, `canEnterBackup()`, `isModificationAllowed()`, `isProcessActiveState()`).
  * **Eliminated Redundant Route & FSM Checks:** Refactored all REST route guards (`control_routes.cpp`, `profile_routes.cpp`, `system_routes.cpp`, `ota_routes.cpp`) and `ReflowFSM` process starters to consume these canonical predicates, establishing an identical mirror architecture between C++ Backend and Web UI Frontend.
  * **Comprehensive Unit Test Matrix:** Added test suite #30 (`test_fsm_state_predicates_ssot`) in `test_fsm.cpp` verifying exhaustive state transition and permission matrix coverage across all 9 FSM states.

* **Unified Frontend State Predicates & SSOT FSM Architecture (`assets/js/03_utils.js`, `assets/js/07_fsm.js`, `assets/js/08_hud.js`, `assets/js/11_tab_settings.js`, `assets/js/12_tab_tunepid.js`, `assets/js/13_tab_backup.js`, `assets/js/14_app.js`)**:
  * **Canonical `ReflowState` Enumeration:** Defined frozen `ReflowState` enum in Layer 1 (`03_utils.js`) matching backend C++ `enum class ReflowState`, eliminating all magic number state comparisons (`stateEnum === 0..8`) across the entire web application.
  * **Centralized Semantic Predicates:** Replaced scattered inline conditions with centralized, reusable helper functions: `canStartPreheat()`, `canStartReflow()`, `canStartAutotune()`, `canSkipStep()`, `canAccessBackup()`, `isInBackupMode()`, `isFaultState()`, and `isChartRecording()`.
  * **Universal Action Button Spam Protection & Debouncing:** Added immediate `btnSkip.disabled = true` locking to `skipStep()` with restoration in `finally`, added non-blocking 200 ms debouncing to `stopReflow()` to prevent rapid double-click jitter on emergency stop, and implemented flight-locks (`_isTogglingLamp`, `_isTogglingFan`) on actor icons to prevent request bursts during rapid toggling.
  * **Preheat-Done Skip Button Inhibit:** Updated `canSkipStep(state, preheatDone)` and UI skip button tooltip to automatically disable `#btn-skip` once preheat is settled, guiding operators toward clicking `#btn-start` to commence reflow.
  * **Resolved Latent State Discrepancies:** Eliminated duplicate and diverging state checks under different names (e.g. `isAllowedState` vs `canBackupTab`), synchronizing button disabling, tooltips, and click handler guard clauses across all tabs.

* **Browser Software Buzzer & Web Audio Sound Synthesis (`assets/js/03_utils.js`, `assets/js/07_fsm.js`, `assets/js/11_tab_settings.js`, `components/config`, `components/storage`, `components/web`)**:
  * **Native Web Audio API Synthesis Engine:** Added zero-dependency, zero-file Web Audio synthesizer (`Sound`) utilizing oscillators with exponential gain envelopes, entirely avoiding external MP3/WAV assets to strictly stay within the 160 KB ROM payload budget.
  * **Process Completion & Notification Chimes:** Integrated polyphonic High-End Labor Chime (D5 $587.33\text{ Hz} \rightarrow$ A5 $880.00\text{ Hz} \rightarrow$ D6 $1174.66\text{ Hz}$, $0.85\text{ s}$) with harmonic ring for process completion (`DONE`), polyphonic Dual-Bell (F5 $698.46\text{ Hz} \rightarrow$ C6 $1046.50\text{ Hz}$) for preheating (`PREHEAT DONE`), and an attack-smoothed click ($880\text{ Hz}$, $80\text{ ms}$) for skip step.
  * **Preheat-Hold Timeout Warning:** Added `Sound.playTimeoutAlert()`: 3-tone descending warning alert (G5 $783.99\text{ Hz} \rightarrow$ Eb5 $622.25\text{ Hz} \rightarrow$ C5 $523.25\text{ Hz}$) triggered upon automatic transition from `PREHEAT` (with `preheatDone`) to `COOLING`.
  * **Optimized Digital Headroom Output:** Calibrated audio synthesizer gain to healthy digital line-level ($80\text{ \%}$ peak gain) ensuring clear audibility on laptops and tablets even when system volume is at $30\text{--}60\text{ \%}$.
  * **Persistent Setting & REST Integration:** Extended `MachineSettings` with `softwareBuzzerEnabled`, serialized in LittleFS JSON configuration and configurable via `/api/settings`.
  * **Settings UI Integration:** Added a Software Buzzer dropdown in the Settings tab placed cleanly between Language and Hardware Buzzer.

* **Hardware Active Buzzer Rhythmic Pattern Player (`components/output`, `components/fsm`, `main`)**:
  * **Dedicated `BuzzerPlayer` Class & Autarkic `esp_timer` Sequencing:** Decoupled acoustic sequencing into a standalone `output::BuzzerPlayer` class utilizing the ESP-IDF High-Resolution Hardware Timer (`esp_timer`). Operates with zero CPU overhead in idle state (timer stopped) and sub-microsecond transition precision.
  * **Pure HAL Architecture for `OutputManager`:** Restored `OutputManager` strictly to its role as a pure low-level GPIO actuator HAL, while `BuzzerPlayer` owns pattern sequencing and timing.
  * **Distinct Acoustic Rhythms for Active Piezo Buzzers:** Created musical pulse sequences for active buzzers without continuous monotonous drone: `PREHEAT_DONE` (double-beep, $380\text{ ms}$), `REFLOW_DONE` (celebratory tri-step, $800\text{ ms}$), `TIMEOUT_ALERT` (staccato warning alarm, $840\text{ ms}$), and `CLICK` ($40\text{ ms}$ pip).
  * **Master Mute Protection:** Integrated `setEnabled(bool)` wired to `MachineSettings::hardwareBuzzerEnabled` to guarantee complete silence when hardware buzzer is deactivated.

### Fixed

* **Emergency `STOP` Priority Dispatch & Disconnect Resilience (`assets/js/07_fsm.js`, `components/web/include/web/fsm_command_queue.hpp`, `components/web/src/control_routes.cpp`, `main/test/test_main_integration.cpp`)**:
  * **Always-Active UI `STOP`:** Removed `!isConnectionLive()` gate in `stopReflow()` so clicking `STOP` always dispatches `POST /api/control` even when WebSocket telemetry is disconnected.
  * **Urgent Queue Eviction (`fsmCmdPostUrgent`):** Added `fsmCmdPostUrgent()` for `STOP` commands to evict stale queued commands (freeing any pending profile pointers) and emit an `ESP_LOGW` warning when the 4-slot command queue is full.
  * **Unity & ASan Test Coverage:** Extended `test_main_fsm_command_queue_edge_cases` to verify full-queue eviction, `evicted` flag signaling, and zero memory leaks under AddressSanitizer.
  * **WebSocket Docstring Alignment (`assets/js/09_ws.js`):** Updated header comment to match the active 5.0 s telemetry watchdog.

* **2-KB Chunked HTTP Telemetry History Streaming (`components/web/src/system_routes.cpp`)**:
  * **Chunked Transfer Encoding:** Replaced monolithic JSON response buffering in `GET /api/history` with 2048-byte chunked streaming (`httpd_resp_send_chunk`). Completely prevents internal SRAM allocation spikes, heap fragmentation, and TCP socket timeouts (`119 EINPROGRESS`) when transmitting up to 10,800 history data points.

* **Cppcheck STL Algorithm Modernization in sTune (`components/sTune-2.4.0_Library/sTan.cpp`, `components/sTune-2.4.0_Library/README.md`)**:
  * **`std::accumulate` Vector Resync:** Replaced raw accumulation loop upon circular buffer wrap (`index == 0`) with `std::accumulate` from `<numeric>`, resolving Cppcheck `useStlAlgorithm` and ensuring auto-vectorized, drift-free IEEE-754 precision.

* **Clang-Tidy & C++20 Memory Bridge Hardening in UsbNetwork (`components/web/src/usb_network.cpp`)**:
  * **Type Safety & Lifetime Invariants:** Enforced `std::array<uint8_t, 6>` for MAC address configuration, type-safe `this` pointer for driver handle, `nullptr` for action stop, and localized `NOLINT` comments on lwIP C-API buffer memory handovers.

* **BurstFire Synchronous Window-Latch & Anti-Chatter Protection (`components/output/burst_fire.cpp`, `components/output/include/output/burst_fire.hpp`, `components/output/test/test_output.cpp`)**:
  * **Synchronous Window Latching:** Duty cycle updates from `setPower()` are now latched synchronously at window boundaries (`_pendingLatch`), preventing mid-window double-switching and duty-cycle chatter when the 5 Hz PID loop updates asynchronously to the 100 Hz burst task.
  * **Fail-Safe Zero-Power De-Energization:** Immediate shutoff guard de-energizes the GPIO gate immediately upon receiving 0.0% requests without waiting for active window rollover.
  * **Unit Test Coverage:** Added unit test #17 (`test_burst_fire_window_latch_anti_chatter`) verifying deterministic single-cycle latching and immediate fail-safe release.

* **Mathematical Repair of sTune, QuickPID Parallel Handover & sTan Drift Resync (`components/sTune-2.4.0_Library`, `components/QuickPID-3.1.9_Library`, `components/pid`)**:
  * **Parallel Form Gain Conversion:** Replaced ideal PID gain exports ($1/T_i$, $1/T_d$) in `sTune` with exact parallel conversions ($K_{i,\text{par}} = K_p / T_i$, $K_{d,\text{par}} = K_p \cdot T_d$), perfectly matching QuickPID's parallel structure ($u = K_p e + K_i \int e + K_d \dot{e}$) and eliminating the factor-$K_p$ integration lag on active heating phases.
  * **Cohen-Coon Formula Correction:** Corrected upstream sTune Cohen-Coon rule to divide by process gain $K_u$ and normalized dead-time ratio $R$: $K_p = \frac{1}{K_u \cdot R} \left(\frac{4}{3} + \frac{R}{4}\right)$ with $K_u$ and $R$ properly placed in the denominator.
  * **Process Gain in Engineering Units:** Calculated $K_u = |\Delta T / \Delta P|$ in physical units ($^\circ\text{C} / \%$) with zero-division guards on flat response curves.
  * **Sliding Tangent Floating-Point Drift Resync (`sTan`):** Added periodic full-buffer recalculation of `sum` in `avgVal()` whenever `index == 0`, permanently preventing IEEE-754 drift over long-running sessions.
  * **Dead-Code & GPIO Decoupling:** Purged Arduino Serial Plotter utilities (`plotter()`, `printPidTuner()`, `plotCount`) and software PWM (`softPwm()`), completely decoupling `sTune` from raw hardware GPIO registers.
  * **Conditional Anti-Windup Hardening:** Fixed `QuickPID` conditional anti-windup (`iAwCondition`) to halt integration (`iTerm = 0.0f`) when projected output saturates in the error direction.
  * **Unit Test Coverage:** Added unit test #22 (`test_stune_cohen_coon_and_parallel_conversion`) in `test_autotuner.cpp` validating Cohen-Coon gain equations and parallel gain transformations against exact theoretical models.

* **PID Controller & QuickPID Library Synchronization & Safety Hardening (`components/pid`, `components/QuickPID-3.1.9_Library`, `components/sTune-2.4.0_Library`)**:
  * **Fixed Timing & Output Limit Alignment:** Corrected `QuickPID.hpp` default output upper limit from Arduino 8-bit PWM (`255.0f`) to 100% duty cycle (`100.0f`), and aligned default sample time from 100,000 µs to 200,000 µs (matching the 5 Hz / 200 ms system control loop).
  * **IEEE 754 Non-Finite Invariant Hardening:** Replaced fragmented `isnan/isinf` checks with standard `!std::isfinite` across `PIDController`, `GainScheduler`, `PidAutotuner`, `sTune`, and `sTan`.
  * **MISRA & AGENTS.md Conformance:** Refactored `PIDController::setManualOutput()`, `reset()`, and `setOutputLimits()` as well as `QuickPID::SetMode()` and `SetOutputLimits()` to linear guard clauses with early returns, eliminating nested conditionals.
  * **Encapsulated Member Access:** Replaced direct `outputSum` assignment with proper `SetOutputSum()` API.
  * **sTune / sTan Structural Hardening:** Added explicit scoping braces `{}` across all control-flow branches, ensured non-finite float safety, and marked getters with `[[nodiscard]]`.

* **WebSocket Handler Cppcheck Modernization (`components/web/src/ws_handler.cpp`)**:
  * **STL Algorithm Refactoring:** Replaced raw sequential client slot searching loop with `std::find_if` per static analysis rule `useStlAlgorithm`, maintaining zero Cppcheck warnings.

* **SPI Flash & Octal PSRAM 40 MHz Frequency Hardening for High-Power EMI Immunity (`sdkconfig.defaults`, `main/README.md`, `README.md`)**:
  * **Halved Bus Clock to 40 MHz:** Reduced SPI Flash (`CONFIG_ESPTOOLPY_FLASHFREQ_40M=y`) and Octal DDR PSRAM (`CONFIG_SPIRAM_SPEED_40M=y`) frequencies from 80 MHz to 40 MHz.
  * **Doubled Timing Margin:** Extends memory bus setup and hold window from $12.5\text{ ns}$ to $25.0\text{ ns}$, completely eliminating memory bus stalls and Interrupt Watchdog timeouts triggered by 230V/2kW mains switching transients, relay inductive kicks, and breadboard ground bounce.
  * **Maintained Full 240 MHz Dual-Core Processing:** CPU execution core clocks remain fully pinned at 240 MHz, preserving microsecond-level PID, safety evaluation, and 100 Hz SSR burst-fire accuracy with zero performance degradation.

* **Deterministic Step Marker Memory Pre-Reservation & Zero Heap Allocation Standard (`main/src/system_context.cpp`)**:
  * **Boot Pre-Reservation:** Added `_data.stepMarkers.reserve(fsm::MAX_STEP_MARKERS)` in `SystemContext::SystemContext()` and `begin()`.
  * **Snapshot Pre-Allocation:** Pre-allocated `copy.stepMarkers.reserve(fsm::MAX_STEP_MARKERS)` in `SystemContext::getSnapshot()`.
  * **Core 1 Invariant Guarantee:** Completely eliminates dynamic heap allocations during step marker updates on Core 1 and within the `SystemContext` FreeRTOS mutex critical section.

* **Automated Dead Socket Reaper & Driver Warning Rate Limiting (`components/web/src/ws_handler.cpp`, `components/web/src/web_server.cpp`)**:
  * **Automatic Dead Socket Tracking & Closure:** Untracked client sockets encountering send failures are now immediately tracked in free client slots and permanently closed via `httpd_sess_trigger_close()` after 5 consecutive failed cycles (2.5 s).
  * **Edge-Triggered Driver Log Limiting:** Implemented microsecond rate-limiting in `customLogHook` (`web_server.cpp`) throttling repetitive ESP-IDF driver socket warnings (`httpd_sock_err: error in send : 11` and `Failed to send WS header`) to at most once every 15 seconds, preventing terminal log flooding during Wi-Fi station sleep or abrupt client disconnects.

* **WebSocket Client Reconciliation & Reconnect Desynchronization Guard (`components/web/include/web/ws_handler.hpp`, `components/web/src/ws_handler.cpp`)**:
  * **Dynamic Server Socket Synchronization:** Added `reconcileOpenSocketsLocked()` which reconciles the static 4-slot `_clients` table against open file descriptors returned by `httpd_get_client_list()`. Dead or abandoned sockets from browser tab reloads or network drops are automatically purged from the registration table.
  * **Eliminated Premature Session Teardown:** Removed the immediate `httpd_sess_trigger_close()` during handshake negotiation, allowing transient HTTP-to-WebSocket transitions without socket severing; frames are only dispatched once `httpd_ws_get_fd_info()` confirms `HTTPD_WS_CLIENT_WEBSOCKET`.
  * **Initial Frame Payload Guard:** Limited initial CLI log payload streaming to 10 lines (matching the maximum status log UI dropdown view), halving telemetry JSON packet size to prevent async work queue buffer overflows.

* **SystemContext Telemetry Decoupling & Watchdog Starvation Elimination (`main/include/system_context.hpp`, `main/src/system_context.cpp`, `main/src/tasks/control_task.cpp`, `components/web/src/system_routes.cpp`)**:
  * **Decoupled 10,800-Point History Buffer:** Separated the rolling history point buffer (`_history`) from `SystemContextData` into an isolated member in `SystemContext`.
  * **Eliminated 2 Hz Deep Copy Heap Explosions:** `SystemContext::getSnapshot()` polled at 2 Hz by `web_task` now returns a lightweight scalar structure, eliminating copying 10,800 history entries every 500 ms.
  * **SRAM Heap Fragmentation & TWDT Timeout Resolution:** Prevents task starvation and eliminates memory allocation stalls that caused the Task Watchdog to trigger a panic after ~240 seconds of reflow operation.
  * **Dedicated History Accessors:** Provided direct thread-safe accessors (`getHistory()`) protected by `lock()` exclusively for `control_task` history recording and `/api/history` REST chunking.

* **WebSocket SSOT Broadcasting & Telemetry Disconnect Resolution (`components/web/src/ws_handler.cpp`, `components/web/src/web_server.cpp`, `main/src/system_context.cpp`, `assets/js/09_ws.js`, `sdkconfig.defaults`)**:
  * **Restored Single Source of Truth (SSOT):** Reverted `WebSocketHandler::broadcast()` to query active sockets directly from the ESP-IDF HTTP server daemon via `httpd_get_client_list()` and verify `HTTPD_WS_CLIENT_WEBSOCKET`. Eliminates the fatal "Double Tracking" bug where desynchronized `_clients` slot lookup starved connected clients of telemetry frames, causing `--` values and disconnects.
  * **Restored 64 KB Internal SRAM DMA Threshold (`CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=65536`):** Reverted the 16 KB regression in `sdkconfig.defaults` back to 64 KB. Guarantees that lwIP TCP send/receive buffers (8640 B) and Wi-Fi dynamic packet queues reside permanently in internal SRAM with hardware DMA access, eliminating socket transfer faults (`error in send : 119` / `EINPROGRESS`).
  * **Removed Premature Socket Send Timeout (`SO_SNDTIMEO = 250 ms`):** Purged manual 250 ms socket timeout from `ws_handler.cpp`. Sockets now inherit the robust 2.0 s `config.send_wait_timeout` of the HTTP daemon, providing adequate headroom for mobile 802.11 DTIM radio wakeups.
  * **Restored Full Log Diagnostic Transparency:** Removed all `esp_log_level_set` silencing calls in `web_server.cpp` (`httpd_parse`, `httpd_txrx`, `httpd_ws`) to ensure unmasked logging of all network, handshake, and socket lifecycle events in the serial terminal.
  * **Boot Pre-Allocation of History Buffer in PSRAM:** Pre-allocated 10,800 points (`_history.reserve(config::Limits::MAX_HISTORY_POINTS)`) in `SystemContext::begin()` and constructor. The 216 KB block moves directly into Octal PSRAM at startup, ensuring zero internal SRAM fragmentation, zero allocations during heating, and deterministic $O(1)$ sample recording during reflow.
  * **Harmonized Frontend Watchdog & Reconnect Timings:** Extended UI telemetry watchdog to 5.0 s (10 frames) and capped exponential reconnect backoff at 7.0 s in `09_ws.js` and `03_utils.js`, eliminating false disconnect alarms during transient Wi-Fi retransmissions.

* **Task Watchdog Timer Hygiene & Zero Dirty Fixes Standard (`AGENTS.md`, `components/web/src/ws_handler.cpp`, `sdkconfig.defaults`)**:
  * **Purged Rogue Watchdog Resets:** Removed rogue `esp_task_wdt_reset()` calls from `ws_handler.cpp` subroutines and codified the architectural rule in `AGENTS.md` forbidding watchdog resets outside root task loops.
  * **Permanent TWDT Panic Configuration:** Enabled `CONFIG_ESP_TASK_WDT_PANIC=y` and `CONFIG_ESP32S3_INSTRUCTION_CACHE_LINE_32B=y` to ensure any genuine task starvation produces an immediate coredump with backtrace instead of silent hardware resets.
  * **PSRAM Allocation Threshold Tuning:** Lowered `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=16384` (16 KB) to safely migrate large dynamic buffers (such as history vectors) into 8 MB Octal PSRAM while keeping SPI/DMA buffers in internal SRAM.

* **Modern C++20 Cleanups & Static Analysis Hygiene (`components/fsm/reflow_fsm.cpp`, `tools/run_clang_tidy.py`, `main/test/test_main_integration.cpp`)**:
  * Replaced manual bounds clamp in `rampBottomHoldSetpoint()` with standard `std::min`.
  * Modernized autotune library search using `std::ranges::find_if`.
  * Resolved unread snapshot variable in `test_main_integration.cpp` under Cppcheck static analysis.
  * Enhanced `tools/run_clang_tidy.py` toolchain path resolution to reliably discover `esp-clang` across multi-level directory structures.

* **Octal DDR PSRAM 64-Byte Cache Line Alignment (`sdkconfig.defaults`, `AGENTS.md`)**:
  * **Hardware Bus Error Prevention (`LoadStoreError` / `EXCCAUSE = 3`):** Corrected typo in Kconfig symbol from `CONFIG_ESP32S3_DATA_CACHE_LINE_SIZE_64B=y` to `CONFIG_ESP32S3_DATA_CACHE_LINE_64B=y`, ensuring the ESP32-S3 MMU operates with 64-byte data cache line size as strictly required by Octal DDR PSRAM (OPI). This eliminates latent hardware memory access bus faults during dynamic buffer allocations in networking tasks (e.g. `mdns`, `lwIP`).
  * **ESP-IDF v6 Kconfig Symbol Harmonization:** Updated SPI master ISR allocation to `CONFIG_SPI_MASTER_ISR_IN_IRAM=y` (conforming to ESP-IDF v6 naming), and purged deprecated `CONFIG_STACK_CHECK_STRONG` and redundant UART baudrate entries.

* **Smooth Setpoint Ramping on Preheat-Done Step Skip (`components/fsm/include/fsm/reflow_fsm.hpp`, `components/fsm/reflow_fsm.cpp`, `components/fsm/test/test_fsm.cpp`)**:
  * **Discontinuous Setpoint Jump Elimination:** Resolved an issue where skipping the final bottom preheat step caused the PID setpoint (SP) to jump vertically to `_preheatHoldTemp` in a single 200 ms tick.
  * **Continuous Trajectory Interpolation in `PREHEAT_DONE`:** The FSM now enters `PREHEAT_DONE` immediately upon skipping the final step (triggering acoustic notification and enabling reflow start), but smoothly ramps the active bottom setpoint (`_currentBottomSetpoint`) at the configured ramp rate (`_bottomHoldRampRate`) towards `_preheatHoldTemp`.
  * **Seamless Cross-Phase Handover:** If the operator starts reflow before the bottom setpoint reaches the target temperature, the bottom channel continues ramping smoothly during `SOAK` and `REFLOW` without step cliffs or thermal shock.
  * **Sanitizer Test Coverage:** Added unit test #32 (`test_fsm_skip_final_bottom_step_ramps_smoothly`) in `test_fsm.cpp`.

* **Boot-Time Task Watchdog Starvation Guard (`main/src/test_runner.cpp`)**:
  * **FreeRTOS Idle Task Yields in Master Test Runner:** Added `vTaskDelay(pdMS_TO_TICKS(1))` yields between test suites in `runAllUnitTests()`, allowing `IDLE0` on CPU 0 to execute and reset the Task Watchdog Timer (TWDT) during boot-time execution of the 234 unit tests.

* **C++20 Modernization & Static Analysis Hygiene (`components/web/src/ws_handler.cpp`, `components/web/src/ota_routes.cpp`, `components/pid/include/pid/pid_autotuner.hpp`)**:
  * Replaced explicit slot type in WebSocket connection lookups with C++20 generic lambdas (`const auto& c`).
  * Renamed parameter `isTop` to `isTopChannel` in `pid_autotuner.hpp` to eliminate Cppcheck `shadowFunction` warnings.
  * Removed redundant `received < 0` condition in `ota_routes.cpp`.

* **Strict Action Interlock in `DONE` State (`components/fsm/reflow_fsm.cpp`, `components/web/src/control_routes.cpp`, `assets/js/07_fsm.js`)**:
  * Disabled and rejected `PREHEAT`, `START` (Reflow), and `AUTOTUNE` while the FSM is in the `DONE` state (state 5). Buttons are greyed out with explanatory tooltips until the controller automatically resets to `IDLE` after the completion hold window.

* **Symmetric Settle-Gate Approach Filter Glitch (`components/fsm/step_runner.cpp`, `components/fsm/test/test_fsm.cpp`)**:
  * Replaced one-sided target approach check (`actualTemp >= target - 5.0f`) with symmetric absolute tolerance check (`std::abs(actualTemp - target) <= maxTolerance`), eliminating false permanent settle badge displays during downward temperature steps.

* **Startup Profile Auto-Reload Race Condition (`assets/js/14_app.js`, `assets/js/08_hud.js`, `assets/js/11_tab_settings.js`, `components/web/src/system_routes.cpp`, `main/src/tasks/control_task.cpp`)**:
  * Inverted initialization sequence so controller settings load before populating profile selection dropdowns, ensuring default startup profiles are consistently pre-selected without requiring manual page reloads or an ESP32 reboot.

* **Full Safety Watchdog Execution in Simulation Mode (`main/src/tasks/safety_task.cpp`, `main/src/app_controller.cpp`, `components/web/src/control_routes.cpp`)**:
  * **Hardware-Independent Watchdog Monitoring:** Enabled continuous 20 Hz safety monitoring (`SafetyWatchdog::check()`) in simulation mode whenever `enableSafetyWatchdog` is active. Operators and developers can now test and verify overtemperature limits, stuck SSR detection, no-rise timeouts, and EMA filter behavior purely in simulation without connected thermocouple amplifiers or 230V heaters.
  * **Synthetic Sensor POST Initialization:** Initialized simulated ambient readings ($25.0\text{ }^\circ\text{C}$, `isValid = true`) during Power-On Self-Test (POST) when running in simulation mode, preventing false sensor disconnect faults at startup while keeping hardware SSRs physically de-energized.

* **Comprehensive Disconnected State Safety Interlock (`assets/js/03_utils.js`, `assets/js/07_fsm.js`, `assets/js/08_hud.js`, `assets/js/10_tab_profiles.js`, `assets/js/11_tab_settings.js`, `assets/js/12_tab_tunepid.js`, `assets/js/14_app.js`, `assets/lang/de.js`)**:
  * **Global Live Connection Guard (`isConnectionLive()`):** Evaluates `store.wsConnected && store.lastTelemetryTime > 0 && ((Date.now() - store.lastTelemetryTime) < 3500)`, providing an authoritative predicate across all UI layers.
  * **Universal Control & Form Lockout:** Whenever disconnected or during initial connecting, locks all profile editing controls, settings form inputs/selects, Wi-Fi password updates, PID library editing/saves, autotune parameter inputs, manual actuator toggles (lamp/fan), and chart profile dropdowns with explanatory disconnected tooltips.
  * **Tab Safety Interlock:** Prevents entering the Backup & Maintenance tab while disconnected, avoiding desynchronized REST state requests.
  * **Dynamic Table Row Disabling:** Dynamically rendered profile steps and PID library rows automatically apply `disabled` attributes if rendered while offline.
  * **Preserved Emergency Safety:** Maintains `#btn-stop` continuously operational across all connection states per fail-safe requirements.
* **PID Autotune Abort Detection & Warning Modal (`assets/js/01_store.js`, `assets/js/08_hud.js`, `assets/js/12_tab_tunepid.js`, `assets/lang/de.js`)**:
  * **Edge Detection on Abort:** Added telemetry transition detection for autotune abort events (`prevTuneActive === true && !isTuneActive && !data.tuneFinished`).
  * **Intentional Stop vs. Autonomous Abort Differentiation:** Tracked `userStoppedAutotune` flag when user presses STOP, preventing false abort alerts during intentional operator cancellations.
  * **Emergency Stop Reason & Setup Guidance:** Detected emergency cutoff overtemperature condition ($\text{actualTemp} \ge \text{targetTemp} + 40\text{ }^\circ\text{C}$) and displayed an informative warning modal with the heater channel, target temperature, and diagnostic guidance (e.g. advising realistic target temperatures above ambient to avoid thermal inertia overshoot).
* **UI Action Interlocking & Modal Streamlining Audit (`assets/js/07_fsm.js`, `assets/js/10_tab_profiles.js`, `assets/js/11_tab_settings.js`, `assets/js/12_tab_tunepid.js`, `assets/js/13_tab_backup.js`)**:
  * **Read-Only Profile Inspection During Process:** Permitted dropdown `#profile-select` to remain active during ongoing heating and autotuning cycles so operators can view step parameters while preventing edits and saves.
  * **Silent Guard Clauses (Option A):** Replaced obsolete warning modals on disabled action buttons with early-return guard clauses to prevent spam.
  * **Reflow Phase Skip Guard:** Locked `#btn-skip` in non-ramp phases (`IDLE`, `COOLING`, `DONE`, `FAULT`, `AUTOTUNE`, `BACKUP`) matching backend controller permissions.
  * **Backup Tab Safety Lock:** Disabled `#nav-tab-backup` dynamically with an explanatory tooltip during active heating or autotuning to prevent flash write interference.
* **Automated JavaScript Engine Syntax Linter (`tools/check_frontend.py`)**:
  * Integrated native JavaScriptCore (`jsc` / Node.js) AST syntax parsing into the frontend test suite to detect duplicate variable declarations and syntax regressions during packaging.

* **PID Autotune Library Capacity Guard & In-Place Updates (`components/fsm`, `components/pid`, `assets/js/12_tab_tunepid.js`)**:
  * **Capacity Limit Enforcement (`components/fsm/include/fsm/reflow_fsm.hpp`):** Enforced strict capacity bounds (`config::Limits::MAX_PID_POINTS = 15`) in `ReflowFSM::saveAutotuneGains()`, preventing memory overruns when autotuning on an already full PID library.
  * **Smart In-Place Gain Update:** If the PID library is at maximum capacity, autotune results matching an existing temperature point within $\pm 1.0\text{ }^\circ\text{C}$ tolerance are updated in-place with new gains, while new points outside tolerance are safely omitted without crashing.
  * **Ascending Order Guarantee:** Guaranteed that newly appended PID points are strictly inserted and sorted in ascending temperature order.
  * **Deterministic Unit Testing (`components/pid/include/pid/pid_autotuner.hpp`, `components/fsm/test/test_fsm.cpp`):** Added `setTestResults()` mock-injection method to `pid::PidAutotuner` and implemented 4 host sanitizer unit tests (`test_fsm_autotune_pid_lib_full_new_point_omitted`, `test_fsm_autotune_pid_lib_full_existing_point_updated`, `test_fsm_autotune_pid_lib_tolerance_boundaries`, `test_fsm_autotune_pid_lib_append_and_sort`).
  * **UI Capacity Warning Modal (`assets/js/12_tab_tunepid.js`):** Added operator alert informing that autotune succeeded but gains could not be auto-saved due to maximum capacity ($15/15$ points), guiding the operator to free up space.
  * **Automated CI Guard (`tools/check_frontend.py`):** Extended frontend audit scanner to verify PID library capacity guards and action locking.
* **Process Safety Interlock: START-Button Preheat Guard (`components/web`, `assets/js/07_fsm.js`)**:
  * **Backend REST Route Validation (`components/web/src/control_routes.cpp`):** Hardened `handleReflow` (`POST /api/control` with `action: "reflow"`) to strictly validate `ctx.fsm->isPreheatDone()`, returning `403 FORBIDDEN` if reflow is triggered before preheat temperature is stabilized.
  * **Frontend Button Locking:** `#btn-start` remains strictly disabled during preheat ramp and unlocks only when `preheatDone === true` is received via WebSocket telemetry.
  * **Multi-State Explanatory Tooltips:** Added exhaustive state-dependent tooltips on `#btn-preheat`, `#btn-start`, `#btn-stop`, and `#btn-start-autotune` across all FSM states (`IDLE`, `PREHEAT`, `SOAK`, `REFLOW`, `COOLING`, `FAULT`, `AUTOTUNE`, `BACKUP`, `DISCONNECTED`) with full German translations in `assets/lang/de.js`.
* **Chart Tooltip & Tablet Touch Interaction Hardening (`assets/js/06_chart.js`, `assets/css/04_chart.css`, `assets/js/14_app.js`)**:
  * **Jitter-Free Tooltip Layout:** Stabilized Chart.js custom HTML tooltip with fixed compact width ($200\text{ px}$), tabular numbers (`font-variant-numeric: tabular-nums`), and structured flex layout, completely eliminating horizontal/vertical jitter during live temperature changes.
  * **Layout-Thrashing Elimination:** Removed dynamic `offsetWidth` / `offsetHeight` DOM queries in `externalTooltipHandler()`, replacing them with constant dimensions to prevent browser re-layouts.
  * **Solid Dark-Mode Tooltip Theme:** Replaced semi-transparent blurred backdrop with solid dark theme background (`#161e31`), resolving text wash-out in dark mode.
  * **High-Performance Touch & Stylus Tracking:** Switched canvas listener to passive Pointer Events (`pointermove`, `pointerdown`) and added `touch-action: none` to the chart canvas, preventing gesture collisions and stuttering on Android tablets.
  * **Touch-Position Persistence ("Virtual Mouse"):** Preserved last touch/stylus coordinates upon finger lift (`pointerleave` ignores touch/pen), preventing the tooltip from snapping back to data point carets during cyclic 500 ms live telemetry updates and allowing operators to push the tooltip away to opposite quadrants.
  * **Tap-Outside Tooltip Dismissal:** Added `dismissChartTooltip()` triggered on outside canvas taps or tab switching, enabling operators to dismiss the tooltip on touchscreens without page reloads.
* **Auto-Reload Default Profile Synchronization & Startup Race Resolution (`assets/js`, `components/web`, `main`)**:
  * **App Bootstrap Sequence (`assets/js/14_app.js`):** Inverted initialization order to execute `loadSettingsFromController()` prior to `populateChartProfileSelect()`, guaranteeing `currentSettings.defaultProfile` is populated and preselected on page boot.
  * **Telemetry Profile Sync (`assets/js/08_hud.js`):** Allowed telemetry `profileFile` synchronization in `IDLE` when no manual profile choice is active (`!store.activeProfileFile`), preserving manual profile changes while synchronizing preloaded boot defaults.
  * **Dynamic Settings Save Pre-Selection (`assets/js/11_tab_settings.js`):** Immediately updated `store.activeProfileFile` and refreshed `#chart-profile-select` upon saving new machine settings in `IDLE`.
  * **Cross-Core Default Profile Preload (`components/web/src/system_routes.cpp`, `main/src/tasks/control_task.cpp`):** Attached loaded `defaultProfile` to `FsmCommandType::RELOAD_SETTINGS` on Core 0 and applied it directly to `_fsm.setActiveProfile()` on Core 1 in `IDLE` without requiring an ESP32 hardware restart.
* **Symmetric Settle-Gate Approach Filter (`components/fsm/step_runner.cpp`, `components/fsm/test/test_fsm.cpp`)**:
  * Replaced one-sided upward approach check (`actualTemp >= target - 5.0f`) with a symmetric tolerance band filter (`std::abs(actualTemp - target) <= std::max({5.0f, _settings.holdLowTolerance, _settings.holdHighTolerance})`).
  * Fixed an issue where downward profile steps (e.g. cooling from 50 °C down to 30 °C) immediately displayed the `⏳ Settle` badge across the entire cooling excursion, even while the workpiece was still 20 °C above target.
  * Added unit test #25 (`test_fsm_downward_step_settle_approach`) in `test_fsm.cpp` verifying settle badge suppression during downward cooling and activation only within $\le 5\text{ }^\circ\text{C}$ of the setpoint.
* **Differentiated Lockout Architecture for FAULT State (`assets/js/03_utils.js`, `assets/js/07_fsm.js`, `assets/js/08_hud.js`, `assets/js/10_tab_profiles.js`)**:
  * **Bench-Test Settings Accessibility (`isModificationBlocked(state)`):** Scoped modification blocking strictly to active thermal cycles (`PREHEAT`, `SOAK`, `REFLOW`, `COOLING`, `AUTOTUNE`, `BACKUP`) and offline states. In `FAULT` (state 6), settings inputs and save actions remain fully enabled, allowing operators to disable the safety manager, configure simulation mode, or adjust sensor offsets during bench diagnostics.
  * **Cockpit Profile Dropdown Lockout (`isChartProfileBlocked(state)`):** Introduced dedicated helper to lock `#chart-profile-select` during `FAULT` (state 6) and active processes, preventing accidental profile switching or execution while an emergency fault is latched.
  * **Contextual Safety Tooltip:** Displayed localized `ctrl.locked_fault_hint` ("Gesperrt wegen aktiver Sicherheitsabschaltung. Zuerst Fehler quittieren.") on the locked cockpit profile dropdown during FAULT.
* **Disabled Dropdown & Button Cursor Specificity Conflict (`assets/css/02_base.css`, `assets/css/04_chart.css`, `assets/css/05_tabs.css`)**:
  * Enforced `cursor: not-allowed !important;` on all disabled form controls, buttons, and selects.
  * Resolved CSS cascade conflict where `.form-group select`, `.compact-select`, and `.chart-profile-tag select` inadvertently overrode `select:disabled` with `cursor: pointer;`, guaranteeing consistent display of the locked cursor across all disabled dropdowns.
* **Clean-Code Architecture & Anti-Arrow Pattern in `assets/js/07_fsm.js`**:
  * **Zero `else` Branches:** Refactored entire FSM telemetry engine to strictly utilize linear early-return guard clauses per `AGENTS.md` (achieving 0 `else` / `else if` statements in the file).
  * **Single Responsibility Principle (SRP) Helper Decoupling:** Deconstructed monolithic `updateControlButtonsState()` into focused private helper methods:
    * `updateStopButton(btnStop, stateEnum)`
    * `updateControlActionButtons(stateEnum, isLive)`
    * `updateSettingsLocking(isModificationBlocked)`
    * `updateBackupLocking(isBackupPermitted)`
    * `updateControlButtonsState()` reduced to a clean 15-line orchestrator (Cyclomatic Complexity CCN $\le 4$).
  * **Diagnostics & Alert Decoupling:** Decoupled flash wear-leveling storage alerts into `checkStorageCriticalAlert()` and firmware downgrade alerts into `checkSchemaIncompatibility()`.
  * **Status Log Class Helper:** Decoupled log line CSS styling into `getLogItemClass(line)`.
* **Standardized Button Typography & Reset Glyph (`assets/`)**:
  * **Monochrome Typographic Glyph `↺` (`U+21BA`):** Replaced multi-colored OS emoji `🔄` (`U+1F504`) with standard typographic arrow `↺` for `↺ FEHLER QUITTIEREN` / `↺ RESET FAULT`, guaranteeing identical Cap-Height scaling to `▶`, `⬡`, and `■` and matching CSS text color across all desktop and mobile platforms.
  * **Removed Glow-Pulse Animation:** Purged experimental `.btn-success.btn-ready` and `@keyframes btn-glow-pulse` from CSS and JS to maintain clean industrial design standards.
  * **Backup Portal Button Alignment & Factory Profile Protection (`assets/js/13_tab_backup.js`, `assets/css/05_tabs.css`, `assets/css/06_backup.css`):**
    * Removed global `margin-top: 12px` and `align-self: flex-start` from utility class `.btn-compact`, scoping form top-margin strictly to `#btn-save-settings`. Centered `#btn-backup-create-another` (`⟲ Download Fresh Backup`) vertically within `.backup-session-bar` (`align-self: center; margin: 0;`), resolving visual downwards displacement. Cleaned up redundant `.backup-badge` pill styling in header cards.
    * In `restoreZipArchiveFromFile()`, filtered out immutable `factory-profile.json` before upload so full ZIP restore completes cleanly with `✓ Full ZIP Restore Complete` without triggering a misleading 403 Forbidden overwrite error.
    * Added upfront read-only validation in `importProfileFromFile()` to notify operator immediately when attempting to import a factory profile.
  * **Unified Disabled State Standards & Process Parameter Locking (`assets/css/02_base.css`, `assets/js/07_fsm.js`):**
    * Established a single, universal disabled standard in `02_base.css` across all interactive elements (`button:disabled`, `input:disabled`, `select:disabled`, `textarea:disabled`, `.btn:disabled`, `.ctrl-btn:disabled`) enforcing `opacity: 0.55` and `cursor: not-allowed`.
    * Form inputs, textareas, and select dropdowns automatically receive an abated read-only background (`background: var(--surface-1); color: var(--text-muted);`), eliminating fragmented per-component rules and guaranteeing high-contrast read-only visibility during heating.
    * Extended `updateSettingsLocking(isModificationBlocked)` to automatically disable all machine settings form fields (`#panel-settings input, select`) and mutation actions during active process phases (`PREHEAT`, `SOAK`, `REFLOW`, `COOLING`, `AUTOTUNE`, `BACKUP`).
    * Kept `#profile-select` in the Profile Editor unlocked during active processes, allowing operators to inspect all saved profiles and step curves in read-only mode while editing and saving remains strictly locked.
    * Added `tune-method` (Algorithm dropdown) to `updateSettingsLocking` and optimistic start locking in `startAutotune()`.
    * Integrated `#btn-skip` (`⏭ Skip Step`) into `updateControlActionButtons()`: strictly locked when not in active reflow steps (`PREHEAT`, `SOAK`, `REFLOW`), matching backend route guards.
    * Integrated `#nav-tab-backup` into `updateControlActionButtons()`: disabled with explanatory hover tooltip during active heating/autotune to prevent entering maintenance mode during thermal cycles.
    * Streamlined button action handlers by replacing redundant "Process Active / Maintenance Locked" modal popups with silent early-return state guards across profile, settings, tuning, and backup restore handlers, eliminating dead UI dialogs on disabled buttons and saving Flash ROM payload.
    * Integrated native JavaScriptCore (`jsc`) engine AST syntax validation into `tools/check_frontend.py` to catch any duplicate variable declarations or syntax anomalies automatically.

### Changed

* **100% Decoupled `TaskContext` & Principle of Least Privilege (`main/include/sensor_mailbox.hpp`, `main/include/tasks/safety_task.hpp`, `main/include/tasks/control_task.hpp`, `main/include/app_controller.hpp`, `main/src/app_controller.cpp`, `main/src/tasks/safety_task.cpp`, `main/src/tasks/control_task.cpp`, `main/README.md`)**:
  * **Lock-Free `SensorMailbox` Extraction:** Moved the Core 1 double-buffer sensor snapshot mailbox into a dedicated `SensorMailbox` class.
  * **Least-Privilege Task Contexts:** Replaced monolithic `AppController*` task arguments in `safetyTask` and `controlTask` with `SafetyTaskContext` and `ControlTaskContext`.

* **`RestApi` / `ApiContext` `user_ctx` Injection (`components/web/src/web_server.cpp`, `components/web/include/web/api_context.hpp`)**:
  * Injected `&ApiContext::instance()` explicitly via `httpd_uri_t::user_ctx` in `WebServer::registerRoutes()` with `ApiContext::fromReq()` helper.

* **System-Wide Temperature Bounds & Zero-Allocation Hardening (`components/web`, `assets`, `components/config`)**:
  * Unified absolute minimum temperature boundaries across backend REST validation (`control_routes.cpp`), HTML inputs (`assets/index.html`), and frontend store (`01_store.js`) to strictly match `config::Limits::MIN_TEMPERATURE = 20.0f` (20.0..300.0 °C).
  * Maintained compile-time string literal in `.rodata` Flash for REST error messages (`"Autotune target temperature out of range (20..300°C)"`), guaranteeing zero heap allocations (`malloc`/`std::string`) in HTTP request handling.
  * Hardcoded localized autotune warning modal strings in `assets/js/02_i18n.js` and `assets/lang/de.js` ("20°C and 300°C" / "20°C und 300°C"), eliminating dynamic template placeholder substitution risks.
  * Synchronized input bounds immediately on page boot by invoking `applyValidationLimitsToDOM()` in `ReflowApp.init()`.
* **Top SSR Channel Polarity Inversion to Active-High / 0V Default (`components/output/include/output/output_manager.hpp`)**:
  * Inverted `ssrTop` channel configuration back from active-low to active-high (`activeHigh = true`, `pullDown = GPIO_PULLDOWN_ENABLE`, `pullUp = GPIO_PULLUP_DISABLE`).
  * Aligned Top SSR channel directly with Bottom SSR (`ssrBottom`), establishing a consistent 0 V (low) de-energized hardware state with active internal pull-down resistors for standard optocoupled relay triggers.
* **Compile-Time `const` Sensor POST Initialization (`main/src/app_controller.cpp`)**:
  * Replaced mutable `rTop` / `rBot` declarations with a `constexpr` lambda and ternary initialization, restoring strict `const` immutability per `AGENTS.md` standards.
* **State Logic & Guard Clause Consolidation (`assets/js/03_utils.js`, `assets/js/07_fsm.js`, `assets/js/08_hud.js`, `assets/js/09_ws.js`, `assets/js/10_tab_profiles.js`, `assets/js/11_tab_settings.js`, `assets/js/12_tab_tunepid.js`, `assets/js/14_app.js`)**:
  * **`isModificationBlocked()` Consolidation:** Replaced over 15 repetitive multi-line conditional expressions across all tab controllers with a single canonical helper, shrinking bundled JS payload by 3.6 KB.
  * **`isHeatingProcess()` Abstraction:** Unified heating phase checks (`(state >= 1 && state <= 4) || state === 7`) for Screen WakeLock, peak tracking, and navigation safety.
  * **`Format.profileName()` Normalization:** Replaced 7 fragmented regex `.replace(/\.json$/i, '')` calls with a standardized formatting helper.

---

## [1.0.0-beta.5] - 2026-11-06

### Added

* **Industrial HMI Safety, Browser Hardening & Screen Wake Lock (`assets/js/`)**:
  * **Screen Wake Lock API (`assets/js/07_fsm.js`, `assets/js/09_ws.js`):** Integrated `navigator.wakeLock.request('screen')` automatically acquired during all active heating phases (`PREHEAT`, `SOAK`, `REFLOW`, `COOLING`, `AUTOTUNE`) and re-acquired upon mobile screen wake (`visibilitychange`), keeping operator tablet and smartphone displays active throughout thermal cycles up to 245 °C. Cleanly releases lock upon `IDLE`, `DONE`, `FAULT`, or network disconnection, with graceful fallback on unsupported browsers.
  * **Tab Protection Against Accidental Closure (`assets/js/14_app.js`):** Bound `beforeunload` listener that prompts native browser confirmation (`e.preventDefault()`, `e.returnValue = ''`) strictly during active heating (`store.stateEnum >= 1 && store.stateEnum <= 4` or `store.stateEnum === 7`), preventing inadvertent tab closure or touch swipe-back navigation during high-temperature reflow while leaving quiescent `IDLE` operation unobstructed.
  * **Configurable REST Timeout with AbortController (`assets/js/04_api.js`, `assets/js/13_tab_backup.js`):** Enhanced `apiRequest()` with a default 5000 ms timeout using `AbortController` (`signal`), immediately reclaiming ESP32-S3 HTTP sockets if packets drop on noisy workshop Wi-Fi networks. Configured dedicated 60-second hardware timeout (`xhr.timeout = 60000`) for OTA firmware uploads with explicit timeout notification.
  * **Deterministic Action Button Locking & Debounce (`assets/js/07_fsm.js`, `10_tab_profiles.js`, `11_tab_settings.js`, `12_tab_tunepid.js`, `13_tab_backup.js`):** Bound click-debouncing on all mutation buttons (`btn-save-settings`, `btn-save-profile`, `btn-delete-profile`, `btn-save-pidlib`, `btn-start-autotune`, `btn-backup-orb`, `btn-preheat`, `btn-start`), disabling buttons immediately upon click (`btn.disabled = true`) and restoring state in a guaranteed `finally` block to protect flash storage and command queues from duplicate submissions, while keeping the emergency STOP button (`#btn-stop`) permanently unlocked.
* **Codified Clean-Code & Architecture Guidelines in `AGENTS.md`**:
  * Formally codified strict clean-code refactoring and architectural standards for both C++ (Section 3) and JavaScript (Section 9): Single Responsibility Principle (SRP) helper decoupling, strict dead-code and export hygiene prohibition, deterministic button debouncing, and the overarching directive to stop and clarify on ambiguities.

* **Modular Web UI Architecture & Standards Modernization (`assets/`, `tools/`)**:
  * **HTML5 Semantic & Accessibility Overhaul (`assets/index.html`):** Achieved 100% elimination of inline `style="..."` attributes in favor of modular CSS classes, added ARIA progress bar semantics (`role="progressbar"`, `aria-valuenow`, `aria-valuemin`, `aria-valuemax`), wrapped components in semantic HTML5 landmarks (`<section>`, `<article>`), enforced `autocomplete="off"` across all machine parameter inputs and `autocomplete="new-password"` on Wi-Fi settings, removed legacy inline scripts, and repositioned `#modal-overlay` before scripts for clean DOM stacking hierarchy.
  * **7 Decoupled CSS Domain Modules (`assets/css/`):** Deconstructed monolithic `style.css` into 7 decoupled domain modules (`01_variables.css`, `02_base.css`, `03_header.css`, `04_chart.css`, `05_tabs.css`, `06_backup.css`, `07_modal.css`), moving component-scoped responsive media queries directly into their respective modules and eliminating trailing global style dumping grounds.
  * **14 Layered JavaScript Modules (`assets/js/`):** Restructured monolithic `app.js` into 14 decoupled modules across a strict 5-layer dependency hierarchy:
    * *Layer 1 (Foundation):* `01_store.js` (central state store & DOM cache), `02_i18n.js` (translation engine & dictionaries), `03_utils.js` (DIN 1333 math formatters & time helpers).
    * *Layer 2 (Transport & Base UI):* `04_api.js` (fault-tolerant REST client & error localization), `05_modal.js` (asynchronous glassmorphism modal system).
    * *Layer 3 (Visualization & Telemetry):* `06_chart.js` (Chart.js instance, live datasets, ring buffer, CSV/PNG exports), `07_fsm.js` (FSM state badge, system logs, actor overrides, process interlocks), `08_hud.js` (Cockpit HUD updater, TAL > 217°C, Delta T, settle/hold countdowns), `09_ws.js` (WebSocket client, 3.5s watchdog, W3C page visibility wake lifecycle).
    * *Layer 4 (Domain Controllers):* `10_tab_profiles.js` (Profile CRUD & dual table editor), `11_tab_settings.js` (Machine parameter forms, Wi-Fi security, payload validation), `12_tab_tunepid.js` (PID library tables, autotune strip, gain interpolation preview), `13_tab_backup.js` (Backup portal, orb hero stage, CRC32 ZIP generator/parser, Web OTA upload).
    * *Layer 5 (Bootstrap):* `14_app.js` (Tab switching, theme preferences, DOMContentLoaded bootstrap, and mapping of 55 window API methods).
  * **Automated Frontend Quality Guard (`tools/check_frontend.py`):** Integrated comprehensive 7-point CI linter enforcing:
    1. Zero legacy `var` declarations (enforcing `const`/`let`).
    2. Strict equality `===` and `!==` (prohibiting loose `==` and `!=`).
    3. Prohibition of dynamic evaluation (`eval()`, `new Function()`).
    4. Offline-first & zero-CDN guarantee (banning external fonts, scripts, and stylesheets).
    5. Form autocomplete protection on machine parameters and Wi-Fi credentials.
    6. Mobile touch optimization (`touch-action: manipulation`).
    7. Zero inline styles in HTML templates.
    8. 100% I18n localization key coverage against `assets/lang/de.js`.
    9. Strict Flash ROM payload budget (< 160 KB total gzipped assets, verified at ~148 KB).
  * **Atomic File Replacement Pipeline (`tools/pack_web.py`):** Upgraded build-time bundling to atomic file replacement (`.tmp` -> OS rename) for both uncompressed assets (`style.css`, `app.js`) and embedded `.gz` payloads in `components/web/build_assets/`, eliminating compilation race conditions with Ninja/CMake and preventing editor tab flickering.
  * **Multi-Client State Protection ("Rogue Auto-Reconcile Prohibition"):** Hardened `switchTab()` against silent background `exitBackup` commands when multiple browser clients browse tabs concurrently, ensuring exclusive controller maintenance states cannot be disrupted by passive client navigation.
  * **100% I18n Key Coverage (`assets/lang/de.js`):** Added 11 missing translation keys (`btn.cancel`, `ctrl.preheat_running_hint`, `modal.invalid_file_type`, `modal.invalid_settings_title`, `modal.preheat_failed`, `modal.reflow_failed`, `ota.btn_upload`, `val.invalid_json_format`, `val.missing_pid_arrays`, `val.missing_profile_name`, `val.missing_profile_steps`), achieving full coverage across all UI dialogs.

* **Embedded Web 4-Phase Connection State Machine & Cache-Busting (`assets/`, `tools/pack_web.py`)**:
  * Implemented deterministic 4-phase frontend connection status model distinguishing `OFFLINE` (`.status-unknown`, client has no Wi-Fi/network or local IDE preview), `CONNECTING...` (`.status-connecting`, active network, 0–3.5s handshake window), `OPERATIONAL` (live FSM telemetry streaming), and `DISCONNECTED` (`.status-fault`, network active but controller unresponsive > 3.5s or connection lost).
  * Added event-driven network state tracking via `window.addEventListener('offline')` and `window.addEventListener('online')` for immediate status updates.
  * Added clean WebSocket disconnect handling on page reload/navigation via `window.addEventListener('beforeunload')` (closing with code 1000).
  * Upgraded `tools/pack_web.py` with automatic version injection from `version.txt` (`style.css?v=...`, `app.js?v=...`) to eliminate stale browser cache across firmware updates.
  * Synchronized status/error log dropdown rendering to instantly reflect offline, connecting, and disconnected states without delay upon page load or toggle.
* **Multi-Core Cppcheck Static Analysis Guard (`tools/run_cppcheck.py`)**:
  * Integrated dedicated, multi-threaded Cppcheck runner (`-j`) executing control-flow and data-flow analysis across all proprietary components using `build/compile_commands.json` (achieves ZERO issues).
  * Automatically filters vendor components and exports structured reports to `cppcheck_report.txt`.
* **Cross-Platform Tooling Suite (macOS, Linux & Windows)**:
  * Upgraded `format_all.py`, `run_cppcheck.py`, `run_clang_tidy.py`, `run_host_tests.py`, and `run_tsan_test.py` with automatic OS detection (`shutil.which`, `.exe` binary extension handling, standard Windows installation paths).
  * Graceful fallback in `run_tsan_test.py` guiding Windows users to run ThreadSanitizer in WSL2 or Linux/macOS.
* **Native Host Sanitizer Test Runner (`tools/run_host_tests.py`)**:
  * Compiles and executes 222 unit tests across 12 test suites natively on the host CPU with Clang AddressSanitizer (ASan) and UndefinedBehaviorSanitizer (UBSan).
* **Multi-Core ThreadSanitizer Concurrency Guard (`tools/run_tsan_test.py`)**:
  * Stress-tests Core 0 / Core 1 synchronization (5,000 control cycles, 20,000+ telemetry queries) under Clang ThreadSanitizer (TSan), verifying ZERO data races.
* **FreeRTOS Dynamic SMP Coredump Parser & Hardware Downloader (`tools/coredump_reader.py`)**:
  * Added dynamic 340-byte SMP Task Control Block (TCB) detection on ESP32-S3 to resolve task names (`main`, `IDLE0`, `IDLE1`, `ipc0`, `esp_timer`, `ipc1`) and recent Program Counters directly from binary core dumps without requiring matching ELF SHA256 hashes or active GDB sessions.
  * Added `--fetch` (`-f`) flag to automatically download the 64 KB coredump flash partition (`0xff0000`) directly from connected ESP32-S3 hardware using `esptool.py`, automatically detecting USB serial ports and sourcing the ESP-IDF toolchain (`~/.espressif/tools/activate_idf_v6.0.2.sh`).
  * Added automated blank/erased flash detection (`0xFF` / `0x00`) with clear diagnostic status reporting when no crash or panic has occurred.
  * Added support for decoding raw Base64 serial UART core dump blocks (`CORE DUMP START` / `CORE DUMP END`).
  * Integrated interactive `--help` documentation and usage examples directly into the CLI tool.

* **Low-Level Network Buffer & Wi-Fi Jitter Tuning (`sdkconfig.defaults`)**:
  * Configured TCP Send Buffer (`CONFIG_LWIP_TCP_SND_BUF_DEFAULT = 8640`) to $6 \times \text{MSS}$ (1440 B) and matched TCP Window Size (`CONFIG_LWIP_TCP_WND_DEFAULT = 8640`), enabling buffering of 5–8 live telemetry frames during 2.4 GHz radio jitter without stalling WebSocket connections.
  * Increased Wi-Fi dynamic transmit buffers (`CONFIG_ESP_WIFI_DYNAMIC_TX_BUFFER = y`, `CONFIG_ESP_WIFI_DYNAMIC_TX_BUFFER_NUM = 48`), providing a 50% larger packet queue in internal SRAM for 802.11 Block-ACK retransmissions during workshop RF interference.

### Changed

* **Exhaustive Clean-Code Modernization & Refactoring across All 14 JavaScript Modules (`assets/js/01_store.js`..`14_app.js`)**:
  * Performed complete line-by-line audit and refactoring across all 14 JavaScript modules adhering to MISRA-adjacent safety and clean code standards:
    * `01_store.js`: Purged orphaned formatting comment; harmonized DOM cache and validation helper indentation.
    * `02_i18n.js`: Flattened 5-level nested dataset label assignment into functional array projection (`ds.forEach`).
    * `03_utils.js`: Modernized DIN 1333 `Format.round()` to use strict `Number.isFinite()` and linear guard clauses; standardized 4-space indentation.
    * `04_api.js`: Linearized `parseErrorResponse()` to eliminate nested `try/catch` ladders; added `timeoutMs` parameterization.
    * `05_modal.js`: Purged dead method `_prompt()`; added unified `Modal.close()`, `Modal.closeAll()`, and enhanced `Modal.custom()` body fallback.
    * `06_chart.js`: Optimized theme check from 60 FPS DOM query to cached `store.currentTheme`; replaced global `isFinite` with `Number.isFinite`; fixed `VALIDATION_LIMITS.MAX_HISTORY_POINTS` constant binding; linearized `restoreHistory()`.
    * `07_fsm.js`: Deduplicated `updateControlButtonsState()` booleans (`canPreheat`, `canStart`, `canTune`); linearized `syncStatusWithController()`; purged dead tracking variables (`lastObservedStateEnum`, `prevObservedState`) and EOF comments; integrated Screen Wake Lock and button debouncing.
    * `08_hud.js`: Extracted private helper `updateWaitBadge()` to eliminate 30+ lines of duplicate DOM code between Top and Bottom heaters.
    * `09_ws.js`: Linearized W3C `visibilitychange` listener into flat guard clauses with early returns; integrated wake lock re-acquisition on tab wake.
    * `10_tab_profiles.js`: Extracted `validateStep(step, i, heater)` helper; linearized schema version guard; replaced legacy `isNaN` with strict `Number.isFinite`; added button debouncing.
    * `11_tab_settings.js`: Replaced 23 instances of `isNaN()` with `!Number.isFinite()` for IEEE 754 parameter sanity; hoisted `showReconnectAlert` in `changeWifiPasswordFromSettings` (-20 lines duplication); linearized input focus selection.
    * `12_tab_tunepid.js`: Purged dead prototype `backupPidLibrary()`; extracted `validatePoint(pt, i, heater)`; hardened target temperature input with `Number.isFinite()`; added button debouncing to autotune and PID library save.
    * `13_tab_backup.js`: Purged unused `cancelOtaSelection()`; linearized file import handlers (`restorePidLibraryFromFile`, `restoreSettingsFromFile`, `importProfileFromFile`), un-indenting over 80 lines of nested logic; fixed OTA reboot modal call to `Modal.custom()`; added 60s OTA timeout and orb debouncing.
    * `14_app.js`: Refactored `switchTab()` into structured `switch (tabName)` construct; modernized input event listener with optional chaining (`e.target?.classList?.contains()`); purged orphaned exports and window bindings.
* **HTML5 & CSS Clean-Code Alignment (`assets/index.html`, `assets/css/`):**
  * `assets/index.html`: Purged 16 dead classes; replaced legacy `btn-sm` with `.btn-compact`; balanced all `<div>` wrappers; linearized inline tab navigation script.
  * `assets/css/06_backup.css`: Removed obsolete `.ota-update-*` and `.ota-dropzone*` CSS rules; added missing `.backup-badge` pill styling.
* **Web Asset Bundling & Flash ROM Budget Optimization (`tools/pack_web.py`):**
  * Bundled all refactored CSS and JS assets; uncompressed JS reduced by 5.4 KB; total compressed flash ROM payload maintained at **149.69 KB / 160 KB** (well within budget with > 10 KB safety margin).

* **Web Server & WebSocket Socket Stability Hardening (`components/web`)**:
  * Added `Connection: close` header to all static HTTP file responses (`static_file_server.cpp`) and REST API responses, ensuring client browsers immediately close transient download sockets to permanently reserve socket slots for the WebSocket telemetry stream.
  * Resized `clientFds` array in `ws_handler.cpp` from 8 to `MAX_HTTP_SOCKETS` (10), eliminating `ESP_ERR_INVALID_ARG` failures from `httpd_get_client_list` during connection handshakes.
  * Re-enabled LRU socket purging (`lru_purge_enable = true`) with 2.0-second send and receive timeouts in `web_server.cpp` to automatically reclaim dead client sockets.
  * Added disconnect check on `httpd_resp_send_chunk(...) != ESP_OK` in `system_routes.cpp` to abort telemetry history chunk streaming immediately upon client disconnection, eliminating 50+ `error in send : 128` log warnings during browser reloads.
  * Expanded `components/web/test/test_web.cpp` test suite from 11 to 21 tests (covering static file dispatch, WebSocket client tracking, REST routes, profile CRUD, OTA handling, and server lifecycle).
  * Synchronized `components/web/README.md` and `main/README.md` (updating total test count to 222 tests).
* **Thermal Physics Simulation Hardening (`components/simulation`)**:
  * Marked static input sanitizers (`sanitizePower`, `sanitizeTemperature`) with `[[nodiscard]]`.
  * Deduplicated sub-ambient clamping in `setTopTemperature()` and `setBottomTemperature()` through `sanitizeTemperature()`.
  * Expanded test suite in `test_simulation.cpp` from 9 to 10 tests (adding direct validation of sanitizer helper bounds).
  * Synchronized `components/simulation/README.md`.
* **Front-Panel Digital Input & Debounce Hardening (`components/input`)**:
  * Upgraded global debounce constant `DEFAULT_DEBOUNCE_MS` in `input_manager.hpp` to `inline constexpr` for strict C++20 ODR compliance.
  * Added `[[nodiscard]] bool InputSystemConfig::validate() const` enforcing physical pin sanity, preventing pin collisions, blocking simultaneous pull-up/pull-down conflicts, and protecting ESP32-S3 Octal PSRAM GPIOs (35-42).
  * Hardened `InputManager::begin()` with pre-flight configuration validation guard.
  * Marked consume-on-read query methods (`wasStartPressed`, `wasStopPressed`) with `[[nodiscard]]`.
  * Expanded test suite in `test_input.cpp` from 7 to 10 tests and fully integrated `run_input_tests()` into `tools/host_test/host_main.cpp`.
  * Synchronized `components/input/README.md`.
* **Unified LittleFS Storage Manager & JSON Persistence Hardening (`components/storage`)**:
  * Upgraded state query methods (`profileExists`, `fileExists`, `listProfiles`) with `[[nodiscard]]` and `const` qualifiers for strict read-only const-correctness.
  * Replaced loose boolean and null pointer checks with explicit comparisons against `nullptr` (`_mutex != nullptr`, `dir == nullptr`, `f == nullptr`, `root == nullptr`).
  * Expanded test suite in `test_storage.cpp` from 14 to 17 tests (adding atomic `.tmp` direct file I/O, empty file bounds, and runtime PID point deletion).
  * Boosted source-level line coverage in `storage_manager.cpp` to 80.4%, region coverage to 86.8%, and `storage_manager.hpp` to 100%.
  * Synchronized `components/storage/README.md`.
* **Reflow Finite State Machine Hardening & Emergency Cooling Protection (`components/fsm`)**:
  * Upgraded global timing, liquidus temperature, and step marker capacity constants in `reflow_fsm.hpp` to `inline constexpr` for C++20 ODR compliance.
  * Hardened `ReflowFSM::triggerFault()` with defensive `isHotOrUnknown` check (`std::isnan` / `std::isinf` evaluation) to guarantee automatic fan cooling activation during sensor disconnection or probe corruption faults while hot.
  * Enforced strict hardware SSR output inhibit rejection guards on `startPreheat()`, `startReflow()`, and `startAutotune()`.
  * Expanded test suite in `test_fsm.cpp` from 20 to 24 tests (covering emergency cooling on NaN/Inf, preheat inhibit rejection, reflow inhibit rejection, and autotune inhibit rejection).
  * Synchronized `components/fsm/README.md`.
* **Closed-Loop PID Regulation & Inflection Autotuner Hardening (`components/pid`)**:
  * Upgraded global timing and limit constants in `pid_controller.hpp` to `inline constexpr` for strict C++20 ODR compliance.
  * Marked diagnostic term inspection getters (`getPterm`, `getIterm`, `getDterm`, `getOutputSum`) as `[[nodiscard]]` and `const`.
  * Hardened `PIDController::setTunings()`, `setSetpoint()`, `setInput()`, and `setManualOutput()` with `std::isinf` guards and strict rejection of negative gains to eliminate positive thermal feedback loops.
  * Hardened `GainScheduler::interpolate()` and `interpolatePair()` against `NaN` and `Inf` inputs, guaranteeing deterministic fallback without unbounded arithmetic.
  * Added `NaN` and `Inf` parameter validation to `PidAutotuner::begin()` and `step()`, preventing autotuner activation with corrupted sensor readings.
  * Expanded test suites: `test_pid.cpp` to 25 tests and `test_autotuner.cpp` to 21 tests (covering infinity safety, negative tuning rejection, sTan circular buffer operations, and sTune method calculations for a total of 46 PID tests).
  * Synchronized `components/pid/README.md`.
* **Actuator Hardware & Time-Proportional Output Hardening (`components/output`)**:
  * Upgraded global time-window constants in `burst_fire.hpp` to `inline constexpr` for strict C++20 ODR safety.
  * Added `std::isinf` protection in `BurstFire::setPower()` to prevent infinite float inputs from commanding uncontrolled heating power.
  * Added `[[nodiscard]] bool OutputSystemConfig::validate() const` enforcing physical pin sanity, preventing pin collisions, and protecting ESP32-S3 Octal PSRAM GPIOs (35-42).
  * Hardened `OutputManager::setChannelPolarity()` to immediately refresh physical output levels upon runtime polarity changes.
  * Expanded `test_output.cpp` test suite from 11 to 15 unit tests (covering infinity float safety, config validation, hardware lifecycle initialization, and all-channel polarity reconfiguration).
  * Boosted source-level line coverage in `output_manager.cpp` from 63.9% to 89.3%, region coverage to 89.9%, and branch coverage to 84.4%.
  * Synchronized `components/output/README.md` test matrix.
* **Thermal & Hardware Safety Watchdog Hardening (`components/safety`)**:
  * Upgraded global safety configuration constants in `safety_watchdog.hpp` to `inline constexpr` for strict C++20 ODR compliance across translation units.
  * Added `[[nodiscard]] bool SafetyConfig::validate() const` and defensive input validation guard in `SafetyWatchdog::updateConfig()` rejecting NaN or logically inverted limits.
  * Hardened format specifier matching in `snprintf` for heater failure logging (`%u` with `static_cast<unsigned int>`) and added null pointer guard in `tripFault()`.
  * Symmetrically expanded the unit test suite in `test_safety.cpp` from 13 to 21 tests (adding bottom-channel undertemp, disconnect, IC hardware fault, stuck SSR, no-rise, NaN protection, sustained latched fault inhibit, and config validation).
  * Boosted source-level line coverage in `safety_watchdog.cpp` from 77.8% to 96.3%, region coverage to 92.9%, and branch coverage to 84.0%.
  * Synchronized `components/safety/README.md` test table to reflect all 21 test cases.
* **Configuration String Corrections (`components/config`)**:
  * Corrected temperature boundary error message strings in `machine_config.cpp` from `30..300°C` to `20..300°C` to strictly match `Limits::MIN_TEMPERATURE = 20.0f`.
* **Clean-Code Architecture & Driver Refactoring (`components/sensor`)**:
  * Refactored `MAX31856::read()` to 100% linear Guard Clauses, flattening nested `if/else` decision trees and eliminating redundant branch assignments.
  * Decoupled responsibilities into dedicated, testable private helper methods (`isPorCondition`, `handlePorRecovery`, `notifyPorRestoredIfPending`, `processFaultStreak`, `isTemperatureSane`, `updateEmaFilter`).
  * Deduplicated hardware boot-time POST SPI pattern toggle logic into a data-driven `std::array` loop.
  * Formally codified Clean-Code & Control-Flow guidelines in `AGENTS.md` (linear guard clauses, branch hoisting, edge-triggered logging, CCN $\le$ 8).
  * Synchronized `components/sensor/README.md` to fully document all 41 unit tests.
* **Zero-Warning MISRA C++:2023 & C++ Core Guidelines Compliance (`refactor(core)`)**:
  * Provided explicit constructors for `BurstfireTaskContext`, `WebTaskContext`, and `InputTaskContext` in `main/include/tasks/` to guarantee reference binding in member initialization lists (`cppcoreguidelines-pro-type-member-init`).
  * Enforced uniform value-initialization (`{}`) across domain aggregate structs (`ReflowProfile`, `PidLibrary`, `MachineSettings`, `SystemContextData`, `TelemetryData`).
  * Enforced logical const-correctness per MISRA C++:2023 Rule 10.3: Marked hardware-modifying setters (`setSsrTop`, `setSsrBottom`, `setFan`, `setLamp`, `setBuzzer`, `setInhibit`, `setSimulationMode`, `recordStepMarker`) non-const via `// NOLINTNEXTLINE(readability-make-member-function-const)`.
  * Adopted Modern C++20 algorithms & utilities: Replaced mixed-signed comparison with `std::cmp_less` in `QuickPID.cpp`, and updated PID library sorting to `std::ranges::sort` in `reflow_fsm.hpp`.
  * Marked `WifiManager::saveCredentialsToNvs()` as `const` with `[[nodiscard]]` and validated return status in callers.
* **Root Clang-Tidy Hardening (`.clang-tidy`, `tools/run_clang_tidy.py`)**:
  * Suppressed flawed `cppcoreguidelines-init-variables` (which violates C++ Core Guideline ES.20 on computed const initializers) and `readability-redundant-member-init` with documented architectural rationales.
  * Enhanced `run_clang_tidy.py` to strip GCC-specific cross-compiler flags, add picolibc/Xtensa system headers, and filter ESP-IDF vendor noise.
* **Documentation Synchronization Across All Subsystems**:
  * Synchronized total firmware unit test counts to 222 tests natively executable on host in `main/README.md`.
  * Corrected WebSocket telemetry broadcast period documentation to 2 Hz (500 ms) in `components/web/README.md` and `ws_handler.hpp`.

### Fixed

* **Modular JavaScript IDE Syntax & Prettier Compatibility (`assets/js/`, `tools/pack_web.py`)**:
  * Resolved `SyntaxError: Unexpected token` during IDE linting and Prettier formatting of individual modules: decoupled the outer IIFE wrapper from `01_store.js` and `14_app.js` into structured namespace assignment (`window.ReflowApp = window.ReflowApp || {}; Object.assign(ReflowApp, ...)`).
  * Relocated the production closure wrapper into `tools/pack_web.py` to automatically wrap the concatenated release bundle `assets/app.js` in an IIFE `(function () { "use strict"; ... })();` at build time, ensuring all 14 individual source modules are 100% syntactically self-contained while preventing global namespace leaks in production.
* **PID Library Warning Banner Visibility Logic (`assets/js/12_tab_tunepid.js`)**:
  * Fixed inverted visibility logic in `updatePidLibraryDisabledBanner()`: the disabled-warning banner (`#tunepid-disabled-banner`) was erroneously hidden when PID library interpolation was turned off and displayed when enabled due to an inverted boolean toggle condition (`classList.toggle('u-hidden', Boolean(store.pidLibraryEnabled))`).
* **Hardware Boot-Time Route Test Isolation (`components/web`)**:
  * Gated mock-dependent HTTP static file route unit tests (tests 13–21 in `test_web.cpp`) behind `#ifndef ESP_PLATFORM`, eliminating the null-pointer `StoreProhibited` crash (`req.aux == nullptr` at `0x420780dd`) during boot-time hardware POST tests while maintaining full 222-test coverage on host builds.
* **WebSocket Connection Stability & HTTP Socket Saturation (`components/web`, `assets`)**:
  * Added explicit `Connection: close` response header on static web assets (`static_file_server.cpp`), captive portal probes, and JSON history endpoints, eliminating browser HTTP/1.1 Keep-Alive socket hoarding and keeping 9 of 10 socket slots immediately free for WebSocket and new requests.
  * Synchronized compile-time socket limit constant `MAX_HTTP_SOCKETS = 10` across `web_server.cpp` and `ws_handler.cpp`, fixing the buffer size mismatch in `httpd_get_client_list()` (`clientFds` size 8 vs `max_open_sockets` 10) that previously triggered `ESP_ERR_INVALID_ARG` and stalled telemetry broadcasts.
  * Re-enabled LRU socket purging (`lru_purge_enable = true`) with faster 2-second send/receive timeouts to immediately recycle stale HTTP sockets upon rapid browser refresh without rejecting new connections (`error in accept (128)`).
  * Added defensive early exit in `system_routes.cpp` (`getHistoryHandler()`) aborting chunked streaming upon client disconnect, eliminating bursts of 50+ `error in send : 128` socket warnings.
  * Hardened frontend WebSocket lifecycle in `assets/app.js`: registered `beforeunload` graceful socket teardown (`ws.close(1000)`), implemented 3-phase badge state machine with 1.5-second neutral grace period avoiding instant false-alarm red badges on page load, and capped reconnection backoff.
  * Added silent `204 No Content` handlers in `static_file_server.cpp` for background OS sync probes (`/time/`, `/upd/`, `/eupd/`), stopping connection retry storms and 404 log flooding from connected Apple and Windows devices.
* **Web UI Theme & Settings Stale Reversion on Tab Switches (`components/web`, `assets`)**:
  * Synchronized `ApiContext::settings` directly in RAM upon theme changes in `postThemeHandler` and updated `getSettingsHandler` and `getThemeHandler` to serve live configurations from RAM instead of reading stale flash files during active processes.
  * Implemented deferred settings flash persistence via Core 0 `web_task` (`pendingSettingsSave`), safely committing in-flight UI theme changes to Flash after an active process returns to IDLE.
* **Core 1 Flash I/O Elimination & Real-Time Isolation (`main`, `components/storage`)**:
  * Introduced `applySettingsToSubsystems()` in `AppController` and eliminated all blocking LittleFS flash reads on Core 1 in `control_task.cpp` (`DONE -> IDLE`, `PREHEAT`, `AUTOTUNE`, `RELOAD_SETTINGS`), guaranteeing 0 ms SPI bus jitter during PID control.
  * Implemented an in-memory Reflow Profile Cache (`_profileCache`) in `StorageManager`, serving profile lists and profiles directly from RAM without LittleFS disk reads during runtime tab switches and active heating runs.
* **Defensive Union Zeroing (`components/web`)**:
  * Added `std::memset(&wifi_config, 0, sizeof(wifi_config))` in `wifi_manager.cpp` ensuring all union bytes are safely cleared before passing to ESP-IDF Wi-Fi driver.
* **Dead Code & Allocation Optimizations (`components/web`)**:
  * Fixed unsigned boundary check `req->content_len <= 0` to `== 0` in `ota_routes.cpp`.
  * Replaced redundant heap reallocations in `static_file_server.cpp` with in-place `uriClean.resize(qPos)`.
* **Wi-Fi SoftAP Password Route Mismatch in Web UI (`components/web`, `assets/app.js`)**:
  * Resolved endpoint mismatch where the Settings UI tab called non-existent `POST /api/settings/wifi` instead of the canonical backend endpoint `POST /api/security/wifi`.
  * Unified `app.js` to use `POST /api/security/wifi` across both the settings tab and onboarding dialogs.

---

## [1.0.0-beta.4] - 2026-10-20

### Added

* **Zero-Warnings Policy & Compiler Hardening Matrix (`cmake/strict_warnings.cmake`)**:
  * Established a centralized hardening matrix (`target_enable_strict_warnings`) enforcing `-Wall -Wextra -Werror -Wconversion -Wshadow -Wnull-dereference -Wdouble-promotion -Wformat=2 -Woverloaded-virtual -Wnon-virtual-dtor -Wcast-align -Wlogical-op -Wduplicated-cond -Wduplicated-branches -Wunused-result` and `-D_FORTIFY_SOURCE=2`.
  * Enforced `-Werror` across `main` and all 10 components (including `QuickPID-3.1.9_Library` and `sTune-2.4.0_Library`) with 100% clean builds.
* **Hardware Stack Smashing Protection (`sdkconfig.defaults`)**:
  * Activated `-fstack-protector-strong` via `CONFIG_COMPILER_STACK_CHECK_MODE_STRONG=y` and `CONFIG_STACK_CHECK_STRONG=y` in both application image and bootloader.
* **Clang-Tidy Static AST Analysis Setup (`.clang-tidy`)**:
  * Created project-wide `.clang-tidy` ruleset based on SEI CERT C++, MISRA C++:2023 principles, Bugprone, Modernize, Performance, and C++ Core Guidelines with automated `idf.py clang-check` execution.
* **Type-Safe JSON Configuration Parsing (`components/web`)**:
  * Refactored settings parsing in `rest_api.cpp` using type-safe lambda helpers (`parseBool`, `parseString`, `parseFloat`, `parseUint32`, `parseUint8`), eliminating `bugprone-assignment-in-if-condition` and unsafe C-style casts.
* **Integer Arithmetic & Narrowing Conversion Fixes (`components/sensor`)**:
  * Fixed Cold Junction 16-bit register assembly in `max31856.cpp` using well-defined `uint16_t` bitwise shifts and explicit `int16_t` casts.
  * Corrected unsigned sign-extension literals in `test_sensor.cpp`.
* **Zero Double-Promotion Hardening Across All Layers**:
  * Explicitly typed float parameters in `ESP_LOG` / `printf` calls across `app_controller.cpp`, `control_task.cpp`, `reflow_fsm.cpp`, `sTune.cpp`, `pid_autotuner.cpp`, `safety_watchdog.cpp`, `storage_manager.cpp`, `rest_api.cpp`, and `ws_handler.cpp` to prevent software FPU emulation penalties.

* **UI & Hardware Parity for Fault Reset (`feat(ui,web,main)`)**:
  * Dynamically transformed the web UI Stop button into a high-visibility yellow "Reset Fault" button while the controller is in `FAULT` state.
  * Routed UI fault reset requests through `resetFault` control action, invoking `app->getSafety().reset()` and `app->getFsm().resetFault()` to release the hardware SSR inhibit synchronously.
  * Added backend fallback mapping `'stop'` commands to `resetFault` when in `FAULT` state to mirror physical STOP button semantics.
* **Fault State Settings Recovery (`components/web`, `components/safety`, `main`)**:
  * Enabled modification and saving of machine settings and PID library points during `FAULT` state in both the REST API and web UI.
  * Dispatched `RELOAD_SETTINGS` immediately to Core 1 in `FAULT` state, allowing operators to fix invalid thresholds, cold-junction offsets, or disable the safety watchdog without being locked out.
  * Enabled settings JSON file restoration while in `FAULT` state for swift configuration recovery.
* **Factory Default Profile Overwrite Protection (`components/storage`, `components/web`, `assets`)**:
  * Enforced server-side write protection blocking attempts to overwrite `factory-profile.json` with `HTTP 403 Forbidden` across LittleFS `StorageManager::saveProfile()` and REST API `POST /api/profiles`.
  * Added client-side pre-validation in `app.js` with localized dialogs guiding users to save copies under custom names.
* **Automatic PID Tuning Point Sorting (`components/fsm`)**:
  * Automatically sorts PID tuning libraries ascending by temperature (`std::sort`) upon loading or runtime updates in `ReflowFSM::setPidLibrary()`.
* **Configurable Passive/Natural Cooling (`components/config`, `components/fsm`, `assets`)**:
  * Lowered `MIN_FAN_DURATION_S` limit from 10s to 0s, allowing operators to disable the automatic cooling fan completely.
  * In passive cooling mode (`fanCoolingDurationS = 0`), the fan remains OFF during `COOLING`, allowing the PCB to cool naturally until reaching `coolingSafeTemp` before transitioning to `DONE` (manual fan override remains available at all times).
* **High-Visibility Test Failure Diagnostics (`main/CMakeLists.txt`, `main/src/test_runner.cpp`)**:
  * Implemented linker wrap interceptor (`-Wl,--wrap=UnityDefaultTestRun`) catching test failures in real-time across all 11 modules and emitting bold purple/magenta (`\033[1;35m`) failure markers (`>>> [UNIT TEST FAILED] <test_name> <<<`) directly beneath failing assertions.
  * Restored clean, uncolored white text for all passing tests to prevent terminal log clutter, and aligned boot test failure banners to pixel-perfect 60-character symmetry.
* **Modular REST API Routing Architecture (`components/web`)**:
  * Decoupled monolithic `rest_api.cpp` into dedicated route controllers (`ControlRoutes`, `ProfileRoutes`, `OtaRoutes`, `SystemRoutes`) sharing an encapsulated `ApiContext`.
* **Static Asset Cache-Busting & Long-Term Caching (`components/web`, `tools/pack_web.py`)**:
  * Implemented automated version-based query string injection (`?v=<version>`) during packaging for CSS, JS, and dynamically loaded language bundles (`/lang/de.js`).
  * Configured HTTP cache header `Cache-Control: public, max-age=604800, immutable` (7 days) for static assets while enforcing `no-cache, no-store, must-revalidate` for `index.html`.
* **Decoupled FSM Subsystems (`components/fsm`)**:
  * Extracted `StepRunner` (`step_runner.cpp` / `.hpp`) for discrete profile step tracking, progress calculation, and duration advancement.
  * Extracted `CoolingController` (`cooling_controller.cpp` / `.hpp`) for automated fan cooling curves and natural convection management.
* **Dedicated JSON Serialization Engine (`components/storage`)**:
  * Separated `JsonSerializer` (`json_serializer.cpp` / `.hpp`) from LittleFS file I/O `StorageManager`, isolating cJSON parsing, string generation, and domain mapping.
* **Thermal Physics Simulator Implementation (`components/simulation`)**:
  * Extracted `ThermalSimulator` implementation from header-only into `thermal_simulator.cpp`, incorporating IEEE 754 NaN/Inf input sanitization and automatic ambient temperature self-healing.
* **Decoupled PID Gain Scheduling (`components/pid`)**:
  * Isolated gain scheduling logic into `GainScheduler` (`gain_scheduler.hpp`) and decoupled autotuning pipeline.
* **Decoupled Task Context Architecture (`main`)**:
  * Implemented Principle of Least Privilege across dual-core FreeRTOS tasks: introduced dedicated context structures (`BurstfireTaskContext`, `InputTaskContext`, `WebTaskContext`) providing only strictly required subsystem pointers.
* **AI Agent Guidelines & Project Rule Enforcement (`AGENTS.md`)**:
  * Established persistent guidelines defining C++20 conventions, dual-license SPDX rules for third-party libraries, and toolchain verification requirements.
* **Automated Comment Hierarchy Linter (`tools/check_code_style.py`)**:
  * Integrated `readability-comment-style` check validating strict 79-character width for `// ===` section dividers and forbidding arbitrary dashed (`// ---`) divider lines.
* **Dynamic Cross-Platform Clang-Format Discovery (`tools/format_all.py`)**:
  * Replaced hardcoded paths with automatic discovery supporting system PATH, ESP-IDF tools directory (`~/.espressif/tools/esp-clang/`), Unix/Homebrew paths, and Windows environments.

### Changed

* **Comprehensive IEEE 754 NaN & Infinity Immunity Across All Layers**:
  * **FSM & PID Gain Scheduling (`components/fsm`, `components/pid`)**: Added zero-division protection in `interpolatePidGains()` when $\Delta T \le 0.001^\circ\text{C}$; NaN/Inf guards on setpoints, inputs, and tunings; instant abort of autotuning with 0.0% power on sensor NaN.
  * **Actuator & Power Drivers (`components/output`)**: `BurstFire::setPower()` forces 0.0% power when encountering NaN or Inf values to prevent runaway heating.
  * **Thermal Simulator (`components/simulation`)**: Sanitized heater power inputs against NaN, Inf, and negative values with $[0.0, 100.0]$ clamping and ambient floor clamps.
  * **Web Telemetry Stream (`components/web`)**: Formats non-finite numbers (NaN/Inf) as JSON `null` to comply with RFC 8259; guarded integer rounding and telemetry charts against NaN crashes.
  * **Domain Validation Models (`components/config`)**: Added `std::isnan` guards across all configuration structures (`MachineSettings`, `ReflowProfile`, `PidLibrary`).
* **Concurrency & Multicore Thread-Safety Hardening**:
  * Converted `SafetyWatchdog::_fault` to `std::atomic<SafetyFault>` with `memory_order_relaxed` for lock-free, race-free multi-core access.
  * Converted all actuator state flags (`_ssrTopState`, `_ssrBottomState`, `_fanState`, `_lampState`, `_buzzerState`) in `OutputManager` to `std::atomic<bool>`.
  * Enforced recursive mutex locking across all public storage helpers (`readTextFile`, `writeTextFileAtomic`, `fileExists`).
* **Telemetry Capacity & Formatting Enhancements**:
  * Doubled `MAX_STEP_MARKERS` from 10 to 20 to comfortably accommodate full dual-heater profiles (10 top + 10 bottom steps).
  * Stripped ANSI terminal escape color codes from WebSocket log buffer and expanded log entry capacity to 384 bytes with UTF-8 preservation.
* **Documentation Synchronization**:
  * Synchronized architectural `README.md` files across all 11 firmware components to reflect recent audit findings, register maps, and thread-safety models.
* **Relaxed PID Library Validation for Empty State (`components/config`, `assets/app.js`)**:
  * Updated `PidLibrary::validate()` and frontend `validatePidLibraryPayload()` to allow empty point libraries, enabling operators to save empty libraries while the FSM cleanly falls back to `MachineSettings` baseline gains.
* **Standardized Code Comment Hierarchy Across All Components**:
  * Replaced all ad-hoc dashed divider lines (`// ---`) with clean, numbered step comments (`// 1.`, `// 2.`) or standard 80-column section dividers (`// ===...===`) across `app_controller.cpp`, `input_task.cpp`, `thermal_simulator.cpp`, and other units.
* **Asynchronous Parallel Delta-Sigma Priming (`components/sensor`, `main`)**:
  * Parallelized initial MAX31856 thermocouple conversions across Top and Bottom channels during POST bootstrap, eliminating ~160 ms of serial blocking delay at startup.
* **Modernized C++20 Callback Signatures & Atomic Semantics (`components/input`, `components/output`)**:
  * Standardized input callbacks on `const ButtonCallback&` / `const SwitchCallback&` to eliminate unnecessary `std::function` copies.
  * Employed `std::exchange` for atomic consume-on-read latch clearing in button edge detectors.
* **MAX31856 ESP32-S3 SPI Bus Timings & Brownout Resilience (`components/sensor`)**:
  * Configured hardware CS timing delays: `cs_ena_pretrans = 2` (2 SPI bit-cycles = 10 µs leading delay before SCLK) and `cs_ena_posttrans = 2` (2 SPI bit-cycles = 10 µs trailing delay after SCLK) at 200 kHz, safely exceeding the 100 ns datasheet setup/hold requirements ($t_\text{CSS}$, $t_\text{CSH}$) across all breakout board wiring variants.
  * Removed legacy `input_delay_ns = 80` (reset to 0 ns), which was an artificial workaround for classic ESP32 timing issues and unnecessary/inappropriate for the ESP32-S3 GPSPI bus at 200 kHz.
  * Added brownout recovery retry logic in `MAX31856::init()`: retries hardware initialization up to 3 times with 50 ms delays to allow internal voltage rails to stabilize on boards with marginal power supply decoupling.
  * Synchronized `components/sensor/README.md` to reflect these exact ESP32-S3 GPSPI timing specifications.
* **Dual MIT / AGPL-3.0-or-later SPDX Compliance**:
  * Verified and locked dual-license SPDX headers across `QuickPID-3.1.9_Library` and `sTune-2.4.0_Library` (`.cpp`, `.hpp`, and `CMakeLists.txt`).

### Fixed

* **Test Assertion Sync for Empty PID Library (`components/web/test/test_web.cpp`)**:
  * Synchronized unit test assertion in `test_web_domain_model_range_validations` with relaxed `PidLibrary::validate()` rules allowing empty point libraries.
* **Process Start Safety Interlocks (`components/fsm`, `components/web`, `main`)**:
  * Hardened `ReflowFSM::startPreheat()` and `startAutotune()` against starting when hardware outputs are inhibited.
  * Blocked Preheat, Reflow, and Autotune execution in `control_task` and REST API if `app->getSafety().hasFault()` is active.
  * Ensured `hasFault()` respects `enableSafetyWatchdog` bypass in `SafetyWatchdog`.
* **Obsolete ESP-IDF v6 Coredump Configuration Cleanup (`sdkconfig.defaults`)**:
  * Removed deprecated `CONFIG_ESP_COREDUMP_DATA_FORMAT_ELF=y` option; ESP-IDF v6.0.2 / v5.2+ retired the legacy binary coredump choice and produces ELF coredumps unconditionally when `CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH=y` is set.
* **Sensor Fault Log Flooding (`components/sensor`)**:
  * Implemented state-change edge detection (`_faultLogged`) in `sensor::MAX31856` to prevent repetitive 5 Hz console log spam during persistent sensor detachments or hardware faults.
* **Web Frontend Response Stream Consumption Bug (`assets/app.js`)**:
  * Fixed `apiRequest()` to buffer response text before JSON parsing, resolving a `TypeError: body stream already read` crash when receiving non-JSON HTTP 4xx/5xx error payloads.
* **MAX31856 Driver Optimization & Cleanups (`components/sensor`)**:
  * Removed dead private `getLatest()` method and redundant cache assignments.
  * Added SPI write verification and register readback checks for CJTO and threshold registers.
* **Input Hardware Pin Configuration Guard (`components/input`)**:
  * Prevented contradictory GPIO pull-up and pull-down configurations in `InputManager::initChannel()`.
* **Storage Lifecycle & Boundary Guards (`components/storage`)**:
  * Enforced `!_mounted` checks across all LittleFS storage operations.
  * Rejected profile saving with empty filenames to prevent directory target corruption.
  * Added validation fallback to clean defaults when loading corrupted `MachineSettings`.
* **Clang-Tidy Modernization & Math Parentheses in Third-Party Libraries (`components/QuickPID-3.1.9_Library`, `components/sTune-2.4.0_Library`)**:
  * Modernized constructors to `= default;` and eliminated redundant member initializers (`modernize-use-equals-default`).
  * Added explicit parentheses to mathematical formulas in `sTune::GetKi()`, `sTune::GetKd()`, and `QuickPID` to resolve `readability-math-missing-parentheses`.
* **Missing Source Registration in Simulation CMake (`components/simulation/CMakeLists.txt`, `README.md`)**:
  * Registered `thermal_simulator.cpp` under component `SRCS` and aligned architectural documentation after extraction from header-only.

### Known Issues

* **Wi-Fi SoftAP Password Modification in Web UI (`POST /api/security/wifi`)**:
  * Changing the Wi-Fi password through the Web UI Security settings tab does not work due to an endpoint mismatch in `app.js` (`POST /api/settings/wifi` called instead of `POST /api/security/wifi`). The factory default Wi-Fi password (`reflow123`) remains active.

---

## [1.0.0-beta.3] - 2026-10-11

### Added

* **LittleFS Flash Wear-Leveling & Storage Quota Protection (`components/storage`)**:
  * Implemented real-time flash wear-leveling monitoring in `StorageManager`: queries partition usage before write operations (`esp_littlefs_info`).
  * Enforced dual-threshold safeguards: `STORAGE_WARN_PERCENT = 80%` (advisory warning log) and `STORAGE_MAX_PERCENT = 90%` (hard write block for new files, while preserving atomic updates of existing files).
  * Exposed live storage metrics (`totalBytes`, `usedBytes`, `freeBytes`, `usedPercent`, `wearLevelingWarning`, `storageLimitReached`) under the `storage` telemetry object in `GET /api/status`.
  * Added frontend localized error handling with `localizeApiError()` in `app.js` and German translation key `modal.storage_limit_rejected` in `assets/lang/de.js`.
  * Added unit test #12 (`test_storage_wear_leveling_limits`) in `components/storage/test/test_storage.cpp`.
* **Component Architecture Documentation & Audit Standardization**:
  * Added dedicated architectural `README.md` documents across all firmware components:
    * `components/config`: Central limits, compile-time timing, pin mappings, and build-system configuration.
    * `components/fsm`: Dual-channel hierarchical state machine, emergency latching, profile execution, and state transitions.
    * `components/input`: 50 Hz hardware switch debouncing, short/long-press detection, and master overrides.
    * `components/output`: Zero-crossing burst-fire PWM, hardware polarity inversion, and dual safety/simulation lockouts.
    * `components/pid`: C++20 port of QuickPID (P-on-M / P-on-E, integral windup guards) and sTune autotuner.
    * `components/QuickPID-3.1.9_Library` & `components/sTune-2.4.0_Library`: Upstream library wrapper documentation.
    * `components/safety`: Real-time hazard detection matrix, stuck SSR inversion, and dynamic PCB plateau bypass.
    * `components/sensor`: MAX31856 datasheet compliance, register math, SPI bus timings, and brownout auto-recovery.
    * `components/simulation`: Dual-channel lumped-parameter thermal simulator with ambient coupling and noise modeling.
    * `components/storage`: LittleFS wear-leveling quotas, atomic staging, schema migration, and factory profile protection.
    * `components/web`: Asynchronous HTTP 1.1 daemon, 5 Hz WebSocket telemetry, zero-copy ROM flash assets, captive portal DNS, and browser OTA.
    * `main`: Master application entry point, 8-phase boot pipeline, POST diagnostics, and dual-core FreeRTOS task coordinator.
* **Simulation Mode Hardware Safety Lockout (`OutputManager::setSimulationMode`)**:
  * Enforced driver-level hardware lockout in `OutputManager`: when simulation mode is active (`_simulationMode`), physical SSR control outputs (Top and Bottom) are strictly forced OFF and all activation requests are ignored.
  * Added lock-free `std::atomic<bool> _simulationMode` with unit test `test_output_simulation_mode()` in `components/output/test/test_output.cpp`.
  * Synchronized simulation state across `AppController::begin()`, `reloadSettingsAndPidLibrary()`, and `burstfire_task.cpp` to eliminate bench hazards during dry runs.
* **MAX31856 In-Flight Power-On Reset (POR) & Brownout Auto-Recovery**:
  * Expanded cyclic sensor read to a 16-byte atomic burst (`0x00` CR0 through `0x0F` SR).
  * Implemented real-time detection of unexpected hardware resets (CR0 CMODE=0 / MASK=0xFF) with automatic in-flight re-initialization of configuration and threshold registers without requiring an MCU restart.
  * Added unit test #20 for POR detection in `components/sensor/test/test_sensor.cpp`.
* **Lock-Free Single-Writer Double-Buffered Sensor & Telemetry Mailbox**:
  * Implemented `AppController::SensorSnapshot` double-buffered mailbox using `std::atomic<uint8_t>` with acquire/release memory semantics.
  * Established `control_task` on Core 1 as the exclusive SPI bus master (Single-Writer), completely eliminating cross-core bus contention.
  * `safety_task` now consumes consistent snapshots without unsynchronized cross-task reads or mutex locking.
  * Propagated sensor health flags (`topSensorOk`, `bottomSensorOk`) through `SystemContextData` to WebSocket telemetry.
* **Release Binary Build Automation (`tools/build_factory_bin.py` & `CMakeLists.txt`)**:
  * Integrated automated generator script for monolithic 16 MB factory images (`firmware-v<version>.bin`, flash at offset `0x0`) and compact OTA application binaries (`ota-update-v<version>.bin`).
  * Bound to CMake via custom target `factory_bin ALL`, automatically producing production-ready release binaries on every build.
  * Added automatic CMake reconfiguration dependencies (`CMAKE_CONFIGURE_DEPENDS`) for web assets and `version.txt`.
* **Standalone ESP32-S3 Core Dump Inspector (`tools/coredump_reader.py`)**:
  * Created Python utility to decode and inspect ESP32-S3 ELF core dumps.
  * Parses FreeRTOS task lists, stack frames, CPU registers (PC, PS, A0-A15), and crash causes.
* **Diagnostics & Stack Hardening in `sdkconfig.defaults`**:
  * Enabled FreeRTOS Canary Stack Overflow Detection (`CONFIG_FREERTOS_CHECK_STACKOVERFLOW_CANARY=y`).
  * Increased main task boot stack to 8192 bytes (`CONFIG_ESP_MAIN_TASK_STACK_SIZE=8192`) to accommodate dual-sensor setup and storage mounting.
  * Enabled serial terminal ANSI colors (`CONFIG_LOG_COLORS=y`).

### Changed

* **Control Loop & Thermal Simulation Unified to 5 Hz (200 ms)**:
  * Unified central `config::Timing::CONTROL_LOOP_PERIOD_MS = 200` (5 Hz) across `control_task`, PID controllers, FSM runner, and `ThermalSimulator`.
  * Matches the MAX31856 4-sample continuous conversion cycle (160 ms), eliminating derivative sampling jitter and artificial zero-delta spikes.
* **MAX31856 Timing & Hardware Sequencing Hardening**:
  * Set SPI clock speed to 200 kHz with `cs_ena_posttrans=1` (5 µs) and `input_delay_ns=80` (tCDD).
  * Robust register sequencing (modeled after the official MAX31856 reference driver): force CMODE=0 before modifying CR1 or filter notch registers to prevent ADC state machine glitches.
  * Added dynamic `conversionTimeMs()` calculation following datasheet Table 2.
  * Optimized startup priming with parallel dual-sensor initialization, saving ~340 ms boot time.
  * Added post-initialization `verifyConfig()` readback (`0x00`..`0x09`) with verification logging.
* **ESP-IDF v6.0.2 & ESP32-S3 N16R8 Best-Practice Optimization**:
  * Set CPU clock to 240 MHz (`CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ_240=y`).
  * Flash mode configured to DIO @ 80 MHz (`CONFIG_ESPTOOLPY_FLASHMODE_DIO=y`).
  * Octal PSRAM configured to OPI DDR @ 80 MHz with 64-byte cache alignment and `CONFIG_SPI_MASTER_IN_IRAM=y`.
  * Increased HTTP server buffer limits (`CONFIG_HTTPD_MAX_REQ_HDR_LEN=2048`, `CONFIG_HTTPD_MAX_URI_LEN=1024`, `CONFIG_HTTPD_ERR_RESP_NO_DELAY=y`).
* **Web Telemetry & REST API Refactoring**:
  * Centralized hardware diagnostic fields and reset reasons exclusively under the nested `post` object in `GET /api/status`.
  * Implemented delta log streaming with atomic sequence tracking (`s_logSequence`) in WebSocketHandler, reducing idle bandwidth by ~70%.
  * Dispatched runtime settings updates via `FsmCommandType::RELOAD_SETTINGS` on Core 1 in IDLE, preventing race conditions.
* **Frontend UI Fault Tolerant Rendering**:
  * Updated `app.js` to render `--` on temperature badges, ramp rate, and Delta T during sensor faults.
  * Prevented plotting corrupted 0.0°C readings on the live chart during sensor disconnects.
  * Implemented O(1) DOM element cache (`_domCache`) eliminating DOM queries during 2 Hz rendering.
  * Removed deprecated button debounce configurations across config models, REST payloads, storage serializers, and UI.
* **Web Asset Packaging (`tools/pack_web.py`)**:
  * Added target directory cleanup prior to asset compression, preventing orphaned files and duplicates.

### Fixed

* **MAX31856 Spinlock Removal & Register Hardening**:
  * Removed all `portENTER_CRITICAL` spinlocks from MAX31856 driver; concurrency is handled via Single-Writer architecture in `control_task`.
  * Protected `_faultStreak` counter against `uint8_t` overflow wrapping past 255 (unit test #19).
  * Fixed undefined behavior in `writeThresholds()` with `std::clamp` and `std::round`.
  * Masked reserved LTCBL bits [4:0] with `0xE0` and added register map boundary checks.
  * Removed `clearFaultRegister()` from cyclic read to prevent register race conditions.
  * Gated EMA filter seeding on `rawFault == 0` to prevent corrupt initial baseline.
* **Web Server Logger Hook Recursion & Stack Corruption**:
  * Fixed Xtensa `va_list` reuse corruption by adding `va_copy` and `va_end` in `customLogHook`.
  * Added `xPortInIsrContext()` bypass and `std::atomic<bool>` CAS re-entrancy lock to prevent logging deadlocks.
  * Hardened WebSocket log buffer with `std::try_to_lock` to avoid blocking network tasks.
  * Removed custom `close_fn` in `web_server.cpp` to prevent double-free crashes during HTTP/WebSocket connection teardown.
* **HTTP 431 / 400 Bad Request Errors**:
  * Increased HTTP header buffer to 2048 bytes, resolving browser header truncation and connection drops.

### Security

* **Storage Flash Quota Denial-of-Service Protection**:
  * LittleFS write operations block creation of new files once partition utilization reaches 90% (`STORAGE_MAX_PERCENT`), preventing complete flash exhaustion, wear-leveling degradation, or file system corruption from malicious or runaway profile uploads.
* **Actuator Hardware Simulation Lockout**:
  * Actuator signals for Top and Bottom SSRs are strictly intercepted and suppressed at the hardware abstraction layer (`OutputManager`), eliminating physical heater activation risk during dry runs.
* **Atomic Safety & Lockout Flags**:
  * Converted `OutputManager::_inhibit` and `_simulationMode` to `std::atomic<bool>` for instant lock-free cross-core safety lockout.


---

## [1.0.0-beta.2] - 2026-10-04

### Added

* **Comprehensive Dual-Core Task Watchdog Timer (TWDT)**:
  * Integrated explicit task watchdog registration (`esp_task_wdt_add`) and cyclic feeding (`esp_task_wdt_reset`) across all 5 FreeRTOS application tasks on Core 0 (`input_task`, `web_task`) and Core 1 (`safety_task`, `burstfire_task`, `control_task`).
  * Explicitly persisted TWDT configuration in `sdkconfig.defaults` (5-second timeout, Core 0 & Core 1 monitoring).
* **Hardware Cold-Junction Temperature Offset (`CJTO`)**:
  * Implemented MAX31856 register `0x09` (`CJTO`) writing in `sensor::MAX31856::writeThresholds()`.
  * Dynamically bound `topCjOffset` and `bottomCjOffset` from `MachineSettings` to both thermocouple ICs at boot and runtime reload.
* **Safety Watchdog Bypass Toggle (Testbench/Tuning Mode)**:
  * Added `enableSafetyWatchdog` boolean field to `MachineSettings`, persisted in `settings.json`.
  * `safety_task.cpp` completely skips all watchdog checks when the field is `false`, allowing safe PID autotuning on DC testbench setups.
  * UI toggle exposed in the Settings tab; active bypass indicated by a pulsing `⚠️ SAFETY BYPASSED` badge in the navigation bar.
  * Badge state is now driven exclusively from `/api/settings` (loaded on page load and settings save) — no longer sourced from the 2 Hz WebSocket stream.

### Changed

* **MAX31856 Atomic 6-Byte Burst Read**:
  * Optimized temperature, cold-junction, and fault status acquisition into a single atomic SPI burst transfer (`0x0A`..`0x0F`), eliminating data tearing and reducing SPI bus transaction overhead to $< 50\,\mu\text{s}$.
* **Hardware Register Limit Synchronization**:
  * Aligned cold-junction calibration offset boundaries in `machine_config.hpp`, `index.html`, and `app.js` to the physical 8-bit signed register limits of the MAX31856 ($-8.0^\circ\text{C} \dots +7.9^\circ\text{C}$).
* **Dynamic Constructor PID Initialization**:
  * Replaced hardcoded default PID parameters in `AppController` with central values from `config::MachineSettings`.
* **Frontend UI Palette Harmonization**:
  * Unified all green status elements (preheat-done blinking badge, status-log items, connection indicators) to the system Emerald palette (`#10b981` / `#34d399` / `rgba(16, 185, 129)`).
* **BurstFire Window Timer Reset Prevention (`burst_fire.cpp`)**:
  * `setWindowMs()` now only resets `_windowStartUs` when the window duration **actually changes**. Previously, any call to `reloadSettingsAndPidLibrary()` — even with unchanged settings — reset the burst-fire timestamp, causing a brief spurious relay pulse (unintended heater activation mid-cycle).
* **REST API State Guards for Preheat and Reflow (`rest_api.cpp`)**:
  * `POST /api/control/preheat` now returns `HTTP 403 Forbidden` unless the FSM is in `IDLE`, `DONE`, or `COOLING` state.
  * `POST /api/control/reflow` now returns `HTTP 403 Forbidden` unless the FSM is in `PREHEAT` state.
  * Prevents unintended mid-process preheat restarts and out-of-sequence reflow starts originating from UI double-clicks or browser replays.
* **Control Task FSM State Guard (`control_task.cpp`)**:
  * Added FSM state check on Core 1 before executing the `PREHEAT` queue command: only proceeds when the current state is `IDLE`, `DONE`, or `COOLING`. The heap-allocated `ReflowProfile*` is always freed regardless.
  * Provides a second layer of protection independent of the REST API guard.
* **Safety Telemetry Moved from WebSocket to REST API**:
  * Removed `safetyEnabled` field from `TelemetryData` struct (`ws_handler.hpp`) and its JSON serialization (`ws_handler.cpp`).
  * Removed corresponding assignment in `web_task.cpp`. Safety bypass state is now read once via `/api/settings`, reducing WebSocket payload and eliminating a 2 Hz polling overhead.

### Fixed

* **Transient EMI Spike & Sensor Fault Suppression**:
  * Added configurable `faultStreakLimit = 3` debouncing in `sensor::MAX31856` to prevent false-positive safety trips from single-cycle EMI noise.
* **Boot-Loop Safety on Test Failure**:
  * Added configurable `CONFIG_REFLOW_HALT_ON_TEST_FAILURE` guard preventing infinite reboot loops during development testing.
* **WebSocket Async Frame Handling on Disconnect**:
  * Hardened non-blocking client eviction and immediate socket session close upon client disconnect (`EAGAIN` / error 11).
* **Documentation & Task Count Alignment**:
  * Corrected outdated 4-task references to the actual 5-task dual-core architecture in header docstrings and comments.
* **Control Button State Machine (`app.js`)**:
  * Completely rewrote `updateControlButtonsState()` to handle all 9 FSM states with correct `disabled` attribute management.
  * **STOP button is now never disabled** in any state — it remains clickable for emergency stop even during IDLE, COOLING, FAULT, and disconnected states.
  * PREHEAT button is disabled during active PREHEAT state (prevents double-triggering). START remains **enabled during PREHEAT** so the user can proceed to Reflow after preheat-done.
  * Autotune button is disabled in all active process states.
* **`startPreheat()` Frontend Guard (`app.js`)**:
  * Added a JavaScript-side early-return guard preventing `startPreheat()` API calls when the FSM is already in `PREHEAT`, `SOAK`, `REFLOW`, `AUTOTUNE`, or `BACKUP` state.

### Documentation

* **Full Codebase Audit & SPDX Standardization**:
  * Standardized all 81 C++ source, header, and test files with official `AGPL-3.0-or-later` SPDX license headers.
  * Formatted 100% of files with uniform 80-column ASCII section banners (`// ============================================================================`).
  * Added complete Doxygen annotations (`@file`, `@brief`, `@copyright`, `@see`, `@param`, `@return`) across all modules.
* **Third-Party Notices**:
  * Corrected markdown table formatting and license texts in `THIRD-PARTY-NOTICES.md`.
* **README.md — Project Status Updated**:
  * Replaced `@todo` placeholder with current `1.0.0-beta.2` development stage description.
  * Updated "Pending Hardware Tests" note to reflect that real-world testbench validation has started.


---

## [1.0.0-beta.1] - 2026-09-23

### Added

* **Native ESP-IDF v6.0.2 C++ Architecture**: The firmware was completely redeveloped from the original prototype based on the Arduino framework to a native implementation on ESP-IDF v6.0.2 and C++20.
* **Dual-Core FreeRTOS Task Orchestration**:
  * **Core 1 (Safety-Critical & Control)**:
    * `safety_task` (20 Hz / 50 ms cycle, Priority 10) – Dedicated safety watchdog monitoring temperatures, thermal runaway, and actuator health.
    * `burstfire_task` (100 Hz / 10 ms cycle, Priority 8) – Zero-Cross SSR burst firing with 1% duty-cycle resolution.
    * `control_task` (10 Hz / 100 ms cycle, Priority 7) – Deterministic Reflow Finite State Machine (FSM) and dual-channel PID control.
  * **Core 0 (Networking & UI)**:
    * `input_task` (50 Hz / 20 ms cycle, Priority 6) – Non-blocking hardware button debounce with short/long-press detection and switch polling.
    * `web_task` (2 Hz / 500 ms cycle, Priority 5) – HTTP server, REST API, and WebSocket JSON broadcast.
* **5-Fold Safety Watchdog Engine (`safety_watchdog.hpp`)**:
  * Over-temperature limit protection (Top & Bottom heaters).
  * Under-temperature & open-circuit thermocouple detection.
  * Thermal runaway & No-Rise heating rate detection.
  * Stuck SSR hardware failure detection.
  * MAX31856 hardware fault flag monitoring (Cold Junction, Open Circuit, Over/Undervoltage).
  * Hardware Safety Inhibit lockout forcing all SSR outputs OFF upon safety trip.
* **Dual-Channel Inflection Point PID Autotuner (`sTune` & `sTan`)**:
  * First-Order Plus Dead Time (FOPDT) system identification in ~½Tau.
  * Multi-Instance isolation allowing simultaneous independent autotuning of Top and Bottom heating zones.
  * 5 tuning rules supported: Cohen-Coon, No-Overshoot (CHR), Ziegler-Nichols, Damped Oscillation, Mixed.
* **Embedded Responsive Web Interface**:
  * Real-time WebSocket telemetry streaming (500 ms interval).
  * Interactive Chart.js multi-channel temperature, setpoint, and power visualization.
  * Reflow profile designer with graphical ramp rate and step duration validation.
  * PID gain scheduling and manual heater override controls.
  * Firmware ROM asset packaging via `tools/pack_web.py` (Level 9 Gzip, 141 KB Flash footprint).
* **Robust LittleFS Storage Layer (`storage_manager.hpp`)**:
  * Atomic file writes using temporary swap files (`.tmp` $\rightarrow$ rename) to protect against power loss corruption.
  * Profile validation and management (`/littlefs/profiles/*.json`).
  * System settings persistence (`/littlefs/settings.json`) and PID gain library (`/littlefs/pid_library.json`).
  * Full backup and restore via ZIP archive download/upload.
* **12 Comprehensive Unity Unit Test Suites**:
  * 100% test coverage across Configuration, Sensors, Outputs, Safety, PID, Autotuner, FSM, Storage, Web Backend, and Integration.
  * Configurable build switch via `CONFIG_REFLOW_ENABLE_UNIT_TESTS` in Kconfig / `sdkconfig.defaults`.
* **Hardware Simulation Mode (`thermal_simulator.hpp`)**:
  * Thermal mass physics simulation enabling full web interface, profile execution, and FSM testing without connected 230V hardware.

### Changed

* **Zero Profile Auto-Fallback Policy**: START button press and REST preheat commands strictly require an active user-selected profile; execution is rejected with a warning modal if no profile is loaded.
* **64-bit Hardware Timer Integration**: Replaced Arduino 32-bit `micros()`/`millis()` with ESP-IDF `esp_timer_get_time()`, eliminating 71-minute rollover bugs.
* **Modern C++20 Standardization**: Replaced legacy macros with `std::clamp`, `std::vector`, and strongly typed `enum class`.
* **Partition Table Optimization**: Configured custom 16 MB flash layout (`default_16MB_partitions.csv`) with dual 6.4 MB OTA application slots, 3.4 MB LittleFS storage, and 64 KB Core Dump partition.

### Fixed

* Fixed memory leak in sliding tangent buffer (`sTan`) by eliminating raw pointer allocations.
* Fixed race conditions between network and control tasks by implementing thread-safe `SystemContext` mutexes and `FsmCommandQueue`.
* Fixed JSON serialization buffer exhaustion by adding explicit out-of-memory guards in `storage_manager.cpp`.
* Fixed buzzer pulse duration tracking for preheat and reflow stage completion notifications.

### Security

* **Path Traversal Protection**: Enforced strict alphanumeric and whitelist filename validation on all LittleFS REST endpoints.
* **Input Sanitization**: Range-checked all numerical JSON parameters for setpoints, PID gains, and machine limits.
* **Safety Inhibit Lockout**: Actuator power is physically suppressed during any triggered safety alarm.
