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

#include "filter/filter_types.hpp"
#include <array>
#include <cstdint>

namespace filter {

// ============================================================================
// Median Filter (Spike Rejection, 3 or 5 Samples)
// ============================================================================

class MedianFilter {
public:
    void setEnabled(bool enabled);
    void setWindowSize(uint8_t windowSize);

    [[nodiscard]] bool isEnabled() const { return _enabled; }
    [[nodiscard]] uint8_t getWindowSize() const { return _windowSize; }

    [[nodiscard]] float apply(float valueC);
    void reset();
    void reset(float initialValueC);

private:
    bool _enabled = MEDIAN_DEFAULT_ENABLED;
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

    [[nodiscard]] float apply(float valueC, bool canSeed = true);
    void reset();
    void reset(float initialValueC);

private:
    bool _enabled = EMA_DEFAULT_ENABLED;
    bool _initialized = false;
    float _alpha = EMA_DEFAULT_ALPHA;
    float _stateC = 0.0f;
};

// ============================================================================
// FilterChain: +TC Offset -> MedianFilter -> EmaFilter
// ============================================================================

class FilterChain {
public:
    void applyConfig(const FilterConfig& config);
    void setTcOffset(float offsetC);
    void setMedianEnabled(bool enabled);
    void setMedianWindowSize(uint8_t windowSize);
    void setEmaEnabled(bool enabled);
    void setEmaAlpha(float alpha);

    [[nodiscard]] float getTcOffset() const { return _tcOffsetC; }
    [[nodiscard]] bool isMedianEnabled() const { return _median.isEnabled(); }
    [[nodiscard]] uint8_t getMedianWindowSize() const { return _median.getWindowSize(); }
    [[nodiscard]] bool isEmaEnabled() const { return _ema.isEnabled(); }
    [[nodiscard]] float getEmaAlpha() const { return _ema.getAlpha(); }

    /**
     * @brief Applies TC calibration offset, median spike rejection, and EMA smoothing.
     * @param rawTempC Raw thermocouple temperature from hardware (°C).
     * @param canSeed True when reading is fault-free and safe for seeding filters.
     * @return Calibrated and filtered temperature (°C).
     */
    [[nodiscard]] float apply(float rawTempC, bool canSeed = true);

    void reset();
    void reset(float initialTempC);

private:
    float _tcOffsetC = TC_OFFSET_DEFAULT_C;
    MedianFilter _median;
    EmaFilter _ema;
};

} // namespace filter
