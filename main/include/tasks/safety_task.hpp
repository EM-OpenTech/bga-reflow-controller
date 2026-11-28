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
 * @file safety_task.hpp
 * @brief Core 1 20 Hz highest-priority safety watchdog task.
 *
 * Evaluates overtemp, IC hardware faults, sensor wire breaks, stuck SSRs, and no-rise failure.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#pragma once

#include "config/machine_config.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "fsm/reflow_fsm.hpp"
#include "safety/safety_watchdog.hpp"
#include "sensor_mailbox.hpp"

// ============================================================================
// Safety Watchdog Task (Core 1 / 20 Hz)
// ============================================================================

namespace app {

/**
 * @struct SafetyTaskContext
 * @brief Decoupled dependency bundle for safety_task (Principle of Least Privilege).
 */
struct SafetyTaskContext {
    const config::MachineSettings& settings;
    safety::SafetyWatchdog& safety;
    fsm::ReflowFSM& fsm;
    const SensorMailbox& sensorMailbox;
};

/**
 * @brief Safety Watchdog Task running on Core 1 at Priority 10 (Highest).
 * Cycle: 20 Hz (50 ms) using vTaskDelayUntil.
 * Evaluates overtemp, IC hardware faults, sensor wire breaks, stuck SSRs, and no-rise failure.
 *
 * @param pvParameters Pointer to SafetyTaskContext instance.
 */
void safetyTask(void* pvParameters);

} // namespace app
