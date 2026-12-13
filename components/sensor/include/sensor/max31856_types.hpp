/*
 * SPDX-FileCopyrightText: 2026 EM-OpenTech
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published
 * by the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

/**
 * @file max31856_types.hpp
 * @brief Public types, defaults, and parameter limits for the sensor module.
 *
 * Serves as the hardware-agnostic module legend for MAX31856 configuration,
 * valid parameter ranges, fault flags, and sensor readings. Contains no ESP-IDF
 * SPI/GPIO driver dependencies so UI, storage, and control modules can include it
 * directly.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#pragma once

#include "filter/filter_types.hpp"
#include <cmath>
#include <cstdint>

namespace sensor {

// ============================================================================
// Constants, Defaults & Valid Parameter Ranges (Legend)
// ============================================================================

/// Default SPI clock speed in Hz (200 kHz for maximum bus stability & long wiring)
inline constexpr uint32_t DEFAULT_MAX31856_SPI_SPEED_HZ = 200000U;

/// Fail-safe temperature assigned to invalid/disconnected readings (°C) to prevent PID runaway
inline constexpr float FAILSAFE_DISCONNECTED_TEMP_C = 999.0f;

/// Minimum physically sane thermocouple temperature accepted by software sanity guard (°C)
inline constexpr float SANE_TEMP_MIN_C = -100.0f;

/// Maximum physically sane thermocouple temperature accepted by software sanity guard (°C)
inline constexpr float SANE_TEMP_MAX_C = 1850.0f;

/// Minimum hardware-encodable thermocouple fault threshold (°C, 0.0625 °C/LSB)
inline constexpr float TC_FAULT_TEMP_MIN_C = -2048.0f;

/// Maximum hardware-encodable thermocouple fault threshold (°C, 0.0625 °C/LSB)
inline constexpr float TC_FAULT_TEMP_MAX_C = 2047.9375f;

/// Default high thermocouple fault threshold (°C)
inline constexpr float DEFAULT_TC_HIGH_FAULT_TEMP_C = 300.0f;

/// Default low thermocouple fault threshold (°C)
inline constexpr float DEFAULT_TC_LOW_FAULT_TEMP_C = -10.0f;

/// Minimum hardware-encodable cold-junction fault threshold (°C, 1 °C/LSB)
inline constexpr float CJ_FAULT_TEMP_MIN_C = -128.0f;

/// Maximum hardware-encodable cold-junction fault threshold (°C, 1 °C/LSB)
inline constexpr float CJ_FAULT_TEMP_MAX_C = 127.0f;

/// Default cold-junction high fault threshold (°C)
inline constexpr float DEFAULT_CJ_HIGH_FAULT_TEMP_C = 85.0f;

/// Default cold-junction low fault threshold (°C)
inline constexpr float DEFAULT_CJ_LOW_FAULT_TEMP_C = -20.0f;

/// Minimum hardware cold-junction calibration offset (°C, CJTO register)
inline constexpr float CJ_OFFSET_MIN_C = -8.0f;

/// Maximum hardware cold-junction calibration offset (°C, CJTO register)
inline constexpr float CJ_OFFSET_MAX_C = 7.9375f;

/// Hardware cold-junction calibration offset step size (°C/LSB)
inline constexpr float CJ_OFFSET_STEP_C = 0.0625f;

/// Default cold-junction calibration offset (°C)
inline constexpr float DEFAULT_CJ_OFFSET_C = 0.0f;

/// Minimum software thermocouple calibration offset (°C)
inline constexpr float TC_OFFSET_MIN_C = filter::TC_OFFSET_MIN_C;

/// Maximum software thermocouple calibration offset (°C)
inline constexpr float TC_OFFSET_MAX_C = filter::TC_OFFSET_MAX_C;

/// Default software thermocouple calibration offset (°C)
inline constexpr float DEFAULT_TC_OFFSET_C = filter::TC_OFFSET_DEFAULT_C;

/// Supported median filter window size (small, rejects 1-tick spikes)
inline constexpr uint8_t MEDIAN_WINDOW_SMALL = filter::MEDIAN_MIN_WINDOW;

/// Supported median filter window size (large, rejects 2-tick spikes)
inline constexpr uint8_t MEDIAN_WINDOW_LARGE = filter::MEDIAN_MAX_WINDOW;

/// Minimum EMA alpha smoothing factor
inline constexpr float EMA_ALPHA_MIN = filter::EMA_MIN_ALPHA;

/// Maximum EMA alpha smoothing factor (1.0 = no smoothing)
inline constexpr float EMA_ALPHA_MAX = filter::EMA_MAX_ALPHA;

/// Default Exponential Moving Average (EMA) alpha filter factor
inline constexpr float DEFAULT_EMA_ALPHA = filter::EMA_DEFAULT_ALPHA;

/// Minimum consecutive fault readings threshold
inline constexpr uint8_t FAULT_STREAK_MIN = 1U;

/// Number of consecutive fault readings required before latching a hardware sensor error
inline constexpr uint8_t DEFAULT_FAULT_STREAK_THRESHOLD = 3U;

// ============================================================================
// MAX31856 Enums
// ============================================================================

/**
 * @brief Supported thermocouple sensor types according to MAX31856 CR1 register.
 */
enum class ThermocoupleType : uint8_t {
    TYPE_B = 0x00,
    TYPE_E = 0x01,
    TYPE_J = 0x02,
    TYPE_K = 0x03, ///< Standard for Reflow Stations
    TYPE_N = 0x04,
    TYPE_R = 0x05,
    TYPE_S = 0x06,
    TYPE_T = 0x07
};

/**
 * @brief Mains frequency rejection filter settings.
 */
enum class NoiseFilter : uint8_t {
    FILTER_60HZ = 0x00, ///< 60 Hz mains rejection
    FILTER_50HZ = 0x01  ///< 50 Hz mains rejection (Standard for EU)
};

/**
 * @brief Internal IC sample averaging modes.
 */
enum class AveragingMode : uint8_t {
    SAMPLES_1 = 0x00, ///< 1 sample (no internal averaging)
    SAMPLES_2 = 0x01, ///< 2 samples
    SAMPLES_4 = 0x02, ///< 4 samples (Recommended balance)
    SAMPLES_8 = 0x03, ///< 8 samples
    SAMPLES_16 = 0x04 ///< 16 samples (Max filtering, slower conversion)
};

/**
 * @brief Conversion operating mode.
 */
enum class ConversionMode : uint8_t {
    ONE_SHOT = 0x00,  ///< Manual trigger
    CONTINUOUS = 0x01 ///< Automatic background conversion
};

// ============================================================================
// MAX31856 Data & Configuration Structures
// ============================================================================

/// Bitfield representation of MAX31856 Status Register (0x0F)
struct FaultFlags {
    bool openCircuit = false;      ///< Thermocouple wire disconnected / open
    bool overUnderVoltage = false; ///< Input voltage outside allowed range
    bool tcLow = false;            ///< Thermocouple temp below LTLF threshold
    bool tcHigh = false;           ///< Thermocouple temp above LTHF threshold
    bool cjLow = false;            ///< Cold junction temp below CJLF threshold
    bool cjHigh = false;           ///< Cold junction temp above CJHF threshold
    bool tcOutOfRange = false;     ///< Thermocouple temp outside physical sensor limits
    bool cjOutOfRange = false;     ///< Cold junction temp outside IC limits (-55°C to +125°C)
    uint8_t rawByte = 0x00;        ///< Raw fault register byte

    /**
     * @brief Check if any hardware fault condition is active.
     * @return true if raw register byte is non-zero or any fault flag is set.
     */
    [[nodiscard]] bool hasFault() const {
        return rawByte != 0x00 || openCircuit || overUnderVoltage || tcLow || tcHigh || cjLow || cjHigh ||
               tcOutOfRange || cjOutOfRange;
    }
};

/// Structure holding the output of a single sensor read cycle
struct SensorReading {
    float temperatureC = 0.0f;    ///< Filtered thermocouple temperature in °C
    float rawTemperatureC = 0.0f; ///< Unfiltered raw thermocouple temperature in °C
    float coldJunctionC = 0.0f;   ///< Cold junction internal IC temperature in °C
    FaultFlags fault;             ///< Decoded fault flags
    uint32_t timestampMs = 0;     ///< Timestamp of reading (esp_timer_get_time() in ms)
    bool isValid = false;         ///< True if reading is valid and verified
};

/// Comprehensive MAX31856 Configuration Structure
struct MAX31856Config {
    ThermocoupleType tcType = ThermocoupleType::TYPE_K;        ///< Thermocouple chemistry type
    NoiseFilter filter = NoiseFilter::FILTER_50HZ;             ///< Mains noise rejection filter (50Hz / 60Hz)
    AveragingMode averaging = AveragingMode::SAMPLES_4;        ///< Internal hardware averaging mode
    ConversionMode mode = ConversionMode::CONTINUOUS;          ///< Continuous or one-shot conversion mode

    float tcHighFaultTempC = DEFAULT_TC_HIGH_FAULT_TEMP_C;     ///< High TC fault threshold [-2048.0 .. 2047.9375 °C]
    float tcLowFaultTempC = DEFAULT_TC_LOW_FAULT_TEMP_C;       ///< Low TC fault threshold [-2048.0 .. 2047.9375 °C]
    float cjHighFaultTempC = DEFAULT_CJ_HIGH_FAULT_TEMP_C;     ///< High CJ fault threshold [-128.0 .. 127.0 °C]
    float cjLowFaultTempC = DEFAULT_CJ_LOW_FAULT_TEMP_C;       ///< Low CJ fault threshold [-128.0 .. 127.0 °C]
    float cjOffsetC = DEFAULT_CJ_OFFSET_C;                     ///< CJ hardware offset [-8.0 .. +7.9375 °C]
    float tcOffsetC = DEFAULT_TC_OFFSET_C;                     ///< TC software offset [-20.0 .. +20.0 °C]

    bool medianFilterEnabled = filter::MEDIAN_DEFAULT_ENABLED; ///< Enable software median spike filter
    uint8_t medianWindowSize = filter::MEDIAN_DEFAULT_WINDOW;  ///< Median window size (3 or 5 samples)
    bool emaFilterEnabled = filter::EMA_DEFAULT_ENABLED;       ///< Enable software EMA smoothing filter
    float emaAlpha = DEFAULT_EMA_ALPHA;                        ///< EMA alpha smoothing factor [0.01 .. 1.0]
    uint8_t faultStreakLimit = DEFAULT_FAULT_STREAK_THRESHOLD; ///< Consecutive fault reads [1 .. 255]

    /**
     * @brief Validate all configuration fields against hardware and filter limits.
     * @return true if all values are finite, thresholds are ordered (low < high), and limits hold.
     */
    [[nodiscard]] inline bool isValid() const {
        if (!std::isfinite(tcHighFaultTempC) || tcHighFaultTempC < TC_FAULT_TEMP_MIN_C ||
            tcHighFaultTempC > TC_FAULT_TEMP_MAX_C) {
            return false;
        }
        if (!std::isfinite(tcLowFaultTempC) || tcLowFaultTempC < TC_FAULT_TEMP_MIN_C ||
            tcLowFaultTempC > TC_FAULT_TEMP_MAX_C || tcLowFaultTempC >= tcHighFaultTempC) {
            return false;
        }
        if (!std::isfinite(cjHighFaultTempC) || cjHighFaultTempC < CJ_FAULT_TEMP_MIN_C ||
            cjHighFaultTempC > CJ_FAULT_TEMP_MAX_C) {
            return false;
        }
        if (!std::isfinite(cjLowFaultTempC) || cjLowFaultTempC < CJ_FAULT_TEMP_MIN_C ||
            cjLowFaultTempC > CJ_FAULT_TEMP_MAX_C || cjLowFaultTempC >= cjHighFaultTempC) {
            return false;
        }
        if (!std::isfinite(cjOffsetC) || cjOffsetC < CJ_OFFSET_MIN_C || cjOffsetC > CJ_OFFSET_MAX_C) {
            return false;
        }
        if (!std::isfinite(tcOffsetC) || tcOffsetC < TC_OFFSET_MIN_C || tcOffsetC > TC_OFFSET_MAX_C) {
            return false;
        }
        if (medianWindowSize != MEDIAN_WINDOW_SMALL && medianWindowSize != MEDIAN_WINDOW_LARGE) {
            return false;
        }
        if (!std::isfinite(emaAlpha) || emaAlpha < EMA_ALPHA_MIN || emaAlpha > EMA_ALPHA_MAX) {
            return false;
        }
        if (faultStreakLimit < FAULT_STREAK_MIN) {
            return false;
        }
        return true;
    }
};

} // namespace sensor
