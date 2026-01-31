# External Integrations

**Analysis Date:** 2026-01-31

## APIs & External Services

**Not Detected**
- No external API integrations currently implemented
- System operates as standalone embedded device

## Data Storage

**Databases:**
- Not used - Application is firmware-only, no persistent database

**File Storage:**
- Local filesystem only - Not applicable for embedded system
- All configuration stored in firmware constants

**Caching:**
- None - No caching layer

## Authentication & Identity

**Not Implemented**
- Embedded device with no network connectivity
- No authentication required

## Serial Communication

**Hardware Serial:**
- Serial port: 115200 baud
- Purpose: Debug logging and firmware monitoring via USB-UART
- Connection: M5Stack AtomS3 USB port
- Data flow: One-way logging (device → host)

**Protocol:**
```
Example output:
"Espresso PID Controller Starting..."
"Setup complete!"
"Temp: 93.2 C, Set: 93.0 C, Power: 45%, Phase/s: 100"
```

## Monitoring & Observability

**Error Tracking:**
- None - Embedded device without network

**Logs:**
- Serial output at 115200 baud
- Debug messages output via `Serial.printf()` in `src/main.cpp`
- Statistics logged every 1 second (phase counts, temperature, setpoint, power level)

**On-Device Display:**
- Real-time LCD display on M5Stack AtomS3
- Shows temperature graph, power level bar, setpoint, measured temperature
- Updates at 5Hz

## Firmware Upload & Deployment

**Method:**
- PlatformIO CLI via USB
- Command: `platformio run --target upload`
- Board: m5stack-atoms3
- Platform: espressif32

**Monitoring:**
- Serial monitor: `platformio device monitor --baud 115200`

## Hardware Integrations

**Temperature Sensing:**
- Thermistor (NTC 100K) connected to ADC pin 4
- Voltage divider circuit with 100K series resistor
- Temperature calculation: Steinhart-Hart equation
- ADC resolution: 12-bit (0-4095)
- Sampling: 10x averaging per reading

**Power Control:**
- Zero-crossing detector input on pin 7 (active high)
- Phase-cut control via TRIAC pulse on pin 5
- Triggering: 100µs pulse after adjustable phase delay
- AC mains frequency: 50Hz (half-cycle = 10ms)
- Phase delay range: 500µs (full power) to 9500µs (nearly off)

**User Input:**
- Button A (M5Stack hardware) for temperature setpoint adjustment
- Increment: +1°C per press
- Range: 20°C to 120°C (wraps to 85°C after 100°C)

**Display Output:**
- M5Stack AtomS3 built-in LCD
- Resolution: Not specified (varies by AtomS3 revision)
- Color mode: RGB565 (16-bit color)
- Rotation: 0 (default orientation)

## Control System

**PID Loop:**
- Closed-loop temperature control
- Setpoint: 93°C (default, adjustable 20-120°C)
- Update rate: 10Hz (100ms intervals)
- Constants:
  - Kp = 15.0 (proportional gain)
  - Ki = 0.5 (integral gain with anti-windup)
  - Kd = 50.0 (derivative gain on measurement)

**Safety Limits:**
- Temperature valid range: 20°C to 120°C
- Power cuts to zero if outside range
- Maximum setpoint: 120°C

## Environmental Variables

**Not Applicable**
- Embedded firmware with no external configuration
- All parameters hardcoded in `src/main.cpp`

## Timing & Synchronization

**Interrupt-Driven:**
- Zero-crossing ISR (pin 7 rising edge)
- Phase-cut delay applied synchronously with AC mains
- Timing critical sections: `IRAM_ATTR` for zero-cross ISR

**Polling Loops (10ms main loop):**
- PID temperature control: 10Hz
- Display update: 5Hz
- Temperature history: 2Hz
- Serial logging: 1Hz
- Button input: checked every 10ms

---

*Integration audit: 2026-01-31*
