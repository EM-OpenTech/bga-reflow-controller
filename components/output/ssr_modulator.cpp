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
 * @file ssr_modulator.cpp
 * @brief Implementation of Distributive Zero Control (DZC / Bresenham PDM) for SSRs.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#include "output/ssr_modulator.hpp"
#include <algorithm>
#include <cmath>

namespace output {

namespace {

uint64_t slotDurationForFreq(uint8_t mainsFreqHz) {
    return (mainsFreqHz == 60U) ? DZC_SLOT_60HZ_US : DZC_SLOT_50HZ_US;
}

uint8_t sanitizeMainsFreq(uint8_t mainsFreqHz) {
    return (mainsFreqHz == 60U) ? 60U : 50U;
}

} // namespace

// ============================================================================
// Lifecycle & Configuration
// ============================================================================

SsrModulator::SsrModulator(uint8_t mainsFreqHz, uint16_t initialPhasePermille)
    : _mainsFreqHz(sanitizeMainsFreq(mainsFreqHz)), _slotDurationUs(slotDurationForFreq(_mainsFreqHz)),
      _initialPhasePermille((initialPhasePermille < DZC_FULL_SCALE) ? initialPhasePermille : 0U),
      _accumulator(_initialPhasePermille) {}

void SsrModulator::begin(uint8_t mainsFreqHz, uint16_t initialPhasePermille) {
    _initialPhasePermille = (initialPhasePermille < DZC_FULL_SCALE) ? initialPhasePermille : 0U;
    _mainsFreqHz = sanitizeMainsFreq(mainsFreqHz);
    _slotDurationUs = slotDurationForFreq(_mainsFreqHz);
    reset();
}

void SsrModulator::setMainsFrequencyHz(uint8_t mainsFreqHz) {
    const uint8_t sanitized = sanitizeMainsFreq(mainsFreqHz);
    if (_mainsFreqHz != sanitized) {
        _mainsFreqHz = sanitized;
        _slotDurationUs = slotDurationForFreq(_mainsFreqHz);
        _lastSlotUs = static_cast<uint64_t>(esp_timer_get_time());
    }
}

void SsrModulator::setPower(float percent) {
    if (!std::isfinite(percent) || percent <= 0.0f) {
        _requestedPowerPercent = 0.0f;
        _targetPermille = 0U;
        _state = false;
        return;
    }

    const float clamped = std::clamp(percent, 0.0f, 100.0f);
    _requestedPowerPercent = clamped;

    const long rounded = std::lround(clamped * 10.0f);
    _targetPermille = static_cast<uint16_t>(std::clamp<long>(rounded, 0L, static_cast<long>(DZC_FULL_SCALE)));
    if (_targetPermille == 0U) {
        _state = false;
    }
}

void SsrModulator::reset() {
    _requestedPowerPercent = 0.0f;
    _targetPermille = 0U;
    _accumulator = _initialPhasePermille;
    _state = false;
    _lastSlotUs = static_cast<uint64_t>(esp_timer_get_time());
}

// ============================================================================
// Distributive Zero Control (Bresenham Error Accumulator)
// ============================================================================

void SsrModulator::update() {
    updateAtUs(static_cast<uint64_t>(esp_timer_get_time()));
}

void SsrModulator::updateAtUs(uint64_t nowUs) {
    _lastSlotUs = std::min(_lastSlotUs, nowUs);

    const uint64_t elapsedUs = nowUs - _lastSlotUs;
    if (elapsedUs < _slotDurationUs) {
        return;
    }

    const uint64_t slotsPassed = elapsedUs / _slotDurationUs;
    _lastSlotUs += (slotsPassed * _slotDurationUs);

    if (_targetPermille == 0U) {
        _state = false;
        _accumulator = _initialPhasePermille;
        return;
    }

    if (_targetPermille >= DZC_FULL_SCALE) {
        _state = true;
        _accumulator = _initialPhasePermille;
        return;
    }

    const uint64_t boundedSteps = std::min<uint64_t>(slotsPassed, static_cast<uint64_t>(DZC_FULL_SCALE));
    for (uint64_t i = 0; i < boundedSteps; ++i) {
        _accumulator = static_cast<uint16_t>(_accumulator + _targetPermille);
        if (_accumulator >= DZC_FULL_SCALE) {
            _accumulator = static_cast<uint16_t>(_accumulator - DZC_FULL_SCALE);
            _state = true;
        } else {
            _state = false;
        }
    }
}

} // namespace output
