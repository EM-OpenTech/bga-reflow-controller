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
 * @file crash_log.cpp
 * @brief Non-volatile Post-Mortem Crash Logger & Blackbox Flight Recorder Implementation.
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

#include "debug/crash_log.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

#if defined(ESP_PLATFORM)
#include "esp_attr.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#define CRASH_LOG_NOINIT __NOINIT_ATTR
#else
#define CRASH_LOG_NOINIT
using esp_reset_reason_t = int;
constexpr esp_reset_reason_t ESP_RST_POWERON = 1;
constexpr esp_reset_reason_t ESP_RST_EXT = 2;
constexpr esp_reset_reason_t ESP_RST_SW = 3;
constexpr esp_reset_reason_t ESP_RST_PANIC = 4;
constexpr esp_reset_reason_t ESP_RST_INT_WDT = 5;
constexpr esp_reset_reason_t ESP_RST_TASK_WDT = 6;
constexpr esp_reset_reason_t ESP_RST_WDT = 7;
constexpr esp_reset_reason_t ESP_RST_BROWNOUT = 9;
inline esp_reset_reason_t esp_reset_reason() {
    return ESP_RST_POWERON;
}
#define ESP_LOGI(tag, fmt, ...) printf("[%s] " fmt "\n", tag, ##__VA_ARGS__)
#define ESP_LOGW(tag, fmt, ...) printf("[%s] WARN: " fmt "\n", tag, ##__VA_ARGS__)
#define ESP_LOGE(tag, fmt, ...) printf("[%s] ERROR: " fmt "\n", tag, ##__VA_ARGS__)
#endif

namespace {

constexpr const char* TAG = "CRASH_LOG";
constexpr uint32_t CRASH_LOG_MAGIC = 0xC4A51063U; // Magic identifier: "CRASHLOG03"

// ============================================================================
// Non-Volatile RAM Ring Buffer Structure (__NOINIT_ATTR)
// Survives CPU Panics, Watchdog Resets, and Exceptions without being zeroed.
// ============================================================================

struct CrashLogRing {
    // Deliberately uninitialized: placed in .noinit (CRASH_LOG_NOINIT) to survive panics/resets.
    // cppcheck-suppress uninitMemberVarNoCtor
    uint32_t magic;
    // cppcheck-suppress uninitMemberVarNoCtor
    uint32_t head;
    // cppcheck-suppress uninitMemberVarNoCtor
    uint32_t totalWritten;
    // cppcheck-suppress uninitMemberVarNoCtor
    uint32_t lineCount;
    debug::HealthSnapshot health;
    // cppcheck-suppress uninitMemberVarNoCtor
    char buffer[debug::CRASH_LOG_BUFFER_CAPACITY];
};

CRASH_LOG_NOINIT static CrashLogRing s_crashRing;

#if defined(ESP_PLATFORM)
static portMUX_TYPE s_crashLogMux = portMUX_INITIALIZER_UNLOCKED;
#endif

// RAII File Handle Deleter
struct FileCloser {
    void operator()(FILE* f) const noexcept {
        if (f != nullptr) {
            fclose(f);
        }
    }
};
using UniqueFile = std::unique_ptr<FILE, FileCloser>;

const char* getResetReasonStr(esp_reset_reason_t reason) {
    switch (reason) {
    case ESP_RST_POWERON:
        return "POWERON (Normal Cold Boot)";
    case ESP_RST_EXT:
        return "EXT (External Pin / EN Reset)";
    case ESP_RST_SW:
        return "SW (Software Reboot)";
    case ESP_RST_PANIC:
        return "PANIC (Guru Meditation Exception / Fatal Fault)";
    case ESP_RST_INT_WDT:
        return "INT_WDT (Interrupt Watchdog Timeout / CPU Lockup)";
    case ESP_RST_TASK_WDT:
        return "TASK_WDT (Task Watchdog Timeout)";
    case ESP_RST_WDT:
        return "WDT (Other Hardware Watchdog Reset)";
    case ESP_RST_BROWNOUT:
        return "BROWNOUT (Power Supply Voltage Drop)";
    default:
        return "OTHER / UNKNOWN";
    }
}

void persistCrashToLittlefs(esp_reset_reason_t reason) {
    // 1. Ensure directory exists
    struct stat st{};
    if (stat(debug::CRASH_LOG_DIR_PATH, &st) != 0) {
        mkdir(debug::CRASH_LOG_DIR_PATH, 0755);
    }

    std::string tmpPath = std::string(debug::CRASH_LOG_FILE_PATH) + ".tmp";
    UniqueFile file(fopen(tmpPath.c_str(), "w"));
    if (!file) {
        ESP_LOGE(TAG, "Failed to create temporary crash log file: %s", tmpPath.c_str());
        return;
    }

    // 2. Format Diagnostic Header (with RTC/NTP Timestamp if synchronized)
    std::array<char, 64> timeBuf{};
    const std::time_t nowSec = std::time(nullptr);
    if (nowSec > 1700000000) {
        std::tm tmUtc{};
        gmtime_r(&nowSec, &tmUtc);
        std::strftime(timeBuf.data(), timeBuf.size(), "%Y-%m-%d %H:%M:%S UTC", &tmUtc);
    } else {
        snprintf(timeBuf.data(), timeBuf.size(), "N/A (No RTC/NTP sync)");
    }

    std::array<char, 1024> header{};
    int headerLen = snprintf(header.data(), header.size(),
                             "======================================================================\n"
                             " BGA Reflow Controller - Post-Mortem Crash Report\n"
                             "======================================================================\n"
                             " Recorded At: %s\n"
                             " Hardware Reset Reason: %s (code %d)\n"
                             " Session Recorded Lines: %u\n"
                             " Buffer Snapshot Size: %zu Bytes\n"
                             "----------------------------------------------------------------------\n"
                             " PRE-CRASH CLI TERMINAL OUTPUT (Chronological):\n"
                             "----------------------------------------------------------------------\n",
                             timeBuf.data(), getResetReasonStr(reason), static_cast<int>(reason),
                             static_cast<unsigned>(s_crashRing.lineCount),
                             std::min(static_cast<size_t>(s_crashRing.totalWritten), debug::CRASH_LOG_BUFFER_CAPACITY));

    if (headerLen > 0) {
        fwrite(header.data(), 1, static_cast<size_t>(headerLen), file.get());
    }

    if (s_crashRing.health.valid) {
        std::array<char, 512> healthBuf{};
        const uint32_t up = s_crashRing.health.uptimeSec;
        const int hLen = snprintf(healthBuf.data(), healthBuf.size(),
                                  " Pre-Crash Uptime: %uh %02um %02us (%u s)\n"
                                  " Pre-Crash Heap: free=%u B | minFree=%u B | largestBlock=%u B\n"
                                  " Pre-Crash Stack Headroom (words/B): safety=%u | ssr=%u | ctrl=%u | in=%u | web=%u\n"
                                  "----------------------------------------------------------------------\n",
                                  static_cast<unsigned>(up / 3600U), static_cast<unsigned>((up % 3600U) / 60U),
                                  static_cast<unsigned>(up % 60U), static_cast<unsigned>(up),
                                  static_cast<unsigned>(s_crashRing.health.freeHeapBytes),
                                  static_cast<unsigned>(s_crashRing.health.minFreeHeapBytes),
                                  static_cast<unsigned>(s_crashRing.health.largestFreeBlockBytes),
                                  static_cast<unsigned>(s_crashRing.health.safetyStackBytes),
                                  static_cast<unsigned>(s_crashRing.health.ssrModulatorStackBytes),
                                  static_cast<unsigned>(s_crashRing.health.controlStackBytes),
                                  static_cast<unsigned>(s_crashRing.health.inputStackBytes),
                                  static_cast<unsigned>(s_crashRing.health.webStackBytes));
        if (hLen > 0) {
            fwrite(healthBuf.data(), 1, static_cast<size_t>(hLen), file.get());
        }
    }

    // 3. Write Circular Ring Buffer in Chronological Order
    const size_t cap = debug::CRASH_LOG_BUFFER_CAPACITY;
    if (s_crashRing.head >= cap) {
        s_crashRing.head = 0;
    }
    if (s_crashRing.totalWritten <= cap) {
        // Linear buffer: from 0 up to head
        if (s_crashRing.head > 0) {
            fwrite(s_crashRing.buffer, 1, s_crashRing.head, file.get());
        }
    } else {
        // Wrapped buffer: oldest chunk [head .. cap-1], followed by newest chunk [0 .. head-1]
        size_t olderChunk = cap - s_crashRing.head;
        fwrite(s_crashRing.buffer + s_crashRing.head, 1, olderChunk, file.get());
        if (s_crashRing.head > 0) {
            fwrite(s_crashRing.buffer, 1, s_crashRing.head, file.get());
        }
    }

    // 4. Format Diagnostic Footer
    const char* footer = "\n----------------------------------------------------------------------\n"
                         " [END OF RECORDED LOG - CPU RESET OCCURRED AT THIS POINT]\n"
                         "======================================================================\n";
    fwrite(footer, 1, strlen(footer), file.get());

    fflush(file.get());
    file.reset(); // Explicitly close file before atomic rename

    // 5. Rotate previous crash log (keep last 2 crashes) and atomically rename new report
    struct stat existingSt{};
    if (stat(debug::CRASH_LOG_FILE_PATH, &existingSt) == 0) {
        unlink(debug::CRASH_LOG_PREV_FILE_PATH);
        if (rename(debug::CRASH_LOG_FILE_PATH, debug::CRASH_LOG_PREV_FILE_PATH) != 0) {
            ESP_LOGW(TAG, "Failed to rotate previous crash log to %s", debug::CRASH_LOG_PREV_FILE_PATH);
        }
    }

    if (rename(tmpPath.c_str(), debug::CRASH_LOG_FILE_PATH) != 0) {
        ESP_LOGE(TAG, "Failed to rename crash log from tmp to destination");
        return;
    }

    ESP_LOGI(TAG, "Crash report successfully saved to %s", debug::CRASH_LOG_FILE_PATH);
}

#if defined(ESP_PLATFORM)

esp_err_t getCrashLogHandler(httpd_req_t* req) {
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache, no-store, must-revalidate");

    if (!debug::hasCrashLog()) {
        const char* emptyMsg = "No crash log recorded. System operating normally.\n";
        return httpd_resp_send(req, emptyMsg, HTTPD_RESP_USE_STRLEN);
    }

    UniqueFile file(fopen(debug::CRASH_LOG_FILE_PATH, "r"));
    if (!file) {
        return httpd_resp_send_500(req);
    }

    std::array<char, 512> chunk{};
    while (true) {
        size_t bytesRead = fread(chunk.data(), 1, chunk.size(), file.get());
        if (bytesRead > 0) {
            esp_err_t err = httpd_resp_send_chunk(req, chunk.data(), static_cast<ssize_t>(bytesRead));
            if (err != ESP_OK) {
                return err;
            }
        }
        if (bytesRead < chunk.size()) {
            break;
        }
    }

    return httpd_resp_send_chunk(req, nullptr, 0); // End of chunked response
}

#endif // ESP_PLATFORM

} // anonymous namespace

namespace debug {

// ============================================================================
// Core C++ Implementation
// ============================================================================

void init() {
    esp_reset_reason_t reason = esp_reset_reason();
    ESP_LOGI(TAG, "Post-Mortem Logger active. Hardware reset reason: %s (%d)", getResetReasonStr(reason),
             static_cast<int>(reason));

    const bool isCrash = (reason == ESP_RST_PANIC || reason == ESP_RST_INT_WDT || reason == ESP_RST_TASK_WDT ||
                          reason == ESP_RST_WDT || reason == ESP_RST_BROWNOUT);

    if (isCrash && s_crashRing.magic == CRASH_LOG_MAGIC && s_crashRing.totalWritten > 0) {
        ESP_LOGW(
            TAG, "Post-Mortem: Crash detected! Persisting %u bytes of pre-crash CLI log to LittleFS...",
            static_cast<unsigned>(std::min(static_cast<size_t>(s_crashRing.totalWritten), CRASH_LOG_BUFFER_CAPACITY)));
        persistCrashToLittlefs(reason);
    }

    // Arm the ring buffer for the new session
    s_crashRing.magic = CRASH_LOG_MAGIC;
    s_crashRing.head = 0;
    s_crashRing.totalWritten = 0;
    s_crashRing.lineCount = 0;
    s_crashRing.health = HealthSnapshot{};
}

void append(const char* data, size_t len) {
    if (data == nullptr || len == 0) {
        return;
    }

#if defined(ESP_PLATFORM)
    portENTER_CRITICAL_SAFE(&s_crashLogMux);
#endif

    // Defense-in-depth: Reject writes if ring buffer has not been armed via init()
    if (s_crashRing.magic != CRASH_LOG_MAGIC) {
#if defined(ESP_PLATFORM)
        portEXIT_CRITICAL_SAFE(&s_crashLogMux);
#endif
        return;
    }

    const size_t cap = CRASH_LOG_BUFFER_CAPACITY;
    if (s_crashRing.head >= cap) {
        s_crashRing.head = 0;
    }

    for (size_t i = 0; i < len; ++i) {
        s_crashRing.buffer[s_crashRing.head] = data[i];
        s_crashRing.head = (s_crashRing.head + 1) % cap;
        if (data[i] == '\n') {
            s_crashRing.lineCount++;
        }
    }
    s_crashRing.totalWritten += static_cast<uint32_t>(len);

#if defined(ESP_PLATFORM)
    portEXIT_CRITICAL_SAFE(&s_crashLogMux);
#endif
}

void registerRoutes(httpd_handle_t server) {
#if defined(ESP_PLATFORM)
    if (server == nullptr) {
        return;
    }

    httpd_uri_t getUri{};
    getUri.uri = "/api/crashlog";
    getUri.method = HTTP_GET;
    getUri.handler = getCrashLogHandler;
    getUri.user_ctx = nullptr;
    httpd_register_uri_handler(server, &getUri);

    ESP_LOGI(TAG, "Registered REST route: GET /api/crashlog");
#else
    (void)server;
#endif
}

std::string readTextFile(const char* path) {
    if (path == nullptr) {
        return "";
    }
    UniqueFile file(fopen(path, "r"));
    if (!file) {
        return "";
    }

    std::string content;
    std::array<char, 512> chunk{};
    while (true) {
        size_t bytes = fread(chunk.data(), 1, chunk.size(), file.get());
        if (bytes > 0) {
            content.append(chunk.data(), bytes);
        }
        if (bytes < chunk.size()) {
            break;
        }
    }
    return content;
}

bool hasCrashLog() {
    struct stat st{};
    return (stat(CRASH_LOG_FILE_PATH, &st) == 0);
}

std::string getCrashLog() {
    return readTextFile(CRASH_LOG_FILE_PATH);
}

std::string getPrevCrashLog() {
    return readTextFile(CRASH_LOG_PREV_FILE_PATH);
}

std::string getLiveRingLog() {
    std::string out;
#if defined(ESP_PLATFORM)
    portENTER_CRITICAL_SAFE(&s_crashLogMux);
#endif
    if (s_crashRing.magic == CRASH_LOG_MAGIC && s_crashRing.totalWritten > 0) {
        const size_t cap = CRASH_LOG_BUFFER_CAPACITY;
        const uint32_t head = (s_crashRing.head < cap) ? s_crashRing.head : 0;
        if (s_crashRing.totalWritten <= cap) {
            if (head > 0) {
                out.assign(s_crashRing.buffer, head);
            }
        } else {
            const size_t olderChunk = cap - head;
            out.reserve(cap);
            out.append(s_crashRing.buffer + head, olderChunk);
            if (head > 0) {
                out.append(s_crashRing.buffer, head);
            }
        }
    }
#if defined(ESP_PLATFORM)
    portEXIT_CRITICAL_SAFE(&s_crashLogMux);
#endif
    return out;
}

void updateHealthSnapshot(const HealthSnapshot& snapshot) {
#if defined(ESP_PLATFORM)
    portENTER_CRITICAL_SAFE(&s_crashLogMux);
#endif
    if (s_crashRing.magic == CRASH_LOG_MAGIC) {
        s_crashRing.health = snapshot;
        s_crashRing.health.valid = true;
    }
#if defined(ESP_PLATFORM)
    portEXIT_CRITICAL_SAFE(&s_crashLogMux);
#endif
}

HealthSnapshot getHealthSnapshot() {
    HealthSnapshot copy{};
#if defined(ESP_PLATFORM)
    portENTER_CRITICAL_SAFE(&s_crashLogMux);
#endif
    if (s_crashRing.magic == CRASH_LOG_MAGIC) {
        copy = s_crashRing.health;
    }
#if defined(ESP_PLATFORM)
    portEXIT_CRITICAL_SAFE(&s_crashLogMux);
#endif
    return copy;
}

bool clearCrashLog() {
    struct stat prevSt{};
    if (stat(CRASH_LOG_PREV_FILE_PATH, &prevSt) == 0) {
        unlink(CRASH_LOG_PREV_FILE_PATH);
    }
    if (!hasCrashLog()) {
        return true;
    }
    return (unlink(CRASH_LOG_FILE_PATH) == 0);
}

} // namespace debug

// ============================================================================
// Decoupled C-Linkage Export Implementations
// ============================================================================

extern "C" {

void crash_log_init(void) {
    debug::init();
}

void crash_log_append(const char* data, size_t len) {
    debug::append(data, len);
}

void crash_log_register_routes(httpd_handle_t server) {
    debug::registerRoutes(server);
}

} // extern "C"
