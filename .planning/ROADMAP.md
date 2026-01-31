# Roadmap: Espresso PID Controller

## Overview

This roadmap delivers a safe, precise PID temperature controller for espresso machines on M5Stack AtomS3 hardware. The project fixes critical timing issues in the existing prototype (blocking ISR causing 10% phase count error), adds safety features (watchdog, sensor fault detection), and implements proper temperature measurement and PID control. Phases 1-5 deliver the core MVP with safety guarantees; Phases 6-7 add user configuration persistence and menu interface.

## Milestones

- **v1.0 MVP** - Phases 1-5 (core functionality + safety)
- **v1.1 Polish** - Phases 6-7 (UX features)

## Phases

- [ ] **Phase 1: Hardware Timer Phase-Cut** - Replace blocking ISR delays with gptimer for precise timing
- [ ] **Phase 2: Temperature Accuracy** - NTC lookup table integration with sensor fault detection
- [ ] **Phase 3: Safety Implementation** - Hardware watchdog and fail-safe fault handling
- [ ] **Phase 4: Power Control** - Linearize power output for accurate PID control
- [ ] **Phase 5: PID Tuning** - Tune PID parameters with proper anti-windup
- [ ] **Phase 6: Settings Persistence** - NVS storage for settings across power cycles
- [ ] **Phase 7: Configuration Interface** - Button-driven menu for runtime configuration

## Phase Details

### Phase 1: Hardware Timer Phase-Cut

**Goal**: Achieve deterministic phase-cut timing with zero blocking in ISR context
**Depends on**: Nothing (foundation)
**Research flag**: gptimer API details may need verification against current ESP-IDF version

**Requirements**:
- TIMING-01: Hardware timer phase-cut using ESP-IDF gptimer
- TIMING-02: Deterministic phase count (~100/s for 50Hz, ~120/s for 60Hz)
- TIMING-03: No blocking calls in ISR

**Success Criteria** (what must be TRUE):
1. Zero-crossing ISR completes in under 10us (no blocking delays)
2. Phase count reads 100/s +/-1 on 50Hz mains (or 120/s +/-1 on 60Hz)
3. Triac pulse fires at precise microsecond delay after zero-cross via hardware timer
4. Serial debug shows consistent phase timing without jitter

**Plans:** 2 plans
- [ ] 01-01-PLAN.md — Set up gptimer infrastructure and convert to atomic variables
- [ ] 01-02-PLAN.md — Replace blocking ISR with hardware timer, verify timing

---

### Phase 2: Temperature Accuracy

**Goal**: Achieve accurate temperature readings with comprehensive sensor fault detection
**Depends on**: Phase 1 (stable timing foundation)
**Research flag**: ADC channel mapping for GPIO4 on M5Stack AtomS3 needs hardware verification

**Requirements**:
- TEMP-01: NTC 3090 lookup table for thermistor conversion
- TEMP-02: Configurable pulldown resistor value (measured resistance)
- TEMP-03: ESP-IDF ADC calibration for accurate voltage readings

**Success Criteria** (what must be TRUE):
1. Temperature reading accurate to +/-1C at known reference points (ice water, boiling water)
2. Disconnected thermistor detected and flagged within 1 second
3. Shorted thermistor detected and flagged within 1 second
4. Stuck reading (sensor failure) detected within 5 seconds
5. ADC readings use ESP-IDF calibration for consistent accuracy

**Plans**: TBD

---

### Phase 3: Safety Implementation

**Goal**: Ensure fail-safe operation under all fault conditions including controller hangs
**Depends on**: Phase 2 (sensor fault detection provides input to safety decisions)

**Requirements**:
- SAFETY-01: Hardware watchdog timer (auto-reset if controller hangs)
- SAFETY-02: Temperature hard limits (cutoff at configurable max, default 120C)
- SAFETY-03: Sensor fault detection triggers safe state
- SAFETY-04: Safe default state (heater OFF) on any fault condition

**Success Criteria** (what must be TRUE):
1. Controller resets automatically if main loop hangs for more than 2 seconds
2. Heater cuts off immediately when temperature exceeds configured maximum
3. Heater cuts off immediately on sensor fault (disconnected, shorted, stuck)
4. After reset or fault, heater stays OFF until explicitly re-enabled
5. Display shows clear fault indication requiring manual acknowledgment

**Plans**: TBD

---

### Phase 4: Power Control

**Goal**: Linearize power output so PID percentage maps accurately to actual heating power
**Depends on**: Phase 3 (safety must be in place before optimizing control)

**Requirements**:
- POWER-01: Power linearization function (inputToPower) for accurate power output
- POWER-02: Linear 0-100% power maps to actual heating power

**Success Criteria** (what must be TRUE):
1. 50% power setting delivers approximately 50% of full heating power (measured with watt meter)
2. Power curve is monotonic (higher setting = more power across entire range)
3. Phase delay correctly calculated from power percentage using linearization curve
4. Display shows actual power percentage being applied

**Plans**: TBD

---

### Phase 5: PID Tuning

**Goal**: Achieve stable temperature control with proper anti-windup handling
**Depends on**: Phase 4 (linear power required for meaningful PID tuning)

**Requirements**:
- PID-01: Fresh PID parameter tuning from scratch
- PID-02: Anti-windup on integral term

**Success Criteria** (what must be TRUE):
1. Temperature reaches setpoint within 5 minutes from cold start without overshoot exceeding 3C
2. Temperature maintains setpoint within +/-1C during steady state operation
3. Setpoint change settles within 2 minutes without sustained oscillation
4. Integral term does not wind up during cold start (anti-windup active)
5. Serial debug outputs current Kp, Ki, Kd values and PID term contributions

**Plans**: TBD

---

### Phase 6: Settings Persistence

**Goal**: Store user settings in non-volatile storage that survives power cycles
**Depends on**: Phase 5 (PID tuning complete provides values worth persisting)

**Requirements**:
- CONFIG-01: Settings persist across power cycles (NVS storage)

**Success Criteria** (what must be TRUE):
1. Setpoint temperature persists across power cycles
2. PID parameters (Kp, Ki, Kd) persist across power cycles
3. Pulldown resistor value persists across power cycles
4. Maximum temperature limit persists across power cycles
5. Corrupt or missing NVS data falls back to safe defaults

**Plans**: TBD

---

### Phase 7: Configuration Interface

**Goal**: Enable runtime configuration of all adjustable parameters via button-driven menu
**Depends on**: Phase 6 (NVS infrastructure required for saving menu changes)

**Requirements**:
- UI-01: Button-driven settings menu on display
- UI-02: Configurable: setpoint, pulldown resistor, PID gains, max temperature

**Success Criteria** (what must be TRUE):
1. User can enter configuration menu via button press (long press or combo)
2. User can navigate between settings using button input
3. User can adjust setpoint temperature in 1C increments
4. User can adjust PID parameters (Kp, Ki, Kd) individually
5. Menu times out to main display after 30 seconds of inactivity
6. Changes take effect immediately and are saved to NVS

**Plans**: TBD

---

## Requirement Coverage

| Requirement | Description | Phase |
|-------------|-------------|-------|
| TIMING-01 | Hardware timer phase-cut using ESP-IDF gptimer | Phase 1 |
| TIMING-02 | Deterministic phase count (~100/s for 50Hz) | Phase 1 |
| TIMING-03 | No blocking calls in ISR | Phase 1 |
| TEMP-01 | NTC 3090 lookup table for thermistor | Phase 2 |
| TEMP-02 | Configurable pulldown resistor value | Phase 2 |
| TEMP-03 | ESP-IDF ADC calibration | Phase 2 |
| SAFETY-01 | Hardware watchdog timer | Phase 3 |
| SAFETY-02 | Temperature hard limits | Phase 3 |
| SAFETY-03 | Sensor fault detection triggers safe state | Phase 3 |
| SAFETY-04 | Safe default state on fault | Phase 3 |
| POWER-01 | Power linearization function | Phase 4 |
| POWER-02 | Linear 0-100% power mapping | Phase 4 |
| PID-01 | Fresh PID parameter tuning | Phase 5 |
| PID-02 | Anti-windup on integral term | Phase 5 |
| CONFIG-01 | Settings persistence (NVS) | Phase 6 |
| UI-01 | Button-driven settings menu | Phase 7 |
| UI-02 | Configurable parameters via menu | Phase 7 |

**Coverage**: 17/17 requirements mapped

## Progress

| Phase | Plans Complete | Status | Completed |
|-------|----------------|--------|-----------|
| 1. Hardware Timer Phase-Cut | 0/2 | Planned | - |
| 2. Temperature Accuracy | 0/TBD | Not started | - |
| 3. Safety Implementation | 0/TBD | Not started | - |
| 4. Power Control | 0/TBD | Not started | - |
| 5. PID Tuning | 0/TBD | Not started | - |
| 6. Settings Persistence | 0/TBD | Not started | - |
| 7. Configuration Interface | 0/TBD | Not started | - |

---
*Created: 2026-01-31*
*Depth: Standard (7 phases)*
