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
 * @file pid_controller.cpp
 * @brief Implementation of closed-loop PID temperature controller facade on PidBasicCore.
 *
 * Configures PidBasicCore for open-air infrared ceramic heaters using 2-DOF
 * P-on-Error (b = 1.0), D-on-Measurement (c = 0.0) with PT1 filtering
 * (tau = 2 * dt), Tustin integration, and Clamping anti-windup.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#include "pid/pid_controller.hpp"
#include <algorithm>
#include <cmath>

namespace pid {

namespace {

[[nodiscard]] PidConfig makeBgaConfig(float minPercent, float maxPercent) noexcept {
    PidConfig cfg{};
    cfg.outMinPercent = minPercent;
    cfg.outMaxPercent = maxPercent;
    cfg.direction = PidDirection::Direct;
    cfg.integralMode = PidIntegralMode::Tustin;
    cfg.antiWindupMode = PidAntiWindupMode::Clamping;
    return cfg;
}

[[nodiscard]] PidTunings makeBgaTunings(float kp, float ki, float kd) noexcept {
    PidTunings tunings{};
    tunings.kp = kp;
    tunings.ki = ki;
    tunings.kd = kd;
    tunings.setpointWeightP = 1.0f;
    tunings.setpointWeightD = 0.0f;
    tunings.dFilterTauSec = DEFAULT_PID_DFILTER_TAU_SEC;
    tunings.trackingTimeSec = 0.0f;
    return tunings;
}

} // namespace

// ============================================================================
// Lifecycle & PidBasicCore Configuration
// ============================================================================

PIDController::PIDController(float kp, float ki, float kd)
    : _kp(kp), _ki(ki), _kd(kd),
      _pidCore(makeBgaConfig(DEFAULT_PID_OUTPUT_MIN, DEFAULT_PID_OUTPUT_MAX), makeBgaTunings(kp, ki, kd)) {}

void PIDController::begin() {
    _outMin = DEFAULT_PID_OUTPUT_MIN;
    _outMax = DEFAULT_PID_OUTPUT_MAX;
    (void)_pidCore.setConfig(makeBgaConfig(_outMin, _outMax));
    (void)_pidCore.setTunings(makeBgaTunings(_kp, _ki, _kd));
    _pidCore.setMode(PidMode::Manual, 0.0f);
    _automatic = false;
    _output = 0.0f;
}

void PIDController::setTunings(float kp, float ki, float kd) {
    if (!std::isfinite(kp) || !std::isfinite(ki) || !std::isfinite(kd) || kp < 0.0f || ki < 0.0f || kd < 0.0f) {
        return;
    }
    _kp = kp;
    _ki = ki;
    _kd = kd;
    (void)_pidCore.setTunings(makeBgaTunings(_kp, _ki, _kd));
}

void PIDController::setSetpoint(float setpoint) {
    if (!std::isfinite(setpoint)) {
        return;
    }
    _setpoint = setpoint;
}

void PIDController::setInput(float input) {
    if (!std::isfinite(input)) {
        return;
    }
    _input = input;
}

// ============================================================================
// Periodic Computation & State Reset
// ============================================================================

bool PIDController::compute() {
    if (!_automatic) {
        (void)_pidCore.compute(_setpoint, _input, DEFAULT_PID_DT_SEC);
        return false;
    }
    _output = _pidCore.compute(_setpoint, _input, DEFAULT_PID_DT_SEC);
    return true;
}

void PIDController::reset() {
    _pidCore.reset();
    _output = 0.0f;
    if (_automatic) {
        _pidCore.setMode(PidMode::Auto);
        return;
    }
    _pidCore.setMode(PidMode::Manual, 0.0f);
}

// ============================================================================
// Mode Transfer & Output Clamping
// ============================================================================

void PIDController::setAutomatic(bool enabled) {
    _automatic = enabled;
    _pidCore.setMode(enabled ? PidMode::Auto : PidMode::Manual, _output);
}

void PIDController::setManualOutput(float percent) {
    if (!std::isfinite(percent)) {
        return;
    }
    _output = std::clamp(percent, _outMin, _outMax);
    if (_automatic) {
        return;
    }
    _pidCore.setMode(PidMode::Manual, _output);
    (void)_pidCore.compute(_setpoint, _input, DEFAULT_PID_DT_SEC);
}

void PIDController::setOff() {
    _automatic = false;
    _output = _outMin;
    _pidCore.setMode(PidMode::Off);
}

void PIDController::setOutputLimits(float minPercent, float maxPercent) {
    if (!std::isfinite(minPercent) || !std::isfinite(maxPercent) || minPercent >= maxPercent) {
        return;
    }
    _outMin = minPercent;
    _outMax = maxPercent;
    (void)_pidCore.setConfig(makeBgaConfig(_outMin, _outMax));
    _output = std::clamp(_output, _outMin, _outMax);
}

} // namespace pid
