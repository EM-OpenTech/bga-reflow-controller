# SPDX-FileCopyrightText: 2026 EM-OpenTech
# SPDX-License-Identifier: AGPL-3.0-or-later

idf_component_register(
    SRCS
        "src/pid_controller.cpp"
        "src/pid_autotuner.cpp"
        "src/pid_basic_core.cpp"
    INCLUDE_DIRS "include"
    REQUIRES
        "sTune-2.4.0_Library"
        "config"
    PRIV_REQUIRES
        "log"
)

target_enable_strict_warnings(${COMPONENT_LIB})
