// Constants for auto mode
const int PRE_FILL_MINUTES = 180;  // 3 hours
const float TEMP_HYSTERESIS = 1.0; // 1 degree

// Setup RTC
void setupRTC() {
  Wire.begin(RTC_SDA_PIN, RTC_SCL_PIN);
  
  if (!rtc.begin()) {
    Serial.println("Couldn't find RTC");
    while (1);
  }
  
  if (rtc.lostPower()) {
    Serial.println("RTC lost power, setting to compile time");
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  }
  
  if (debug) {
    Serial.println(">> RTC initialized");
  }
}

// Read auto settings from Nextion
void readAutoSettings() {
  // Don't read from Nextion if receiving parameters
  if (receivingAutoParams) return;
  
  // Read time components one by one using "get" command
  autoHour1 = bacaKomponenWaktu("nHourAuto1", 0, 2); // First digit hour (0-2)
  autoHour2 = bacaKomponenWaktu("nHourAuto2", 0, 9); // Second digit hour (0-9)
  autoMin1 = bacaKomponenWaktu("nMinAuto1", 0, 5);   // First digit minute (0-5)
  autoMin2 = bacaKomponenWaktu("nMinAuto2", 0, 9);   // Second digit minute (0-9)
  
  // Combine into HH:MM format
  int jam = autoHour1 * 10 + autoHour2;
  int menit = autoMin1 * 10 + autoMin2;
  
  // Validate combined time
  if (jam > 23 || menit > 59) {
    if (debug) {
      Serial.print(">> Invalid time: ");
      Serial.print(jam);
      Serial.print(":");
      Serial.println(menit);
      Serial.println(", using default 01:00");
    }
    // Set to default
    autoHour1 = 0;
    autoHour2 = 1;
    autoMin1 = 0;
    autoMin2 = 0;
    jam = 1;
    menit = 0;
  }
  
  if (debug) {
    Serial.print(">> Auto Settings - Time: ");
    if (jam < 10) Serial.print("0");
    Serial.print(jam);
    Serial.print(":");
    if (menit < 10) Serial.print("0");
    Serial.print(menit);
    Serial.print(" | Temp: ");
    Serial.print(autoTempTarget);
    Serial.print("°C | Change every: ");
    Serial.print(autoChangeDay);
    Serial.println(" days");
  }
}

// Helper function to detect if target is today or tomorrow
bool isTargetToday(int currentMinutes, int targetMinutes) {
  // Target can still be achieved today if current time hasn't passed target
  return (currentMinutes < targetMinutes);
}

// Helper function to detect if pre-fill is today or tomorrow
bool isPreFillToday(int currentMinutes, int targetMinutes) {
  int preFillMinutes = targetMinutes - PRE_FILL_MINUTES;
  if (preFillMinutes < 0) {
    // Pre-fill cross midnight, check if still possible today
    return false; // Pre-fill tomorrow
  }
  // Pre-fill today if time still allows
  return (currentMinutes < targetMinutes);
}

// Helper function to check if pre-fill already executed today
bool preFillExecutedToday(DateTime now) {
  return (preFillExecuted && 
          lastPreFillDate.day() == now.day() &&
          lastPreFillDate.month() == now.month() &&
          lastPreFillDate.year() == now.year());
}

// Process auto system
void processAutoSystem() {
  unsigned long now = millis();
  
  // Check schedule every minute
  if (now - lastAutoCheck >= autoCheckInterval) {
    checkAutoSchedule();
    lastAutoCheck = now;
  }
  
  // IMPORTANT: Only process filling/draining if in auto mode
  if (autoMode) {
    // Process filling if scheduled
    if (fillingActive) {
      processFilling();
    } 
    
    // Process draining if scheduled
    if (drainingActive) {
      processDraining();
    }
    
    // Temperature control if circulation is active
    if (circulationActive) {
      kontrolSuhuAuto();
    }
  }
}

// Check auto schedule
void checkAutoSchedule() {
  DateTime now = rtc.now();
  
  // Read latest settings from Nextion
  readAutoSettings();
  
  // Calculate operation time (in minutes since midnight)
  int targetTime = autoHour1 * 10 + autoHour2;
  int targetMinute = autoMin1 * 10 + autoMin2;
  int totalTargetMinutes = targetTime * 60 + targetMinute;
  
  // Validate target time
  if (targetTime < 0 || targetTime > 23 || targetMinute < 0 || targetMinute > 59) {
    if (debug) Serial.println(">> Invalid auto time settings, using defaults");
    targetTime = 1;
    targetMinute = 0;
    totalTargetMinutes = 60; // 01:00
  }
  
  // Calculate current time (in minutes since midnight)
  int currentHours = now.hour();
  int currentMinutes = now.minute();
  int totalCurrentMinutes = currentHours * 60 + currentMinutes;
  
  // Detect if target and pre-fill are today or tomorrow
  bool targetIsToday = isTargetToday(totalCurrentMinutes, totalTargetMinutes);
  bool preFillIsToday = isPreFillToday(totalCurrentMinutes, totalTargetMinutes);
  
  // Calculate pre-fill time
  int preFillTime;
  if (preFillIsToday) {
    preFillTime = totalTargetMinutes - PRE_FILL_MINUTES;
    if (preFillTime < 0) preFillTime = 0;
  } else {
    preFillTime = totalTargetMinutes - PRE_FILL_MINUTES;
    if (preFillTime < 0) {
      preFillTime += 1440; // Add 24 hours if negative
    }
  }
  
  // Calculate days since last with correct logic
  uint32_t nowTimestamp = now.unixtime();
  uint32_t lastPreFillTimestamp = lastPreFillDate.unixtime();
  int daysSinceLastPreFill = (nowTimestamp - lastPreFillTimestamp) / 86400; // 86400 seconds = 1 day
  
  // Debug scheduling
  if (debug) {
    Serial.print(">> Auto Schedule Check - Current: ");
    Serial.print(currentHours);
    Serial.print(":");
    if (currentMinutes < 10) Serial.print("0");
    Serial.print(currentMinutes);
    Serial.print(" | Target: ");
    Serial.print(targetTime);
    Serial.print(":");
    if (targetMinute < 10) Serial.print("0");
    Serial.print(targetMinute);
    Serial.print(" | Pre-fill: ");
    Serial.print(preFillTime / 60);
    Serial.print(":");
    if (preFillTime % 60 < 10) Serial.print("0");
    Serial.print(preFillTime % 60);
    Serial.print(" | Days since last: ");
    Serial.print(daysSinceLastPreFill);
    Serial.print(" | Change every: ");
    Serial.print(autoChangeDay);
    Serial.println(" days");
  }
  
  // Pre-fill logic with cross-day handling
  bool inPreFillWindow = false;
  
  if (preFillIsToday) {
    // Pre-fill today
    inPreFillWindow = (totalCurrentMinutes >= preFillTime && totalCurrentMinutes < totalTargetMinutes);
  } else {
    // Pre-fill cross midnight
    bool lateToday = (totalCurrentMinutes >= preFillTime);
    bool earlyTomorrow = (totalCurrentMinutes < (totalTargetMinutes - 1440 + PRE_FILL_MINUTES));
    inPreFillWindow = (lateToday || earlyTomorrow);
  }
  
  // Check if it's time for pre-fill
  if (inPreFillWindow) {
    bool shouldDoWaterChange = isTimeForWaterChange();
    bool preFillAlreadyDoneToday = preFillExecutedToday(now);
    
    if (shouldDoWaterChange && !preFillAlreadyDoneToday && !fillingActive && !drainingActive && !circulationActive) {
      preFillScheduled = true;
      if (debug) {
        Serial.println(">> Starting pre-fill - Water change cycle reached");
      }
      
      // Update tracking variables
      preFillExecuted = true;
      lastPreFillDate = now;
      
      // Save to EEPROM
      saveScheduleData();
      
      // Start filling process
      fillingActive = true;
      fillingStarted = false;
      fillingStage = 0;
      
      // Update Nextion
      updateNextionStatus("Pre-Fill", 4);
      
    } else {
      // Debug for conditions that don't meet
      if (debug) {
        Serial.println(">> Pre-fill conditions NOT met:");
        Serial.print("  shouldDoWaterChange: ");
        Serial.println(shouldDoWaterChange);
        Serial.print("  preFillAlreadyDoneToday: ");
        Serial.println(preFillAlreadyDoneToday);
        Serial.print("  fillingActive: ");
        Serial.println(fillingActive);
        Serial.print("  drainingActive: ");
        Serial.println(drainingActive);
        Serial.print("  circulationActive: ");
        Serial.println(circulationActive);
        
        if (!shouldDoWaterChange) {
          Serial.print("  Days remaining: ");
          Serial.println(autoChangeDay - daysSinceLastPreFill);
        }
      }
    }
  }
  
  // Check if it's time for cooling operation
  if (totalCurrentMinutes >= totalTargetMinutes && totalCurrentMinutes < totalTargetMinutes + 60 && !fillingActive && !drainingActive && !circulationActive) {
    if (!manualCirculationOff) {
      startCirculation();
    } else {
      if (debug) Serial.println(">> Circulation skipped due to manual override");
    }
  }
  
  // Check if it's time to stop (1 hour after operation started)
  if (circulationActive && totalCurrentMinutes >= totalTargetMinutes + 60) {
    // Hanya berhenti jika suhu sudah tercapai atau melewati batas waktu
    if (targetReached || totalCurrentMinutes >= totalTargetMinutes + 180) { // Tambah 2 jam buffer
      stopCirculation();
    }
  }
  
  // Reset pre-fill flag if past operation time
  if (totalCurrentMinutes >= totalTargetMinutes + 60 && preFillExecuted) {
    preFillScheduled = false;
    preFillExecuted = false;
  }
}

// Start water change process
void startWaterChange() {
  if (debug) {
    Serial.println(">> Starting scheduled water change");
  }
  
  // Save water change date
  lastChangeDate = rtc.now();
  
  // Save to EEPROM
  saveScheduleData();
  
  // Update Nextion - reset days to 0
  Serial2.print("nDay.val=0");
  sendFF();
  
  // Start draining
  digitalWrite(VALVE_DRAIN_PIN, HIGH);
  digitalWrite(PUMP_UV_PIN, HIGH);
  drainingActive = true;
  graceActive = false;
  flowOK = false;
  pulseCount = 0;
  lastFlowCheckTime = millis();
  
  // Update Nextion
  updateNextionStatus("Water Change", 7);
}

// Start pre-fill
void startPreFill() {
  if (debug) {
    Serial.println(">> Starting pre-fill");
  }
  
  // Save pre-fill date
  lastPreFillDate = rtc.now();
  preFillExecuted = true;
  
  // Save to EEPROM
  saveScheduleData();
  
  // Check float sensor
  bool floatState = readFloatSensor(); // Ganti dengan fungsi baru
  
  if (floatState == HIGH) { // Water not enough - perhatikan perubahan logika
    fillingActive = true;
    fillingStarted = false;
    fillingStage = 0;
    lastFloatState = floatState;
    
    // Update Nextion
    updateNextionStatus("Pre-Fill", 4);
  } else {
    if (debug) {
      Serial.println(">> Water level already sufficient");
    }
  }
}

// Start circulation
void startCirculation() {
  if (debug) {
    Serial.println(">> Starting circulation");
  }
  
  circulationActive = true;
  manualCirculationOn = false;  // Reset manual flag (this is for auto activation)
  digitalWrite(PUMP_UV_PIN, HIGH);
  
  // Reset temperature control mode
  initialCoolingMode = true;
  targetReached = false;
  
  // Reset manual override flag
  manualCirculationOff = false;
  
  // Set start time untuk circulation
  circulationStartTime = millis();
  lastUpdateTime = millis();
  
  // TAMBAHKAN INI: Aktifkan cooling duration
  coolingActive = true;
  
  // Reset duration display
  Serial2.print("nCoolDurAuto.val=0");
  sendFF();
  
  // Update Nextion dengan jeda yang cukup
  updateNextionCirculation(true);
}

// Function to activate manual circulation
void startManualCirculation() {
  if (debug) {
    Serial.println(">> Starting manual circulation");
  }
  
  // Only activate if auto mode is active
  if (autoMode) {
    // Reset pre-fill flag
    preFillScheduled = false;
    preFillExecuted = false;
    
    // MATIKAN semua proses lain yang mungkin aktif
    fillingActive = false;
    fillingStarted = false;
    fillingStage = 0;
    drainingActive = false;
    graceActive = false;
    flowOK = false;
    
    // Matikan semua valve
    digitalWrite(VALVE_DRAIN_PIN, LOW);
    digitalWrite(VALVE_INLET_PIN, LOW);
    
    // Activate manual circulation
    circulationActive = true;
    manualCirculationOn = true;  // Mark as manual activation
    manualCirculationOff = false;
    
    // Reset temperature control mode
    initialCoolingMode = true;
    targetReached = false;
    
    // Turn on UV pump
    digitalWrite(PUMP_UV_PIN, HIGH);
    
    // Set start time for circulation
    circulationStartTime = millis();
    lastUpdateTime = millis();
    
    // Aktifkan cooling duration
    coolingActive = true;
    
    // Reset duration display
    Serial2.print("nCoolDurAuto.val=0");
    sendFF();
    
    // Update Nextion
    updateNextionCirculation(true);
    
    if (debug) Serial.println(">> Manual circulation activated in auto mode");
  } else {
    if (debug) Serial.println(">> Manual circulation ignored - auto mode not active");
  }
}

// Stop circulation
void stopCirculation() {
  if (debug) {
    Serial.println(">> Stopping circulation");
  }
  
  circulationActive = false;
  manualCirculationOn = false;  // Reset manual flag
  digitalWrite(PUMP_UV_PIN, LOW);
  digitalWrite(COMPRESSOR_PIN, LOW);
  statusKompresor = false;
  
  // Reset cooling active
  coolingActive = false;
  
  // Send last duration
  unsigned long circulationMinutes = (millis() - circulationStartTime) / 60000;
  Serial2.print("nCoolDurAuto.val=");
  Serial2.print(circulationMinutes);
  sendFF();
  
  // Update Nextion with sufficient delay
  updateNextionCirculation(false);
}

// Temperature control for auto mode
void kontrolSuhuAuto() {
  unsigned long sekarang = millis();
  
  // Check temperature every 5 seconds
  if (sekarang - waktuTerakhirCek >= 5000) {
    waktuTerakhirCek = sekarang;
    
    // Validate temperature sensor
    if (currentTemp < -50 || currentTemp > 100) {
      if (debug) Serial.println(">> ERROR: Temperature sensor invalid!");
      return;
    }
    
    // Debug info
    if (debug) {
      Serial.print(">> Auto Mode - Target: ");
      Serial.print(autoTempTarget);
      Serial.print("°C | Actual: ");
      Serial.print(currentTemp);
      Serial.print("°C | Compressor: ");
      Serial.println(statusKompresor ? "ON" : "OFF");
    }
    
    // Temperature control logic
    float selisih = currentTemp - autoTempTarget;
    
    if (initialCoolingMode) {
      // Initial mode: Cool until target reached
      if (currentTemp > autoTempTarget) {
        // Temperature still above target - turn on compressor
        if (!statusKompresor) {
          digitalWrite(COMPRESSOR_PIN, HIGH);
          statusKompresor = true;
          if (debug) Serial.println(">> AUTO INITIAL COOLING - COMPRESSOR ON");
        }
      } else {
        // Target reached - enter hysteresis mode
        if (statusKompresor) {
          digitalWrite(COMPRESSOR_PIN, LOW);
          statusKompresor = false;
        }
        initialCoolingMode = false;
        targetReached = true;
        if (debug) Serial.println(">> AUTO TARGET REACHED - ENTERING HYSTERESIS MODE");
      }
    } else {
      // Hysteresis mode: Normal control with hysteresis
      if (selisih > TEMP_HYSTERESIS) { // 1 degree hysteresis
        // Temperature too high - turn on compressor
        if (!statusKompresor) {
          digitalWrite(COMPRESSOR_PIN, HIGH);
          statusKompresor = true;
          if (debug) Serial.println(">> AUTO HYSTERESIS - HIGH TEMPERATURE - COMPRESSOR ON");
        }
      } 
      else if (selisih < 0) {
        // Temperature below target - turn off compressor
        if (statusKompresor) {
          digitalWrite(COMPRESSOR_PIN, LOW);
          statusKompresor = false;
          if (debug) Serial.println(">> AUTO HYSTERESIS - TARGET REACHED - COMPRESSOR OFF");
        }
      }
      // Jika dalam rentang 0 sampai histeresis, pertahankan status kompressor
    }
  }
}