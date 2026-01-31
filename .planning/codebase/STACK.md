# Technology Stack

**Analysis Date:** 2026-01-31

## Languages

**Primary:**
- C++ - Embedded firmware for M5Stack AtomS3 microcontroller
- Python 3.13+ - Development and tooling support

## Runtime

**Environment:**
- Espressif ESP32 microcontroller (M5Stack AtomS3)
- Arduino framework with M5Stack board support

**Package Manager:**
- UV (Python package manager)
- PlatformIO (Arduino/embedded project manager)
- Lockfile: `uv.lock` present, `platformio.ini` for firmware configuration

## Frameworks

**Core Embedded:**
- Arduino framework (via PlatformIO/Espressif32)
- M5Unified 0.2.0 - Unified hardware abstraction for M5Stack devices
- M5GFX 0.2.0 - Graphics library for M5Stack display

**Development/Tooling (Python):**
- PlatformIO 6.1.18 - Embedded development platform (build, upload, monitoring)
- Click 8.1.7 - CLI framework
- Bottle 0.13.4 - Lightweight web framework
- Starlette 0.46.2 - Modern async web framework
- Uvicorn 0.34.3 - ASGI server

**Serialization & Data:**
- Marshmallow 3.26.2 - Object serialization/deserialization
- aJsonRPC 1.2.0 - JSON-RPC implementation

## Key Dependencies

**Critical:**
- M5Unified 0.2.0 - Hardware abstraction, button input, display control, peripheral management
- M5GFX 0.2.0 - LCD graphics rendering for temperature display and graphs
- PlatformIO 6.1.18 - Essential for building, uploading, and monitoring the firmware

**Infrastructure:**
- Requests 2.32.5 - HTTP client (dependency of PlatformIO)
- PySerial 3.5 - Serial communication with microcontroller
- Certifi 2026.1.4 - SSL certificate verification

**Supporting:**
- Tabulate 0.9.0 - Formatted table output (CLI)
- Semantic-version 2.10.0 - Version parsing
- PyELFTools 0.32 - ELF binary file analysis (firmware)
- AnyIO 4.12.1 - Async I/O compatibility
- WSProto 1.3.2 - WebSocket protocol implementation
- Charset-normalizer 3.4.4 - Character encoding detection
- Colorama 0.4.6 - Terminal color output (Windows compatibility)

## Configuration

**Environment:**
- Python version: 3.13 (specified in `.python-version`)
- Firmware board: M5Stack AtomS3 (ESP32-S3)
- Monitor baud rate: 115200

**Build Configuration:**
- `platformio.ini` - PlatformIO project configuration
  - Platform: espressif32
  - Board: m5stack-atoms3
  - Framework: arduino

**Development:**
- VSCode settings configured for Python interpreter: `.venv/bin/python`
- `.vscode/c_cpp_properties.json` - C++ intellisense configuration
- `.vscode/settings.json` - VSCode workspace settings

## Platform Requirements

**Development:**
- Python 3.13+
- VSCode with PlatformIO extension
- USB connection for firmware upload and serial monitoring

**Production (Embedded):**
- M5Stack AtomS3 microcontroller with USB power
- 3.3V compatible hardware for:
  - Zero-crossing detector (pin 7)
  - Triac/optocoupler control (pin 5)
  - Thermistor analog input (pin 4, ADC)

## Hardware Interfaces

**Microcontroller Features:**
- 12-bit ADC for thermistor temperature sensing
- GPIO for zero-crossing interrupt detection
- GPIO for triac phase-control output
- Built-in display (LCD) for real-time UI
- Built-in button (BtnA) for setpoint adjustment

---

*Stack analysis: 2026-01-31*
