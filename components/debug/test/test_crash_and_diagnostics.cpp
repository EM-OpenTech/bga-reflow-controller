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
 * @file test_crash_and_diagnostics.cpp
 * @brief Unit & edge-case tests for CrashLog flight recorder, health snapshots, and DiagnosticBundle.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#include "debug/crash_log.hpp"
#include "debug/diagnostic_bundle.hpp"
#include "unity.h"
#include <cstring>
#include <string>

// 1. Initialize and Buffer Armed Test
static void test_crash_log_init() {
    debug::init();
    TEST_ASSERT_TRUE(debug::getLiveRingLog().empty());
    TEST_ASSERT_FALSE(debug::getHealthSnapshot().valid);
}

// 2. Append, Wrap-Around, and Edge-Case Guards Test
static void test_crash_log_append_and_wrap() {
    debug::init();

    // Null / empty append guards must not crash or alter ring
    debug::append(nullptr, 10);
    debug::append("ignored", 0);
    TEST_ASSERT_TRUE(debug::getLiveRingLog().empty());

    const char* sampleLine = "I (1234) FSM: State changed to SOAK\n";
    debug::append(sampleLine, strlen(sampleLine));
    TEST_ASSERT_TRUE(debug::getLiveRingLog().find("State changed to SOAK") != std::string::npos);

    // Append multiple lines exceeding 32 KB capacity to verify circular wrap-around
    std::string largePayload(1024, 'X');
    largePayload.push_back('\n');
    for (int i = 0; i < 40; ++i) { // 40 KB > 32 KB capacity
        debug::append(largePayload.data(), largePayload.length());
    }

    const std::string wrapped = debug::getLiveRingLog();
    TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(debug::CRASH_LOG_BUFFER_CAPACITY),
                             static_cast<uint32_t>(wrapped.size()));
    TEST_ASSERT_TRUE(wrapped.find("XXXX") != std::string::npos);
}

// 3. Health Snapshot Update & Reset Isolation Test
static void test_crash_log_health_snapshot() {
    debug::init();

    debug::HealthSnapshot hs{};
    hs.uptimeSec = 3661; // 1h 01m 01s
    hs.freeHeapBytes = 180000;
    hs.minFreeHeapBytes = 150000;
    hs.largestFreeBlockBytes = 110000;
    hs.safetyStackBytes = 2048;
    hs.ssrModulatorStackBytes = 2100;
    hs.controlStackBytes = 5000;
    hs.inputStackBytes = 1900;
    hs.webStackBytes = 4200;
    debug::updateHealthSnapshot(hs);

    const debug::HealthSnapshot readBack = debug::getHealthSnapshot();
    TEST_ASSERT_TRUE(readBack.valid);
    TEST_ASSERT_EQUAL_UINT32(3661U, readBack.uptimeSec);
    TEST_ASSERT_EQUAL_UINT32(180000U, readBack.freeHeapBytes);
    TEST_ASSERT_EQUAL_UINT32(150000U, readBack.minFreeHeapBytes);
    TEST_ASSERT_EQUAL_UINT32(4200U, readBack.webStackBytes);

    // Re-arming via init() must clear previous session snapshot
    debug::init();
    TEST_ASSERT_FALSE(debug::getHealthSnapshot().valid);
}

// 4. Clear and Query Test
static void test_crash_log_clear_and_query() {
    debug::clearCrashLog();
    TEST_ASSERT_FALSE(debug::hasCrashLog());
    TEST_ASSERT_TRUE(debug::getCrashLog().empty());
    TEST_ASSERT_TRUE(debug::getPrevCrashLog().empty());
}

// 5. Base64 Encoding & Edge Cases Test (RFC 4648 Vectors)
static void test_diagnostic_bundle_base64_edge_cases() {
    TEST_ASSERT_EQUAL_STRING("", debug::base64Encode(nullptr, 5).c_str());
    const uint8_t vec1[] = {'f'};
    TEST_ASSERT_EQUAL_STRING("", debug::base64Encode(vec1, 0).c_str());

    const uint8_t vec2[] = {'f', 'o'};
    const uint8_t vec3[] = {'f', 'o', 'o'};
    const uint8_t vec4[] = {0x00U, 0xFFU, 0x7FU};
    TEST_ASSERT_EQUAL_STRING("Zg==", debug::base64Encode(vec1, sizeof(vec1)).c_str());
    TEST_ASSERT_EQUAL_STRING("Zm8=", debug::base64Encode(vec2, sizeof(vec2)).c_str());
    TEST_ASSERT_EQUAL_STRING("Zm9v", debug::base64Encode(vec3, sizeof(vec3)).c_str());
    TEST_ASSERT_EQUAL_STRING("AP9/", debug::base64Encode(vec4, sizeof(vec4)).c_str());
}

// 6. Diagnostic Bundle Generation, Deduplication & Malformed Input Edge Cases
static void test_diagnostic_bundle_generation_and_edge_cases() {
    debug::init();
    const char* lines = "I (5000) TEST: Line one\r\n\r\nW (5100) TEST: Line two\n";
    debug::append(lines, strlen(lines));

    debug::DiagnosticBundleInput input{};
    input.statusJson = "{\"firmwareVersion\":\"1.0.0\",\"idfVersion\":\"v6.0.2\",\"buildDate\":\"Nov 28\","
                       "\"buildTime\":\"18:00\",\"stateStr\":\"IDLE\",\"limits\":{\"MAX_TEMPERATURE\":300},"
                       "\"resolutions\":{\"TEMPERATURE\":0.1},\"schemaVersions\":{\"MACHINE_SETTINGS\":1}}";
    input.settingsJson = "{\"simulationMode\":true}";
    const std::string bundle = debug::buildDiagnosticBundleJson(input);

    TEST_ASSERT_TRUE(bundle.find("\"firmware\"") != std::string::npos);
    TEST_ASSERT_TRUE(bundle.find("\"uptime\"") != std::string::npos);
    TEST_ASSERT_TRUE(bundle.find("\"resetReason\"") == std::string::npos);
    TEST_ASSERT_TRUE(bundle.find("\"status\"") != std::string::npos);
    TEST_ASSERT_TRUE(bundle.find("\"stateStr\"") != std::string::npos);
    TEST_ASSERT_TRUE(bundle.find("\"firmwareVersion\"") == std::string::npos);
    TEST_ASSERT_TRUE(bundle.find("\"limits\"") == std::string::npos);
    TEST_ASSERT_TRUE(bundle.find("\"resolutions\"") == std::string::npos);
    TEST_ASSERT_TRUE(bundle.find("\"schemaVersions\"") == std::string::npos);
    TEST_ASSERT_TRUE(bundle.find("\"settings\"") != std::string::npos);
    TEST_ASSERT_TRUE(bundle.find("\"liveCliLog\"") != std::string::npos);
    TEST_ASSERT_TRUE(bundle.find("Line one\",\n") != std::string::npos);
    TEST_ASSERT_TRUE(bundle.find("Line two") != std::string::npos);
    TEST_ASSERT_TRUE(bundle.find("\"crashLogs\"") != std::string::npos);
    TEST_ASSERT_TRUE(bundle.find("\"lastCrash\"") != std::string::npos);
    TEST_ASSERT_TRUE(bundle.find("\"prevCrash\"") != std::string::npos);
    TEST_ASSERT_TRUE(bundle.find("\"coredump\"") != std::string::npos);

    // Malformed / empty JSON inputs must degrade gracefully without crashing
    debug::DiagnosticBundleInput badInput{};
    badInput.statusJson = "{not-valid-json";
    badInput.settingsJson = "";
    const std::string fallbackBundle = debug::buildDiagnosticBundleJson(badInput);
    TEST_ASSERT_TRUE(fallbackBundle.find("\"firmware\"") != std::string::npos);
    TEST_ASSERT_TRUE(fallbackBundle.find("\"status\"") == std::string::npos);
    TEST_ASSERT_TRUE(fallbackBundle.find("\"settings\"") == std::string::npos);
}

// 7. Chunked Streaming Bundle Test
static void test_diagnostic_bundle_streaming() {
    debug::init();
    const char* line = "I (9000) STREAM: Chunked test line\n";
    debug::append(line, strlen(line));

    debug::DiagnosticBundleInput input{};
    input.statusJson = "{\"stateStr\":\"IDLE\",\"limits\":{\"MAX_TEMPERATURE\":300}}";
    input.settingsJson = "{\"simulationMode\":true}";

    std::string streamed;
    auto writer = [](const char* data, size_t len, void* ctx) -> bool {
        auto* out = static_cast<std::string*>(ctx);
        out->append(data, len);
        return true;
    };

    TEST_ASSERT_TRUE(debug::streamDiagnosticBundleJson(input, writer, &streamed));
    TEST_ASSERT_TRUE(streamed.find("\"firmware\"") != std::string::npos);
    TEST_ASSERT_TRUE(streamed.find("\"uptime\"") != std::string::npos);
    TEST_ASSERT_TRUE(streamed.find("\"status\"") != std::string::npos);
    TEST_ASSERT_TRUE(streamed.find("\"limits\"") == std::string::npos);
    TEST_ASSERT_TRUE(streamed.find("\"settings\"") != std::string::npos);
    TEST_ASSERT_TRUE(streamed.find("\"liveCliLog\"") != std::string::npos);
    TEST_ASSERT_TRUE(streamed.find("Chunked test line") != std::string::npos);
    TEST_ASSERT_TRUE(streamed.find("\"crashLogs\"") != std::string::npos);
    TEST_ASSERT_TRUE(streamed.find("\"coredump\"") != std::string::npos);
}

// ============================================================================
// TEST RUNNER ENTRY POINT
// ============================================================================

void run_crash_and_diagnostics_tests() {
    RUN_TEST(test_crash_log_init);
    RUN_TEST(test_crash_log_append_and_wrap);
    RUN_TEST(test_crash_log_health_snapshot);
    RUN_TEST(test_crash_log_clear_and_query);
    RUN_TEST(test_diagnostic_bundle_base64_edge_cases);
    RUN_TEST(test_diagnostic_bundle_generation_and_edge_cases);
    RUN_TEST(test_diagnostic_bundle_streaming);
}
