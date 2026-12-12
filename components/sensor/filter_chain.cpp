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
 * @file filter_chain.cpp
 * @brief Implementation of MedianFilter, EmaFilter, and FilterChain.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#include "filter/filter_chain.hpp"
#include <algorithm>
#include <cmath>

namespace filter {

// ============================================================================
// MedianFilter Implementation
// ============================================================================

void MedianFilter::setEnabled(bool enabled) {
    if (_enabled != enabled) {
        _enabled = enabled;
        reset();
    }
}

void MedianFilter::setWindowSize(uint8_t windowSize) {
    const uint8_t sanitized = (windowSize == MEDIAN_MAX_WINDOW) ? MEDIAN_MAX_WINDOW : MEDIAN_DEFAULT_WINDOW;
    if (_windowSize != sanitized) {
        _windowSize = sanitized;
        reset();
    }
}

float MedianFilter::apply(float valueC) {
    if (!std::isfinite(valueC)) {
        return (_count > 0U) ? _ring.at((_index + _windowSize - 1U) % _windowSize) : 0.0f;
    }
    if (!_enabled) {
        return valueC;
    }

    _ring.at(_index) = valueC;
    _index = static_cast<uint8_t>((_index + 1U) % _windowSize);
    if (_count < _windowSize) {
        _count++;
    }

    std::array<float, MEDIAN_MAX_WINDOW> sorted = _ring;
    std::sort(sorted.begin(), sorted.begin() + _count);
    return sorted.at(_count / 2U);
}

void MedianFilter::reset() {
    _count = 0U;
    _index = 0U;
    _ring.fill(0.0f);
}

void MedianFilter::reset(float initialValueC) {
    if (!std::isfinite(initialValueC)) {
        reset();
        return;
    }
    _ring.fill(initialValueC);
    _count = _windowSize;
    _index = 0U;
}

// ============================================================================
// Exponential Moving Average (EMA) Filter
// ============================================================================

void EmaFilter::setEnabled(bool enabled) {
    _enabled = enabled;
}

void EmaFilter::setAlpha(float alpha) {
    if (std::isfinite(alpha) && alpha >= EMA_MIN_ALPHA && alpha <= EMA_MAX_ALPHA) {
        _alpha = alpha;
    }
}

float EmaFilter::apply(float valueC, bool canSeed) {
    if (!std::isfinite(valueC)) {
        return _initialized ? _stateC : 0.0f;
    }
    if (!_enabled) {
        _stateC = valueC;
        return valueC;
    }

    if (!_initialized) {
        if (canSeed) {
            _stateC = valueC;
            _initialized = true;
        }
        return valueC;
    }

    _stateC = (_alpha * valueC) + ((1.0f - _alpha) * _stateC);
    return _stateC;
}

void EmaFilter::reset() {
    _initialized = false;
    _stateC = 0.0f;
}

void EmaFilter::reset(float initialValueC) {
    if (!std::isfinite(initialValueC)) {
        reset();
        return;
    }
    _stateC = initialValueC;
    _initialized = true;
}

// ============================================================================
// FilterChain Implementation (+TC Offset -> Median -> EMA)
// ============================================================================

void FilterChain::applyConfig(const FilterConfig& config) {
    setTcOffset(config.tcOffsetC);
    setMedianEnabled(config.medianEnabled);
    setMedianWindowSize(config.medianWindowSize);
    setEmaEnabled(config.emaEnabled);
    setEmaAlpha(config.emaAlpha);
}

void FilterChain::setTcOffset(float offsetC) {
    if (std::isfinite(offsetC)) {
        _tcOffsetC = std::clamp(offsetC, TC_OFFSET_MIN_C, TC_OFFSET_MAX_C);
    }
}

void FilterChain::setMedianEnabled(bool enabled) {
    _median.setEnabled(enabled);
}

void FilterChain::setMedianWindowSize(uint8_t windowSize) {
    _median.setWindowSize(windowSize);
}

void FilterChain::setEmaEnabled(bool enabled) {
    _ema.setEnabled(enabled);
}

void FilterChain::setEmaAlpha(float alpha) {
    _ema.setAlpha(alpha);
}

float FilterChain::apply(float rawTempC, bool canSeed) {
    if (!std::isfinite(rawTempC)) {
        return _ema.apply(rawTempC, false);
    }

    const float calibratedC = rawTempC + _tcOffsetC;
    const float medianOutC = _median.apply(calibratedC);
    return _ema.apply(medianOutC, canSeed);
}

void FilterChain::reset() {
    _median.reset();
    _ema.reset();
}

void FilterChain::reset(float initialTempC) {
    if (!std::isfinite(initialTempC)) {
        reset();
        return;
    }
    const float calibratedC = initialTempC + _tcOffsetC;
    _median.reset(calibratedC);
    _ema.reset(calibratedC);
}

} // namespace filter
