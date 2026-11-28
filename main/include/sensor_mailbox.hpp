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
 * @file sensor_mailbox.hpp
 * @brief Lock-free Single-Writer Double-Buffer Mailbox for Core 1 sensor & control snapshots.
 *
 * Allows control_task (5 Hz) to publish synchronized thermocouple readings, PID outputs,
 * and setpoints to safety_task (20 Hz) without mutexes or priority inversion.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#pragma once

#include "sensor/max31856.hpp"
#include <array>
#include <atomic>
#include <cstdint>

namespace app {

/**
 * @brief Synchronized snapshot of sensor readings, actuator powers, and FSM setpoints.
 */
struct SensorSnapshot {
    sensor::SensorReading top{};
    sensor::SensorReading bottom{};
    float topPower = 0.0f;
    float bottomPower = 0.0f;
    float topSetpoint = 0.0f;
    float bottomSetpoint = 0.0f;
};

/**
 * @class SensorMailbox
 * @brief Lock-free single-writer, multi-reader double-buffered snapshot mailbox.
 */
class SensorMailbox {
public:
    /**
     * @brief Atomically publish new sensor readings and control state (Single-Writer).
     */
    void publish(const sensor::SensorReading& top, const sensor::SensorReading& bottom, float topPower = 0.0f,
                 float bottomPower = 0.0f, float topSet = 0.0f, float bottomSet = 0.0f) {
        const uint8_t nextIdx = static_cast<uint8_t>(1U - _index.load(std::memory_order_relaxed));
        _buffers[nextIdx].top = top;
        _buffers[nextIdx].bottom = bottom;
        _buffers[nextIdx].topPower = topPower;
        _buffers[nextIdx].bottomPower = bottomPower;
        _buffers[nextIdx].topSetpoint = topSet;
        _buffers[nextIdx].bottomSetpoint = bottomSet;
        _index.store(nextIdx, std::memory_order_release);
    }

    /**
     * @brief Atomically retrieve latest complete snapshot without blocking or locks.
     */
    void get(SensorSnapshot& snapshot) const {
        const uint8_t currIdx = _index.load(std::memory_order_acquire);
        snapshot = _buffers[currIdx];
    }

    /**
     * @brief Retrieve only the latest Top and Bottom thermocouple readings.
     */
    void getReadings(sensor::SensorReading& top, sensor::SensorReading& bottom) const {
        const uint8_t currIdx = _index.load(std::memory_order_acquire);
        top = _buffers[currIdx].top;
        bottom = _buffers[currIdx].bottom;
    }

private:
    std::array<SensorSnapshot, 2> _buffers{};
    std::atomic<uint8_t> _index{0};
};

} // namespace app
