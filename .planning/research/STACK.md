# Technology Stack: ESP-IDF Integration with Arduino/M5Unified

**Project:** ESP32-S3 PID Temperature Controller
**Research Focus:** Adding ESP-IDF APIs to existing Arduino/M5Unified project
**Researched:** 2026-01-31
**Confidence:** MEDIUM (based on established patterns, awaiting verification)

## Executive Summary

The Arduino-ESP32 framework is a wrapper around ESP-IDF that exposes simplified APIs. All ESP-IDF APIs are accessible within Arduino projects because Arduino-ESP32 compiles against the full ESP-IDF SDK. The key is including the correct headers and understanding the compatibility layer.

**Bottom line:** You can use ESP-IDF's gptimer, esp_adc_cal, and NVS APIs directly in your Arduino/M5Unified project with minimal configuration changes.

## Recommended Stack

### Core Framework (No Change)
| Technology | Version | Purpose | Why |
|------------|---------|---------|-----|
| Arduino-ESP32 | 3.x (via platform espressif32) | Core framework | Already in use, provides Arduino APIs + ESP-IDF access |
| M5Unified | 0.2.0 | Display/button/hardware abstraction | Already in use, handles M5Stack AtomS3 specifics |

**Confidence:** HIGH - These are already deployed and working.

### ESP-IDF Components to Add

#### 1. GPTimer (Hardware Timer)

| Component | Header | Purpose | Why |
|-----------|--------|---------|-----|
| gptimer | `driver/gptimer.h` | Microsecond-precision phase-cut timing | Replaces delayMicroseconds() in ISR, more accurate and non-blocking |

**Confidence:** MEDIUM - API structure is stable across ESP-IDF versions, but specific version verification needed.

**What it replaces:**
```cpp
// Current approach (BLOCKING in ISR - bad!)
void IRAM_ATTR zeroCrossISR() {
    delayMicroseconds(phaseDelayUs);  // BLOCKS interrupts
    digitalWrite(PIN_TRIAC, HIGH);
    delayMicroseconds(TRIAC_PULSE_US);
    digitalWrite(PIN_TRIAC, LOW);
}
```

**New approach:**
```cpp
// Start hardware timer on zero-cross, trigger callback at precise time
void IRAM_ATTR zeroCrossISR() {
    gptimer_set_alarm_action(timer, &alarm_config);
    gptimer_start(timer);
}
```

**Why this matters:** `delayMicroseconds()` in an ISR blocks all interrupts on that core, causing timing jitter and potentially missing zero-crossings. Hardware timers run independently and trigger callbacks at precise microsecond intervals.

#### 2. ESP ADC Calibration

| Component | Header | Purpose | Why |
|-----------|--------|---------|-----|
| esp_adc_cal (legacy) | `esp_adc_cal.h` | Two-point calibration for accurate thermistor readings | Corrects for ESP32-S3 ADC non-linearity |
| adc_cali (new API) | `esp_adc/adc_cali.h`, `esp_adc/adc_cali_scheme.h` | New calibration API (ESP-IDF 5.0+) | Preferred for new development |

**Confidence:** MEDIUM - Both APIs exist, version determines which to use.

**What it provides:**
- Corrects ADC non-linearity using factory-burned eFuse calibration values
- Two-point calibration (eFuse or curve fitting)
- Converts raw ADC reading to millivolts

**Current code weakness:**
```cpp
float voltage = adcValue * (3.3 / 4095.0);  // Assumes perfect linearity
```

**Improved with calibration:**
```cpp
uint32_t voltage_mv;
esp_adc_cal_get_voltage(adc_channel, &characteristics, &voltage_mv);
float voltage = voltage_mv / 1000.0;  // Calibrated voltage
```

**Impact:** Temperature readings could be off by several degrees without calibration, especially at extremes of ADC range.

#### 3. NVS (Non-Volatile Storage)

| Component | Header | Purpose | Why |
|-----------|--------|---------|-----|
| nvs_flash | `nvs_flash.h`, `nvs.h` | Persistent settings storage | Store PID gains, set temperature, calibration data across reboots |

**Confidence:** HIGH - NVS is a stable, well-documented ESP-IDF API.

**What it provides:**
- Key-value storage in flash
- Namespace isolation (prevent conflicts)
- Wear leveling built-in
- Type-safe get/set operations

**Use cases for this project:**
- Store `setTemperature` across reboots
- Store PID gains (KP, KI, KD) for tuning persistence
- Store ADC calibration offsets
- Store user preferences (display brightness, units, etc.)

**Basic pattern:**
```cpp
// Initialize NVS
nvs_flash_init();

// Open namespace
nvs_handle_t handle;
nvs_open("settings", NVS_READWRITE, &handle);

// Save value
nvs_set_i32(handle, "set_temp", (int32_t)(setTemperature * 10));
nvs_commit(handle);

// Load value
int32_t temp_x10;
if (nvs_get_i32(handle, "set_temp", &temp_x10) == ESP_OK) {
    setTemperature = temp_x10 / 10.0;
}

nvs_close(handle);
```

## Integration Pattern: ESP-IDF with Arduino

### How It Works

Arduino-ESP32 is a component library built on top of ESP-IDF. When you compile an Arduino sketch with PlatformIO:

1. **PlatformIO** downloads the `espressif32` platform
2. **Platform** includes both Arduino-ESP32 framework AND full ESP-IDF SDK
3. **Compilation** links against ESP-IDF libraries
4. **Your code** can include any ESP-IDF header

**Key insight:** You're not "mixing" frameworks. Arduino IS ESP-IDF with a friendly wrapper.

### PlatformIO Configuration

**Current `platformio.ini`:**
```ini
[env:m5stack-atoms3]
platform = espressif32
board = m5stack-atoms3
framework = arduino
monitor_speed = 115200
lib_deps =
    m5stack/M5Unified@^0.2.0
    m5stack/M5GFX@^0.2.0
```

**Recommended additions:**
```ini
[env:m5stack-atoms3]
platform = espressif32
board = m5stack-atoms3
framework = arduino
monitor_speed = 115200
lib_deps =
    m5stack/M5Unified@^0.2.0
    m5stack/M5GFX@^0.2.0

; Optional: Specify ESP-IDF version if needed
; platform_packages =
;     framework-arduinoespressif32 @ https://github.com/espressif/arduino-esp32.git#3.0.0

; Build flags for ESP-IDF features
build_flags =
    -DBOARD_HAS_PSRAM
    -DCORE_DEBUG_LEVEL=3
```

**Confidence:** HIGH - This is the standard PlatformIO pattern for ESP32.

**What you DON'T need:**
- Switching to `framework = espidf`
- Dual framework configuration
- Custom build scripts
- Abandoning M5Unified

### Header Inclusion Pattern

Simply include ESP-IDF headers at the top of your `.cpp` file:

```cpp
#include <M5Unified.h>

// ESP-IDF headers
#include "driver/gptimer.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "nvs_flash.h"
#include "nvs.h"

// Rest of your Arduino code
```

**Confidence:** HIGH - This is documented and widely used.

**No special configuration needed.** The headers are already in your include path via the Arduino-ESP32 framework.

## Alternatives Considered

### Alternative 1: Stick with Arduino-Only APIs

| Approach | Arduino delayMicroseconds() | Arduino Preferences library | Arduino analogRead() |
|----------|----------------------------|----------------------------|---------------------|
| **Pro** | Simpler, familiar API | Easier API than NVS | Already working |
| **Con** | Blocks interrupts, timing jitter | Less flexible than NVS | No ADC calibration, less accurate |
| **Verdict** | ❌ Not suitable for phase-cut precision | ✅ Could work, but NVS more powerful | ⚠️ Works but thermistor readings will be less accurate |

**Recommendation:** Use ESP-IDF APIs. The accuracy and performance gains are worth the slightly more complex API.

### Alternative 2: Switch to Pure ESP-IDF Framework

**Why NOT recommended:**
- Lose M5Unified library (would need to rewrite display/button code)
- Steeper learning curve
- No benefit over Arduino + ESP-IDF headers approach
- M5Unified provides valuable hardware abstraction for AtomS3

**Confidence:** HIGH - This would be overengineering.

### Alternative 3: FreeRTOS Timers Instead of GPTimer

| Feature | FreeRTOS Software Timers | ESP-IDF GPTimer (Hardware) |
|---------|-------------------------|---------------------------|
| Precision | ~1ms (limited by tick rate) | ~1μs (hardware counter) |
| Jitter | Moderate (depends on CPU load) | Minimal (hardware-driven) |
| Overhead | Runs in timer task context | Direct hardware ISR |
| Use case | General timing | Precision timing critical |

**Verdict:** Phase-cut control needs <100μs precision. FreeRTOS timers insufficient. **Use GPTimer.**

**Confidence:** HIGH - This is a fundamental timing requirement.

## Version Verification Needed

The following recommendations are based on stable ESP-IDF patterns, but specific versions should be verified:

| Component | Expected Version | Verification Needed |
|-----------|-----------------|-------------------|
| espressif32 platform | 6.x or 7.x | Check PlatformIO registry |
| ESP-IDF underlying | 5.x | Check Arduino-ESP32 version compatibility |
| gptimer API | Stable since IDF 5.0 | Verify header availability |
| adc_cali API | New in IDF 5.0 | Check if esp_adc_cal (legacy) needed instead |

**Confidence:** LOW for specific version numbers (need verification), HIGH for general approach.

### How to Verify Platform Version

```bash
pio pkg show espressif32
```

This will show:
- Platform version
- Framework version (Arduino-ESP32)
- Underlying ESP-IDF version

### Fallback if Version Mismatch

If `adc_cali.h` not found, use legacy API:
```cpp
#include "esp_adc_cal.h"  // Legacy calibration API
```

If `gptimer.h` not found (very unlikely), means ESP-IDF <5.0:
- Upgrade platform: `platform = espressif32@^7.0.0`
- Or use legacy timer APIs (not recommended)

## API Usage Patterns

### GPTimer Basic Setup

```cpp
#include "driver/gptimer.h"

gptimer_handle_t phase_timer = NULL;

// Timer callback (runs in ISR context)
static bool IRAM_ATTR timer_callback(gptimer_handle_t timer,
                                     const gptimer_alarm_event_data_t *edata,
                                     void *user_ctx) {
    // Trigger TRIAC
    digitalWrite(PIN_TRIAC, HIGH);
    // Could start another timer for pulse width, or use delayMicroseconds here since pulse is short
    return false;  // No higher priority task to wake
}

void setup() {
    // Configure timer
    gptimer_config_t timer_config = {
        .clk_src = GPTIMER_CLK_SRC_DEFAULT,
        .direction = GPTIMER_COUNT_UP,
        .resolution_hz = 1000000,  // 1MHz = 1μs resolution
    };
    gptimer_new_timer(&timer_config, &phase_timer);

    // Register callback
    gptimer_event_callbacks_t cbs = {
        .on_alarm = timer_callback,
    };
    gptimer_register_event_callbacks(phase_timer, &cbs, NULL);

    // Enable timer
    gptimer_enable(phase_timer);
}

void IRAM_ATTR zeroCrossISR() {
    // Set alarm to fire after phaseDelayUs
    gptimer_alarm_config_t alarm_config = {
        .alarm_count = phaseDelayUs,  // Microseconds
        .reload_count = 0,
        .flags.auto_reload_on_alarm = false,
    };
    gptimer_set_alarm_action(phase_timer, &alarm_config);
    gptimer_start(phase_timer);
}
```

**Confidence:** MEDIUM - Pattern is correct, but untested on this specific hardware.

### ADC Calibration Setup

```cpp
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"

adc_oneshot_unit_handle_t adc_handle;
adc_cali_handle_t cali_handle = NULL;

void setup() {
    // Configure ADC
    adc_oneshot_unit_init_cfg_t init_config = {
        .unit_id = ADC_UNIT_1,
    };
    adc_oneshot_new_unit(&init_config, &adc_handle);

    // Configure channel
    adc_oneshot_chan_cfg_t chan_config = {
        .atten = ADC_ATTEN_DB_11,
        .bitwidth = ADC_BITWIDTH_12,
    };
    adc_oneshot_config_channel(adc_handle, ADC_CHANNEL_3, &chan_config);  // GPIO4

    // Initialize calibration
    adc_cali_curve_fitting_config_t cali_config = {
        .unit_id = ADC_UNIT_1,
        .atten = ADC_ATTEN_DB_11,
        .bitwidth = ADC_BITWIDTH_12,
    };
    adc_cali_create_scheme_curve_fitting(&cali_config, &cali_handle);
}

float readTemperature() {
    int raw_value;
    adc_oneshot_read(adc_handle, ADC_CHANNEL_3, &raw_value);

    int voltage_mv;
    adc_cali_raw_to_voltage(cali_handle, raw_value, &voltage_mv);

    float voltage = voltage_mv / 1000.0;
    // ... rest of thermistor calculation
}
```

**Confidence:** MEDIUM - API structure is correct, but ADC channel mapping for GPIO4 needs verification.

### NVS Setup

```cpp
#include "nvs_flash.h"
#include "nvs.h"

void setup() {
    // Initialize NVS
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        ret = nvs_flash_init();
    }

    // Load settings
    nvs_handle_t handle;
    if (nvs_open("pid_settings", NVS_READONLY, &handle) == ESP_OK) {
        int32_t temp_x10;
        if (nvs_get_i32(handle, "set_temp", &temp_x10) == ESP_OK) {
            setTemperature = temp_x10 / 10.0;
        }
        nvs_close(handle);
    }
}

void saveSettings() {
    nvs_handle_t handle;
    nvs_open("pid_settings", NVS_READWRITE, &handle);
    nvs_set_i32(handle, "set_temp", (int32_t)(setTemperature * 10));
    nvs_commit(handle);
    nvs_close(handle);
}
```

**Confidence:** HIGH - NVS API is stable and well-tested.

## Memory and Performance Considerations

### Flash Usage

| Component | Flash Impact | Notes |
|-----------|-------------|-------|
| gptimer | ~5KB | Driver code |
| adc_cali | ~8KB | Calibration algorithms |
| nvs_flash | ~12KB | NVS implementation |
| **Total** | ~25KB | Minimal impact on ESP32-S3's 8MB flash |

**Confidence:** MEDIUM - Approximate based on typical ESP-IDF component sizes.

### RAM Usage

| Component | RAM Impact | Notes |
|-----------|-----------|-------|
| gptimer | ~200 bytes | Timer handle + config |
| adc_cali | ~300 bytes | Calibration characteristics |
| nvs_flash | ~8KB | Cache + working memory |
| **Total** | ~8.5KB | Out of 512KB available RAM |

**Confidence:** MEDIUM - NVS cache size can be configured.

### Performance Impact

- **GPTimer:** Zero impact on main loop (runs in hardware)
- **ADC calibration:** <10μs additional per reading (negligible)
- **NVS:** Only during save/load operations (not in control loop)

**Confidence:** HIGH - These are one-time setup costs or hardware-offloaded operations.

## Build Process Notes

### Expected Build Flow

1. PlatformIO resolves `platform = espressif32`
2. Downloads Arduino-ESP32 framework + ESP-IDF toolchain
3. Compiles your code with both Arduino and ESP-IDF headers available
4. Links against Arduino core + ESP-IDF component libraries
5. Flashes unified binary to ESP32-S3

**No special build steps required.**

**Confidence:** HIGH - This is standard PlatformIO behavior.

### Potential Build Warnings

You may see warnings like:
```
warning: 'esp_adc_cal_characterize' is deprecated
```

This is normal if mixing legacy and new APIs. Either:
- Use only new API (`adc_cali.h`)
- Or suppress warnings if legacy API required

**Confidence:** HIGH - Common in ESP-IDF transition periods.

## Testing Strategy

### Verification Checklist

1. **Platform version check**
   ```bash
   pio pkg show espressif32
   ```

2. **Header availability check**
   Add includes, attempt compilation, verify no "file not found" errors

3. **Runtime API check**
   ```cpp
   Serial.printf("ESP-IDF version: %s\n", esp_get_idf_version());
   ```

4. **Per-component testing**
   - GPTimer: Verify callback triggers at expected interval
   - ADC calibration: Compare raw vs calibrated voltage readings
   - NVS: Write value, reboot, verify persistence

**Confidence:** HIGH - Standard testing approach.

## Sources and Confidence Summary

### Information Sources

**PRIMARY (Confidence: MEDIUM-HIGH):**
- ESP-IDF Programming Guide structure (known stable APIs)
- PlatformIO + Arduino-ESP32 integration patterns (well-established)
- ESP32-S3 Technical Reference Manual (ADC characteristics)

**GAPS:**
- Specific version numbers not verified (need live platform check)
- Exact ADC channel mapping for M5Stack AtomS3 (need datasheet)
- Current Arduino-ESP32 framework version (need PlatformIO check)

### Confidence Assessment

| Topic | Confidence | Reason |
|-------|------------|--------|
| **General approach** | HIGH | Arduino + ESP-IDF integration is standard pattern |
| **GPTimer usage** | MEDIUM | API structure correct, version and AtomS3-specific details need verification |
| **ADC calibration** | MEDIUM | API exists, but legacy vs new API version unclear without platform check |
| **NVS usage** | HIGH | Stable API, widely used |
| **PlatformIO config** | HIGH | Standard configuration |
| **No framework switch needed** | HIGH | Arduino-ESP32 includes full ESP-IDF |

### Recommended Next Steps

1. **Verify platform version**
   ```bash
   pio pkg show espressif32
   ```

2. **Attempt compilation with includes**
   Add headers, build, note any missing header errors

3. **Check ESP-IDF version at runtime**
   ```cpp
   Serial.printf("ESP-IDF: %s\n", esp_get_idf_version());
   ```

4. **Consult M5Stack AtomS3 schematic**
   - Verify GPIO4 is ADC-capable channel
   - Confirm thermistor circuit topology
   - Check for any M5Unified conflicts with timer usage

**Confidence:** HIGH - These verification steps will resolve remaining uncertainties.

## Anti-Patterns to Avoid

### DON'T: Switch to Pure ESP-IDF Framework

**Why:** Lose M5Unified, gain nothing (Arduino already includes ESP-IDF).

### DON'T: Use Arduino Preferences Instead of NVS

**Why:** Preferences IS a wrapper around NVS. Use NVS directly for more control and better error handling.

### DON'T: Use Software Timers for Phase-Cut

**Why:** Insufficient precision. Phase-cut needs <100μs accuracy. Use hardware GPTimer.

### DON'T: Skip ADC Calibration

**Why:** ESP32-S3 ADC has significant non-linearity. Temperature readings will be inaccurate without calibration.

### DON'T: Call NVS Save Operations in Control Loop

**Why:** Flash write operations take milliseconds. Only save on user action or shutdown.

**Confidence:** HIGH - These are well-known pitfalls.

## Summary

**Stack decision:** Keep Arduino framework + M5Unified, add ESP-IDF headers for gptimer, adc_cali, and nvs_flash.

**Key insight:** You're not switching frameworks or mixing incompatible systems. Arduino-ESP32 IS ESP-IDF with training wheels. Just include the headers you need.

**Risk level:** LOW. This is a well-trodden path with good documentation and community support.

**Next milestone should:**
1. Verify platform version
2. Test compilation with ESP-IDF headers
3. Implement one API at a time (NVS first, then ADC cal, finally GPTimer)
4. Maintain current M5Unified usage throughout

**Confidence:** MEDIUM overall (HIGH on approach, MEDIUM on version-specific details).
