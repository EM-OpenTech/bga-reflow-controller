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
 * @brief Unit tests for output manager and burst fire SSR PWM controller.
 *
 * Tests cover:
 *  1. BurstFire 0% power / OFF state
 *  2. BurstFire 100% power / ON state
 *  3. BurstFire power clamping [0..100%]
 *  4. BurstFire window duration clamping [100..10000 ms]
 *  5. BurstFire duty cycle time calculation
 *  6. OutputManager channel initialization and default OFF state
 *  7. OutputManager SSR, Fan, Lamp, and Buzzer state controls
 *  8. OutputManager Safety Inhibit lockout override
 *  9. OutputManager runtime channel polarity reconfiguration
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

// 9. Channel Polarity Test
static void test_output_channel_polarity() {
    output::OutputManager out;
    out.setChannelPolarity(config::PinConfig::FAN, false); // Active LOW
    out.setFan(true);
    TEST_ASSERT_TRUE(out.getFanState());
    out.setChannelPolarity(config::PinConfig::FAN, true); // Active HIGH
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

// 15. Channel Polarity Reconfiguration Across All Channels Test
static void test_output_channel_polarity_all_channels() {
    output::OutputManager out;

    // Test SSR Top
    out.setSsrTop(true);
    out.setChannelPolarity(config::PinConfig::SSR_TOP, true); // Active HIGH
    TEST_ASSERT_TRUE(out.getSsrTopState());

    // Test SSR Bottom
    out.setSsrBottom(true);
    out.setChannelPolarity(config::PinConfig::SSR_BOTTOM, false); // Inverted Active LOW
    TEST_ASSERT_TRUE(out.getSsrBottomState());

    // Test Lamp
    out.setLamp(true);
    out.setChannelPolarity(config::PinConfig::LAMP, false);
    TEST_ASSERT_TRUE(out.getLampState());

    // Test Buzzer
    out.setBuzzer(true);
    out.setChannelPolarity(config::PinConfig::BUZZER, false);
    TEST_ASSERT_TRUE(out.getBuzzerState());

    // Test Unmapped Pin (no crash / no effect)
    out.setChannelPolarity(GPIO_NUM_NC, false);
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
    bottom.begin(50U, output::DZC_PHASE_STAGGER_HALF);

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
}
