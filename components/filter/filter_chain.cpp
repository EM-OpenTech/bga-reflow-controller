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
    const uint8_t sanitized = (windowSize == 5U) ? 5U : MEDIAN_DEFAULT_WINDOW;
    if (_windowSize != sanitized) {
        _windowSize = sanitized;
        reset();
    }
}

float MedianFilter::apply(float value_C) {
    if (!std::isfinite(value_C)) {
        return (_count > 0U) ? _ring.at((_index + _windowSize - 1U) % _windowSize) : 0.0f;
    }
    if (!_enabled) {
        return value_C;
    }

    _ring.at(_index) = value_C;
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

void MedianFilter::reset(float initialValue_C) {
    if (!std::isfinite(initialValue_C)) {
        reset();
        return;
    }
    _ring.fill(initialValue_C);
    _count = _windowSize;
    _index = 0U;
}

// ============================================================================
// EmaFilter Implementation
// ============================================================================

void EmaFilter::setEnabled(bool enabled) {
    _enabled = enabled;
}

void EmaFilter::setAlpha(float alpha) {
    if (std::isfinite(alpha) && alpha >= 0.01f && alpha <= 1.0f) {
        _alpha = alpha;
    }
}

float EmaFilter::apply(float value_C, bool canSeed) {
    if (!std::isfinite(value_C)) {
        return _initialized ? _state_C : 0.0f;
    }
    if (!_enabled) {
        _state_C = value_C;
        return value_C;
    }

    if (!_initialized) {
        if (canSeed) {
            _state_C = value_C;
            _initialized = true;
        }
        return value_C;
    }

    _state_C = (_alpha * value_C) + ((1.0f - _alpha) * _state_C);
    return _state_C;
}

void EmaFilter::reset() {
    _initialized = false;
    _state_C = 0.0f;
}

void EmaFilter::reset(float initialValue_C) {
    if (!std::isfinite(initialValue_C)) {
        reset();
        return;
    }
    _state_C = initialValue_C;
    _initialized = true;
}

// ============================================================================
// FilterChain Implementation (+TC Offset -> Median -> EMA)
// ============================================================================

void FilterChain::setTcOffset(float offset_C) {
    if (std::isfinite(offset_C)) {
        _tcOffset_C = std::clamp(offset_C, -20.0f, 20.0f);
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

float FilterChain::apply(float rawTemp_C, bool canSeed) {
    if (!std::isfinite(rawTemp_C)) {
        return _ema.apply(rawTemp_C, false);
    }

    const float calibrated_C = rawTemp_C + _tcOffset_C;
    const float medianOut_C = _median.apply(calibrated_C);
    return _ema.apply(medianOut_C, canSeed);
}

void FilterChain::reset() {
    _median.reset();
    _ema.reset();
}

void FilterChain::reset(float initialTemp_C) {
    const float calibrated_C = std::isfinite(initialTemp_C) ? (initialTemp_C + _tcOffset_C) : 25.0f;
    _median.reset(calibrated_C);
    _ema.reset(calibrated_C);
}

} // namespace filter
