# Espresso PID Controller

## What This Is

A PID temperature controller for espresso machines running on M5Stack AtomS3. Controls boiler temperature via AC phase-cut power control, with real-time display feedback. Designed to be safe, reliable, and accurate for domestic coffee machines.

## Core Value

**Precise, safe temperature control.** The controller must maintain stable brewing temperature (±1°C) without risking boiler damage or user safety. If accuracy and safety conflict, safety wins.

## Requirements

### Validated

<!-- Existing working functionality from current codebase -->

- ✓ Real-time LCD display with temperature graph — existing
- ✓ Button input for setpoint adjustment — existing
- ✓ Zero-crossing detection for AC sync — existing
- ✓ Basic PID control loop — existing (needs tuning)
- ✓ Serial debug output — existing

### Active

<!-- Current scope. Building toward these. -->

**Timing & Reliability:**
- [ ] Hardware timer phase-cut using ESP-IDF gptimer (replace delayMicroseconds in ISR)
- [ ] Deterministic phase count (~100/s for 50Hz, ~120/s for 60Hz)
- [ ] No blocking calls in ISR

**Temperature Accuracy:**
- [ ] NTC 3090 lookup table for thermistor conversion (replace Steinhart-Hart)
- [ ] Configurable pulldown resistor value (measured resistance)
- [ ] ESP-IDF ADC calibration for accurate voltage readings

**Power Control:**
- [ ] Power linearization function (inputToPower) for accurate power output
- [ ] Linear 0-100% power maps to actual heating power

**Safety:**
- [ ] Hardware watchdog timer (auto-reset if controller hangs)
- [ ] Temperature hard limits (cutoff at configurable max, default 120°C)
- [ ] Sensor fault detection (stuck reading, disconnected thermistor)
- [ ] Safe default state (heater OFF) on any fault condition

**PID Tuning:**
- [ ] Fresh PID parameter tuning from scratch
- [ ] Configurable Kp, Ki, Kd via button/display menu
- [ ] Anti-windup on integral term

**Configuration Interface:**
- [ ] Button-driven settings menu on display
- [ ] Configurable: setpoint, pulldown resistor, PID gains, max temperature
- [ ] Settings persist across power cycles (NVS storage)

### Out of Scope

- BLE/WiFi connectivity — adds complexity, not needed for v1
- Auto-tune algorithm — can tune manually for now
- Multiple temperature sensors — single boiler, single sensor sufficient
- Brew detection — future enhancement
- Shot timer — future enhancement

## Context

**Hardware:**
- M5Stack AtomS3 (ESP32-S3 based)
- NTC 3090 thermistor with voltage divider circuit
- Zero-crossing detector on GPIO 7
- Triac/optocoupler control on GPIO 5
- Thermistor ADC on GPIO 4

**Previous Implementation:**
User had a working ESP-IDF native implementation with:
- gptimer for precise phase-cut timing
- NTC 3090 lookup table (6620 entries, 0-300°C range)
- inputToPower() linearization function
- BLE connectivity (not needed this time)

**Current Issues:**
- Phase count reads ~110/s instead of 100/s (50Hz mains) — caused by delayMicroseconds jitter in ISR
- PID not tuned well — oscillates or slow to reach setpoint
- No watchdog — if controller hangs, heater could stay on
- No sensor fault detection

**Target Environment:**
- 50Hz AC mains (configurable for 60Hz)
- Domestic espresso machine boiler
- Room temperature cold starts typical

## Constraints

- **Platform**: M5Stack AtomS3 with M5Unified library for display — Why: existing hardware, good display
- **Timing**: ESP-IDF gptimer required for phase-cut — Why: Arduino delays not deterministic enough
- **Thermistor**: NTC 3090 with lookup table — Why: user has working lookup table, more accurate than Steinhart-Hart
- **Safety**: All faults must result in heater OFF — Why: domestic appliance, boiler damage risk

## Key Decisions

| Decision | Rationale | Outcome |
|----------|-----------|---------|
| Hybrid M5Unified + ESP-IDF | Keep display library, get precise timers | — Pending |
| NTC lookup table over Steinhart-Hart | More accurate, user has working table | — Pending |
| No BLE in v1 | Reduces complexity, not essential | — Pending |
| Button-only config | Simpler than serial, self-contained | — Pending |

---
*Last updated: 2026-01-31 after initialization*
