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
 * @file pid_basic_core.cpp
 * @brief Implementation of the deterministic 2-DOF Parallel PID controller core.
 *
 * Executes hardware-agnostic closed-loop control with finite-value guards,
 * separated P/I/D telemetry tracking, PT1 derivative filtering, and selectable
 * anti-windup strategies.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#include "pid/pid_basic_core.hpp"

#include <algorithm>
#include <cmath>

namespace pid {

// ============================================================================
// 1. Lifecycle & Construction
// ============================================================================

PidBasicCore::PidBasicCore(const PidConfig& config, const PidTunings& tunings) noexcept {
    if (config.isValid()) {
        config_ = config;
    }
    if (tunings.isValid()) {
        tunings_ = tunings;
    }
    manualOutputPercent_ = config_.outMinPercent;
    telemetry_.outputPercent = config_.outMinPercent;
    telemetry_.mode = mode_;
}

// ============================================================================
// 2. Configuration & Bumpless Tuning Updates
// ============================================================================

bool PidBasicCore::setConfig(const PidConfig& config) noexcept {
    if (!config.isValid()) {
        return false;
    }

    config_ = config;
    manualOutputPercent_ = std::clamp(manualOutputPercent_, config_.outMinPercent, config_.outMaxPercent);
    return true;
}

bool PidBasicCore::setTunings(const PidTunings& tunings) noexcept {
    if (!tunings.isValid()) {
        return false;
    }

    // Preserve P + I continuity across parameter updates (bumpless transfer)
    if (hasInitialized_) {
        const float oldP = computeProportionalTerm(lastSetpointC_, lastMeasurementC_, tunings_);
        const float newP = computeProportionalTerm(lastSetpointC_, lastMeasurementC_, tunings);
        iTermPercent_ += (oldP - newP);
    }

    tunings_ = tunings;
    return true;
}

void PidBasicCore::setMode(const PidMode mode, const float manualOutputPercent) noexcept {
    if (mode == PidMode::Off) {
        mode_ = PidMode::Off;
        reset();
        return;
    }

    if (mode == PidMode::Manual) {
        const float safeManual = std::isfinite(manualOutputPercent) ? manualOutputPercent : config_.outMinPercent;
        manualOutputPercent_ = std::clamp(safeManual, config_.outMinPercent, config_.outMaxPercent);

        if (hasInitialized_) {
            const float currentP = computeProportionalTerm(lastSetpointC_, lastMeasurementC_, tunings_);
            iTermPercent_ = manualOutputPercent_ - currentP;
        }
        prevDTermPercent_ = 0.0f;
        mode_ = PidMode::Manual;
        telemetry_.mode = mode_;
        return;
    }

    // Transition into Auto: ensure bumpless start if coming from Manual
    if ((mode_ == PidMode::Manual) && hasInitialized_) {
        const float currentP = computeProportionalTerm(lastSetpointC_, lastMeasurementC_, tunings_);
        iTermPercent_ = manualOutputPercent_ - currentP;
        prevDTermPercent_ = 0.0f;
    }

    mode_ = PidMode::Auto;
    telemetry_.mode = mode_;
}

void PidBasicCore::reset() noexcept {
    iTermPercent_ = 0.0f;
    prevDInput_ = 0.0f;
    prevDTermPercent_ = 0.0f;
    prevSignedErrorC_ = 0.0f;
    lastSetpointC_ = 0.0f;
    lastMeasurementC_ = 0.0f;
    hasInitialized_ = false;
    manualOutputPercent_ = config_.outMinPercent;

    telemetry_ = PidTelemetry{};
    telemetry_.outputPercent = config_.outMinPercent;
    telemetry_.rawOutputPercent = config_.outMinPercent;
    telemetry_.mode = mode_;
}

// ============================================================================
// 3. Real-Time Control Execution
// ============================================================================

float PidBasicCore::compute(const float setpointC, const float measurementC, const float dtSec,
                            const float feedforwardPercent) noexcept {
    // 1. Validate all floating-point inputs and time step
    const bool valuesFinite = std::isfinite(setpointC) && std::isfinite(measurementC) && std::isfinite(dtSec) &&
                              std::isfinite(feedforwardPercent);
    if (!valuesFinite) {
        telemetry_.outputPercent = config_.outMinPercent;
        telemetry_.rawOutputPercent = config_.outMinPercent;
        telemetry_.saturated = false;
        return config_.outMinPercent;
    }
    if (dtSec <= MIN_DT_SEC) {
        return telemetry_.outputPercent;
    }

    // 2. Handle Off and Manual operating modes
    if (mode_ != PidMode::Auto) {
        return handleNonAutoMode(setpointC, measurementC, feedforwardPercent);
    }

    // 3. Compute error, 2-DOF proportional term, and filtered derivative term
    const float sign = computeDirectionSign();
    const float errorC = setpointC - measurementC;
    const float signedErrorC = sign * errorC;
    const float pTermPercent = computeProportionalTerm(setpointC, measurementC, tunings_);

    const float dInput = (tunings_.setpointWeightD * setpointC) - measurementC;
    const float dTermPercent = computeDerivativeTerm(dInput, dtSec);

    // 4. Compute integral contribution and apply selected anti-windup
    float rawOutputPercent = 0.0f;
    const float integralDelta = computeIntegralDelta(signedErrorC, dtSec);
    const float clampedOutputPercent = applyIntegralAndAntiWindup(pTermPercent, dTermPercent, feedforwardPercent,
                                                                  integralDelta, dtSec, rawOutputPercent);

    // 5. Verify finite state invariants before persisting
    const bool stateFinite = std::isfinite(clampedOutputPercent) && std::isfinite(rawOutputPercent) &&
                             std::isfinite(iTermPercent_) && std::isfinite(dTermPercent);
    if (!stateFinite) {
        reset();
        return config_.outMinPercent;
    }

    // 6. Persist history for next tick and update telemetry snapshot
    prevSignedErrorC_ = signedErrorC;
    lastSetpointC_ = setpointC;
    lastMeasurementC_ = measurementC;
    hasInitialized_ = true;

    recordTelemetry(setpointC, measurementC, errorC, pTermPercent, iTermPercent_, dTermPercent, feedforwardPercent,
                    rawOutputPercent, clampedOutputPercent);

    return clampedOutputPercent;
}

// ============================================================================
// 4. Telemetry & State Getters
// ============================================================================

const PidTelemetry& PidBasicCore::getTelemetry() const noexcept {
    return telemetry_;
}

const PidTunings& PidBasicCore::getTunings() const noexcept {
    return tunings_;
}

const PidConfig& PidBasicCore::getConfig() const noexcept {
    return config_;
}

PidMode PidBasicCore::getMode() const noexcept {
    return mode_;
}

bool PidBasicCore::isSaturated() const noexcept {
    return telemetry_.saturated;
}

// ============================================================================
// 5. Internal Helpers
// ============================================================================

float PidBasicCore::computeDirectionSign() const noexcept {
    switch (config_.direction) {
    case PidDirection::Direct:
        return 1.0f;
    case PidDirection::Reverse:
        return -1.0f;
    }
    return 1.0f;
}

float PidBasicCore::computeProportionalTerm(const float setpointC, const float measurementC,
                                            const PidTunings& tunings) const noexcept {
    const float sign = computeDirectionSign();
    const float pErrorC = (tunings.setpointWeightP * setpointC) - measurementC;
    return sign * tunings.kp * pErrorC;
}

float PidBasicCore::computeDerivativeTerm(const float dInput, const float dtSec) noexcept {
    if (!hasInitialized_) {
        prevDInput_ = dInput;
        prevDTermPercent_ = 0.0f;
        return 0.0f;
    }

    const float sign = computeDirectionSign();
    const float rawD = sign * tunings_.kd * ((dInput - prevDInput_) / dtSec);
    prevDInput_ = dInput;

    if (tunings_.dFilterTauSec > MIN_DIVISOR_EPSILON) {
        const float alpha = dtSec / (tunings_.dFilterTauSec + dtSec);
        prevDTermPercent_ = prevDTermPercent_ + (alpha * (rawD - prevDTermPercent_));
        return prevDTermPercent_;
    }

    prevDTermPercent_ = rawD;
    return rawD;
}

float PidBasicCore::computeIntegralDelta(const float signedErrorC, const float dtSec) const noexcept {
    if (tunings_.ki <= 0.0f) {
        return 0.0f;
    }

    switch (config_.integralMode) {
    case PidIntegralMode::BackwardEuler:
        return tunings_.ki * signedErrorC * dtSec;
    case PidIntegralMode::Tustin: {
        const float avgErrorC = hasInitialized_ ? (0.5f * (signedErrorC + prevSignedErrorC_)) : signedErrorC;
        return tunings_.ki * avgErrorC * dtSec;
    }
    }
    return 0.0f;
}

float PidBasicCore::resolveTrackingTimeSec() const noexcept {
    if (tunings_.trackingTimeSec > MIN_DIVISOR_EPSILON) {
        return tunings_.trackingTimeSec;
    }

    if (tunings_.ki <= MIN_DIVISOR_EPSILON) {
        return 0.0f;
    }

    // Astrom & Hagglund default: Tt = sqrt(Kd / Ki) for PID, Kp / Ki for PI
    if (tunings_.kd > MIN_DIVISOR_EPSILON) {
        return std::sqrt(tunings_.kd / tunings_.ki);
    }
    return (tunings_.kp > MIN_DIVISOR_EPSILON) ? (tunings_.kp / tunings_.ki) : 1.0f;
}

float PidBasicCore::applyIntegralAndAntiWindup(const float pTermPercent, const float dTermPercent,
                                               const float feedforwardPercent, const float integralDelta,
                                               const float dtSec, float& outRawOutputPercent) noexcept {
    if (config_.antiWindupMode == PidAntiWindupMode::Clamping) {
        const float tentativeI = iTermPercent_ + integralDelta;
        const float tentativeRaw = pTermPercent + tentativeI + dTermPercent + feedforwardPercent;
        const bool saturatingHigh = (tentativeRaw > config_.outMaxPercent) && (integralDelta > 0.0f);
        const bool saturatingLow = (tentativeRaw < config_.outMinPercent) && (integralDelta < 0.0f);

        if (!saturatingHigh && !saturatingLow) {
            iTermPercent_ = tentativeI;
        }

        outRawOutputPercent = pTermPercent + iTermPercent_ + dTermPercent + feedforwardPercent;
        return std::clamp(outRawOutputPercent, config_.outMinPercent, config_.outMaxPercent);
    }

    // Back-Calculation (Tracking): bleed excess saturation back into integrator
    iTermPercent_ += integralDelta;
    outRawOutputPercent = pTermPercent + iTermPercent_ + dTermPercent + feedforwardPercent;
    const float clampedOutput = std::clamp(outRawOutputPercent, config_.outMinPercent, config_.outMaxPercent);

    const float trackingTimeSec = resolveTrackingTimeSec();
    if (trackingTimeSec > MIN_DIVISOR_EPSILON) {
        const float excess = clampedOutput - outRawOutputPercent;
        const float trackingGain = std::min(1.0f, dtSec / trackingTimeSec);
        iTermPercent_ += excess * trackingGain;
    }

    return clampedOutput;
}

float PidBasicCore::handleNonAutoMode(const float setpointC, const float measurementC,
                                      const float feedforwardPercent) noexcept {
    const float errorC = setpointC - measurementC;

    if (mode_ == PidMode::Off) {
        recordTelemetry(setpointC, measurementC, errorC, 0.0f, 0.0f, 0.0f, 0.0f, config_.outMinPercent,
                        config_.outMinPercent);
        return config_.outMinPercent;
    }

    // Manual mode: track measurement/error history and I-term for bumpless Auto entry
    const float sign = computeDirectionSign();
    const float pTermPercent = computeProportionalTerm(setpointC, measurementC, tunings_);

    iTermPercent_ = manualOutputPercent_ - pTermPercent;
    prevDInput_ = (tunings_.setpointWeightD * setpointC) - measurementC;
    prevDTermPercent_ = 0.0f;
    prevSignedErrorC_ = sign * errorC;
    lastSetpointC_ = setpointC;
    lastMeasurementC_ = measurementC;
    hasInitialized_ = true;

    recordTelemetry(setpointC, measurementC, errorC, pTermPercent, iTermPercent_, 0.0f, feedforwardPercent,
                    manualOutputPercent_, manualOutputPercent_);

    return manualOutputPercent_;
}

void PidBasicCore::recordTelemetry(const float setpointC, const float measurementC, const float errorC,
                                   const float pTermPercent, const float iTermPercent, const float dTermPercent,
                                   const float feedforwardPercent, const float rawOutputPercent,
                                   const float outputPercent) noexcept {
    telemetry_.setpointC = setpointC;
    telemetry_.measurementC = measurementC;
    telemetry_.errorC = errorC;
    telemetry_.pTermPercent = pTermPercent;
    telemetry_.iTermPercent = iTermPercent;
    telemetry_.dTermPercent = dTermPercent;
    telemetry_.feedforwardPercent = feedforwardPercent;
    telemetry_.rawOutputPercent = rawOutputPercent;
    telemetry_.outputPercent = outputPercent;
    telemetry_.saturated = std::abs(rawOutputPercent - outputPercent) > MIN_DIVISOR_EPSILON;
    telemetry_.mode = mode_;
}

} // namespace pid
