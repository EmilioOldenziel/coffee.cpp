# Feature Landscape

**Domain:** ESP32 PID Temperature Controller with AC Phase-Cut
**Application:** Espresso Machine Boiler Control
**Researched:** 2026-01-31
**Confidence:** MEDIUM (no web research available, based on safety-critical embedded systems principles and control theory)

## Table Stakes

Features users expect. Missing = product feels incomplete or unsafe.

| Feature | Why Expected | Complexity | Notes |
|---------|--------------|------------|-------|
| **Precise timing (hardware timer)** | ISR timing jitter breaks phase-cut accuracy. 110 counts/s instead of 100 indicates ~10% error. | High | Replace `delayMicroseconds()` with ESP-IDF gptimer. Critical for deterministic AC control. User had working implementation. |
| **Accurate temperature reading** | Steinhart-Hart approximation has ±2-5°C error. Espresso requires ±1°C accuracy. | Medium | NTC 3090 lookup table (6620 entries, 0-300°C). User has working table from previous implementation. |
| **Hardware watchdog** | If controller hangs with heater ON, boiler damage or fire risk. | Low | ESP-IDF `esp_task_wdt` API. Standard safety requirement for domestic appliances. |
| **Temperature hard limits** | Runaway heating protection. Boiler rated to ~125°C typically. | Low | Already exists (MAX_TEMP cutoff), needs enhancement: persistent fault state, require manual reset. |
| **Sensor fault detection** | Disconnected/shorted thermistor reads garbage, PID goes haywire. | Medium | Detect: stuck reading (no change over 10s), out-of-physical-range (<-40°C, >300°C), rapid impossible change (>50°C/s). |
| **Safe default on fault** | Any error must result in heater OFF, not undefined behavior. | Low | Already partially implemented. Enhance: latch fault state until manual clear. |
| **PID anti-windup** | Without anti-windup, integral term accumulates during temperature overshoot, causes oscillation. | Low | Already exists (integral clamping). Verify limits are appropriate. |
| **Power linearization** | Linear phase delay ≠ linear power. 50% phase delay ≠ 50% power due to triac/load characteristics. | Medium | `inputToPower()` function. User had working implementation. Typically sigmoid or piecewise linear. |
| **Settings persistence** | Losing setpoint/PID gains on power cycle is annoying. Users expect appliance to remember settings. | Low | ESP-IDF NVS (non-volatile storage) API. Store: setpoint, Kp/Ki/Kd, pulldown resistor value, max temp. |
| **Setpoint adjustment UI** | Needs to change target temperature. Button control already exists, needs enhancement. | Low | Multi-button menu system. Long-press for menu, short-press to adjust values. |
| **Visual feedback on state** | User needs to know: heating vs idle vs fault vs at-temp. | Low | Color-coded display already exists. Enhance: explicit fault indicator, heating/idle icons. |

## Differentiators

Features that set product apart. Not expected, but valued.

| Feature | Value Proposition | Complexity | Notes |
|---------|-------------------|------------|-------|
| **ADC calibration** | ESP32 ADC has ±6% error without calibration. Calibration reduces to ±1%. Improves temperature accuracy. | Low | ESP-IDF `esp_adc_cal` API. Read eFuse calibration data, apply correction to ADC readings. |
| **Configurable PID gains** | Different boilers have different thermal mass. Users want to tune without recompiling. | Medium | Button-driven menu to adjust Kp/Ki/Kd. Store in NVS. Display current values. |
| **Configurable max temperature** | Different boilers have different safe limits (aluminum vs brass vs stainless). | Low | Button menu, default 120°C, range 100-130°C. Store in NVS. |
| **Configurable mains frequency** | Some regions use 50Hz, others 60Hz. Auto-detection is nice. | Medium | Measure zero-cross period over 1 second, detect 50Hz vs 60Hz. Or manual setting in menu. |
| **Phase count diagnostic** | Shows whether timing is correct (100/s for 50Hz, 120/s for 60Hz). Already implemented, good for troubleshooting. | Low | Already displayed. Keep this, it's useful for verifying timer precision. |
| **Temperature history graph** | Visual trending helps diagnose PID tuning issues. Already implemented. | Low | Already exists. Consider: persist history to NVS for post-mortem analysis. |
| **Serial logging for analysis** | CSV output of temp/setpoint/power/time enables offline PID tuning analysis in Excel/Python. | Low | Already exists. Enhance: CSV format with timestamp. |
| **Rate-of-change limit on setpoint** | Prevents thermal shock to boiler. Gradual ramp to new setpoint. | Low | When setpoint changes, increment by max 1°C/second until reaching target. |
| **Power limiting during cold start** | Full power on cold boiler can cause overshoot. Start at reduced power, increase as temp approaches setpoint. | Medium | PID output multiplier based on error magnitude. E.g., if error >20°C, max 50% power. |
| **Auto-standby mode** | After idle period, reduce to lower temperature to save energy. Manual button to wake. | Medium | Timer-based. After 30 min idle, reduce setpoint by 20°C. Button press returns to normal. |

## Anti-Features

Features to explicitly NOT build. Common mistakes in this domain.

| Anti-Feature | Why Avoid | What to Do Instead |
|--------------|-----------|-------------------|
| **Auto-tune PID (Ziegler-Nichols, relay method)** | Requires oscillating the system to failure point. Dangerous with AC heating. Can cause overshoot beyond safe limits. Complex to implement correctly. | Manual tuning with conservative defaults. Provide serial logging for offline analysis. User can tune with Kp/Ki/Kd menu. |
| **PID on setpoint changes (derivative kick)** | When user changes setpoint, derivative term spikes because error changes instantly. Causes power surge. | Already avoided: derivative on measurement, not error. Keep this pattern. |
| **Remote control (WiFi/BLE) without authentication** | Opens attack vector for malicious temperature changes. Safety risk. | If adding connectivity later, require pairing/authentication. For v1, button-only is safer. |
| **Floating-point temperature limits** | `if (temp > MAX_TEMP)` fails if temp is NaN. Sensor fault produces NaN, limit check fails, heater stays on. | Check for valid range explicitly: `if (!(temp >= MIN_TEMP && temp <= MAX_TEMP))` catches NaN. |
| **Configurable zero-cross polarity** | Adds complexity. Just wire it correctly. If wired wrong, phase count will be obviously wrong (0 or 200 instead of 100). | Document correct wiring. Detect zero phase count, show error message. |
| **Multiple sensor averaging** | Increases failure modes. If sensors disagree, which to trust? For single boiler, one good sensor is sufficient. | Use single high-quality NTC with proper thermal coupling. Multi-sample averaging (already implemented) reduces noise. |
| **PID without limits** | Unlimited integral accumulation causes windup. Unlimited output causes undefined behavior. | Already avoided: integral clamping, output constraining. Verify limits are appropriate. |
| **Blocking delays in main loop** | `delay(1000)` in loop blocks PID updates, button responsiveness, display updates. | Already avoided: time-multiplexed tasks with millis() timing. Keep this pattern. |

## Feature Dependencies

```
Hardware Timer Phase-Cut
  ↓
Accurate Power Control
  ↓
Power Linearization  →  PID Control  ←  Accurate Temperature Reading
  ↓                      ↓                    ↑
Settings Persistence  ←  Configurable PID     |
                         ↓                     |
                    Sensor Fault Detection    |
                         ↓                     |
                    Hardware Watchdog   ←─────┘
                         ↓
                    Safe Default State
```

**Critical Path (must implement in order):**
1. Hardware timer phase-cut (foundation for everything)
2. Accurate temperature reading (NTC lookup table)
3. Sensor fault detection (safety dependency)
4. Hardware watchdog (safety dependency)
5. Power linearization (PID effectiveness dependency)
6. PID tuning (functionality core)
7. Settings persistence (UX enhancement)

**Parallel Tracks (can implement independently):**
- UI enhancements (menu system, visual feedback)
- Diagnostics (serial logging, phase count)
- Nice-to-have features (auto-standby, rate limiting)

## MVP Recommendation

For MVP (reliable, safe temperature controller), prioritize:

1. **Hardware timer phase-cut** - Critical. Current timing jitter breaks accuracy.
2. **NTC lookup table** - Critical. Current temperature reading has ±2-5°C error.
3. **Hardware watchdog** - Critical. Safety requirement for domestic appliance.
4. **Sensor fault detection** - Critical. Prevents runaway heating on sensor failure.
5. **Power linearization** - Important. Improves PID effectiveness.
6. **Enhanced temperature limits** - Important. Latch fault state, require manual reset.
7. **Settings persistence (NVS)** - Important. User expects settings to persist.
8. **PID tuning** - Important. Current gains oscillate or overshoot.

Defer to post-MVP:
- **ADC calibration** - Nice-to-have. ±6% error acceptable if NTC lookup table compensates.
- **Configurable PID gains menu** - Can tune via code for now, add UI later.
- **Auto-standby mode** - Feature creep. User can manually reduce setpoint.
- **Rate-of-change limiting** - Optimization. Not critical for safety or core function.
- **Power limiting during cold start** - Optimization. PID should handle this if tuned well.

## Implementation Notes

### Hardware Timer Phase-Cut

**Current Issue:** `delayMicroseconds()` in ISR causes timing jitter. Phase count reads 110/s instead of 100/s (50Hz).

**Solution:** ESP-IDF `gptimer` API.
- Create one-shot timer in `zeroCrossISR()` with `phaseDelayUs` timeout.
- Timer callback fires triac pulse (HIGH for 100μs, then LOW).
- No blocking delays in ISR, deterministic timing.

**Complexity:** High. Requires mixing ESP-IDF with Arduino framework. User had working implementation to reference.

**Confidence:** HIGH (standard embedded pattern, ESP-IDF documented)

### NTC Lookup Table

**Current Issue:** Steinhart-Hart B-parameter equation has ±2-5°C error across range. Espresso needs ±1°C.

**Solution:** Lookup table with linear interpolation.
- Table: 6620 entries, 0-300°C, 0.0454°C resolution (user has this table).
- Convert ADC → resistance → table lookup with interpolation → temperature.
- Faster than Steinhart-Hart equation (table lookup vs log/division).

**Complexity:** Medium. Need to integrate 6620-element array, implement binary search or direct indexing, add interpolation.

**Confidence:** HIGH (standard embedded pattern, user has working table)

### Sensor Fault Detection

**Patterns to detect:**
1. **Stuck reading:** Temperature unchanged (within 0.1°C) for >10 seconds. Indicates disconnected sensor or ADC failure.
2. **Out-of-physical-range:** Temperature <-40°C or >300°C. NTC 3090 is physically capable of -50°C to 300°C, anything outside indicates electrical fault.
3. **Impossible rate-of-change:** Temperature changes >50°C/second. Physical impossibility for boiler thermal mass.
4. **NaN/Inf detection:** Check `isnan()` or `isinf()` after calculation. Indicates arithmetic error (divide by zero, log of negative).

**Action on fault:** Set `powerLevel = 0`, set fault flag, display "SENSOR FAULT", require button hold to clear.

**Complexity:** Medium. Need per-fault type detection, fault state machine.

**Confidence:** HIGH (fundamental safety engineering)

### Hardware Watchdog

**Pattern:** ESP-IDF Task Watchdog Timer (TWDT).
- Initialize in `setup()`: `esp_task_wdt_init(5, true)` (5 second timeout, panic on timeout).
- Subscribe task: `esp_task_wdt_add(NULL)` (adds current task).
- Feed watchdog in `loop()`: `esp_task_wdt_reset()`.
- If loop hangs for >5 seconds, ESP32 resets automatically.

**Action on watchdog reset:** System reboots, `phaseDelayUs` initializes to `MAX_PHASE_DELAY_US` (heater OFF).

**Complexity:** Low. ESP-IDF API is straightforward.

**Confidence:** HIGH (standard ESP-IDF feature, well-documented)

### Power Linearization

**Problem:** Linear phase delay ≠ linear power. Triac + resistive load has non-linear power curve.

**Typical Curve:**
- 0-20% phase-cut: ~0-5% power (triac barely conducts)
- 20-80% phase-cut: ~5-95% power (approximately linear region)
- 80-100% phase-cut: ~95-100% power (asymptotic approach to full power)

**Solution:** `inputToPower()` function maps PID output (0-100%) to actual power delivery (0-100%).
- Typical implementation: piecewise linear or polynomial fit.
- User had working function from previous implementation.
- Alternatively: empirical calibration with power meter, create lookup table.

**Complexity:** Medium. Need to characterize load, create mapping function.

**Confidence:** MEDIUM (domain-specific, depends on hardware characteristics)

### Settings Persistence (NVS)

**Pattern:** ESP-IDF Non-Volatile Storage API.
- Initialize: `nvs_flash_init()` in `setup()`.
- Open namespace: `nvs_open("settings", NVS_READWRITE, &handle)`.
- Read: `nvs_get_f32(handle, "setpoint", &setTemperature)`.
- Write: `nvs_set_f32(handle, "setpoint", setTemperature)`, `nvs_commit(handle)`.
- Close: `nvs_close(handle)`.

**Settings to persist:**
- `setTemperature` (float)
- `kp`, `ki`, `kd` (float)
- `pulldownResistor` (float)
- `maxTemperature` (float)
- `mainsFrequency` (uint8_t: 50 or 60)

**Write strategy:** Only on change + after 5-second idle to reduce flash wear.

**Complexity:** Low. ESP-IDF API is simple, well-documented.

**Confidence:** HIGH (standard ESP-IDF feature)

## Sources

**Confidence Assessment:**
- Safety patterns: HIGH (fundamental safety engineering, not specific to ESP32)
- PID control theory: HIGH (established control theory, decades of literature)
- AC phase-cut control: HIGH (standard power electronics patterns)
- ESP-IDF APIs: MEDIUM (based on training data, should verify with official docs)
- Espresso machine domain: MEDIUM (based on current codebase + general knowledge)

**Notes:**
- No web research available (WebSearch permission denied)
- Findings based on:
  - Safety-critical embedded systems engineering principles
  - Control theory and PID best practices
  - Power electronics and AC control patterns
  - Current codebase analysis (main.cpp, PROJECT.md, ARCHITECTURE.md)
  - User's stated previous implementation (gptimer, NTC lookup table, inputToPower)

**Recommended verification:**
- ESP-IDF gptimer API documentation
- ESP-IDF ADC calibration API documentation
- ESP-IDF NVS API documentation
- ESP-IDF Task Watchdog Timer documentation
- NTC 3090 thermistor datasheet for physical limits

**User's stated working implementations to reference:**
- gptimer for precise phase-cut timing
- NTC 3090 lookup table (6620 entries, 0-300°C)
- inputToPower() linearization function
- BLE connectivity (not needed this time, but proves ESP-IDF integration works)
