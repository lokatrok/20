// ======== LIBRARY & PIN SETUP ========
#include <OneWire.h>
#include <DallasTemperature.h>
#include <Wire.h>
#include <RTClib.h>
#include <EEPROM.h>

// Pin definitions
#define TEMP_SENSOR_PIN     32
#define VALVE_DRAIN_PIN     33
#define VALVE_INLET_PIN     26
#define FLOAT_SENSOR_PIN    5
#define FLOW_SENSOR_PIN     14
#define TDS_SENSOR_PIN      34
#define COMPRESSOR_PIN      25
#define PUMP_UV_PIN         27
#define RTC_SDA_PIN         21
#define RTC_SCL_PIN         22
#define BUZZER_PIN          18
#define COUNTDOWN_BUTTON    23
#define COUNTDOWN_LED       19

// Constants
#define FLOAT_DEBOUNCE_DELAY   1000  // 1 detik debounce untuk float sensor
#define FILLING_TIMEOUT        600000 // 10 menit timeout
#define GRACE_PERIOD           5000   // 5 detik grace period
#define TARGET_CHANGE_DEBOUNCE 3000   // 3 detik debounce untuk perubahan target
#define COUNTDOWN_INTERVAL     1000   // 1 detik untuk countdown
#define UPDATE_INTERVAL        1000   // Update interval untuk display

// EEPROM Address
#define EEPROM_ADDR 0

// Structure for EEPROM data
struct ScheduleData {
  uint32_t lastChangeTimestamp;  // Timestamp pergantian air terakhir
  uint32_t lastPreFillTimestamp; // Timestamp pre-fill terakhir
  uint8_t autoChangeDay;         // Setting hari ganti air
  bool preFillExecuted;          // Status pre-fill
};

// Global objects
OneWire oneWire(TEMP_SENSOR_PIN);
DallasTemperature sensors(&oneWire);
RTC_DS3231 rtc;

// Sensor variables
float currentTemp = 0.0;
float tdsValue = 0.0;
DeviceAddress tempDeviceAddress;
volatile unsigned long pulseCount = 0;

// Control variables
bool fillingActive = false;
bool drainingActive = false;
bool sistemAktif = false;
bool statusKompresor = false;
int suhuTarget = 29;
int activeProcess = 0;
bool debug = true;

// Auto mode variables
bool autoMode = false;
bool circulationActive = false;
bool manualCirculationOn = false;
bool manualCirculationOff = false;
int autoHour1 = 0;
int autoHour2 = 0;
int autoMin1 = 0;
int autoMin2 = 0;
int autoTempTarget = 3;
int autoChangeDay = 7;
unsigned long lastAutoCheck = 0;
unsigned long autoCheckInterval = 60000; // Cek setiap menit
DateTime lastChangeDate; // Tanggal pergantian air terakhir
bool waterChangeScheduled = false;
bool preFillScheduled = false;
bool preFillExecuted = false;
DateTime lastPreFillDate;

// Filling variables
bool fillingStarted = false;
bool fillingStoppedBySensor = false;
unsigned long drainStartTime = 0;
unsigned long lastFillingDebug = 0;
bool lastFloatState = LOW;
unsigned long lastFloatTriggerTime = 0;
bool floatSensorStable = false;
int fillingStage = 0; // 0=idle, 1=draining, 2=filling

// Temperature control variables
const int histeresis = 2;
bool initialCoolingMode = false;
bool targetReached = false;
unsigned long waktuTerakhirCek = 0;
unsigned long intervalCek = 3000;

// Draining variables
bool graceActive = false;
unsigned long graceStart = 0;
bool flowOK = false;
unsigned long lastFlowCheckTime = 0;
int lowFlowCount = 0;

// Timing variables
unsigned long lastSensorUpdate = 0;
unsigned long intervalSensorUpdate = 2000;

// Nextion communication variables
String cmd = "";
int ffCount = 0;
unsigned long lastNextionRead = 0;
unsigned long intervalNextionRead = 500;
int cachedActiveProcess = -1;
int cachedSuhuTarget = -1;
int lastValidTarget = 29;
unsigned long lastTargetChange = 0;
bool receivingAutoParams = false;
int paramIndex = 0;
String autoParams[6]; // Untuk menyimpan jam, menit, suhu, hari

// Duration tracking variables
unsigned long coolingStartTime = 0;
unsigned long circulationStartTime = 0;
bool coolingActive = false;
unsigned long lastUpdateTime = 0;

// Countdown variables
int count = 0;
int initialCount = 0;
bool isCounting = false;
bool valueSet = false;
unsigned long prevMillis = 0;

// RTC variables
bool rtcInitialized = false;

// Fungsi untuk membaca float sensor dengan logika yang benar
bool readFloatSensor() {
  // Balik logika pembacaan sensor
  return !digitalRead(FLOAT_SENSOR_PIN);
}

// Function declarations
void setupSensors();
void readSensors();
void processManualSystem();
void handleNextionCommunication();
void processAutoSystem();
void setupRTC();
void readAutoSettings();
void checkAutoSchedule();
void startWaterChange();
void startPreFill();
void startCirculation();
void stopCirculation();
void kontrolSuhuAuto();
void kontrolSuhuManual();
void processFilling();
void processDraining();
void IRAM_ATTR flowISR();
void sendFF();
void updateNextionDisplay();
void stopFillingBySensor();
void stopFillingManual();
void stopDraining();
int bacaKomponenWaktu(String namaKomponen, int minVal, int maxVal);
String bacaTeksDariNextion(String namaKomponen);
void bacaParameterDariNextion();
void processAutoParameters();
void readNextion();
void processNextionCommand(String command);
void handleCountdownButton();
void startCountdown();
void runCountdown();
void finishCountdown();
void updateNextionClock();
void sendToNextion(String cmd);
void loadScheduleData();
void updateNextionStatus(const char* statusText, uint8_t picNumber);
void updateNextionCirculation(bool isActive);
int getDaysSinceLastChange();
void testSensors();

void setup() {
  Serial.begin(9600);
  Serial2.begin(9600, SERIAL_8N1, 16, 17);
  
  // Initialize pins
  pinMode(COUNTDOWN_BUTTON, INPUT_PULLUP);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(COUNTDOWN_LED, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
  digitalWrite(COUNTDOWN_LED, LOW);
  
  // Initialize filling states
  fillingActive = false;
  fillingStarted = false;
  fillingStage = 0;
  lastFloatState = LOW;
  lastFloatTriggerTime = 0;
  floatSensorStable = false;
  
  // Initialize coolduration state
  coolingActive = false;
  lastUpdateTime = 0;
  
  // Setup sensors and RTC
  setupSensors();
  setupRTC();
  
  // Initialize EEPROM
  EEPROM.begin(512);
  loadScheduleData();
  
  // Check RTC validity
  DateTime now = rtc.now();
  if (debug) {
    Serial.print(">> RTC Time: ");
    Serial.print(now.hour());
    Serial.print(":");
    if (now.minute() < 10) Serial.print("0");
    Serial.println(now.minute());
  }
  
  if (now.year() >= 2023) {
    rtcInitialized = true;
    if (debug) Serial.println("RTC has valid time");
  } else {
    rtcInitialized = false;
    if (debug) Serial.println("RTC time invalid");
  }
  
  // Send initial days since last change
  int initialDays = getDaysSinceLastChange();
  Serial2.print("nDay.val=");
  Serial2.print(initialDays);
  sendFF();
  
  if (debug) {
    Serial.print(">> Initial days since last change: ");
    Serial.println(initialDays);
  }
  
  // Test hardware
  Serial.println("=== TESTING HARDWARE ===");
  testSensors();
  Serial.println("=== TESTING COMPLETE ===");
  
  if (debug) {
    Serial.println("=== SISTEM KONTROL TANK TERINTEGRASI ===");
    Serial.println("Sistem siap...");
    Serial.println("Send 'f' to start filling, 's' to stop");
  }
  
  // Send initial message to Nextion
  sendToNextion("tCountTime.txt=\"Set Value\"");
  
  if (debug) {
    Serial.println("=====================================");
    Serial.println("  Countdown Buzzer System Ready");
    Serial.println("=====================================");
    Serial.println("Waiting for countdown value from Nextion...");
    Serial.println("=====================================");
  }
}

void loop() {
  // Handle Nextion communication
  handleNextionCommunication();
  
  // Update Nextion clock if RTC is set
  if (rtcInitialized) {
    static unsigned long lastClockUpdate = 0;
    if (millis() - lastClockUpdate >= 1000) {
      updateNextionClock();
      lastClockUpdate = millis();
    }
    
    // Debug float sensor
    static unsigned long lastSensorDebug = 0;
    if (millis() - lastSensorDebug >= 1000) {
      bool floatState = readFloatSensor(); // Ganti dengan fungsi baru
      Serial.print(">> Float Sensor: ");
      Serial.println(floatState == HIGH ? "TRIGGERED" : "NORMAL");
      lastSensorDebug = millis();
    }
    
    // Update days since last water change
    int daysSince = getDaysSinceLastChange();
    Serial2.print("nDay.val=");
    Serial2.print(daysSince);
    sendFF();
  }
  
  // Update cooling and circulation duration
  unsigned long currentMillis = millis();
  if (currentMillis - lastUpdateTime >= UPDATE_INTERVAL) {
    lastUpdateTime = currentMillis;
  
    // Update cooling duration
    if (coolingActive) {
      unsigned long coolingMinutes = (currentMillis - coolingStartTime) / 60000;
      Serial2.print("nCoolDurMan.val=");
      Serial2.print(coolingMinutes);
      sendFF();
    }
  
    // Update circulation duration
    if (circulationActive) {
      unsigned long circulationMinutes = (currentMillis - circulationStartTime) / 60000;
      Serial2.print("nCoolDurAuto.val=");
      Serial2.print(circulationMinutes);
      sendFF();
    }
  }
  
  // Update sensors with interval
  if (millis() - lastSensorUpdate >= intervalSensorUpdate) {
    readSensors();
    lastSensorUpdate = millis();
  }
  
  // Run manual or auto system
  if (autoMode) {
    processAutoSystem();
  } else {
    processManualSystem();
  }
  
  // Process filling if active
  if (fillingActive) {
    processFilling();
  }
  
  // Check timeout for auto parameter reception
  if (receivingAutoParams && (millis() - lastAutoCheck > 5000)) {
    if (debug) Serial.println(">> Auto parameter timeout - using defaults");
    
    // Set default parameters
    autoHour1 = 1;
    autoHour2 = 1;
    autoMin1 = 0;
    autoMin2 = 0;
    autoTempTarget = 3;
    autoChangeDay = 7;
    
    // Reset reception flag
    receivingAutoParams = false;
    paramIndex = 0;
    
    if (debug) {
      Serial.print(">> Default Auto Settings - Time: ");
      Serial.print(autoHour1);
      Serial.print(autoHour2);
      Serial.print(":");
      Serial.print(autoMin1);
      Serial.print(autoMin2);
      Serial.print(" | Temp: ");
      Serial.print(autoTempTarget);
      Serial.print("°C | Change every: ");
      Serial.print(autoChangeDay);
      Serial.println(" days");
    }
  }
  
  // Handle countdown buzzer
  handleCountdownButton();
  
  // Run countdown if active
  if (isCounting) {
    runCountdown();
  }
}

// Save data to EEPROM
void saveScheduleData() {
  ScheduleData data;
  data.lastChangeTimestamp = lastChangeDate.unixtime();
  data.lastPreFillTimestamp = lastPreFillDate.unixtime();
  data.autoChangeDay = autoChangeDay;
  data.preFillExecuted = preFillExecuted;
  
  EEPROM.put(EEPROM_ADDR, data);
  EEPROM.commit();
  
  if (debug) {
    Serial.println("Schedule data saved to EEPROM");
  }
}

// Load data from EEPROM
void loadScheduleData() {
  ScheduleData data;
  EEPROM.get(EEPROM_ADDR, data);
  
  // Debug - show raw values from EEPROM
  if (debug) {
    Serial.print(">> EEPROM Raw Data: ");
    Serial.print("lastChangeTimestamp: ");
    Serial.println(data.lastChangeTimestamp);
    Serial.print("lastPreFillTimestamp: ");
    Serial.println(data.lastPreFillTimestamp);
    Serial.print("autoChangeDay: ");
    Serial.println(data.autoChangeDay);
    Serial.print("preFillExecuted: ");
    Serial.println(data.preFillExecuted);
  }
  
  // Check if data is valid (not empty data)
  if (data.autoChangeDay > 0 && data.autoChangeDay <= 365) {
    lastChangeDate = DateTime(data.lastChangeTimestamp);
    lastPreFillDate = DateTime(data.lastPreFillTimestamp);
    autoChangeDay = data.autoChangeDay;
    preFillExecuted = data.preFillExecuted;
    
    if (debug) {
      Serial.println("Schedule data loaded from EEPROM");
      Serial.print("Last change: ");
      Serial.print(lastChangeDate.day());
      Serial.print("/");
      Serial.print(lastChangeDate.month());
      Serial.print("/");
      Serial.println(lastChangeDate.year());
    }
  } else {
    // If data is invalid, set to defaults
    lastChangeDate = DateTime(2020, 1, 1);
    lastPreFillDate = DateTime(2020, 1, 1);
    autoChangeDay = 7;
    preFillExecuted = false;
    
    if (debug) {
      Serial.println("Invalid EEPROM data, using defaults");
    }
  }
}

// Check if it's time for water change
bool isTimeForWaterChange() {
  DateTime now = rtc.now();
  uint32_t nowTimestamp = now.unixtime();
  uint32_t lastChangeTimestamp = lastChangeDate.unixtime();
  
  // Calculate days since last change
  int daysSinceLastChange = (nowTimestamp - lastChangeTimestamp) / 86400; // 86400 seconds = 1 day
  
  if (debug) {
    Serial.print("Days since last change: ");
    Serial.println(daysSinceLastChange);
    Serial.print("Change every: ");
    Serial.println(autoChangeDay);
  }
  
  return (daysSinceLastChange >= autoChangeDay);
}

// Get days since last change
int getDaysSinceLastChange() {
  DateTime now = rtc.now();
  uint32_t nowTimestamp = now.unixtime();
  uint32_t lastChangeTimestamp = lastChangeDate.unixtime();
  
  // Validate timestamp
  if (nowTimestamp < lastChangeTimestamp) {
    // If RTC is set to a time earlier than lastChange
    return 0;
  }
  
  // Calculate days since last change
  int daysSinceLastChange = (nowTimestamp - lastChangeTimestamp) / 86400;
  
  // Limit maximum value
  if (daysSinceLastChange > autoChangeDay) {
    daysSinceLastChange = daysSinceLastChange % autoChangeDay;
  }
  
  // Debug
  if (debug) {
    Serial.print(">> Days since last change: ");
    Serial.println(daysSinceLastChange);
  }
  
  return daysSinceLastChange;
}

// Send data to Nextion
void sendToNextion(String cmd) {
  Serial2.print(cmd);
  Serial2.write(0xFF);
  Serial2.write(0xFF);
  Serial2.write(0xFF);
  
  if (debug) {
    Serial.print("Sent to Nextion: ");
    Serial.println(cmd);
  }
}

// Update Nextion clock
void updateNextionClock() {
  DateTime now = rtc.now();
  
  // Format time: "HH:MM"
  char timeStr[6];
  sprintf(timeStr, "%02d:%02d", now.hour(), now.minute());
  
  // Send to all Nextion pages
  sendToNextion("homemenu.tClock.txt=\"" + String(timeStr) + "\"");
  sendToNextion("manualmenu.tClock.txt=\"" + String(timeStr) + "\"");
  sendToNextion("automenu.tClock.txt=\"" + String(timeStr) + "\"");
  sendToNextion("settingmenu.tClock.txt=\"" + String(timeStr) + "\"");
  
  if (debug) {
    Serial.print("Update Nextion Clock: ");
    Serial.println(timeStr);
  }
}

// Update Nextion status
void updateNextionStatus(const char* statusText, uint8_t picNumber) {
  Serial2.print("tStatus.txt=\"" + String(statusText) + "\"");
  sendFF();
  
  Serial2.print("tStatus.pic=" + String(picNumber));
  sendFF();
}

// Update Nextion circulation status
void updateNextionCirculation(bool isActive) {
  if (isActive) {
    sendToNextion("tStatus.txt=\"Circulation\"");
    sendToNextion("tStatus.pic=8");
    sendToNextion("bStopCir.pic=9"); // Change button appearance to ON
    sendToNextion("blinkingSC.val=1"); // Enable blinking
    sendToNextion("tBlinkSC.en=1");
    sendToNextion("cirActive.val=1"); // Update Nextion variable
  } else {
    sendToNextion("tStatus.txt=\"Auto Mode\"");
    sendToNextion("tStatus.pic=9");
    sendToNextion("bStopCir.pic=10"); // Change button appearance to OFF
    sendToNextion("blinkingSC.val=0"); // Disable blinking
    sendToNextion("tBlinkSC.en=0");
    sendToNextion("cirActive.val=0"); // Update Nextion variable
  }
}