# Coding Conventions

**Analysis Date:** 2026-01-31

## Naming Patterns

**Files:**
- C++ source files use `.cpp` extension: `src/main.cpp`
- Python files use `.py` extension: `hello.py`
- Header files use `.h` extension (in include directory structure)
- No strict naming convention enforced; primary file is descriptively named `main.cpp`

**Constants:**
- Constants use UPPERCASE_SNAKE_CASE with `constexpr` keyword
- Examples: `PIN_ZERO_CROSS`, `PIN_TRIAC`, `PIN_THERMISTOR`, `HALF_CYCLE_US`, `MIN_PHASE_DELAY_US`, `MAX_PHASE_DELAY_US`, `TRIAC_PULSE_US`, `KP`, `KI`, `KD`, `DEFAULT_SET_TEMP`, `MIN_TEMP`, `MAX_TEMP`
- Pin definitions grouped at the top of file: `constexpr int PIN_ZERO_CROSS = 7;`

**Functions:**
- C++ functions use camelCase: `readTemperature()`, `computePID()`, `setPowerLevel()`, `updateHistory()`, `drawDisplay()`
- ISR (interrupt service routine) uses descriptive camelCase with ISR suffix: `zeroCrossISR()`
- Python functions use snake_case: `main()`

**Variables:**
- Global variables use camelCase: `zeroCrossCount`, `lastZeroCrossCount`, `phaseDelayUs`, `setTemperature`, `currentTemperature`, `powerLevel`
- Local variables in functions use camelCase: `sum`, `adcValue`, `voltage`, `resistance`, `steinhart`, `now`, `dt`, `error`
- Volatile globals marked with `volatile` keyword for interrupt safety: `volatile uint32_t zeroCrossCount`
- Static locals in loop functions use `static` keyword for persistence: `static unsigned long lastPidUpdate = 0;`

**Types:**
- Standard C++ types used with explicit width (`uint32_t`, `uint16_t`, `int`, `float`, `bool`)
- Type-safe constexpr declarations used for compile-time constants
- M5 library types imported directly (M5.Lcd, M5.BtnA)

## Code Style

**Formatting:**
- No explicit formatter configured (no .prettierrc or editorconfig)
- Consistent 4-space indentation observed in `src/main.cpp`
- Opening braces on same line: `void setup() {`
- Closing braces on own line
- Single-line conditions without braces: `if (historyIndex == 0) historyFilled = true;`
- Multi-line conditions use braces: Block-style if/else statements

**Linting:**
- No linting tool configured (.eslintrc* or similar not found)
- Code follows Arduino/PlatformIO conventions implicitly
- C++ compilation serves as primary validation

**Commenting Style:**
- Inline comments use `//` format
- Comments placed above or inline with code they describe
- Examples:
  - `// Zero-crossing ISR with phase-cut control`
  - `// Read ADC multiple times and average for stability`
  - `// Steinhart-Hart equation (simplified B-parameter equation)`
  - `// Convert ADC to resistance`

## Import Organization

**C++ Includes:**
- Library includes first: `#include <M5Unified.h>`
- Single include per project (M5Unified library handles all M5 hardware)

**Order (observed):**
1. External library includes: `#include <M5Unified.h>`
2. No local includes in main.cpp (single-file project)

**Path Aliases:**
- Not applicable; single-file Arduino project

## Error Handling

**Patterns:**
- Safety checks inline: `if (currentTemperature > MAX_TEMP || currentTemperature < MIN_TEMP)`
- Out-of-range detection with immediate corrective action: Turn off heater if temp invalid
- Anti-windup in PID: `integral = constrain(integral, -100.0 / KI, 100.0 / KI);`
- Value constraints using Arduino `constrain()` function: `output = constrain(output, 0.0, 100.0);`
- Delta-time validation to skip invalid updates: `if (dt <= 0 || dt > 2.0) return powerLevel;`
- Serial logging for error conditions: `Serial.println("SAFETY: Temperature out of range!")`

## Logging

**Framework:** Arduino Serial (console output)

**Patterns:**
- Serial initialized in setup(): `Serial.begin(115200);`
- Used for debugging information and status: `Serial.println("Espresso PID Controller Starting...");`
- Printf-style formatting: `Serial.printf("Temp: %.1f C, Set: %.1f C, Power: %.0f%%, Phase/s: %lu\n", ...)`
- Regular interval logging (every 1 second): `static unsigned long lastSerialOutput = 0;`

## Comments

**When to Comment:**
- Technical explanations for complex calculations: "Steinhart-Hart equation" section
- Clarification of circuit behavior: "Assuming voltage divider" in readTemperature()
- Intent of interrupt handler: "Zero-crossing ISR with phase-cut control"
- Safety considerations: "Safety check" for temperature bounds
- Tuning parameters: "adjust for your specific thermistor"

**Comment Density:**
- One comment per 10-15 lines of code on average
- Higher density in complex functions (readTemperature, computePID, drawDisplay)
- Minimal comments in simple functions (updateHistory)

## Function Design

**Size:**
- Small focused functions: 5-10 lines (e.g., `updateHistory()`)
- Medium functions: 20-30 lines (e.g., `computePID()`, `readTemperature()`)
- Larger display function: 70 lines (e.g., `drawDisplay()`)
- Main loop: 60 lines (includes timing logic and button handling)

**Parameters:**
- Minimal parameters per function (typically 0-2)
- Examples:
  - `float readTemperature()` - no parameters
  - `float computePID(float setpoint, float measured)` - 2 parameters
  - `void setPowerLevel(float power)` - 1 parameter
  - Global state accessed directly rather than passed as parameters

**Return Values:**
- Typed return values (float, void)
- Functions that compute values return computed result (computePID, readTemperature)
- Functions that modify state return void (setPowerLevel, updateHistory, drawDisplay)
- ISR returns void

## Module Design

**Organization:**
- Single-file architecture in `src/main.cpp`
- Constants grouped at top
- Global variables declared after constants
- Helper functions before main() entry point
- setup() and loop() follow helper functions

**Separation of Concerns:**
- Temperature reading: `readTemperature()`
- Control algorithm: `computePID()`
- Actuator control: `setPowerLevel()`
- Display rendering: `drawDisplay()`
- State tracking: `updateHistory()`
- Interrupt handling: `zeroCrossISR()`

**Globals vs Locals:**
- Temperature and power state stored globally (needed by ISR and multiple functions)
- Display history stored globally (circular buffer accessed across updates)
- PID state stored globally (integral and error tracking)
- Timing variables use static locals in loop for persistence (scope isolation)
- Temporary calculations use local variables

---

*Convention analysis: 2026-01-31*
