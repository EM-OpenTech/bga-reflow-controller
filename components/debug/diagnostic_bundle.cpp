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
 * @file diagnostic_bundle.cpp
 * @brief Implementation of One-Click Diagnostics Bundle builder.
 *
 * @copyright Copyright (C) 2026 EM-OpenTech, AGPL-3.0-or-later
 * @see https://github.com/EM-OpenTech/bga-reflow-controller
 */

#include "debug/diagnostic_bundle.hpp"
#include "cJSON.h"
#include "debug/crash_log.hpp"
#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#if defined(ESP_PLATFORM)
#include "esp_app_desc.h"
#include "esp_core_dump.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#endif

namespace {

// ============================================================================
// RAII cJSON Smart Pointer
// ============================================================================

struct CJsonDeleter {
    void operator()(cJSON* ptr) const noexcept {
        if (ptr != nullptr) {
            cJSON_Delete(ptr);
        }
    }
};
using UniqueCJson = std::unique_ptr<cJSON, CJsonDeleter>;

constexpr char BASE64_TABLE[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

void appendCoredumpSection(cJSON* root) {
    UniqueCJson coredumpObj(cJSON_CreateObject());
    if (!coredumpObj) {
        return;
    }

#if defined(ESP_PLATFORM) && CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH
    if (esp_core_dump_image_check() != ESP_OK) {
        cJSON_AddBoolToObject(coredumpObj.get(), "available", 0);
        cJSON_AddItemToObject(root, "coredump", coredumpObj.release());
        return;
    }

    size_t cdAddr = 0;
    size_t cdSize = 0;
    if (esp_core_dump_image_get(&cdAddr, &cdSize) != ESP_OK || cdSize == 0) {
        cJSON_AddBoolToObject(coredumpObj.get(), "available", 0);
        cJSON_AddItemToObject(root, "coredump", coredumpObj.release());
        return;
    }

    cJSON_AddBoolToObject(coredumpObj.get(), "available", 1);
    cJSON_AddNumberToObject(coredumpObj.get(), "imageSizeBytes", static_cast<double>(cdSize));

    std::array<char, 256> panicReason{};
    if (esp_core_dump_get_panic_reason(panicReason.data(), panicReason.size()) == ESP_OK) {
        cJSON_AddStringToObject(coredumpObj.get(), "panicReason", panicReason.data());
    }

    const esp_partition_t* part =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP, nullptr);
    if (part != nullptr && cdAddr >= part->address) {
        const size_t offset = cdAddr - part->address;
        if (offset + cdSize <= part->size) {
            std::vector<uint8_t> rawDump(cdSize);
            if (esp_partition_read(part, offset, rawDump.data(), cdSize) == ESP_OK) {
                const std::string encoded = debug::base64Encode(rawDump.data(), rawDump.size());
                cJSON_AddStringToObject(coredumpObj.get(), "imageBase64", encoded.c_str());
            }
        }
    }
#else
    cJSON_AddBoolToObject(coredumpObj.get(), "available", 0);
#endif

    cJSON_AddItemToObject(root, "coredump", coredumpObj.release());
}

void appendFirmwareSection(cJSON* root) {
    UniqueCJson fwObj(cJSON_CreateObject());
    if (!fwObj) {
        return;
    }

#if defined(ESP_PLATFORM)
    const esp_app_desc_t* appDesc = esp_app_get_description();
    if (appDesc != nullptr) {
        cJSON_AddStringToObject(fwObj.get(), "version", appDesc->version);
        cJSON_AddStringToObject(fwObj.get(), "idfVersion", appDesc->idf_ver);
        cJSON_AddStringToObject(fwObj.get(), "buildDate", appDesc->date);
        cJSON_AddStringToObject(fwObj.get(), "buildTime", appDesc->time);

        std::array<char, 65> shaHex{};
        for (size_t i = 0; i < 32; ++i) {
            snprintf(&shaHex[i * 2], 3, "%02x", static_cast<unsigned>(appDesc->app_elf_sha256[i]));
        }
        shaHex[64] = '\0';
        cJSON_AddStringToObject(fwObj.get(), "appElfSha256", shaHex.data());
    }
    const double uptimeSec = static_cast<double>(esp_timer_get_time()) / 1000000.0;
    const uint64_t upTotalSec = static_cast<uint64_t>(uptimeSec);
    std::array<char, 32> uptimeBuf{};
    snprintf(uptimeBuf.data(), uptimeBuf.size(), "%lluh %02llum %02llus",
             static_cast<unsigned long long>(upTotalSec / 3600ULL),
             static_cast<unsigned long long>((upTotalSec % 3600ULL) / 60ULL),
             static_cast<unsigned long long>(upTotalSec % 60ULL));
    cJSON_AddStringToObject(fwObj.get(), "uptime", uptimeBuf.data());
    cJSON_AddNumberToObject(fwObj.get(), "uptimeSec", uptimeSec);
#else
    cJSON_AddStringToObject(fwObj.get(), "version", "host-test");
    cJSON_AddStringToObject(fwObj.get(), "uptime", "0h 00m 00s");
    cJSON_AddNumberToObject(fwObj.get(), "uptimeSec", 0.0);
#endif

    cJSON_AddItemToObject(root, "firmware", fwObj.release());
}

void appendStatusObject(cJSON* root, const std::string& statusJson) {
    if (statusJson.empty()) {
        return;
    }
    UniqueCJson parsed(cJSON_Parse(statusJson.c_str()));
    if (!parsed) {
        return;
    }

    // Remove fields already in "firmware" or frontend-only static tables
    static constexpr const char* REDUNDANT_KEYS[] = {"firmwareVersion", "idfVersion",  "buildDate",     "buildTime",
                                                     "limits",          "resolutions", "schemaVersions"};
    for (const char* key : REDUNDANT_KEYS) {
        cJSON_DeleteItemFromObjectCaseSensitive(parsed.get(), key);
    }

    cJSON_AddItemToObject(root, "status", parsed.release());
}

void appendOptionalJsonObject(cJSON* root, const char* key, const std::string& jsonStr) {
    if (jsonStr.empty()) {
        return;
    }
    UniqueCJson parsed(cJSON_Parse(jsonStr.c_str()));
    if (parsed) {
        cJSON_AddItemToObject(root, key, parsed.release());
    }
}

std::string buildMultilineJsonArray(const std::string& text, const char* indent) {
    std::string out = "[\n";
    bool first = true;
    size_t start = 0;

    while (start < text.size()) {
        const size_t end = text.find('\n', start);
        const size_t len = (end == std::string::npos) ? (text.size() - start) : (end - start);
        std::string line = text.substr(start, len);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (!line.empty()) {
            UniqueCJson strItem(cJSON_CreateString(line.c_str()));
            if (strItem) {
                char* escaped = cJSON_PrintUnformatted(strItem.get());
                if (escaped != nullptr) {
                    if (!first) {
                        out += ",\n";
                    }
                    out += indent;
                    out += '\t';
                    out += escaped;
                    cJSON_free(escaped);
                    first = false;
                }
            }
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }

    if (first) {
        return "[]";
    }
    out += '\n';
    out += indent;
    out += ']';
    return out;
}

void replaceArrayPlaceholder(std::string& json, const char* key, const std::string& text, const char* indent) {
    const std::string target = std::string("\"") + key + "\":\t[]";
    const size_t pos = json.find(target);
    if (pos == std::string::npos) {
        return;
    }
    const std::string replacement = std::string("\"") + key + "\":\t" + buildMultilineJsonArray(text, indent);
    json.replace(pos, target.size(), replacement);
}

} // namespace

namespace debug {

// ============================================================================
// Public Diagnostic Bundle API
// ============================================================================

std::string base64Encode(const uint8_t* data, size_t len) {
    if (data == nullptr || len == 0) {
        return "";
    }

    std::string out;
    out.reserve(((len + 2) / 3) * 4);

    for (size_t i = 0; i < len; i += 3) {
        const uint32_t octetA = data[i];
        const uint32_t octetB = (i + 1 < len) ? data[i + 1] : 0U;
        const uint32_t octetC = (i + 2 < len) ? data[i + 2] : 0U;
        const uint32_t triple = (octetA << 16U) | (octetB << 8U) | octetC;

        out.push_back(BASE64_TABLE[(triple >> 18U) & 0x3FU]);
        out.push_back(BASE64_TABLE[(triple >> 12U) & 0x3FU]);
        out.push_back((i + 1 < len) ? BASE64_TABLE[(triple >> 6U) & 0x3FU] : '=');
        out.push_back((i + 2 < len) ? BASE64_TABLE[triple & 0x3FU] : '=');
    }

    return out;
}

bool hasValidCoreDump() {
#if defined(ESP_PLATFORM) && CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH
    return (esp_core_dump_image_check() == ESP_OK);
#else
    return false;
#endif
}

bool clearCoreDump() {
#if defined(ESP_PLATFORM) && CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH
    return (esp_core_dump_image_erase() == ESP_OK);
#else
    return true;
#endif
}

std::string buildDiagnosticBundleJson(const DiagnosticBundleInput& input) {
    UniqueCJson root(cJSON_CreateObject());
    if (!root) {
        return "{}";
    }

    // 1. Firmware & Reset Metadata
    appendFirmwareSection(root.get());

    // 2. Live System Status (deduplicated) & Machine Settings
    appendStatusObject(root.get(), input.statusJson);
    appendOptionalJsonObject(root.get(), "settings", input.settingsJson);

    // 3. Live In-RAM CLI Ring Buffer & Rotated LittleFS Crash Reports (placeholders expanded multiline)
    cJSON_AddItemToObject(root.get(), "liveCliLog", cJSON_CreateArray());

    UniqueCJson crashesObj(cJSON_CreateObject());
    if (crashesObj) {
        cJSON_AddItemToObject(crashesObj.get(), "lastCrash", cJSON_CreateArray());
        cJSON_AddItemToObject(crashesObj.get(), "prevCrash", cJSON_CreateArray());
        cJSON_AddItemToObject(root.get(), "crashLogs", crashesObj.release());
    }

    // 4. Optional Flash Coredump (included only when present & valid)
    appendCoredumpSection(root.get());

    char* printed = cJSON_Print(root.get());
    if (printed == nullptr) {
        return "{}";
    }
    std::string result(printed);
    cJSON_free(printed);

    replaceArrayPlaceholder(result, "liveCliLog", getLiveRingLog(), "\t");
    replaceArrayPlaceholder(result, "lastCrash", getCrashLog(), "\t\t");
    replaceArrayPlaceholder(result, "prevCrash", getPrevCrashLog(), "\t\t");
    return result;
}

namespace {

bool writeStr(ChunkWriter writeChunk, void* ctx, const char* str) {
    if (str == nullptr) {
        return true;
    }
    const size_t len = std::strlen(str);
    return (len == 0) || writeChunk(str, len, ctx);
}

bool streamLinesFromMemory(ChunkWriter writeChunk, void* ctx, const std::string& text, const char* indent) {
    if (!writeStr(writeChunk, ctx, "[\n")) {
        return false;
    }
    bool first = true;
    size_t start = 0;
    while (start < text.size()) {
        const size_t end = text.find('\n', start);
        const size_t len = (end == std::string::npos) ? (text.size() - start) : (end - start);
        std::string line = text.substr(start, len);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (!line.empty()) {
            UniqueCJson strItem(cJSON_CreateString(line.c_str()));
            if (strItem) {
                char* escaped = cJSON_PrintUnformatted(strItem.get());
                if (escaped != nullptr) {
                    const bool ok = (first || writeStr(writeChunk, ctx, ",\n")) && writeStr(writeChunk, ctx, indent) &&
                                    writeStr(writeChunk, ctx, "\t") && writeStr(writeChunk, ctx, escaped);
                    cJSON_free(escaped);
                    if (!ok) {
                        return false;
                    }
                    first = false;
                }
            }
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    if (first) {
        return true; // Caller already wrote "[\n", close cleanly
    }
    return writeStr(writeChunk, ctx, "\n") && writeStr(writeChunk, ctx, indent) && writeStr(writeChunk, ctx, "]");
}

bool streamLinesFromFile(ChunkWriter writeChunk, void* ctx, const char* path, const char* indent) {
    FILE* f = (path != nullptr) ? fopen(path, "r") : nullptr;
    if (f == nullptr) {
        return writeStr(writeChunk, ctx, "[]");
    }

    bool first = true;
    std::array<char, 512> lineBuf{};
    while (fgets(lineBuf.data(), static_cast<int>(lineBuf.size()), f) != nullptr) {
        size_t len = std::strlen(lineBuf.data());
        while (len > 0 && (lineBuf[len - 1] == '\n' || lineBuf[len - 1] == '\r')) {
            lineBuf[--len] = '\0';
        }
        if (len == 0) {
            continue;
        }
        if (first && !writeStr(writeChunk, ctx, "[\n")) {
            fclose(f);
            return false;
        }
        UniqueCJson strItem(cJSON_CreateString(lineBuf.data()));
        if (strItem) {
            char* escaped = cJSON_PrintUnformatted(strItem.get());
            if (escaped != nullptr) {
                const bool ok = (first || writeStr(writeChunk, ctx, ",\n")) && writeStr(writeChunk, ctx, indent) &&
                                writeStr(writeChunk, ctx, "\t") && writeStr(writeChunk, ctx, escaped);
                cJSON_free(escaped);
                if (!ok) {
                    fclose(f);
                    return false;
                }
                first = false;
            }
        }
    }
    fclose(f);

    if (first) {
        return writeStr(writeChunk, ctx, "[]");
    }
    return writeStr(writeChunk, ctx, "\n") && writeStr(writeChunk, ctx, indent) && writeStr(writeChunk, ctx, "]");
}

bool streamCoreDumpSection(ChunkWriter writeChunk, void* ctx) {
#if defined(ESP_PLATFORM) && CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH
    size_t cdAddr = 0;
    size_t cdSize = 0;
    const esp_partition_t* part =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP, nullptr);
    if (esp_core_dump_image_check() != ESP_OK || esp_core_dump_image_get(&cdAddr, &cdSize) != ESP_OK || cdSize == 0 ||
        part == nullptr || cdAddr < part->address || (cdAddr - part->address) + cdSize > part->size) {
        return writeStr(writeChunk, ctx, "\t\"coredump\":\t{\n\t\t\"available\":\tfalse\n\t}\n");
    }

    std::array<char, 128> sizeHeader{};
    snprintf(sizeHeader.data(), sizeHeader.size(),
             "\t\"coredump\":\t{\n\t\t\"available\":\ttrue,\n\t\t\"imageSizeBytes\":\t%zu", cdSize);
    if (!writeStr(writeChunk, ctx, sizeHeader.data())) {
        return false;
    }

    std::array<char, 256> panicReason{};
    if (esp_core_dump_get_panic_reason(panicReason.data(), panicReason.size()) == ESP_OK) {
        UniqueCJson prItem(cJSON_CreateString(panicReason.data()));
        if (prItem) {
            char* escaped = cJSON_PrintUnformatted(prItem.get());
            if (escaped != nullptr) {
                const bool ok =
                    writeStr(writeChunk, ctx, ",\n\t\t\"panicReason\":\t") && writeStr(writeChunk, ctx, escaped);
                cJSON_free(escaped);
                if (!ok) {
                    return false;
                }
            }
        }
    }

    if (!writeStr(writeChunk, ctx, ",\n\t\t\"imageBase64\":\t\"")) {
        return false;
    }

    // Stream flash coredump in 3072-byte chunks (exact multiple of 3 -> no intermediate '=' padding)
    const size_t baseOffset = cdAddr - part->address;
    std::array<uint8_t, 3072> rawChunk{};
    size_t pos = 0;
    while (pos < cdSize) {
        const size_t toRead = std::min(rawChunk.size(), cdSize - pos);
        if (esp_partition_read(part, baseOffset + pos, rawChunk.data(), toRead) != ESP_OK) {
            return false;
        }
        const std::string encoded = base64Encode(rawChunk.data(), toRead);
        if (!writeChunk(encoded.data(), encoded.size(), ctx)) {
            return false;
        }
        pos += toRead;
    }

    return writeStr(writeChunk, ctx, "\"\n\t}\n");
#else
    return writeStr(writeChunk, ctx, "\t\"coredump\":\t{\n\t\t\"available\":\tfalse\n\t}\n");
#endif
}

} // namespace

bool streamDiagnosticBundleJson(const DiagnosticBundleInput& input, ChunkWriter writeChunk, void* ctx) {
    if (writeChunk == nullptr) {
        return false;
    }

    // 1. Build small metadata/status/settings header via cJSON
    UniqueCJson root(cJSON_CreateObject());
    if (!root) {
        return false;
    }
    appendFirmwareSection(root.get());
    appendStatusObject(root.get(), input.statusJson);
    appendOptionalJsonObject(root.get(), "settings", input.settingsJson);

    char* printed = cJSON_Print(root.get());
    if (printed == nullptr) {
        return false;
    }
    std::string headerJson(printed);
    cJSON_free(printed);

    // Replace closing "}" with "," to append streamed sections
    const size_t closePos = headerJson.rfind('}');
    if (closePos == std::string::npos) {
        return false;
    }
    headerJson.replace(closePos, 1, ",\n");
    if (!writeChunk(headerJson.data(), headerJson.size(), ctx)) {
        return false;
    }

    // 2. Stream liveCliLog from RAM ring buffer
    const std::string liveLog = getLiveRingLog();
    if (!writeStr(writeChunk, ctx, "\t\"liveCliLog\":\t")) {
        return false;
    }
    if (liveLog.empty()) {
        if (!writeStr(writeChunk, ctx, "[]")) {
            return false;
        }
    } else if (!streamLinesFromMemory(writeChunk, ctx, liveLog, "\t")) {
        return false;
    }

    // 3. Stream rotated crashLogs directly from LittleFS line-by-line
    if (!writeStr(writeChunk, ctx, ",\n\t\"crashLogs\":\t{\n\t\t\"lastCrash\":\t") ||
        !streamLinesFromFile(writeChunk, ctx, CRASH_LOG_FILE_PATH, "\t\t") ||
        !writeStr(writeChunk, ctx, ",\n\t\t\"prevCrash\":\t") ||
        !streamLinesFromFile(writeChunk, ctx, CRASH_LOG_PREV_FILE_PATH, "\t\t") ||
        !writeStr(writeChunk, ctx, "\n\t},\n")) {
        return false;
    }

    // 4. Stream coredump base64 directly from flash partition in 3 KB chunks
    if (!streamCoreDumpSection(writeChunk, ctx)) {
        return false;
    }

    return writeStr(writeChunk, ctx, "}\n");
}

} // namespace debug
