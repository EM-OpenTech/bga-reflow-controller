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
 * @file app_controller.hpp
 * @brief Master Coordinator aggregating all system managers and controllers.
 *
 * Owns instances of sensors, actuators, PID controllers, burst-fire SSR modulators,
 * safety watchdog, FSM engine, storage, Wi-Fi, and HTTP/WebSocket servers.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#pragma once

#include "config/machine_config.hpp"
#include "esp_system.h"
#include "fsm/reflow_fsm.hpp"
#include "input/input_manager.hpp"
#include "output/output_manager.hpp"
#include "output/ssr_modulator.hpp"
#include "pid/pid_controller.hpp"
#include "safety/safety_watchdog.hpp"
#include "sensor/max31856.hpp"
#include "sensor_mailbox.hpp"
#include "simulation/thermal_simulator.hpp"
#include "storage/storage_manager.hpp"
#include "system_context.hpp"
#include "tasks/control_task.hpp"
#include "tasks/input_task.hpp"
#include "tasks/safety_task.hpp"
#include "tasks/ssr_modulator_task.hpp"
#include "tasks/web_task.hpp"
#include "web/rest_api.hpp"
#include "web/usb_network.hpp"
#include "web/web_server.hpp"
#include "web/wifi_manager.hpp"
#include <array>
#include <atomic>

namespace app {

/**
 * @brief Power-On Self-Test (POST) and post-mortem boot diagnosis report.
 * Re-uses the canonical definition from config::PostReport (Single Source of Truth).
 */
using PostReport = config::PostReport;

/**
 * @class AppController
 * @brief Master Coordinator aggregating all system managers and controllers.
 */
// ============================================================================
// Master Application Controller
// ============================================================================

class AppController {
public:
    AppController();
    ~AppController() = default;

    // Delete copy operations
    AppController(const AppController&) = delete;
    AppController& operator=(const AppController&) = delete;

    /**
     * @brief Initialize all hardware drivers, storage, control loops, and networking in order.
     * @return true on complete success.
     */
    [[nodiscard]] bool begin();

    /**
     * @brief Spawn all 5 Dual-Core FreeRTOS tasks (Core 1: Safety, BurstFire, Control; Core 0: Input, Web).
     */
    void startTasks();

    /**
     * @brief Reload MachineSettings and PID Library from Storage into RAM.
     */
    void reloadSettingsAndPidLibrary();

    /**
     * @brief Apply in-memory MachineSettings to runtime subsystems without Flash I/O.
     */
    void applySettingsToSubsystems();

    // Sensor & Control Snapshot Mailbox (Lock-Free Double Buffer for Core 1)
    using SensorSnapshot = app::SensorSnapshot;

    /** @brief Atomically publish latest sensor readings and control outputs (Single-Writer). */
    void publishSensorSnapshot(const sensor::SensorReading& top, const sensor::SensorReading& bottom,
                               float topPower = 0.0f, float bottomPower = 0.0f, float topSet = 0.0f,
                               float bottomSet = 0.0f) {
        _sensorMailbox.publish(top, bottom, topPower, bottomPower, topSet, bottomSet);
    }

    /** @brief Atomically retrieve the latest synchronized sensor & control snapshot. */
    void getSensorSnapshot(SensorSnapshot& snapshot) const { _sensorMailbox.get(snapshot); }

    /** @brief Backward-compatible overload retrieving only Top and Bottom sensor readings. */
    void getSensorSnapshot(sensor::SensorReading& top, sensor::SensorReading& bottom) const {
        _sensorMailbox.getReadings(top, bottom);
    }

    // Accessors for Tasks
    [[nodiscard]] SystemContext& getContext() { return _context; }
    [[nodiscard]] storage::StorageManager& getStorage() { return _storage; }
    [[nodiscard]] config::MachineSettings& getSettings() { return _settings; }
    [[nodiscard]] const config::MachineSettings& getSettings() const { return _settings; }
    [[nodiscard]] output::OutputManager& getOutputs() { return _outputs; }
    [[nodiscard]] input::InputManager& getInputs() { return _inputs; }
    [[nodiscard]] sensor::MAX31856& getTopSensor() { return _topSensor; }
    [[nodiscard]] sensor::MAX31856& getBottomSensor() { return _bottomSensor; }
    [[nodiscard]] sim::ThermalSimulator& getSimulator() { return _simulator; }
    [[nodiscard]] pid::PIDController& getTopPid() { return _topPid; }
    [[nodiscard]] pid::PIDController& getBottomPid() { return _bottomPid; }
    [[nodiscard]] output::SsrModulator& getTopModulator() { return _topModulator; }
    [[nodiscard]] output::SsrModulator& getBottomModulator() { return _bottomModulator; }
    [[nodiscard]] safety::SafetyWatchdog& getSafety() { return _safety; }
    [[nodiscard]] fsm::ReflowFSM& getFsm() { return _fsm; }
    [[nodiscard]] web::WifiManager& getWifi() { return _wifi; }
    [[nodiscard]] web::WebServer& getWebServer() { return _webServer; }
    [[nodiscard]] const web::TaskHandles& getTaskHandles() const { return _taskHandles; }
    [[nodiscard]] const PostReport& getPostReport() const { return _postReport; }

private:
    // Core Shared State & Storage
    SystemContext _context;            ///< Shared system state and telemetry context
    config::MachineSettings _settings; ///< Machine settings in RAM
    storage::StorageManager _storage;  ///< LittleFS file storage manager
    web::TaskHandles _taskHandles{};   ///< Task handles for runtime stack monitoring
    PostReport _postReport{};          ///< Cached boot POST report

    // Sensor Double-Buffer Mailbox (Lock-Free)
    SensorMailbox _sensorMailbox;

    // Hardware Actuators & Inputs
    output::OutputManager _outputs; ///< Actuator GPIO and buzzer output manager
    input::InputManager _inputs;    ///< Debounced physical button and switch inputs

    // Temperature Sensors (SPI2_HOST)
    sensor::MAX31856 _topSensor;      ///< Top thermocouple SPI hardware driver
    sensor::MAX31856 _bottomSensor;   ///< Bottom thermocouple SPI hardware driver
    sim::ThermalSimulator _simulator; ///< Software thermal physics simulator

    // Control Services
    pid::PIDController _topPid;            ///< Top heater closed-loop PID controller
    pid::PIDController _bottomPid;         ///< Bottom heater closed-loop PID controller
    output::SsrModulator _topModulator;    ///< Top SSR DZC modulator
    output::SsrModulator _bottomModulator; ///< Bottom SSR DZC modulator

    // Safety & Process Engine
    safety::SafetyWatchdog _safety; ///< Real-time thermal and hardware safety watchdog
    fsm::ReflowFSM _fsm;            ///< Dual-channel reflow process state machine

    // Networking & Web
    web::WifiManager _wifi;    ///< SoftAP Wi-Fi and Captive Portal DNS manager
    web::WebServer _webServer; ///< HTTP REST API and WebSocket web server

    // Decoupled Task Contexts
    SafetyTaskContext _safetyTaskContext;
    ControlTaskContext _controlTaskContext;
    SsrModulatorTaskContext _ssrModulatorTaskContext;
    WebTaskContext _webTaskContext;
    InputTaskContext _inputTaskContext;

    static bool initSpiBus();
    void initSensors();
    PostReport runPowerOnSelfTest();
};

} // namespace app
