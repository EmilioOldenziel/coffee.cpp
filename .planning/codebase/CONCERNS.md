# Codebase Concerns

**Analysis Date:** 2026-01-31

## Tech Debt

**Hardcoded Configuration Values:**
- Issue: Critical operational parameters are hardcoded as constexpr values without runtime configurability
- Files: `/home/emilio/coffee/src/main.cpp` (lines 8-32)
- Impact: Cannot adjust PID tuning (KP=15.0, KI=0.5, KD=50.0), temperature limits, or timing constants without recompiling and reflashing the device. This severely limits ability to optimize performance for different boiler types or respond to field issues.
- Fix approach: Implement EEPROM/NVS persistent storage for tunable parameters with a configuration menu or serial interface to adjust at runtime. Create a config struct that can be saved/loaded.

**Division by Zero Risk in Temperature Calculation:**
- Issue: In `readTemperature()` (line 87), the formula `voltage / (3.3 - voltage)` does not validate that `voltage` never equals 3.3V, and resistance calculation assumes voltage is always less than 3.3V
- Files: `/home/emilio/coffee/src/main.cpp` (lines 83-87)
- Impact: If ADC reads maximum value (4095), voltage becomes 3.3V, causing division by zero and undefined behavior. This would hang the controller.
- Fix approach: Add bounds checking after ADC read. Clamp voltage to [0, 3.2] before division, or validate and log error if ADC reads out of expected range.

**Undefined Thermistor Circuit Configuration:**
- Issue: Comments suggest two possible thermistor configurations but only one formula is implemented
- Files: `/home/emilio/coffee/src/main.cpp` (lines 84-85 comments vs line 87)
- Impact: If actual circuit differs from assumed configuration, temperature readings will be systematically incorrect, causing PID to oscillate or fail to reach setpoint. No way to know which circuit was built.
- Fix approach: Document exact circuit schematic. Implement calibration routine that validates thermistor response and allows two-point calibration (ice bath and boiling water).

**No Watchdog or Brownout Protection:**
- Issue: Code relies on Arduino watchdog via `delay(10)` but no explicit watchdog configuration or brownout reset handler
- Files: `/home/emilio/coffee/src/main.cpp` (line 317)
- Impact: If controller hangs during ISR or long computation, TRIAC remains at previous state indefinitely, causing boiler to overheat uncontrollably. This is a safety hazard for espresso machines.
- Fix approach: Configure hardware watchdog timer explicitly. Add brownout detector. Ensure ISR never blocks; use atomic flag instead of calling delayMicroseconds in ISR.

## Known Bugs

**Potential Interrupt ISR Stack Overflow:**
- Symptoms: Random resets or strange behavior during high zero-cross frequency (mains frequency variations)
- Files: `/home/emilio/coffee/src/main.cpp` (lines 60-68, zeroCrossISR)
- Trigger: Mains frequency variations or electrical noise causing multiple ISR calls in quick succession; the ISR calls delayMicroseconds and digitalWrite which are relatively expensive operations
- Workaround: Reduce TRIAC_PULSE_US if instability occurs, or disable interrupts during critical sections

**Temperature Reading Instability During High Switching:**
- Symptoms: Temperature readings jump or spike when heater is at high power
- Files: `/home/emilio/coffee/src/main.cpp` (lines 71-98, readTemperature)
- Trigger: Phase-cut AC switching (mains frequency 50Hz at 10kHz switching) causes EMI that couples into ADC. Averaging 10 samples helps but may still see transients.
- Workaround: Increase sample count, add hardware filter (RC low-pass on thermistor input), or take readings only during zero-cross window

**PID Integral Windup Not Fully Addressed:**
- Symptoms: Slow response when recovering from large temperature errors
- Files: `/home/emilio/coffee/src/main.cpp` (lines 114-117)
- Trigger: Anti-windup clamping (line 116) prevents integral from exceeding ±100/KI, but this limit is fixed and may be suboptimal for all scenarios
- Workaround: Tune KI value or implement conditional integral reset when error sign flips

## Security Considerations

**No Authentication on Serial Interface:**
- Risk: Anyone with physical access to serial port can change setpoint, power level, or trigger unsafe states
- Files: `/home/emilio/coffee/src/main.cpp` (line 228, Serial interface for temperature adjustment)
- Current mitigation: Only local serial access; no remote vulnerability
- Recommendations: If WiFi or Bluetooth is added, implement proper authentication and rate limiting to prevent malicious temperature control

**Temperature Safety Check is Sole Protection:**
- Risk: If temperature sensor fails (stuck at high value), safety cutoff at line 277-278 is the only protection against boiler damage
- Files: `/home/emilio/coffee/src/main.cpp` (lines 277-279)
- Current mitigation: MAX_TEMP hardcoded at 120C with automatic shutdown
- Recommendations: Add redundant sensor (second thermistor) with cross-check. Implement sensor fault detection (e.g., if temp reading hasn't changed in 30 seconds, assume sensor fault). Log all safety events to persistent storage.

**No Rate Limiting on Button Input:**
- Risk: User could rapidly press button to spike setpoint uncontrollably
- Files: `/home/emilio/coffee/src/main.cpp` (lines 303-307, BtnA handler)
- Current mitigation: Increments by 1C per press, clamped at [20, 100]
- Recommendations: Ignore button presses for 500ms after last change, or implement a confirmation button hold

## Performance Bottlenecks

**Inefficient Temperature Graph Rendering:**
- Problem: Full graph redraw every 200ms (line 297-300) with pixel-by-pixel drawing
- Files: `/home/emilio/coffee/src/main.cpp` (lines 192-221, drawDisplay)
- Cause: Multiple M5.Lcd.drawPixel and M5.Lcd.drawLine calls per frame; graph line is drawn with continuous pixel plotting
- Improvement path: Use M5.Lcd.drawFastHLine for horizontal setpoint line. Cache previous graph state and only draw new point. Consider reducing update frequency to 2Hz if display refresh rate allows.

**ADC Sampling Overhead:**
- Problem: Taking 10 ADC samples with 100us delays every 100ms uses significant CPU time
- Files: `/home/emilio/coffee/src/main.cpp` (lines 72-81, readTemperature)
- Cause: Loop with delayMicroseconds(100) × 10 = 1ms spent in temperature read; with 10Hz PID update this is ~10% CPU
- Improvement path: Use hardware ADC oversampling (if available on ESP32) or implement circular buffer of continuous ADC reads instead of blocking samples

**Serial Printf Calls in Loop:**
- Problem: Serial output at 1Hz with printf formatting is blocking
- Files: `/home/emilio/coffee/src/main.cpp` (lines 310-314)
- Cause: Serial.printf at 115200 baud takes ~1ms per message
- Improvement path: Use asynchronous logging or remove serial output in production. Consider conditional compilation for debug vs release builds.

## Fragile Areas

**Global State and Volatile Variables:**
- Files: `/home/emilio/coffee/src/main.cpp` (lines 36-57)
- Why fragile: Multiple volatile and non-volatile global variables (zeroCrossCount, phaseDelayUs, currentTemperature, integral, etc.) are accessed from both ISR and main loop without synchronization. Race conditions could occur if compiler reorders memory access.
- Safe modification: Wrap ISR state in a struct and use atomics or disable interrupts during state modifications. Create getter/setter functions with proper locking.
- Test coverage: No unit tests; ISR behavior untested

**PID State Not Encapsulated:**
- Files: `/home/emilio/coffee/src/main.cpp` (lines 45-48, 100-131)
- Why fragile: PID state (integral, lastError, lastPidTime) is global and modified in computePID(). If function is called at inconsistent intervals or from multiple contexts, state becomes corrupt.
- Safe modification: Create a PID controller struct that encapsulates state. Pass state as parameter or use object methods. Add preconditions checking (e.g., assert dt > 0).
- Test coverage: No unit tests for PID behavior

**Magic Numbers Throughout:**
- Files: `/home/emilio/coffee/src/main.cpp` (lines 175-176, 188-190, 200-203, 305)
- Why fragile: Hardcoded values like "5" for temperature deviation threshold, "90" for power bar width, "100" for temperature wraparound are scattered and unclear
- Safe modification: Extract all magic numbers to named constants at top of file with documentation
- Test coverage: No tests verify these thresholds behave correctly

## Scaling Limits

**Fixed History Buffer Size:**
- Current capacity: 100-point circular buffer (GRAPH_WIDTH=100)
- Limit: At 2Hz update rate, buffer holds only 50 seconds of history. If display is larger or longer history needed, code must be recompiled.
- Scaling path: Use dynamic allocation for history buffer, make GRAPH_WIDTH configurable and stored in persistent memory. Alternatively, store history to SD card or SPIFFS for longer-term logging.

**Single Temperature Sensor:**
- Current capacity: One thermistor at PIN_4
- Limit: No redundancy; single sensor failure = no temperature feedback
- Scaling path: Add second thermistor on different ADC pin with voting logic (average if readings match, alarm if they diverge). Implement sensor fault detection.

**No Data Logging or Telemetry:**
- Current capacity: Serial output only, not persistent
- Limit: Cannot troubleshoot issues after they occur; no historical data of temperature swings or power adjustments
- Scaling path: Implement SPIFFS-based CSV logging. Add timestamp to each record. Implement circular log buffer to preserve recent history without filling storage.

## Dependencies at Risk

**PlatformIO/Arduino Framework Version Mismatch:**
- Risk: M5Unified and M5GFX libraries have specific version requirements (^0.2.0); newer versions may have breaking API changes
- Impact: Library update could break display initialization or I/O functions
- Migration plan: Pin exact versions in platformio.ini instead of caret ranges. Maintain changelog of tested library versions. Add CI test on library updates.

**Espressif ESP32 Arduino Core:**
- Risk: No explicit version pinning for Arduino core
- Impact: Core updates could change ADC behavior, ISR timing, or memory layout
- Migration plan: Explicitly specify `platform_espressif32` version in platformio.ini

## Missing Critical Features

**No Cold Start Detection:**
- Problem: Controller assumes boiler is warm on startup; setpoint applied immediately to cold boiler causing overshoot
- Blocks: Cannot use espresso machine immediately after power-on without manual temperature management
- Fix approach: Implement startup state machine that holds power at ~30% until temperature reaches 50C, then transitions to PID control

**No Brew Mode vs Idle Mode:**
- Problem: Controller maintains setpoint even when not brewing; wastes energy and shortens boiler life
- Blocks: Cannot implement energy-saving standby mode
- Fix approach: Add button combo to toggle between "Ready" (maintain temp) and "Idle" (10% power) modes

**No PID Parameter Auto-Tuning:**
- Problem: KP, KI, KD are hardcoded for generic tuning; suboptimal for specific boiler hardware
- Blocks: Cannot achieve tight temperature control without manual bench testing of each machine
- Fix approach: Implement Ziegler-Nichols relay autotune on startup (detect oscillation frequency, calculate optimal gains)

## Test Coverage Gaps

**No Unit Tests for PID Algorithm:**
- What's not tested: computePID() function behavior, integral windup handling, derivative kick avoidance
- Files: `/home/emilio/coffee/src/main.cpp` (lines 100-131)
- Risk: PID bugs (overshoot, oscillation, instability) undetected until deployed on hardware
- Priority: High - Temperature control is core function; bugs cause poor espresso quality or boiler damage

**No Tests for Temperature Reading Calibration:**
- What's not tested: Steinhart-Hart equation implementation, division by zero path, ADC averaging
- Files: `/home/emilio/coffee/src/main.cpp` (lines 71-98)
- Risk: Systematic temperature reading errors propagate to PID and cause unsafe operation
- Priority: High - Directly impacts safety

**No ISR Behavior Tests:**
- What's not tested: zeroCrossISR() function under mains frequency variations, timing accuracy, phaseDelayUs calculations
- Files: `/home/emilio/coffee/src/main.cpp` (lines 59-69, 133-146)
- Risk: Incorrect phase-cut timing causes heating element to stay on continuously or off continuously
- Priority: Critical - Safety hazard

**No Integration Tests for Display/UI:**
- What's not tested: Button state machine, display update timing, user feedback during temperature changes
- Files: `/home/emilio/coffee/src/main.cpp` (lines 154-222, 302-307)
- Risk: UI responsiveness issues, missed user input, display corruption
- Priority: Medium - Impacts usability not safety

**No Behavioral Tests for Safety Limits:**
- What's not tested: Temperature bounds enforcement, MAX_TEMP emergency shutdown, MIN_TEMP handling
- Files: `/home/emilio/coffee/src/main.cpp` (lines 277-279)
- Risk: Safety cutoff fails silently, boiler overheats
- Priority: Critical - Safety hazard

---

*Concerns audit: 2026-01-31*
