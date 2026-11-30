# SPDX-FileCopyrightText: 2026 EM-OpenTech
# SPDX-License-Identifier: AGPL-3.0-or-later

idf_component_register(
    SRCS "filter_chain.cpp"
    INCLUDE_DIRS "include"
)

target_enable_strict_warnings(${COMPONENT_LIB})
