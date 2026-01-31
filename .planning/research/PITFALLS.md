# Domain Pitfalls: ESP32 Timer Integration and AC Phase Control

**Domain:** ESP32-S3 gptimer with Arduino + AC Phase Angle Control
**Researched:** 2026-01-31
**Confidence:** MEDIUM (based on training knowledge and code analysis)

## Critical Pitfalls

Mistakes that cause rewrites or major issues.

### Pitfall 1: Flash Cache Disabled During ISR Execution
**What goes wrong:** ISR code stored in flash becomes inaccessible during WiFi operations, SPI flash writes, or OTA updates. Timer callback fails to execute, causing:
- Random heater firing
- Complete loss of control
- System crash/reboot

**Why it happens:** ESP32 flash is memory-mapped. When flash is accessed for writes (e.g., logging, WiFi config), the cache is briefly disabled. Code in flash cannot execute during this window.

**Consequences:**
- Triac fires at random times or not at all
- Temperature control becomes erratic
- Safety risk: heater may stay on continuously
- Hard to debug (timing-dependent, intermittent)

**Prevention:**
```cpp
// CRITICAL: All ISR-related functions MUST have IRAM_ATTR
void IRAM_ATTR zeroCrossISR() { /* ... */ }

bool IRAM_ATTR timer_callback(gptimer_handle_t timer,
                               const gptimer_alarm_event_data_t *edata,
                               void *user_ctx) { /* ... */ }

// Even small helper functions called from ISR
void IRAM_ATTR setTriacPin(bool state) {
    digitalWrite(PIN_TRIAC, state ? HIGH : LOW);
}
```

**Detection:**
- Erratic behavior appears after WiFi operations
- Build warnings: "function not in IRAM" (enable with -Werror=all)
- Crash logs showing exceptions during flash operations
- Use esp_intr_dump() to see ISR locations

**Testing:**
- Enable WiFi and monitor temperature control stability
- Perform OTA update while controlling temperature
- Write to SPIFFS/LittleFS while heater active
- All should show no timing degradation

### Pitfall 2: Non-Atomic 32-bit Variable Access
**What goes wrong:** `volatile uint32_t` variables are not guaranteed atomic on ESP32. Reading/writing may be split into multiple instructions, causing race conditions.

**Why it happens:**
```cpp
// BAD: This is NOT atomic on ESP32
volatile uint32_t phaseDelayUs = 5000;

// In loop()
phaseDelayUs = 7500;  // Compiled as multiple instructions:
                      // LOAD immediate 7500 to register
                      // STORE lower 16 bits
                      // STORE upper 16 bits

// In ISR (may execute between the two stores!)
uint32_t delay = phaseDelayUs;  // Might read 5000, 7500, or garbage
```

**Consequences:**
- ISR reads corrupted phase delay value
- Triac fires at wrong time
- Oscilloscope shows timing jitter
- Temperature control becomes unstable
- **Intermittent:** Only happens when ISR fires during the write window

**Prevention:**
```cpp
#include <atomic>

// CORRECT: Atomic operations
std::atomic<uint32_t> phaseDelayUs{5000};

// In loop() - guaranteed atomic write
phaseDelayUs.store(7500, std::memory_order_relaxed);

// In ISR - guaranteed atomic read
uint32_t delay = phaseDelayUs.load(std::memory_order_relaxed);
```

**Alternative (if C++ atomics not available):**
```cpp
// Use portENTER_CRITICAL/portEXIT_CRITICAL
volatile uint32_t phaseDelayUs = 5000;

// In loop()
portENTER_CRITICAL(&timerMux);
phaseDelayUs = 7500;
portEXIT_CRITICAL(&timerMux);

// In ISR
portENTER_CRITICAL_ISR(&timerMux);
uint32_t delay = phaseDelayUs;
portEXIT_CRITICAL_ISR(&timerMux);
```

**Detection:**
- Oscilloscope shows random timing jitter
- Phase delay values logged from ISR show impossible values
- Issue is timing-dependent (hard to reproduce)
- More likely at high PID update rates

**Testing:**
- Rapid PID updates (10Hz or faster)
- Monitor phase timing with oscilloscope
- Look for pulses at incorrect times
- Log phase_delay values from both ISR and loop, compare

### Pitfall 3: Timer Enable State Management
**What goes wrong:** Forgetting to call `gptimer_enable()` after creation, or calling `gptimer_start()` on disabled timer.

**Why it happens:**
```cpp
// BAD: Sequence is wrong
gptimer_new_timer(&config, &timer);
gptimer_start(timer);  // FAILS: ESP_ERR_INVALID_STATE

// Timer is still in INIT state, not ENABLE state
```

**Consequences:**
- Timer never fires
- Triac never pulses
- Heater stays off
- No error indication (silent failure if not checking return codes)

**Prevention:**
```cpp
// CORRECT: Enable before first use
void setup() {
    // 1. Create
    ESP_ERROR_CHECK(gptimer_new_timer(&config, &phase_delay_timer));

    // 2. Register callbacks
    gptimer_event_callbacks_t cbs = { .on_alarm = timer_callback };
    ESP_ERROR_CHECK(gptimer_register_event_callbacks(phase_delay_timer, &cbs, NULL));

    // 3. Enable (moves to ENABLE state)
    ESP_ERROR_CHECK(gptimer_enable(phase_delay_timer));

    // Now can start/stop in ISR
}

// In ISR - now this works
void IRAM_ATTR zeroCrossISR() {
    gptimer_start(phase_delay_timer);  // OK: timer is enabled
}
```

**Detection:**
- Timer callback never executes
- Zero-crossing ISR fires but no triac pulses
- ESP_ERROR_CHECK() catches error during development
- Serial log shows "invalid state" errors

**Testing:**
- Remove `gptimer_enable()` call temporarily
- Verify ESP_ERROR_CHECK catches the issue
- Add logging to timer callback to verify it executes

### Pitfall 4: Zero-Crossing Missed During Long ISR
**What goes wrong:** Current implementation blocks ISR for up to 9.5ms using `delayMicroseconds()`. If zero-crossing happens during this time, it's missed.

**Why it happens:**
```
Time    ISR State                           AC Mains
----    ---------                           --------
0ms     Zero-cross detected                 Zero-cross
0ms     Enter ISR
0-9.5ms Blocked in delayMicroseconds()      |
10ms    Still blocked...                    Next zero-cross! (MISSED)
9.5ms   Fire triac pulse
9.6ms   Exit ISR
10ms    Next zero-cross occurs              Can't detect (still in ISR)
```

**Consequences:**
- At 50Hz, half-cycles are 10ms apart
- If phase delay >10ms (impossible but if bug): Zero-cross definitely missed
- If phase delay ~9.5ms: Race condition, may miss alternating cycles
- Power control becomes irregular (half power delivered)
- Heater operates at 25Hz instead of 50Hz

**Prevention:**
```cpp
// BEFORE: Blocking ISR
void IRAM_ATTR zeroCrossISR() {
    zeroCrossCount++;
    if (phaseDelayUs < MAX_PHASE_DELAY_US) {
        delayMicroseconds(phaseDelayUs);  // BLOCKS for up to 9.5ms
        digitalWrite(PIN_TRIAC, HIGH);
        delayMicroseconds(TRIAC_PULSE_US);
        digitalWrite(PIN_TRIAC, LOW);
    }
}

// AFTER: Non-blocking ISR with timer
void IRAM_ATTR zeroCrossISR() {
    zeroCrossCount++;
    uint32_t delay = phaseDelayUs.load(std::memory_order_relaxed);

    if (delay < MAX_PHASE_DELAY_US) {
        gptimer_set_raw_count(phase_delay_timer, 0);
        gptimer_alarm_config_t alarm = { .alarm_count = delay };
        gptimer_set_alarm_action(phase_delay_timer, &alarm);
        gptimer_start(phase_delay_timer);
    }
    // Exit immediately (~5μs)
}
```

**Detection:**
- Zero-cross count lower than expected (should be 100/sec at 50Hz)
- Oscilloscope shows missed triac pulses
- Power delivered is half of commanded value
- Issue worse at high power settings (long phase delays)

**Testing:**
- Set power to 95% (maximum phase delay)
- Monitor zero-cross counter: should be 100 ±2 per second
- Oscilloscope: verify no missing pulses
- Current sensor: verify RMS current matches commanded power

## Moderate Pitfalls

Mistakes that cause delays or technical debt.

### Pitfall 5: Incorrect Memory Ordering in Atomics
**What goes wrong:** Using wrong `memory_order` parameter with atomics, causing:
- Performance overhead (seq_cst is slowest)
- Subtle bugs on multicore systems (relaxed too weak)

**Why it happens:** Default `memory_order_seq_cst` provides strongest guarantees but is overkill for simple ISR-to-task communication.

**Prevention:**
```cpp
// For independent variables (most common case)
std::atomic<uint32_t> phaseDelayUs{0};
std::atomic<uint32_t> zeroCrossCount{0};

// Write from loop
phaseDelayUs.store(value, std::memory_order_relaxed);  // Fast, sufficient

// Read from ISR
uint32_t delay = phaseDelayUs.load(std::memory_order_relaxed);  // Fast

// When variables have ordering dependencies (rare)
std::atomic<bool> data_ready{false};
std::atomic<uint32_t> data_value{0};

// Writer
data_value.store(123, std::memory_order_relaxed);
data_ready.store(true, std::memory_order_release);  // Ensures data_value visible

// Reader
if (data_ready.load(std::memory_order_acquire)) {  // Synchronizes with release
    uint32_t value = data_value.load(std::memory_order_relaxed);
}
```

**Guidelines:**
- `relaxed`: Independent variables (phase delay, counters)
- `acquire/release`: Synchronization between related variables
- `seq_cst`: Never needed for this application
- **When in doubt:** Use relaxed for simple ISR-to-task communication

### Pitfall 6: Timer Callback Doing Too Much Work
**What goes wrong:** Putting complex logic in timer callback (ISR context).

**Why it happens:** Timer callback looks like normal function but is ISR context with restrictions:
- No Serial.print/println
- No malloc/free
- No floating point
- No delays >100μs
- No non-IRAM function calls

**Prevention:**
```cpp
// BAD: Complex callback
bool IRAM_ATTR timer_callback(...) {
    Serial.println("Timer fired!");  // NOT ALLOWED in ISR
    float power = computePID(set, measured);  // Floating point, slow
    updateDisplay();  // Not IRAM, very slow
    return false;
}

// GOOD: Minimal callback
bool IRAM_ATTR timer_callback(...) {
    // Just fire the triac pulse
    digitalWrite(PIN_TRIAC, HIGH);
    delayMicroseconds(TRIAC_PULSE_US);  // OK: short delay
    digitalWrite(PIN_TRIAC, LOW);
    return false;
}

// If need to signal loop()
bool IRAM_ATTR timer_callback(...) {
    digitalWrite(PIN_TRIAC, HIGH);
    delayMicroseconds(TRIAC_PULSE_US);
    digitalWrite(PIN_TRIAC, LOW);

    // Set flag for loop() to process
    pulse_fired.store(true, std::memory_order_release);
    return false;
}
```

**Rule of thumb:** Timer callback should complete in <100μs. Anything longer, use FreeRTOS notification to wake a task.

### Pitfall 7: Not Checking ESP-IDF Function Return Values
**What goes wrong:** Silent failures when timer API calls fail.

**Why it happens:**
```cpp
// BAD: Ignoring errors
gptimer_new_timer(&config, &timer);  // What if it fails?
gptimer_enable(timer);                // What if timer is NULL?
```

**Prevention:**
```cpp
// GOOD: Check all errors during setup
esp_err_t ret = gptimer_new_timer(&config, &phase_delay_timer);
if (ret != ESP_OK) {
    Serial.printf("Failed to create timer: %s\n", esp_err_to_name(ret));
    // Handle error: disable heater, show error on display, etc.
}

// Better: Use ESP_ERROR_CHECK macro (aborts on error)
ESP_ERROR_CHECK(gptimer_new_timer(&config, &phase_delay_timer));
ESP_ERROR_CHECK(gptimer_register_event_callbacks(phase_delay_timer, &cbs, NULL));
ESP_ERROR_CHECK(gptimer_enable(phase_delay_timer));

// In ISR: Can't abort, check manually
esp_err_t ret = gptimer_start(phase_delay_timer);
if (ret != ESP_OK) {
    error_count.fetch_add(1, std::memory_order_relaxed);
    // Can't print from ISR, just count errors
}
```

### Pitfall 8: Display Updates Causing Flash Cache Interference
**What goes wrong:** M5.Lcd operations access SPI flash (for fonts, images), potentially disabling cache.

**Why it happens:** TFT_eSPI library (used by M5GFX) stores font data in flash. Drawing text fetches from flash, disabling cache briefly.

**Prevention:**
- **Already handled:** ISR code in IRAM, unaffected by flash access
- **Verify:** No IRAM warnings during compilation
- **Monitor:** Check timing stability during display updates

**Testing:**
```cpp
void loop() {
    // Stress test: Continuous display updates
    while (true) {
        drawDisplay();  // Full screen redraw
        delay(1);       // Max update rate
    }
    // Monitor: Phase timing should remain stable
}
```

**If issues occur:**
- Move font data to PSRAM/IRAM (advanced)
- Reduce display update rate
- Use simpler graphics (less flash access)

## Minor Pitfalls

Mistakes that cause annoyance but are fixable.

### Pitfall 9: Timer Alarm Not Reset Between Uses
**What goes wrong:** Starting timer without resetting counter, causes incorrect delay.

**Why it happens:**
```cpp
// Cycle 1: Timer counts 0 → 5000, fires at 5000μs ✓
// Cycle 2: Timer still at 5000, start called
//          Alarm at 5000, but counter already there!
//          Fires immediately (0μs delay) ✗
```

**Prevention:**
```cpp
void IRAM_ATTR zeroCrossISR() {
    // Reset counter to 0 before configuring new alarm
    gptimer_set_raw_count(phase_delay_timer, 0);

    gptimer_alarm_config_t alarm = { .alarm_count = delay };
    gptimer_set_alarm_action(phase_delay_timer, &alarm);
    gptimer_start(phase_delay_timer);
}
```

### Pitfall 10: Forgetting to Stop Timer Before Reconfiguration
**What goes wrong:** Reconfiguring alarm while timer is running.

**Prevention:**
```cpp
void IRAM_ATTR zeroCrossISR() {
    // Stop timer if still running (e.g., previous cycle too long)
    gptimer_stop(phase_delay_timer);

    // Now safe to reconfigure
    gptimer_set_raw_count(phase_delay_timer, 0);
    gptimer_set_alarm_action(phase_delay_timer, &alarm_config);
    gptimer_start(phase_delay_timer);
}
```

### Pitfall 11: Power Calculation Inversion
**What goes wrong:** Confusing phase delay with power percentage.

**Current mapping (correct):**
- 0% power → maximum delay (9500μs) → triac fires late → low power ✓
- 100% power → minimum delay (500μs) → triac fires early → high power ✓

**Common mistake:**
```cpp
// WRONG: Inverted mapping
phaseDelayUs = map(power, 0, 100, MIN_PHASE_DELAY_US, MAX_PHASE_DELAY_US);
// This gives: 0% → 500μs (HIGH POWER!) ✗
```

**Prevention:**
```cpp
// CORRECT: Inverted source range
phaseDelayUs = map((int)(power * 10), 0, 1000,
                   MAX_PHASE_DELAY_US, MIN_PHASE_DELAY_US);
//             ↑ Note: max first, then min (inverted)
```

**Testing:** Verify with current sensor:
- 0% power → minimal current
- 50% power → ~half RMS current
- 100% power → maximum current

### Pitfall 12: Triac Pulse Width Too Short
**What goes wrong:** Triac doesn't trigger reliably if pulse <10μs.

**Why it happens:** MOC3021 optocoupler has 1-5mA LED forward current requirement. Gate trigger needs ~10-50μs to charge gate capacitance.

**Prevention:**
```cpp
// Current: 100μs pulse (conservative, reliable)
constexpr int TRIAC_PULSE_US = 100;

// Minimum safe value: 50μs
// Below 10μs: Unreliable triggering
```

**Testing:**
- Reduce pulse width incrementally
- Monitor triac firing with oscilloscope
- Find minimum reliable value
- Add 2x safety margin

## Phase-Specific Warnings

| Phase Topic | Likely Pitfall | Mitigation |
|-------------|---------------|------------|
| **gptimer Setup** | Forgetting to enable timer | Use ESP_ERROR_CHECK for all setup calls |
| **ISR Migration** | Keeping blocking delays | Verify ISR execution time <10μs with profiling |
| **Atomic Variables** | Using volatile instead of atomic | Convert all ISR-shared variables to std::atomic<> |
| **IRAM Placement** | Forgetting IRAM_ATTR on callbacks | Enable -Werror=all, check build warnings |
| **Timer Callback** | Doing complex work in callback | Keep callback <100μs, move logic to loop() |
| **Testing** | Not validating with oscilloscope | Hardware timing validation is mandatory |
| **WiFi Integration** | Flash cache disabled breaks ISR | All ISR code must be IRAM before enabling WiFi |
| **Power Mapping** | Inverting phase delay calculation | Test with current sensor at 0%, 50%, 100% |

## Debugging Checklist

When timer integration doesn't work:

**Symptoms: Timer callback never fires**
- [ ] Is `gptimer_enable()` called in setup?
- [ ] Is callback registered before enable?
- [ ] Is timer being started in ISR?
- [ ] Check ESP-IDF error codes

**Symptoms: Erratic timing, crashes**
- [ ] All ISR functions have IRAM_ATTR?
- [ ] Build with -Werror=all, check warnings
- [ ] Atomic variables used for ISR-task communication?
- [ ] Timer counter reset before each use?

**Symptoms: Works sometimes, fails others**
- [ ] Race condition: Use atomics not volatile
- [ ] Flash cache: Add IRAM_ATTR
- [ ] Test during WiFi operations
- [ ] Test during display updates

**Symptoms: Wrong triac timing**
- [ ] Power-to-delay mapping inverted?
- [ ] Timer resolution correct (1MHz = 1μs)?
- [ ] Phase delay value range correct?
- [ ] Oscilloscope confirms zero-cross to pulse delay

## ESP32-S3 Specific Considerations

**Timer resources:**
- 4 general purpose timers available
- Current usage: 1 timer for phase delay
- Remaining: 3 timers for future features

**Clock sources:**
- APB_CLK (80MHz, default) - recommended
- XTAL_CLK (40MHz) - more stable if APB changes
- Resolution set to 1MHz (1μs per tick)

**Core affinity:**
- ESP32-S3 is dual-core
- Arduino loop() runs on Core 1 by default
- ISRs can fire on any core
- Atomics ensure safety across cores

**Power management:**
- Light sleep not compatible with microsecond timing
- Deep sleep stops all timers
- If adding WiFi sleep modes: Keep modem sleep only

## Safety Implications

Phase angle control directly affects heating element. Timer failures have safety consequences:

**Failure mode: Timer callback doesn't fire**
- Result: Triac never triggers
- Safety: Heater stays OFF (safe failure) ✓

**Failure mode: ISR misses zero-crossings**
- Result: Irregular power delivery
- Safety: Heater operates at reduced power (safe) ✓

**Failure mode: Corrupted phase delay reads**
- Result: Triac fires at wrong time
- Safety: May deliver more power than intended
- **Mitigation:** Temperature safety cutoff in loop() (already implemented, line 277)

**Failure mode: Timer fires continuously**
- Result: Multiple pulses per half-cycle
- Safety: Heater receives maximum power
- **Mitigation:**
  - Thermal fuse in heater circuit (hardware)
  - Over-temperature cutoff in code (already implemented)
  - Timer one-shot mode prevents continuous firing

**Recommendation:** Add watchdog monitoring:
```cpp
// In loop()
static uint32_t lastZCCount = 0;
if (millis() - lastWatchdogCheck > 5000) {
    if (zeroCrossCount == lastZCCount) {
        // No zero-crossings in 5 seconds: Hardware fault
        setPowerLevel(0);
        // Display error, disable heater permanently
    }
    lastZCCount = zeroCrossCount;
    lastWatchdogCheck = millis();
}
```

## Sources

**Note:** This document is based on:
- Analysis of current main.cpp implementation
- Training knowledge of ESP-IDF gptimer API
- Embedded systems ISR best practices
- ESP32-S3 hardware characteristics
- Common pitfalls from ESP32 AC control applications

**Confidence:** MEDIUM - Core ISR principles are well-established, but specific ESP-IDF API behavior should be verified against current documentation.

**Recommended validation:**
- Test each pitfall scenario during development
- Use oscilloscope for all timing validation
- Enable all compiler warnings (-Werror=all)
- Perform stress testing with WiFi/display active
