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
 * @file ssr_modulator_task.hpp
 * @brief Core 1 100 Hz SSR Distributive Zero Control (DZC) modulation task.
 *
 * Advances Top and Bottom SsrModulator Bresenham accumulators and updates SSR GPIO outputs.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// ============================================================================
// SSR Modulator Task (Core 1 / 100 Hz)
// ============================================================================

namespace output {
class SsrModulator;
class OutputManager;
} // namespace output

namespace app {

/**
 * @brief Isolated context holding strictly required dependencies for SsrModulator task.
 */
struct SsrModulatorTaskContext {
    output::SsrModulator& topModulator;
    output::SsrModulator& bottomModulator;
    output::OutputManager& outputs;

    SsrModulatorTaskContext(output::SsrModulator& tm, output::SsrModulator& bm, output::OutputManager& out)
        : topModulator(tm), bottomModulator(bm), outputs(out) {}
};

/**
 * @brief High-Frequency SSR DZC Modulation Task running on Core 1 at Priority 8.
 * Cycle: 100 Hz (10 ms) using vTaskDelayUntil (common divisor of 40 ms @ 50 Hz and 50 ms @ 60 Hz).
 *
 * @param pvParameters Pointer to SsrModulatorTaskContext instance.
 */
void ssrModulatorTask(void* pvParameters);

} // namespace app
