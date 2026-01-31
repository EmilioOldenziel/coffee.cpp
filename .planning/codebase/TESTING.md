# Testing Patterns

**Analysis Date:** 2026-01-31

## Test Framework

**Runner:**
- PlatformIO Test Runner (embedded in PlatformIO ecosystem)
- Config: Not yet configured - see test/README
- Arduino-based testing through PlatformIO's unit test support

**Assertion Library:**
- Unity (standard with PlatformIO unit testing)
- Not yet integrated into project

**Existing Tests:**
- No tests currently implemented
- test/ directory exists with only README placeholder: `test/README`

**Run Commands:**
```bash
pio test                   # Run all tests (when configured)
pio test --verbose        # Run tests with verbose output
pio test -e m5stack-atoms3 # Run tests for specific environment
```

## Test File Organization

**Location Pattern:**
- `test/` directory reserved for unit tests
- Currently empty except README documentation
- PlatformIO convention: test files placed in test/ directory

**Naming Convention:**
- PlatformIO test files typically named: `test_*.cpp`
- When implemented, follow Arduino test conventions

**Expected Structure:**
```
test/
├── test_temperature_reading.cpp
├── test_pid_controller.cpp
├── test_power_control.cpp
└── test_display_rendering.cpp
```

## Test Framework Configuration

**PlatformIO platformio.ini:**
```
[env:m5stack-atoms3]
platform = espressif32
board = m5stack-atoms3
framework = arduino
monitor_speed = 115200
lib_deps =
    m5stack/M5Unified@^0.2.0
    m5stack/M5GFX@^0.2.0
```

**Required Configuration for Testing:**
When tests are added, the following should be configured:
- Test build environment marker: `test_build_src = yes` (if unit tests mock main)
- Test library dependencies
- Mock setup for hardware-specific components (GPIO, ADC)

## Testable Units

**Current Code Structure Analyzed for Testability:**

**Temperature Reading Function:**
- Location: `src/main.cpp` lines 71-98
- Function: `float readTemperature()`
- Inputs: Thermistor ADC reads (hardware-dependent)
- Outputs: Celsius temperature value
- Testable with mock: ADC values → temperature conversions
- Key logic: Steinhart-Hart equation implementation

**PID Controller Function:**
- Location: `src/main.cpp` lines 100-131
- Function: `float computePID(float setpoint, float measured)`
- Inputs: Setpoint temperature and measured temperature
- Outputs: Power percentage (0-100)
- Testable without mocks: Pure calculation function
- Key components: P term, I term with anti-windup, D term

**Power Control Function:**
- Location: `src/main.cpp` lines 133-146
- Function: `void setPowerLevel(float power)`
- Inputs: Power percentage (0-100)
- Outputs: Updates global phaseDelayUs variable
- Testable with refactoring: Currently updates global state

**Display History Update:**
- Location: `src/main.cpp` lines 148-152
- Function: `void updateHistory()`
- Testable with refactoring: Circular buffer logic
- Current issue: Depends on global state arrays

## Hardware Dependencies

**Current Challenges for Testing:**
- ISR handler: `zeroCrossISR()` at lines 60-69 requires interrupt mocking
- GPIO operations: `digitalWrite()`, `pinMode()` in setup
- ADC reads: `analogRead()` in readTemperature
- Display operations: M5.Lcd drawing functions throughout drawDisplay()
- Button handling: M5.BtnA in main loop

**Mocking Strategy Needed:**
```cpp
// Example mock structure (when tests implemented)
#ifdef UNIT_TEST
    #define digitalWrite(pin, level) mock_digitalWrite(pin, level)
    #define analogRead(pin) mock_analogRead_values[pin]
#endif
```

## Test Pattern Recommendations

**Unit Test Pattern (when implemented):**
```cpp
#include <unity.h>

void test_temperature_conversion() {
    // Arrange: Set up ADC mock value
    float test_adc = 1800.0;  // Mock ADC reading

    // Act: Call temperature reading logic
    // (requires refactoring into testable function)
    float temp = steinhart_equation(test_adc);

    // Assert: Verify output
    TEST_ASSERT_FLOAT_WITHIN(1.0, 25.0, temp);  // ±1C accuracy
}

void test_pid_output_bounds() {
    // Arrange
    float setpoint = 93.0;
    float measured = 80.0;

    // Act
    float output = computePID(setpoint, measured);

    // Assert: Output must be within bounds
    TEST_ASSERT_FLOAT_WITHIN(0.0, 100.0, output);
}

void test_pid_anti_windup() {
    // Arrange: Large sustained error
    float setpoint = 93.0;
    float measured = 20.0;  // Large error

    // Act: Multiple iterations should not cause unbounded integral
    for (int i = 0; i < 100; i++) {
        computePID(setpoint, measured);
    }

    // Assert: Output still constrained
    float output = computePID(setpoint, measured);
    TEST_ASSERT_FLOAT_WITHIN(0.0, 100.0, output);
}

void test_power_level_conversion() {
    // Arrange
    float power = 50.0;  // 50% power

    // Act
    setPowerLevel(power);

    // Assert: Phase delay should be between min and max
    // (would need to expose phaseDelayUs for testing)
    TEST_ASSERT_INT_WITHIN(MIN_PHASE_DELAY_US, MAX_PHASE_DELAY_US, phaseDelayUs);
}
```

## Test Data and Fixtures

**Test Data Patterns (recommended):**
- Use realistic physical ranges for espresso brewing
- Temperature range: 20°C to 120°C (MIN_TEMP to MAX_TEMP)
- Set point: 93°C (espresso brewing standard)
- PID constants: KP=15.0, KI=0.5, KD=50.0

**Fixture Examples:**
```cpp
// Temperature test values
float normal_temps[] = {25.0, 50.0, 75.0, 93.0, 110.0};
float boundary_temps[] = {20.0, 120.0};  // MIN_TEMP, MAX_TEMP
float error_temps[] = {19.9, 120.1, -10.0, 200.0};

// PID test scenarios
struct PIDTestCase {
    float setpoint;
    float measured;
    float expected_output_min;
    float expected_output_max;
};
```

## Test Coverage Goals

**Current Coverage:** 0% (no tests implemented)

**Priority Areas for Testing:**
1. PID control function (core algorithm)
   - Output bounds checking
   - Anti-windup behavior
   - Proportional/integral/derivative components

2. Temperature reading and conversion
   - Steinhart-Hart equation accuracy
   - ADC to resistance conversion
   - Sampling stability (10-sample averaging)

3. Safety checks
   - Out-of-range temperature detection
   - Power cutoff behavior

4. Power level mapping
   - Linear mapping accuracy
   - Boundary conditions (0% and 100% power)

**Test Organization:**
```
test/
├── test_pid_controller.cpp          # PID algorithm tests
├── test_temperature_sensor.cpp      # Temperature conversion tests
├── test_power_control.cpp           # Power level mapping tests
├── test_safety_system.cpp           # Safety check tests
└── fixtures/
    └── test_data.h                  # Shared test constants
```

## Refactoring for Testability

**Current Issues Blocking Tests:**
1. Global state variables (`phaseDelayUs`, `integral`, `lastError`)
   - Fix: Return values or dependency injection

2. Tightly coupled ISR (`zeroCrossISR`)
   - Fix: Separate phase-cut logic from interrupt handler

3. Hardware-dependent I/O in main functions
   - Fix: Abstract GPIO and ADC behind interface (mock-friendly)

4. Mix of calculation and state management in `computePID`
   - Fix: Separate pure calculation from state tracking

**Minimal Refactoring for Testing:**
```cpp
// Current (tightly coupled):
float computePID(float setpoint, float measured) {
    unsigned long now = millis();  // Hardware dependency
    integral += error * dt;         // Global state mutation
    ...
}

// Refactored (testable):
float computePID_calculation(
    float setpoint,
    float measured,
    float lastError,
    float integral,
    float dt,
    PIDState* state_out
) {
    // Pure calculation - fully testable
    ...
}
```

## Coverage Measurement

**When tests are implemented:**
```bash
pio test -e m5stack-atoms3 --cov  # Generate coverage report
```

**Coverage Report Location:**
- PlatformIO generates coverage under `.pio/build/` directory
- GCC coverage tools (gcov) integration available

**Target Coverage:**
- Core functions (readTemperature, computePID, setPowerLevel): 90%+
- Display functions: 50%+ (lower priority, hardware-dependent)
- Overall: 70%+ for critical path

---

*Testing analysis: 2026-01-31*
