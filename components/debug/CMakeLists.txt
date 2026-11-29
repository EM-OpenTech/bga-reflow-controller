# SPDX-FileCopyrightText: 2026 EM-OpenTech
# SPDX-License-Identifier: AGPL-3.0-or-later

idf_component_register(
    SRCS "crash_log.cpp" "diagnostic_bundle.cpp"
    INCLUDE_DIRS "include" "."
    REQUIRES esp_system esp_timer esp_http_server log freertos cjson espcoredump esp_app_format esp_partition
    PRIV_REQUIRES esp_rom
)
