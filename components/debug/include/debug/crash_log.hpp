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
 * @file crash_log.hpp
 * @brief Non-volatile Post-Mortem Crash Logger & Blackbox Flight Recorder.
 *
 * Implements a RAM-backed circular ring buffer utilizing the __NOINIT_ATTR
 * memory segment to capture real-time CLI terminal logs up to the exact moment
 * of a panic, watchdog reset, or unhandled exception.
 *
 * Automatically recovers and persists the pre-crash log stream to LittleFS
 * (/littlefs/logs/last_crash.txt) upon reboot and serves reports over REST API.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#pragma once
#ifndef DEBUG_CRASH_LOG_HPP
#define DEBUG_CRASH_LOG_HPP

#include <cstddef>
#include <cstdint>
#include <string>

#if defined(ESP_PLATFORM)
#include "esp_http_server.h"
#else
using httpd_handle_t = void*;
#endif

namespace debug {

// ============================================================================
// Constants & Configuration Bounds
// ============================================================================

/// 32 KB RAM Ring Buffer (~400 to 500 lines of CLI output before crash)
inline constexpr size_t CRASH_LOG_BUFFER_CAPACITY = 32768;

/// File path on LittleFS filesystem where the latest crash report is stored
inline constexpr const char* CRASH_LOG_FILE_PATH = "/littlefs/logs/last_crash.txt";

/// File path on LittleFS filesystem where the previous crash report is rotated
inline constexpr const char* CRASH_LOG_PREV_FILE_PATH = "/littlefs/logs/prev_crash.txt";

/// Directory path on LittleFS filesystem for system diagnostics
inline constexpr const char* CRASH_LOG_DIR_PATH = "/littlefs/logs";

/**
 * @brief Lightweight pre-crash memory and task stack headroom snapshot stored in __NOINIT_ATTR RAM.
 */
struct HealthSnapshot {
    uint32_t uptimeSec = 0;
    uint32_t freeHeapBytes = 0;
    uint32_t minFreeHeapBytes = 0;
    uint32_t largestFreeBlockBytes = 0;
    uint32_t safetyStackBytes = 0;
    uint32_t ssrModulatorStackBytes = 0;
    uint32_t controlStackBytes = 0;
    uint32_t inputStackBytes = 0;
    uint32_t webStackBytes = 0;
    bool valid = false;
};

// ============================================================================
// Core C++ API
// ============================================================================

/**
 * @brief Initialize the crash_log flight recorder upon system boot.
 * Checks hardware reset reason and dumps pre-crash memory to LittleFS if valid.
 */
void init();

/**
 * @brief Append formatted CLI log characters into the non-volatile RAM ring buffer.
 * @param data Pointer to characters to append.
 * @param len Number of bytes.
 */
void append(const char* data, size_t len);

/**
 * @brief Register REST API route (/api/crashlog) with the ESP-IDF HTTP server.
 * @param server Handle to running httpd instance.
 */
void registerRoutes(httpd_handle_t server);

/**
 * @brief Query whether a post-mortem crash report is currently available on flash.
 * @return true If a valid crash report exists.
 */
[[nodiscard]] bool hasCrashLog();

/**
 * @brief Read the recorded crash log text content from LittleFS.
 * @return std::string Formatted crash report content.
 */
[[nodiscard]] std::string getCrashLog();

/**
 * @brief Read the previous (rotated) crash log text content from LittleFS.
 * @return std::string Formatted previous crash report content, or empty if absent.
 */
[[nodiscard]] std::string getPrevCrashLog();

/**
 * @brief Snapshot the current in-RAM circular CLI log buffer chronologically.
 * @return std::string Current session CLI log lines.
 */
[[nodiscard]] std::string getLiveRingLog();

/**
 * @brief Updates the pre-crash health snapshot in __NOINIT_ATTR RAM (zero heap/flash overhead).
 * @param snapshot Current memory and task stack headroom metrics.
 */
void updateHealthSnapshot(const HealthSnapshot& snapshot);

/**
 * @brief Reads the current pre-crash health snapshot from __NOINIT_ATTR RAM.
 * @return HealthSnapshot Copy of the stored snapshot.
 */
[[nodiscard]] HealthSnapshot getHealthSnapshot();

/**
 * @brief Delete persistent crash log files (last and previous) from LittleFS.
 * @return true If deleted successfully or files were already absent.
 */
bool clearCrashLog();

} // namespace debug

// ============================================================================
// Decoupled C-Linkage Export Functions
// Used as weak symbols by main.cpp and web_server.cpp to guarantee that the
// entire components/debug directory can be deleted at any time without breaking
// compilation or linking of the core firmware.
// ============================================================================

#ifdef __cplusplus
extern "C" {
#endif

void crash_log_init(void);
void crash_log_append(const char* data, size_t len);
void crash_log_register_routes(httpd_handle_t server);

#ifdef __cplusplus
}
#endif

#endif // DEBUG_CRASH_LOG_HPP
