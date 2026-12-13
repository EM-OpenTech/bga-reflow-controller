# Output & Actuator Manager Component (C++20)

Hardware GPIO actuator driver, full-wave Distributive Zero Control (DZC) Solid State Relay (SSR) modulator, and non-blocking piezo buzzer sequencer for the **BGA Reflow Controller**, running natively on **ESP-IDF v6.0.2** and **FreeRTOS**.

This component manages all physical electrical outputs (Top Heater SSR, Bottom Preheater SSR, Cooling Fan, Work Lamp, and Acoustic Buzzer) and implements dual-layer hardware safety lockouts.

---

## 1. Overview & Architecture

Driving high-power 230V AC heating elements via zero-crossing Solid State Relays (SSRs) requires a specialized modulation strategy. High-frequency kHz PWM cannot be used with zero-crossing SSRs and AC mains power (50/60 Hz), as it would cause destructive harmonics, missed half-cycles, and intense electromagnetic interference (EMI).

The `output` component solves this through three coordinated C++ modules plus a hardware-agnostic types legend:

- **[`output_types.hpp`](include/output/output_types.hpp)**: Hardware-agnostic legend with all configurable ranges, defaults, enums (`OutputChannelId`, `BuzzerPattern`), and snapshot/config structs (`OutputStateSnapshot`, `SsrModulatorConfig`, `BuzzerStep`).
- **[`output::SsrModulator`](include/output/ssr_modulator.hpp)**: Pure DZC Bresenham PDM algorithm converting `0.0%–100.0%` power into full-wave AC slots (`40 ms` @ `50 Hz`, `50 ms` @ `60 Hz`).
- **[`output::OutputManager`](include/output/output_manager.hpp)**: GPIO Hardware Abstraction Layer (HAL) with polarity inversion, pull-resistor configuration, atomic `getSnapshot()`, `setInhibit()`, `setSimulationMode()`, and lock-/log-free `emergencyShutdown()`.
- **[`output::BuzzerPlayer`](include/output/buzzer_player.hpp)**: Non-blocking `esp_timer`-driven acoustic pattern sequencer with priority protection (`TIMEOUT_ALERT` > `REFLOW_DONE`/`PREHEAT_DONE` > `CLICK`).

```
    +--------------------------------+       +---------------------------------+
    |   control_task (Core 1, 5 Hz)  |       |   safety_task (Core 1, 20 Hz)   |
    +--------------------------------+       +---------------------------------+
                   | (setPower 0..100%)                               |
                   v                                                  | (setInhibit true/false)
    +--------------------------------+                                |
    |      output::SsrModulator      |                                |
    |  - Bresenham DZC PDM (0.1%)    |                                |
    |  - Microsecond Drift-Free      |                                |
    +--------------------------------+                                |
                   |                                                  |
                   | (getState ON/OFF)                                |
                   v                                                  v
    +--------------------------------------------------------------------------+
    |                         output::OutputManager                            |
    |  - Hardware GPIO HAL (driver/gpio.h)                                     |
    |  - Active-HIGH vs. Active-LOW Polarity Inversion                         |
    |  - Hardware Pull-Up / Pull-Down Default Bias                             |
    |  - Critical-Section Guarded Safety Inhibit & Simulation Mode Lockout     |
    |  - Lock-/Log-Free emergencyShutdown() for Panic / Shutdown Hooks         |
    +--------------------------------------------------------------------------+
          |               |                 |             |             ^
          v               v                 v             v             |
     [ Top SSR ]   [ Bottom SSR ]       [ 24V Fan ]   [ 24V Lamp ]  [ BuzzerPlayer ]
       GPIO 4          GPIO 5              GPIO 6        GPIO 7       GPIO 15
```

---

## 2. Default Hardware Pinout (`OutputSystemConfig`)

Defined in [`OutputSystemConfig`](include/output/output_manager.hpp) using pin constants from `config::PinConfig` (`components/config/include/config/pin_config.hpp`):

| Channel (`OutputChannelId`) | GPIO Pin | Default Polarity (`activeHigh`) | Default Pull Bias | Connected Hardware (Reference) |
| :--- | :---: | :---: | :---: | :--- |
| **`SSR_TOP`** (`ssrTop`) | `GPIO_NUM_4` | **Active-HIGH** (`true`) | `GPIO_PULLDOWN_ENABLE` | Top infrared heater SSR (direct DC-controlled SSR) |
| **`SSR_BOTTOM`** (`ssrBottom`) | `GPIO_NUM_5` | **Active-HIGH** (`true`) | `GPIO_PULLDOWN_ENABLE` | Bottom ceramic preheater SSR (direct DC-controlled SSR) |
| **`FAN`** (`fan`) | `GPIO_NUM_6` | **Active-HIGH** (`true`) | `GPIO_PULLDOWN_ENABLE` | 24V DC auxiliary cooling fan via N-channel MOSFET |
| **`LAMP`** (`lamp`) | `GPIO_NUM_7` | **Active-HIGH** (`true`) | `GPIO_PULLDOWN_ENABLE` | 24V DC work inspection LED lamp via MOSFET |
| **`BUZZER`** (`buzzer`) | `GPIO_NUM_15` | **Active-HIGH** (`true`) | `GPIO_PULLDOWN_ENABLE` | Active piezo alarm buzzer |

---

## 3. `output::SsrModulator` – Distributive Zero Control (DZC / Bresenham PDM)

[`SsrModulator`](include/output/ssr_modulator.hpp) converts a continuous PID power demand (`0.0%` to `100.0%`) into evenly distributed full-wave AC switching slots using a 1st-order integer Bresenham error accumulator (`0.1%` / `0..1000` permille resolution, `DZC_FULL_SCALE_PERMILLE = 1000U`):

- **50 Hz Mains:** `40 ms` slot (`DZC_SLOT_50HZ_US = 40'000ULL`, 2 full AC cycles)
- **60 Hz Mains:** `50 ms` slot (`DZC_SLOT_60HZ_US = 50'000ULL`, 3 full AC cycles)
- **Phase Staggering:** Top starts at `0` permille, Bottom at `500` permille (`DZC_PHASE_STAGGER_HALF_PERMILLE`) to minimize simultaneous peak current draw.

### Microsecond Precision & Drift Elimination
- **64-bit Hardware Timer (`esp_timer_get_time`)**: Uses `uint64_t` microsecond timestamps (`esp_timer_get_time()` returns `int64_t`), avoiding both the 71-minute `uint32_t` microsecond rollover and the ~49.7-day `uint32_t` millisecond rollover.
- **Cumulative Drift Elimination**: Advances slot timestamps mathematically (`_lastSlotUs += slotsPassed * _slotDurationUs`) and guards against backward timestamps (`std::min(_lastSlotUs, nowUs)`).
- **Deterministic Catch-Up**: Bounds catch-up loops to at most `DZC_FULL_SCALE_PERMILLE` (`1000`) steps per `updateAtUs()` call.
- **Lock-Free Atomic Reconfiguration**: `setMainsFrequencyHz()` and `setPower()` update `std::atomic` targets so `ssr_modulator_task` applies changes without tearing.

---

## 4. `output::OutputManager` & `output::BuzzerPlayer`

### A. Boot-Safe Hardware Initialization & Validation (`begin()`)
- `OutputSystemConfig::validate()` rejects out-of-range GPIOs (`< GPIO_NUM_0` other than `GPIO_NUM_NC`, or `>= GPIO_NUM_MAX`), Octal PSRAM pins (`GPIO 35–42`), pin collisions, and simultaneous `GPIO_PULLDOWN_ENABLE` + `GPIO_PULLUP_ENABLE`.
- On validation or `gpio_config()` failure (e.g., ESP32-S3 SPI Flash pins `GPIO 26–32`), `begin()` engages `setInhibit(true)` and returns `false`.
- All enabled pins are immediately driven to their **inactive (OFF) electrical state** during initialization.

### B. Dual-Layer Safety Lockout & Emergency Shutdown
1. **Safety Inhibit Lockout (`_inhibit`)**: Protected by `SsrCriticalGuard` (`portMUX_TYPE` spinlock) so `safety_task` (Prio 10) and `ssr_mod_task` (Prio 8) cannot race between checking `_inhibit` and writing the SSR GPIO. Engaging `setInhibit(true)` clears latched SSR requests to `false` and drives both SSR GPIOs OFF.
2. **Emergency Shutdown (`emergencyShutdown() noexcept`)**: Lock-free and log-free for `esp_register_shutdown_handler()` and panic/brownout hooks.
3. **Simulation Mode Hardware Lockout (`_simulationMode`)**: Suppresses physical SSR actuation at the driver level while allowing full reflow profile dry-runs.
4. **Consistent Telemetry Snapshot (`getSnapshot()`)**: Atomically captures all 5 channel states plus `inhibited` and `simulationMode` in a single `OutputStateSnapshot`.

### C. Non-Blocking Acoustic Sequencer (`BuzzerPlayer`)
[`BuzzerPlayer`](include/output/buzzer_player.hpp) sequences rhythmic piezo patterns via `esp_timer` (`ESP_TIMER_TASK`) with `BuzzerCriticalGuard` (`portMUX_TYPE`) protection, `esp_timer_start_once()` error handling, master mute (`setEnabled(false)`), and pattern priority (`TIMEOUT_ALERT` > `REFLOW_DONE` / `PREHEAT_DONE` > `CLICK` > `NONE`).

---

## 5. Configuration Guide & Decision Matrix

### 5.1 Parameter Reference (Defaults & Valid Limits)

| Parameter | Default | Valid Range / Options | Unit | Description |
| :--- | :---: | :--- | :---: | :--- |
| `pin` (`OutputChannelConfig`) | `config::PinConfig::*` | Valid output GPIO (`!= 35..42`, `!= 26..32`) or `GPIO_NUM_NC` | Enum | Physical ESP32-S3 GPIO pin; `GPIO_NUM_NC` disables channel. |
| `activeHigh` | `true` | `true` / `false` | Bool | `true` = `HIGH` (1) is ON; `false` = `LOW` (0) is ON (inverted relay). |
| `pullDown` | `GPIO_PULLDOWN_ENABLE` | `GPIO_PULLDOWN_DISABLE`, `GPIO_PULLDOWN_ENABLE` | Enum | Internal pull-down resistor (must not be combined with `pullUp`). |
| `pullUp` | `GPIO_PULLUP_DISABLE` | `GPIO_PULLUP_DISABLE`, `GPIO_PULLUP_ENABLE` | Enum | Internal pull-up resistor (required for Active-LOW optocouplers). |
| `mainsFreqHz` | `50` (`DEFAULT_MAINS_FREQ_HZ`) | `50` (`MAINS_FREQ_50_HZ`), `60` (`MAINS_FREQ_60_HZ`) | Hz | AC mains frequency (`40 ms` / `50 ms` DZC slot; invalid falls back to `50`). |
| `initialPhasePermille` | `0` (`DZC_MIN_PHASE_PERMILLE`) | `0` .. `999` (`DZC_MAX_PHASE_PERMILLE`) | ‰ | Initial Bresenham accumulator offset (out-of-range falls back to `0`). |
| `powerPercent` (`setPower`) | `0.0` (`MIN_POWER_PERCENT`) | `0.0` .. `100.0` (`MAX_POWER_PERCENT`), step `0.1` | % | Requested heater duty cycle (`NaN` / `±Inf` / `<= 0` force `0.0%` OFF). |
| `pattern` (`BuzzerPattern`) | `NONE` | `NONE`, `CLICK`, `PREHEAT_DONE`, `REFLOW_DONE`, `TIMEOUT_ALERT` | Enum | Acoustic notification sequence (8 steps max, `MAX_BUZZER_STEPS`). |
| `enabled` (`BuzzerPlayer`) | `true` | `true` / `false` | Bool | Master enable/mute for hardware piezo buzzer output. |

### 5.2 Tuning & Configuration Decision Matrix

| Scenario / Goal | Recommended Setting | Trade-off / Rationale |
| :--- | :--- | :--- |
| **EU 230 V / 50 Hz mains** | `mainsFreqHz = MAINS_FREQ_50_HZ` (Default) | Selects `40 ms` DZC slot (2 full 50 Hz cycles) with zero DC half-cycle bias. |
| **US / JP 110–120 V / 60 Hz mains** | `mainsFreqHz = MAINS_FREQ_60_HZ` | Selects `50 ms` DZC slot (3 full 60 Hz cycles) matching 60 Hz zero-crossings. |
| **Dual-zone heater peak current reduction** | Top `initialPhasePermille = 0`, Bottom `500` (`DZC_PHASE_STAGGER_HALF_PERMILLE`) | Staggers Top and Bottom SSR switching by 50% so heaters alternate instead of firing simultaneously. |
| **Direct DC-SSR or N-MOSFET driver** | `activeHigh = true`, `pullDown = GPIO_PULLDOWN_ENABLE`, `pullUp = GPIO_PULLUP_DISABLE` | Keeps SSR/MOSFET gate reliably discharged (OFF) during ESP32-S3 boot/reset. |
| **Optocoupled Active-LOW relay module** | `activeHigh = false`, `pullDown = GPIO_PULLDOWN_DISABLE`, `pullUp = GPIO_PULLUP_ENABLE` | Holds optocoupler cathode high (OFF) at boot before `begin()` configures the pin. |
| **Unused / unpopulated output channel** | `pin = GPIO_NUM_NC` | Safely skips GPIO configuration and writes without error. |
| **Dry-run / UI bench demo without 230V** | `outputs.setSimulationMode(true)` | Suppresses physical SSR GPIOs while keeping PID, FSM, and telemetry active. |
| **Critical thermal alarm vs. UI click** | `play(BuzzerPattern::TIMEOUT_ALERT)` | Priority 3 alarm cannot be interrupted by Priority 1 `CLICK` events. |

---

## 6. Public API Reference

Defined across [`include/output/output_types.hpp`](include/output/output_types.hpp), [`include/output/output_manager.hpp`](include/output/output_manager.hpp), [`include/output/ssr_modulator.hpp`](include/output/ssr_modulator.hpp), and [`include/output/buzzer_player.hpp`](include/output/buzzer_player.hpp):

### `output::SsrModulator`

| Method | Return Type | Description |
| :--- | :--- | :--- |
| `SsrModulator(mainsFreqHz, initialPhasePermille)` | Constructor | Initializes modulator with mains frequency (`50`/`60` Hz) and phase offset (`0..999`). |
| `begin(mainsFreqHz, initialPhasePermille)` | `void` | Re-initializes slot timestamp and phase stagger, resets state to OFF. |
| `setPower(powerPercent)` | `void` | Sets requested power percentage (clamped to `[0.0, 100.0]`, `0.1%` resolution; `NaN`/`±Inf` → `0.0`). |
| `getPower()` | `float` | Returns current requested power percentage. |
| `getTargetPermille()` | `uint16_t` | Returns quantized target power in permille (`0..1000`). |
| `setMainsFrequencyHz(mainsFreqHz)` | `void` | Configures `50` Hz (`40 ms` slot) or `60` Hz (`50 ms` slot). |
| `getMainsFrequencyHz()` | `uint8_t` | Returns active mains frequency in Hz. |
| `getSlotDurationUs()` | `uint64_t` | Returns slot duration in microseconds (`40000` or `50000`). |
| `update()` / `updateAtUs(nowUs)` | `void` | Evaluates elapsed slot time and advances Bresenham state. |
| `getState()` | `bool` | Returns active calculated state (`true` = ON, `false` = OFF). |
| `reset()` | `void` | Forces power to `0.0%` and state to OFF. |

### `output::OutputManager`

| Method | Return Type | Description |
| :--- | :--- | :--- |
| `OutputManager(sysConfig)` | Constructor | Constructs manager with optional custom `OutputSystemConfig` mapping. |
| `begin()` | `bool` | Validates config and initializes all enabled GPIO pins to safe OFF state. |
| `setSsrTop(on)` / `setSsrBottom(on)` | `void` | Commands Top/Bottom SSR state (suppressed if inhibited or simulated). |
| `setFan(on)` / `setLamp(on)` / `setBuzzer(on)` | `void` | Commands Cooling Fan, Work Lamp, or Acoustic Buzzer state. |
| `setInhibit(inhibit)` | `void` | Engages or releases Safety Inhibit lockout (clears SSR requests on engage). |
| `emergencyShutdown()` | `void` | Lock-free, log-free SSR shutdown for `esp_register_shutdown_handler()` / panic hooks. |
| `isInhibited()` | `bool` | Returns `true` if Safety Inhibit lockout is active. |
| `setSimulationMode(sim)` | `void` | Engages or releases Simulation Mode hardware lockout. |
| `isSimulationMode()` | `bool` | Returns `true` if Simulation Mode is active. |
| `getSsrTopState()` / `getSsrBottomState()` | `bool` | Returns effective Top/Bottom SSR state (`false` if inhibited or simulated). |
| `getFanState()` / `getLampState()` / `getBuzzerState()` | `bool` | Returns active state for Fan, Lamp, or Buzzer. |
| `getSnapshot()` | `OutputStateSnapshot` | Captures all 5 channel and lockout states atomically. |

### `output::BuzzerPlayer`

| Method | Return Type | Description |
| :--- | :--- | :--- |
| `BuzzerPlayer(outputs)` | Constructor | Constructs pattern sequencer bound to `OutputManager`. |
| `begin()` | `bool` | Initializes internal `esp_timer` handle. |
| `play(pattern)` | `void` | Starts rhythmic pattern (respects priority and master enable state). |
| `stop()` | `void` | Immediately silences buzzer and cancels active pattern. |
| `update(dtMs)` | `void` | Deterministic time-step advancement for unit testing. |
| `setEnabled(enabled)` | `void` | Enables or mutes hardware buzzer playback. |
| `isEnabled()` | `bool` | Returns `true` if acoustic playback is enabled. |
| `isPlaying()` | `bool` | Returns `true` if a pattern is currently active. |

### Data Structures & Enums (`output_types.hpp` & `output_manager.hpp`)
- **`OutputChannelId`**: `SSR_TOP`, `SSR_BOTTOM`, `FAN`, `LAMP`, `BUZZER`.
- **`OutputStateSnapshot`**: `ssrTopOn`, `ssrBottomOn`, `fanOn`, `lampOn`, `buzzerOn`, `inhibited`, `simulationMode`.
- **`OutputChannelConfig`**: `pin`, `activeHigh`, `pullDown`, `pullUp`.
- **`OutputSystemConfig`**: `ssrTop`, `ssrBottom`, `fan`, `lamp`, `buzzer`, plus `validate()`.
- **`SsrModulatorConfig`**: `mainsFreqHz`, `initialPhasePermille`.
- **`BuzzerPattern`**: `NONE`, `PREHEAT_DONE`, `REFLOW_DONE`, `TIMEOUT_ALERT`, `CLICK`.
- **`BuzzerStep`**: `durationMs`, `on`.

---

## 7. FreeRTOS Task Integration & Usage Example

In the BGA Reflow Controller firmware, outputs are orchestrated across:
1. **`ssr_modulator_task` (Core 1, 100 Hz / 10 ms)**: Calls `update()` and writes `outputs.setSsrTop()` / `outputs.setSsrBottom()`.
2. **`control_task` (Core 1, 5 Hz / 200 ms)**: Computes PID power (`0.0%–100.0%`) and calls `setPower()`.
3. **`safety_task` (Core 1, 20 Hz / 50 ms)**: Calls `outputs.setInhibit(true)` on thermal faults.
4. **`web_task` (Core 0, 2 Hz / 500 ms)**: Reads `outputs.getSnapshot()` for consistent WebSocket telemetry.

```cpp
#include "output/buzzer_player.hpp"
#include "output/output_manager.hpp"
#include "output/ssr_modulator.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

output::OutputManager outputs;
output::SsrModulator  topModulator(output::MAINS_FREQ_50_HZ, 0U);
output::SsrModulator  bottomModulator(output::MAINS_FREQ_50_HZ, output::DZC_PHASE_STAGGER_HALF_PERMILLE);
output::BuzzerPlayer  buzzer(outputs);

void app_main() {
    if (!outputs.begin()) {
        return; // Safety inhibit already engaged
    }
    (void)buzzer.begin();
    topModulator.begin(output::MAINS_FREQ_50_HZ, 0U);
    bottomModulator.begin(output::MAINS_FREQ_50_HZ, output::DZC_PHASE_STAGGER_HALF_PERMILLE);

    topModulator.setPower(40.0f);
    bottomModulator.setPower(40.0f);

    TickType_t lastWakeTime = xTaskGetTickCount();
    const TickType_t period = pdMS_TO_TICKS(10);

    while (true) {
        topModulator.update();
        bottomModulator.update();

        outputs.setSsrTop(topModulator.getState());
        outputs.setSsrBottom(bottomModulator.getState());

        vTaskDelayUntil(&lastWakeTime, period);
    }
}
```

---

## 8. Unit Tests & Automated Verification

The component includes 25 automated unit tests in [`test/test_output.cpp`](test/test_output.cpp):

1. **`test_ssr_modulator_zero`**: Confirms `0%` power yields `0` permille and state OFF.
2. **`test_ssr_modulator_hundred`**: Confirms `100%` power yields `1000` permille and continuous state ON.
3. **`test_ssr_modulator_clamping`**: Confirms power inputs are clamped to `[0.0, 100.0]`.
4. **`test_ssr_modulator_mains_frequency`**: Confirms `50 Hz` (`40 ms`) and `60 Hz` (`50 ms`) slot durations plus `50 Hz` fallback.
5. **`test_ssr_modulator_bresenham_distribution`**: Verifies exact Bresenham duty cycle distribution (`50%`, `25%`, `1%`).
6. **`test_ssr_modulator_reset`**: Verifies reset immediately clears power and state to OFF.
7. **`test_output_safety_inhibit`**: Confirms `setInhibit(true)` strictly suppresses SSR states.
8. **`test_output_simulation_mode`**: Confirms simulation mode locks SSR states OFF and restores actuation on exit.
9. **`test_output_auxiliary_channels`**: Validates Fan, Lamp, and Buzzer state toggling.
10. **`test_output_channel_polarity`**: Verifies static active-LOW polarity configuration.
11. **`test_ssr_modulator_nan_safety`**: Confirms IEEE 754 `NaN` inputs default safely to `0%` power.
12. **`test_ssr_modulator_inf_safety`**: Confirms `±Inf` inputs default safely to `0%` power.
13. **`test_output_system_config_validation`**: Verifies `OutputSystemConfig::validate()` detects PSRAM pin conflicts (`GPIO 35–42`) and pin collisions.
14. **`test_output_manager_begin_lifecycle`**: Verifies safe initialization and default OFF state across all channels.
15. **`test_output_channel_polarity_all_channels`**: Verifies polarity configuration across all 5 channels.
16. **`test_output_buzzer_patterns`**: Verifies `PREHEAT_DONE`, `CLICK`, master mute (`setEnabled(false)`), and `stop()`.
17. **`test_ssr_modulator_phase_staggering`**: Confirms `0` vs `500` permille phase staggering at `50%` never overlaps.
18. **`test_ssr_modulator_immediate_zero_cutoff`**: Confirms `setPower(0.0f)` cuts off state immediately.
19. **`test_output_system_config_edge_cases`**: Verifies `GPIO_NUM_NC`, out-of-range GPIO rejection (`< 0`, `>= GPIO_NUM_MAX`), and conflicting pull-up/pull-down rejection.
20. **`test_ssr_modulator_60hz_and_backward_time`**: Verifies `60 Hz` Bresenham distribution and backward-timestamp underflow protection.
21. **`test_output_buzzer_additional_patterns`**: Verifies step-by-step `REFLOW_DONE`, `TIMEOUT_ALERT`, and `NONE`.
22. **`test_output_emergency_shutdown_and_inhibit_reset`**: Verifies `emergencyShutdown()` and that releasing inhibit does not resurrect stale SSR ON states.
23. **`test_output_snapshot_consistency`**: Verifies `getSnapshot()` across live and simulation states.
24. **`test_output_buzzer_priority_protection`**: Verifies `CLICK` cannot interrupt `TIMEOUT_ALERT`, while `TIMEOUT_ALERT` preempts `CLICK`.
25. **`test_ssr_modulator_permille_resolution`**: Verifies `0.1%` / `99.9%` permille resolution and multi-slot catch-up.

---

## 9. CMake Integration

Defined in [`CMakeLists.txt`](CMakeLists.txt):

```cmake
idf_component_register(
    SRCS "output_manager.cpp" "ssr_modulator.cpp" "buzzer_player.cpp"
    INCLUDE_DIRS "include"
    REQUIRES config driver esp_driver_gpio esp_timer freertos
    PRIV_REQUIRES log
)
```

---

## 10. 📜 License

Copyright (C) 2026 EM-OpenTech

This component is part of the BGA Reflow Controller project and is licensed under the **GNU Affero General Public License v3.0 (AGPL-3.0-or-later)**.

- **SPDX-FileCopyrightText:** `2026 EM-OpenTech`
- **SPDX-License-Identifier:** `AGPL-3.0-or-later`

See the project root [`LICENSE`](../../LICENSE) file for the full license text.
