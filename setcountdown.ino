// Function to handle external button
void handleCountdownButton() {
  static bool lastButtonState = HIGH;
  static bool stableButtonState = HIGH;
  static unsigned long lastDebounceTime = 0;
  
  bool currentState = digitalRead(COUNTDOWN_BUTTON);
  
  // Reset debounce timer if state changes
  if (currentState != lastButtonState) {
    lastDebounceTime = millis();
  }
  
  // If state is stable past debounce delay
  if ((millis() - lastDebounceTime) > 50) {
    if (currentState != stableButtonState) {
      stableButtonState = currentState;
      
      // Trigger when button is PRESSED (LOW) and system is not counting down
      if (stableButtonState == LOW && !isCounting && valueSet) {
        if (debug) Serial.println("Starting countdown via button...");
        startCountdown();
      }
      else if (stableButtonState == LOW && !valueSet) {
        if (debug) Serial.println("Please set countdown value from Nextion first!");
        Serial2.print("tCountTime.txt=\"Set Value\"");
        sendFF();
      }
      else if (stableButtonState == LOW && isCounting) {
        if (debug) Serial.println("Stopping countdown via button...");
        isCounting = false;
        digitalWrite(COUNTDOWN_LED, LOW);
      }
    }
  }
  
  lastButtonState = currentState;
}

// Function to start countdown
void startCountdown() {
  isCounting = true;
  digitalWrite(COUNTDOWN_LED, HIGH);
  
  // Update Nextion immediately
  Serial2.print("tCountTime.txt=\"");
  Serial2.print(count);
  Serial2.print("\"");
  sendFF();
  
  if (debug) {
    Serial.print("Countdown started from: ");
    Serial.println(count);
  }
}

// Function to run countdown
void runCountdown() {
  if (millis() - prevMillis >= COUNTDOWN_INTERVAL) {
    count--;
    
    // Update Nextion display
    Serial2.print("tCountTime.txt=\"");
    Serial2.print(count);
    Serial2.print("\"");
    sendFF();
    
    if (debug) {
      Serial.print("Countdown: ");
      Serial.println(count);
    }
    
    prevMillis = millis();
    
    // Check if countdown finished
    if (count <= 0) {
      finishCountdown();
    }
  }
}

// Function to finish countdown
void finishCountdown() {
  isCounting = false;
  digitalWrite(COUNTDOWN_LED, LOW);
  
  if (debug) Serial.println("Countdown finished! Triggering buzzer...");
  
  // Buzzer pattern: 3x beep (500ms ON, 500ms OFF)
  for (int i = 0; i < 3; i++) {
    digitalWrite(BUZZER_PIN, HIGH); // ON (active high)
    delay(500);
    digitalWrite(BUZZER_PIN, LOW);  // OFF
    delay(500);
  }
  
  // Reset to initial state (last value from Nextion)
  count = initialCount;
  Serial2.print("tCountTime.txt=\"");
  Serial2.print(count);
  Serial2.print("\"");
  sendFF();
  
  if (debug) {
    Serial.print("System reset. Ready for next countdown. Initial value: ");
    Serial.println(count);
  }
}