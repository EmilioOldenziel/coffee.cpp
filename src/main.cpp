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

// Thermistor constants (adjust for your specific thermistor)
constexpr float THERMISTOR_NOMINAL = 100000.0;  // 100K NTC
constexpr float TEMP_NOMINAL = 25.0;
constexpr float B_COEFFICIENT = 3950.0;
constexpr float SERIES_RESISTOR = 100000.0;     // Series resistor value

// PID constants (tune these for your boiler)
constexpr float KP = 15.0;
constexpr float KI = 0.5;
constexpr float KD = 50.0;

// Temperature settings
constexpr float DEFAULT_SET_TEMP = 93.0;  // Espresso brewing temp
constexpr float MIN_TEMP = 20.0;
constexpr float MAX_TEMP = 120.0;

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

float setTemperature = DEFAULT_SET_TEMP;
float currentTemperature = 0.0;
float powerLevel = 0.0;  // 0.0 to 100.0%

// PID state
float integral = 0.0;
float lastError = 0.0;
unsigned long lastPidTime = 0;

// Display history
float tempHistory[GRAPH_WIDTH];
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

float readTemperature() {
    // Read ADC multiple times and average for stability
    const int samples = 10;
    float sum = 0;

    for (int i = 0; i < samples; i++) {
        sum += analogRead(PIN_THERMISTOR);
        delayMicroseconds(100);
    }

    float adcValue = sum / samples;

    // Convert ADC to resistance
    // Assuming voltage divider: Vcc -> Thermistor -> ADC -> Series Resistor -> GND
    // Or adjust formula based on your circuit
    float voltage = adcValue * (3.3 / 4095.0);
    float resistance = SERIES_RESISTOR * voltage / (3.3 - voltage);

    // Steinhart-Hart equation (simplified B-parameter equation)
    float steinhart = resistance / THERMISTOR_NOMINAL;
    steinhart = log(steinhart);
    steinhart /= B_COEFFICIENT;
    steinhart += 1.0 / (TEMP_NOMINAL + 273.15);
    steinhart = 1.0 / steinhart;
    steinhart -= 273.15;  // Convert to Celsius

    return steinhart;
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

    // Read temperature and run PID at 10Hz
    static unsigned long lastPidUpdate = 0;
    if (now - lastPidUpdate >= 100) {
        currentTemperature = readTemperature();

        // Safety check
        if (currentTemperature > MAX_TEMP || currentTemperature < MIN_TEMP) {
            setPowerLevel(0);  // Turn off if temp is out of range
            Serial.println("SAFETY: Temperature out of range!");
        } else {
            float pid_output = computePID(setTemperature, currentTemperature);
            setPowerLevel(pid_output);
        }

        lastPidUpdate = now;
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
