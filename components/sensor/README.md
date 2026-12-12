# Precision MAX31856 Thermocouple Sensor Driver Component (C++20)

High-reliability, deterministic hardware driver for the **Maxim Integrated / Analog Devices MAX31856** precision thermocouple converter IC, operating natively on **ESP-IDF v6.0.2** and **FreeRTOS** for the **BGA Reflow Controller**.

This component manages hardware SPI bus communication, dual-channel temperature sensing (Top Heater and Bottom Heater), cold junction compensation, hardware mains notch filtering, modular software signal conditioning (`+TC Offset -> MedianFilter -> EmaFilter`), multi-sample fault deglitching, and automatic brownout / Power-On Reset (POR) recovery.

It is split into two cleanly decoupled sub-modules with hardware-agnostic type legends:
* **`sensor`** (`include/sensor/max31856_types.hpp`, `include/sensor/max31856.hpp`, `max31856.cpp`): Hardware SPI driver and register-level fault handling.
* **`filter`** (`include/filter/filter_types.hpp`, `include/filter/filter_chain.hpp`, `filter_chain.cpp`): Pure C++20 signal conditioning (`MedianFilter`, `EmaFilter`, `FilterChain`) with zero hardware dependencies.

---

## 1. Overview & Architecture

Accurate, low-latency, and noise-immune temperature sensing is the safety-critical foundation of a BGA rework station. High-power SSR switching, electromagnetic interference (EMI), and thermocouple wire vibrations introduce electrical noise. The `sensor` component abstracts the MAX31856 into a robust, deterministic sensing layer:

```
    [ Physical K-Type Thermocouples & Cold Junction Sensors ]
                                 |
                                 v
    +-------------------------------------------------------------------------+
    |                    Dual MAX31856 Hardware ICs                          |
    |  - 19-Bit Delta-Sigma ADC (0.0078125 °C / LSB resolution)               |
    |  - 14-Bit Cold Junction Sensor (0.015625 °C / LSB resolution)           |
    |  - 50 Hz Mains Notch Filter & 4-Sample Internal Hardware Averaging       |
    |  - Hardware Comparator Fault Detection (Open-Circuit, Over/Undervoltage) |
    +-------------------------------------------------------------------------+
                                 |
              [ Hardware SPI Bus @ 200 kHz (SPI Mode 1) ]
                                 |
                                 v
    +-------------------------------------------------------------------------+
    |                            sensor::MAX31856                             |
    |  - Dedicated Driver Instance per Channel (Top / Bottom)                 |
    |  - Single-Writer Task Isolation (Control Task on Core 1 @ 5 Hz / 200 ms)|
    |  - 16-Byte Atomic Burst Read (Registers 0x00..0x0F)                    |
    |  - Power-On Reset (POR) / Brownout Auto-Detection & Self-Healing        |
    |  - Multi-Sample Fault Deglitching (_faultStreak Overflow Capped)       |
    |  - Dual-Layer Safety Reporting (Immediate Fault Flags + isValid Latch)  |
    |  - Safe EMA Filter Seeding (Guards against 0 °C Open-Circuit Baseline)  |
    |  - Post-Configuration Readback Verification (verifyConfig)              |
    +-------------------------------------------------------------------------+
                                 |
                  [ Lock-Free SensorSnapshot Mailbox ]
                                 |
            +--------------------+--------------------+
            |                                         |
            v                                         v
   [ SafetyWatchdog Task ]                [ Web Server / REST / WS ]
     (Core 1, High Priority)                   (Core 0, Async UI)
```

### Single-Writer Lock-Free Architecture
* **No Internal Mutexes or Spinlocks:** The driver class contains no FreeRTOS critical sections (`portENTER_CRITICAL`) or mutex locks. Entering critical sections on the ESP32-S3 blocks ticks and can trigger watchdog panics (`TG0WDT_SYS_RST`) when paired with Octal PSRAM cache operations.
* **Core 1 Single-Writer:** All sensor driver calls (`read()`, `applyConfig()`, SPI transactions) are executed exclusively by the Core 1 `control_task` at 5 Hz (every 200 ms).
* **Cross-Core Data Distribution:** Inter-task reads (by `safety_task` on Core 1 or `web_task` on Core 0) access telemetry through the lock-free `SensorSnapshot` atomic mailbox provided by `AppController`.

---

## 2. Hardware Interface & ESP32-S3 Integration

### SPI Bus Specifications
* **Protocol:** SPI Mode 1 (CPOL = 0, CPHA = 1), MSB-first.
* **Bus Speed:** 200 kHz (`DEFAULT_MAX31856_SPI_SPEED_HZ`). Operating at 200 kHz provides maximum immunity against long thermocouple lead wiring capacitance, ground bounce, and EMI from neighboring 230V AC heating elements.
* **Timing & Delays (ESP32-S3 GPSPI Hardware Delays):**
  * `cs_ena_pretrans = 2`: 2 SPI bit-cycles ($10\,\mu\text{s}$ at 200 kHz) hardware CS setup delay before SCLK begins ($t_\text{CSS}$ datasheet min $100\,\text{ns}$).
  * `cs_ena_posttrans = 2`: 2 SPI bit-cycles ($10\,\mu\text{s}$ at 200 kHz) hardware CS hold delay after SCLK completes ($t_\text{CSH}$ / $t_\text{CH}$ datasheet min $100\,\text{ns}$). Guarantees reliable CS level latching across all PCB variants and unbuffered breakout wiring.
  * `input_delay_ns = 0`: 0 ns. The legacy 80 ns artificial phase offset was a workaround for classic ESP32 timing issues and is unnecessary/counterproductive on the ESP32-S3 GPSPI bus at 200 kHz.

> [!WARNING]
> **ESP32-S3-WROOM-1 N16R8 Octal PSRAM Hardware Conflict Guard:**  
> On **ESP32-S3-WROOM-1 N16R8** modules (8 MB Octal PSRAM), **GPIOs 35, 36, and 37** are permanently occupied internally by the Octal SPI RAM bus (`SPIIO4`–`SPIIO7`, `SPIDQS`) and cannot be used for external peripherals (while GPIOs 38–42 are free on WROOM-1, the project guidelines conservatively avoid the entire **35–42** range across all ESP32-S3 variants). Assigning SPI CS, SCLK, MOSI, or MISO to reserved Octal PSRAM pins will cause instant system crashes or memory corruption.

---

## 3. Register Control & Temperature Conversion

### Register Map Summary

| Address | Name | Access | Description |
| :---: | :---: | :---: | :--- |
| `0x00` | `CR0` | R/W | Configuration 0 (Conversion Mode, One-Shot, Open-Circuit Test, Fault Mode, Filter Notch) |
| `0x01` | `CR1` | R/W | Configuration 1 (Averaging Mode bits 6:4, Thermocouple Type bits 3:0) |
| `0x02` | `MASK` | R/W | Fault Mask Register (`0x00` = all hardware faults unmasked) |
| `0x03` | `CJHF` | R/W | Cold-Junction High Fault Threshold ($1\,^\circ\text{C}$ / LSB) |
| `0x04` | `CJLF` | R/W | Cold-Junction Low Fault Threshold ($1\,^\circ\text{C}$ / LSB) |
| `0x05 - 0x06` | `LTHFTH / LTHFTL` | R/W | Linearized Thermocouple High Fault Threshold ($0.0625\,^\circ\text{C}$ / LSB) |
| `0x07 - 0x08` | `LTLFTH / LTLFTL` | R/W | Linearized Thermocouple Low Fault Threshold ($0.0625\,^\circ\text{C}$ / LSB) |
| `0x09` | `CJTO` | R/W | Cold-Junction Temperature Offset ($\pm 8.0\,^\circ\text{C}$, $0.0625\,^\circ\text{C}$ / LSB) |
| `0x0A - 0x0B` | `CJTH / CJTL` | R | Cold-Junction Temperature Data (14-bit signed, $0.015625\,^\circ\text{C}$ / LSB) |
| `0x0C - 0x0E` | `LTCBH / LTCBM / LTCBL` | R | Linearized TC Temperature Data (19-bit signed, $0.0078125\,^\circ\text{C}$ / LSB) |
| `0x0F` | `SR` | R | Fault Status Register (Decoded error flags) |

### 19-Bit Thermocouple Conversion Math
Thermocouple readings span three registers: `LTCBH` (bits 23:16), `LTCBM` (bits 15:8), and `LTCBL` (bits 7:0).
1. Bits 23..5 form a 19-bit signed integer. Bits 4:0 of `LTCBL` are reserved by the IC and masked out (`& 0xE0`).
2. Sign extension from 24-bit to 32-bit signed integer is performed if bit 23 is set.
3. The result is shifted right by 5 and multiplied by $0.0078125\,^\circ\text{C}$ ($1/128\,^\circ\text{C}$ per LSB):
   $$\text{Temp}_\text{TC} = \left(\text{rawTc} \gg 5\right) \times 0.0078125$$

### 14-Bit Cold Junction Conversion Math
Cold junction readings span two registers: `CJTH` (bits 15:8) and `CJTL` (bits 7:0).
1. Bits 15..2 form a 14-bit signed integer. Bits 1:0 of `CJTL` are reserved.
2. The 16-bit word is shifted right by 2 and multiplied by $0.015625\,^\circ\text{C}$ ($1/64\,^\circ\text{C}$ per LSB):
   $$\text{Temp}_\text{CJ} = \left(\text{rawCj} \gg 2\right) \times 0.015625$$

### Cold Junction Offset Calibration (`CJTO`)
The IC supports hardware-level cold junction offset injection via register `0x09` (`CJTO`). Clamped between $-8.0\,^\circ\text{C}$ and $+7.9375\,^\circ\text{C}$, it allows calibrating PCB thermal gradients directly inside the IC's internal DSP math:
$$\text{CJTO}_\text{raw} = \text{round}\left(\text{clamp}(\text{offset}, -8.0, 7.9375) \times 16.0\right)$$

---

## 4. Signal Conditioning & Fault Robustness

### 4.1 Digital Filtering Pipeline
1. **50 Hz Mains Notch Filter:** Configured in `CR0` bit 0 to reject standard European $50\,\text{Hz}$ power line hum and harmonics (configurable to $60\,\text{Hz}$).
2. **Internal 4-Sample Hardware Averaging:** Configured in `CR1` bits 6:4 (`AveragingMode::SAMPLES_4`), providing hardware-level oversampling.
3. **Modular Software `FilterChain` (`+TC Offset -> MedianFilter -> EmaFilter`):**
   * **TC Software Offset (`tcOffsetC`):** Clamped to $[-20.0, +20.0]\,^\circ\text{C}$ and applied before filtering.
   * **Median Spike Filter (`MedianFilter`, optional):** 3- or 5-sample ring buffer rejecting 1- or 2-tick EMI spikes (`medianFilterEnabled`, default `false`).
   * **Exponential Moving Average (`EmaFilter`):** Software filter smoothing rapid thermal fluctuations ($\alpha \in [0.01, 1.0]$, default `0.3`):
     $$y_k = \alpha \cdot x_k + (1 - \alpha) \cdot y_{k-1}$$
   * **Safe Seeding Guard (`canSeed`):** `EmaFilter` will **never seed from 0 °C** during startup if the initial read reports a hardware fault (e.g. open thermocouple). It leaves `_initialized = false` until the first clean, fault-free reading arrives, preventing slow convergence recovery artifacts. During transient fault deglitching (`rawFault != 0`), the last clean filter state is held so faulted ADC readings never pollute the active filter.

### 4.2 Multi-Sample Fault Deglitching (`_faultStreak`)
Thermal couples running near high-current SSR switching circuits can experience transient electromagnetic spikes lasting a single ADC conversion cycle.
* **Deglitching Window:** A configurable streak counter (`faultStreakLimit`, default: 3 reads / $600\,\text{ms}$) filters out spurious glitches.
* **Dual-Layer Reporting:**
  * `reading.fault.*`: Individual fault bits are **always decoded and reported immediately** on every cycle.
  * `reading.isValid`: Flips from `true` to `false` only after `_faultStreak >= faultStreakLimit` consecutive cycles fail.
* **Counter Overflow Capping:** The streak counter is explicitly capped at `faultStreakLimit`. Without capping, an 8-bit counter wraps from 255 to 0 after ~25.5 seconds, which would falsely report `isValid = true` on a permanently broken thermocouple.

### 4.3 IC Power-On Reset (POR) / Brownout Self-Healing
Every 200 ms read cycle executes an **atomic 16-byte burst read** (`0x00` through `0x0F`):
* If the MAX31856 experiences a brief power glitch or brownout, its internal state resets: `CR0` reverts to `0x00` (`CMODE = 0`, halting conversions) and `MASK` reverts to `0xFF`.
* In this brownout state, the temperature registers freeze at $0.0\,^\circ\text{C}$ without setting any fault bits in `SR`!
* The driver immediately detects this condition:
  ```cpp
  bool isPorReset = (_config.mode == ConversionMode::CONTINUOUS && (rCr0 & (1 << 7)) == 0) || (rMask == 0xFF);
  ```
* Upon detection, the reading is marked invalid (`isValid = false`), the EMA baseline is reset, and `initHardware()` automatically reprograms all registers, restoring continuous conversion on the fly.

### 4.4 Hardware Readback Verification (`verifyConfig`)
After boot (`initHardware`) and after every runtime reconfiguration (`applyConfig`), the driver performs a 10-byte burst readback (`CR0` through `CJTO`). It verifies that `CR0`, `CR1`, `MASK`, `CJTO`, and all high/low threshold registers match their target values before reporting success. If an SPI write or verification fails inside `applyConfig()`, `_config` is atomically rolled back to its previous state.

---

## 5. Configuration Handbook & Decision Matrix

All configurable parameters, defaults, and valid ranges are defined in the hardware-agnostic type legends:
* `sensor::MAX31856Config` in [`include/sensor/max31856_types.hpp`](include/sensor/max31856_types.hpp)
* `filter::FilterConfig` in [`include/filter/filter_types.hpp`](include/filter/filter_types.hpp)

### 5.1 Parameter Reference (Defaults & Valid Limits)

| Parameter | Default | Valid Range / Options | Unit | Description |
| :--- | :---: | :---: | :---: | :--- |
| `tcType` | `TYPE_K` | `TYPE_B`, `E`, `J`, `K`, `N`, `R`, `S`, `T` | Enum | Thermocouple probe chemistry (`CR1[3:0]`). |
| `filter` | `FILTER_50HZ` | `FILTER_50HZ`, `FILTER_60HZ` | Enum | Mains hum notch rejection (`CR0[0]`). |
| `averaging` | `SAMPLES_4` | `SAMPLES_1`, `2`, `4`, `8`, `16` | Enum | Hardware ADC oversampling (`CR1[6:4]`). Conversion times @ 50 Hz (first / auto): `1`: 169 / 100 ms, `2`: 209 / 120 ms, `4`: 289 / 160 ms, `8`: 449 / 240 ms, `16`: 769 / 400 ms. |
| `mode` | `CONTINUOUS` | `CONTINUOUS`, `ONE_SHOT` | Enum | Background conversions vs. manual trigger. |
| `tcHighFaultTempC` | `300.0` | `-2048.0 .. 2047.9375` (`> tcLow`) | °C | Hardware upper TC fault threshold (`LTHFT`). |
| `tcLowFaultTempC` | `-10.0` | `-2048.0 .. 2047.9375` (`< tcHigh`) | °C | Hardware lower TC fault threshold (`LTLFT`). |
| `cjHighFaultTempC` | `85.0` | `-128.0 .. 127.0` (`> cjLow`) | °C | Hardware upper cold-junction threshold (`CJHF`). |
| `cjLowFaultTempC` | `-20.0` | `-128.0 .. 127.0` (`< cjHigh`) | °C | Hardware lower cold-junction threshold (`CJLF`). |
| `cjOffsetC` | `0.0` | `-8.0 .. +7.9375` ($0.0625$ step) | °C | Hardware cold-junction offset (`CJTO`). |
| `tcOffsetC` | `0.0` | `-20.0 .. +20.0` | °C | Software thermocouple calibration offset. |
| `medianFilterEnabled` | `false` | `true` / `false` | Bool | Enables `MedianFilter` spike rejection. |
| `medianWindowSize` | `3` | `3` or `5` | Samples | `3` rejects 1-tick spikes; `5` rejects 2-tick spikes. |
| `emaFilterEnabled` | `false` | `true` / `false` | Bool | Enables `EmaFilter` smoothing. |
| `emaAlpha` | `0.3` | `0.01 .. 1.0` | Factor | `0.1` = strong smoothing / slower readout; `0.8` = light smoothing / fast tracking of true value; `1.0` = no smoothing (raw). |
| `faultStreakLimit` | `3` | `1 .. 255` | Ticks | Consecutive fault reads before `isValid = false` (at 5 Hz: `3` = 600 ms trip delay, ideal balance against EMI spikes). |

### 5.2 Tuning & Configuration Decision Matrix

| Scenario / Goal | Recommended Setting | Trade-off / Rationale |
| :--- | :--- | :--- |
| **EU 230 V / 50 Hz mains** | `filter = FILTER_50HZ` *(Default)* | Maximum 50 Hz SSR/mains hum rejection. Use `FILTER_60HZ` in 60 Hz regions (US/JP). |
| **Standard 5 Hz (200 ms) PID loop** | `averaging = SAMPLES_4` *(Default)* | Conversion takes ~160 ms (auto mode), fitting cleanly inside the 200 ms loop. `SAMPLES_8`/`16` exceed 200 ms and cause stale reads in continuous 5 Hz polling. |
| **Fastest response (low lag)** | `averaging = SAMPLES_1` or `2`, `emaAlpha = 0.5 .. 0.8` | Minimal phase lag for fast PID derivative (`D`), but higher high-frequency noise. |
| **Noisy / long unshielded TC wires** | `medianFilterEnabled = true`, `medianWindowSize = 3`, `emaAlpha = 0.2 .. 0.3` | Rejects single-tick EMI spikes completely without adding exponential lag to normal ramps. Use window `5` only for persistent 2-tick burst noise (adds ~2 ticks / 400 ms delay). |
| **Raw unconditioned signal (debug)** | `medianFilterEnabled = false`, `emaFilterEnabled = false`, `tcOffsetC = 0.0` | `temperatureC` equals `rawTemperatureC` directly. |
| **Board / ambient CJ error** | Adjust `cjOffsetC` (`-8.0 .. +7.9375 °C`) | Compensates PCB self-heating near the MAX31856 IC before internal linearization. |
| **Probe / tip offset calibration** | Adjust `tcOffsetC` (`-20.0 .. +20.0 °C`) | Linearly shifts the thermocouple reading after linearization (e.g., against an external K-type reference). |
| **Heavy EMI near SSR switching** | `faultStreakLimit = 3 .. 5` | Prevents 1–2 cycle EMI glitches from tripping a false open-circuit alarm. Keep `>= 1`; at 5 Hz, `3` = 600 ms trip delay. |

---

## 6. Public API Reference

Defined across [`include/sensor/max31856_types.hpp`](include/sensor/max31856_types.hpp), [`include/sensor/max31856.hpp`](include/sensor/max31856.hpp), [`include/filter/filter_types.hpp`](include/filter/filter_types.hpp), and [`include/filter/filter_chain.hpp`](include/filter/filter_chain.hpp):

### Core Driver Class

| Method | Return Type | Description |
| :--- | :---: | :--- |
| `MAX31856(spiHost, csPin, config)` | Constructor | Instantiates driver for a specific SPI host and CS GPIO pin. |
| `~MAX31856()` | Destructor | Unregisters SPI device handle and frees SPI bus resources. |
| `begin(skipPriming = false)` | `bool` | Initializes SPI bus interface, programs registers, and primes filter. |
| `read()` | `SensorReading` | Executes 16-byte burst read, decodes temperatures, checks faults, and updates EMA. |
| `initHardware()` | `bool` | Programs registers `CR0..CJTO` and unmasks hardware faults. |
| `applyConfig(config)` | `bool` | Applies runtime configuration changes and verifies registers via readback. |
| `resetFilter(initialTemp)` | `void` | Resets EMA filter state and preloads it with a specific temperature. |
| `triggerOneShot()` | `bool` | Sets `1SHOT` bit in `CR0` to trigger an on-demand conversion. |
| `clearFaultRegister()` | `void` | Clears latched hardware fault bits (in interrupt mode). |
| `conversionTimeMs()` | `uint32_t` | Calculates required first-conversion time in ms for active filter & averaging settings. |
| `readRegister(regAddr)` | `uint8_t` | Reads a single 8-bit register over SPI. |
| `readRegisters(startReg, buf, len)` | `bool` | Reads consecutive registers in a single atomic SPI burst transaction. |
| `writeRegister(regAddr, value)` | `bool` | Writes a single 8-bit value to a register over SPI. |
| `verifyConfig(cr0, cr1, cjto)` | `bool` | Reads back and validates all configuration and threshold registers. |

### Data Structures & Enums

* **`ThermocoupleType`:** `TYPE_K` (default), `TYPE_B`, `TYPE_E`, `TYPE_J`, `TYPE_N`, `TYPE_R`, `TYPE_S`, `TYPE_T`.
* **`NoiseFilter`:** `FILTER_50HZ` (default, European mains), `FILTER_60HZ`.
* **`AveragingMode`:** `SAMPLES_1`, `SAMPLES_2`, `SAMPLES_4` (default), `SAMPLES_8`, `SAMPLES_16`.
* **`ConversionMode`:** `CONTINUOUS` (default), `ONE_SHOT`.
* **`FaultFlags`:** Decoded hardware fault states:
  * `openCircuit`: Thermocouple wire disconnected or open.
  * `overUnderVoltage`: Input voltage outside valid rails.
  * `tcLow` / `tcHigh`: TC temperature exceeded threshold limits.
  * `cjLow` / `cjHigh`: Cold junction temperature exceeded threshold limits.
  * `tcOutOfRange` / `cjOutOfRange`: Sensor value exceeded physical operating limits.
* **`SensorReading`:**
  * `temperatureC`: Filtered thermocouple temperature in °C (or `FAILSAFE_DISCONNECTED_TEMP_C = 999.0f` on fault).
  * `rawTemperatureC`: Unfiltered thermocouple temperature in °C.
  * `coldJunctionC`: Cold junction IC temperature in °C.
  * `fault`: Decoded `FaultFlags` structure.
  * `timestampMs`: Timestamp of acquisition (`esp_timer_get_time()` in ms).
  * `isValid`: `true` if reading is valid and verified.
* **`filter::FilterChain` / `filter::FilterConfig`:**
  * `applyConfig(config)` configures `tcOffsetC`, `medianEnabled`, `medianWindowSize`, `emaEnabled`, and `emaAlpha` atomically from `filter::FilterConfig`.
  * `apply(rawTempC, canSeed)` executes `+tcOffsetC -> MedianFilter -> EmaFilter`.
  * `reset()` clears filter state (uninitialized); `reset(initialTempC)` pre-seeds with a finite temperature (or calls `reset()` on `NaN`/`Inf`).

### Helper Functions & Register Math (`sensor::detail`)

Pure, stateless C++20 helper functions located in `sensor::detail` for deterministic bitfield packing, register encoding, and direct unit-testability:

| Helper Function | Return Type | Description |
| :--- | :---: | :--- |
| `encodeCjThreshold(tempC)` | `uint8_t` | Encodes cold junction threshold with rounding & clamping to `[-128, 127]` ($1\,^\circ\text{C}$ / LSB). |
| `encodeTcThreshold(tempC)` | `int16_t` | Encodes TC threshold with rounding & clamping to `[-2048, 2047.9375]` ($0.0625\,^\circ\text{C}$ / LSB). |
| `encodeCjto(offset)` | `int8_t` | Encodes calibration offset with rounding & clamping to `[-8.0, 7.9375]` ($0.0625\,^\circ\text{C}$ / LSB). |
| `computeCr0(mode, filter)` | `uint8_t` | Computes CR0 byte from conversion mode and mains filter notch setting. |
| `computeCr1(averaging, tcType)` | `uint8_t` | Computes CR1 byte from sample averaging and thermocouple type setting. |
| `decodeThermocoupleTemp(high, mid, low)` | `float` | Decodes 19-bit signed temperature from LTCB registers with defensive reserved bit masking. |
| `decodeColdJunctionTemp(high, low)` | `float` | Decodes 14-bit signed temperature from CJT registers ($0.015625\,^\circ\text{C}$ / LSB). |
| `calculateConversionTimeMs(filter, averaging)` | `uint32_t` | Calculates required first-conversion time in ms from Table 2 of the datasheet. |

---

## 7. C++20 Usage Example

### Parallel Multi-Sensor Initialization Pattern
To avoid accumulating serial priming delays ($2 \times 339\,\text{ms} \approx 680\,\text{ms}$ at boot), use the parallel startup pattern:

```cpp
#include "sensor/max31856.hpp"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <algorithm>

constexpr const char* TAG = "SENSOR_DEMO";

void sensor_task(void* pvParameters)
{
    // 1. Configure sensor parameters
    sensor::MAX31856Config cfg;
    cfg.tcType           = sensor::ThermocoupleType::TYPE_K;
    cfg.filter           = sensor::NoiseFilter::FILTER_50HZ;
    cfg.averaging        = sensor::AveragingMode::SAMPLES_4;
    cfg.emaFilterEnabled = true;
    cfg.emaAlpha         = 0.3f;
    cfg.faultStreakLimit = 3;

    // 2. Instantiate dual-channel sensors
    sensor::MAX31856 topSensor(SPI2_HOST, GPIO_NUM_10, cfg);
    sensor::MAX31856 botSensor(SPI2_HOST, GPIO_NUM_11, cfg);

    // 3. Parallel hardware init (skipping priming delays)
    if (!topSensor.begin(true) || !botSensor.begin(true)) {
        ESP_LOGE(TAG, "Sensor hardware initialization failed!");
        vTaskDelete(nullptr);
    }

    // 4. Wait once for the longest conversion cycle (289 ms + 50 ms margin = 339 ms)
    uint32_t waitMs = std::max(topSensor.conversionTimeMs(), botSensor.conversionTimeMs()) + 50;
    vTaskDelay(pdMS_TO_TICKS(waitMs));

    // 5. Prime initial reading & EMA baseline
    topSensor.read();
    botSensor.read();

    ESP_LOGI(TAG, "Sensors initialized and primed successfully.");

    // 6. Cyclic 5 Hz (200 ms) Control Loop
    TickType_t lastWakeTime = xTaskGetTickCount();
    while (true) {
        sensor::SensorReading topReading = topSensor.read();
        sensor::SensorReading botReading = botSensor.read();

        if (topReading.isValid && botReading.isValid) {
            ESP_LOGI(TAG, "Top: %.1f°C (CJ: %.1f°C) | Bottom: %.1f°C (CJ: %.1f°C)",
                     topReading.temperatureC, topReading.coldJunctionC,
                     botReading.temperatureC, botReading.coldJunctionC);
        } else {
            if (topReading.fault.openCircuit) {
                ESP_LOGE(TAG, "CRITICAL: Top thermocouple open-circuit!");
            }
            if (botReading.fault.openCircuit) {
                ESP_LOGE(TAG, "CRITICAL: Bottom thermocouple open-circuit!");
            }
        }

        vTaskDelayUntil(&lastWakeTime, pdMS_TO_TICKS(200));
    }
}
```

---

## 8. Unit Tests & Verification

The component includes 43 Unity unit tests in [`test/test_sensor.cpp`](test/test_sensor.cpp) and 4 signal-conditioning tests in [`test/test_filter.cpp`](test/test_filter.cpp) covering data structures, digital filtering, register math, deglitching, fault handling, bus error recovery, and hardware lifecycle:

| Test Case | Category | Description |
| :--- | :---: | :--- |
| `test_sensor_config_defaults` | Configuration | Verifies default Type-K, 50 Hz filter, $\alpha=0.3$, and streak limit of 3. |
| `test_sensor_reading_defaults` | Data Model | Confirms clean zero-initialization and `isValid = false` on fresh readings. |
| `test_sensor_ema_math` | Signal Processing | Validates discrete EMA equation $y_k = \alpha x_k + (1-\alpha) y_{k-1}$. |
| `test_sensor_ema_step_response_convergence` | Signal Processing | Tests step response convergence from 25 °C to 200 °C over 30 cycles. |
| `test_sensor_cjto_temperature_offset_math` | Calibration | Verifies arithmetic of applied calibration offset on temperature channels. |
| `test_sensor_fault_flag_isolation` | Fault Handling | Asserts individual fault flags set independently without cross-talk. |
| `test_sensor_fault_flags_has_fault` | Fault Handling | Verifies `hasFault()` returns `true` for any non-zero fault status. |
| `test_sensor_temperature_decoding_math` | Register Math | Validates 19-bit signed integer decoding and negative temp resolution. |
| `test_sensor_cjto_register_encoding_math` | Register Math | Verifies `CJTO` register clamping and 4-bit fractional rounding. |
| `test_sensor_fault_streak_deglitch` | Robustness | Asserts single-cycle EMI glitches do not invalidate active readings. |
| `test_sensor_ema_noise_spike_attenuation` | Signal Processing | Confirms 50 °C noise spikes are attenuated by the EMA filter. |
| `test_sensor_register_calculation_math` | Register Math | Tests CR0 and CR1 bitfield packing for various sensor chemistries. |
| `test_sensor_get_latest_copy_semantics` | Concurrency | Asserts safe copy semantics for latest cached readings. |
| `test_sensor_cjhf_cjlf_encoding` | Register Math | Verifies signed 8-bit encoding and clamping for cold junction thresholds. |
| `test_sensor_tc_threshold_encoding` | Register Math | Validates 16-bit signed encoding and clamping for thermocouple limits. |
| `test_sensor_ltcbl_reserved_bits_masking` | Register Math | Asserts reserved bits 4:0 in `LTCBL` are masked out before assembly. |
| `test_sensor_conversion_time_ms` | Timing | Verifies Table 2 conversion time calculations for all filter/sample modes. |
| `test_sensor_ema_not_seeded_on_fault` | Bugfix Coverage | Confirms EMA filter will not seed from 0 °C on a faulted startup read. |
| `test_sensor_fault_streak_no_overflow` | Bugfix Coverage | Proves streak counter capping prevents 8-bit overflow on permanent faults. |
| `test_sensor_por_brownout_detection` | Bugfix Coverage | Validates IC Power-On Reset / Brownout detection when CR0/MASK reset. |
| `test_sensor_post_pattern_toggle_logic` | Hardware POST | Verifies distinct CR1 bitfield decoding and patterns for boot toggle test. |
| `test_sensor_driver_lifecycle_and_post` | Driver Lifecycle | Mocks SPI hardware begin(), testing pattern toggle failures and retry logic. |
| `test_sensor_driver_normal_read_and_filtering` | Mock Integration | Verifies 16-byte burst read, cold junction decoding, and EMA convergence. |
| `test_sensor_driver_fault_deglitching_and_trip` | Robustness | Validates transient fault masking up to limit and immediate invalidation on trip. |
| `test_sensor_driver_por_brownout_recovery` | Resilience | Simulates mid-operation brownout, verifying auto-detection and silent re-init. |
| `test_sensor_driver_apply_config` | Configuration | Tests dynamic reconfiguration via applyConfig() without bus re-allocation. |
| `test_sensor_driver_conversion_times` | Timing | Verifies dynamic query of hardware conversion times via conversionTimeMs(). |
| `test_sensor_driver_filter_reset_oneshot_and_bounds` | Edge Cases | Tests resetFilter(), one-shot mode handling, and out-of-range bounds checking. |
| `test_sensor_driver_uninitialized_guards` | Defensive Guard | Verifies read(), oneshot(), and register operations cleanly reject null handle. |
| `test_sensor_driver_spi_failure_handling` | Robustness | Validates driver behavior under burst read SPI transmit failures. |
| `test_sensor_driver_burst_read_bounds_validation` | Memory Safety | Asserts readRegisters() bounds check rejects zero or oversized buffers. |
| `test_sensor_driver_verify_config_mismatches` | Diagnostics | Tests register verification failures on CR0, CR1, MASK, and CJTO mismatches. |
| `test_sensor_driver_begin_with_priming` | Lifecycle | Verifies begin() continuous conversion priming delays and non-continuous exits. |
| `test_sensor_driver_apply_config_branches` | Configuration | Tests applyConfig() parameter updates including averaging and noise filters. |
| `test_sensor_driver_nan_inf_robustness` | Safety Guard | Tests driver boundary clamping and rejection of NaN/Inf temperatures and alpha. |
| `test_sensor_driver_post_pattern_mismatch_and_step_failures` | Boot Diagnostics | Tests POST pattern readback mismatch and Step 1-4 write failure handling. |
| `test_sensor_driver_por_deep_recovery_lifecycle` | Hardware Recovery | Validates full edge-triggered state transitions during POR recovery. |
| `test_sensor_driver_fault_streak_saturation_and_ema_seeding` | Signal Filtering | Asserts fault streak saturation without overflow and clean post-fault EMA seed. |
| `test_sensor_driver_apply_config_write_failures` | Error Handling | Tests threshold and CJTO write and readback verification error branches. |
| `test_sensor_driver_init_retries_and_step_failures` | Resilience | Tests retry exhaustion, handle cleanup, and Step 1-4 failure logging. |
| `test_sensor_driver_por_recovery_lifecycle_edges` | Recovery Cycle | Tests multi-cycle falling-edge recovery transitions following IC power loss. |

---

## 9. CMake Integration

Defined in [`CMakeLists.txt`](CMakeLists.txt):

```cmake
idf_component_register(
    SRCS
        "max31856.cpp"
        "filter_chain.cpp"
    INCLUDE_DIRS "include"
    REQUIRES freertos driver esp_driver_spi esp_driver_gpio esp_timer
    PRIV_REQUIRES log
)

target_enable_strict_warnings(${COMPONENT_LIB})
```

---

## 10. 📜 License

Copyright (C) 2026 EM-OpenTech

This component is part of the BGA Reflow Controller project and is licensed under the **GNU Affero General Public License v3.0 (AGPL-3.0-or-later)**.

* **SPDX-FileCopyrightText:** `2026 EM-OpenTech`
* **SPDX-License-Identifier:** `AGPL-3.0-or-later`

See the project root [`LICENSE`](../../LICENSE) file for the full license text.
