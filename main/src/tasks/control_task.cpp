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
 * @file control_task.cpp
 * @brief Implementation of Core 1 5 Hz Synchronous Control Loop Task.
 *
 * Executes SPI temperature sampling, FSM state stepping, QuickPID computation,
 * burst-fire power updates, and thread-safe SystemContext synchronization.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#include "tasks/control_task.hpp"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "web/fsm_command_queue.hpp"
#include <memory>

namespace app {

namespace {

constexpr const char* TAG = "ControlTask";

void applySubsystemsSettings(ControlTaskContext* ctx) {
    if (ctx->applySettingsFn != nullptr) {
        ctx->applySettingsFn(ctx->settingsOwner);
    }
}

// ============================================================================
// Internal Helper: Sensor & Simulation Acquisition
// ============================================================================
void readSensorsOrSim(ControlTaskContext* ctx, uint32_t dtMs, float& topTemp, float& botTemp,
                      sensor::SensorReading& topReading, sensor::SensorReading& botReading) {
    if (ctx->settings.simulationMode) {
        float lastTopPower = ctx->topPid.getOutput();
        float lastBotPower = ctx->bottomPid.getOutput();
        bool fanRunning = ctx->fsm.getFanEffective();
        ctx->simulator.update(lastTopPower, lastBotPower, fanRunning, dtMs);
        topTemp = ctx->simulator.getTopTemperature();
        botTemp = ctx->simulator.getBottomTemperature();

        topReading.temperature = topTemp;
        topReading.rawTemperature = topTemp;
        topReading.coldJunction = 25.0f;
        topReading.isValid = true;
        topReading.timestampMs = static_cast<uint32_t>(static_cast<uint64_t>(esp_timer_get_time()) / 1000ULL);

        botReading.temperature = botTemp;
        botReading.rawTemperature = botTemp;
        botReading.coldJunction = 25.0f;
        botReading.isValid = true;
        botReading.timestampMs = topReading.timestampMs;
    } else {
        topReading = ctx->topSensor.read();
        botReading = ctx->bottomSensor.read();
        topTemp = topReading.isValid ? topReading.temperature : config::Limits::FAILSAFE_DISCONNECTED_TEMP;
        botTemp = botReading.isValid ? botReading.temperature : config::Limits::FAILSAFE_DISCONNECTED_TEMP;
    }
}

// ============================================================================
// Internal Helper: Command Dispatcher
// ============================================================================
void clearTelemetryHistory(SystemContext& context) {
    if (context.lock(10)) {
        context.getHistory().clear();
        context.unlock();
    }
}

constexpr bool isPreheatAllowed(fsm::ReflowState state) {
    return state == fsm::ReflowState::IDLE || state == fsm::ReflowState::DONE || state == fsm::ReflowState::COOLING;
}

constexpr bool isReloadAllowed(fsm::ReflowState state) {
    return state == fsm::ReflowState::IDLE || state == fsm::ReflowState::DONE || state == fsm::ReflowState::FAULT;
}

void executeCommandPreheat(ControlTaskContext* ctx, FsmCommand& cmd) {
    std::unique_ptr<config::ReflowProfile> profile(cmd.profile);
    cmd.profile = nullptr;

    if (!profile) {
        ESP_LOGE(TAG, "CMD: PREHEAT – null profile pointer!");
        return;
    }

    if (ctx->safety.hasFault()) {
        ESP_LOGE(TAG, "CMD: PREHEAT rejected – active safety fault: %s", ctx->safety.getFaultString());
        return;
    }

    if (!ctx->settings.simulationMode) {
        sensor::SensorReading topReading;
        sensor::SensorReading botReading;
        ctx->sensorMailbox.getReadings(topReading, botReading);
        if (!botReading.isValid) {
            ESP_LOGE(TAG, "CMD: PREHEAT rejected – bottom thermocouple is disconnected or invalid!");
            return;
        }
    }

    auto st = ctx->fsm.getState();
    if (!isPreheatAllowed(st)) {
        ESP_LOGW(TAG, "CMD: PREHEAT ignored – not permitted in state: %s", ctx->fsm.getStateString());
        return;
    }

    applySubsystemsSettings(ctx);
    clearTelemetryHistory(ctx->context);
    ctx->fsm.startPreheat(*profile);
    ESP_LOGI(TAG, "CMD: PREHEAT executed");
}

void executeCommandReflow(ControlTaskContext* ctx) {
    if (ctx->safety.hasFault()) {
        ESP_LOGE(TAG, "CMD: REFLOW rejected – active safety fault: %s", ctx->safety.getFaultString());
        return;
    }
    if (!ctx->settings.simulationMode) {
        sensor::SensorReading topReading;
        sensor::SensorReading botReading;
        ctx->sensorMailbox.getReadings(topReading, botReading);
        if (!topReading.isValid || !botReading.isValid) {
            ESP_LOGE(TAG, "CMD: REFLOW rejected – thermocouple sensors are disconnected or invalid!");
            return;
        }
    }
    ctx->fsm.startReflow();
    ESP_LOGI(TAG, "CMD: REFLOW");
}

void executeCommandAutotune(ControlTaskContext* ctx, const FsmCommand& cmd) {
    if (ctx->safety.hasFault()) {
        ESP_LOGE(TAG, "CMD: AUTOTUNE rejected – active safety fault: %s", ctx->safety.getFaultString());
        return;
    }
    if (!ctx->settings.simulationMode) {
        sensor::SensorReading topReading;
        sensor::SensorReading botReading;
        ctx->sensorMailbox.getReadings(topReading, botReading);
        const bool sensorOk = cmd.tuneIsTop ? topReading.isValid : botReading.isValid;
        if (!sensorOk) {
            ESP_LOGE(TAG, "CMD: AUTOTUNE rejected – %s thermocouple is disconnected or invalid!",
                     cmd.tuneIsTop ? "TOP" : "BOTTOM");
            return;
        }
    }
    applySubsystemsSettings(ctx);
    clearTelemetryHistory(ctx->context);
    ctx->fsm.startAutotune(cmd.tuneIsTop, cmd.tuneTargetTemp, cmd.tuneMethod);
    ESP_LOGI(TAG, "CMD: AUTOTUNE_START (channel=%s, temp=%.1f°C, method=%s [%u])", cmd.tuneIsTop ? "TOP" : "BOTTOM",
             static_cast<double>(cmd.tuneTargetTemp), pid::getTuningMethodName(cmd.tuneMethod),
             static_cast<unsigned>(cmd.tuneMethod));
}

void executeCommandReloadSettings(ControlTaskContext* ctx, const FsmCommand& cmd) {
    const auto st = ctx->fsm.getState();
    if (isReloadAllowed(st)) {
        applySubsystemsSettings(ctx);
        if (cmd.profile != nullptr && (st == fsm::ReflowState::IDLE || st == fsm::ReflowState::DONE)) {
            ctx->fsm.setActiveProfile(*cmd.profile);
            ESP_LOGI(TAG, "New default profile '%s' set into FSM.", cmd.profile->file.c_str());
        }
        ESP_LOGI(TAG, "CMD: RELOAD_SETTINGS applied to RAM & subsystems in %s.", ctx->fsm.getStateString());
    } else {
        ESP_LOGI(TAG, "CMD: RELOAD_SETTINGS deferred – active process in state: %s", ctx->fsm.getStateString());
    }
}

void handleFsmCommand(ControlTaskContext* ctx, FsmCommand& cmd) {
    switch (cmd.type) {
    case FsmCommandType::PREHEAT:
        executeCommandPreheat(ctx, cmd);
        break;
    case FsmCommandType::REFLOW:
        executeCommandReflow(ctx);
        break;
    case FsmCommandType::STOP:
        ctx->fsm.stop();
        ESP_LOGI(TAG, "CMD: STOP");
        break;
    case FsmCommandType::SKIP_STEP:
        ctx->fsm.skipStep();
        ESP_LOGI(TAG, "CMD: SKIP_STEP");
        break;
    case FsmCommandType::RESET_FAULT:
        ctx->safety.reset();
        ctx->fsm.resetFault();
        ESP_LOGI(TAG, "CMD: RESET_FAULT (Safety watchdog released and FSM state cleared to IDLE)");
        break;
    case FsmCommandType::AUTOTUNE_START:
        executeCommandAutotune(ctx, cmd);
        break;
    case FsmCommandType::AUTOTUNE_STOP:
        ctx->fsm.stopAutotune();
        ESP_LOGI(TAG, "CMD: AUTOTUNE_STOP");
        break;
    case FsmCommandType::ENTER_BACKUP:
        ctx->fsm.enterBackupState();
        ESP_LOGI(TAG, "CMD: ENTER_BACKUP");
        break;
    case FsmCommandType::EXIT_BACKUP:
        ctx->fsm.exitBackupState();
        ESP_LOGI(TAG, "CMD: EXIT_BACKUP");
        break;
    case FsmCommandType::RELOAD_SETTINGS:
        executeCommandReloadSettings(ctx, cmd);
        break;
    }

    // Defensive memory safety: if cmd.profile was not consumed, free it to eliminate leak risk
    if (cmd.profile != nullptr) {
        // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
        delete cmd.profile;
        cmd.profile = nullptr;
    }
}

void drainCommandQueue(ControlTaskContext* ctx) {
    FsmCommand cmd;
    while (xQueueReceive(g_fsmCmdQueue, &cmd, 0) == pdTRUE) {
        handleFsmCommand(ctx, cmd);
    }
}

// ============================================================================
// Internal Helper: History Buffer Recording
// ============================================================================
constexpr bool isProcessState(fsm::ReflowState state) {
    return state == fsm::ReflowState::PREHEAT || state == fsm::ReflowState::SOAK || state == fsm::ReflowState::REFLOW ||
           state == fsm::ReflowState::COOLING || state == fsm::ReflowState::DONE || state == fsm::ReflowState::AUTOTUNE;
}

void recordHistory(SystemContext& context, const SystemContextData& ctx, fsm::ReflowState fsmState) {
    static uint32_t s_lastRecordedSec = 0xFFFFFFFF;

    if (fsmState == fsm::ReflowState::IDLE) {
        // In IDLE: do not record new points, but KEEP history buffer of last completed run intact!
        s_lastRecordedSec = 0xFFFFFFFF;
        return;
    }

    if (!isProcessState(fsmState)) {
        return;
    }

    if (ctx.elapsedSec == s_lastRecordedSec) {
        return;
    }

    if (ctx.elapsedSec == 0 && s_lastRecordedSec == 0xFFFFFFFF) {
        context.getHistory().clear();
    }
    s_lastRecordedSec = ctx.elapsedSec;

    if (context.getHistory().size() < config::Limits::MAX_HISTORY_POINTS) { // Up to 3 hours (10,800s)
        context.getHistory().push_back(
            {static_cast<uint16_t>(ctx.elapsedSec), ctx.topTemp, ctx.bottomTemp, ctx.topSetpoint, ctx.bottomSetpoint});
    }
}

// ============================================================================
// Internal Helper: SystemContext & History Synchronization
// ============================================================================
void syncSystemContext(ControlTaskContext* taskCtx, float topTemp, float botTemp,
                       const sensor::SensorReading& topReading, const sensor::SensorReading& botReading, float topPower,
                       float botPower, bool topSsrOn, bool botSsrOn) {
    if (!taskCtx->context.lock(10)) {
        return;
    }

    auto& ctx = taskCtx->context.getData();
    ctx.topTemp = topReading.isValid ? topTemp : 0.0f;
    ctx.bottomTemp = botReading.isValid ? botTemp : 0.0f;
    ctx.topSensorOk = topReading.isValid;
    ctx.bottomSensorOk = botReading.isValid;
    ctx.state = taskCtx->fsm.getState();
    ctx.stateStr = taskCtx->fsm.getStateString();
    ctx.activeProfileFile = taskCtx->fsm.getActiveProfileFile();
    ctx.preheatDone = taskCtx->fsm.isPreheatDone();
    ctx.elapsedSec = taskCtx->fsm.getElapsedSec();
    ctx.talSec = taskCtx->fsm.getTalSec();
    ctx.topSetpoint = taskCtx->fsm.getTopSetpoint();
    ctx.bottomSetpoint = taskCtx->fsm.getBottomSetpoint();
    ctx.topPower = topPower;
    ctx.bottomPower = botPower;
    ctx.fanActive = taskCtx->fsm.getFanEffective();
    ctx.lampActive = taskCtx->fsm.getLampEffective();
    ctx.ssrTopActive = topSsrOn;
    ctx.ssrBottomActive = botSsrOn;
    ctx.topStep = taskCtx->fsm.getTopStepIndex();
    ctx.bottomStep = taskCtx->fsm.getBotStepIndex();
    ctx.topSettling = taskCtx->fsm.isTopSettling();
    ctx.bottomSettling = taskCtx->fsm.isBottomSettling();
    ctx.topHolding = taskCtx->fsm.isTopHolding();
    ctx.bottomHolding = taskCtx->fsm.isBottomHolding();
    ctx.topSettleRemain = taskCtx->fsm.getTopSettleRemainSec();
    ctx.bottomSettleRemain = taskCtx->fsm.getBotSettleRemainSec();
    ctx.topHoldRemain = taskCtx->fsm.getTopHoldRemainSec();
    ctx.bottomHoldRemain = taskCtx->fsm.getBotHoldRemainSec();

    // Active PID Gains
    ctx.topPidKp = taskCtx->topPid.getKp();
    ctx.topPidKi = taskCtx->topPid.getKi();
    ctx.topPidKd = taskCtx->topPid.getKd();
    ctx.bottomPidKp = taskCtx->bottomPid.getKp();
    ctx.bottomPidKi = taskCtx->bottomPid.getKi();
    ctx.bottomPidKd = taskCtx->bottomPid.getKd();

    // Autotune Telemetry
    ctx.autotuneActive = (taskCtx->fsm.getState() == fsm::ReflowState::AUTOTUNE);
    ctx.autotuneFinished = taskCtx->fsm.getAutotuner().isFinished();
    ctx.autotuneIsTop = taskCtx->fsm.getAutotuner().isTop();
    ctx.autotuneMethod = static_cast<uint8_t>(taskCtx->fsm.getAutotuner().getTuningMethod());
    ctx.autotuneProgress = taskCtx->fsm.getAutotuner().getProgressPercent();
    ctx.autotuneTargetTemp = taskCtx->fsm.getAutotuner().getTargetTemp();
    ctx.autotuneKp = 0.0f;
    ctx.autotuneKi = 0.0f;
    ctx.autotuneKd = 0.0f;
    if (ctx.autotuneFinished) {
        taskCtx->fsm.getAutotuner().getResults(ctx.autotuneKp, ctx.autotuneKi, ctx.autotuneKd);
    }

    // Copy Step Markers
    ctx.stepMarkers.clear();
    const auto* markers = taskCtx->fsm.getStepMarkers();
    size_t count = taskCtx->fsm.getMarkerCount();
    for (size_t i = 0; i < count; ++i) {
        ctx.stepMarkers.push_back(markers[i]);
    }

    // Record History Buffer for active process (every 1 second)
    recordHistory(taskCtx->context, ctx, taskCtx->fsm.getState());

    taskCtx->context.unlock();
}

} // anonymous namespace

// ============================================================================
// Core 1 Real-Time Synchronous Control Loop Task (5 Hz / 200 ms)
// Governed by Central System Timing (config::Timing::CONTROL_LOOP_PERIOD_MS)
// ============================================================================

void controlTask(void* pvParameters) {
    auto* ctx = static_cast<ControlTaskContext*>(pvParameters);
    ESP_LOGI(TAG, "Control Task started on Core %d (Priority %d, Period: %lu ms)", xPortGetCoreID(),
             static_cast<int>(uxTaskPriorityGet(nullptr)),
             static_cast<unsigned long>(config::Timing::CONTROL_LOOP_PERIOD_MS));

    // Register with ESP-IDF Task Watchdog Timer
    esp_task_wdt_add(nullptr);

    constexpr uint32_t DT_MS = config::Timing::CONTROL_LOOP_PERIOD_MS;
    TickType_t lastWakeTime = xTaskGetTickCount();
    const TickType_t frequency = pdMS_TO_TICKS(DT_MS);
    fsm::ReflowState prevFsmState = fsm::ReflowState::IDLE;

    while (true) {
        esp_task_wdt_reset();

        // 1. Read Sensors or Update Thermal Simulation
        float topTemp = 25.0f;
        float botTemp = 25.0f;
        sensor::SensorReading topReading;
        sensor::SensorReading botReading;
        readSensorsOrSim(ctx, DT_MS, topTemp, botTemp, topReading, botReading);

        // 2. Drain FSM Command Queue (thread-safe Core 0 -> Core 1)
        drainCommandQueue(ctx);

        // 3. Tick State Machine (Governed by DT_MS)
        ctx->fsm.update(topTemp, botTemp, DT_MS);

        fsm::ReflowState currentFsmState = ctx->fsm.getState();
        if (prevFsmState == fsm::ReflowState::AUTOTUNE && currentFsmState != fsm::ReflowState::AUTOTUNE) {
            if (ctx->fsm.getAutotuner().isFinished()) {
                ctx->storage.savePidLibrary(ctx->fsm.getPidLibrary());
                ESP_LOGI(TAG, "AUTOTUNE completed – auto-saved new PID gains to LittleFS.");
            }
        }
        if (prevFsmState != fsm::ReflowState::IDLE && currentFsmState == fsm::ReflowState::IDLE) {
            applySubsystemsSettings(ctx);
        }
        prevFsmState = currentFsmState;

        // 4. Compute PID Outputs & Update Actuators
        ctx->topPid.compute();
        ctx->bottomPid.compute();

        float topPower = ctx->topPid.getOutput();
        float botPower = ctx->bottomPid.getOutput();

        // Fail-Safe Hardware Interlock (Defense-in-Depth):
        // If a thermocouple is disconnected or invalid (!isValid), the heater power
        // MUST be clamped strictly to 0.0% and PID integral state reset,
        // even if the Safety Watchdog is disabled for testbench experiments.
        if (!topReading.isValid) {
            topPower = 0.0f;
            ctx->topPid.reset();
        }
        if (!botReading.isValid) {
            botPower = 0.0f;
            ctx->bottomPid.reset();
        }

        ctx->topModulator.setPower(topPower);
        ctx->bottomModulator.setPower(botPower);

        const bool topSsrOn = ctx->topModulator.getState();
        const bool botSsrOn = ctx->bottomModulator.getState();

        // Publish synchronized atomic snapshot for safety_task (Single-Writer, lock-free)
        ctx->sensorMailbox.publish(topReading, botReading, topPower, botPower, ctx->fsm.getTopSetpoint(),
                                   ctx->fsm.getBottomSetpoint());

        // 5. Update Shared SystemContext for Core 0
        syncSystemContext(ctx, topTemp, botTemp, topReading, botReading, topPower, botPower, topSsrOn, botSsrOn);

        // Wait until next 200ms cycle (5 Hz)
        vTaskDelayUntil(&lastWakeTime, frequency);
    }
}

} // namespace app
