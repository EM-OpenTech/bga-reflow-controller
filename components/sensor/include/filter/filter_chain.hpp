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
 * @file filter_chain.hpp
 * @brief Modular temperature signal conditioning: TC-Offset, MedianFilter, and EmaFilter.
 *
 * Decouples mathematical signal filtering from SPI sensor hardware drivers so
 * each stage can be configured, tested, and extended independently.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#pragma once

#include <array>
#include <cstdint>

namespace filter {

// ============================================================================
// Constants & Limits
// ============================================================================

inline constexpr uint8_t MEDIAN_MAX_WINDOW = 5U;
inline constexpr uint8_t MEDIAN_DEFAULT_WINDOW = 3U;
inline constexpr float EMA_DEFAULT_ALPHA = 0.3f;

// ============================================================================
// Median Filter (Spike Rejection, 3 or 5 Samples)
// ============================================================================

class MedianFilter {
public:
    void setEnabled(bool enabled);
    void setWindowSize(uint8_t windowSize);

    [[nodiscard]] bool isEnabled() const { return _enabled; }
    [[nodiscard]] uint8_t getWindowSize() const { return _windowSize; }

    [[nodiscard]] float apply(float value_C);
    void reset();
    void reset(float initialValue_C);

private:
    bool _enabled = false;
    uint8_t _windowSize = MEDIAN_DEFAULT_WINDOW;
    uint8_t _count = 0;
    uint8_t _index = 0;
    std::array<float, MEDIAN_MAX_WINDOW> _ring{};
};

// ============================================================================
// Exponential Moving Average (EMA) Filter
// ============================================================================

class EmaFilter {
public:
    void setEnabled(bool enabled);
    void setAlpha(float alpha);

    [[nodiscard]] bool isEnabled() const { return _enabled; }
    [[nodiscard]] float getAlpha() const { return _alpha; }

    [[nodiscard]] float apply(float value_C, bool canSeed = true);
    void reset();
    void reset(float initialValue_C);

private:
    bool _enabled = true;
    bool _initialized = false;
    float _alpha = EMA_DEFAULT_ALPHA;
    float _state_C = 0.0f;
};

// ============================================================================
// FilterChain: +TC Offset -> MedianFilter -> EmaFilter
// ============================================================================

class FilterChain {
public:
    void setTcOffset(float offset_C);
    void setMedianEnabled(bool enabled);
    void setMedianWindowSize(uint8_t windowSize);
    void setEmaEnabled(bool enabled);
    void setEmaAlpha(float alpha);

    [[nodiscard]] float getTcOffset() const { return _tcOffset_C; }
    [[nodiscard]] bool isMedianEnabled() const { return _median.isEnabled(); }
    [[nodiscard]] uint8_t getMedianWindowSize() const { return _median.getWindowSize(); }
    [[nodiscard]] bool isEmaEnabled() const { return _ema.isEnabled(); }
    [[nodiscard]] float getEmaAlpha() const { return _ema.getAlpha(); }

    /**
     * @brief Applies TC calibration offset, median spike rejection, and EMA smoothing.
     * @param rawTemp_C Raw thermocouple temperature from hardware (°C).
     * @param canSeed True when reading is fault-free and safe for seeding filters.
     * @return Calibrated and filtered temperature (°C).
     */
    [[nodiscard]] float apply(float rawTemp_C, bool canSeed = true);

    void reset();
    void reset(float initialTemp_C);

private:
    float _tcOffset_C = 0.0f;
    MedianFilter _median;
    EmaFilter _ema;
};

} // namespace filter
