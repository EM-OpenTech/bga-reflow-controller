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
 * @file ssr_modulator.hpp
 * @brief Distributive Zero Control (DZC / Bresenham 1st-order PDM) for Zero-Cross SSRs.
 *
 * Converts continuous heating power requests (0.0% - 100.0%) from PID controllers
 * into evenly distributed full-wave AC switching slots using an integer Bresenham
 * error accumulator (0.1% / 1000-permille resolution).
 *
 * Intended exclusively for resistive heating loads driven through Zero-Cross SSRs:
 *   - 50 Hz mains: 40 ms slot (2 full AC cycles / 4 half-cycles)
 *   - 60 Hz mains: 50 ms slot (3 full AC cycles / 6 half-cycles)
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#pragma once

#include "esp_timer.h"
#include <atomic>
#include <cstdint>

namespace output {

// ============================================================================
// Global DZC Constants
// ============================================================================

inline constexpr uint8_t DEFAULT_MAINS_FREQ_HZ = 50U;
inline constexpr uint64_t DZC_SLOT_50HZ_US = 40'000ULL;  ///< 40 ms = 2 full 50 Hz AC cycles
inline constexpr uint64_t DZC_SLOT_60HZ_US = 50'000ULL;  ///< 50 ms = 3 full 60 Hz AC cycles
inline constexpr uint16_t DZC_FULL_SCALE = 1000U;        ///< 100.0% in 0.1% (permille) steps
inline constexpr uint16_t DZC_PHASE_STAGGER_HALF = 500U; ///< 50% phase offset for Top/Bottom staggering

/**
 * @class SsrModulator
 * @brief Distributive Zero Control (DZC) modulator for Zero-Cross Solid State Relays.
 */
class SsrModulator {
public:
    explicit SsrModulator(uint8_t mainsFreqHz = DEFAULT_MAINS_FREQ_HZ, uint16_t initialPhasePermille = 0U);

    /**
     * @brief Initialize or re-synchronize the modulator with mains frequency and phase stagger.
     * @param mainsFreqHz Mains frequency in Hz (50 or 60).
     * @param initialPhasePermille Initial Bresenham accumulator offset [0..999].
     */
    void begin(uint8_t mainsFreqHz = DEFAULT_MAINS_FREQ_HZ, uint16_t initialPhasePermille = 0U);

    /**
     * @brief Set requested heating power percentage from PID controller (0.0% to 100.0%).
     * @param percent Power percentage [0.0 - 100.0].
     */
    void setPower(float percent);

    /**
     * @brief Configure mains frequency (50 Hz -> 40 ms slot, 60 Hz -> 50 ms slot).
     * @param mainsFreqHz Mains frequency in Hz (50 or 60).
     */
    void setMainsFrequencyHz(uint8_t mainsFreqHz);

    /**
     * @brief Advance DZC Bresenham slot state using esp_timer_get_time().
     * Must be called periodically (e.g. every 10 ms from ssr_modulator_task).
     */
    void update();

    /**
     * @brief Advance DZC Bresenham slot state for an explicit microsecond timestamp.
     * @param nowUs Monotonic timestamp in microseconds.
     */
    void updateAtUs(uint64_t nowUs);

    /**
     * @brief Reset accumulator and timestamps and force SSR state to OFF.
     */
    void reset();

    [[nodiscard]] float getPower() const { return _requestedPowerPercent.load(std::memory_order_relaxed); }
    [[nodiscard]] uint16_t getTargetPermille() const { return _targetPermille.load(std::memory_order_relaxed); }
    [[nodiscard]] uint8_t getMainsFrequencyHz() const { return _requestedMainsFreqHz.load(std::memory_order_relaxed); }
    [[nodiscard]] uint64_t getSlotDurationUs() const {
        return (getMainsFrequencyHz() == 60U) ? DZC_SLOT_60HZ_US : DZC_SLOT_50HZ_US;
    }
    [[nodiscard]] bool getState() const { return _state.load(std::memory_order_acquire); }

private:
    std::atomic<uint8_t> _requestedMainsFreqHz{DEFAULT_MAINS_FREQ_HZ};
    uint8_t _activeMainsFreqHz = DEFAULT_MAINS_FREQ_HZ;
    uint64_t _slotDurationUs = DZC_SLOT_50HZ_US;
    uint16_t _initialPhasePermille = 0U;
    uint16_t _accumulator = 0U;
    std::atomic<uint16_t> _targetPermille{0U};
    std::atomic<float> _requestedPowerPercent{0.0f};
    uint64_t _lastSlotUs = 0ULL;
    std::atomic<bool> _state{false};
};

} // namespace output
