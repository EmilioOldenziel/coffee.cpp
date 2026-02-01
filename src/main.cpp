#include <M5Unified.h>
#include <atomic>

// Pin definitions
constexpr int PIN_ZERO_CROSS = 8;   // Zero-crossing detector input
constexpr int PIN_TRIAC = 5;        // Triac/optocoupler output
constexpr int PIN_THERMISTOR = 6;   // Thermistor ADC input

// Timing constants (50Hz mains = 10ms half cycle = 10000us)
constexpr int HALF_CYCLE_US = 10000;
constexpr int MIN_PHASE_DELAY_US = 500;   // Minimum delay after zero cross
constexpr int MAX_PHASE_DELAY_US = 9500;  // Maximum delay (near full off)
constexpr int TRIAC_PULSE_US = 100;       // Pulse width to trigger triac

// Thermistor constants
constexpr float V_REF = 3.3;              // Reference voltage
constexpr float R_SERIES = 10000.0;       // Series resistor in ohms (10K)

// NTC 3090 Lookup table: pairs of [temperature_C, resistance_ohms]
// Resistance values are DESCENDING (higher resistance = colder)
constexpr float NTC_TABLE[] = {
    0.0,354600.0, 5.0,270800.0, 10.0,208800.0, 15.0,162100.0, 20.0,126900.0,
    25.0,100000.0, 30.0,79330.0, 35.0,63320.0, 40.0,50900.0, 45.0,41130.0,
    50.0,33450.0, 55.0,27340.0, 60.0,22480.0, 65.0,18570.0, 70.0,15430.0,
    75.0,12880.0, 80.0,10800.0, 85.0,9094.0, 90.0,7690.0, 95.0,6530.0,
    100.0,5569.0, 105.0,4767.0, 110.0,4097.0, 115.0,3533.0, 120.0,3058.0,
    125.0,2655.0, 130.0,2313.0, 135.0,2020.0, 140.0,1770.0, 145.0,1556.0,
    150.0,1371.0, 155.0,1212.0, 160.0,1074.0, 165.0,954.4, 170.0,850.1,
    175.0,759.0, 180.0,679.3, 185.0,609.2, 190.0,547.6, 195.0,493.2,
    200.0,445.2
};
constexpr int NTC_TABLE_SIZE = sizeof(NTC_TABLE) / sizeof(NTC_TABLE[0]) / 2;

// PID constants (tune these for your boiler)
// High KD compensates for thermal lag - starts heating when temp is falling
// even if still above setpoint, and cuts power early when rising
constexpr float KP = 12.0;
constexpr float KI = 0.4;
constexpr float KD = 80.0;

// Temperature settings
constexpr float DEFAULT_SET_TEMP = 93.0;  // Espresso brewing temp
constexpr float MIN_TEMP = -10.0;         // Allow cold startup
constexpr float MAX_TEMP = 150.0;

// Display constants
constexpr int GRAPH_WIDTH = 100;
constexpr int GRAPH_HEIGHT = 40;
constexpr int GRAPH_X = 14;
constexpr int GRAPH_Y = 86;

// Hardware timer handle (ESP32 hardware timer 0)
hw_timer_t* phase_delay_timer = NULL;

// Global variables
std::atomic<uint32_t> zeroCrossCount{0};
uint32_t lastZeroCrossCount = 0;  // Only accessed from loop(), no atomic needed
std::atomic<uint32_t> phaseDelayUs{MAX_PHASE_DELAY_US};

// Zero-cross debounce: ignore crossings less than 8ms apart (50Hz = 10ms between crossings)
constexpr uint32_t MIN_CROSSING_INTERVAL_US = 8000;
volatile uint32_t lastCrossingTime = 0;

float setTemperature = DEFAULT_SET_TEMP;
float currentTemperature = 0.0;
float powerLevel = 0.0;  // 0.0 to 100.0%

// Temperature averaging (1 second window)
float tempSampleSum = 0.0;
int tempSampleCount = 0;

// PID state
float integral = 0.0;
float lastError = 0.0;
unsigned long lastPidTime = 0;

// Display history
float tempHistory[GRAPH_WIDTH];
float powerHistory[GRAPH_WIDTH];
int historyIndex = 0;
bool historyFilled = false;

// Stats
uint32_t phasesPerSecond = 0;
unsigned long lastStatsTime = 0;

// Timer callback fires after phase delay to trigger triac
// CRITICAL: Must be IRAM_ATTR - runs in ISR context
void IRAM_ATTR timer_callback() {
    // Fire triac pulse
    digitalWrite(PIN_TRIAC, HIGH);
    delayMicroseconds(TRIAC_PULSE_US);  // 100us pulse is acceptable
    digitalWrite(PIN_TRIAC, LOW);

    // Disable alarm to prevent auto-repeat (one-shot behavior)
    timerAlarmDisable(phase_delay_timer);
}

// Zero-crossing ISR - must complete quickly, no blocking!
void IRAM_ATTR zeroCrossISR() {
    // Debounce: ignore crossings that happen too soon after the last one
    uint32_t now = micros();
    uint32_t elapsed = now - lastCrossingTime;
    if (elapsed < MIN_CROSSING_INTERVAL_US) {
        return;  // Noise, ignore this edge
    }
    lastCrossingTime = now;

    // Increment counter (atomic)
    zeroCrossCount.fetch_add(1, std::memory_order_relaxed);

    // Read current phase delay (atomic)
    uint32_t delay = phaseDelayUs.load(std::memory_order_relaxed);

    // Only fire if power > 0 (delay < max)
    if (delay < MAX_PHASE_DELAY_US) {
        // Reset counter to 0 for accurate timing
        timerWrite(phase_delay_timer, 0);

        // Set alarm to fire after delay microseconds
        timerAlarmWrite(phase_delay_timer, delay, false);  // false = no auto-reload

        // Enable alarm - callback will fire after delay
        timerAlarmEnable(phase_delay_timer);
    }
    // ISR exits immediately (~5-10us) - no blocking!
}

// Lookup temperature from resistance using NTC table with linear interpolation
float lookupTemperature(float resistance) {
    // Handle out of range (too cold - resistance higher than table start)
    if (resistance >= NTC_TABLE[1]) {
        return NTC_TABLE[0];  // Return minimum temp (0°C)
    }
    // Handle out of range (too hot - resistance lower than table end)
    if (resistance <= NTC_TABLE[(NTC_TABLE_SIZE - 1) * 2 + 1]) {
        return NTC_TABLE[(NTC_TABLE_SIZE - 1) * 2];  // Return maximum temp
    }

    // Binary search for resistance bracket (resistance values are descending)
    int low = 0;
    int high = NTC_TABLE_SIZE - 1;

    while (low < high - 1) {
        int mid = (low + high) / 2;
        float midRes = NTC_TABLE[mid * 2 + 1];

        if (resistance > midRes) {
            high = mid;  // Resistance is higher, temp is lower
        } else {
            low = mid;   // Resistance is lower, temp is higher
        }
    }

    // Linear interpolation between the two closest points
    float r1 = NTC_TABLE[low * 2 + 1];   // Higher resistance (lower temp)
    float t1 = NTC_TABLE[low * 2];
    float r2 = NTC_TABLE[high * 2 + 1];  // Lower resistance (higher temp)
    float t2 = NTC_TABLE[high * 2];

    // Interpolate: as resistance decreases from r1 to r2, temp increases from t1 to t2
    return t1 + (t2 - t1) * (r1 - resistance) / (r1 - r2);
}

float readTemperature() {
    // Read ADC multiple times and average for stability
    const int samples = 32;
    float sum = 0;

    for (int i = 0; i < samples; i++) {
        sum += analogRead(PIN_THERMISTOR);
        delayMicroseconds(100);
    }

    float adcValue = sum / samples;

    // Convert ADC to voltage (12-bit ADC, 3.3V reference)
    float voltage = adcValue * (V_REF / 4095.0);

    // Calculate thermistor resistance from voltage divider
    // Circuit: Vcc -> R_SERIES -> ADC_PIN -> THERMISTOR -> GND
    // Formula: R_therm = R_series * V_adc / (Vcc - V_adc)
    //
    // If your circuit is: Vcc -> THERMISTOR -> ADC_PIN -> R_SERIES -> GND
    // Use instead: R_therm = R_series * (Vcc - V_adc) / V_adc

    float resistance;
    if (voltage < 0.01) {
        // Prevent division by zero - thermistor likely disconnected
        return -999.0;
    }

    // Thermistor on LOW side: Vcc -> R_SERIES -> ADC -> THERMISTOR -> GND
    resistance = R_SERIES * voltage / (V_REF - voltage);

    // Lookup temperature from resistance
    return lookupTemperature(resistance);
}

float computePID(float setpoint, float measured) {
    unsigned long now = millis();
    float dt = (now - lastPidTime) / 1000.0;  // Delta time in seconds

    if (dt <= 0 || dt > 2.0) {
        lastPidTime = now;
        return powerLevel;  // Skip this iteration
    }

    float error = setpoint - measured;

    // Proportional term
    float P = KP * error;

    // Integral term with anti-windup
    integral += error * dt;
    integral = constrain(integral, -100.0 / KI, 100.0 / KI);
    float I = KI * integral;

    // Derivative term (on measurement to avoid derivative kick)
    float derivative = (error - lastError) / dt;
    float D = KD * derivative;

    lastError = error;
    lastPidTime = now;

    // Combine and constrain output
    float output = P + I + D;
    output = constrain(output, 0.0, 100.0);

    return output;
}

void setPowerLevel(float power) {
    powerLevel = constrain(power, 0.0, 100.0);

    // Convert power percentage to phase delay
    // 0% power = maximum delay (near full cycle, triac barely on)
    // 100% power = minimum delay (triac on almost immediately after zero cross)
    if (power <= 0) {
        phaseDelayUs.store(MAX_PHASE_DELAY_US + 1, std::memory_order_relaxed);  // Effectively off
    } else {
        // Linear mapping (can be adjusted to linearize power if needed)
        phaseDelayUs.store(map((int)(power * 10), 0, 1000,
                          MAX_PHASE_DELAY_US, MIN_PHASE_DELAY_US), std::memory_order_relaxed);
    }
}

void updateHistory() {
    tempHistory[historyIndex] = currentTemperature;
    powerHistory[historyIndex] = powerLevel;
    historyIndex = (historyIndex + 1) % GRAPH_WIDTH;
    if (historyIndex == 0) historyFilled = true;
}

void drawDisplay() {
    M5.Lcd.fillScreen(BLACK);

    // Title
    M5.Lcd.setTextSize(1);
    M5.Lcd.setTextColor(CYAN);
    M5.Lcd.setCursor(4, 4);
    M5.Lcd.print("ESPRESSO PID");

    // Phase count per second
    M5.Lcd.setTextColor(WHITE);
    M5.Lcd.setCursor(4, 18);
    M5.Lcd.printf("Phase: %lu/s", phasesPerSecond);

    // Set temperature
    M5.Lcd.setTextColor(YELLOW);
    M5.Lcd.setCursor(4, 30);
    M5.Lcd.printf("Set:  %.1f C", setTemperature);

    // Measured temperature
    uint16_t tempColor = GREEN;
    if (abs(currentTemperature - setTemperature) > 5) tempColor = RED;
    else if (abs(currentTemperature - setTemperature) > 2) tempColor = ORANGE;

    M5.Lcd.setTextColor(tempColor);
    M5.Lcd.setCursor(4, 42);
    M5.Lcd.printf("Temp: %.1f C", currentTemperature);

    // Power level
    M5.Lcd.setTextColor(MAGENTA);
    M5.Lcd.setCursor(4, 54);
    M5.Lcd.printf("Power: %.0f%%", powerLevel);

    // Power bar
    int barWidth = (int)(powerLevel * 0.9);  // Max ~90 pixels
    M5.Lcd.fillRect(4, 66, barWidth, 6, MAGENTA);
    M5.Lcd.drawRect(4, 66, 90, 6, WHITE);

    // Temperature graph
    M5.Lcd.drawRect(GRAPH_X - 1, GRAPH_Y - 1, GRAPH_WIDTH + 2, GRAPH_HEIGHT + 2, WHITE);

    // Draw set temperature line
    float graphMin = setTemperature - 20;
    float graphMax = setTemperature + 20;
    int setY = GRAPH_Y + GRAPH_HEIGHT -
               (int)((setTemperature - graphMin) / (graphMax - graphMin) * GRAPH_HEIGHT);
    setY = constrain(setY, GRAPH_Y, GRAPH_Y + GRAPH_HEIGHT - 1);

    for (int x = 0; x < GRAPH_WIDTH; x += 3) {
        M5.Lcd.drawPixel(GRAPH_X + x, setY, YELLOW);
    }

    // Draw temperature history
    int count = historyFilled ? GRAPH_WIDTH : historyIndex;
    for (int i = 1; i < count; i++) {
        int idx1 = historyFilled ? (historyIndex + i - 1) % GRAPH_WIDTH : i - 1;
        int idx2 = historyFilled ? (historyIndex + i) % GRAPH_WIDTH : i;

        int y1 = GRAPH_Y + GRAPH_HEIGHT -
                 (int)((tempHistory[idx1] - graphMin) / (graphMax - graphMin) * GRAPH_HEIGHT);
        int y2 = GRAPH_Y + GRAPH_HEIGHT -
                 (int)((tempHistory[idx2] - graphMin) / (graphMax - graphMin) * GRAPH_HEIGHT);

        y1 = constrain(y1, GRAPH_Y, GRAPH_Y + GRAPH_HEIGHT - 1);
        y2 = constrain(y2, GRAPH_Y, GRAPH_Y + GRAPH_HEIGHT - 1);

        M5.Lcd.drawLine(GRAPH_X + i - 1, y1, GRAPH_X + i, y2, GREEN);
    }

    // Draw power history (0-100% scaled to graph height)
    for (int i = 1; i < count; i++) {
        int idx1 = historyFilled ? (historyIndex + i - 1) % GRAPH_WIDTH : i - 1;
        int idx2 = historyFilled ? (historyIndex + i) % GRAPH_WIDTH : i;

        int y1 = GRAPH_Y + GRAPH_HEIGHT - (int)(powerHistory[idx1] / 100.0 * GRAPH_HEIGHT);
        int y2 = GRAPH_Y + GRAPH_HEIGHT - (int)(powerHistory[idx2] / 100.0 * GRAPH_HEIGHT);

        y1 = constrain(y1, GRAPH_Y, GRAPH_Y + GRAPH_HEIGHT - 1);
        y2 = constrain(y2, GRAPH_Y, GRAPH_Y + GRAPH_HEIGHT - 1);

        M5.Lcd.drawLine(GRAPH_X + i - 1, y1, GRAPH_X + i, y2, MAGENTA);
    }
}

void setup() {
    auto cfg = M5.config();
    M5.begin(cfg);

    Serial.begin(115200);
    Serial.println("Espresso PID Controller Starting...");

    // Configure pins
    pinMode(PIN_ZERO_CROSS, INPUT_PULLUP);
    pinMode(PIN_TRIAC, OUTPUT);
    digitalWrite(PIN_TRIAC, LOW);

    // Configure ADC for thermistor
    analogReadResolution(12);
    analogSetAttenuation(ADC_11db);

    // Initialize display
    M5.Lcd.setRotation(0);
    M5.Lcd.fillScreen(BLACK);
    M5.Lcd.setTextSize(1);

    // Initialize history
    for (int i = 0; i < GRAPH_WIDTH; i++) {
        tempHistory[i] = DEFAULT_SET_TEMP;
        powerHistory[i] = 0.0;
    }

    // Configure hardware timer for phase delay
    // Timer 0, prescaler 80 (80MHz / 80 = 1MHz = 1us resolution), count up
    phase_delay_timer = timerBegin(0, 80, true);

    // Attach callback function
    timerAttachInterrupt(phase_delay_timer, &timer_callback, true);

    // Timer will be configured in one-shot mode when started from ISR
    // (alarm value set per interrupt, not continuous)

    Serial.println("Hardware timer initialized");

    // Attach zero-crossing interrupt
    attachInterrupt(digitalPinToInterrupt(PIN_ZERO_CROSS), zeroCrossISR, RISING);

    lastPidTime = millis();
    lastStatsTime = millis();

    Serial.println("Setup complete!");
}

void loop() {
    M5.update();

    unsigned long now = millis();

    // Update stats every second
    if (now - lastStatsTime >= 1000) {
        uint32_t currentCount = zeroCrossCount.load(std::memory_order_relaxed);
        phasesPerSecond = currentCount - lastZeroCrossCount;
        lastZeroCrossCount = currentCount;
        lastStatsTime = now;
    }

    // Sample temperature at 10Hz for averaging
    static unsigned long lastTempSample = 0;
    if (now - lastTempSample >= 100) {
        float sample = readTemperature();
        if (sample > MIN_TEMP && sample < MAX_TEMP) {
            tempSampleSum += sample;
            tempSampleCount++;
        }
        lastTempSample = now;
    }

    // Update averaged temperature and run PID every 1 second
    static unsigned long lastTempUpdate = 0;
    if (now - lastTempUpdate >= 1000) {
        if (tempSampleCount > 0) {
            currentTemperature = tempSampleSum / tempSampleCount;
            tempSampleSum = 0.0;
            tempSampleCount = 0;
        }

        // Safety check
        if (currentTemperature > MAX_TEMP || currentTemperature < MIN_TEMP) {
            setPowerLevel(0);  // Turn off if temp is out of range
            Serial.println("SAFETY: Temperature out of range!");
        } else {
            float pid_output = computePID(setTemperature, currentTemperature);
            setPowerLevel(pid_output);
        }

        lastTempUpdate = now;
    }

    // Update history at 2Hz
    static unsigned long lastHistoryUpdate = 0;
    if (now - lastHistoryUpdate >= 500) {
        updateHistory();
        lastHistoryUpdate = now;
    }

    // Update display at 5Hz
    static unsigned long lastDisplayUpdate = 0;
    if (now - lastDisplayUpdate >= 200) {
        drawDisplay();
        lastDisplayUpdate = now;
    }

    // Button to adjust set temperature
    if (M5.BtnA.wasPressed()) {
        setTemperature += 1.0;
        if (setTemperature > 100) setTemperature = 85.0;
        Serial.printf("Set temperature: %.1f\n", setTemperature);
    }

    // Serial output for debugging/logging
    static unsigned long lastSerialOutput = 0;
    if (now - lastSerialOutput >= 1000) {
        Serial.printf("Temp: %.1f C, Set: %.1f C, Power: %.0f%%, Phase/s: %lu\n",
                      currentTemperature, setTemperature, powerLevel, phasesPerSecond);
        lastSerialOutput = now;
    }

    delay(10);  // Small delay to prevent watchdog issues
}
