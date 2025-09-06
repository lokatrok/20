// Manual system function
void processManualSystem() {
  // IMPORTANT: Only process filling/draining if in manual mode
  if (!autoMode) {
    // Process filling
    if (fillingActive) {
      processFilling();
    }
    
    // Process draining
    if (drainingActive) {
      processDraining();
    }
    
    // Temperature control
    kontrolSuhuManual();
  }
}

// Filling process
void processFilling() {
  unsigned long now = millis();
  
  // Deklarasi semua variabel di awal fungsi
  bool initialFloatState;
  bool currentFloatState;
  
  // Detailed filling status debug
  static unsigned long lastDebugTime = 0;
  if (now - lastDebugTime >= 1000) {  // Debug every second
    Serial.println("=== FILLING DEBUG ===");
    Serial.print("Active: "); Serial.println(fillingActive ? "YES" : "NO");
    Serial.print("Started: "); Serial.println(fillingStarted ? "YES" : "NO");
    Serial.print("Stage: "); Serial.println(fillingStage);
    Serial.print("Drain Valve: "); Serial.println(digitalRead(VALVE_DRAIN_PIN) ? "OPEN" : "CLOSED");
    Serial.print("Inlet Valve: "); Serial.println(digitalRead(VALVE_INLET_PIN) ? "OPEN" : "CLOSED");
    
    if (fillingStarted) {
      Serial.print("Elapsed: "); Serial.print((now - drainStartTime) / 1000); Serial.println("s");
    }
    
    bool floatState = readFloatSensor(); // Ganti dengan fungsi baru
    Serial.print("Float Sensor: "); Serial.println(floatState == HIGH ? "LOW WATER" : "WATER FULL");
    Serial.println("==================");
    
    lastDebugTime = now;
  }
  
  // If filling is not active, exit function
  if (!fillingActive) {
    Serial.println(">> FILLING: fillingActive = false, exiting");
    return;
  }
  
  // Process based on stage
  switch (fillingStage) {
    case 0:  // IDLE - not started yet
      Serial.println(">> FILLING: Starting Stage 1 - DRAINING");
      
      // Cek state awal sensor
      initialFloatState = readFloatSensor(); // Ganti dengan fungsi baru
      Serial.print(">> FILLING: Initial float state: ");
      Serial.println(initialFloatState == HIGH ? "AIR RENDAH" : "AIR PENUH");
      
      // Jika air sudah penuh, batalkan proses filling
      if (initialFloatState == LOW) { // Perhatikan perubahan logika
        Serial.println(">> FILLING: Water already full, aborting filling process");
        fillingActive = false;
        fillingStarted = false;
        fillingStage = 0;
        
        // Update Nextion
        Serial2.print("activeProcess.val=0"); 
        sendFF();
        Serial2.print("blinkingFM.val=0"); 
        sendFF();
        Serial2.print("tBlinkFM.en=0"); 
        sendFF();
        Serial2.print("pFillingMan.pic=6"); // OFF state
        sendFF();
        
        return;
      }
      
      // Pastikan semua valve dalam kondisi awal
      digitalWrite(VALVE_DRAIN_PIN, LOW);
      digitalWrite(VALVE_INLET_PIN, LOW);
      delay(100);
      
      // Mulai draining
      digitalWrite(VALVE_DRAIN_PIN, HIGH);
      drainStartTime = now;
      fillingStarted = true;
      fillingStage = 1;
      
      // Inisialisasi sensor state
      lastFloatState = initialFloatState;
      Serial.print(">> FILLING: Initial float state: ");
      Serial.println(lastFloatState == HIGH ? "AIR RENDAH" : "AIR PENUH");
      break;
      
    case 1:  // DRAINING
      if (now - drainStartTime >= 5000) {
        Serial.println(">> FILLING: Moving to Stage 2 - FILLING");
        
        // Tutup drain valve
        digitalWrite(VALVE_DRAIN_PIN, LOW);
        delay(500);  // Tunggu valve benar-benar tertutup
        
        // Buka inlet valve
        digitalWrite(VALVE_INLET_PIN, HIGH);
        fillingStage = 2;
        
        // Reset timer untuk filling
        drainStartTime = now;
        
        Serial.println(">> FILLING: Inlet valve opened, now filling");
      }
      break;
      
    case 2:  // FILLING
      // Baca sensor float
      currentFloatState = readFloatSensor(); // Ganti dengan fungsi baru
      
      // Debug sensor
      static unsigned long lastSensorDebug = 0;
      if (now - lastSensorDebug >= 500) {
        Serial.print(">> FILLING: Float sensor = ");
        Serial.println(currentFloatState == HIGH ? "LOW WATER" : "WATER FULL");
        lastSensorDebug = now;
      }
      
      // Cek perubahan sensor
      if (currentFloatState != lastFloatState) {
        Serial.print(">> FILLING: Float sensor changed from ");
        Serial.print(lastFloatState == HIGH ? "LOW WATER" : "WATER FULL");
        Serial.print(" to ");
        Serial.println(currentFloatState == HIGH ? "LOW WATER" : "WATER FULL");
        
        lastFloatState = currentFloatState;
        
        // Jika sensor menunjukkan air penuh (LOW), mulai debounce
        if (currentFloatState == LOW) {
          lastFloatTriggerTime = now;
          Serial.println(">> FILLING: Water full detected, starting debounce");
        }
      }
      
      // Cek apakah air sudah penuh dengan debounce
      if (currentFloatState == LOW && (now - lastFloatTriggerTime >= FLOAT_DEBOUNCE_DELAY)) {
        Serial.println(">> FILLING: Water full confirmed, stopping");
        stopFillingBySensor();
        return;
      }
      
      // Cek timeout (jika filling terlalu lama)
      if (now - drainStartTime >= FILLING_TIMEOUT) {
        Serial.println(">> FILLING: Timeout reached, stopping");
        stopFillingBySensor();
        return;
      }
      break;
  }
}

// Draining process
void processDraining() {
  unsigned long now = millis();
  
  // Start grace period if just started
  if (!graceActive && !flowOK) {
    graceActive = true;
    graceStart = millis();
    // TURN ON DRAIN VALVE AND UV PUMP
    digitalWrite(VALVE_DRAIN_PIN, HIGH);
    digitalWrite(PUMP_UV_PIN, HIGH);
    pulseCount = 0;
    lastFlowCheckTime = now;
    lowFlowCount = 0; // Reset low flow counter
    
    if (debug) {
      Serial.println(">> DRAINING: Started - Valve and Pump UV ON");
      Serial.println(">> DRAINING: 5 second grace period started");
    }
  }
  
  // Check flow rate every second
  if (millis() - lastFlowCheckTime >= 1000) {
    noInterrupts();
    unsigned long pulses = pulseCount;
    pulseCount = 0;
    interrupts();
    float flowRate = pulses / 7.5;
    
    if (debug) {
      Serial.print(">> DRAINING: Flow rate: ");
      Serial.print(flowRate);
      Serial.println(" L/min");
    }
    
    // 5 second grace period
    if (graceActive && !flowOK) {
      if (flowRate >= 0.3) {
        flowOK = true;
        graceActive = false;
        lowFlowCount = 0; // Reset counter
        if (debug) Serial.println(">> DRAINING: Flow detected, grace period ended");
      } else if (millis() - graceStart >= 5000) {
        // After 5 second grace period, check flow rate
        if (flowRate < 0.1) {
          if (debug) Serial.println(">> DRAINING: Flow rate < 0.1 after grace period, stopping");
          stopDraining();
        } else {
          flowOK = true;
          graceActive = false;
          lowFlowCount = 0; // Reset counter
          if (debug) Serial.println(">> DRAINING: Flow OK after grace period, continuing");
        }
      }
    }
    // After flow OK, check empty tank with more robust logic
    else if (flowOK) {
      // Use counter to detect consistently low flow rate
      if (flowRate < 0.1) {
        lowFlowCount++;
        if (debug) {
          Serial.print(">> DRAINING: Low flow count: ");
          Serial.println(lowFlowCount);
        }
        
        // Only stop if flow rate is consistently low for 3 seconds
        if (lowFlowCount >= 5) {
          if (debug) Serial.println(">> DRAINING: Flow rate consistently low, tank empty, stopping");
          stopDraining();
        }
      } else {
        // Reset counter if flow rate is normal
        lowFlowCount = 0;
      }
    }
    lastFlowCheckTime = millis();
  }
}

// Manual temperature control
void kontrolSuhuManual() {
  unsigned long sekarang = millis();
  
  if (sekarang - waktuTerakhirCek >= intervalCek) {
    waktuTerakhirCek = sekarang;
    
    // Validate temperature sensor
    if (currentTemp < -50 || currentTemp > 100) {
      if (debug) Serial.println(">> ERROR: Temperature sensor invalid!");
      return;
    }
    
    // Debug info (reduced frequency)
    if (debug) {
      Serial.print(">> Status: "); Serial.print(activeProcess);
      Serial.print(" | Mode: "); Serial.print(initialCoolingMode ? "INITIAL" : "HYSTERESIS");
      Serial.print(" | Target: "); Serial.print(suhuTarget);
      Serial.print("°C | Actual: "); Serial.print(currentTemp);
      Serial.print("°C | Compressor: "); Serial.println(statusKompresor ? "ON" : "OFF");
    }
    
    // Control system based on activeProcess
    if (activeProcess == 1) {
      if (!sistemAktif) {
        sistemAktif = true;
        digitalWrite(PUMP_UV_PIN, HIGH);
        
        // RESET MODE WHEN SYSTEM IS NEWLY ACTIVATED
        initialCoolingMode = true;
        targetReached = false;
        
        // Set start time for manual cooling
        coolingStartTime = millis();
        coolingActive = true;
        lastUpdateTime = millis();
        
        // Reset duration display
        Serial2.print("nCoolDurMan.val=0");
        sendFF();
        
        if (debug) Serial.println(">> TEMPERATURE CONTROL SYSTEM ACTIVATED - INITIAL COOLING MODE");
      }
      
      // IMPROVED CONTROL LOGIC
      float selisih = currentTemp - suhuTarget;
      
      if (initialCoolingMode) {
        // INITIAL MODE: Cool until target reached
        if (currentTemp > suhuTarget) {
          // Temperature still above target - turn on compressor
          if (!statusKompresor) {
            digitalWrite(COMPRESSOR_PIN, HIGH);
            statusKompresor = true;
            if (debug) Serial.println(">> INITIAL COOLING - COMPRESSOR ON");
          }
        } else {
          // Target reached - enter hysteresis mode
          if (statusKompresor) {
            digitalWrite(COMPRESSOR_PIN, LOW);
            statusKompresor = false;
          }
          initialCoolingMode = false;
          targetReached = true;
          if (debug) Serial.println(">> TARGET REACHED - ENTERING HYSTERESIS MODE");
        }
      } else {
        // HYSTERESIS MODE: Normal control with hysteresis
        if (selisih > histeresis) {
          // Temperature too high - turn on compressor
          if (!statusKompresor) {
            digitalWrite(COMPRESSOR_PIN, HIGH);
            statusKompresor = true;
            if (debug) Serial.println(">> HYSTERESIS - HIGH TEMPERATURE - COMPRESSOR ON");
          }
        } 
        else if (selisih < 0) {
          // Temperature below target - turn off compressor
          if (statusKompresor) {
            digitalWrite(COMPRESSOR_PIN, LOW);
            statusKompresor = false;
            if (debug) Serial.println(">> HYSTERESIS - TARGET REACHED - COMPRESSOR OFF");
          }
        }
        // If within 0 to hysteresis range, maintain compressor status
      }
      
    } else {
      // Turn off system if activeProcess == 0
      if (sistemAktif) {
        sistemAktif = false;
        digitalWrite(COMPRESSOR_PIN, LOW);
        digitalWrite(PUMP_UV_PIN, LOW);
        statusKompresor = false;
        initialCoolingMode = false;
        targetReached = false;
        
        // Stop cooling and send last duration
        coolingActive = false;
        unsigned long coolingMinutes = (millis() - coolingStartTime) / 60000;
        Serial2.print("nCoolDurMan.val=");
        Serial2.print(coolingMinutes);
        sendFF();
        
        if (debug) Serial.println(">> TEMPERATURE CONTROL SYSTEM DEACTIVATED");
      }
    }
  }
}

// Stop filling by sensor
void stopFillingBySensor() {
  Serial.println(">> FILLING: STOPPING FILLING PROCESS");
  
  // Turn off all valves
  Serial.println(">> FILLING: Closing all valves");
  digitalWrite(VALVE_INLET_PIN, LOW);
  digitalWrite(VALVE_DRAIN_PIN, LOW);
  
  // Reset all filling status
  Serial.println(">> FILLING: Resetting all status variables");
  fillingActive = false;
  fillingStarted = false;
  fillingStage = 0;
  lastFloatState = LOW; // Reset ke default state
  
  // Handle pre-fill if this is a pre-fill
  if (preFillScheduled) {
    Serial.println(">> FILLING: This was a pre-fill operation");
    preFillExecuted = true;
    preFillScheduled = false;
    lastPreFillDate = rtc.now();
    saveScheduleData();
    
    Serial.print(">> FILLING: Pre-fill completed on ");
    Serial.print(lastPreFillDate.day());
    Serial.print("/");
    Serial.print(lastPreFillDate.month());
    Serial.print("/");
    Serial.println(lastPreFillDate.year());
  }
  
  // Update Nextion display
  Serial.println(">> FILLING: Updating Nextion display");
  Serial2.print("activeProcess.val=0"); 
  sendFF();
  delay(100);
  
  Serial2.print("blinkingFM.val=0"); 
  sendFF();
  delay(100);
  
  Serial2.print("tBlinkFM.en=0"); 
  sendFF();
  delay(100);
  
  Serial2.print("pFillingMan.pic=6"); // OFF state
  sendFF();
  
  // Update status for auto mode
  if (autoMode) {
    Serial2.print("tStatus.txt=\"Auto Mode\"");
    sendFF();
    Serial2.print("tStatus.pic=15");
    sendFF();
  }
  
  Serial.println(">> FILLING: Process stopped successfully");
}

// Stop filling manually
void stopFillingManual() {
  digitalWrite(VALVE_DRAIN_PIN, LOW);
  digitalWrite(VALVE_INLET_PIN, LOW);
  fillingActive = false;
  fillingStarted = false;
  fillingStage = 0; // Reset stage
  
  if (debug) Serial.println(">> FILLING STOPPED MANUALLY");
  
  // Update Nextion
  Serial2.print("activeProcess.val=0"); 
  sendFF();
  delay(100);
  
  Serial2.print("blinkingFM.val=0"); 
  sendFF();
  delay(100);
  
  Serial2.print("tBlinkFM.en=0"); 
  sendFF();
  delay(100);
  
  Serial2.print("pFillingMan.pic=6"); // OFF state
  sendFF();
}

// Stop draining
void stopDraining() {
  digitalWrite(VALVE_DRAIN_PIN, LOW);
  digitalWrite(PUMP_UV_PIN, LOW); // Turn off UV pump
  drainingActive = false;
  graceActive = false;
  flowOK = false;
  
  if (debug) Serial.println(">> DRAINING STOPPED - Valve and Pump UV OFF");
  
  // Update Nextion with sufficient delay
  Serial2.print("activeProcess.val=0"); 
  sendFF();
  delay(150);
  
  Serial2.print("blinkingDM.val=0"); 
  sendFF();
  delay(150);
  
  Serial2.print("tBlinkDM.en=0"); 
  sendFF();
  delay(150);
  
  Serial2.print("pDrainingMan.pic=10"); // OFF state
  sendFF();
}