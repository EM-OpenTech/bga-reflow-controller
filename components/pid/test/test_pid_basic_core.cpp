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
 * @file test_pid_basic_core.cpp
 * @brief Analytical closed-form host unit tests for PidBasicCore.
 *
 * Verifies ISA-to-Parallel conversion, Backward Euler vs. Tustin integration,
 * 2-DOF setpoint weighting, PT1 derivative filtering, Clamping vs. Back-Calculation
 * anti-windup, bumpless transfers, and NaN/dt safety guards.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#include "pid/pid_basic_core.hpp"
#include "unity.h"

#include <cmath>
#include <cstdio>
#include <limits>

namespace {

constexpr float EPS = 1.0e-5f;

bool assertNear(const float actual, const float expected, const char* const name) {
    if (std::abs(actual - expected) > EPS) {
        std::printf("FAIL [%s]: expected=%.6f, actual=%.6f\n", name, static_cast<double>(expected),
                    static_cast<double>(actual));
        return false;
    }
    return true;
}

bool assertTrue(const bool cond, const char* const name) {
    if (!cond) {
        std::printf("FAIL [%s]: condition was false\n", name);
        return false;
    }
    return true;
}

// ============================================================================
// 1. ISA-to-Parallel Conversion Invariant Tests
// ============================================================================

bool testIsaToParallelConversion() {
    // Analytical: Kp = 4.0, Ti = 20.0 s, Td = 2.5 s -> Ki = 4/20 = 0.2, Kd = 4*2.5 = 10.0
    const pid::PidTunings t = pid::convertIsaToParallel(4.0f, 20.0f, 2.5f);
    bool ok = true;
    ok &= assertTrue(t.isValid(), "isa_valid");
    ok &= assertNear(t.kp, 4.0f, "isa_kp");
    ok &= assertNear(t.ki, 0.2f, "isa_ki");
    ok &= assertNear(t.kd, 10.0f, "isa_kd");

    // Guard against Ti <= 0 (div-by-zero) and NaN
    const pid::PidTunings zeroTi = pid::convertIsaToParallel(2.0f, 0.0f, 1.0f);
    ok &= assertNear(zeroTi.ki, 0.0f, "isa_zero_ti_ki");
    ok &= assertNear(zeroTi.kd, 2.0f, "isa_zero_ti_kd");

    const pid::PidTunings nanCase = pid::convertIsaToParallel(std::numeric_limits<float>::quiet_NaN(), 10.0f, 1.0f);
    ok &= assertNear(nanCase.kp, 0.0f, "isa_nan_fallback");
    return ok;
}

// ============================================================================
// 2. Analytical P, I (Backward Euler vs Tustin) & 2-DOF D + PT1 Filter Tests
// ============================================================================

bool testBackwardEulerAndTustinIntegral() {
    pid::PidTunings tunings{};
    tunings.kp = 0.0f;
    tunings.ki = 2.0f;
    tunings.kd = 0.0f;

    // Backward Euler: dt = 0.2 s
    // Tick 1: e = 10 -> I = 2.0 * 10 * 0.2 = 4.0
    // Tick 2: e =  6 -> I = 4.0 + 2.0 * 6 * 0.2 = 6.4
    pid::PidConfig cfgBe{};
    cfgBe.integralMode = pid::PidIntegralMode::BackwardEuler;
    pid::PidBasicCore pidBe(cfgBe, tunings);
    pidBe.setMode(pid::PidMode::Auto);

    bool ok = true;
    ok &= assertNear(pidBe.compute(100.0f, 90.0f, 0.2f), 4.0f, "be_tick1");
    ok &= assertNear(pidBe.compute(100.0f, 94.0f, 0.2f), 6.4f, "be_tick2");

    // Tustin (Trapezoidal): dt = 0.2 s
    // Tick 1 (uninitialized): e = 10 -> I = 2.0 * 10 * 0.2 = 4.0
    // Tick 2: avg(10, 6) = 8 -> I = 4.0 + 2.0 * 8 * 0.2 = 7.2
    pid::PidConfig cfgTu{};
    cfgTu.integralMode = pid::PidIntegralMode::Tustin;
    pid::PidBasicCore pidTu(cfgTu, tunings);
    pidTu.setMode(pid::PidMode::Auto);

    ok &= assertNear(pidTu.compute(100.0f, 90.0f, 0.2f), 4.0f, "tustin_tick1");
    ok &= assertNear(pidTu.compute(100.0f, 94.0f, 0.2f), 7.2f, "tustin_tick2");
    return ok;
}

bool testTwoDofAndDerivativePt1Filter() {
    // Pure D with PT1 filter and 2-DOF c = 0 (Derivative-on-Measurement)
    pid::PidTunings tunings{};
    tunings.kp = 2.0f;
    tunings.ki = 0.0f;
    tunings.kd = 1.0f;
    tunings.setpointWeightP = 0.5f; // b = 0.5
    tunings.setpointWeightD = 0.0f; // c = 0.0 (PI-D)
    tunings.dFilterTauSec = 0.2f;   // alpha = dt / (tau + dt) = 0.2 / (0.2 + 0.2) = 0.5

    pid::PidBasicCore pid(pid::PidConfig{}, tunings);
    pid.setMode(pid::PidMode::Auto);

    // Tick 1: sp=100, pv=80, dt=0.2 -> P = 2*(0.5*100 - 80) = -60 (clamped to 0), D = 0
    bool ok = true;
    const float out1 = pid.compute(100.0f, 80.0f, 0.2f);
    ok &= assertNear(out1, 0.0f, "2dof_tick1_clamped");
    ok &= assertNear(pid.getTelemetry().pTermPercent, -60.0f, "2dof_tick1_p");
    ok &= assertNear(pid.getTelemetry().dTermPercent, 0.0f, "2dof_tick1_d");

    // Tick 2: sp jumps to 150 (no derivative kick because c=0!), pv drops to 78
    // dInput = -78, prevDInput = -80 -> rawD = 1.0 * ((-78 - (-80)) / 0.2) = +10.0
    // PT1 filtered D: 0 + 0.5 * (10.0 - 0) = +5.0
    // P = 2*(0.5*150 - 78) = -6.0
    const float out2 = pid.compute(150.0f, 78.0f, 0.2f);
    ok &= assertNear(pid.getTelemetry().pTermPercent, -6.0f, "2dof_tick2_p");
    ok &= assertNear(pid.getTelemetry().dTermPercent, 5.0f, "2dof_tick2_d_pt1");
    ok &= assertNear(out2, 0.0f, "2dof_tick2_clamped");

    // Tick 3: sp=200, pv=78 -> P = 2*(100 - 78) = 44.0, rawD = 0 -> D = 5.0 + 0.5*(0 - 5.0) = 2.5
    const float out3 = pid.compute(200.0f, 78.0f, 0.2f);
    ok &= assertNear(pid.getTelemetry().pTermPercent, 44.0f, "2dof_tick3_p");
    ok &= assertNear(pid.getTelemetry().dTermPercent, 2.5f, "2dof_tick3_d_pt1");
    ok &= assertNear(out3, 46.5f, "2dof_tick3_out");
    return ok;
}

// ============================================================================
// 3. Anti-Windup Tests: Clamping vs Back-Calculation (Manual & Auto Tt)
// ============================================================================

bool testAntiWindupClampingVsBackCalculation() {
    pid::PidTunings tunings{};
    tunings.kp = 2.0f;
    tunings.ki = 1.0f;
    tunings.kd = 0.0f;

    // Clamping: sp=100, pv=0 -> P = 200 (already > 100), integralDelta = 20 > 0
    // Clamping must freeze iTerm at 0.0
    pid::PidConfig cfgClamp{};
    cfgClamp.antiWindupMode = pid::PidAntiWindupMode::Clamping;
    pid::PidBasicCore pidClamp(cfgClamp, tunings);
    pidClamp.setMode(pid::PidMode::Auto);

    bool ok = true;
    const float outClamp = pidClamp.compute(100.0f, 0.0f, 0.2f);
    ok &= assertNear(outClamp, 100.0f, "clamp_out");
    ok &= assertTrue(pidClamp.isSaturated(), "clamp_saturated");
    ok &= assertNear(pidClamp.getTelemetry().iTermPercent, 0.0f, "clamp_i_frozen");

    // Back-Calculation with Auto Tt: Kp=2, Ki=1, Kd=0 -> Tt = Kp/Ki = 2.0 s
    // Tick 1: P=200, integralDelta=20 -> i_pre=20, raw=220, clamped=100, excess=-120
    // trackingGain = 0.2 / 2.0 = 0.1 -> i_post = 20 + (-120 * 0.1) = 8.0
    pid::PidConfig cfgBack{};
    cfgBack.antiWindupMode = pid::PidAntiWindupMode::BackCalculation;
    pid::PidBasicCore pidBack(cfgBack, tunings);
    pidBack.setMode(pid::PidMode::Auto);

    const float outBack = pidBack.compute(100.0f, 0.0f, 0.2f);
    ok &= assertNear(outBack, 100.0f, "backcalc_out");
    ok &= assertTrue(pidBack.isSaturated(), "backcalc_saturated");
    ok &= assertNear(pidBack.getTelemetry().rawOutputPercent, 220.0f, "backcalc_raw_recorded");
    ok &= assertNear(pidBack.getTelemetry().iTermPercent, 8.0f, "backcalc_i_bled");
    return ok;
}

// ============================================================================
// 4. Bumpless setTunings() & Bumpless Manual -> Auto Transfer
// ============================================================================

bool testBumplessTransfers() {
    pid::PidTunings t1{};
    t1.kp = 2.0f;
    t1.ki = 0.5f;
    t1.kd = 0.0f;

    pid::PidBasicCore pid(pid::PidConfig{}, t1);
    pid.setMode(pid::PidMode::Auto);

    // Tick 1: sp=100, pv=80, dt=0.2 -> P = 40, I = 0.5 * 20 * 0.2 = 2.0, Out = 42.0
    bool ok = true;
    const float outBefore = pid.compute(100.0f, 80.0f, 0.2f);
    ok &= assertNear(outBefore, 42.0f, "bumpless_before");

    // Change Kp from 2.0 to 5.0 (Ki=0 so next tick P+I stays exact at 42.0!)
    pid::PidTunings t2{};
    t2.kp = 5.0f;
    t2.ki = 0.0f;
    t2.kd = 0.0f;
    ok &= assertTrue(pid.setTunings(t2), "bumpless_set_tunings");

    // Next tick at same sp=100, pv=80: P = 100, I was adjusted by (40 - 100) = -60 -> 2 - 60 = -58
    // P + I = 100 + (-58) = 42.0 -> zero jump!
    const float outAfter = pid.compute(100.0f, 80.0f, 0.2f);
    ok &= assertNear(outAfter, 42.0f, "bumpless_after_no_jump");

    // Test Manual -> Auto bumpless transfer
    pid.reset();
    ok &= assertTrue(pid.setTunings(t1), "manual_auto_restore_t1");
    pid.setMode(pid::PidMode::Manual, 35.0f);
    ok &= assertNear(pid.compute(100.0f, 80.0f, 0.2f), 35.0f, "manual_out");

    pid.setMode(pid::PidMode::Auto);
    t2.kp = 2.0f;
    t2.ki = 0.0f;
    ok &= assertTrue(pid.setTunings(t2), "manual_auto_set_ki0");
    ok &= assertNear(pid.compute(100.0f, 80.0f, 0.2f), 35.0f, "manual_to_auto_bumpless");
    return ok;
}

// ============================================================================
// 5. Reverse Direction, Feedforward & NaN/Inf Safety Guards
// ============================================================================

bool testDirectionFeedforwardAndGuards() {
    pid::PidConfig cfg{};
    cfg.direction = pid::PidDirection::Reverse;
    pid::PidTunings tunings{};
    tunings.kp = 2.0f;
    tunings.ki = 0.0f;
    tunings.kd = 0.0f;

    pid::PidBasicCore pid(cfg, tunings);
    pid.setMode(pid::PidMode::Auto);

    // Reverse: sp=20, pv=30 -> error = -10, signedError = +10 -> P = +20, + FF=15 -> 35.0
    bool ok = true;
    const float out = pid.compute(20.0f, 30.0f, 0.2f, 15.0f);
    ok &= assertNear(out, 35.0f, "reverse_with_ff");
    ok &= assertNear(pid.getTelemetry().feedforwardPercent, 15.0f, "ff_telemetry");

    // dt <= 0 must not divide by zero (holds last valid output)
    const float outZeroDt = pid.compute(20.0f, 30.0f, 0.0f);
    ok &= assertNear(outZeroDt, 35.0f, "zero_dt_guard");

    // NaN measurement must drop immediately to failsafe outMinPercent (0.0%)
    const float outNan = pid.compute(20.0f, std::numeric_limits<float>::quiet_NaN(), 0.2f);
    ok &= assertNear(outNan, 0.0f, "nan_guard_failsafe_min");

    // Off -> Auto -> Manual (Hold) -> Auto transitions must be bumpless and safe
    pid.setMode(pid::PidMode::Off);
    ok &= assertNear(pid.compute(100.0f, 80.0f, 0.2f), 0.0f, "off_mode_out");
    pid.setMode(pid::PidMode::Auto);
    const float outAuto = pid.compute(100.0f, 80.0f, 0.2f);
    pid.setMode(pid::PidMode::Manual, outAuto);
    ok &= assertNear(pid.compute(100.0f, 80.0f, 0.2f), outAuto, "hold_via_manual");
    pid.setMode(pid::PidMode::Auto);
    ok &= assertNear(pid.compute(100.0f, 80.0f, 0.2f), outAuto, "hold_to_auto_bumpless");
    return ok;
}

} // namespace

static void test_pid_basic_core_isa_to_parallel() {
    TEST_ASSERT_TRUE(testIsaToParallelConversion());
}

static void test_pid_basic_core_integral_modes() {
    TEST_ASSERT_TRUE(testBackwardEulerAndTustinIntegral());
}

static void test_pid_basic_core_two_dof_and_pt1() {
    TEST_ASSERT_TRUE(testTwoDofAndDerivativePt1Filter());
}

static void test_pid_basic_core_anti_windup() {
    TEST_ASSERT_TRUE(testAntiWindupClampingVsBackCalculation());
}

static void test_pid_basic_core_bumpless_transfers() {
    TEST_ASSERT_TRUE(testBumplessTransfers());
}

static void test_pid_basic_core_guards_and_modes() {
    TEST_ASSERT_TRUE(testDirectionFeedforwardAndGuards());
}

static void test_pid_basic_core_invalid_config_tunings_and_inf() {
    pid::PidConfig validCfg{};
    validCfg.outMinPercent = 5.0f;
    validCfg.outMaxPercent = 90.0f;
    pid::PidTunings validTunings{};
    validTunings.kp = 2.0f;
    validTunings.ki = 0.2f;
    validTunings.kd = 0.5f;

    pid::PidBasicCore core(validCfg, validTunings);
    core.setMode(pid::PidMode::Auto);

    const float qnan = std::numeric_limits<float>::quiet_NaN();
    const float posInf = std::numeric_limits<float>::infinity();

    // Invalid configs must be rejected
    pid::PidConfig badOrder = validCfg;
    badOrder.outMinPercent = 90.0f;
    badOrder.outMaxPercent = 10.0f;
    TEST_ASSERT_FALSE(core.setConfig(badOrder));

    pid::PidConfig badCfgNan = validCfg;
    badCfgNan.outMaxPercent = qnan;
    TEST_ASSERT_FALSE(core.setConfig(badCfgNan));

    // Invalid tunings (negative, NaN, out-of-range weights) must be rejected
    pid::PidTunings badNeg = validTunings;
    badNeg.kp = -1.0f;
    TEST_ASSERT_FALSE(core.setTunings(badNeg));

    pid::PidTunings badWeight = validTunings;
    badWeight.setpointWeightP = 1.5f;
    TEST_ASSERT_FALSE(core.setTunings(badWeight));

    pid::PidTunings badTuningsNan = validTunings;
    badTuningsNan.ki = qnan;
    TEST_ASSERT_FALSE(core.setTunings(badTuningsNan));

    // Inf input must drop safely to outMinPercent (5.0%)
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 5.0f, core.compute(100.0f, posInf, 0.2f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 5.0f, core.compute(posInf, 50.0f, 0.2f));
}

void run_pid_basic_core_tests() {
    RUN_TEST(test_pid_basic_core_isa_to_parallel);
    RUN_TEST(test_pid_basic_core_integral_modes);
    RUN_TEST(test_pid_basic_core_two_dof_and_pt1);
    RUN_TEST(test_pid_basic_core_anti_windup);
    RUN_TEST(test_pid_basic_core_bumpless_transfers);
    RUN_TEST(test_pid_basic_core_guards_and_modes);
    RUN_TEST(test_pid_basic_core_invalid_config_tunings_and_inf);
}
