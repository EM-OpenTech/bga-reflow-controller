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
 * @file pid_basic_core.hpp
 * @brief Public API of the deterministic, allocation-free 2-DOF Parallel PID core.
 *
 * Provides bumpless parameter updates, bumpless Manual/Auto transitions, PT1
 * derivative filtering, selectable Backward Euler / Tustin integration, and
 * Clamping / Back-Calculation anti-windup.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#pragma once

#include "pid/pid_types.hpp"

namespace pid {

// ============================================================================
// PidBasicCore - Deterministic 2-DOF Parallel PID Controller Core
// ============================================================================

/**
 * @brief Hardware-agnostic, allocation-free 2-DOF Parallel PID core.
 *
 * Mathematical Foundations:
 * - Parallel 2-DOF form (ISA TR5.9-2023):
 *     u(t) = Kp*(b*w(t) - y(t)) + Ki*integral(w - y)dt + Kd*d(c*w(t) - y(t))/dt
 * - Integral discretization: Backward Euler or Tustin (Trapezoidal rule).
 * - Derivative filtering: First-order PT1 low-pass filter (Åström & Hägglund,
 *   "PID Controllers: Theory, Design, and Tuning", 2nd ed.).
 * - Anti-windup: Conditional Integration (Clamping) or Back-Calculation with
 *   tracking time constant Tt (default auto: sqrt(Kd/Ki) or Kp/Ki).
 */
class PidBasicCore {
public:
    // ========================================================================
    // 1. Lifecycle & Construction
    // ========================================================================

    /**
     * @brief Constructs a PidBasicCore instance with validated defaults.
     *
     * @param config Structural configuration (limits, direction, modes).
     * @param tunings Initial Parallel-form 2-DOF tuning parameters.
     */
    explicit PidBasicCore(const PidConfig& config = PidConfig{}, const PidTunings& tunings = PidTunings{}) noexcept;

    // ========================================================================
    // 2. Configuration & Bumpless Tuning Updates
    // ========================================================================

    /**
     * @brief Updates structural configuration (output limits, direction, modes).
     *
     * @param config New structural configuration.
     * @return True if config was valid and applied; false otherwise.
     */
    [[nodiscard]] bool setConfig(const PidConfig& config) noexcept;

    /**
     * @brief Updates tuning gains with bumpless P+I transfer.
     *
     * Adjusts the internal integrator state so that P + I remains continuous
     * across the parameter change when the controller has already initialized.
     *
     * @param tunings New Parallel-form 2-DOF tuning parameters.
     * @return True if tunings were valid and applied; false otherwise.
     */
    [[nodiscard]] bool setTunings(const PidTunings& tunings) noexcept;

    /**
     * @brief Switches operating mode (Off, Manual, Auto) with bumpless transfer.
     *
     * @param mode Target operating mode.
     * @param manualOutputPercent Desired output [%] when entering Manual mode.
     */
    void setMode(PidMode mode, float manualOutputPercent = 0.0f) noexcept;

    /**
     * @brief Clears internal integrator, derivative filter, and tick history.
     */
    void reset() noexcept;

    // ========================================================================
    // 3. Real-Time Control Execution
    // ========================================================================

    /**
     * @brief Executes one deterministic PID control step.
     *
     * @param setpointC Target setpoint [degC].
     * @param measurementC Current process variable [degC].
     * @param dtSec Time step since previous call [s] (must be > MIN_DT_SEC).
     * @param feedforwardPercent Optional external feedforward term [%] (default 0).
     * @return Clamped control output in [outMinPercent, outMaxPercent].
     */
    [[nodiscard]] float compute(float setpointC, float measurementC, float dtSec,
                                float feedforwardPercent = 0.0f) noexcept;

    // ========================================================================
    // 4. Telemetry & State Getters
    // ========================================================================

    [[nodiscard]] const PidTelemetry& getTelemetry() const noexcept;
    [[nodiscard]] const PidTunings& getTunings() const noexcept;
    [[nodiscard]] const PidConfig& getConfig() const noexcept;
    [[nodiscard]] PidMode getMode() const noexcept;
    [[nodiscard]] bool isSaturated() const noexcept;

private:
    // ========================================================================
    // Internal Helpers
    // ========================================================================

    [[nodiscard]] float computeDirectionSign() const noexcept;
    [[nodiscard]] float computeProportionalTerm(float setpointC, float measurementC,
                                                const PidTunings& tunings) const noexcept;
    [[nodiscard]] float computeDerivativeTerm(float dInput, float dtSec) noexcept;
    [[nodiscard]] float computeIntegralDelta(float signedErrorC, float dtSec) const noexcept;
    [[nodiscard]] float resolveTrackingTimeSec() const noexcept;
    [[nodiscard]] float applyIntegralAndAntiWindup(float pTermPercent, float dTermPercent, float feedforwardPercent,
                                                   float integralDelta, float dtSec,
                                                   float& outRawOutputPercent) noexcept;
    [[nodiscard]] float handleNonAutoMode(float setpointC, float measurementC, float feedforwardPercent) noexcept;
    void recordTelemetry(float setpointC, float measurementC, float errorC, float pTermPercent, float iTermPercent,
                         float dTermPercent, float feedforwardPercent, float rawOutputPercent,
                         float outputPercent) noexcept;

    // ========================================================================
    // Member State
    // ========================================================================

    PidConfig config_{};
    PidTunings tunings_{};
    PidMode mode_ = PidMode::Off;
    PidTelemetry telemetry_{};

    float manualOutputPercent_ = 0.0f;
    float iTermPercent_ = 0.0f;
    float prevDInput_ = 0.0f;
    float prevDTermPercent_ = 0.0f;
    float prevSignedErrorC_ = 0.0f;
    float lastSetpointC_ = 0.0f;
    float lastMeasurementC_ = 0.0f;
    bool hasInitialized_ = false;
};

} // namespace pid
