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
 * @file test_output.cpp
 * @brief Unit tests for output manager and DZC SSR modulator.
 *
 * Tests cover:
 *  1. SsrModulator 0% power / OFF state
 *  2. SsrModulator 100% power / continuous ON state
 *  3. SsrModulator power clamping [0..100%]
 *  4. SsrModulator 50 Hz / 60 Hz slot duration
 *  5. SsrModulator Bresenham PDM distribution (50%, 25%, 1%)
 *  6. OutputManager channel initialization and default OFF state
 *  7. OutputManager SSR, Fan, Lamp, and Buzzer state controls
 *  8. OutputManager Safety Inhibit lockout override
 *  9. OutputManager static channel polarity configuration (Active-HIGH / Active-LOW)
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#include "output/buzzer_player.hpp"
#include "output/output_manager.hpp"
#include "output/ssr_modulator.hpp"
#include "unity.h"
#include <limits>

// 1. Zero Power Test
static void test_ssr_modulator_zero() {
    output::SsrModulator mod;
    mod.begin(50U, 0U);
    mod.setPower(0.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, mod.getPower());
    TEST_ASSERT_EQUAL_UINT16(0U, mod.getTargetPermille());
    const uint64_t baseUs = static_cast<uint64_t>(esp_timer_get_time()) + 100'000ULL;
    mod.updateAtUs(baseUs);
    TEST_ASSERT_FALSE(mod.getState());
}

// 2. Full Power Test
static void test_ssr_modulator_hundred() {
    output::SsrModulator mod;
    mod.begin(50U, 0U);
    mod.setPower(100.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, mod.getPower());
    TEST_ASSERT_EQUAL_UINT16(1000U, mod.getTargetPermille());
    const uint64_t baseUs = static_cast<uint64_t>(esp_timer_get_time()) + 100'000ULL;
    mod.updateAtUs(baseUs);
    TEST_ASSERT_TRUE(mod.getState());
}

// 3. Power Clamping Test
static void test_ssr_modulator_clamping() {
    output::SsrModulator mod;
    mod.setPower(-25.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, mod.getPower());
    TEST_ASSERT_EQUAL_UINT16(0U, mod.getTargetPermille());
    mod.setPower(150.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, mod.getPower());
    TEST_ASSERT_EQUAL_UINT16(1000U, mod.getTargetPermille());
}

// 4. Mains Frequency Slot Duration Test (50 Hz -> 40 ms, 60 Hz -> 50 ms)
static void test_ssr_modulator_mains_frequency() {
    output::SsrModulator mod(50U);
    TEST_ASSERT_EQUAL_UINT8(50U, mod.getMainsFrequencyHz());
    TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(output::DZC_SLOT_50HZ_US),
                             static_cast<uint32_t>(mod.getSlotDurationUs()));

    mod.setMainsFrequencyHz(60U);
    TEST_ASSERT_EQUAL_UINT8(60U, mod.getMainsFrequencyHz());
    TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(output::DZC_SLOT_60HZ_US),
                             static_cast<uint32_t>(mod.getSlotDurationUs()));

    // Invalid frequency falls back to 50 Hz
    mod.setMainsFrequencyHz(45U);
    TEST_ASSERT_EQUAL_UINT8(50U, mod.getMainsFrequencyHz());
    TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(output::DZC_SLOT_50HZ_US),
                             static_cast<uint32_t>(mod.getSlotDurationUs()));
}

// 5. Bresenham PDM Distribution Test (50%, 25%, 1%)
static void test_ssr_modulator_bresenham_distribution() {
    output::SsrModulator mod;
    mod.begin(50U, 0U);
    uint64_t tUs = static_cast<uint64_t>(esp_timer_get_time());

    // 50% -> alternating 0, 1, 0, 1
    mod.setPower(50.0f);
    int onCount50 = 0;
    for (int i = 0; i < 10; ++i) {
        tUs += output::DZC_SLOT_50HZ_US;
        mod.updateAtUs(tUs);
        onCount50 += mod.getState() ? 1 : 0;
    }
    TEST_ASSERT_EQUAL_INT(5, onCount50);

    // 25% -> 1 ON in every 4 slots
    mod.begin(50U, 0U);
    tUs = static_cast<uint64_t>(esp_timer_get_time());
    mod.setPower(25.0f);
    int onCount25 = 0;
    for (int i = 0; i < 20; ++i) {
        tUs += output::DZC_SLOT_50HZ_US;
        mod.updateAtUs(tUs);
        onCount25 += mod.getState() ? 1 : 0;
    }
    TEST_ASSERT_EQUAL_INT(5, onCount25);

    // 1% (10 permille) -> 1 ON in 100 slots (no minimum-pulse cutoff!)
    mod.begin(50U, 0U);
    tUs = static_cast<uint64_t>(esp_timer_get_time());
    mod.setPower(1.0f);
    int onCount1 = 0;
    for (int i = 0; i < 100; ++i) {
        tUs += output::DZC_SLOT_50HZ_US;
        mod.updateAtUs(tUs);
        onCount1 += mod.getState() ? 1 : 0;
    }
    TEST_ASSERT_EQUAL_INT(1, onCount1);
}

// 6. Controller Reset Test
static void test_ssr_modulator_reset() {
    output::SsrModulator mod;
    mod.begin(50U, 0U);
    mod.setPower(100.0f);
    mod.updateAtUs(static_cast<uint64_t>(esp_timer_get_time()) + output::DZC_SLOT_50HZ_US);
    TEST_ASSERT_TRUE(mod.getState());

    mod.reset();
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, mod.getPower());
    TEST_ASSERT_FALSE(mod.getState());
}

// 7. Safety Inhibit Lockout Test
static void test_output_safety_inhibit() {
    output::OutputManager out;
    out.setInhibit(true);
    TEST_ASSERT_TRUE(out.isInhibited());
    out.setSsrTop(true);
    out.setSsrBottom(true);
    TEST_ASSERT_FALSE(out.getSsrTopState());
    TEST_ASSERT_FALSE(out.getSsrBottomState());
    out.setInhibit(false);
    TEST_ASSERT_FALSE(out.isInhibited());
}

// 8. Auxiliary Channel States Test
static void test_output_auxiliary_channels() {
    output::OutputManager out;

    // Initial state check
    TEST_ASSERT_FALSE(out.getFanState());
    TEST_ASSERT_FALSE(out.getLampState());
    TEST_ASSERT_FALSE(out.getBuzzerState());

    // Toggle Fan
    out.setFan(true);
    TEST_ASSERT_TRUE(out.getFanState());
    out.setFan(false);
    TEST_ASSERT_FALSE(out.getFanState());

    // Toggle Lamp
    out.setLamp(true);
    TEST_ASSERT_TRUE(out.getLampState());
    out.setLamp(false);
    TEST_ASSERT_FALSE(out.getLampState());

    // Toggle Buzzer
    out.setBuzzer(true);
    TEST_ASSERT_TRUE(out.getBuzzerState());
    out.setBuzzer(false);
    TEST_ASSERT_FALSE(out.getBuzzerState());
}

// 9. Channel Polarity Test (Static OutputSystemConfig)
static void test_output_channel_polarity() {
    output::OutputSystemConfig cfg;
    cfg.fan.activeHigh = false; // Active LOW
    output::OutputManager out(cfg);
    TEST_ASSERT_TRUE(out.begin());
    out.setFan(true);
    TEST_ASSERT_TRUE(out.getFanState());
    out.setFan(false);
    TEST_ASSERT_FALSE(out.getFanState());
}

// 10. Simulation Mode Inhibit Test
static void test_output_simulation_mode() {
    output::OutputManager out;
    TEST_ASSERT_FALSE(out.isSimulationMode());

    // Initially active when commanded
    out.setSsrTop(true);
    out.setSsrBottom(true);
    TEST_ASSERT_TRUE(out.getSsrTopState());
    TEST_ASSERT_TRUE(out.getSsrBottomState());

    // Engage simulation mode -> forces SSR outputs OFF
    out.setSimulationMode(true);
    TEST_ASSERT_TRUE(out.isSimulationMode());
    TEST_ASSERT_FALSE(out.getSsrTopState());
    TEST_ASSERT_FALSE(out.getSsrBottomState());

    // New commands while in simulation mode remain suppressed
    out.setSsrTop(true);
    out.setSsrBottom(true);
    TEST_ASSERT_FALSE(out.getSsrTopState());
    TEST_ASSERT_FALSE(out.getSsrBottomState());

    // Disengage simulation mode -> restore normal actuation
    out.setSimulationMode(false);
    TEST_ASSERT_FALSE(out.isSimulationMode());
    out.setSsrTop(true);
    out.setSsrBottom(true);
    TEST_ASSERT_TRUE(out.getSsrTopState());
    TEST_ASSERT_TRUE(out.getSsrBottomState());
}

// 11. SsrModulator NaN Safety Test
static void test_ssr_modulator_nan_safety() {
    output::SsrModulator mod;
    mod.begin(50U, 0U);
    mod.setPower(50.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 50.0f, mod.getPower());

    // Inject IEEE 754 quiet_NaN -> must force power to 0.0% immediately
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    mod.setPower(qnan);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, mod.getPower());
    mod.updateAtUs(static_cast<uint64_t>(esp_timer_get_time()) + output::DZC_SLOT_50HZ_US);
    TEST_ASSERT_FALSE(mod.getState());
}

// 12. SsrModulator Infinity Safety Test
static void test_ssr_modulator_inf_safety() {
    output::SsrModulator mod;
    mod.begin(50U, 0U);
    mod.setPower(50.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 50.0f, mod.getPower());

    const float posInf = std::numeric_limits<float>::infinity();
    mod.setPower(posInf);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, mod.getPower());
    mod.updateAtUs(static_cast<uint64_t>(esp_timer_get_time()) + output::DZC_SLOT_50HZ_US);
    TEST_ASSERT_FALSE(mod.getState());

    const float negInf = -std::numeric_limits<float>::infinity();
    mod.setPower(negInf);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, mod.getPower());
    mod.updateAtUs(static_cast<uint64_t>(esp_timer_get_time()) + (2ULL * output::DZC_SLOT_50HZ_US));
    TEST_ASSERT_FALSE(mod.getState());
}

// 13. Output System Configuration Validation Test
static void test_output_system_config_validation() {
    output::OutputSystemConfig cfg;
    TEST_ASSERT_TRUE(cfg.validate());

    // Test PSRAM Pin Overlap (GPIO 35-42)
    output::OutputSystemConfig psramConflictCfg = cfg;
    psramConflictCfg.ssrTop.pin = GPIO_NUM_36;
    TEST_ASSERT_FALSE(psramConflictCfg.validate());

    // Test Pin Collision between channels
    output::OutputSystemConfig collisionCfg = cfg;
    collisionCfg.lamp.pin = collisionCfg.fan.pin;
    TEST_ASSERT_FALSE(collisionCfg.validate());

    // OutputManager with conflicting config fails begin() and engages hardware inhibit
    output::OutputManager invalidMgr(collisionCfg);
    TEST_ASSERT_FALSE(invalidMgr.begin());
    TEST_ASSERT_TRUE(invalidMgr.isInhibited());
}

// 14. OutputManager Lifecycle and Channel Begin Test
static void test_output_manager_begin_lifecycle() {
    output::OutputManager out;
    TEST_ASSERT_TRUE(out.begin());

    // Verify all channels start OFF
    TEST_ASSERT_FALSE(out.getSsrTopState());
    TEST_ASSERT_FALSE(out.getSsrBottomState());
    TEST_ASSERT_FALSE(out.getFanState());
    TEST_ASSERT_FALSE(out.getLampState());
    TEST_ASSERT_FALSE(out.getBuzzerState());
}

// 15. Static Channel Polarity Configuration Across All Channels Test
static void test_output_channel_polarity_all_channels() {
    output::OutputSystemConfig cfg;
    cfg.ssrTop.activeHigh = true;
    cfg.ssrBottom.activeHigh = false;
    cfg.fan.activeHigh = false;
    cfg.lamp.activeHigh = false;
    cfg.buzzer.activeHigh = false;
    output::OutputManager out(cfg);
    TEST_ASSERT_TRUE(out.begin());

    out.setSsrTop(true);
    TEST_ASSERT_TRUE(out.getSsrTopState());

    out.setSsrBottom(true);
    TEST_ASSERT_TRUE(out.getSsrBottomState());

    out.setFan(true);
    TEST_ASSERT_TRUE(out.getFanState());

    out.setLamp(true);
    TEST_ASSERT_TRUE(out.getLampState());

    out.setBuzzer(true);
    TEST_ASSERT_TRUE(out.getBuzzerState());
}

// 16. Buzzer Rhythmic Pattern & Master Enable Test
static void test_output_buzzer_patterns() {
    output::OutputManager out;
    output::BuzzerPlayer player(out);
    TEST_ASSERT_TRUE(player.isEnabled());

    // 1. Verify PREHEAT_DONE pattern: 100ms ON, 80ms OFF, 200ms ON
    player.play(output::BuzzerPattern::PREHEAT_DONE);
    TEST_ASSERT_TRUE(player.isPlaying());
    TEST_ASSERT_TRUE(out.getBuzzerState());

    player.update(100); // 100ms elapsed -> transitions to OFF
    TEST_ASSERT_TRUE(player.isPlaying());
    TEST_ASSERT_FALSE(out.getBuzzerState());

    player.update(80); // 80ms elapsed -> transitions to ON
    TEST_ASSERT_TRUE(player.isPlaying());
    TEST_ASSERT_TRUE(out.getBuzzerState());

    player.update(200); // 200ms elapsed -> pattern finishes, OFF
    TEST_ASSERT_FALSE(player.isPlaying());
    TEST_ASSERT_FALSE(out.getBuzzerState());

    // 2. Verify CLICK pattern: 40ms ON
    player.play(output::BuzzerPattern::CLICK);
    TEST_ASSERT_TRUE(player.isPlaying());
    TEST_ASSERT_TRUE(out.getBuzzerState());
    player.update(40);
    TEST_ASSERT_FALSE(player.isPlaying());
    TEST_ASSERT_FALSE(out.getBuzzerState());

    // 3. Verify Master Silence Inhibit (hardwareBuzzerEnabled = false)
    player.setEnabled(false);
    TEST_ASSERT_FALSE(player.isEnabled());
    player.play(output::BuzzerPattern::PREHEAT_DONE);
    TEST_ASSERT_FALSE(player.isPlaying());
    TEST_ASSERT_FALSE(out.getBuzzerState());

    // Re-enable master buzzer
    player.setEnabled(true);
    TEST_ASSERT_TRUE(player.isEnabled());

    // 4. Verify Immediate Cancellation via stop()
    player.play(output::BuzzerPattern::REFLOW_DONE);
    TEST_ASSERT_TRUE(player.isPlaying());
    TEST_ASSERT_TRUE(out.getBuzzerState());
    player.stop();
    TEST_ASSERT_FALSE(player.isPlaying());
    TEST_ASSERT_FALSE(out.getBuzzerState());
}

// 17. Phase Staggering Test (Top 0 vs Bottom 500 permille at 50% never overlap)
static void test_ssr_modulator_phase_staggering() {
    output::SsrModulator top;
    output::SsrModulator bottom;
    top.begin(50U, 0U);
    bottom.begin(50U, output::DZC_PHASE_STAGGER_HALF_PERMILLE);

    top.setPower(50.0f);
    bottom.setPower(50.0f);

    uint64_t tUs = static_cast<uint64_t>(esp_timer_get_time());
    for (int i = 0; i < 10; ++i) {
        tUs += output::DZC_SLOT_50HZ_US;
        top.updateAtUs(tUs);
        bottom.updateAtUs(tUs);
        TEST_ASSERT_TRUE(top.getState() != bottom.getState());
    }
}

// 18. Immediate Zero Cutoff Test
static void test_ssr_modulator_immediate_zero_cutoff() {
    output::SsrModulator mod;
    mod.begin(50U, 0U);
    mod.setPower(100.0f);
    mod.updateAtUs(static_cast<uint64_t>(esp_timer_get_time()) + output::DZC_SLOT_50HZ_US);
    TEST_ASSERT_TRUE(mod.getState());

    mod.setPower(0.0f);
    TEST_ASSERT_FALSE(mod.getState());
}

// 19. OutputSystemConfig Edge Cases (Out-of-range GPIO, NC, Conflicting Pulls)
static void test_output_system_config_edge_cases() {
    output::OutputSystemConfig cfg;

    // GPIO_NUM_NC disables channel and is valid
    output::OutputSystemConfig ncCfg = cfg;
    ncCfg.lamp.pin = GPIO_NUM_NC;
    TEST_ASSERT_TRUE(ncCfg.validate());

    // Out-of-range negative GPIO (other than GPIO_NUM_NC) is rejected
    output::OutputSystemConfig negCfg = cfg;
    negCfg.fan.pin = static_cast<gpio_num_t>(-2);
    TEST_ASSERT_FALSE(negCfg.validate());

    // GPIO_NUM_MAX is rejected
    output::OutputSystemConfig maxCfg = cfg;
    maxCfg.fan.pin = GPIO_NUM_MAX;
    TEST_ASSERT_FALSE(maxCfg.validate());

    // Simultaneous pull-up and pull-down is rejected
    output::OutputSystemConfig pullCfg = cfg;
    pullCfg.fan.pullDown = GPIO_PULLDOWN_ENABLE;
    pullCfg.fan.pullUp = GPIO_PULLUP_ENABLE;
    TEST_ASSERT_FALSE(pullCfg.validate());
}

// 20. SsrModulator 60 Hz Distribution & Backward Timestamp Guard
static void test_ssr_modulator_60hz_and_backward_time() {
    output::SsrModulator mod;
    mod.begin(output::MAINS_FREQ_60_HZ, 0U);
    mod.setPower(50.0f);

    uint64_t tUs = static_cast<uint64_t>(esp_timer_get_time());
    int onCount = 0;
    for (int i = 0; i < 10; ++i) {
        tUs += output::DZC_SLOT_60HZ_US;
        mod.updateAtUs(tUs);
        onCount += mod.getState() ? 1 : 0;
    }
    TEST_ASSERT_EQUAL_INT(5, onCount);

    // Backward timestamp must not underflow or crash
    const bool stateBefore = mod.getState();
    mod.updateAtUs(tUs - (10ULL * output::DZC_SLOT_60HZ_US));
    TEST_ASSERT_EQUAL(stateBefore, mod.getState());
}

// 21. BuzzerPlayer REFLOW_DONE, TIMEOUT_ALERT, and NONE Patterns (Step-by-Step)
static void test_output_buzzer_additional_patterns() {
    output::OutputManager out;
    output::BuzzerPlayer player(out);
    TEST_ASSERT_TRUE(player.begin());

    // NONE immediately stops/silences
    player.play(output::BuzzerPattern::NONE);
    TEST_ASSERT_FALSE(player.isPlaying());
    TEST_ASSERT_FALSE(out.getBuzzerState());

    // REFLOW_DONE: 120 ON, 80 OFF, 120 ON, 80 OFF, 400 ON (total 800 ms)
    player.play(output::BuzzerPattern::REFLOW_DONE);
    TEST_ASSERT_TRUE(player.isPlaying());
    TEST_ASSERT_TRUE(out.getBuzzerState());
    player.update(120U);
    TEST_ASSERT_FALSE(out.getBuzzerState());
    player.update(80U);
    TEST_ASSERT_TRUE(out.getBuzzerState());
    player.update(120U);
    TEST_ASSERT_FALSE(out.getBuzzerState());
    player.update(80U);
    TEST_ASSERT_TRUE(out.getBuzzerState());
    player.update(400U);
    TEST_ASSERT_FALSE(player.isPlaying());
    TEST_ASSERT_FALSE(out.getBuzzerState());

    // TIMEOUT_ALERT: (100 ON, 80 OFF) x3, 300 ON (total 840 ms)
    player.play(output::BuzzerPattern::TIMEOUT_ALERT);
    TEST_ASSERT_TRUE(player.isPlaying());
    TEST_ASSERT_TRUE(out.getBuzzerState());
    for (int i = 0; i < 3; ++i) {
        player.update(100U);
        TEST_ASSERT_TRUE(player.isPlaying());
        TEST_ASSERT_FALSE(out.getBuzzerState());
        player.update(80U);
        TEST_ASSERT_TRUE(player.isPlaying());
        TEST_ASSERT_TRUE(out.getBuzzerState());
    }
    player.update(300U);
    TEST_ASSERT_FALSE(player.isPlaying());
    TEST_ASSERT_FALSE(out.getBuzzerState());
}

// 22. OutputManager Emergency Shutdown & Inhibit State Reset
static void test_output_emergency_shutdown_and_inhibit_reset() {
    output::OutputManager out;
    out.setSsrTop(true);
    out.setSsrBottom(true);
    TEST_ASSERT_TRUE(out.getSsrTopState());
    TEST_ASSERT_TRUE(out.getSsrBottomState());

    out.emergencyShutdown();
    TEST_ASSERT_TRUE(out.isInhibited());
    TEST_ASSERT_FALSE(out.getSsrTopState());
    TEST_ASSERT_FALSE(out.getSsrBottomState());

    // Releasing inhibit must not resurrect stale pre-fault SSR ON states
    out.setInhibit(false);
    TEST_ASSERT_FALSE(out.isInhibited());
    TEST_ASSERT_FALSE(out.getSsrTopState());
    TEST_ASSERT_FALSE(out.getSsrBottomState());

    // Same guarantee for standard setInhibit(true)
    out.setSsrTop(true);
    out.setInhibit(true);
    out.setInhibit(false);
    TEST_ASSERT_FALSE(out.getSsrTopState());
}

// 23. OutputManager Consistent Snapshot Test
static void test_output_snapshot_consistency() {
    output::OutputManager out;
    out.setSsrTop(true);
    out.setFan(true);
    out.setLamp(true);

    const output::OutputStateSnapshot live = out.getSnapshot();
    TEST_ASSERT_TRUE(live.ssrTopOn);
    TEST_ASSERT_FALSE(live.ssrBottomOn);
    TEST_ASSERT_TRUE(live.fanOn);
    TEST_ASSERT_TRUE(live.lampOn);
    TEST_ASSERT_FALSE(live.buzzerOn);
    TEST_ASSERT_FALSE(live.inhibited);
    TEST_ASSERT_FALSE(live.simulationMode);

    out.setSimulationMode(true);
    const output::OutputStateSnapshot sim = out.getSnapshot();
    TEST_ASSERT_FALSE(sim.ssrTopOn);
    TEST_ASSERT_TRUE(sim.simulationMode);
    TEST_ASSERT_TRUE(sim.fanOn);
}

// 24. BuzzerPlayer Priority Protection (Alarm > Notification > Click)
static void test_output_buzzer_priority_protection() {
    output::OutputManager out;
    output::BuzzerPlayer player(out);

    // TIMEOUT_ALERT must not be interrupted by CLICK
    player.play(output::BuzzerPattern::TIMEOUT_ALERT);
    TEST_ASSERT_TRUE(player.isPlaying());
    player.play(output::BuzzerPattern::CLICK);
    TEST_ASSERT_TRUE(player.isPlaying());
    // At 40 ms CLICK would have ended, but TIMEOUT_ALERT (840 ms) is still playing
    player.update(100U);
    TEST_ASSERT_TRUE(player.isPlaying());
    player.update(740U);
    TEST_ASSERT_FALSE(player.isPlaying());

    // TIMEOUT_ALERT CAN interrupt an active CLICK
    player.play(output::BuzzerPattern::CLICK);
    TEST_ASSERT_TRUE(player.isPlaying());
    player.play(output::BuzzerPattern::TIMEOUT_ALERT);
    TEST_ASSERT_TRUE(player.isPlaying());
    player.update(40U);
    TEST_ASSERT_TRUE(player.isPlaying());
    player.stop();
}

// 25. SsrModulator 0.1% / 99.9% Permille Resolution & Multi-Slot Catch-Up
static void test_ssr_modulator_permille_resolution() {
    output::SsrModulator mod;
    mod.begin(output::MAINS_FREQ_50_HZ, 0U);
    mod.setPower(0.1f);
    TEST_ASSERT_EQUAL_UINT16(1U, mod.getTargetPermille());

    uint64_t tUs = static_cast<uint64_t>(esp_timer_get_time());
    int onCountMin = 0;
    for (int i = 0; i < 1000; ++i) {
        tUs += output::DZC_SLOT_50HZ_US;
        mod.updateAtUs(tUs);
        onCountMin += mod.getState() ? 1 : 0;
    }
    TEST_ASSERT_EQUAL_INT(1, onCountMin);

    mod.begin(output::MAINS_FREQ_50_HZ, 0U);
    mod.setPower(99.9f);
    TEST_ASSERT_EQUAL_UINT16(999U, mod.getTargetPermille());
    tUs = static_cast<uint64_t>(esp_timer_get_time());
    int onCountMax = 0;
    for (int i = 0; i < 1000; ++i) {
        tUs += output::DZC_SLOT_50HZ_US;
        mod.updateAtUs(tUs);
        onCountMax += mod.getState() ? 1 : 0;
    }
    TEST_ASSERT_EQUAL_INT(999, onCountMax);

    // Multi-slot jump (4 slots at 50% -> 2 ON steps, accumulator stays bounded)
    mod.begin(output::MAINS_FREQ_50_HZ, 0U);
    mod.setPower(50.0f);
    tUs = static_cast<uint64_t>(esp_timer_get_time());
    mod.updateAtUs(tUs + (4ULL * output::DZC_SLOT_50HZ_US));
    TEST_ASSERT_TRUE(mod.getState());
}

// ============================================================================
// TEST RUNNER ENTRY POINT
// ============================================================================

void run_output_tests() {
    RUN_TEST(test_ssr_modulator_zero);
    RUN_TEST(test_ssr_modulator_hundred);
    RUN_TEST(test_ssr_modulator_clamping);
    RUN_TEST(test_ssr_modulator_mains_frequency);
    RUN_TEST(test_ssr_modulator_bresenham_distribution);
    RUN_TEST(test_ssr_modulator_reset);
    RUN_TEST(test_output_safety_inhibit);
    RUN_TEST(test_output_simulation_mode);
    RUN_TEST(test_output_auxiliary_channels);
    RUN_TEST(test_output_channel_polarity);
    RUN_TEST(test_ssr_modulator_nan_safety);
    RUN_TEST(test_ssr_modulator_inf_safety);
    RUN_TEST(test_output_system_config_validation);
    RUN_TEST(test_output_manager_begin_lifecycle);
    RUN_TEST(test_output_channel_polarity_all_channels);
    RUN_TEST(test_output_buzzer_patterns);
    RUN_TEST(test_ssr_modulator_phase_staggering);
    RUN_TEST(test_ssr_modulator_immediate_zero_cutoff);
    RUN_TEST(test_output_system_config_edge_cases);
    RUN_TEST(test_ssr_modulator_60hz_and_backward_time);
    RUN_TEST(test_output_buzzer_additional_patterns);
    RUN_TEST(test_output_emergency_shutdown_and_inhibit_reset);
    RUN_TEST(test_output_snapshot_consistency);
    RUN_TEST(test_output_buzzer_priority_protection);
    RUN_TEST(test_ssr_modulator_permille_resolution);
}
