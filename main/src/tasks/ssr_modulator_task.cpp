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
 * @file ssr_modulator_task.cpp
 * @brief Implementation of Core 1 100 Hz SSR DZC Modulation Task.
 *
 * Advances DZC Bresenham slot accumulators and modulates GPIO SSR gates synchronously.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#include "tasks/ssr_modulator_task.hpp"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "output/output_manager.hpp"
#include "output/ssr_modulator.hpp"

namespace app {

namespace {
constexpr const char* TAG = "SsrModTask";
} // namespace

// ============================================================================
// Core 1 High-Frequency SSR DZC Modulation Task Loop (100 Hz)
// ============================================================================

void ssrModulatorTask(void* pvParameters) {
    auto* ctx = static_cast<SsrModulatorTaskContext*>(pvParameters);
    ESP_LOGI(TAG, "SSR Modulator Task started on Core %d (Priority %d, Period: 10 ms)", xPortGetCoreID(),
             static_cast<int>(uxTaskPriorityGet(nullptr)));

    // Register with ESP-IDF Task Watchdog Timer
    esp_task_wdt_add(nullptr);

    TickType_t lastWakeTime = xTaskGetTickCount();
    const TickType_t frequency = pdMS_TO_TICKS(10); // 100 Hz (10 ms)

    while (true) {
        esp_task_wdt_reset();

        // 1. Advance DZC Bresenham Slots
        ctx->topModulator.update();
        ctx->bottomModulator.update();

        // 2. Drive Solid State Relay Hardware Outputs
        const bool topSsrOn = ctx->topModulator.getState();
        const bool botSsrOn = ctx->bottomModulator.getState();

        ctx->outputs.setSsrTop(topSsrOn);
        ctx->outputs.setSsrBottom(botSsrOn);

        // 3. Wait for Next 10 ms Tick with Zero Cumulative Drift
        vTaskDelayUntil(&lastWakeTime, frequency);
    }
}

} // namespace app
