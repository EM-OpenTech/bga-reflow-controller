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
 * @file output_types.hpp
 * @brief Public types, defaults, and parameter limits for the output module.
 *
 * Serves as the hardware-agnostic module legend for SSR DZC modulation parameters,
 * valid power/frequency ranges, output channel identifiers, and buzzer patterns.
 * Contains no ESP-IDF GPIO/timer driver or pin-config dependencies so UI, web,
 * storage, and control modules can include it directly.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#pragma once

#include <cstddef>
#include <cstdint>

namespace output {

// ============================================================================
// Output Channel Identifiers & Limits
// ============================================================================

inline constexpr size_t OUTPUT_CHANNEL_COUNT = 5U; ///< Total managed physical output channels

/**
 * @enum OutputChannelId
 * @brief Logical identifiers for all physical actuator channels managed by OutputManager.
 */
enum class OutputChannelId : uint8_t {
    SSR_TOP = 0, ///< Top heating element Solid State Relay
    SSR_BOTTOM,  ///< Bottom pre-heater Solid State Relay
    FAN,         ///< Cooling fan auxiliary driver
    LAMP,        ///< Inspection light / work lamp driver
    BUZZER       ///< Acoustic alarm piezo buzzer output
};

/**
 * @struct OutputStateSnapshot
 * @brief Consistent point-in-time snapshot of all logical output and lockout states.
 */
struct OutputStateSnapshot {
    bool ssrTopOn = false;       ///< Effective Top SSR state (false when inhibited or simulated)
    bool ssrBottomOn = false;    ///< Effective Bottom SSR state (false when inhibited or simulated)
    bool fanOn = false;          ///< Cooling fan state
    bool lampOn = false;         ///< Inspection lamp state
    bool buzzerOn = false;       ///< Acoustic buzzer state
    bool inhibited = false;      ///< True if safety inhibit lockout is active
    bool simulationMode = false; ///< True if simulation mode is active
};

// ============================================================================
// SSR Power & Distributive Zero Control (DZC) Limits
// ============================================================================

inline constexpr float MIN_POWER_PERCENT = 0.0f;        ///< Minimum requested heater power (0.0%, OFF)
inline constexpr float MAX_POWER_PERCENT = 100.0f;      ///< Maximum requested heater power (100.0%, full ON)
inline constexpr float POWER_RESOLUTION_PERCENT = 0.1f; ///< DZC modulation step resolution (0.1% / 1 permille)

inline constexpr uint8_t MAINS_FREQ_50_HZ = 50U;        ///< Supported 50 Hz AC mains frequency
inline constexpr uint8_t MAINS_FREQ_60_HZ = 60U;        ///< Supported 60 Hz AC mains frequency
inline constexpr uint8_t DEFAULT_MAINS_FREQ_HZ = MAINS_FREQ_50_HZ; ///< Default/fallback mains frequency (50 Hz)

inline constexpr uint64_t DZC_SLOT_50HZ_US = 40'000ULL;            ///< 40 ms = 2 full 50 Hz AC cycles
inline constexpr uint64_t DZC_SLOT_60HZ_US = 50'000ULL;            ///< 50 ms = 3 full 60 Hz AC cycles
inline constexpr uint16_t DZC_FULL_SCALE_PERMILLE = 1000U;         ///< 100.0% in 0.1% (permille) steps
inline constexpr uint16_t DZC_MIN_PHASE_PERMILLE = 0U;   ///< Minimum initial Bresenham phase offset (0 permille)
inline constexpr uint16_t DZC_MAX_PHASE_PERMILLE = 999U; ///< Maximum initial Bresenham phase offset (999 permille)
inline constexpr uint16_t DZC_PHASE_STAGGER_HALF_PERMILLE = 500U; ///< 50% phase offset for Top/Bottom staggering

/**
 * @struct SsrModulatorConfig
 * @brief Configurable initialization parameters for a DZC SsrModulator instance.
 *
 * Constraints:
 *   - @c mainsFreqHz: Only 50 or 60 Hz are supported; invalid values safely fall back to 50 Hz.
 *   - @c initialPhasePermille: Valid range [0..999]; out-of-range values fall back to 0.
 */
struct SsrModulatorConfig {
    uint8_t mainsFreqHz = DEFAULT_MAINS_FREQ_HZ;            ///< AC mains frequency in Hz (50 or 60)
    uint16_t initialPhasePermille = DZC_MIN_PHASE_PERMILLE; ///< Initial Bresenham accumulator offset [0..999]
};

// ============================================================================
// Acoustic Buzzer Patterns & Limits
// ============================================================================

inline constexpr size_t MAX_BUZZER_STEPS = 8U; ///< Maximum ON/OFF steps per rhythmic buzzer pattern

/**
 * @enum BuzzerPattern
 * @brief Rhythmic acoustic patterns for active piezo buzzer notification.
 */
enum class BuzzerPattern : uint8_t {
    NONE = 0,      ///< Silence / stop playback
    PREHEAT_DONE,  ///< Rhythmic double-beep (100 ms ON, 80 ms OFF, 200 ms ON)
    REFLOW_DONE,   ///< Celebratory tri-step (120 ms ON, 80 ms OFF, 120 ms ON, 80 ms OFF, 400 ms ON)
    TIMEOUT_ALERT, ///< Urgent staccato alarm (100 ms ON, 80 ms OFF x3, 300 ms ON)
    CLICK          ///< Crisp short feedback pip (40 ms ON)
};

/**
 * @struct BuzzerStep
 * @brief Single timed ON/OFF segment within a BuzzerPattern sequence.
 */
struct BuzzerStep {
    uint16_t durationMs = 0U; ///< Duration of this step in milliseconds
    bool on = false;          ///< Desired buzzer state during this step (true = ON, false = OFF)
};

} // namespace output
