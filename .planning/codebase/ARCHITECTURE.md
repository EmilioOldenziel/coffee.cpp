# Architecture

**Analysis Date:** 2026-01-31

## Pattern Overview

**Overall:** Monolithic Embedded Control System

**Key Characteristics:**
- Single-file Arduino sketch architecture with hardware-level control
- Real-time processing with time-critical interrupt handling
- Closed-loop temperature control using PID algorithm
- AC power phase-cut control via zero-crossing detection
- Embedded UI with live monitoring and user input

## Layers

**Hardware Abstraction Layer:**
- Purpose: Direct hardware interaction and pin management
- Location: `src/main.cpp` (lines 60-69, 231-238)
- Contains: GPIO configuration, ADC setup, interrupt handlers
- Depends on: M5Unified, Arduino framework
- Used by: All other modules

**Sensor Reading Layer:**
- Purpose: Convert raw ADC values to temperature measurements
- Location: `src/main.cpp` (lines 71-98, `readTemperature()`)
- Contains: Thermistor calibration, voltage conversion, Steinhart-Hart equation
- Depends on: Hardware abstraction
- Used by: Control layer

**Control Logic Layer:**
- Purpose: Temperature regulation using PID algorithm
- Location: `src/main.cpp` (lines 100-146, `computePID()`, `setPowerLevel()`)
- Contains: PID state machine, phase delay calculation, power mapping
- Depends on: Sensor reading layer
- Used by: Main control loop

**Power Management Layer:**
- Purpose: AC power phase-cut control via triac triggering
- Location: `src/main.cpp` (lines 59-69, `zeroCrossISR()`)
- Contains: Zero-crossing interrupt handler, phase delay timing, triac pulse generation
- Depends on: Hardware abstraction
- Used by: Control logic (indirectly via phaseDelayUs global)

**Display/UI Layer:**
- Purpose: Real-time monitoring visualization and user input
- Location: `src/main.cpp` (lines 148-222, `drawDisplay()`, `updateHistory()`)
- Contains: LCD rendering, temperature history graphing, status indicators
- Depends on: Sensor/Control layers for data
- Used by: Main loop

**System Monitoring Layer:**
- Purpose: Statistics collection and safety enforcement
- Location: `src/main.cpp` (lines 56-57, 265-269, 277-283)
- Contains: Phase counter, temperature range validation, power-off on fault
- Depends on: Sensor reading, control layers
- Used by: Main loop, display

## Data Flow

**Temperature Reading and Control Loop:**

1. `loop()` (100ms tick) → `readTemperature()`
2. Raw ADC value → voltage conversion → thermistor resistance calculation
3. Steinhart-Hart equation → temperature in Celsius
4. Temperature → `computePID(setpoint, measured)`
5. PID calculation (P, I with anti-windup, D) → power output percentage
6. Power output → `setPowerLevel(power)`
7. Percentage → linear mapping to phase delay microseconds
8. Phase delay → stored in global `phaseDelayUs`

**Power Delivery:**

1. Mains frequency triggers zero-crossing interrupt (50Hz)
2. `zeroCrossISR()` fires on rising edge
3. Delay by `phaseDelayUs` (phase-cut control)
4. Pulse `PIN_TRIAC` HIGH for 100μs to gate triac on
5. Triac conducts AC half-cycle with controlled power level

**Display Update:**

1. Temperature data flows to `tempHistory[]` circular buffer (500ms tick)
2. Display renders (200ms tick): current state + historical graph
3. User button press → temperature setpoint adjustment
4. Display color-codes feedback: green (in range), orange (±2°C), red (>5°C error)

**State Management:**

- **PID State:** `integral`, `lastError`, `lastPidTime` (persistent across loop iterations)
- **History Buffer:** `tempHistory[]`, `historyIndex`, `historyFilled` (circular buffer)
- **Statistics:** `zeroCrossCount`, `phasesPerSecond` (volatile interrupt variable)
- **Setpoints:** `setTemperature`, `currentTemperature`, `powerLevel` (global, updated each control cycle)

## Key Abstractions

**PID Controller:**
- Purpose: Closed-loop temperature regulation
- Location: `src/main.cpp` (lines 100-131, `computePID()`)
- Pattern: Classic PID with anti-windup integral clamping
- Tuning constants: KP=15.0, KI=0.5, KD=50.0

**Thermistor Temperature Sensor:**
- Purpose: Non-contact temperature measurement via NTC thermistor
- Location: `src/main.cpp` (lines 71-98)
- Pattern: Multi-sample averaging + Steinhart-Hart equation
- Thermistor: 100K NTC, B-coefficient 3950, ±0.1°C resolution target

**Phase-Cut Power Control:**
- Purpose: AC power regulation via zero-crossing detection
- Location: `src/main.cpp` (lines 59-69, 133-146)
- Pattern: Interrupt-driven, delay from zero-cross to triac pulse
- Range: 0.5ms to 9.5ms delay = ~5% to ~95% power

**Circular Temperature History Buffer:**
- Purpose: Store temperature samples for graphical trending
- Location: `src/main.cpp` (lines 51, 148-152)
- Pattern: Fixed-size array with wraparound index
- Size: 100 samples (one per 500ms = ~50 second history)

## Entry Points

**Setup:**
- Location: `src/main.cpp` (lines 224-257, `setup()`)
- Triggers: Microcontroller power-on or reset
- Responsibilities: Hardware initialization, interrupt attachment, display init, PID state init

**Main Loop:**
- Location: `src/main.cpp` (lines 259-318, `loop()`)
- Triggers: Runs continuously after setup
- Responsibilities: Time-multiplexed task scheduling (PID 100ms, history 500ms, display 200ms, stats 1000ms), user input, serial logging, safety checks

**Interrupt Handler:**
- Location: `src/main.cpp` (lines 59-69, `zeroCrossISR()`)
- Triggers: Zero-crossing detection on PIN_ZERO_CROSS (50Hz = every 10ms)
- Responsibilities: Increment zero-cross counter, phase-cut triac triggering

## Error Handling

**Strategy:** Fail-safe power cutoff on critical errors

**Patterns:**
- Temperature out-of-range (>120°C or <20°C): Immediate `setPowerLevel(0)`, log "SAFETY" message, continue monitoring
- Phase delay clamping: Constrain output to [0%, 100%] before mapping to [500μs, 9500μs]
- Integral anti-windup: Clamp integral accumulator to [-100/KI, 100/KI] to prevent windup
- Delta-time guard in PID: Skip iteration if dt <= 0 or dt > 2.0 seconds
- ADC multi-sampling: 10 consecutive reads with 100μs spacing, average for noise reduction

## Cross-Cutting Concerns

**Logging:** Serial output at 1 second intervals: temperature, setpoint, power, phase count. Debug prints on temperature change and safety events.

**Validation:** Temperature range checks [20°C, 120°C] with safety power-off. PID output constrained [0%, 100%]. Power delay constrained [500μs, 9500μs].

**Timing:** Hard real-time constraints enforced by interrupt-driven zero-cross timing. Soft real-time control loop at 10Hz (100ms). Display refresh at 5Hz (200ms). Stats update at 1Hz.

---

*Architecture analysis: 2026-01-31*
