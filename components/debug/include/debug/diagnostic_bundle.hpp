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
 * @file diagnostic_bundle.hpp
 * @brief One-click system diagnostics bundle builder (status, settings, logs, coredump).
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#pragma once
#ifndef DEBUG_DIAGNOSTIC_BUNDLE_HPP
#define DEBUG_DIAGNOSTIC_BUNDLE_HPP

#include <cstddef>
#include <cstdint>
#include <string>

namespace debug {

// ============================================================================
// Diagnostic Bundle Input & API
// ============================================================================

struct DiagnosticBundleInput {
    std::string statusJson;   ///< Optional /api/status JSON snapshot
    std::string settingsJson; ///< Optional serialized MachineSettings JSON (no NVS secrets)
};

/**
 * @brief Encodes a binary byte buffer into standard RFC 4648 Base64.
 * @param data Pointer to raw bytes.
 * @param len Byte length.
 * @return Base64-encoded string.
 */
[[nodiscard]] std::string base64Encode(const uint8_t* data, size_t len);

/**
 * @brief Checks whether a valid coredump image exists in the flash coredump partition.
 * @return true If a valid coredump image is available for download.
 */
[[nodiscard]] bool hasValidCoreDump();

/**
 * @brief Erases any stored coredump image from the flash coredump partition.
 * @return true On success (or when running on host).
 */
bool clearCoreDump();

/**
 * @brief Builds a complete JSON diagnostics bundle containing firmware info,
 *        system status, machine settings, live CLI ring buffer, last 2 crash logs,
 *        and optional coredump data (if present in flash).
 * @param input Pre-collected status and settings JSON snapshots.
 * @return Formatted JSON string.
 */
[[nodiscard]] std::string buildDiagnosticBundleJson(const DiagnosticBundleInput& input);

/// Callback used by streamDiagnosticBundleJson to emit output chunks incrementally.
using ChunkWriter = bool (*)(const char* data, size_t len, void* ctx);

/**
 * @brief Streams the complete JSON diagnostics bundle in small chunks (low RAM footprint).
 * @param input Pre-collected status and settings JSON snapshots.
 * @param writeChunk Callback invoked for each output chunk; return false to abort.
 * @param ctx Opaque user pointer forwarded to writeChunk.
 * @return true If the entire bundle was streamed successfully.
 */
bool streamDiagnosticBundleJson(const DiagnosticBundleInput& input, ChunkWriter writeChunk, void* ctx);

} // namespace debug

#endif // DEBUG_DIAGNOSTIC_BUNDLE_HPP
