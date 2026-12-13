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
 * @file output_manager.cpp
 * @brief Implementation of hardware GPIO output manager.
 *
 * Implements safe GPIO driver configuration, polarity inversion handling,
 * and hardware safety inhibit lockout enforcement for all actuators.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#include "output/output_manager.hpp"
#include "esp_log.h"
#include <algorithm>
#include <array>

namespace {
constexpr const char* TAG = "OUTPUT_MGR";
constexpr gpio_num_t PSRAM_RESERVED_GPIO_MIN = GPIO_NUM_35;
constexpr gpio_num_t PSRAM_RESERVED_GPIO_MAX = GPIO_NUM_42;

class SsrCriticalGuard {
public:
    explicit SsrCriticalGuard(portMUX_TYPE& mux) : _mux(mux) { portENTER_CRITICAL(&_mux); }
    ~SsrCriticalGuard() { portEXIT_CRITICAL(&_mux); }

private:
    portMUX_TYPE& _mux;
};
} // namespace

namespace output {

// ============================================================================
// Lifecycle & GPIO Hardware Initialization
// ============================================================================

bool OutputSystemConfig::validate() const {
    const std::array<OutputChannelConfig, OUTPUT_CHANNEL_COUNT> channels = {ssrTop, ssrBottom, fan, lamp, buzzer};

    for (size_t i = 0; i < channels.size(); ++i) {
        const gpio_num_t pin = channels[i].pin;
        if (channels[i].pullDown == GPIO_PULLDOWN_ENABLE && channels[i].pullUp == GPIO_PULLUP_ENABLE) {
            return false;
        }
        if (pin == GPIO_NUM_NC) {
            continue;
        }
        // Reject out-of-range GPIO numbers to prevent undefined shift in initChannel()
        if (pin < GPIO_NUM_0 || pin >= GPIO_NUM_MAX) {
            return false;
        }
        // Guard against ESP32-S3 Octal PSRAM range (GPIO 35-42)
        if (pin >= PSRAM_RESERVED_GPIO_MIN && pin <= PSRAM_RESERVED_GPIO_MAX) {
            return false;
        }
        // Check for pin collisions
        if (std::any_of(
                channels.begin() + static_cast<ptrdiff_t>(i + 1), channels.end(),
                [pin](const OutputChannelConfig& other) { return other.pin != GPIO_NUM_NC && other.pin == pin; })) {
            return false;
        }
    }
    return true;
}

OutputManager::OutputManager(const OutputSystemConfig& sysConfig) : _sysConfig(sysConfig) {}

bool OutputManager::begin() {
    if (!_sysConfig.validate()) {
        ESP_LOGE(TAG, "OutputSystemConfig validation failed! Overlapping or invalid GPIO pins.");
        setInhibit(true);
        return false;
    }

    bool ok = true;
    ok &= initChannel(_sysConfig.ssrTop);
    ok &= initChannel(_sysConfig.ssrBottom);
    ok &= initChannel(_sysConfig.fan);
    ok &= initChannel(_sysConfig.lamp);
    ok &= initChannel(_sysConfig.buzzer);

    if (!ok) {
        ESP_LOGE(TAG, "Failed to initialize one or more GPIO outputs!");
        setInhibit(true);
        return false;
    }

    ESP_LOGI(TAG, "All GPIO outputs initialized safely in OFF state.");
    return true;
}

bool OutputManager::initChannel(const OutputChannelConfig& chConfig) {
    if (chConfig.pin == GPIO_NUM_NC) {
        return true;
    }

    gpio_config_t io = {};
    io.mode = GPIO_MODE_OUTPUT;
    io.pin_bit_mask = (1ULL << chConfig.pin);
    io.pull_down_en = chConfig.pullDown;
    io.pull_up_en = chConfig.pullUp;
    io.intr_type = GPIO_INTR_DISABLE;

    esp_err_t ret = gpio_config(&io);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "gpio_config failed for pin %d: %s", static_cast<int>(chConfig.pin), esp_err_to_name(ret));
        return false;
    }

    // Initialize pin to OFF (inactive) state
    writeChannel(chConfig, false);
    return true;
}

void OutputManager::writeChannel(const OutputChannelConfig& chConfig, bool active) {
    if (chConfig.pin == GPIO_NUM_NC) {
        return;
    }

    // Active-HIGH: active=true -> 1, active=false -> 0
    // Active-LOW:  active=true -> 0, active=false -> 1 (Inverted logic)
    uint32_t level = (active == chConfig.activeHigh) ? 1U : 0U;
    gpio_set_level(chConfig.pin, level);
}

// ============================================================================
// SSR & Auxiliary Actuator Control
// ============================================================================

// NOLINTNEXTLINE(readability-make-member-function-const)
void OutputManager::setSsrTop(bool on) {
    SsrCriticalGuard guard(_ssrMux);
    _ssrTopState.store(on, std::memory_order_relaxed);
    const bool isSsrBlocked =
        (_inhibit.load(std::memory_order_relaxed) || _simulationMode.load(std::memory_order_relaxed));
    writeChannel(_sysConfig.ssrTop, isSsrBlocked ? false : on);
}

// NOLINTNEXTLINE(readability-make-member-function-const)
void OutputManager::setSsrBottom(bool on) {
    SsrCriticalGuard guard(_ssrMux);
    _ssrBottomState.store(on, std::memory_order_relaxed);
    const bool isSsrBlocked =
        (_inhibit.load(std::memory_order_relaxed) || _simulationMode.load(std::memory_order_relaxed));
    writeChannel(_sysConfig.ssrBottom, isSsrBlocked ? false : on);
}

// NOLINTNEXTLINE(readability-make-member-function-const)
void OutputManager::setFan(bool on) {
    _fanState.store(on, std::memory_order_relaxed);
    writeChannel(_sysConfig.fan, on);
}

// NOLINTNEXTLINE(readability-make-member-function-const)
void OutputManager::setLamp(bool on) {
    _lampState.store(on, std::memory_order_relaxed);
    writeChannel(_sysConfig.lamp, on);
}

// NOLINTNEXTLINE(readability-make-member-function-const)
void OutputManager::setBuzzer(bool on) {
    _buzzerState.store(on, std::memory_order_relaxed);
    writeChannel(_sysConfig.buzzer, on);
}

// ============================================================================
// Safety Inhibit Lockout & Simulation Mode
// ============================================================================

// NOLINTNEXTLINE(readability-make-member-function-const)
void OutputManager::setInhibit(bool inhibit) {
    bool changed = false;
    {
        SsrCriticalGuard guard(_ssrMux);
        const bool prev = _inhibit.exchange(inhibit, std::memory_order_relaxed);
        changed = (prev != inhibit);
        if (changed && inhibit) {
            // Immediately clear latched SSR requests and drive SSR outputs to physical OFF state atomically
            _ssrTopState.store(false, std::memory_order_relaxed);
            _ssrBottomState.store(false, std::memory_order_relaxed);
            writeChannel(_sysConfig.ssrTop, false);
            writeChannel(_sysConfig.ssrBottom, false);
        }
    }

    if (!changed) {
        return; // Only process on actual state change
    }

    if (inhibit) {
        ESP_LOGW(TAG, "SAFETY INHIBIT ACTIVATED! All SSR outputs forced OFF.");
        return;
    }

    ESP_LOGI(TAG, "SAFETY INHIBIT RELEASED.");
}

// NOLINTNEXTLINE(readability-make-member-function-const)
void OutputManager::emergencyShutdown() noexcept {
    _inhibit.store(true, std::memory_order_relaxed);
    _ssrTopState.store(false, std::memory_order_relaxed);
    _ssrBottomState.store(false, std::memory_order_relaxed);
    writeChannel(_sysConfig.ssrTop, false);
    writeChannel(_sysConfig.ssrBottom, false);
}

OutputStateSnapshot OutputManager::getSnapshot() const {
    SsrCriticalGuard guard(_ssrMux);
    const bool inhibited = _inhibit.load(std::memory_order_relaxed);
    const bool sim = _simulationMode.load(std::memory_order_relaxed);
    const bool blocked = (inhibited || sim);
    return OutputStateSnapshot{
        .ssrTopOn = blocked ? false : _ssrTopState.load(std::memory_order_relaxed),
        .ssrBottomOn = blocked ? false : _ssrBottomState.load(std::memory_order_relaxed),
        .fanOn = _fanState.load(std::memory_order_relaxed),
        .lampOn = _lampState.load(std::memory_order_relaxed),
        .buzzerOn = _buzzerState.load(std::memory_order_relaxed),
        .inhibited = inhibited,
        .simulationMode = sim,
    };
}

// NOLINTNEXTLINE(readability-make-member-function-const)
void OutputManager::setSimulationMode(bool sim) {
    bool changed = false;
    {
        SsrCriticalGuard guard(_ssrMux);
        const bool prev = _simulationMode.exchange(sim, std::memory_order_relaxed);
        changed = (prev != sim);
        if (changed && sim) {
            // Immediately override and drive SSR outputs to physical OFF state atomically
            writeChannel(_sysConfig.ssrTop, false);
            writeChannel(_sysConfig.ssrBottom, false);
        }
    }

    if (!changed) {
        return; // Only process on actual state change
    }

    if (sim) {
        ESP_LOGI(TAG, "SIMULATION MODE ACTIVE: Physical SSR outputs inhibited/forced OFF.");
        return;
    }

    ESP_LOGI(TAG, "SIMULATION MODE DEACTIVATED: Physical SSR outputs enabled.");
}

} // namespace output
