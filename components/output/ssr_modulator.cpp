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
    return (mainsFreqHz == MAINS_FREQ_60_HZ) ? DZC_SLOT_60HZ_US : DZC_SLOT_50HZ_US;
}

uint8_t sanitizeMainsFreq(uint8_t mainsFreqHz) {
    return (mainsFreqHz == MAINS_FREQ_60_HZ) ? MAINS_FREQ_60_HZ : MAINS_FREQ_50_HZ;
}

} // namespace

// ============================================================================
// Lifecycle & Configuration
// ============================================================================

SsrModulator::SsrModulator(uint8_t mainsFreqHz, uint16_t initialPhasePermille)
    : _requestedMainsFreqHz(sanitizeMainsFreq(mainsFreqHz)),
      _activeMainsFreqHz(_requestedMainsFreqHz.load(std::memory_order_relaxed)),
      _slotDurationUs(slotDurationForFreq(_activeMainsFreqHz)),
      _initialPhasePermille((initialPhasePermille < DZC_FULL_SCALE_PERMILLE) ? initialPhasePermille : 0U),
      _accumulator(_initialPhasePermille) {}

void SsrModulator::begin(uint8_t mainsFreqHz, uint16_t initialPhasePermille) {
    _initialPhasePermille = (initialPhasePermille < DZC_FULL_SCALE_PERMILLE) ? initialPhasePermille : 0U;
    const uint8_t sanitized = sanitizeMainsFreq(mainsFreqHz);
    _requestedMainsFreqHz.store(sanitized, std::memory_order_release);
    _activeMainsFreqHz = sanitized;
    _slotDurationUs = slotDurationForFreq(_activeMainsFreqHz);
    reset();
}

void SsrModulator::setMainsFrequencyHz(uint8_t mainsFreqHz) {
    _requestedMainsFreqHz.store(sanitizeMainsFreq(mainsFreqHz), std::memory_order_release);
}

void SsrModulator::setPower(float powerPercent) {
    if (!std::isfinite(powerPercent) || powerPercent <= MIN_POWER_PERCENT) {
        _requestedPowerPercent.store(MIN_POWER_PERCENT, std::memory_order_relaxed);
        _targetPermille.store(0U, std::memory_order_release);
        _state.store(false, std::memory_order_release);
        return;
    }

    const float clamped = std::clamp(powerPercent, MIN_POWER_PERCENT, MAX_POWER_PERCENT);
    _requestedPowerPercent.store(clamped, std::memory_order_relaxed);

    const long rounded = std::lround(clamped * 10.0f);
    const auto permille =
        static_cast<uint16_t>(std::clamp<long>(rounded, 0L, static_cast<long>(DZC_FULL_SCALE_PERMILLE)));
    _targetPermille.store(permille, std::memory_order_release);
    if (permille == 0U) {
        _state.store(false, std::memory_order_release);
    }
}

void SsrModulator::reset() {
    _requestedPowerPercent.store(0.0f, std::memory_order_relaxed);
    _targetPermille.store(0U, std::memory_order_release);
    _accumulator = _initialPhasePermille;
    _state.store(false, std::memory_order_release);
    _lastSlotUs = static_cast<uint64_t>(esp_timer_get_time());
}

// ============================================================================
// Distributive Zero Control (Bresenham Error Accumulator)
// ============================================================================

void SsrModulator::update() {
    updateAtUs(static_cast<uint64_t>(esp_timer_get_time()));
}

void SsrModulator::updateAtUs(uint64_t nowUs) {
    const uint8_t requestedFreq = _requestedMainsFreqHz.load(std::memory_order_acquire);
    if (requestedFreq != _activeMainsFreqHz) {
        _activeMainsFreqHz = requestedFreq;
        _slotDurationUs = slotDurationForFreq(_activeMainsFreqHz);
        _lastSlotUs = nowUs;
    }

    _lastSlotUs = std::min(_lastSlotUs, nowUs);

    const uint64_t elapsedUs = nowUs - _lastSlotUs;
    if (elapsedUs < _slotDurationUs) {
        return;
    }

    const uint64_t slotsPassed = elapsedUs / _slotDurationUs;
    _lastSlotUs += (slotsPassed * _slotDurationUs);

    const uint16_t targetPermille = _targetPermille.load(std::memory_order_acquire);
    if (targetPermille == 0U) {
        _state.store(false, std::memory_order_release);
        _accumulator = _initialPhasePermille;
        return;
    }

    if (targetPermille >= DZC_FULL_SCALE_PERMILLE) {
        _state.store(true, std::memory_order_release);
        _accumulator = _initialPhasePermille;
        return;
    }

    bool nextState = _state.load(std::memory_order_relaxed);
    const uint64_t boundedSteps = std::min<uint64_t>(slotsPassed, static_cast<uint64_t>(DZC_FULL_SCALE_PERMILLE));
    for (uint64_t i = 0; i < boundedSteps; ++i) {
        _accumulator = static_cast<uint16_t>(_accumulator + targetPermille);
        if (_accumulator >= DZC_FULL_SCALE_PERMILLE) {
            _accumulator = static_cast<uint16_t>(_accumulator - DZC_FULL_SCALE_PERMILLE);
            nextState = true;
        } else {
            nextState = false;
        }
    }
    _state.store(nextState, std::memory_order_release);
}

} // namespace output
