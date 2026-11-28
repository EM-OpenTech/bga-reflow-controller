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
 * @file test_fsm.cpp
 * @brief Unit tests for Reflow Finite State Machine (fsm component).
 *
 * Tests state transitions, settle-gate logic, step markers, gain scheduling,
 * TAL calculation, buzzer pulses, fault triggers, skip step, and full profile simulation.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#include "config/machine_config.hpp"
#include "fsm/reflow_fsm.hpp"
#include "output/output_manager.hpp"
#include "pid/pid_controller.hpp"
#include "simulation/thermal_simulator.hpp"
#include "unity.h"
#include <cmath>

static constexpr uint32_t DT_MS = config::Timing::CONTROL_LOOP_PERIOD_MS;

// 1. Initial State & Invariant Checks Test
static void test_fsm_initial_state() {
    config::MachineSettings settings;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::IDLE), static_cast<uint8_t>(fsm.getState()));
    TEST_ASSERT_EQUAL_STRING("IDLE", fsm.getStateString());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, fsm.getTopSetpoint());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, fsm.getBottomSetpoint());
    TEST_ASSERT_FALSE(fsm.isPreheatDone());
}

// 2. Start Preheat Transition Test
static void test_fsm_start_preheat() {
    config::MachineSettings settings;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    config::ReflowProfile prof;
    config::ProfileStep step;
    step.temp = 150.0f;
    step.time = 30;
    step.ramp = 1.0f;
    prof.stepsBottom.push_back(step);
    prof.stepsTop.push_back(step);

    bool ok = fsm.startPreheat(prof);
    TEST_ASSERT_TRUE(ok);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::PREHEAT), static_cast<uint8_t>(fsm.getState()));
    TEST_ASSERT_EQUAL_STRING("PREHEAT", fsm.getStateString());
}

// 3. Process Abort / Stop Test
static void test_fsm_stop() {
    config::MachineSettings settings;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    config::ReflowProfile prof;
    config::ProfileStep step;
    step.temp = 150.0f;
    step.time = 30;
    step.ramp = 1.0f;
    prof.stepsBottom.push_back(step);
    prof.stepsTop.push_back(step);

    fsm.startPreheat(prof);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::PREHEAT), static_cast<uint8_t>(fsm.getState()));
    fsm.stop();
    const auto st = static_cast<uint8_t>(fsm.getState());
    TEST_ASSERT_TRUE(st == static_cast<uint8_t>(fsm::ReflowState::COOLING) ||
                     st == static_cast<uint8_t>(fsm::ReflowState::IDLE));
}

// 4. Manual Fan & Lamp Overrides Test
static void test_fsm_overrides() {
    config::MachineSettings settings;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    fsm.setFanOverride(true);
    TEST_ASSERT_TRUE(fsm.getFanEffective());
    fsm.setFanOverride(false);
    TEST_ASSERT_FALSE(fsm.getFanEffective());

    fsm.setLampOverride(true);
    TEST_ASSERT_TRUE(fsm.getLampEffective());
    fsm.setLampOverride(false);
    TEST_ASSERT_FALSE(fsm.getLampEffective());
}

// 5. Full Profile Thermal Simulation Test
static void test_fsm_full_profile_simulation() {
    config::MachineSettings settings;
    settings.settleTimeS = 1; // Fast settle for unit test
    output::OutputManager outputs;
    pid::PIDController topPid(5.0f, 0.1f, 1.0f);
    pid::PIDController botPid(5.0f, 0.1f, 1.0f);
    topPid.begin();
    botPid.begin();
    topPid.setAutomatic(true);
    botPid.setAutomatic(true);

    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);
    sim::ThermalSimulator sim;
    sim.reset(25.0f);

    config::ReflowProfile prof;
    prof.name = "SAC305 Test";
    config::ProfileStep bStep;
    bStep.temp = 150.0f;
    bStep.time = 2;
    bStep.ramp = 5.0f;
    prof.stepsBottom.push_back(bStep);

    config::ProfileStep tStep;
    tStep.temp = 225.0f;
    tStep.time = 2;
    tStep.ramp = 5.0f;
    prof.stepsTop.push_back(tStep);

    // 1. Start Preheat
    TEST_ASSERT_TRUE(fsm.startPreheat(prof));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::PREHEAT), static_cast<uint8_t>(fsm.getState()));

    // 2. Simulate heating until preheatDone (25C -> 150C at 1.5C/s + ramp lag takes ~170s)
    for (int i = 0; i < 2500 && !fsm.isPreheatDone(); ++i) {
        fsm.update(sim.getTopTemperature(), sim.getBottomTemperature(), DT_MS);
        botPid.compute();
        topPid.compute();
        sim.update(topPid.getOutput(), botPid.getOutput(), fsm.getFanEffective(), DT_MS);
    }
    TEST_ASSERT_TRUE(fsm.isPreheatDone());

    // 3. Start Reflow (transitions to SOAK / REFLOW)
    TEST_ASSERT_TRUE(fsm.startReflow());
    const auto stateAfterStart = static_cast<uint8_t>(fsm.getState());
    TEST_ASSERT_TRUE(stateAfterStart == static_cast<uint8_t>(fsm::ReflowState::SOAK) ||
                     stateAfterStart == static_cast<uint8_t>(fsm::ReflowState::REFLOW));

    // 4. Verify step markers exist
    TEST_ASSERT_TRUE(fsm.getMarkerCount() > 0);
}

// 6. PID Gain Scheduling Interpolation Test
static void test_fsm_pid_library_gain_scheduling() {
    config::MachineSettings settings;
    settings.settleTimeS = 1;          // Fast settle for unit test
    settings.holdLowTolerance = 5.0f;  // Wide tolerance – actual temp always in window
    settings.holdHighTolerance = 5.0f;
    settings.pidLibraryEnabled = true; // Enable PID library interpolation
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    topPid.begin();
    botPid.begin();

    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    // Inject PID library with temperature-dependent tuning points
    config::PidLibrary pidLib;
    // Bottom: 100°C -> (1.5, 0.01, 0.4), 180°C -> (3.0, 0.03, 0.8)
    pidLib.bottom.push_back({100.0f, 1.5f, 0.010f, 0.4f});
    pidLib.bottom.push_back({180.0f, 3.0f, 0.030f, 0.8f});
    // Top: 150°C -> (2.0, 0.02, 0.5), 230°C -> (4.0, 0.04, 1.2)
    pidLib.top.push_back({150.0f, 2.0f, 0.020f, 0.5f});
    pidLib.top.push_back({230.0f, 4.0f, 0.040f, 1.2f});

    fsm.setPidLibrary(pidLib);

    // 1. Profile with Bottom 180°C and Top 230°C
    config::ReflowProfile prof;
    prof.name = "PID Test Profile";
    // Profile constants kept here so the tick budget below stays in sync automatically
    constexpr float BOT_TARGET_TEMP = 180.0f;
    constexpr float BOT_ACTUAL_TEMP = 180.0f; // temp fed into update() – already at target
    constexpr float BOT_START_TEMP = 25.0f;   // initial measured temp (used for ramp budget)
    constexpr float BOT_RAMP_RATE = 10.0f;    // deg-C/s  (matches step ramp value)
    constexpr uint32_t BOT_STEP_TIME_S = 1;
    prof.stepsBottom.push_back({BOT_TARGET_TEMP, BOT_STEP_TIME_S, BOT_RAMP_RATE});
    prof.stepsTop.push_back({230.0f, 1, 10.0f});

    // Tick budget derived from configured values – stays correct if any constant changes:
    //   ramp   = ceil((target - start) / ramp_rate) seconds worth of ticks
    //   settle = settleTimeS ticks
    //   hold   = max(step_time - settleTimeS, 0) ticks  (+1 for the expiry tick)
    //   +10 safety margin
    constexpr auto RAMP_MS = static_cast<uint32_t>((BOT_TARGET_TEMP - BOT_START_TEMP) / BOT_RAMP_RATE * 1000.0f);
    const uint32_t SETTLE_MS = settings.settleTimeS * 1000UL;
    const uint32_t HOLD_MS = (BOT_STEP_TIME_S * 1000UL > SETTLE_MS) ? ((BOT_STEP_TIME_S * 1000UL) - SETTLE_MS) : 0UL;
    const int preheatTicks = static_cast<int>((RAMP_MS + SETTLE_MS + HOLD_MS) / DT_MS) + 10;

    // 2. Start Preheat -> Bottom PID must apply exact gains for 180°C (3.0, 0.03, 0.8)
    TEST_ASSERT_TRUE(fsm.startPreheat(prof));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 3.0f, botPid.getKp());
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.030f, botPid.getKi());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.8f, botPid.getKd());

    // Advance preheat ticks to complete preheat phase
    for (int i = 0; i < preheatTicks && !fsm.isPreheatDone(); ++i) {
        fsm.update(BOT_START_TEMP, BOT_ACTUAL_TEMP, DT_MS);
    }
    TEST_ASSERT_TRUE(fsm.isPreheatDone());

    // 3. Start Reflow -> Top PID must apply exact gains for 230°C (4.0, 0.04, 1.2)
    TEST_ASSERT_TRUE(fsm.startReflow());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 4.0f, topPid.getKp());
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.040f, topPid.getKi());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.2f, topPid.getKd());

    // 4. Test with disabled PID library -> Fixed default gains must apply
    settings.pidLibraryEnabled = false;
    settings.topKp = 1.8f;
    settings.topKi = 0.025f;
    settings.topKd = 0.9f;
    fsm::ReflowFSM fsmFixed(settings, outputs, topPid, botPid);
    TEST_ASSERT_TRUE(fsmFixed.startPreheat(prof));
    for (int i = 0; i < preheatTicks && !fsmFixed.isPreheatDone(); ++i) {
        fsmFixed.update(BOT_START_TEMP, BOT_ACTUAL_TEMP, DT_MS);
    }
    TEST_ASSERT_TRUE(fsmFixed.isPreheatDone());
    TEST_ASSERT_TRUE(fsmFixed.startReflow());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.8f, topPid.getKp());
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.025f, topPid.getKi());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.9f, topPid.getKd());

    // 5. Test with unsorted tuning points -> setPidLibrary must automatically sort ascending
    config::PidLibrary unsortedLib;
    unsortedLib.top.push_back({230.0f, 4.0f, 0.040f, 1.2f});
    unsortedLib.top.push_back({150.0f, 2.0f, 0.020f, 0.5f});
    fsm.setPidLibrary(unsortedLib);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 150.0f, fsm.getPidLibrary().top[0].temp);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 230.0f, fsm.getPidLibrary().top[1].temp);

    // 6. Test identical tuning points (division-by-zero protection)
    settings.pidLibraryEnabled = true;
    config::PidLibrary dupLib;
    dupLib.top.push_back({150.0f, 2.0f, 0.02f, 0.5f});
    dupLib.top.push_back({150.0f, 2.5f, 0.03f, 0.6f});
    fsm::ReflowFSM fsmDup(settings, outputs, topPid, botPid);
    fsmDup.setPidLibrary(dupLib);
    TEST_ASSERT_TRUE(fsmDup.startPreheat(prof));
    for (int i = 0; i < preheatTicks && !fsmDup.isPreheatDone(); ++i) {
        fsmDup.update(BOT_START_TEMP, BOT_ACTUAL_TEMP, DT_MS);
    }
    TEST_ASSERT_TRUE(fsmDup.isPreheatDone());
    TEST_ASSERT_TRUE(fsmDup.startReflow());
    TEST_ASSERT_FALSE(std::isnan(topPid.getKp()));
    TEST_ASSERT_GREATER_THAN_FLOAT(0.0f, topPid.getKp());
}

// 7. Time Above Liquidus (TAL) Accumulation Test
static void test_fsm_tal_accumulation() {
    config::MachineSettings settings;
    settings.settleTimeS = 1;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    config::ReflowProfile prof;
    prof.stepsBottom.push_back({150.0f, 1, 0.0f});
    prof.stepsTop.push_back({230.0f, 1, 0.0f});

    TEST_ASSERT_TRUE(fsm.startPreheat(prof));
    for (int i = 0; i < 50 && !fsm.isPreheatDone(); ++i) {
        fsm.update(25.0f, 150.0f, DT_MS);
    }
    TEST_ASSERT_TRUE(fsm.isPreheatDone());

    TEST_ASSERT_TRUE(fsm.startReflow()); // Transitions to SOAK/REFLOW

    // Update with top temp below liquidus (210°C) -> TAL must remain 0
    for (int i = 0; i < 10; ++i) {
        fsm.update(210.0f, 150.0f, DT_MS);
    }
    TEST_ASSERT_EQUAL_UINT32(0, fsm.getTalSec());

    // Update with top temp above liquidus (225°C) for 2000 ms = 2s -> TAL must be 2s
    const int talTicks = static_cast<int>(2000 / DT_MS);
    for (int i = 0; i < talTicks; ++i) {
        fsm.update(225.0f, 150.0f, DT_MS);
    }
    TEST_ASSERT_EQUAL_UINT32(2, fsm.getTalSec());
}

// 8. Fault Inhibit & Safety Reset Test
static void test_fsm_fault_and_reset() {
    config::MachineSettings settings;
    settings.coolingSafeTemp = 45.0f;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    // 1. Trigger fault when hot (T=150°C > 45°C)
    fsm.triggerFault(150.0f, 150.0f);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::FAULT), static_cast<uint8_t>(fsm.getState()));
    TEST_ASSERT_TRUE(outputs.isInhibited());
    TEST_ASSERT_TRUE(fsm.getFanEffective()); // Fan stays on to cool down
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, fsm.getTopSetpoint());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, fsm.getBottomSetpoint());

    // 2. Cooled down (T=30°C <= 45°C) -> Fan turns off automatically
    fsm.update(30.0f, 30.0f, DT_MS);
    TEST_ASSERT_FALSE(fsm.getFanEffective());

    // 3. Reset fault -> Returns to IDLE and clears inhibit
    fsm.resetFault();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::IDLE), static_cast<uint8_t>(fsm.getState()));
    TEST_ASSERT_FALSE(outputs.isInhibited());
}

// 9. Step Skip Dynamic Transition Test
static void test_fsm_skip_step() {
    config::MachineSettings settings;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    config::ReflowProfile prof;
    prof.stepsBottom.push_back({100.0f, 30, 1.0f});
    prof.stepsBottom.push_back({150.0f, 30, 1.0f});
    prof.stepsTop.push_back({200.0f, 30, 1.0f});

    TEST_ASSERT_TRUE(fsm.startPreheat(prof));
    TEST_ASSERT_EQUAL_UINT8(0, fsm.getBotStepIndex());

    // Skip first bottom step -> advances to step 1
    fsm.skipStep();
    TEST_ASSERT_EQUAL_UINT8(1, fsm.getBotStepIndex());

    // Skip second bottom step -> immediately enters PREHEAT_DONE
    fsm.skipStep();
    TEST_ASSERT_TRUE(fsm.isPreheatDone());
    TEST_ASSERT_FALSE(fsm.canSkipStep());
}

// 10. Settle-Gate Duration Deduction Test
static void test_fsm_settle_gate_deduction() {
    constexpr uint32_t STEP_TIME_S = 10;
    constexpr float STEP_TEMP = 100.0f;
    constexpr float ACTUAL_TEMP = 100.0f; // always within tolerance window

    config::MachineSettings settings;
    settings.settleTimeS = 3;
    settings.holdLowTolerance = 2.0f;
    settings.holdHighTolerance = 2.0f;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    config::ReflowProfile prof;
    // Step time 10s, ramp 0.0f (instant jump to settle)
    prof.stepsBottom.push_back({STEP_TEMP, STEP_TIME_S, 0.0f});

    TEST_ASSERT_TRUE(fsm.startPreheat(prof));

    // First tick: Setpoint jumps to 100°C, enters settling (ramp phase exhausted instantly)
    fsm.update(25.0f, ACTUAL_TEMP, DT_MS);
    TEST_ASSERT_TRUE(fsm.isBottomSettling());
    TEST_ASSERT_FALSE(fsm.isBottomHolding());

    // Settle loop: needs exactly settleTimeS*1000/DT_MS ticks to fill the accumulator.
    // The settle→hold transition fires inside the settle block which then immediately
    // returns false — so holdRemainMs is NOT yet decremented in that same tick.
    // isHolding is therefore already visible after exactly these ticks, no extra tick needed.
    const int settleTicks = static_cast<int>(settings.settleTimeS * 1000UL / DT_MS);
    for (int i = 0; i < settleTicks; ++i) {
        fsm.update(25.0f, ACTUAL_TEMP, DT_MS);
    }

    // After settleTimeS settle, hold must be active.
    // holdRemain = step.time - settleTimeS = 10 - 3 = 7 s
    const uint32_t expectedHold = STEP_TIME_S - settings.settleTimeS;
    TEST_ASSERT_FALSE(fsm.isBottomSettling());
    TEST_ASSERT_TRUE(fsm.isBottomHolding());
    TEST_ASSERT_EQUAL_UINT32(expectedHold, fsm.getBotHoldRemainSec());
}

// 11. Buzzer Notification Pulse Test
static void test_fsm_buzzer_pulse_behavior() {
    // Use explicit, minimal settle time so the test is fast and self-contained.
    // All loop bounds are derived from these values, so changing them here is
    // sufficient — no magic numbers scattered through the test body.
    config::MachineSettings settings;
    settings.settleTimeS = 1;         // 1 s settle instead of default 5 s
    settings.holdLowTolerance = 5.0f; // wide tolerance: actual=100 °C is always in window
    settings.holdHighTolerance = 5.0f;

    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    // Profile: one step at 100 °C, 1 s hold, instant jump (ramp=0)
    config::ReflowProfile prof;
    constexpr uint32_t STEP_TIME_S = 1;
    prof.stepsBottom.push_back({100.0f, STEP_TIME_S, 0.0f});

    TEST_ASSERT_TRUE(fsm.startPreheat(prof));

    // Tick budget derived from settings:
    //   1 tick  – ramp phase (instant jump, transitions to settling, returns false)
    //   ceil(settleTimeS * 1000 / dt) ticks – settle accumulation
    //   1 tick  – hold expires (holdRemain = max(STEP_TIME_S - settleTimeS, 0) = 0 → done in one tick)
    //   + small safety margin
    const int preheatTicks = static_cast<int>(((settings.settleTimeS * 1000UL) + (STEP_TIME_S * 1000UL)) / DT_MS) + 10;

    for (int i = 0; i < preheatTicks && !fsm.isPreheatDone(); ++i) {
        fsm.update(25.0f, 100.0f, DT_MS);
    }
    TEST_ASSERT_TRUE(fsm.isPreheatDone());
    TEST_ASSERT_TRUE(outputs.getBuzzerState()); // Buzzer must be ON immediately after preheat done

    // Drive the FSM until the buzzer pattern duration expires (380 ms).
    constexpr uint32_t PREHEAT_DONE_DURATION_MS = 380;
    const int buzzerTicks = static_cast<int>(PREHEAT_DONE_DURATION_MS / DT_MS) + 2; // +2: boundary safety

    for (int i = 0; i < buzzerTicks; ++i) {
        fsm.update(25.0f, 100.0f, DT_MS);
        fsm.getBuzzer().update(DT_MS);
    }
    TEST_ASSERT_FALSE(outputs.getBuzzerState()); // Buzzer must be OFF after beep duration
}

// 12. Autotune State Machine Transitions Test
static void test_fsm_autotune_state_transition() {
    config::MachineSettings settings;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    TEST_ASSERT_TRUE(fsm.startAutotune(true, 180.0f, 3));
    TEST_ASSERT_EQUAL_UINT8(sTune::CohenCoon_PID, fsm.getAutotuner().getTuningMethod());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::AUTOTUNE), static_cast<uint8_t>(fsm.getState()));
    TEST_ASSERT_EQUAL_STRING("AUTOTUNE", fsm.getStateString());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 180.0f, fsm.getTopSetpoint());

    fsm.stopAutotune();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::COOLING), static_cast<uint8_t>(fsm.getState()));
}

// 12b. Autotune PID Library Full Capacity - New Point Omitted Test
static void test_fsm_autotune_pid_lib_full_new_point_omitted() {
    config::MachineSettings settings;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    // 1. Fill top library to maximum capacity (15 points)
    config::PidLibrary fullLib;
    for (size_t i = 0; i < config::Limits::MAX_PID_POINTS; ++i) {
        const float temp = 50.0f + (static_cast<float>(i) * 10.0f);
        fullLib.top.push_back({temp, 1.0f, 0.05f, 0.5f});
    }
    TEST_ASSERT_EQUAL(config::Limits::MAX_PID_POINTS, fullLib.top.size());
    fsm.setPidLibrary(fullLib);

    // 2. Inject finished autotune result at 218°C (no matching point)
    fsm.getAutotuner().setTestResults(true, 218.0f, 3.5f, 0.08f, 1.2f);
    fsm.saveAutotuneGains();

    // 3. Verify top library is STILL exactly 15 points and 218°C was omitted (not appended, no overflow)
    const auto& resLib = fsm.getPidLibrary();
    TEST_ASSERT_EQUAL(config::Limits::MAX_PID_POINTS, resLib.top.size());
    for (const auto& pt : resLib.top) {
        TEST_ASSERT_TRUE(std::fabs(pt.temp - 218.0f) >= 1.0f);
    }
}

// 12c. Autotune PID Library Full Capacity - Existing Point In-Place Update Test
static void test_fsm_autotune_pid_lib_full_existing_point_updated() {
    config::MachineSettings settings;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    // 1. Fill top library to 15 points, with one point at 220.0°C having initial gains
    config::PidLibrary fullLib;
    for (size_t i = 0; i < config::Limits::MAX_PID_POINTS - 1; ++i) {
        const float temp = 50.0f + (static_cast<float>(i) * 10.0f);
        fullLib.top.push_back({temp, 1.0f, 0.05f, 0.5f});
    }
    fullLib.top.push_back({220.0f, 1.0f, 0.01f, 0.2f});
    fsm.setPidLibrary(fullLib);
    TEST_ASSERT_EQUAL(config::Limits::MAX_PID_POINTS, fsm.getPidLibrary().top.size());

    // 2. Inject autotune result for 220.3°C (within 1.0°C tolerance of 220.0°C) with new gains
    fsm.getAutotuner().setTestResults(true, 220.3f, 4.5f, 0.09f, 1.5f);
    fsm.saveAutotuneGains();

    // 3. Verify count is still exactly 15 and the point at 220.0°C was updated in-place
    const auto& resLib = fsm.getPidLibrary();
    TEST_ASSERT_EQUAL(config::Limits::MAX_PID_POINTS, resLib.top.size());
    auto it = std::find_if(resLib.top.begin(), resLib.top.end(),
                           [](const config::PidPoint& pt) { return std::fabs(pt.temp - 220.0f) < 0.01f; });
    TEST_ASSERT_TRUE(it != resLib.top.end());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 4.5f, it->kp);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.09f, it->ki);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.5f, it->kd);
}

// 12d. Autotune PID Library Tolerance Boundaries Test
static void test_fsm_autotune_pid_lib_tolerance_boundaries() {
    config::MachineSettings settings;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    // 1. Point at 180.0°C
    config::PidLibrary lib;
    lib.bottom.push_back({180.0f, 2.0f, 0.04f, 1.0f});
    fsm.setPidLibrary(lib);

    // 2. Tune bottom at 180.8°C (delta = 0.8°C < 1.0°C -> match, update in-place)
    fsm.getAutotuner().setTestResults(false, 180.8f, 3.0f, 0.06f, 1.1f);
    fsm.saveAutotuneGains();
    TEST_ASSERT_EQUAL(1, fsm.getPidLibrary().bottom.size());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 3.0f, fsm.getPidLibrary().bottom[0].kp);

    // 3. Tune bottom at 181.5°C (delta = 1.5°C >= 1.0°C -> new point appended)
    fsm.getAutotuner().setTestResults(false, 181.5f, 4.0f, 0.07f, 1.3f);
    fsm.saveAutotuneGains();
    TEST_ASSERT_EQUAL(2, fsm.getPidLibrary().bottom.size());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 180.0f, fsm.getPidLibrary().bottom[0].temp);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 181.5f, fsm.getPidLibrary().bottom[1].temp);
}

// 12e. Autotune PID Library Append and Sort Ascending Test
static void test_fsm_autotune_pid_lib_append_and_sort() {
    config::MachineSettings settings;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    config::PidLibrary lib;
    lib.top.push_back({100.0f, 1.0f, 0.01f, 0.1f});
    lib.top.push_back({200.0f, 2.0f, 0.02f, 0.2f});
    lib.top.push_back({250.0f, 3.0f, 0.03f, 0.3f});
    fsm.setPidLibrary(lib);

    // Insert 150°C (middle)
    fsm.getAutotuner().setTestResults(true, 150.0f, 1.5f, 0.015f, 0.15f);
    fsm.saveAutotuneGains();

    const auto& resLib = fsm.getPidLibrary();
    TEST_ASSERT_EQUAL(4, resLib.top.size());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, resLib.top[0].temp);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 150.0f, resLib.top[1].temp);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 200.0f, resLib.top[2].temp);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 250.0f, resLib.top[3].temp);
}

// 13. Backup Maintenance State Lockout Test
static void test_fsm_backup_state_lock() {
    config::MachineSettings settings;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    TEST_ASSERT_TRUE(fsm.enterBackupState());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::BACKUP), static_cast<uint8_t>(fsm.getState()));
    TEST_ASSERT_EQUAL_STRING("BACKUP", fsm.getStateString());

    // While in BACKUP, starting a profile must be rejected
    config::ReflowProfile prof;
    prof.stepsBottom.push_back({100.0f, 10, 1.0f});
    TEST_ASSERT_FALSE(fsm.startPreheat(prof));

    fsm.exitBackupState();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::IDLE), static_cast<uint8_t>(fsm.getState()));
}

// 14. Invalid / Empty Profile Rejection Test
static void test_fsm_empty_profile_rejection() {
    config::MachineSettings settings;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    config::ReflowProfile emptyProf;
    TEST_ASSERT_FALSE(fsm.startPreheat(emptyProf));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::IDLE), static_cast<uint8_t>(fsm.getState()));
}

// 15. Emergency Stop Under Active Heating Test
static void test_fsm_emergency_stop_under_power() {
    config::MachineSettings settings;
    settings.coolingSafeTemp = 45.0f;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    config::ReflowProfile prof;
    prof.stepsBottom.push_back({180.0f, 60, 2.0f});
    prof.stepsTop.push_back({225.0f, 60, 2.0f});

    TEST_ASSERT_TRUE(fsm.startPreheat(prof));
    fsm.update(120.0f, 120.0f, DT_MS);
    TEST_ASSERT_TRUE(fsm.getBottomSetpoint() > 0.0f);

    // E-Stop Trigger
    fsm.stop();

    // Hot system (120°C > 45°C) -> must transition to COOLING, zero setpoints
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::COOLING), static_cast<uint8_t>(fsm.getState()));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, fsm.getTopSetpoint());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, fsm.getBottomSetpoint());

    // Advance 11s past the configured fan delay (10s)
    const int fanDelayTicks = static_cast<int>(11000 / DT_MS);
    for (int i = 0; i < fanDelayTicks; ++i) {
        fsm.update(120.0f, 120.0f, DT_MS);
    }
    TEST_ASSERT_TRUE(fsm.getFanEffective());
}

// 16. Settle-Gate Tolerance Excursion Pause Test
static void test_fsm_tolerance_excursion_pause() {
    config::MachineSettings settings;
    settings.settleTimeS = 2;
    settings.holdLowTolerance = 2.0f; // Window: 98°C to 102°C for target 100°C
    settings.holdHighTolerance = 2.0f;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    config::ReflowProfile prof;
    prof.stepsBottom.push_back({100.0f, 10, 0.0f}); // Instant ramp step

    TEST_ASSERT_TRUE(fsm.startPreheat(prof));

    // 1 tick to finish ramp
    fsm.update(25.0f, 100.0f, DT_MS);
    TEST_ASSERT_TRUE(fsm.isBottomSettling());

    // Temperature drops below tolerance (95°C < 98°C) -> settle accumulator must stall
    for (int i = 0; i < 30; ++i) {
        fsm.update(25.0f, 95.0f, DT_MS);
    }
    // Must still be settling because 95°C is out of tolerance band!
    TEST_ASSERT_TRUE(fsm.isBottomSettling());
    TEST_ASSERT_FALSE(fsm.isBottomHolding());
}

// 17. End-to-End Multi-Step BGA Reflow Profile Full Fast-Forward Simulation
static void test_fsm_end_to_end_600s_simulation() {
    config::MachineSettings settings;
    settings.settleTimeS = 1;
    settings.holdLowTolerance = 5.0f;
    settings.holdHighTolerance = 5.0f;
    settings.coolingSafeTemp = 80.0f;
    settings.fanCoolingDurationS = 1;
    settings.fanCoolingDelayS = 0;
    output::OutputManager outputs;
    pid::PIDController topPid(5.0f, 0.2f, 1.0f);
    pid::PIDController botPid(5.0f, 0.2f, 1.0f);
    topPid.begin();
    botPid.begin();
    topPid.setAutomatic(true);
    botPid.setAutomatic(true);

    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);
    sim::ThermalSimulator sim;
    sim.reset(25.0f);

    // Standard Lead-Free BGA Multi-Step Profile
    config::ReflowProfile prof;
    prof.name = "SAC305 Deep Simulation";
    prof.stepsBottom.push_back({150.0f, 3, 20.0f}); // Fast Preheat step
    prof.stepsTop.push_back({180.0f, 2, 20.0f});    // Soak step
    prof.stepsTop.push_back({230.0f, 2, 20.0f});    // Peak Reflow step

    // Phase 1: PREHEAT
    TEST_ASSERT_TRUE(fsm.startPreheat(prof));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::PREHEAT), static_cast<uint8_t>(fsm.getState()));

    // Run until preheat completes
    for (int i = 0; i < 2000 && !fsm.isPreheatDone(); ++i) {
        fsm.update(sim.getTopTemperature(), sim.getBottomTemperature(), DT_MS);
        botPid.compute();
        topPid.compute();
        sim.update(topPid.getOutput(), botPid.getOutput(), fsm.getFanEffective(), DT_MS);
    }
    TEST_ASSERT_TRUE(fsm.isPreheatDone());

    // Phase 2: Start Reflow (SOAK & REFLOW)
    TEST_ASSERT_TRUE(fsm.startReflow());
    const auto st = static_cast<uint8_t>(fsm.getState());
    TEST_ASSERT_TRUE(st == static_cast<uint8_t>(fsm::ReflowState::SOAK) ||
                     st == static_cast<uint8_t>(fsm::ReflowState::REFLOW));

    // Run through SOAK, REFLOW, COOLING until DONE
    for (int i = 0; i < 8000 && fsm.getState() != fsm::ReflowState::DONE; ++i) {
        fsm.update(sim.getTopTemperature(), sim.getBottomTemperature(), DT_MS);
        botPid.compute();
        topPid.compute();
        sim.update(topPid.getOutput(), botPid.getOutput(), fsm.getFanEffective(), DT_MS);
    }

    // Must successfully finish in DONE state
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::DONE), static_cast<uint8_t>(fsm.getState()));
    TEST_ASSERT_EQUAL_STRING("DONE", fsm.getStateString());
    TEST_ASSERT_TRUE(fsm.getElapsedSec() > 0);
}

// 18. Hardware Inhibit Invariant Guard Test
static void test_fsm_inhibit_forces_fault() {
    config::MachineSettings settings;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    config::ReflowProfile prof;
    prof.stepsBottom.push_back({100.0f, 30, 1.0f});
    prof.stepsTop.push_back({150.0f, 30, 1.0f});

    // 1. Inhibit active -> startPreheat rejected
    outputs.setInhibit(true);
    TEST_ASSERT_FALSE(fsm.startPreheat(prof));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::IDLE), static_cast<uint8_t>(fsm.getState()));

    // 2. Release inhibit -> startPreheat accepted
    outputs.setInhibit(false);
    TEST_ASSERT_TRUE(fsm.startPreheat(prof));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::PREHEAT), static_cast<uint8_t>(fsm.getState()));

    // 3. Inhibit externally engaged (e.g. by SafetyWatchdog) -> update() forces FAULT immediately
    outputs.setInhibit(true);
    fsm.update(25.0f, 25.0f, DT_MS);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::FAULT), static_cast<uint8_t>(fsm.getState()));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, fsm.getTopSetpoint());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, fsm.getBottomSetpoint());

    // 4. Reset fault -> restores IDLE and clears inhibit
    fsm.resetFault();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::IDLE), static_cast<uint8_t>(fsm.getState()));
    TEST_ASSERT_FALSE(outputs.isInhibited());
}

// 19. Top-Only Profile Execution Test (Bottom channel disabled)
static void test_fsm_top_only_profile() {
    config::MachineSettings settings;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    config::ReflowProfile topProf;
    topProf.name = "Top Only Rework";
    topProf.stepsTop.push_back({200.0f, 30, 1.0f});

    TEST_ASSERT_TRUE(fsm.startPreheat(topProf));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::PREHEAT), static_cast<uint8_t>(fsm.getState()));
    TEST_ASSERT_TRUE(fsm.isPreheatDone()); // Immediately ready because bottom preheat is bypassed
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, fsm.getBottomSetpoint());

    // Start reflow directly
    TEST_ASSERT_TRUE(fsm.startReflow());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::SOAK), static_cast<uint8_t>(fsm.getState()));
}

// 20. Bottom-Only Profile Execution Test (Top channel disabled)
static void test_fsm_bottom_only_profile() {
    config::MachineSettings settings;
    settings.settleTimeS = 1;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    config::ReflowProfile botProf;
    botProf.name = "Preheat Plate Bake";
    botProf.stepsBottom.push_back({100.0f, 1, 0.0f});

    TEST_ASSERT_TRUE(fsm.startPreheat(botProf));
    TEST_ASSERT_FALSE(fsm.isPreheatDone());

    for (int i = 0; i < 50 && !fsm.isPreheatDone(); ++i) {
        fsm.update(25.0f, 100.0f, DT_MS);
    }
    TEST_ASSERT_TRUE(fsm.isPreheatDone());

    // Start reflow on bottom-only profile transitions directly to COOLING
    TEST_ASSERT_TRUE(fsm.startReflow());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::COOLING), static_cast<uint8_t>(fsm.getState()));
}

// 21. Emergency Cooling Activation on NaN or Inf Sensor Fault Test
static void test_fsm_fault_emergency_cooling_on_nan() {
    config::MachineSettings settings;
    settings.coolingSafeTemp = 45.0f;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    // Trigger fault with NaN top sensor (e.g. broken thermocouple)
    fsm.triggerFault(NAN, 30.0f, "Sensor Broken NaN");
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::FAULT), static_cast<uint8_t>(fsm.getState()));
    TEST_ASSERT_TRUE(outputs.isInhibited());
    TEST_ASSERT_TRUE(fsm.getFanEffective()); // Must engage fan defensively

    fsm.resetFault();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::IDLE), static_cast<uint8_t>(fsm.getState()));

    // Trigger fault with Inf bottom sensor
    fsm.triggerFault(30.0f, INFINITY, "Sensor Broken Inf");
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::FAULT), static_cast<uint8_t>(fsm.getState()));
    TEST_ASSERT_TRUE(outputs.isInhibited());
    TEST_ASSERT_TRUE(fsm.getFanEffective());
}

// 22. Inhibit Rejection on Start Preheat Test
static void test_fsm_start_preheat_reject_during_inhibit() {
    config::MachineSettings settings;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    config::ReflowProfile prof;
    prof.stepsBottom.push_back({100.0f, 10, 1.0f});

    outputs.setInhibit(true);
    TEST_ASSERT_FALSE(fsm.startPreheat(prof));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::IDLE), static_cast<uint8_t>(fsm.getState()));
}

// 23. Inhibit Rejection on Start Reflow Test
static void test_fsm_start_reflow_reject_during_inhibit() {
    config::MachineSettings settings;
    settings.settleTimeS = 1;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    config::ReflowProfile prof;
    prof.stepsBottom.push_back({150.0f, 1, 0.0f});
    prof.stepsTop.push_back({220.0f, 1, 0.0f});

    TEST_ASSERT_TRUE(fsm.startPreheat(prof));
    for (int i = 0; i < 50 && !fsm.isPreheatDone(); ++i) {
        fsm.update(25.0f, 150.0f, DT_MS);
    }
    TEST_ASSERT_TRUE(fsm.isPreheatDone());

    outputs.setInhibit(true);
    TEST_ASSERT_FALSE(fsm.startReflow());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::PREHEAT), static_cast<uint8_t>(fsm.getState()));
}

// 24. Inhibit Rejection on Start Autotune Test
static void test_fsm_start_autotune_reject_during_inhibit() {
    config::MachineSettings settings;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    outputs.setInhibit(true);
    TEST_ASSERT_FALSE(fsm.startAutotune(true, 150.0f));
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::IDLE), static_cast<uint8_t>(fsm.getState()));
}

// 25. Downward Step Settle Approach Threshold Test
static void test_fsm_downward_step_settle_approach() {
    config::MachineSettings settings;
    settings.settleTimeS = 5;
    settings.holdLowTolerance = 2.0f;
    settings.holdHighTolerance = 2.0f;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    config::ReflowProfile prof;
    prof.stepsBottom.push_back({30.0f, 10, 0.0f}); // Target: 30°C

    // 1. Establish pre-existing baseline temperature at 50°C in IDLE
    fsm.update(25.0f, 50.0f, 200);

    // 2. Start Preheat (downward step: 50°C -> 30°C)
    TEST_ASSERT_TRUE(fsm.startPreheat(prof));

    // 3. First tick at 50°C: Target is 30°C, delta = 20°C (> 5°C threshold)
    // Settle badge must NOT be displayed while far above target
    fsm.update(25.0f, 50.0f, 200);
    TEST_ASSERT_FALSE(fsm.isBottomSettling());
    TEST_ASSERT_EQUAL_UINT32(0, fsm.getBotSettleRemainSec());

    // 4. Temperature drops to 40°C: delta = 10°C (> 5°C threshold) -> still not settling
    fsm.update(25.0f, 40.0f, 200);
    TEST_ASSERT_FALSE(fsm.isBottomSettling());
    TEST_ASSERT_EQUAL_UINT32(0, fsm.getBotSettleRemainSec());

    // 5. Temperature enters approach threshold at 34°C: delta = 4°C (<= 5°C threshold)
    // Settle badge must now appear shortly before reaching target
    fsm.update(25.0f, 34.0f, 200);
    TEST_ASSERT_TRUE(fsm.isBottomSettling());

    // 6. Temperature reaches target 30°C (inside [28°C, 32°C] tolerance window)
    fsm.update(25.0f, 30.0f, 200);
    TEST_ASSERT_TRUE(fsm.isBottomSettling());
}

// 30. Canonical State Predicates SSOT Test
static void test_fsm_state_predicates_ssot() {
    using fsm::ReflowState;

    // 1. canStartPreheat: IDLE only (COOLING is locked)
    TEST_ASSERT_TRUE(fsm::canStartPreheat(ReflowState::IDLE));
    TEST_ASSERT_FALSE(fsm::canStartPreheat(ReflowState::COOLING));
    TEST_ASSERT_FALSE(fsm::canStartPreheat(ReflowState::PREHEAT));
    TEST_ASSERT_FALSE(fsm::canStartPreheat(ReflowState::SOAK));
    TEST_ASSERT_FALSE(fsm::canStartPreheat(ReflowState::REFLOW));
    TEST_ASSERT_FALSE(fsm::canStartPreheat(ReflowState::DONE));
    TEST_ASSERT_FALSE(fsm::canStartPreheat(ReflowState::FAULT));
    TEST_ASSERT_FALSE(fsm::canStartPreheat(ReflowState::AUTOTUNE));
    TEST_ASSERT_FALSE(fsm::canStartPreheat(ReflowState::BACKUP));

    // 2. canStartReflow: IDLE or PREHEAT with preheatDone
    TEST_ASSERT_TRUE(fsm::canStartReflow(ReflowState::IDLE, false));
    TEST_ASSERT_TRUE(fsm::canStartReflow(ReflowState::PREHEAT, true));
    TEST_ASSERT_FALSE(fsm::canStartReflow(ReflowState::PREHEAT, false));
    TEST_ASSERT_FALSE(fsm::canStartReflow(ReflowState::SOAK, true));
    TEST_ASSERT_FALSE(fsm::canStartReflow(ReflowState::REFLOW, true));
    TEST_ASSERT_FALSE(fsm::canStartReflow(ReflowState::DONE, true));
    TEST_ASSERT_FALSE(fsm::canStartReflow(ReflowState::FAULT, true));

    // 3. canStartAutotune: IDLE only
    TEST_ASSERT_TRUE(fsm::canStartAutotune(ReflowState::IDLE));
    TEST_ASSERT_FALSE(fsm::canStartAutotune(ReflowState::PREHEAT));
    TEST_ASSERT_FALSE(fsm::canStartAutotune(ReflowState::COOLING));
    TEST_ASSERT_FALSE(fsm::canStartAutotune(ReflowState::DONE));
    TEST_ASSERT_FALSE(fsm::canStartAutotune(ReflowState::FAULT));

    // 4. canSkipStep: PREHEAT (while !preheatDone), SOAK, REFLOW, COOLING
    TEST_ASSERT_TRUE(fsm::canSkipStep(ReflowState::PREHEAT, false));
    TEST_ASSERT_FALSE(fsm::canSkipStep(ReflowState::PREHEAT, true));
    TEST_ASSERT_TRUE(fsm::canSkipStep(ReflowState::SOAK));
    TEST_ASSERT_TRUE(fsm::canSkipStep(ReflowState::REFLOW));
    TEST_ASSERT_TRUE(fsm::canSkipStep(ReflowState::COOLING));
    TEST_ASSERT_FALSE(fsm::canSkipStep(ReflowState::IDLE));
    TEST_ASSERT_FALSE(fsm::canSkipStep(ReflowState::DONE));
    TEST_ASSERT_FALSE(fsm::canSkipStep(ReflowState::FAULT));
    TEST_ASSERT_FALSE(fsm::canSkipStep(ReflowState::AUTOTUNE));

    // 5. canEnterBackup: IDLE, DONE, BACKUP
    TEST_ASSERT_TRUE(fsm::canEnterBackup(ReflowState::IDLE));
    TEST_ASSERT_TRUE(fsm::canEnterBackup(ReflowState::DONE));
    TEST_ASSERT_TRUE(fsm::canEnterBackup(ReflowState::BACKUP));
    TEST_ASSERT_FALSE(fsm::canEnterBackup(ReflowState::PREHEAT));
    TEST_ASSERT_FALSE(fsm::canEnterBackup(ReflowState::SOAK));
    TEST_ASSERT_FALSE(fsm::canEnterBackup(ReflowState::REFLOW));
    TEST_ASSERT_FALSE(fsm::canEnterBackup(ReflowState::COOLING));
    TEST_ASSERT_FALSE(fsm::canEnterBackup(ReflowState::AUTOTUNE));

    // 6. isProcessActive: PREHEAT, SOAK, REFLOW, COOLING, AUTOTUNE
    TEST_ASSERT_TRUE(fsm::isProcessActive(ReflowState::PREHEAT));
    TEST_ASSERT_TRUE(fsm::isProcessActive(ReflowState::SOAK));
    TEST_ASSERT_TRUE(fsm::isProcessActive(ReflowState::REFLOW));
    TEST_ASSERT_TRUE(fsm::isProcessActive(ReflowState::COOLING));
    TEST_ASSERT_TRUE(fsm::isProcessActive(ReflowState::AUTOTUNE));
    TEST_ASSERT_FALSE(fsm::isProcessActive(ReflowState::IDLE));
    TEST_ASSERT_FALSE(fsm::isProcessActive(ReflowState::DONE));
    TEST_ASSERT_FALSE(fsm::isProcessActive(ReflowState::FAULT));
    TEST_ASSERT_FALSE(fsm::isProcessActive(ReflowState::BACKUP));

    // 7. isModificationAllowed: IDLE, BACKUP, FAULT (DONE and active processes blocked)
    TEST_ASSERT_TRUE(fsm::isModificationAllowed(ReflowState::IDLE));
    TEST_ASSERT_FALSE(fsm::isModificationAllowed(ReflowState::DONE));
    TEST_ASSERT_TRUE(fsm::isModificationAllowed(ReflowState::BACKUP));
    TEST_ASSERT_TRUE(fsm::isModificationAllowed(ReflowState::FAULT));
    TEST_ASSERT_FALSE(fsm::isModificationAllowed(ReflowState::PREHEAT));
    TEST_ASSERT_FALSE(fsm::isModificationAllowed(ReflowState::SOAK));
    TEST_ASSERT_FALSE(fsm::isModificationAllowed(ReflowState::REFLOW));
    TEST_ASSERT_FALSE(fsm::isModificationAllowed(ReflowState::COOLING));
    TEST_ASSERT_FALSE(fsm::isModificationAllowed(ReflowState::AUTOTUNE));

    // 8. Test FSM member methods in initial IDLE state
    config::MachineSettings settings;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    TEST_ASSERT_TRUE(fsm.canStartPreheat());
    TEST_ASSERT_TRUE(fsm.canStartReflow());
    TEST_ASSERT_TRUE(fsm.canStartAutotune());
    TEST_ASSERT_FALSE(fsm.canSkipStep());
    TEST_ASSERT_TRUE(fsm.canEnterBackup());
    TEST_ASSERT_TRUE(fsm.isModificationAllowed());
    TEST_ASSERT_FALSE(fsm.isProcessActiveState());

    // 8. Test skipStep() during COOLING transitions directly to DONE
    config::ReflowProfile prof;
    prof.name = "Test";
    prof.stepsBottom.push_back({100.0f, 10});
    TEST_ASSERT_TRUE(fsm.startPreheat(prof));
    fsm.stop(); // Transitions to COOLING
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ReflowState::COOLING), static_cast<uint8_t>(fsm.getState()));
    TEST_ASSERT_TRUE(fsm.canSkipStep());
    fsm.skipStep();
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ReflowState::DONE), static_cast<uint8_t>(fsm.getState()));
    TEST_ASSERT_FALSE(fsm.canSkipStep());
}

// 31. Preheat Hold Timeout Test
static void test_fsm_preheat_hold_timeout() {
    config::MachineSettings settings;
    settings.preheatHoldTimeoutMin = 1; // 1 minute timeout for test
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    config::ReflowProfile prof;
    prof.name = "TimeoutProfile";
    prof.stepsBottom.push_back({100.0f, 5, 2.0f});

    TEST_ASSERT_TRUE(fsm.startPreheat(prof));
    // Skip to preheat hold
    fsm.skipStep();
    TEST_ASSERT_TRUE(fsm.isPreheatDone());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::PREHEAT), static_cast<uint8_t>(fsm.getState()));

    // Tick 59 seconds (59,000 ms) -> must still be holding
    fsm.update(25.0f, 100.0f, 59000);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::PREHEAT), static_cast<uint8_t>(fsm.getState()));

    // Tick 2 more seconds (2,000 ms, total 61s > 60s) -> must transition to COOLING!
    fsm.update(25.0f, 100.0f, 2000);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::COOLING), static_cast<uint8_t>(fsm.getState()));

    // Test with timeout disabled (0 = off)
    settings.preheatHoldTimeoutMin = 0;
    fsm::ReflowFSM fsmNoTimeout(settings, outputs, topPid, botPid);
    TEST_ASSERT_TRUE(fsmNoTimeout.startPreheat(prof));
    fsmNoTimeout.skipStep();
    TEST_ASSERT_TRUE(fsmNoTimeout.isPreheatDone());
    // Tick 1 hour (3,600,000 ms) -> must remain in PREHEAT
    fsmNoTimeout.update(25.0f, 100.0f, 3600000);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::PREHEAT),
                            static_cast<uint8_t>(fsmNoTimeout.getState()));
}

// 32. Skip Final Bottom Step Ramping Test (No Instant Setpoint Jump)
static void test_fsm_skip_final_bottom_step_ramps_smoothly() {
    config::MachineSettings settings;
    output::OutputManager outputs;
    pid::PIDController topPid;
    pid::PIDController botPid;
    fsm::ReflowFSM fsm(settings, outputs, topPid, botPid);

    config::ReflowProfile prof;
    prof.name = "SmoothSkipProfile";
    // 1-step profile: Ramp from 25°C to 150°C at 1.0°C/s, hold 60s
    prof.stepsBottom.push_back({150.0f, 60, 1.0f});

    // Initial temperature at 25°C
    fsm.update(25.0f, 25.0f, DT_MS);
    TEST_ASSERT_TRUE(fsm.startPreheat(prof));
    TEST_ASSERT_EQUAL_FLOAT(25.0f, fsm.getBottomSetpoint());

    // User skips final step while still in early ramp phase
    fsm.skipStep();

    // Immediately enters PREHEAT_DONE as requested!
    TEST_ASSERT_TRUE(fsm.isPreheatDone());
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(fsm::ReflowState::PREHEAT), static_cast<uint8_t>(fsm.getState()));

    // But setpoint must NOT jump to 150°C! It starts at 25.0°C and ramps smoothly!
    TEST_ASSERT_EQUAL_FLOAT(25.0f, fsm.getBottomSetpoint());

    // Update by 1 second (1000 ms) at 1.0°C/s -> setpoint must increase to ~26°C, NOT 150°C
    fsm.update(25.0f, 25.0f, 1000);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 26.0f, fsm.getBottomSetpoint());

    // Advance ramp until 150°C plateau is reached
    while (fsm.getBottomSetpoint() < 150.0f) {
        fsm.update(25.0f, 150.0f, 1000);
    }

    // Now setpoint is holding at 150°C
    TEST_ASSERT_EQUAL_FLOAT(150.0f, fsm.getBottomSetpoint());
    TEST_ASSERT_TRUE(fsm.isPreheatDone());
}

// ============================================================================
// TEST RUNNER ENTRY POINT
// ============================================================================

void run_fsm_tests() {
    RUN_TEST(test_fsm_initial_state);
    RUN_TEST(test_fsm_start_preheat);
    RUN_TEST(test_fsm_stop);
    RUN_TEST(test_fsm_overrides);
    RUN_TEST(test_fsm_full_profile_simulation);
    RUN_TEST(test_fsm_pid_library_gain_scheduling);
    RUN_TEST(test_fsm_tal_accumulation);
    RUN_TEST(test_fsm_fault_and_reset);
    RUN_TEST(test_fsm_skip_step);
    RUN_TEST(test_fsm_settle_gate_deduction);
    RUN_TEST(test_fsm_buzzer_pulse_behavior);
    RUN_TEST(test_fsm_autotune_state_transition);
    RUN_TEST(test_fsm_autotune_pid_lib_full_new_point_omitted);
    RUN_TEST(test_fsm_autotune_pid_lib_full_existing_point_updated);
    RUN_TEST(test_fsm_autotune_pid_lib_tolerance_boundaries);
    RUN_TEST(test_fsm_autotune_pid_lib_append_and_sort);
    RUN_TEST(test_fsm_backup_state_lock);
    RUN_TEST(test_fsm_empty_profile_rejection);
    RUN_TEST(test_fsm_emergency_stop_under_power);
    RUN_TEST(test_fsm_tolerance_excursion_pause);
    RUN_TEST(test_fsm_end_to_end_600s_simulation);
    RUN_TEST(test_fsm_inhibit_forces_fault);
    RUN_TEST(test_fsm_top_only_profile);
    RUN_TEST(test_fsm_bottom_only_profile);
    RUN_TEST(test_fsm_fault_emergency_cooling_on_nan);
    RUN_TEST(test_fsm_start_preheat_reject_during_inhibit);
    RUN_TEST(test_fsm_start_reflow_reject_during_inhibit);
    RUN_TEST(test_fsm_start_autotune_reject_during_inhibit);
    RUN_TEST(test_fsm_downward_step_settle_approach);
    RUN_TEST(test_fsm_state_predicates_ssot);
    RUN_TEST(test_fsm_preheat_hold_timeout);
    RUN_TEST(test_fsm_skip_final_bottom_step_ramps_smoothly);
}
