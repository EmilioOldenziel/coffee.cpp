# Project Research Summary

**Project:** Espresso PID Controller for M5Stack AtomS3
**Domain:** Embedded safety-critical temperature control with AC phase-cut
**Researched:** 2026-01-31
**Confidence:** MEDIUM

## Executive Summary

This is a safety-critical embedded temperature controller for espresso machine boilers using AC phase-cut control. The project already has a working prototype but suffers from timing jitter (10% phase count error due to blocking ISR), temperature reading inaccuracies (Steinhart-Hart approximation instead of lookup table), and missing safety features (no hardware watchdog). The recommended approach is to incrementally upgrade the existing Arduino/M5Unified codebase by adding ESP-IDF APIs directly (gptimer, ADC calibration, NVS) without switching frameworks.

The core technical insight is that Arduino-ESP32 IS ESP-IDF with a friendly wrapper - you simply include ESP-IDF headers and use their APIs directly. This eliminates the perceived complexity of "mixing frameworks." The implementation should follow a phased approach: first fix the critical timing issue (hardware timer), then improve temperature accuracy (lookup table + sensor validation), then add safety features (watchdog), and finally implement user-facing features (settings persistence, UI).

The primary risks are safety-related: a hung controller with heater ON can cause boiler damage or fire. This must be addressed with hardware watchdog, sensor fault detection, and fail-safe defaults. Secondary risks involve PID instability from integral windup during cold starts and non-linear power delivery. All identified pitfalls have known mitigations from established embedded systems patterns.

## Key Findings

### Recommended Stack

Keep the existing Arduino + M5Unified framework and add ESP-IDF APIs for specific capabilities. No framework switch needed.

**Core technologies:**
- **Arduino-ESP32 + M5Unified:** Already deployed, provides Arduino APIs + full ESP-IDF access - keep as-is
- **ESP-IDF gptimer:** Hardware timer for microsecond-precision phase-cut timing - replaces blocking delayMicroseconds()
- **ESP-IDF adc_cali:** ADC calibration using eFuse data - reduces ADC error from 6% to 1%
- **ESP-IDF NVS:** Non-volatile storage for persistent settings - replaces need for external EEPROM
- **NTC 3090 Lookup Table:** 6620-entry resistance-to-temperature table - replaces inaccurate Steinhart-Hart approximation

**Version notes:** Platform espressif32 6.x/7.x includes ESP-IDF 5.x. Verify `gptimer.h` availability; fallback to `esp_adc_cal.h` (legacy) if `adc_cali.h` not found.

### Expected Features

**Must have (table stakes):**
- Hardware timer phase-cut control - eliminates timing jitter
- NTC lookup table temperature reading - achieves +/- 1C accuracy
- Hardware watchdog - prevents runaway heating on crash
- Sensor fault detection - handles disconnected/shorted thermistor
- Temperature hard limits with latching fault state - safety requirement
- Power linearization - enables proper PID tuning
- Settings persistence (NVS) - users expect appliances to remember settings

**Should have (differentiators):**
- Configurable PID gains via button menu - enables user tuning
- ADC calibration - improves accuracy without hardware changes
- Configurable max temperature limit - supports different boiler types
- Auto mains frequency detection (50/60Hz) - international compatibility
- Phase count diagnostic display - aids troubleshooting

**Defer to v2+:**
- WiFi/BLE remote control - adds attack surface, not essential for v1
- Auto-tune PID (Ziegler-Nichols) - dangerous oscillation during tuning
- Multiple sensor averaging - increases failure modes
- Auto-standby mode - nice-to-have optimization

### Architecture Approach

The architecture separates timing-critical operations (ISR + hardware timer) from non-critical operations (display, PID computation, user input) using atomic variables for lock-free communication. The zero-crossing ISR starts a one-shot hardware timer and returns immediately (~5us). The timer callback fires the triac pulse after precise delay. This eliminates the current blocking delay pattern.

**Major components:**
1. **Arduino loop():** Temperature reading, PID computation, display updates, user input - runs in FreeRTOS task context
2. **Zero-Crossing ISR:** Detects AC zero-cross, configures and starts hardware timer - IRAM_ATTR, ~5us execution
3. **gptimer Callback:** Fires triac pulse after precise phase delay - IRAM_ATTR, ~105us execution
4. **Shared State:** Atomic variables (phase_delay_us, zero_cross_count) - lock-free ISR-task communication
5. **Safety Monitor:** Sensor validation, watchdog feeding, fault state management - integrated into loop()

### Critical Pitfalls

1. **Blocking delays in ISR** - Use ESP-IDF gptimer one-shot mode instead of delayMicroseconds(); timer callback fires triac pulse

2. **Triac stays ON after crash** - Implement hardware watchdog (esp_task_wdt), initialize GPIO LOW on boot, disable zero-cross interrupt until system validated

3. **Thermistor circuit assumptions** - Document actual circuit configuration, measure actual series resistor value, validate at known temperatures (0C, 25C, 100C)

4. **PID integral windup** - Tighter anti-windup limits, reset integral on setpoint change, only integrate when near setpoint, test cold starts explicitly

5. **Sensor faults accepted as valid** - Check ADC rail values (0 or 4095 = fault), validate physical range (-10C to 150C), detect stuck readings, detect impossible rate-of-change

## Implications for Roadmap

Based on research, suggested phase structure:

### Phase 1: Hardware Timer Phase-Cut

**Rationale:** Foundation for everything else. Current timing jitter (10% error) makes PID tuning impossible. Must fix first.

**Delivers:** Non-blocking zero-crossing ISR, precise phase delay via gptimer, microsecond-accurate triac pulse timing

**Addresses:** Table stakes (hardware timer phase-cut), fixes 110 phase count/s bug

**Avoids:** Pitfall #1 (blocking ISR), Pitfall #5 (ADC in ISR context)

**Implementation:** Add gptimer infrastructure, convert volatile to atomic, modify ISR to start timer, move triac pulse to timer callback

### Phase 2: Temperature Accuracy

**Rationale:** Accurate temperature reading required before PID tuning. Lookup table + sensor validation must precede PID work.

**Delivers:** NTC 3090 lookup table integration, sensor fault detection, ADC rail checking, rate-of-change validation

**Addresses:** Table stakes (accurate temperature reading, sensor fault detection)

**Avoids:** Pitfall #3 (thermistor assumptions), Pitfall #9 (no sensor validation)

**Uses:** User's existing 6620-entry lookup table, ESP-IDF ADC calibration (optional enhancement)

### Phase 3: Safety Implementation

**Rationale:** Safety features must be in place before device is used in production. Watchdog + fault handling are non-negotiable.

**Delivers:** Hardware watchdog configuration, GPIO safe state on boot, latching fault state, manual reset requirement

**Addresses:** Table stakes (hardware watchdog, safe default on fault, temperature hard limits)

**Avoids:** Pitfall #2 (triac ON after crash), Pitfall #4 (windup-related overshoot beyond limits)

**Implementation:** esp_task_wdt_init(), feed in loop(), fault state machine, display "SENSOR FAULT" on error

### Phase 4: Power Control Enhancement

**Rationale:** Linear power mapping prevents effective PID tuning. Linearization required before PID optimization.

**Delivers:** Power linearization function (inputToPower()), accurate power percentage display, phase delay to power curve

**Addresses:** Table stakes (power linearization), differentiator (phase count diagnostic)

**Avoids:** Pitfall #6 (linear power mapping)

**Uses:** User's existing inputToPower() implementation, empirical characterization with watt meter

### Phase 5: PID Tuning and Anti-Windup

**Rationale:** With accurate timing, temperature, and power control in place, PID can now be tuned properly.

**Delivers:** Conservative default gains, proper anti-windup limits, cold-start tested parameters, integral reset on setpoint change

**Addresses:** Table stakes (PID anti-windup refinement), preparation for configurable gains

**Avoids:** Pitfall #4 (integral windup), Pitfall #8 (fixed gains - prepares for configurability)

**Testing:** Cold start test, setpoint change test, steady-state stability test

### Phase 6: Settings Persistence

**Rationale:** After PID is tunable, settings must persist across power cycles. NVS infrastructure enables user configuration.

**Delivers:** NVS initialization, save/load for setpoint/PID gains/resistor value, version-tagged settings schema

**Addresses:** Table stakes (settings persistence), enables differentiators

**Avoids:** Pitfall #12 (no persistence)

**Uses:** ESP-IDF nvs_flash API, namespace isolation

### Phase 7: Configuration Interface

**Rationale:** User-facing configuration menu for runtime PID tuning and settings adjustment.

**Delivers:** Button-driven menu system, Kp/Ki/Kd adjustment, max temperature setting, display of current values

**Addresses:** Differentiators (configurable PID gains, configurable max temperature)

**Avoids:** Pitfall #8 (fixed PID gains)

**Implementation:** State machine for menu navigation, long-press for menu entry, timeout to main screen

### Phase Ordering Rationale

- **Phase 1 first:** Timing accuracy is prerequisite for all other work. Cannot tune PID with 10% timing jitter.
- **Phase 2 before 3:** Sensor validation feeds into safety decisions. Need reliable temperature before safety checks.
- **Phase 3 before 4-5:** Safety infrastructure must exist before optimizing control performance.
- **Phase 4 before 5:** Power linearization required for meaningful PID tuning.
- **Phase 6 before 7:** NVS infrastructure needed before building UI to modify persistent settings.
- **Phases 1-5 are MVP:** Core functionality + safety. Phases 6-7 are UX polish.

### Research Flags

Phases likely needing deeper research during planning:
- **Phase 1:** gptimer API details may need verification against current ESP-IDF version
- **Phase 2:** ADC channel mapping for GPIO4 on M5Stack AtomS3 needs hardware verification

Phases with standard patterns (skip research-phase):
- **Phase 3:** Watchdog is well-documented ESP-IDF feature
- **Phase 6:** NVS is stable, well-documented API
- **Phase 7:** Button state machine is standard embedded pattern

## Confidence Assessment

| Area | Confidence | Notes |
|------|------------|-------|
| Stack | HIGH | Arduino + ESP-IDF integration is established pattern, well-documented |
| Features | MEDIUM | Feature priorities based on safety engineering + user requirements, not market research |
| Architecture | MEDIUM | gptimer patterns correct but version-specific details need verification |
| Pitfalls | HIGH | Based on code analysis, fundamental embedded systems principles |

**Overall confidence:** MEDIUM

### Gaps to Address

- **gptimer API version:** Verify exact API with `pio pkg show espressif32` and ESP-IDF docs
- **ADC channel mapping:** Verify GPIO4 ADC channel on M5Stack AtomS3 schematic
- **Power linearization curve:** Empirical characterization needed with watt meter during Phase 4
- **NTC lookup table format:** Verify user's existing table format matches expected input
- **M5Unified timer conflicts:** Verify M5Unified doesn't use gptimer resources needed

## Sources

### Primary (HIGH confidence)
- Code analysis: `/home/emilio/coffee/src/main.cpp` - identified specific issues at line numbers
- Project context: `.planning/PROJECT.md` and existing `.planning/ARCHITECTURE.md`
- Embedded systems principles: ISR best practices, safety engineering, PID control theory

### Secondary (MEDIUM confidence)
- ESP-IDF API patterns from training knowledge (gptimer, adc_cali, nvs_flash)
- Arduino-ESP32 framework integration patterns
- AC phase-cut control and triac theory

### Tertiary (LOW confidence)
- Specific ESP-IDF version numbers (need live verification)
- M5Stack AtomS3 GPIO/ADC mapping (need schematic verification)
- Current Arduino-ESP32 framework version in PlatformIO (need platform check)

---
*Research completed: 2026-01-31*
*Ready for roadmap: yes*
