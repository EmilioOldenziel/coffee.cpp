# Architecture Patterns: ESP-IDF gptimer Integration with Arduino

**Domain:** ESP32 Phase-Cut AC Control with Zero-Crossing Detection
**Researched:** 2026-01-31
**Confidence:** MEDIUM (based on training knowledge - official documentation not accessible)

## Problem Statement

Current architecture uses `delayMicroseconds()` inside zero-crossing ISR (lines 64-67 in main.cpp). This blocks the ISR for the entire phase delay period (up to 9500μs), preventing other interrupts and causing timing jitter.

**Goal:** Replace blocking delay with ESP-IDF gptimer one-shot mode to achieve:
- Non-blocking zero-crossing ISR
- Precise phase delay timing (microsecond accuracy)
- Triac pulse generation from timer callback
- Display updates in loop() without affecting timer precision

## Recommended Architecture

```
┌─────────────────────────────────────────────────────────────┐
│                    Arduino loop()                            │
│  - M5.update()                                               │
│  - Read temperature (100ms interval)                         │
│  - Compute PID (100ms interval)                              │
│  - Update display (200ms interval)                           │
│  - Update atomic phase_delay_us variable                     │
└─────────────────────────────────────────────────────────────┘
                          ↕ (atomic read/write)
┌─────────────────────────────────────────────────────────────┐
│              Shared State (volatile/atomic)                  │
│  - atomic<uint32_t> phase_delay_us                           │
│  - atomic<uint32_t> zero_cross_count                         │
│  - volatile bool timer_armed                                 │
└─────────────────────────────────────────────────────────────┘
                          ↕
┌─────────────────────────────────────────────────────────────┐
│         Zero-Crossing ISR (GPIO 7, IRAM_ATTR)                │
│  1. Increment counter                                        │
│  2. Read phase_delay_us (atomic)                             │
│  3. Configure gptimer alarm value                            │
│  4. Start gptimer one-shot                                   │
│  5. Exit immediately (~5-10μs)                               │
└─────────────────────────────────────────────────────────────┘
                          ↓ (after phase delay)
┌─────────────────────────────────────────────────────────────┐
│         gptimer Callback (IRAM_ATTR)                         │
│  1. Fire on alarm after precise delay                        │
│  2. Set GPIO HIGH (triac pulse start)                        │
│  3. Start another gptimer for pulse width (100μs)            │
│     OR use delayMicroseconds(100) if acceptable             │
│  4. Set GPIO LOW (triac pulse end)                           │
│  5. Stop timer                                               │
└─────────────────────────────────────────────────────────────┘
```

### Component Boundaries

| Component | Responsibility | Communicates With | Execution Context |
|-----------|---------------|-------------------|-------------------|
| **Arduino loop()** | Temperature reading, PID computation, display updates, user input | Shared state (atomic writes) | FreeRTOS task (loopTask) |
| **Zero-Crossing ISR** | Detect zero-cross, start phase delay timer | gptimer API, shared state (atomic reads) | ISR context (IRAM) |
| **gptimer Callback** | Fire triac pulse after precise delay | GPIO direct, shared state | ISR context (IRAM) |
| **Shared State** | Phase delay value, statistics | All components | Memory (volatile/atomic) |

### Data Flow

```
1. Arduino loop() computes PID
   ↓
2. loop() writes phase_delay_us (atomic store)
   ↓
3. Zero-crossing detected on GPIO 7
   ↓
4. Zero-cross ISR reads phase_delay_us (atomic load)
   ↓
5. Zero-cross ISR configures and starts gptimer one-shot
   ↓
6. ISR returns immediately (non-blocking)
   ↓
7. gptimer counts up in hardware
   ↓
8. Timer alarm fires after phase_delay_us
   ↓
9. gptimer callback executes
   ↓
10. Callback fires triac pulse (GPIO HIGH → delay → GPIO LOW)
```

## Patterns to Follow

### Pattern 1: ESP-IDF gptimer in Arduino Framework
**What:** Direct use of ESP-IDF APIs within Arduino sketch

**When:** Arduino framework is built on ESP-IDF for ESP32; ESP-IDF APIs are accessible

**Implementation:**
```cpp
#include <Arduino.h>
#include <driver/gptimer.h>

// Global timer handle
gptimer_handle_t phase_delay_timer = NULL;

// Timer callback (must be IRAM_ATTR)
bool IRAM_ATTR timer_callback(gptimer_handle_t timer,
                               const gptimer_alarm_event_data_t *edata,
                               void *user_ctx) {
    // Fire triac pulse
    digitalWrite(PIN_TRIAC, HIGH);
    delayMicroseconds(TRIAC_PULSE_US);  // Acceptable in callback if short
    digitalWrite(PIN_TRIAC, LOW);

    return false;  // Don't reload alarm (one-shot behavior)
}

void setup() {
    // Configure gptimer
    gptimer_config_t timer_config = {
        .clk_src = GPTIMER_CLK_SRC_DEFAULT,
        .direction = GPTIMER_COUNT_UP,
        .resolution_hz = 1000000,  // 1MHz = 1μs resolution
    };
    ESP_ERROR_CHECK(gptimer_new_timer(&timer_config, &phase_delay_timer));

    // Set callback
    gptimer_event_callbacks_t cbs = {
        .on_alarm = timer_callback,
    };
    ESP_ERROR_CHECK(gptimer_register_event_callbacks(phase_delay_timer, &cbs, NULL));

    // Enable timer (must be done before use)
    ESP_ERROR_CHECK(gptimer_enable(phase_delay_timer));
}
```

**Why this works:**
- Arduino-ESP32 framework includes ESP-IDF headers
- No conflicts with Arduino APIs (timers are independent)
- Hardware timer provides microsecond precision independent of loop() execution

### Pattern 2: Atomic Communication Between ISR and Loop
**What:** Use `std::atomic<>` for lock-free ISR-to-task communication

**When:** ISR needs to read values set by Arduino loop() without race conditions

**Implementation:**
```cpp
#include <atomic>

// Shared state with atomic access
std::atomic<uint32_t> phase_delay_us{MAX_PHASE_DELAY_US};
std::atomic<uint32_t> zero_cross_count{0};

// In Arduino loop() - main task context
void loop() {
    float pid_output = computePID(setTemperature, currentTemperature);
    setPowerLevel(pid_output);  // This updates phase_delay_us atomically
}

void setPowerLevel(float power) {
    uint32_t new_delay = map((int)(power * 10), 0, 1000,
                             MAX_PHASE_DELAY_US, MIN_PHASE_DELAY_US);
    phase_delay_us.store(new_delay, std::memory_order_relaxed);
}

// In ISR context
void IRAM_ATTR zeroCrossISR() {
    zero_cross_count.fetch_add(1, std::memory_order_relaxed);

    uint32_t delay = phase_delay_us.load(std::memory_order_relaxed);

    // Configure and start timer with this delay
    gptimer_alarm_config_t alarm_config = {
        .alarm_count = delay,  // Fire after this many microseconds
        .reload_count = 0,
        .flags.auto_reload_on_alarm = false,  // One-shot
    };
    gptimer_set_alarm_action(phase_delay_timer, &alarm_config);
    gptimer_start(phase_delay_timer);
}
```

**Why atomic vs volatile:**
- `std::atomic<>` provides lock-free operations safe for ISR context
- `volatile` only prevents compiler optimization, doesn't guarantee atomicity
- `memory_order_relaxed` sufficient here (no ordering requirements)
- No mutex/critical section overhead

### Pattern 3: One-Shot Timer Reconfiguration
**What:** Reconfigure gptimer alarm value on each zero-crossing for variable phase delays

**When:** Phase delay changes dynamically based on PID output

**Implementation:**
```cpp
void IRAM_ATTR zeroCrossISR() {
    // Stop timer if still running (shouldn't happen normally)
    gptimer_stop(phase_delay_timer);

    // Reset counter to 0
    gptimer_set_raw_count(phase_delay_timer, 0);

    // Read current phase delay (changes with PID output)
    uint32_t delay = phase_delay_us.load(std::memory_order_relaxed);

    if (delay < MAX_PHASE_DELAY_US) {
        // Configure alarm for this specific delay
        gptimer_alarm_config_t alarm_config = {
            .alarm_count = delay,
            .reload_count = 0,
            .flags.auto_reload_on_alarm = false,
        };
        gptimer_set_alarm_action(phase_delay_timer, &alarm_config);

        // Start counting
        gptimer_start(phase_delay_timer);
    }
    // else: power is 0, don't start timer (triac stays off)
}
```

**Timing characteristics:**
- ISR execution time: ~5-10μs (compared to up to 9500μs with blocking delay)
- Timer configuration overhead: ~2-3μs
- Timer precision: ±1μs (hardware counter at 1MHz)

### Pattern 4: IRAM Placement for Critical Functions
**What:** Place ISRs and timer callbacks in IRAM for deterministic execution

**When:** Functions called from ISR context need guaranteed fast access

**Implementation:**
```cpp
// All ISR-related functions must be IRAM_ATTR
void IRAM_ATTR zeroCrossISR() { /* ... */ }

bool IRAM_ATTR timer_callback(gptimer_handle_t timer,
                               const gptimer_alarm_event_data_t *edata,
                               void *user_ctx) { /* ... */ }

// Helper functions called from ISR also need IRAM
void IRAM_ATTR fireTriacPulse() {
    digitalWrite(PIN_TRIAC, HIGH);
    delayMicroseconds(TRIAC_PULSE_US);
    digitalWrite(PIN_TRIAC, LOW);
}
```

**Why IRAM:**
- Flash cache may be disabled during operations (e.g., WiFi, SPI flash writes)
- IRAM guarantees code is always accessible
- Prevents flash cache misses that add 10-100μs jitter
- Critical for microsecond-precision timing

## Anti-Patterns to Avoid

### Anti-Pattern 1: Blocking Delays in ISR
**What:** Current implementation using `delayMicroseconds()` in ISR (lines 64-67)

**Why bad:**
- Blocks all interrupts for up to 9.5ms
- Prevents other ISRs from executing
- Causes watchdog timeouts if delay too long
- Prevents zero-crossing detection on next cycle if delay > 10ms
- Adds jitter to display/button handling

**Instead:** Use hardware timer to fire after delay (Pattern 3)

**Migration path:**
1. Implement gptimer setup in `setup()`
2. Modify `zeroCrossISR()` to start timer instead of blocking
3. Move triac pulse logic to timer callback
4. Test with oscilloscope to verify timing

### Anti-Pattern 2: Non-Atomic Shared Variables
**What:** Using plain `volatile` for ISR-task communication

**Current risk:** `phaseDelayUs` (line 39) is volatile but not atomic

**Why bad:**
- 32-bit writes may not be atomic on all architectures
- Compiler may reorder operations
- Risk of reading half-updated value during write

**Instead:** Use `std::atomic<uint32_t>` (Pattern 2)

**Example problem scenario:**
```cpp
// BAD: Race condition
volatile uint32_t phaseDelayUs = 5000;

// Thread 1 (loop)
phaseDelayUs = 7500;  // May be two 16-bit writes

// Thread 2 (ISR) - might read intermediate value!
uint32_t delay = phaseDelayUs;  // Could read 5000, 7500, or garbage
```

**Fixed with atomic:**
```cpp
std::atomic<uint32_t> phaseDelayUs{5000};

// Thread 1
phaseDelayUs.store(7500, std::memory_order_relaxed);  // Guaranteed atomic

// Thread 2
uint32_t delay = phaseDelayUs.load(std::memory_order_relaxed);  // Guaranteed atomic
```

### Anti-Pattern 3: Complex Logic in Timer Callback
**What:** Doing extensive processing in timer callback

**Why bad:**
- Timer callback is ISR context (must be fast)
- Blocking operations (Serial.print, malloc, etc.) not allowed
- Long callbacks delay other ISRs

**Instead:**
- Keep callback minimal (fire pulse only)
- Set flags for loop() to process
- Use FreeRTOS notifications for task synchronization if needed

**Acceptable in callback:**
- GPIO operations (digitalWrite)
- Short delays (<100μs)
- Atomic variable updates
- Simple calculations

**Not acceptable in callback:**
- Serial.print/println
- malloc/free
- Floating point math (slow on ESP32)
- Loop constructs
- Function calls to non-IRAM functions

### Anti-Pattern 4: Forgetting to Enable Timer
**What:** Creating and configuring timer but not enabling it

**Why bad:**
- `gptimer_start()` will fail with ESP_ERR_INVALID_STATE
- Timer remains in init state, alarm never fires

**Instead:** Always call `gptimer_enable()` before first use (Pattern 1)

**Correct sequence:**
```cpp
void setup() {
    // 1. Create timer
    gptimer_new_timer(&config, &timer);

    // 2. Register callbacks
    gptimer_register_event_callbacks(timer, &cbs, NULL);

    // 3. Enable timer (moves from init to enable state)
    gptimer_enable(timer);

    // Now timer can be started/stopped in ISR
}
```

## Memory and Concurrency Considerations

### Memory Placement

| Memory Region | What Goes Here | Why |
|---------------|---------------|-----|
| **IRAM** | ISR functions, timer callbacks, critical helpers | Guaranteed fast access, no flash cache dependency |
| **DRAM** | Atomic variables, volatile flags | Guaranteed RAM access from ISR context |
| **Flash** | Arduino loop() code, display functions, PID logic | Non-critical code, acceptable to cache |

**IRAM budget:**
- ESP32-S3 has ~400KB IRAM
- Each IRAM function costs ~100-500 bytes
- gptimer driver uses ~2-3KB IRAM
- Current ISR + callbacks: ~500 bytes
- **Verdict:** No IRAM constraints for this application

### Concurrency Scenarios

**Scenario 1: PID Updates Phase Delay While ISR Reads It**
```
Time    Loop (Task)                 ISR (Zero-Cross)
----    -----------                 ----------------
0ms     Computing PID...
5ms     phase_delay_us.store(3500)
5.001ms                             zero_cross!
5.001ms                             delay = phase_delay_us.load() = 3500
5.001ms                             start timer with 3500μs
8.501ms                             timer fires → triac pulse
```
**Result:** Safe. Atomic load/store prevents torn reads. ISR gets either old or new value (both valid).

**Scenario 2: Display Update While Timer Callback Fires**
```
Time    Loop (Task)                 Timer Callback
----    -----------                 --------------
0ms     Drawing display...
2ms     M5.Lcd.fillRect()
2.5ms                               Alarm fires!
2.5ms                               digitalWrite(HIGH)
2.5ms                               delayMicroseconds(100)
2.6ms                               digitalWrite(LOW)
2.6ms   Still drawing...            (callback done)
```
**Result:** Safe. Timer callback is independent. Display rendering doesn't affect timer precision.

**Scenario 3: Button Press During Zero-Crossing**
```
Time    M5.update()                 ISR
----    -----------                 ---
0ms     Reading button...
1ms     Debouncing...               zero_cross!
1ms                                 start timer (5μs execution)
1.005ms Still debouncing...         (ISR done)
```
**Result:** Safe. ISR preempts loop(), executes quickly (~5μs), returns. Button handling resumes.

### Critical Section Analysis

**Where critical sections are NOT needed:**
- ISR → atomic variable → loop: Atomics provide lock-free synchronization
- Timer callback → GPIO: Direct hardware access, no shared state
- PID computation: Only reads atomic values, writes result atomically

**Where critical sections MIGHT be needed:**
- If implementing advanced features (e.g., history buffer updated from ISR)
- If adding WiFi/Bluetooth (may disable interrupts briefly)
- **Current architecture:** No critical sections required

### Watchdog Considerations

**ESP32 has two watchdogs:**
1. **Interrupt watchdog:** Triggers if interrupts disabled >10ms
2. **Task watchdog:** Triggers if a task doesn't yield

**Current architecture:**
- Zero-cross ISR: ~5μs (safe)
- Timer callback: ~105μs (safe)
- Loop iterations: <200ms with delay(10) (safe)

**No watchdog issues expected.**

## Build and Implementation Order

### Phase 1: Add gptimer Infrastructure (No Behavior Change)
**Goal:** Add timer code alongside existing delay-based ISR

1. Add `#include <driver/gptimer.h>` to main.cpp
2. Add global `gptimer_handle_t phase_delay_timer = NULL;`
3. Implement `timer_callback()` with IRAM_ATTR
4. Add timer initialization in `setup()`:
   - Create timer
   - Register callback
   - Enable timer
5. **Keep existing `delayMicroseconds()` ISR active**
6. Add debug logging to verify timer fires correctly
7. Test: Timer callback should fire but not control triac yet

**Success criteria:**
- Code compiles
- Timer callback logs indicate proper firing
- Existing behavior unchanged (triac still controlled by old ISR)

### Phase 2: Switch to Timer-Based Control
**Goal:** Replace blocking delay with timer start

1. Convert `volatile` variables to `std::atomic<>`
2. Modify `zeroCrossISR()`:
   - Remove `delayMicroseconds()` and triac pulse
   - Add timer configuration and start
3. Move triac pulse logic to `timer_callback()`
4. Add atomic loads/stores with appropriate memory ordering
5. Test with oscilloscope:
   - Verify zero-cross to triac pulse timing
   - Measure ISR execution time (<10μs expected)
   - Check for timing jitter

**Success criteria:**
- Zero-cross ISR executes in <10μs
- Triac pulses fire at correct phase angle
- No timing jitter observed
- Display updates don't affect timing

### Phase 3: Optimization and Validation
**Goal:** Refine and verify production readiness

1. Add IRAM_ATTR to all critical functions
2. Measure and log timer precision
3. Stress test: Rapid PID changes, fast display updates
4. Add error handling for timer API calls
5. Document timer resource usage
6. Performance comparison vs old implementation

**Success criteria:**
- Timing precision: ±1-2μs
- ISR overhead: <5μs
- No watchdog resets during stress testing
- Temperature control stability maintained/improved

### Testing Strategy

**Unit tests:**
- [ ] Timer callback fires after configured delay
- [ ] Atomic variables prevent race conditions
- [ ] ISR execution time <10μs
- [ ] Timer reconfiguration works for variable delays

**Integration tests:**
- [ ] PID → phase delay → timer → triac pulse flow
- [ ] Display updates don't add timing jitter
- [ ] Button handling during zero-crossing events
- [ ] Temperature stability over 30+ minutes

**Hardware validation:**
- [ ] Oscilloscope: Zero-cross to triac pulse timing
- [ ] Oscilloscope: Triac pulse width = 100μs ±5μs
- [ ] Current sensor: Verify power levels match PID output
- [ ] Thermal camera: Heater element temperature distribution

## Alternative Approaches Considered

### Alternative 1: Keep delayMicroseconds() in ISR
**Why not:**
- Violates ISR best practices (no blocking)
- Current approach already showing timing issues
- Scales poorly if adding features (WiFi, logging)

**When acceptable:**
- Never. Always use hardware timers for >100μs delays in ISR.

### Alternative 2: Use Arduino `timerBegin()` API
**Why not:**
- Arduino ESP32 timer API is legacy wrapper around ESP-IDF
- Less flexible than direct ESP-IDF gptimer API
- One-shot mode harder to implement
- ESP-IDF API is more current and better documented

**When to use:**
- If portability to other ESP32 Arduino cores needed
- For simpler periodic timer use cases

### Alternative 3: Implement in FreeRTOS Task with Notifications
**Why not:**
- Task switching adds latency (hundreds of microseconds)
- Phase control needs microsecond precision
- More complex than hardware timer approach
- Higher CPU overhead

**When to use:**
- For non-timing-critical operations
- When need to perform complex processing after zero-cross
- If timer resources exhausted (unlikely)

### Alternative 4: Use RMT Peripheral for Pulse Generation
**Why not:**
- RMT designed for IR/LED protocols, not AC phase control
- Overkill for simple GPIO pulse
- More complex configuration
- Doesn't solve the phase delay timing problem

**When to use:**
- If need complex pulse patterns (unlikely for triac control)
- If all gptimer resources used (ESP32-S3 has 4 timers)

## Scalability and Future Extensions

### Adding WiFi Control
**Impact:** WiFi may briefly disable interrupts/cache

**Mitigation:**
- IRAM placement already prevents flash cache issues
- Keep WiFi operations in loop(), not ISR
- Use FreeRTOS queue for command communication

**No architecture changes needed.**

### Multiple Heating Zones
**Current:** Single timer controls one triac

**Extension path:**
1. Create array of timers: `gptimer_handle_t timers[NUM_ZONES];`
2. Each timer has its own callback
3. Shared zero-crossing ISR starts all timers
4. Each callback controls separate triac GPIO

**Scalability:** ESP32-S3 has 4 hardware timers (max 4 zones).

### Data Logging / Telemetry
**Impact:** SD card writes or WiFi transmits from loop()

**Mitigation:**
- Already using non-blocking architecture
- Loop() delays don't affect timer precision
- Can log at any rate without timing impact

**No architecture changes needed.**

### Safety Interlocks
**Requirement:** Emergency shutoff on over-temperature

**Implementation:**
```cpp
std::atomic<bool> emergency_stop{false};

void IRAM_ATTR zeroCrossISR() {
    if (emergency_stop.load(std::memory_order_acquire)) {
        return;  // Don't start timer, triac stays off
    }
    // Normal operation...
}

void loop() {
    if (currentTemperature > EMERGENCY_CUTOFF) {
        emergency_stop.store(true, std::memory_order_release);
    }
}
```

**No additional hardware resources needed.**

## Confidence Assessment

| Topic | Confidence | Notes |
|-------|-----------|-------|
| ESP-IDF gptimer API | MEDIUM | Based on training knowledge; official docs not verified |
| Arduino-ESP32 compatibility | HIGH | ESP-IDF APIs accessible in Arduino framework (verified in training) |
| Atomic operations | HIGH | Standard C++11 feature, well-understood |
| ISR best practices | HIGH | Standard embedded systems patterns |
| Timing precision | MEDIUM | Theoretical ±1μs; needs hardware validation |
| Memory placement (IRAM) | MEDIUM | ESP32 architecture from training; should verify actual IRAM usage |
| FreeRTOS interaction | MEDIUM | Based on ESP-IDF/Arduino integration knowledge |

## Sources

**Note:** Web search and official documentation access were unavailable during this research. This document is based on training knowledge of:
- ESP-IDF v5.x gptimer API
- Arduino-ESP32 framework architecture
- ESP32-S3 hardware capabilities
- Embedded systems ISR best practices

**Recommended verification:**
- [ ] Consult official ESP-IDF documentation for gptimer API: https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/peripherals/gptimer.html
- [ ] Review Arduino-ESP32 examples for ESP-IDF integration patterns
- [ ] Check ESP32-S3 TRM (Technical Reference Manual) for timer specifications
- [ ] Verify IRAM size and usage with build output
- [ ] Test actual timing precision with oscilloscope

**This research provides architecture guidance but requires validation against current official documentation before implementation.**
