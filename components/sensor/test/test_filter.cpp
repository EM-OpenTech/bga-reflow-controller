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
 * @file test_filter.cpp
 * @brief Unit tests for MedianFilter, EmaFilter, and FilterChain.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#include "filter/filter_chain.hpp"
#include "unity.h"
#include <limits>

// 1. MedianFilter 3-sample and 5-sample spike rejection
static void test_filter_median_spike_rejection() {
    filter::MedianFilter med;
    med.setEnabled(true);
    med.setWindowSize(3);

    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, med.apply(100.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 101.0f, med.apply(101.0f));
    // Single 50°C spike must be rejected completely
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 101.0f, med.apply(150.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 102.0f, med.apply(102.0f));

    // 5-sample window rejects 2-tick spike
    med.setWindowSize(5);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 50.0f, med.apply(50.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 51.0f, med.apply(51.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 51.0f, med.apply(99.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 52.0f, med.apply(52.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 52.0f, med.apply(99.0f));

    // Disabled median passes raw value directly
    med.setEnabled(false);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 180.0f, med.apply(180.0f));
}

// 2. EmaFilter seeding, smoothing, and fault-seed protection
static void test_filter_ema_smoothing_and_seeding() {
    filter::EmaFilter ema;
    ema.setEnabled(true);
    ema.setAlpha(0.5f);

    // Must NOT seed on faulted sample (canSeed=false)
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, ema.apply(0.0f, false));
    // First clean sample seeds directly to 100.0f
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, ema.apply(100.0f, true));
    // Next sample: 0.5*120 + 0.5*100 = 110
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 110.0f, ema.apply(120.0f, true));
}

// 3. Full FilterChain: +TC Offset -> Median -> EMA & NaN Guard
static void test_filter_chain_offset_median_ema() {
    filter::FilterChain chain;
    chain.setTcOffset(10.0f);
    chain.setMedianEnabled(true);
    chain.setMedianWindowSize(3);
    chain.setEmaEnabled(true);
    chain.setEmaAlpha(0.5f);

    // 100 + 10 = 110 (seeds both)
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 110.0f, chain.apply(100.0f, true));
    // 102 + 10 = 112 -> median([110, 112]) = 112 -> ema = 0.5*112 + 0.5*110 = 111
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 111.0f, chain.apply(102.0f, true));
    // Spike 200 (+10 = 210) -> median([110, 112, 210]) = 112 -> ema = 0.5*112 + 0.5*111 = 111.5
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 111.5f, chain.apply(200.0f, true));

    // NaN guard must return last finite EMA state
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 111.5f, chain.apply(std::numeric_limits<float>::quiet_NaN(), true));

    // Offset clamping check (±20°C)
    chain.setTcOffset(35.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 20.0f, chain.getTcOffset());
    chain.setTcOffset(-35.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -20.0f, chain.getTcOffset());
}

// 4. FilterConfig validation, applyConfig(), and reset(NaN) behavior
static void test_filter_config_validation_and_reset_nan() {
    filter::FilterConfig cfg;
    TEST_ASSERT_FALSE(cfg.medianEnabled);
    TEST_ASSERT_FALSE(cfg.emaEnabled);
    TEST_ASSERT_TRUE(cfg.isValid());

    // Invalid bounds must fail isValid()
    filter::FilterConfig badOffset = cfg;
    badOffset.tcOffsetC = 25.0f;
    TEST_ASSERT_FALSE(badOffset.isValid());

    filter::FilterConfig badWindow = cfg;
    badWindow.medianWindowSize = 4U;
    TEST_ASSERT_FALSE(badWindow.isValid());

    filter::FilterConfig badAlpha = cfg;
    badAlpha.emaAlpha = 0.0f;
    TEST_ASSERT_FALSE(badAlpha.isValid());

    // applyConfig() configures full chain
    filter::FilterChain chain;
    cfg.tcOffsetC = 5.0f;
    cfg.emaEnabled = true;
    cfg.emaAlpha = 0.5f;
    chain.applyConfig(cfg);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 105.0f, chain.apply(100.0f, true));

    // reset(NaN) must clear state without seeding a 25°C fallback
    chain.reset(std::numeric_limits<float>::quiet_NaN());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 205.0f, chain.apply(200.0f, true));
}

// ============================================================================
// TEST RUNNER ENTRY POINT
// ============================================================================

void run_filter_tests() {
    RUN_TEST(test_filter_median_spike_rejection);
    RUN_TEST(test_filter_ema_smoothing_and_seeding);
    RUN_TEST(test_filter_chain_offset_median_ema);
    RUN_TEST(test_filter_config_validation_and_reset_nan);
}
