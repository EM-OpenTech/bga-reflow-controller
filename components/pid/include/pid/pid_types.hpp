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
 * @file pid_types.hpp
 * @brief Core types, enums, tuning structures, and ISA conversion helpers for PidBasicCore.
 *
 * Defines operating modes, control direction, integration and anti-windup strategies,
 * 2-DOF Parallel-form tuning parameters, and per-tick diagnostic telemetry.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#pragma once

#include <cmath>
#include <cstdint>

namespace pid {

// ============================================================================
// Compile-Time Constants & Physical Limits
// ============================================================================

inline constexpr float DEFAULT_OUT_MIN_PERCENT = 0.0f;
inline constexpr float DEFAULT_OUT_MAX_PERCENT = 100.0f;
inline constexpr float MIN_DT_SEC = 1.0e-6f;
inline constexpr float MIN_DIVISOR_EPSILON = 1.0e-6f;
inline constexpr float MIN_SETPOINT_WEIGHT = 0.0f;
inline constexpr float MAX_SETPOINT_WEIGHT = 1.0f;

// ============================================================================
// Controller Enumerations
// ============================================================================

/**
 * @brief Operating mode of the PID controller.
 */
enum class PidMode : uint8_t {
    Off = 0,    ///< Controller disabled, output forced to outMinPercent
    Manual = 1, ///< Open-loop manual output with integrator tracking
    Auto = 2    ///< Active closed-loop PID control
};

/**
 * @brief Control action direction relative to process variable.
 */
enum class PidDirection : uint8_t {
    Direct = 0, ///< Positive error (SP > PV) increases output (e.g. heating)
    Reverse = 1 ///< Positive error (SP > PV) decreases output (e.g. cooling)
};

/**
 * @brief Discrete-time integration method for the I-term.
 */
enum class PidIntegralMode : uint8_t {
    BackwardEuler = 0, ///< Backward Euler: I[k] = I[k-1] + Ki * e[k] * dt
    Tustin = 1         ///< Tustin (Trapezoidal / Bilinear): I[k] = I[k-1] + Ki * 0.5*(e[k]+e[k-1])*dt
};

/**
 * @brief Anti-windup strategy when output hits [outMinPercent, outMaxPercent].
 */
enum class PidAntiWindupMode : uint8_t {
    Clamping = 0,       ///< Conditional integration (iAwClamp): freeze I-term while saturating
    BackCalculation = 1 ///< Integrator tracking: bleed excess (uSat - uRaw) via trackingTimeSec (Tt)
};

// ============================================================================
// Configuration, Tuning & Telemetry Structures
// ============================================================================

/**
 * @brief Parallel-form 2-DOF PID tuning parameters.
 *
 * Implements the Parallel (Ideal) 2-DOF formulation (ISA TR5.9-2023):
 *   u(t) = Kp * (b*w(t) - y(t)) + Ki * integral(w - y) dt + Kd * d(c*w(t) - y(t))/dt
 */
struct PidTunings {
    float kp = 0.0f;              ///< Proportional gain [%/degC]
    float ki = 0.0f;              ///< Integral gain [%/ (degC * s)]
    float kd = 0.0f;              ///< Derivative gain [(% * s) / degC]
    float setpointWeightP = 1.0f; ///< 2-DOF P weight b in [0, 1] (1.0=P-on-Error/pOnE, 0.0=P-on-Meas/pOnMeas)
    float setpointWeightD = 0.0f; ///< 2-DOF D weight c in [0, 1] (1.0=D-on-Error/dOnE, 0.0=D-on-Meas/dOnMeas, PI-D)
    float dFilterTauSec = 0.0f;   ///< PT1 derivative low-pass filter tau [s] (Real-D; 0 = off)
    float trackingTimeSec = 0.0f; ///< Back-calculation tracking time Tt [s] (<= 0 = auto sqrt(Kd/Ki))

    /**
     * @brief Validates finiteness and physical domain bounds of all tunings.
     */
    [[nodiscard]] bool isValid() const noexcept {
        const bool allFinite = std::isfinite(kp) && std::isfinite(ki) && std::isfinite(kd) &&
                               std::isfinite(setpointWeightP) && std::isfinite(setpointWeightD) &&
                               std::isfinite(dFilterTauSec) && std::isfinite(trackingTimeSec);
        if (!allFinite) {
            return false;
        }
        const bool nonNegativeGains = (kp >= 0.0f) && (ki >= 0.0f) && (kd >= 0.0f);
        const bool validWeights = (setpointWeightP >= MIN_SETPOINT_WEIGHT) &&
                                  (setpointWeightP <= MAX_SETPOINT_WEIGHT) &&
                                  (setpointWeightD >= MIN_SETPOINT_WEIGHT) && (setpointWeightD <= MAX_SETPOINT_WEIGHT);
        const bool validTimeConstants = (dFilterTauSec >= 0.0f) && (trackingTimeSec >= 0.0f);
        return nonNegativeGains && validWeights && validTimeConstants;
    }
};

/**
 * @brief Structural controller configuration (limits, direction, discretization).
 */
struct PidConfig {
    float outMinPercent = DEFAULT_OUT_MIN_PERCENT; ///< Minimum output clamp [%]
    float outMaxPercent = DEFAULT_OUT_MAX_PERCENT; ///< Maximum output clamp [%]
    PidDirection direction = PidDirection::Direct;
    PidIntegralMode integralMode = PidIntegralMode::BackwardEuler;
    PidAntiWindupMode antiWindupMode = PidAntiWindupMode::Clamping;

    /**
     * @brief Validates finiteness and ordering of output limits.
     */
    [[nodiscard]] bool isValid() const noexcept {
        if (!std::isfinite(outMinPercent) || !std::isfinite(outMaxPercent)) {
            return false;
        }
        return outMinPercent < outMaxPercent;
    }
};

/**
 * @brief Per-tick diagnostic snapshot for logging, autotuners, and UI.
 */
struct PidTelemetry {
    float setpointC = 0.0f;          ///< Last processed setpoint (SP) [degC]
    float measurementC = 0.0f;       ///< Last processed measurement / process variable (PV) [degC]
    float errorC = 0.0f;             ///< Control error (SP - PV) [degC]
    float pTermPercent = 0.0f;       ///< Proportional contribution [%]
    float iTermPercent = 0.0f;       ///< Integral contribution [%]
    float dTermPercent = 0.0f;       ///< Filtered derivative contribution [%]
    float feedforwardPercent = 0.0f; ///< External feedforward contribution [%]
    float rawOutputPercent = 0.0f;   ///< Unsaturated sum P + I + D + FF [%]
    float outputPercent = 0.0f;      ///< Clamped control output (CV) [%]
    bool saturated = false;          ///< True when rawOutputPercent != outputPercent (anti-windup active)
    PidMode mode = PidMode::Off;     ///< Active operating mode
};

// ============================================================================
// Tuning Conversion Utilities
// ============================================================================

/**
 * @brief Converts Standard (ISA) form (Kp, Ti, Td) to Parallel form (Kp, Ki, Kd).
 *
 * Enforces the dimensional conversion invariant:
 *   Ki = Kp / Ti,  Kd = Kp * Td
 *
 * @param kp Proportional gain.
 * @param tiSec Integral reset time Ti [s] (<= 0 disables integral gain).
 * @param tdSec Derivative rate time Td [s] (<= 0 disables derivative gain).
 * @param setpointWeightP 2-DOF proportional weight b in [0, 1].
 * @param setpointWeightD 2-DOF derivative weight c in [0, 1].
 * @param dFilterTauSec PT1 derivative filter time constant [s].
 * @param trackingTimeSec Back-calculation tracking time [s] (0 = auto).
 * @return Equivalent Parallel-form PidTunings (falls back to zero gains on invalid inputs).
 */
[[nodiscard]] inline PidTunings convertIsaToParallel(const float kp, const float tiSec, const float tdSec,
                                                     const float setpointWeightP = 1.0f,
                                                     const float setpointWeightD = 0.0f,
                                                     const float dFilterTauSec = 0.0f,
                                                     const float trackingTimeSec = 0.0f) noexcept {
    PidTunings out{};
    const bool inputsFinite = std::isfinite(kp) && std::isfinite(tiSec) && std::isfinite(tdSec);
    if (!inputsFinite || (kp < 0.0f)) {
        out.kp = 0.0f;
        return out;
    }

    out.kp = kp;
    out.ki = (tiSec > MIN_DIVISOR_EPSILON) ? (kp / tiSec) : 0.0f;
    out.kd = (tdSec > 0.0f) ? (kp * tdSec) : 0.0f;
    out.setpointWeightP = setpointWeightP;
    out.setpointWeightD = setpointWeightD;
    out.dFilterTauSec = dFilterTauSec;
    out.trackingTimeSec = trackingTimeSec;
    return out;
}

} // namespace pid
