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
 * @file control_task.hpp
 * @brief Core 1 5 Hz / 200 ms synchronous control loop task.
 *
 * Runs deterministic PID temperature regulation, FSM process step runner,
 * and command queue processing.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#pragma once

#include "config/machine_config.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "fsm/reflow_fsm.hpp"
#include "output/ssr_modulator.hpp"
#include "pid/pid_controller.hpp"
#include "safety/safety_watchdog.hpp"
#include "sensor/max31856.hpp"
#include "sensor_mailbox.hpp"
#include "simulation/thermal_simulator.hpp"
#include "storage/storage_manager.hpp"
#include "system_context.hpp"

// ============================================================================
// Control Task (Core 1 / 5 Hz / 200 ms)
// ============================================================================

namespace app {

/**
 * @struct ControlTaskContext
 * @brief Decoupled dependency bundle for control_task (Principle of Least Privilege).
 */
struct ControlTaskContext {
    SystemContext& context;
    storage::StorageManager& storage;
    const config::MachineSettings& settings;
    sensor::MAX31856& topSensor;
    sensor::MAX31856& bottomSensor;
    sim::ThermalSimulator& simulator;
    pid::PIDController& topPid;
    pid::PIDController& bottomPid;
    output::SsrModulator& topModulator;
    output::SsrModulator& bottomModulator;
    safety::SafetyWatchdog& safety;
    fsm::ReflowFSM& fsm;
    SensorMailbox& sensorMailbox;
    void (*applySettingsFn)(void* owner) = nullptr;
    void* settingsOwner = nullptr;
};

/**
 * @brief Synchronous Control Loop Task running on Core 1 at Priority 7.
 * Cycle: 5 Hz (200 ms) using vTaskDelayUntil (config::Timing::CONTROL_LOOP_PERIOD_MS).
 * Pipeline: SPI Sensor Read -> FSM Update -> QuickPID Compute -> BurstFire SSR Modulate -> Context Update.
 *
 * @param pvParameters Pointer to ControlTaskContext instance.
 */
void controlTask(void* pvParameters);

} // namespace app
