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
 * @file filter_types.hpp
 * @brief Public types, defaults, and parameter limits for the signal filter module.
 *
 * Serves as the module legend for configurable filter parameters (TC offset,
 * median spike rejection, EMA smoothing) without pulling in implementation details.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#pragma once

#include <cmath>
#include <cstdint>

namespace filter {

// ============================================================================
// Constants, Defaults & Valid Parameter Ranges (Legend)
// ============================================================================

/// Minimum supported median filter window size (samples)
inline constexpr uint8_t MEDIAN_MIN_WINDOW = 3U;

/// Maximum supported median filter window size (samples)
inline constexpr uint8_t MEDIAN_MAX_WINDOW = 5U;

/// Default median filter window size (samples)
inline constexpr uint8_t MEDIAN_DEFAULT_WINDOW = 3U;

/// Default median filter enable state
inline constexpr bool MEDIAN_DEFAULT_ENABLED = false;

/// Minimum allowed EMA smoothing factor (slowest response, max smoothing)
inline constexpr float EMA_MIN_ALPHA = 0.01f;

/// Maximum allowed EMA smoothing factor (1.0 = pass-through, no smoothing)
inline constexpr float EMA_MAX_ALPHA = 1.0f;

/// Default EMA smoothing factor
inline constexpr float EMA_DEFAULT_ALPHA = 0.3f;

/// Default EMA filter enable state
inline constexpr bool EMA_DEFAULT_ENABLED = false;

/// Minimum allowed thermocouple software calibration offset (°C)
inline constexpr float TC_OFFSET_MIN_C = -20.0f;

/// Maximum allowed thermocouple software calibration offset (°C)
inline constexpr float TC_OFFSET_MAX_C = 20.0f;

/// Default thermocouple software calibration offset (°C)
inline constexpr float TC_OFFSET_DEFAULT_C = 0.0f;

// ============================================================================
// Filter Configuration Structure
// ============================================================================

/// Configuration parameters for FilterChain (+TC Offset -> Median -> EMA)
struct FilterConfig {
    float tcOffsetC = TC_OFFSET_DEFAULT_C;            ///< Software calibration offset [-20.0 .. +20.0 °C]
    bool medianEnabled = MEDIAN_DEFAULT_ENABLED;      ///< Enable spike-rejection median filter
    uint8_t medianWindowSize = MEDIAN_DEFAULT_WINDOW; ///< Median window size (3 or 5 samples)
    bool emaEnabled = EMA_DEFAULT_ENABLED;            ///< Enable exponential moving average smoothing
    float emaAlpha = EMA_DEFAULT_ALPHA;               ///< EMA alpha factor [0.01 .. 1.0]

    /**
     * @brief Validate all filter configuration parameters against documented limits.
     * @return true if all fields are finite and within valid ranges.
     */
    [[nodiscard]] inline bool isValid() const {
        if (!std::isfinite(tcOffsetC) || tcOffsetC < TC_OFFSET_MIN_C || tcOffsetC > TC_OFFSET_MAX_C) {
            return false;
        }
        if (medianWindowSize != MEDIAN_MIN_WINDOW && medianWindowSize != MEDIAN_MAX_WINDOW) {
            return false;
        }
        if (!std::isfinite(emaAlpha) || emaAlpha < EMA_MIN_ALPHA || emaAlpha > EMA_MAX_ALPHA) {
            return false;
        }
        return true;
    }
};

} // namespace filter
