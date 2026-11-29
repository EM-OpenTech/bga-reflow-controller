<!--
SPDX-FileCopyrightText: 2026 EM-OpenTech
SPDX-License-Identifier: AGPL-3.0-or-later
-->

# Debug, Crash-Log & Diagnostics Bundle (`components/debug`)

## Overview
The `debug` component provides permanent post-mortem crash recording and a one-click diagnostics export for the BGA Reflow Controller:

1. **`crash_log` (Post-Mortem Flight Recorder):**
   - Captures all `ESP_LOG*` CLI output into a 32 KB circular ring buffer in `__NOINIT_ATTR` RAM (survives CPU panics, Guru Meditation exceptions, `INT_WDT`, `TASK_WDT`, and brownouts).
   - On reboot after a crash, rotates `/littlefs/logs/last_crash.txt` $\rightarrow$ `/littlefs/logs/prev_crash.txt` and atomically writes the new report (`.tmp` + `rename()`), preserving the **last 2 crashes** with bounded storage usage.
   - Records an RTC/NTP UTC timestamp when system time is synchronized.
2. **`diagnostic_bundle` (One-Click Diagnostics Export):**
   - Builds a pretty-printed JSON bundle (`bga-diagnostics.json`) containing:
     - `firmware` (`version`, `idfVersion`, `buildDate`, `buildTime`, `appElfSha256`, `uptimeSec`, `resetReason`)
     - `status` (live FSM state, heap, FreeRTOS task stack high-watermarks, boot POST report, LittleFS metrics — deduplicated without UI `limits`/`resolutions`)
     - `settings` (active `MachineSettings`; Wi-Fi credentials remain isolated in NVS)
     - `liveCliLog` (chronological array of current in-RAM CLI lines)
     - `crashLogs` (`lastCrash` and `prevCrash` as chronological line arrays)
     - `coredump` (when a valid flash coredump exists: `imageSizeBytes`, `panicReason`, and `imageBase64` ELF dump)

---

## REST API Endpoints

| Endpoint | Method | Response | Description |
| :--- | :---: | :---: | :--- |
| `/api/diagnostics` | `GET` | `application/json` | Downloads the complete `bga-diagnostics.json` bundle (including flash coredump if present). |
| `/api/crashlog` | `GET` | `text/plain` | Streams the latest persisted post-mortem crash report (`/littlefs/logs/last_crash.txt`). |

---

## Decoding `coredump.imageBase64`
When a user submits a `bga-diagnostics.json` with `"coredump": { "available": true, ... }`, decode `imageBase64` into `coredump.bin` and inspect it against the matching firmware `.elf` (identified via `firmware.appElfSha256`):

```bash
python3 -c "import json,base64; d=json.load(open('bga-diagnostics.json')); open('coredump.bin','wb').write(base64.b64decode(d['coredump']['imageBase64']))"
esp-coredump info_corefile -c coredump.bin build/bga_reflow_controller.elf
```
