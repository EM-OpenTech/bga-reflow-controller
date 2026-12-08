# Custom-Pid-Library (`PidBasicCore`) – Tuning & User Guide

This guide explains in plain, non-programmer language how the PID controller works, what each setting does to your heating behavior, and which safe starting values you can use to tune your oven or preheater without risk.

---

## 1. Quick Overview: What Does This Controller Do?

Think of a PID controller like **cruise control in a car**, just for temperature:
* Simple open-loop power (“run heater at 60% for 5 minutes”) does not notice if a cold draft cools the PCB or if the board is already overheating.
* A **PID controller** continuously measures the real temperature (**Process Variable / `PV`**), compares it to your target (**Setpoint / `SP`**), and automatically adjusts the heater power (**Control Variable / `CV`**) between `0%` and `100%`.

### Which File Does What?
* **`include/pid/pid_types.hpp` (The Settings Form):** Defines all available switches, modes, and parameters (`PidConfig` and `PidTunings`), including safe default values.
* **`include/pid/pid_basic_core.hpp` & `src/pid/pid_basic_core.cpp` (The Control Brain):** Computes the exact heater output in `%` on every loop tick (e.g. every 200 ms) from your setpoint and measurement.

---

## 2. The 3 Core Terms (P, I, D) – Explained Without Math Jargon

Every PID controller combines three forces to calculate heater power:

### P (`kp`) – Immediate Force (“Gas Pedal”)
Reacts immediately to the current temperature gap (`Setpoint - Measurement`).
* **Too low:** Heating feels sluggish and takes forever to reach target.
* **Too high:** Heater stays at full power too long, overshoots the target, and oscillates back and forth.

### I (`ki`) – Endurance / Accuracy (“Heat-Loss Compensation”)
Accumulates small remaining errors over time. In an open-air system, the PCB constantly loses heat to the room—a P-only controller would stall a few degrees below target. The I-term slowly pushes power up until the temperature matches the target **exactly**.
* **Too low:** Temperature stalls below target (e.g., stays at `146 °C` when `150 °C` is requested).
* **Too high:** Integrator builds up too much during heat-up and causes slow, heavy **overshoot**.

### D (`kd`) – The Brake (“Look-Ahead”)
Watches **how fast** the temperature is currently rising. If temperature climbs rapidly, the D-term reduces heater power *before* the target is reached. This is especially valuable for **ceramic heaters**, which keep radiating stored heat even after power is turned down.
* **Too low / 0:** No active braking (often fine for slow ramps or gentle `P`/`I` settings).
* **Too high:** Tiny sensor noise spikes cause the heater output to jitter nervously.

---

## 3. All Configurable Parameters in Detail

### Terminology Translator (Control Theory & QuickPID Terms)

| Term (in code / tools) | Practical Meaning |
| :--- | :--- |
| **`SP`** (*Setpoint*) | Target temperature in °C. |
| **`PV`** (*Process Variable*) | Measured PCB temperature in °C. |
| **`CV`** (*Control Variable*) | Computed heater output in `%` (e.g. `0–100%`). |
| **`pOnError`** (`setpointWeightP = 1.0`) | P-term reacts fully to setpoint steps (fast kick-off, higher overshoot risk). |
| **`pOnMeasurement`** (`setpointWeightP = 0.0`) | P-term ignores setpoint jumps and only reacts to measurement changes (very gentle). |
| **50/50 Mix** (`setpointWeightP = 0.5`) | Smooth blend: half P-kick on setpoint jumps, full pushback against disturbances. |
| **`dOnMeasurement` / `PI-D`** (`setpointWeightD = 0.0`) | D-brake acts **only on measurement**—prevents a sudden 100% power spike (*Derivative Kick*) on new temperature steps. **(Default)** |
| **`dOnError`** (`setpointWeightD = 1.0`) | D-term also differentiates setpoint steps (causes a sharp power spike on step changes). |
| **`I-PD`** (`setpointWeightP = 0.0`, `setpointWeightD = 0.0`) | Neither P nor D reacts to setpoint changes—only I drives heat-up. Ultra-smooth, but slow. |
| **`Real-D`** (`dFilterTauSec > 0`) | D-term with built-in low-pass filter to suppress sensor noise. |
| **`Clamping` / `iAwClamp`** | Freezes the I-term as soon as output hits `100%` (or `0%`). |
| **`BackCalculation`** | Actively bleeds excess I-term down while output is saturated (softer recovery). |
| **`Ti` / `Td`** (ISA Standard Form) | Classic time constants in seconds (`Ti` = reset time, `Td` = derivative time). Converted via `convertIsaToParallel()`: $K_i = K_p / T_i$, $K_d = K_p \cdot T_d$. |

---

### Complete Parameter Reference (`PidTunings` & `PidConfig`)

| Parameter | Unit | Allowed (Min – Max) | Recommended (Heater / Reflow) | Default | Effect on Heating Behavior |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **`kp`** | `%/°C` | `>= 0.0` (typical `0.0 – 50.0`) | `1.0 – 12.0` | `0.0` | **High:** Fast heat-up, stiff hold, oscillates if too high. **Low:** Slow, calm. |
| **`ki`** | `%/(°C·s)` | `>= 0.0` (typical `0.0 – 2.0`) | `0.01 – 0.30` | `0.0` | **High:** Eliminates steady-state error quickly, causes overshoot. **Low:** Smooth, slow trim. |
| **`kd`** | `(%·s)/°C` | `>= 0.0` (typical `0.0 – 100.0`) | `0.0 – 25.0` | `0.0` | **High:** Strong braking on fast rises, noisy if unfiltered. **0:** Pure PI control. |
| **`setpointWeightP`** ($b$) | Factor | `0.0 – 1.0` | `0.5 – 1.0` | `1.0` | **`1.0`:** Full P-kick on setpoint steps. **`0.5–0.7`:** Gentler start, much less overshoot on ceramic heaters. **`0.0`:** Very gentle (`pOnMeasurement`). |
| **`setpointWeightD`** ($c$) | Factor | `0.0 – 1.0` | **`0.0`** | `0.0` | **`0.0` (`dOnMeasurement`):** Zero derivative kick on step changes. **`> 0`:** Causes power spike on setpoint steps. |
| **`dFilterTauSec`** ($\tau_d$) | Seconds | `>= 0.0` (typical `0.0 – 5.0`) | `0.4 – 1.0` (at `dt = 0.2 s`) | `0.0` | **`0.0`:** Unfiltered (only for ultra-clean sensors). **`0.4–1.0 s`:** Smooths Type-K noise cleanly without making D sluggish. |
| **`trackingTimeSec`** ($T_t$) | Seconds | `>= 0.0` (`0.0` = Auto) | **`0.0`** (Auto) or `2.0 – 20.0` | `0.0` | `BackCalculation` only: **`0.0`** auto-computes $\sqrt{K_d/K_i}$ (or $K_p/K_i$). **Smaller:** Bleeds I-term faster. **Larger:** Gentler. |
| **`outMinPercent`** | `%` | `< outMaxPercent` | `0.0` | `0.0` | Lower output limit (normally `0%`). |
| **`outMaxPercent`** | `%` | `> outMinPercent` | `40.0 – 60.0` (Test) / `100.0` (Run) | `100.0` | Hard upper power cap (great safety limit during initial tests). |
| **`direction`** | Mode | `Direct` / `Reverse` | **`Direct`** | `Direct` | **`Direct`:** Output increases when PV < SP (Heating). **`Reverse`:** Opposite (Cooling/Fan). |
| **`integralMode`** | Mode | `BackwardEuler` / `Tustin` | `BackwardEuler` | `BackwardEuler` | **`BackwardEuler`:** Very robust. **`Tustin`:** Slightly higher numerical accuracy. |
| **`antiWindupMode`** | Mode | `Clamping` / `BackCalculation` | `Clamping` | `Clamping` | **`Clamping`:** Freezes I-term at 0/100%. **`BackCalculation`:** Actively bleeds excess I-term. |

---

### How Settings Change Your Heating Curve

* **Steep heat-up ramp, followed by 10 °C overshoot:**
  Usually caused by stored heat in the ceramic elements plus high P-kick or excessive `ki`.
  * *Fix without losing holding stiffness:* Lower `setpointWeightP` from `1.0` to `0.6` **and/or** add `kd` (with `dFilterTauSec = 0.6 s`).
* **Temperature stalls 4 °C below target:**
  Heat loss to room air exceeds what `kp * 4 °C` can supply.
  * *Fix:* Gently increase `ki` (e.g. from `0.02` to `0.05`).
* **SSR output jumps nervously between 10% and 80%:**
  Classic sign of unfiltered thermocouple noise amplified by `kd`.
  * *Fix:* Set `dFilterTauSec` to `0.5 – 1.0 s` (or reduce `kd`).

---

## 4. Safe Default Values & Starting Presets (Cheat Sheet)

> [!CAUTION]
> **Safety Notice:** Every enclosure, heater-to-PCB distance, and board mass behaves differently. These presets are **conservative, safe starting points** for supervised initial testing—not blind final values. Always start with a capped `outMaxPercent`!

### Preset A: First Dry-Run / Safety Test (Recommended Starting Point)
Caps heater power at `50%` and disables D-term and aggressive integral action:
* `outMinPercent = 0.0`, `outMaxPercent = 50.0`
* `kp = 1.5`, `ki = 0.02`, `kd = 0.0`
* `setpointWeightP = 0.7`, `setpointWeightD = 0.0`
* `dFilterTauSec = 0.5`, `antiWindupMode = Clamping`, `integralMode = BackwardEuler`

### Preset B: High-Power Bottom Preheater (e.g. 4 × 600 W = 2400 W Ceramic, 50–150 °C)
High power and heavy thermal inertia → gentler `setpointWeightP` to curb overshoot, filtered D-term:
* `outMinPercent = 0.0`, `outMaxPercent = 100.0` *(use `60.0` for first run)*
* `kp = 2.0`, `ki = 0.03`, `kd = 5.0`
* `setpointWeightP = 0.65`, `setpointWeightD = 0.0`
* `dFilterTauSec = 0.8`, `antiWindupMode = Clamping` *(or `BackCalculation` with `trackingTimeSec = 0.0`)*

### Preset C: Lower-Power Top Heater (e.g. 450 W Ceramic, 150–235 °C)
Less power headroom against open-air losses → higher `setpointWeightP` for responsive tracking:
* `outMinPercent = 0.0`, `outMaxPercent = 100.0`
* `kp = 3.0`, `ki = 0.06`, `kd = 4.0`
* `setpointWeightP = 0.85`, `setpointWeightD = 0.0`
* `dFilterTauSec = 0.6`, `antiWindupMode = Clamping`

---

## 5. Step-by-Step Tuning Guide

1. **Set a safety net:** Set `outMaxPercent = 50.0`, `ki = 0.0`, `kd = 0.0`, `setpointWeightP = 1.0`, `setpointWeightD = 0.0`.
2. **Find P (`kp`) first:** Pick a safe target (e.g. `80 °C`). Increase `kp` gradually until temperature rises briskly and settles without sustained oscillation (settling a few degrees below `80 °C` is normal with P-only).
3. **Add I (`ki`):** Increase `ki` in small steps (`0.01` → `0.03` → `0.06`) until `80 °C` is reached and held accurately. Then raise `outMaxPercent` to `100.0`.
4. **Tame overshoot:** If stepping up (e.g. `100 → 150 °C`) overshoots, first lower `setpointWeightP` to `0.6 – 0.8`. If needed, add `kd` with `dFilterTauSec = 0.5 – 0.8 s`.
5. **Fine-tune saturation recovery:** If output stays at `100%` for long periods and overshoots afterward, compare `BackCalculation` (`trackingTimeSec = 0.0`) against `Clamping`.

---

## 6. Troubleshooting Cheat Sheet (“What to Do If…?”)

| Symptom on Temperature Graph | Likely Cause | What to Change |
| :--- | :--- | :--- |
| Temperature oscillates rapidly up and down | `kp` too high (or unfiltered `kd`) | Reduce `kp` by 20–30% |
| Slow, heavy overshoot after a 100% heat-up | `ki` too high or integrator windup | Lower `ki`, lower `setpointWeightP` (`0.6`), try `BackCalculation` |
| Temperature stalls below setpoint | `ki` is `0` or too small (or `outMaxPercent` too low) | Increase `ki` slightly |
| Brief 100% power spike on every profile step | `setpointWeightD > 0` | Set `setpointWeightD = 0.0` |
| Heater power jitters nervously on steady temp | Sensor noise amplified by `kd` | Increase `dFilterTauSec` (`0.5 – 1.0 s`) or reduce `kd` |

---

## 7. Quick Developer Appendix (Project Integration)

* **Integration:** Register via `CMakeLists.txt` as an ESP-IDF component, or copy the three zero-dependency C++20 files (`include/pid/pid_types.hpp`, `include/pid/pid_basic_core.hpp`, `src/pid/pid_basic_core.cpp`) directly into your project.
* **Cyclic call (e.g. in your 200 ms `control_task`):**
  ```cpp
  const float powerPercent = pid.compute(setpointC, measurementC, 0.2f);
  const pid::PidTelemetry& diag = pid.getTelemetry(); // pTerm, iTerm, dTerm, rawOutput, saturated
  ```
* **Run host unit tests:**
  ```bash
  clang++ -std=gnu++20 -Wall -Wextra -Werror -fsanitize=address,undefined -Iinclude src/pid/pid_basic_core.cpp tests/test_pid_basic_core.cpp -o /tmp/test_pid_basic_core && /tmp/test_pid_basic_core
  ```

---

## 8. Complete Decision Matrix for All Settings (Pros & Cons)

### A) Controller Type (`kp`, `ki`, `kd`)
| Option | Pros | Cons | When to Choose |
| :--- | :--- | :--- | :--- |
| **P-only** (`ki=0, kd=0`) | Ultra-simple, no integrator overshoot | Never quite reaches target under heat loss | Initial dry-run to find `kp` |
| **PI** (`kd=0`) | Zero steady-state error, completely immune to D-noise | May overshoot slightly on sluggish ceramic heaters | Calm default when ramps are slow enough |
| **PD** (`ki=0`) | Fast response + active braking | Cannot eliminate steady-state offset | Motion/position control, not ovens |
| **PID** (`kp, ki, kd > 0`) | Fast rise, exact hold, **and** active braking | More parameters to tune, needs `dFilterTauSec` | **Recommended for sluggish ceramic reflow heaters** |

### B) P Setpoint Weight (`setpointWeightP`)
| Option | Pros | Cons | When to Choose |
| :--- | :--- | :--- | :--- |
| **`1.0` (`pOnError`)** | Maximum kick-off speed on new steps | Higher overshoot risk on sluggish heaters | Lower-power heaters (e.g. 450 W Top) or smooth ramps |
| **`0.5 – 0.8` (Mix)** | Much less overshoot while keeping full disturbance rejection | Slightly softer initial step response | **Recommended for high-power ceramic bottom heaters (2400 W)** |
| **`0.0` (`pOnMeasurement`)** | Virtually no P-overshoot on setpoint steps | Very sluggish initial climb (I-only drives rise) | Sensitive processes where overshoot is unacceptable |

### C) D Setpoint Weight (`setpointWeightD`)
| Option | Pros | Cons | When to Choose |
| :--- | :--- | :--- | :--- |
| **`0.0` (`dOnMeasurement` / `PI-D`)** | Zero *Derivative Kick* on setpoint steps | Brakes only measurement changes | **Standard recommendation for all stepped heating profiles** |
| **`0.5` (Mix)** | Reduced kick on setpoint ramps | Mild power jump on hard steps | Smooth ramps where D should assist early |
| **`1.0` (`dOnError`)** | Reacts to steep setpoint ramps | Hard 100% spike on every temperature step | Smooth continuous setpoint curves only |

### D) D Low-Pass Filter (`dFilterTauSec`)
| Option | Pros | Cons | When to Choose |
| :--- | :--- | :--- | :--- |
| **`0.0` (Off)** | Zero phase lag on D-brake | Amplifies all sensor noise ($5 \times K_d$ at 5 Hz) | Only if heavily filtered externally or `kd = 0` |
| **`0.4 – 1.0 s` (PT1)** | Quiet SSR output despite Type-K noise | Slight delay on D-braking | **Recommended whenever `kd > 0` is used** |

### E) Integral Discretization (`integralMode`)
| Option | Pros | Cons | When to Choose |
| :--- | :--- | :--- | :--- |
| **`BackwardEuler`** | Rock-solid (even with jitter in `dt`), simple | Slightly less accurate on fast dynamics | **Standard recommendation for 200 ms thermal loops** |
| **`Tustin` (Trapezoidal)** | Higher numerical accuracy and phase margin | Stores previous error (`e[k-1]`) | When maximum accuracy on faster plants is needed |

### F) Anti-Windup Strategy (`antiWindupMode` & `trackingTimeSec`)
| Option | Pros | Cons | When to Choose |
| :--- | :--- | :--- | :--- |
| **`Clamping`** | Zero extra parameters, predictable, freezes I-term at limits | Previously accumulated I-term only unwinds after error reverses | **Simple & safe default to start with** |
| **`BackCalculation` (`trackingTimeSec = 0.0` Auto)** | Actively bleeds excess I-term using optimal $\sqrt{K_d/K_i}$ (or $K_p/K_i$) | Slightly less intuitive to inspect | **Recommended to test against overshoot after long 100% heat-up** |
| **`BackCalculation` (`trackingTimeSec > 0` Manual)** | Exact control over how fast excess I-term unwinds | One extra parameter to tune | When auto-$T_t$ unwinds too fast or too slowly for your oven |

### G) Output Limits (`outMinPercent` / `outMaxPercent`)
| Option | Pros | Cons | When to Choose |
| :--- | :--- | :--- | :--- |
| **`0.0 – 50.0%` (Test Cap)** | Protects PCB and ceramics during initial tuning | May not reach peak reflow temperatures (235 °C) | **Mandatory for first dry-runs & untuned gains** |
| **`0.0 – 100.0%` (Full Power)** | Full heating capacity for fast reflow ramps | Full thermal risk if gains are wrong | Production use after successful validation |

### H) Control Direction (`direction`)
| Option | Effect | When to Choose |
| :--- | :--- | :--- |
| **`Direct`** | Output increases when PV < SP | **Heaters (Top & Bottom)** |
| **`Reverse`** | Output increases when PV > SP | **Cooling / Exhaust Fans** |

### I) Operating Mode (`PidMode`) & Feedforward (`feedforwardPercent`)
| Option | Effect | When to Choose |
| :--- | :--- | :--- |
| **`PidMode::Off`** | Output forced to `outMinPercent` (`0%`), internal state reset | Idle, fault state, cooldown |
| **`PidMode::Manual`** | Fixed manual output (or *Hold*), tracks I-term bumplessly | Manual preheat, hardware testing, pause |
| **`PidMode::Auto`** | Active closed-loop PID control | Normal profile execution |
| **`feedforwardPercent = 0.0`** | Pure feedback PID without feedforward | **Default** (no plant model needed) |
| **`feedforwardPercent > 0.0`** | Adds known base power directly; PID trims remaining error | Future optimization (e.g. steady-state base power at 235 °C or Bottom→Top coupling) |

---

## 📜 License

Copyright (C) 2026 EM-OpenTech

This component is part of the BGA Reflow Controller project and is licensed under the **GNU Affero General Public License v3.0 (AGPL-3.0-or-later)**.

* **SPDX-FileCopyrightText:** `2026 EM-OpenTech`
* **SPDX-License-Identifier:** `AGPL-3.0-or-later`

See the main project `LICENSE` file or <https://www.gnu.org/licenses/> for the full license text.
