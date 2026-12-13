# SPDX-FileCopyrightText: 2026 EM-OpenTech
# SPDX-License-Identifier: AGPL-3.0-or-later

idf_component_register(
    SRCS "output_manager.cpp" "ssr_modulator.cpp" "buzzer_player.cpp"
    INCLUDE_DIRS "include"
    REQUIRES config driver esp_driver_gpio esp_timer freertos
    PRIV_REQUIRES log
)

target_enable_strict_warnings(${COMPONENT_LIB})
