# Codebase Structure

**Analysis Date:** 2026-01-31

## Directory Layout

```
coffee/
├── src/                    # Firmware source code
│   └── main.cpp           # Single monolithic Arduino sketch
├── include/               # Custom header files (PlatformIO template, unused)
├── lib/                   # Local libraries (PlatformIO template, unused)
├── test/                  # Test directory (PlatformIO template, unused)
├── platformio.ini         # PlatformIO build and environment configuration
├── pyproject.toml         # Python project metadata (PlatformIO/toolchain)
├── hello.py               # Python utility script (legacy/placeholder)
├── uv.lock                # Python dependency lock file
└── README.md              # Project documentation
```

## Directory Purposes

**src/:**
- Purpose: Firmware implementation
- Contains: Arduino sketch (C++ with Arduino framework extensions)
- Key files: `src/main.cpp` (319 lines, monolithic application)

**include/:**
- Purpose: Custom header file storage (PlatformIO template)
- Contains: Placeholder README
- Status: Unused - all code in `src/main.cpp`

**lib/:**
- Purpose: Local library implementation (PlatformIO template)
- Contains: Placeholder README
- Status: Unused - dependencies fetched from `platformio.ini` lib_deps

**test/:**
- Purpose: Unit/integration test implementation (PlatformIO template)
- Contains: Placeholder README
- Status: Unused - embedded system, no test harness configured

**Root Configuration:**
- `platformio.ini`: Specifies board (M5Stack AtomS3), platform (espressif32/ESP32), framework (Arduino), dependencies (M5Unified, M5GFX)
- `pyproject.toml`: Python project metadata, requires Python >=3.13, depends on platformio >=6.1.18
- `uv.lock`: Dependency lock file for Python virtual environment
- `hello.py`: Simple Python script (may be legacy development artifact)

## Key File Locations

**Entry Points:**
- `src/main.cpp`: Arduino entry point (defines `setup()` and `loop()`)
  - `setup()` (lines 224-257): Hardware initialization, interrupt attachment
  - `loop()` (lines 259-318): Main control loop with time-multiplexed tasks

**Configuration:**
- `platformio.ini`: Hardware target and library dependencies
  - Board: `m5stack-atoms3` (ESP32 variant)
  - Platform: `espressif32`
  - Framework: `arduino`
  - Libraries: `m5stack/M5Unified@^0.2.0`, `m5stack/M5GFX@^0.2.0`
  - Monitor speed: 115200 baud

**Hardware Definitions:**
- `src/main.cpp` (lines 3-34): Constants for pin assignments, timing, thermistor calibration, PID gains, display geometry

**Core Logic:**
- **Temperature sensing:** `src/main.cpp` (lines 71-98, `readTemperature()`)
- **PID control:** `src/main.cpp` (lines 100-131, `computePID()`)
- **Power mapping:** `src/main.cpp` (lines 133-146, `setPowerLevel()`)
- **Zero-cross ISR:** `src/main.cpp` (lines 59-69, `zeroCrossISR()`)
- **Display rendering:** `src/main.cpp` (lines 154-222, `drawDisplay()`)
- **History buffer:** `src/main.cpp` (lines 148-152, `updateHistory()`)

**Testing:**
- Not applicable - embedded firmware without automated test harness

## Naming Conventions

**Files:**
- `main.cpp`: Arduino sketch (required name)
- `.ini`: PlatformIO configuration
- `.toml`: Python/packaging metadata

**Functions:**
- camelCase with descriptive verbs: `readTemperature()`, `computePID()`, `setPowerLevel()`, `drawDisplay()`, `updateHistory()`
- ISR suffix or `ISR` in name: `zeroCrossISR()`
- Arduino framework callbacks: `setup()`, `loop()`

**Variables:**
- Global mutable state: UPPER_SNAKE_CASE for constants (`PIN_ZERO_CROSS`, `DEFAULT_SET_TEMP`, `KP`)
- Global mutable variables: camelCase (`setTemperature`, `currentTemperature`, `powerLevel`)
- Volatile ISR variables: camelCase (`zeroCrossCount`, `lastZeroCrossCount`)
- Local variables: camelCase (`phaseDelayUs`, `adcValue`, `voltage`, `resistance`)
- Buffer arrays: camelCase (`tempHistory[]`, `historyIndex`)

**Types:**
- Built-in: `float`, `int`, `uint32_t`, `unsigned long`
- Arduino constants: `BLACK`, `CYAN`, `WHITE`, `YELLOW`, `GREEN`, `RED`, `ORANGE`, `MAGENTA`

## Where to Add New Code

**New Feature (hardware control):**
- Primary code: `src/main.cpp` (add function or inline in `loop()`)
- Hardware setup: Add to `setup()` function (lines 224-257)
- Control loop integration: Add time-multiplexed block in `loop()` (lines 259-318)

**New Sensor/Input:**
- Sensor reading function: Add after `readTemperature()` (line 98)
- Initialization: Add to `setup()` pin configuration (lines 231-238)
- Integration: Call in `loop()` at appropriate frequency

**New Display Element:**
- Render code: Add to `drawDisplay()` function (lines 154-222)
- Data source: Use existing globals or add new measurement/state variable
- Example: Temperature graph uses `tempHistory[]` buffer (lines 206-221)

**New Configuration Parameter:**
- Constant definition: Add to `#define` section (lines 1-34)
- Usage: Reference throughout code by constant name
- Example: `MIN_TEMP`, `MAX_TEMP`, `KP`, `KI`, `KD`

**Utilities/Helpers:**
- Shared calculations: Add as function in `src/main.cpp` above `setup()`
- No separate utility files (monolithic design)

## Special Directories

**`.pio/`:**
- Purpose: PlatformIO build artifacts and cache
- Generated: Yes (by PlatformIO build process)
- Committed: No (in `.gitignore`)

**`.venv/`:**
- Purpose: Python virtual environment for development tools
- Generated: Yes (by `uv` or `python -m venv`)
- Committed: No (in `.gitignore`)

**`.vscode/`:**
- Purpose: Visual Studio Code workspace configuration
- Generated: No (checked in)
- Committed: Yes (project-specific IDE settings)

**`.claude/`:**
- Purpose: Claude IDE/agent working directory
- Generated: Yes
- Committed: Likely not (internal tooling)

**`.planning/codebase/`:**
- Purpose: Architecture and codebase documentation
- Generated: Yes (by GSD mapper)
- Committed: Yes (reference documents for future work)

## Code Organization Rationale

**Single-file monolithic design:**
- Appropriate for small embedded systems (<320 lines)
- Reduced build complexity
- All global state visible in one file
- Real-time control systems favor single-address-space design

**Global state variables:**
- Necessary for ISR access (C++ embedded limitation)
- Volatile keyword ensures ISR-safe reads
- No threading, so race conditions minimal
- State reset in `setup()`, modified in `loop()` or ISR

**Time-multiplexed control loop:**
- Avoids OS/scheduler overhead
- Predictable timing for real-time requirements
- Each subsystem (PID, display, stats) runs at appropriate frequency:
  - PID control: 100ms (10Hz) - Temperature control bandwidth
  - History update: 500ms (2Hz) - Graph resolution
  - Display refresh: 200ms (5Hz) - Visual update rate
  - Stats computation: 1000ms (1Hz) - Diagnostics

---

*Structure analysis: 2026-01-31*
