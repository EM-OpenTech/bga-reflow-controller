// SPDX-FileCopyrightText: 2026 EM-OpenTech
// SPDX-License-Identifier: AGPL-3.0-or-later

/**
 * @file buzzer_player.cpp
 * @brief Implementation of autonomous rhythmic pattern player for active piezo buzzers.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#include "output/buzzer_player.hpp"
#include "esp_log.h"
#include "output/output_manager.hpp"
#include <limits>

namespace {
constexpr const char* TAG = "BUZZER_PLAYER";

class BuzzerCriticalGuard {
public:
    explicit BuzzerCriticalGuard(portMUX_TYPE& mux) : _mux(mux) { portENTER_CRITICAL(&_mux); }
    ~BuzzerCriticalGuard() { portEXIT_CRITICAL(&_mux); }

private:
    portMUX_TYPE& _mux;
};
} // namespace

namespace output {

namespace {
constexpr uint8_t patternPriority(BuzzerPattern pattern) noexcept {
    switch (pattern) {
    case BuzzerPattern::NONE:
        return 0U;
    case BuzzerPattern::CLICK:
        return 1U;
    case BuzzerPattern::PREHEAT_DONE:
    case BuzzerPattern::REFLOW_DONE:
        return 2U;
    case BuzzerPattern::TIMEOUT_ALERT:
        return 3U;
    }
    return 0U;
}
} // namespace

// ============================================================================
// Lifecycle & Hardware Timer Initialization
// ============================================================================

BuzzerPlayer::BuzzerPlayer(OutputManager& outputs) : _outputs(outputs) {}

BuzzerPlayer::~BuzzerPlayer() {
    stop();
    if (_timer != nullptr) {
        esp_timer_delete(_timer);
        _timer = nullptr;
    }
}

void BuzzerPlayer::initTimer() {
    if (_timer != nullptr) {
        return;
    }

    const esp_timer_create_args_t timerArgs = {
        .callback = &BuzzerPlayer::timerCallback,
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "buzzer_player",
        .skip_unhandled_events = true,
    };

    const esp_err_t err = esp_timer_create(&timerArgs, &_timer);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to create esp_timer for BuzzerPlayer: %s", esp_err_to_name(err));
    }
}

bool BuzzerPlayer::begin() {
    initTimer();
    return _timer != nullptr;
}

// ============================================================================
// Acoustic Pattern Playback & Control API
// ============================================================================

void BuzzerPlayer::setEnabled(bool enabled) {
    _enabled.store(enabled, std::memory_order_relaxed);
    if (!enabled) {
        stop();
    }
}

void BuzzerPlayer::stop() {
    if (_timer != nullptr) {
        esp_timer_stop(_timer);
    }
    BuzzerCriticalGuard guard(_patternMux);
    _patternActive.store(false, std::memory_order_relaxed);
    _activePatternId = BuzzerPattern::NONE;
    _patternStepCount = 0;
    _currentStepIndex = 0;
    _stepElapsedMs = 0;
    _outputs.setBuzzer(false);
}

void BuzzerPlayer::play(BuzzerPattern pattern) {
    if (!_enabled.load(std::memory_order_relaxed) || pattern == BuzzerPattern::NONE) {
        stop();
        return;
    }

    initTimer();
    if (_timer == nullptr) {
        stop();
        return;
    }

    {
        BuzzerCriticalGuard guard(_patternMux);
        if (_patternActive.load(std::memory_order_relaxed) &&
            patternPriority(pattern) < patternPriority(_activePatternId)) {
            return; // Protect higher-priority active alert/notification from lower-priority interruption
        }
    }

    esp_timer_stop(_timer);

    uint64_t firstDurationUs = 0ULL;
    bool hasSteps = false;
    {
        BuzzerCriticalGuard guard(_patternMux);
        _patternStepCount = 0;
        switch (pattern) {
        case BuzzerPattern::PREHEAT_DONE:
            // Rhythmic double-beep: 100ms ON, 80ms OFF, 200ms ON (total: 380 ms)
            _activePattern[0] = {100, true};
            _activePattern[1] = {80, false};
            _activePattern[2] = {200, true};
            _patternStepCount = 3;
            break;

        case BuzzerPattern::REFLOW_DONE:
            // Celebratory tri-step: 120ms ON, 80ms OFF, 120ms ON, 80ms OFF, 400ms ON (total: 800 ms)
            _activePattern[0] = {120, true};
            _activePattern[1] = {80, false};
            _activePattern[2] = {120, true};
            _activePattern[3] = {80, false};
            _activePattern[4] = {400, true};
            _patternStepCount = 5;
            break;

        case BuzzerPattern::TIMEOUT_ALERT:
            // Urgent staccato alarm: 100ms ON, 80ms OFF x3, 300ms ON (total: 840 ms)
            _activePattern[0] = {100, true};
            _activePattern[1] = {80, false};
            _activePattern[2] = {100, true};
            _activePattern[3] = {80, false};
            _activePattern[4] = {100, true};
            _activePattern[5] = {80, false};
            _activePattern[6] = {300, true};
            _patternStepCount = 7;
            break;

        case BuzzerPattern::CLICK:
            // Crisp feedback pip: 40ms ON
            _activePattern[0] = {40, true};
            _patternStepCount = 1;
            break;

        case BuzzerPattern::NONE:
            break;
        }

        if (_patternStepCount > 0) {
            hasSteps = true;
            _activePatternId = pattern;
            _currentStepIndex = 0;
            _stepElapsedMs = 0;
            _patternActive.store(true, std::memory_order_relaxed);
            const bool initialOn = _activePattern[0].on && _enabled.load(std::memory_order_relaxed);
            _outputs.setBuzzer(initialOn);
            firstDurationUs = static_cast<uint64_t>(_activePattern[0].durationMs) * 1000ULL;
        }
    }

    if (!hasSteps) {
        stop();
        return;
    }

    if (esp_timer_start_once(_timer, firstDurationUs) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start buzzer timer");
        stop();
    }
}

// ============================================================================
// Timer Callback & Step Sequencer
// ============================================================================

void BuzzerPlayer::timerCallback(void* arg) {
    if (arg != nullptr) {
        static_cast<BuzzerPlayer*>(arg)->advanceStep();
    }
}

bool BuzzerPlayer::advanceStepLocked(uint64_t& nextDurationUs) {
    _currentStepIndex++;
    if (_currentStepIndex >= _patternStepCount) {
        _patternActive.store(false, std::memory_order_relaxed);
        _activePatternId = BuzzerPattern::NONE;
        _outputs.setBuzzer(false);
        return false;
    }

    const auto& step = _activePattern[_currentStepIndex];
    const bool stepOn = step.on && _enabled.load(std::memory_order_relaxed);
    _outputs.setBuzzer(stepOn);
    nextDurationUs = static_cast<uint64_t>(step.durationMs) * 1000ULL;
    return (_timer != nullptr);
}

void BuzzerPlayer::advanceStep() {
    uint64_t nextDurationUs = 0ULL;
    bool scheduleNext = false;
    {
        BuzzerCriticalGuard guard(_patternMux);
        if (!_patternActive.load(std::memory_order_relaxed)) {
            return;
        }
        scheduleNext = advanceStepLocked(nextDurationUs);
    }

    if (scheduleNext && esp_timer_start_once(_timer, nextDurationUs) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to schedule next buzzer step");
        stop();
    }
}

void BuzzerPlayer::update(uint32_t dtMs) {
    uint64_t nextDurationUs = 0ULL;
    bool scheduleNext = false;
    {
        BuzzerCriticalGuard guard(_patternMux);
        if (!_patternActive.load(std::memory_order_relaxed)) {
            return;
        }

        const uint32_t maxDelta = std::numeric_limits<uint32_t>::max() - _stepElapsedMs;
        _stepElapsedMs += (dtMs > maxDelta) ? maxDelta : dtMs;

        while (_patternActive.load(std::memory_order_relaxed) && _currentStepIndex < _patternStepCount &&
               _stepElapsedMs >= _activePattern[_currentStepIndex].durationMs) {
            _stepElapsedMs -= _activePattern[_currentStepIndex].durationMs;
            scheduleNext = advanceStepLocked(nextDurationUs);
            if (!_patternActive.load(std::memory_order_relaxed)) {
                return;
            }
        }
    }

    if (scheduleNext && esp_timer_start_once(_timer, nextDurationUs) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to schedule next buzzer step");
        stop();
    }
}

} // namespace output
