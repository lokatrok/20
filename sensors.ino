// Sensor variables
unsigned long lastFlowRead = 0;
bool timeSettingMode = false;
int timeSettingStep = 0; // 0=waiting, 1=setting hour, 2=setting minute
int tempHour = 0;
int tempMinute = 0;

// Setup sensors
void setupSensors() {
  // Setup sensor pins
  pinMode(FLOAT_SENSOR_PIN, INPUT_PULLUP);
  pinMode(FLOW_SENSOR_PIN, INPUT_PULLUP);
  pinMode(TDS_SENSOR_PIN, INPUT);
  
  // Setup actuators
  pinMode(VALVE_DRAIN_PIN, OUTPUT);
  pinMode(VALVE_INLET_PIN, OUTPUT);
  pinMode(COMPRESSOR_PIN, OUTPUT);
  pinMode(PUMP_UV_PIN, OUTPUT);
  
  // Setup flow sensor interrupt
  attachInterrupt(digitalPinToInterrupt(FLOW_SENSOR_PIN), flowISR, RISING);
  
  // Setup temperature sensor with special function
  setupTemperatureSensor();
  
  // Set all outputs to LOW
  digitalWrite(VALVE_DRAIN_PIN, LOW);
  digitalWrite(VALVE_INLET_PIN, LOW);
  digitalWrite(COMPRESSOR_PIN, LOW);
  digitalWrite(PUMP_UV_PIN, LOW);
}

// Interrupt service routine for flow sensor
void IRAM_ATTR flowISR() {
  pulseCount++;
}

// Handle time setting via Serial Monitor
void handleTimeSetting() {
  if (Serial.available()) {
    String input = Serial.readString();
    input.trim();
    
    if (input.equalsIgnoreCase("SETTIME")) {
      timeSettingMode = true;
      timeSettingStep = 1;
      Serial.println(">> TIME SETTING MODE ACTIVATED");
      Serial.println(">> Enter hour (0-23):");
      return;
    }
    
    if (timeSettingMode) {
      int value = input.toInt();
      
      switch (timeSettingStep) {
        case 1: // Setting hour
          if (value >= 0 && value <= 23) {
            tempHour = value;
            timeSettingStep = 2;
            Serial.println(">> Hour set to: " + String(tempHour));
            Serial.println(">> Enter minute (0-59):");
          } else {
            Serial.println(">> Invalid hour! Enter hour (0-23):");
          }
          break;
          
        case 2: // Setting minute
          if (value >= 0 && value <= 59) {
            tempMinute = value;
            timeSettingStep = 3;
            Serial.println(">> Minute set to: " + String(tempMinute));
            Serial.println(">> Confirm time " + String(tempHour) + ":" + 
                         (tempMinute < 10 ? "0" : "") + String(tempMinute) + "? (Y/N)");
          } else {
            Serial.println(">> Invalid minute! Enter minute (0-59):");
          }
          break;
          
        case 3: // Confirmation
          if (input.equalsIgnoreCase("Y") || input.equalsIgnoreCase("YES")) {
            // Set RTC time
            DateTime now = rtc.now();
            rtc.adjust(DateTime(now.year(), now.month(), now.day(), 
                              tempHour, tempMinute, 0));
            Serial.println(">> Time successfully set to: " + 
                          String(tempHour) + ":" + 
                          (tempMinute < 10 ? "0" : "") + String(tempMinute));
            timeSettingMode = false;
            timeSettingStep = 0;
          } else if (input.equalsIgnoreCase("N") || input.equalsIgnoreCase("NO")) {
            Serial.println(">> Time setting cancelled");
            timeSettingMode = false;
            timeSettingStep = 0;
          } else {
            Serial.println(">> Please enter Y/YES or N/NO");
          }
          break;
      }
    }
  }
}

// Read sensors
void readSensors() {
  // Handle time setting
  handleTimeSetting();
  
  // Read temperature with special function
  sensors.requestTemperatures();
  currentTemp = sensors.getTempCByIndex(0);
  
  // Check for DS18B20 specific errors
  if (currentTemp == -127.00) {
    Serial.println(">> ERROR: DS18B20 temperature sensor not connected!");
    currentTemp = 25.0; // Use default value
  } else if (currentTemp == 85.00) {
    Serial.println(">> ERROR: DS18B20 temperature sensor error!");
    currentTemp = 25.0; // Use default value
  } else {
    if (debug) {
      Serial.print(">> Temperature read: ");
      Serial.print(currentTemp);
      Serial.println("°C");
    }
  }
  
  // Read flow rate every 1 second
  if (millis() - lastFlowRead >= 1000) {
    // Flow rate is calculated in interrupt
    lastFlowRead = millis();
  }
  
  // Read TDS
  int raw = analogRead(TDS_SENSOR_PIN);
  float voltage = raw * (3.3 / 4095.0);
  
  // Validate voltage
  if (voltage < 0 || voltage > 3.3) {
    if (debug) Serial.println(">> WARNING: TDS voltage out of range!");
    voltage = 0.5; // Use default value if invalid
  }
  
  float ec = (133.42 * voltage * voltage * voltage
             - 255.86 * voltage * voltage
             + 857.39 * voltage);
  
  // Validate EC
  if (ec < 0) {
    ec = 0;
  }
  
  tdsValue = ec * 0.5;
  
  // Update Nextion display
  updateNextionDisplay();
  
  // Debug sensors
  if (debug) {
    Serial.print(">> Sensor - Temp: ");
    Serial.print(currentTemp);
    Serial.print("°C | TDS: ");
    Serial.print(tdsValue);
    Serial.print(" | Flow: ");
    Serial.println(pulseCount / 7.5);
  }
  
  // Debug specific float sensor
  debugFloatSensor();
  
  // Time setting mode info
  if (timeSettingMode) {
    static unsigned long lastPrompt = 0;
    if (millis() - lastPrompt >= 5000) { // Reminder every 5 seconds
      switch (timeSettingStep) {
        case 1:
          Serial.println(">> TIME SETTING: Enter hour (0-23)");
          break;
        case 2:
          Serial.println(">> TIME SETTING: Enter minute (0-59)");
          break;
        case 3:
          Serial.println(">> TIME SETTING: Confirm time? (Y/N)");
          break;
      }
      lastPrompt = millis();
    }
  }
}

// Debug float sensor
void debugFloatSensor() {
  bool floatState = readFloatSensor(); // Ganti dengan fungsi baru
  
  if (debug) {
    Serial.print(">> Float Sensor: ");
    Serial.println(floatState ? "HIGH (Low Water)" : "LOW (High Water)");
  }
  
  // Detect if sensor hasn't changed for a long time
  static bool lastFloatState = LOW;
  static unsigned long lastFloatChange = 0;
  
  if (floatState != lastFloatState) {
    lastFloatState = floatState;
    lastFloatChange = millis();
    Serial.print(">> Float sensor changed to: ");
    Serial.println(floatState ? "HIGH" : "LOW");
  } else if (millis() - lastFloatChange > 30000 && debug) {
    Serial.println(">> WARNING: Float sensor unchanged for 30 seconds!");
  }
}

// Setup temperature sensor
void setupTemperatureSensor() {
  sensors.begin();
  
  // Check if sensor is detected
  if (!sensors.getAddress(tempDeviceAddress, 0)) {
    Serial.println(">> ERROR: Cannot find DS18B20 temperature sensor address!");
  } else {
    Serial.print(">> DS18B20 sensor detected at address: ");
    for (uint8_t i = 0; i < 8; i++) {
      if (tempDeviceAddress[i] < 16) Serial.print("0");
      Serial.print(tempDeviceAddress[i], HEX);
    }
    Serial.println();
    
    // Set sensor resolution to 12-bit for maximum accuracy
    sensors.setResolution(tempDeviceAddress, 12);
    
    // Read initial temperature for testing
    sensors.requestTemperatures();
    float testTemp = sensors.getTempCByIndex(0);
    Serial.print(">> Initial temperature: ");
    Serial.print(testTemp);
    Serial.println("°C");
  }
}

// Test sensors
void testSensors() {
  Serial.println("=== TESTING SENSORS ===");
  
  // Test float sensor
  bool floatState = readFloatSensor(); // Ganti dengan fungsi baru
  Serial.print("Float Sensor: ");
  Serial.println(floatState ? "HIGH (Low Water)" : "LOW (High Water)");
  
  // Test temperature sensor
  sensors.requestTemperatures();
  float temp = sensors.getTempCByIndex(0);
  Serial.print("Temperature Sensor: ");
  if (temp == -127.00) {
    Serial.println("NOT CONNECTED");
  } else if (temp == 85.00) {
    Serial.println("ERROR");
  } else {
    Serial.print(temp);
    Serial.println("°C");
  }
  
  // Test TDS sensor
  int tdsRaw = analogRead(TDS_SENSOR_PIN);
  float tdsVoltage = tdsRaw * (3.3 / 4095.0);
  Serial.print("TDS Sensor: ");
  Serial.print(tdsRaw);
  Serial.print(" (");
  Serial.print(tdsVoltage);
  Serial.println("V)");
  
  Serial.println("=====================");
}