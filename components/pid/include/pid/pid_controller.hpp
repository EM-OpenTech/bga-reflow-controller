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
 * @file pid_controller.hpp
 * @brief High-level closed-loop PID temperature controller.
 *
 * Wraps the deterministic PidBasicCore regulation engine tailored for open-air
 * infrared ceramic and quartz heaters. Features 2-DOF Proportional (b = 1.0f),
 * Derivative-on-Measurement (c = 0.0f) with PT1 filtering, Tustin integration,
 * Conditional Anti-Windup (Clamping), and deterministic 5 Hz / 200 ms synchronization.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#pragma once

#include "config/machine_config.hpp"
#include "pid/pid_basic_core.hpp"
#include <cstdint>

namespace pid {

// ============================================================================
// PID CONTROLLER CONSTANTS
// Synchronized directly with Central System Timing (Single Source of Truth)
// ============================================================================

/**
 * @brief Fixed PID Sample Time (Synchronized via config::Timing::CONTROL_LOOP_PERIOD_MS).
 *
 * [SINGLE SOURCE OF TRUTH]:
 * Governed directly by `config::Timing::CONTROL_LOOP_PERIOD_MS` (200 ms / 5 Hz).
 * In ESP-IDF, timing is driven deterministically by FreeRTOS `control_task`
 * running on Core 1 via `vTaskDelayUntil`.
 * `PIDController::compute()` passes `DEFAULT_PID_DT_SEC` (`0.2f` s) directly into
 * `PidBasicCore::compute()`, matching the MAX31856 160 ms 4-sample ADC continuous
 * conversion period. Coupling to `config::Timing::CONTROL_LOOP_PERIOD_MS`
 * guarantees that changing the central timing constant automatically re-scales
 * discrete PID integration, derivative filtering, and sample steps across the firmware.
 */
inline constexpr uint32_t FIXED_PID_SAMPLE_TIME_MS = config::Timing::CONTROL_LOOP_PERIOD_MS;

/// Fixed discrete control step in seconds derived from FIXED_PID_SAMPLE_TIME_MS
inline constexpr float DEFAULT_PID_DT_SEC = static_cast<float>(FIXED_PID_SAMPLE_TIME_MS) / 1000.0f;

/// Light PT1 derivative filter time constant (2 * dt = 0.4s at 5 Hz) matching MAX31856 4-sample timing
inline constexpr float DEFAULT_PID_DFILTER_TAU_SEC = 2.0f * DEFAULT_PID_DT_SEC;

/// Default minimum heater output power in percent (%)
inline constexpr float DEFAULT_PID_OUTPUT_MIN = 0.0f;

/// Default maximum heater output power in percent (%)
inline constexpr float DEFAULT_PID_OUTPUT_MAX = 100.0f;

/**
 * @class PIDController
 * @brief High-level closed-loop PID temperature controller.
 *
 * Configured specifically for high thermal inertia systems (open-air ceramic
 * infrared heaters) to prevent overshoots and derivative spikes during step transitions.
 *
 * Features for Ceramic Heater Reflow (via PidBasicCore):
 *   - 2-DoF Proportional (setpointWeightP = 1.0f): Full error drive for accurate ramp tracking
 *   - Derivative on Measurement (setpointWeightD = 0.0f) + PT1 filter (tau = 2 * dt):
 *     Prevents derivative kicks on ramp steps and suppresses thermocouple noise
 *   - Tustin Trapezoidal Integration + Conditional Anti-Windup (Clamping):
 *     Accurate discrete integration and saturation protection at 0–100% limits
 *   - Deterministic 5 Hz FreeRTOS task synchronization (`DEFAULT_PID_DT_SEC`)
 *
 * CROSS-REFERENCED with:
 *   - config::MachineSettings  (machine_config.hpp) -> topKp/Ki/Kd, bottomKp/Ki/Kd
 *   - config::PidLibrary       (machine_config.hpp) -> Gain Scheduling Interpolation
 *   - pid::PidBasicCore        (pid_basic_core.hpp) -> Underlying 2-DOF Parallel PID Engine
 *   - pid::PidAutotuner        (pid_autotuner.hpp)  -> Tuning Results Destination
 *   - main::control_task       (control_task.cpp)   -> Synchronous 5 Hz Control Task
 */
class PIDController {
public:
    /**
     * @brief Construct a new PIDController instance.
     *
     * @param kp Proportional gain (default: 2.0f)
     * @param ki Integral gain (default: 0.05f)
     * @param kd Derivative gain (default: 1.0f)
     */
    explicit PIDController(float kp = 2.0f, float ki = 0.05f, float kd = 1.0f);

    /**
     * @brief Initialize the PID controller parameters and output limits.
     * Operates strictly on the fixed 200 ms FreeRTOS cycle (`DEFAULT_PID_DT_SEC`).
     */
    void begin();

    /**
     * @brief Update PID tuning parameters dynamically during runtime (Gain Scheduling).
     * @param kp New proportional gain
     * @param ki New integral gain
     * @param kd New derivative gain
     */
    void setTunings(float kp, float ki, float kd);

    /**
     * @brief Set target temperature setpoint in °C.
     * @param setpoint Target temperature in °C
     */
    void setSetpoint(float setpoint);

    /**
     * @brief Provide latest measured temperature input in °C.
     * @param input Current filtered process temperature in °C
     */
    void setInput(float input);

    /**
     * @brief Calculate PID output for one fixed 200 ms control step.
     * @return true if automatic regulation computed a new output, false if in Manual/Off mode.
     */
    bool compute();

    /**
     * @brief Reset PID integral sum and history (bumpless transfer).
     */
    void reset();

    /**
     * @brief Enable or disable automatic PID regulation.
     * @param enabled true for Automatic PID mode, false for Manual mode.
     */
    void setAutomatic(bool enabled);

    /**
     * @brief Set manual power output override in percent (0.0% to 100.0%).
     * @param percent Output power in percent (clamped to configured limits)
     */
    void setManualOutput(float percent);

    /**
     * @brief Disable controller explicitly into PidMode::Off (forces output to minimum limit).
     */
    void setOff();

    /**
     * @brief Set output min/max limits in percent (default: 0.0% to 100.0%).
     * @param minPercent Minimum output limit in percent
     * @param maxPercent Maximum output limit in percent
     */
    void setOutputLimits(float minPercent, float maxPercent);

    /**
     * @brief Get fixed cycle time in milliseconds (200 ms).
     * @return Fixed sample period in ms
     */
    [[nodiscard]] static uint32_t getSampleTimeMs() { return FIXED_PID_SAMPLE_TIME_MS; }

    // Query methods
    /**
     * @brief Check whether the controller is in automatic mode.
     * @return true if automatic mode is active
     */
    [[nodiscard]] bool isAutomatic() const { return _automatic; }

    /**
     * @brief Get current target setpoint temperature.
     * @return Setpoint in °C
     */
    [[nodiscard]] float getSetpoint() const { return _setpoint; }

    /**
     * @brief Get last supplied process temperature input.
     * @return Input temperature in °C
     */
    [[nodiscard]] float getInput() const { return _input; }

    /**
     * @brief Get current computed output power.
     * @return Output power in percent (0.0% - 100.0%)
     */
    [[nodiscard]] float getOutput() const { return _output; }

    /**
     * @brief Get active proportional gain Kp.
     * @return Kp gain
     */
    [[nodiscard]] float getKp() const { return _kp; }

    /**
     * @brief Get active integral gain Ki.
     * @return Ki gain
     */
    [[nodiscard]] float getKi() const { return _ki; }

    /**
     * @brief Get active derivative gain Kd.
     * @return Kd gain
     */
    [[nodiscard]] float getKd() const { return _kd; }

    // Detailed term diagnostic inspection (P, I, D breakdown)
    /**
     * @brief Get proportional component contribution of output.
     * @return P-term value in percent
     */
    [[nodiscard]] float getPterm() const { return _pidCore.getTelemetry().pTermPercent; }

    /**
     * @brief Get integral component contribution of output.
     * @return I-term value in percent
     */
    [[nodiscard]] float getIterm() const { return _pidCore.getTelemetry().iTermPercent; }

    /**
     * @brief Get derivative component contribution of output.
     * @return D-term value in percent
     */
    [[nodiscard]] float getDterm() const { return _pidCore.getTelemetry().dTermPercent; }

    /**
     * @brief Get total clamped output from PidBasicCore telemetry.
     * @return Output percentage (0.0% - 100.0%)
     */
    [[nodiscard]] float getOutputSum() const { return _pidCore.getTelemetry().outputPercent; }

    /**
     * @brief Inspect the underlying PidBasicCore instance (read-only).
     * @return Const reference to PidBasicCore
     */
    [[nodiscard]] const PidBasicCore& getCore() const noexcept { return _pidCore; }

private:
    float _input = 0.0f;                    ///< Current filtered process temperature input (°C)
    float _output = 0.0f;                   ///< Computed control output power percentage (0.0% - 100.0%)
    float _setpoint = 0.0f;                 ///< Active target setpoint temperature (°C)

    float _kp = 2.0f;                       ///< Proportional gain
    float _ki = 0.05f;                      ///< Integral gain
    float _kd = 1.0f;                       ///< Derivative gain

    float _outMin = DEFAULT_PID_OUTPUT_MIN; ///< Active minimum output clamp (%)
    float _outMax = DEFAULT_PID_OUTPUT_MAX; ///< Active maximum output clamp (%)
    bool _automatic = false;                ///< Regulation mode (true = Auto PID, false = Manual/Off)

    PidBasicCore _pidCore;                  ///< Underlying deterministic 2-DOF PidBasicCore engine
};

} // namespace pid
