# Project Research Summary

**Project:** ESP32-S3 PID Temperature Controller with AC Phase-Cut
**Domain:** Embedded Safety-Critical Temperature Control / Espresso Machine Boiler
**Researched:** 2026-01-31
**Confidence:** MEDIUM

## Executive Summary

This is a safety-critical embedded temperature controller for an espresso machine boiler using AC phase-angle control via a triac. The current implementation has a fundamental architectural flaw: blocking delays in the zero-crossing ISR (`delayMicroseconds()` up to 9.5ms) cause timing jitter (110 counts/sec instead of expected 100 at 50Hz) and risk missing zero-crossings entirely. The recommended approach is to replace blocking delays with ESP-IDF's `gptimer` hardware timer for microsecond-precision phase-cut control while maintaining the existing Arduino/M5Unified framework.

The critical technical insight from research is that **Arduino-ESP32 IS ESP-IDF with a friendly wrapper**. There is no need to switch frameworks or create complex build configurations. Simply include ESP-IDF headers (`driver/gptimer.h`, `esp_adc/adc_cali.h`, `nvs_flash.h`) and use the APIs directly alongside Arduino code. This approach is well-established and documented.

The primary risks are safety-related: a controller hang with heater ON can cause boiler damage or fire. This requires hardware watchdog (5-second timeout), sensor fault detection (stuck reading, out-of-range, impossible rate-of-change), and fail-safe defaults (heater OFF, latched until manual clear). Secondary risks involve ISR implementation: forgetting `IRAM_ATTR` causes random crashes during WiFi/flash operations, using `volatile` instead of `std::atomic` causes race conditions, and forgetting to enable the timer causes silent failure. All pitfalls have straightforward prevention strategies documented in PITFALLS.md.

## Key Findings

### Recommended Stack

Keep the existing Arduino + M5Unified framework and add ESP-IDF APIs for specific capabilities. **No framework switch required.**

**Core technologies:**
- **Arduino-ESP32 3.x + M5Unified 0.2.0**: Already deployed and working, provides Arduino APIs + full ESP-IDF access
- **ESP-IDF gptimer (`driver/gptimer.h`)**: Hardware timer for microsecond-precision phase delay, 1MHz resolution (1us per tick)
- **ESP-IDF adc_cali (`esp_adc/adc_cali.h`)**: ADC calibration using eFuse data, reduces ADC error from 6% to 1%
- **ESP-IDF nvs_flash (`nvs_flash.h`, `nvs.h`)**: Key-value storage in flash with wear leveling, stores PID gains/setpoint
- **NTC 3090 Lookup Table**: User's existing 6620-entry resistance-to-temperature table replaces inaccurate Steinhart-Hart

**PlatformIO configuration:** No changes required. Build flags optional:
```ini
build_flags =
    -DBOARD_HAS_PSRAM
    -DCORE_DEBUG_LEVEL=3
```

**Version verification needed:** Run `pio pkg show espressif32` and `esp_get_idf_version()` at runtime to confirm API availability.

### Expected Features

**Must have (table stakes):**
- Hardware timer phase-cut control (replaces blocking ISR, fixes timing jitter)
- NTC 3090 lookup table temperature reading (achieves +/-1C vs current +/-2-5C)
- Hardware watchdog (5-second timeout via `esp_task_wdt`, prevents runaway heating)
- Sensor fault detection (stuck reading >10s, out-of-range <-40C/>300C, rate >50C/s, NaN/Inf)
- Temperature hard limits with latching fault state (require manual reset after fault)
- Power linearization (`inputToPower()` function, phase delay != linear power)
- Settings persistence via NVS (setpoint, Kp/Ki/Kd survive reboot)

**Should have (differentiators):**
- ADC calibration (uses ESP32 eFuse calibration data, improves accuracy)
- Configurable PID gains via button menu (no recompilation needed)
- Configurable max temperature (different boiler types: aluminum/brass/stainless)
- Mains frequency auto-detection (50Hz vs 60Hz, measure zero-cross period)
- Phase count diagnostic display (verifies timing precision, already implemented)

**Defer to v2+:**
- WiFi/BLE remote control (adds attack surface without authentication framework)
- Auto-tune PID via Ziegler-Nichols (dangerous oscillation with AC heating)
- Multiple sensor averaging (increases failure mode complexity)
- Auto-standby mode (user can manually reduce setpoint)

### Architecture Approach

The architecture separates concerns into three execution contexts with atomic variable communication:

**Major components:**
1. **Arduino loop()**: Temperature reading (100ms), PID computation (100ms), display updates (200ms), atomic `phase_delay_us` writes
2. **Zero-Crossing ISR (GPIO 7, IRAM_ATTR)**: Detects AC zero-cross, reads `phase_delay_us` atomically, configures/starts gptimer one-shot, exits in <10us
3. **gptimer Callback (IRAM_ATTR)**: Fires after precise delay, executes triac pulse (HIGH 100us LOW), runs entirely in IRAM
4. **Shared State**: `std::atomic<uint32_t>` for `phase_delay_us` and `zero_cross_count`, lock-free ISR-task communication

**Key patterns from ARCHITECTURE.md:**
- All ISR-related functions MUST have `IRAM_ATTR` (prevents flash cache issues during WiFi/SPI operations)
- Use `std::atomic` with `memory_order_relaxed` for ISR-task communication (not `volatile`)
- Timer lifecycle: create -> register callbacks -> enable -> then start/stop in ISR
- Reset timer counter to 0 before reconfiguring alarm on each zero-crossing
- Stop timer before reconfiguration to avoid race conditions

**Data flow:**
```
loop() computes PID -> atomic store phase_delay_us -> zero-cross ISR reads atomic
-> configure/start gptimer one-shot -> hardware counts -> alarm fires -> callback pulses triac
```

### Critical Pitfalls

From PITFALLS.md, ranked by severity:

1. **Flash cache disabled during ISR execution** (CRITICAL)
   - All ISR functions and timer callbacks MUST have `IRAM_ATTR`
   - Without it: random crashes during WiFi operations, OTA updates, or flash writes
   - Detection: erratic behavior after WiFi operations, crash logs during flash access

2. **Non-atomic 32-bit variable access** (CRITICAL)
   - Use `std::atomic<uint32_t>`, not `volatile`
   - ISR may read half-updated value during write (32-bit may be two 16-bit stores)
   - Detection: intermittent timing jitter, impossible phase delay values logged from ISR

3. **Timer enable state management** (CRITICAL)
   - Must call `gptimer_enable()` before first `gptimer_start()`
   - Forgetting causes silent failure (timer never fires, no error indication)
   - Prevention: Use `ESP_ERROR_CHECK()` on all gptimer API calls in setup()

4. **Zero-crossing missed during long ISR** (HIGH)
   - Current blocking delay (up to 9.5ms) risks missing next zero-cross (10ms at 50Hz)
   - With hardware timer, ISR completes in <10us
   - Detection: zero-cross count lower than expected (should be 100/s at 50Hz)

5. **Timer alarm not reset between uses** (MODERATE)
   - Must call `gptimer_set_raw_count(timer, 0)` before configuring new alarm
   - Otherwise timer fires immediately with wrong delay
   - Also stop timer before reconfiguration: `gptimer_stop(timer)`

## Implications for Roadmap

Based on research, suggested 7-phase structure:

### Phase 1: Timer Infrastructure and ISR Migration
**Rationale:** Foundation for everything else. Current 10% timing jitter makes PID tuning impossible. Must fix first.
**Delivers:** Non-blocking zero-crossing ISR, gptimer one-shot for precise phase delay, microsecond-accurate triac pulse
**Addresses:** Table stakes (hardware timer phase-cut), fixes 110/s phase count bug
**Avoids:** Pitfall #1 (IRAM_ATTR), Pitfall #2 (atomic variables), Pitfall #3 (timer enable state), Pitfall #4 (blocking ISR)
**Stack:** `driver/gptimer.h`, `std::atomic`

### Phase 2: Temperature Accuracy and ADC
**Rationale:** Accurate temperature required before effective PID tuning. Lookup table provides immediate accuracy improvement.
**Delivers:** NTC 3090 lookup table integration (6620 entries), binary search/interpolation, ESP-IDF ADC calibration
**Addresses:** Table stakes (accurate temperature reading), differentiator (ADC calibration)
**Uses:** User's existing lookup table, `esp_adc/adc_cali.h` API
**Gap:** GPIO4 ADC channel mapping needs verification against AtomS3 schematic

### Phase 3: Safety Mechanisms
**Rationale:** Safety features must be in place before extended testing. Non-negotiable for domestic appliance.
**Delivers:** Hardware watchdog (5s timeout), sensor fault detection (4 fault types), latching fault state, manual reset requirement
**Addresses:** Table stakes (hardware watchdog, sensor fault detection, safe default)
**Avoids:** Runaway heating on crash, heater ON with garbage temperature reading
**Stack:** `esp_task_wdt` API

### Phase 4: Power Linearization and Control Enhancement
**Rationale:** Linear phase delay != linear power. Linearization required before meaningful PID tuning.
**Delivers:** `inputToPower()` function, accurate power percentage, phase delay to power curve mapping
**Addresses:** Table stakes (power linearization)
**Uses:** User's existing implementation, empirical characterization with watt meter
**Note:** Typical curve is sigmoid/piecewise linear due to triac characteristics

### Phase 5: PID Tuning and Anti-Windup
**Rationale:** With stable timing, accurate temperature, and linearized power, PID can now be tuned properly.
**Delivers:** Conservative default gains, proper anti-windup limits, integral reset on setpoint change
**Addresses:** Table stakes (PID anti-windup refinement)
**Testing required:** Cold start test, setpoint change test, steady-state stability test

### Phase 6: Settings Persistence (NVS)
**Rationale:** After PID is tunable, settings must persist across power cycles.
**Delivers:** NVS initialization, save/load for setpoint/Kp/Ki/Kd/pulldown/maxTemp, write-on-change with 5s debounce
**Addresses:** Table stakes (settings persistence)
**Stack:** `nvs_flash.h`, `nvs.h` API
**Note:** Only save on user action, never in control loop (flash writes take milliseconds)

### Phase 7: Configuration Interface
**Rationale:** User-facing configuration enables runtime tuning without recompilation.
**Delivers:** Button-driven menu system, Kp/Ki/Kd adjustment, max temperature setting, mains frequency config
**Addresses:** Differentiators (configurable PID gains, configurable max temperature)
**Uses:** M5Unified button handling already in codebase

### Phase Ordering Rationale

- **Phase 1 first:** Timing accuracy is prerequisite for all other work. Cannot tune PID with 10% timing jitter.
- **Phase 2 before 3:** Sensor validation feeds into safety decisions. Need reliable temperature before safety checks.
- **Phase 3 before 4-5:** Safety infrastructure must exist before optimizing control performance.
- **Phase 4 before 5:** Power linearization required for meaningful PID tuning.
- **Phase 6 before 7:** NVS infrastructure needed before building UI to modify persistent settings.
- **Phases 1-5 are MVP:** Core functionality + safety. Phases 6-7 are UX polish.

### Research Flags

**Phases likely needing `/gsd:research-phase` during planning:**
- **Phase 1:** gptimer API edge cases if implementation hits issues; ESP-IDF docs not directly verified
- **Phase 2:** ADC channel mapping for M5Stack AtomS3 GPIO4 needs schematic verification

**Phases with standard patterns (skip research-phase):**
- **Phase 3:** Hardware watchdog is well-documented ESP-IDF feature, safety patterns are fundamental
- **Phase 4:** User has working `inputToPower()` from previous project
- **Phase 6:** NVS is stable, well-documented API
- **Phase 7:** Button state machine is standard embedded pattern, M5Unified already implemented

## Confidence Assessment

| Area | Confidence | Notes |
|------|------------|-------|
| Stack | MEDIUM-HIGH | Arduino + ESP-IDF integration is standard pattern; specific versions need runtime verification |
| Features | HIGH | Safety and control features are fundamental embedded patterns; espresso domain understood |
| Architecture | MEDIUM | Pattern is correct (non-blocking ISR + hardware timer); untested on this specific hardware |
| Pitfalls | HIGH | ISR pitfalls are well-established; ESP32-specific details from code analysis and training knowledge |

**Overall confidence:** MEDIUM

### Gaps to Address

- **ESP-IDF/Arduino version:** Run `pio pkg show espressif32` and `esp_get_idf_version()` to confirm gptimer API availability
- **ADC channel mapping:** Consult M5Stack AtomS3 schematic for GPIO4 ADC channel number (likely ADC_CHANNEL_3)
- **Timing validation:** Oscilloscope testing mandatory to verify microsecond precision after Phase 1
- **Power linearization curve:** Load-specific calibration needed with watt meter during Phase 4
- **NTC lookup table format:** Verify user's existing table matches expected input format (resistance to temperature)
- **M5Unified timer conflicts:** Verify M5Unified doesn't use gptimer resources

## Sources

### Primary (HIGH confidence)
- Code analysis: `/home/emilio/coffee/src/main.cpp` - identified blocking ISR at lines 64-67
- Project context: `.planning/PROJECT.md`, existing `.planning/ARCHITECTURE.md`
- Safety-critical embedded systems engineering principles
- PID control theory (established, decades of literature)
- AC phase-angle control patterns (standard power electronics)

### Secondary (MEDIUM confidence)
- ESP-IDF gptimer API structure (training knowledge, ESP-IDF v5.x patterns)
- Arduino-ESP32 framework architecture (well-established integration pattern)
- ESP32-S3 hardware capabilities (technical reference manual patterns)
- User's stated working implementations (gptimer, NTC lookup table, inputToPower)

### Tertiary (LOW confidence - needs validation)
- Specific ESP-IDF version numbers (need live platform check)
- M5Stack AtomS3 ADC channel mapping (need schematic verification)
- Current Arduino-ESP32 framework version in PlatformIO
- IRAM budget and usage (ESP32-S3 has ~400KB, expected usage ~4KB)

---
*Research completed: 2026-01-31*
*Ready for roadmap: yes*
