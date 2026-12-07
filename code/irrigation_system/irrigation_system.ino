/*
  Arduino-based smart irrigation system

  Reads soil moisture, air humidity/temperature and the water level in the
  storage tank. Opens a solenoid valve to water the plants when the soil is
  dry, runs a pump to refill the tank when it is low, shows the status on a
  16x2 LCD and sends SMS alerts through a SIM800L module.

  Board: Arduino Uno
  Libraries: LiquidCrystal (built in), SoftwareSerial (built in),
             "DHT sensor library" by Adafruit (install from Library Manager)
*/

#include <LiquidCrystal.h>
#include <SoftwareSerial.h>
#include "DHT.h"

// ---------------- Pin map ----------------
const int SOIL_PIN   = A0;   // soil moisture sensor analogue output
const int DHT_PIN    = A5;   // DHT11 data
const int TRIG_PIN   = 13;   // ultrasonic trigger
const int ECHO_PIN   = 12;   // ultrasonic echo
const int PUMP_RELAY  = 10;  // HIGH = pump on (via BC548 relay driver)
const int VALVE_RELAY = 11;  // HIGH = solenoid valve open

// LCD: RS = D3, E = D2, D4-D7 = D4-D7
LiquidCrystal lcd(3, 2, 4, 5, 6, 7);

// SIM800L: module TX -> D8 (Arduino RX), module RX -> D9 (Arduino TX)
SoftwareSerial sim800l(8, 9);

#define DHT_TYPE DHT11
DHT dht(DHT_PIN, DHT_TYPE);

// ---------------- Settings ----------------
// Phone number that receives the SMS alerts (international format)
const char FARMER_PHONE[] = "+2340000000000";

// Soil moisture (0-1023, higher = drier)
const int SOIL_DRY = 600;   // 600 and above: dry, start watering
const int SOIL_WET = 370;   // below 370: wet

// Tank: 40 cm bucket, sensor mounted on the lid
const float TANK_HEIGHT_CM = 40.0;
const float TANK_LOW_CM    = 30.0;  // water more than 30 cm below sensor: refill
const float TANK_FULL_CM   = 8.0;   // water within 8 cm of sensor: stop pump

// Timing
const unsigned long SENSOR_INTERVAL_MS  = 2000UL;           // read sensors every 2 s
const unsigned long SCREEN_INTERVAL_MS  = 3000UL;           // change LCD page every 3 s
const unsigned long SMS_GAP_MS          = 30UL * 60UL * 1000UL;   // same alert at most every 30 min
const unsigned long STATUS_SMS_MS       = 12UL * 3600UL * 1000UL; // routine status every 12 h

// ---------------- State ----------------
int   soilValue     = 0;
float humidity      = NAN;
float temperature   = NAN;
float waterDistance = -1;     // cm from sensor to water, -1 = no reading
bool  pumpOn        = false;
bool  valveOpen     = false;

unsigned long lastSensorRead = 0;
unsigned long lastScreen     = 0;
unsigned long lastStatusSms  = 0;
int screenPage = 0;

// One timer per alert type so each one is rate-limited separately
enum Alert { ALERT_DRY, ALERT_TANK_LOW, ALERT_TANK_FULL, ALERT_SENSOR, ALERT_COUNT };
unsigned long lastAlert[ALERT_COUNT] = {0};
bool alertSentOnce[ALERT_COUNT] = {false};

// ---------------- Helpers ----------------
float readDistanceCm() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  // 30 ms timeout is about 5 m, far beyond the tank
  unsigned long duration = pulseIn(ECHO_PIN, HIGH, 30000UL);
  if (duration == 0) return -1;          // no echo
  return duration / 58.0;                // microseconds to cm (round trip)
}

int waterLevelPercent() {
  if (waterDistance < 0) return -1;
  float level = (TANK_HEIGHT_CM - waterDistance) / TANK_HEIGHT_CM * 100.0;
  if (level < 0) level = 0;
  if (level > 100) level = 100;
  return (int)level;
}

const char* soilStatus() {
  if (soilValue >= SOIL_DRY) return "Low";
  if (soilValue >= SOIL_WET) return "Medium";
  return "High";
}

void setPump(bool on) {
  pumpOn = on;
  digitalWrite(PUMP_RELAY, on ? HIGH : LOW);
}

void setValve(bool open) {
  valveOpen = open;
  digitalWrite(VALVE_RELAY, open ? HIGH : LOW);
}

void sendSms(const String& message) {
  sim800l.println("AT+CMGF=1");          // text mode
  delay(300);
  sim800l.print("AT+CMGS=\"");
  sim800l.print(FARMER_PHONE);
  sim800l.println("\"");
  delay(300);
  sim800l.print(message);
  delay(100);
  sim800l.write(26);                     // Ctrl+Z sends the message
  delay(3000);                           // give the module time to send
  Serial.print("SMS sent: ");
  Serial.println(message);
}

// Sends an alert unless the same alert went out less than SMS_GAP_MS ago
void alert(Alert type, const String& message) {
  unsigned long now = millis();
  if (!alertSentOnce[type] || now - lastAlert[type] >= SMS_GAP_MS) {
    sendSms(message);
    lastAlert[type] = now;
    alertSentOnce[type] = true;
  }
}

String statusReport() {
  String msg = "Farm status: soil moisture ";
  msg += soilStatus();
  msg += ", water level ";
  int level = waterLevelPercent();
  if (level < 0) msg += "unknown";
  else { msg += level; msg += "%"; }
  if (!isnan(humidity)) {
    msg += ", humidity ";
    msg += (int)humidity;
    msg += "%, temp ";
    msg += (int)temperature;
    msg += "C";
  }
  msg += valveOpen ? ", watering" : "";
  msg += pumpOn ? ", pumping" : "";
  return msg;
}

// ---------------- Control ----------------
void readSensors() {
  soilValue = analogRead(SOIL_PIN);

  float h = dht.readHumidity();
  float t = dht.readTemperature();
  if (!isnan(h) && !isnan(t)) {
    humidity = h;
    temperature = t;
  }

  waterDistance = readDistanceCm();
}

void controlTank() {
  if (waterDistance < 0) {
    setPump(false);   // no reading: don't run the pump blind
    alert(ALERT_SENSOR, "Alert: tank level sensor not responding. Pump stopped.");
    return;
  }

  if (!pumpOn && waterDistance > TANK_LOW_CM) {
    setPump(true);
    alert(ALERT_TANK_LOW, "Alert: water tank low. Pump switched on.");
  } else if (pumpOn && waterDistance < TANK_FULL_CM) {
    setPump(false);
    alert(ALERT_TANK_FULL, "Water tank full. Pump switched off.");
  }
  // Between 8 and 30 cm the pump keeps its current state
}

void controlIrrigation() {
  if (!valveOpen && soilValue >= SOIL_DRY) {
    setValve(true);
    alert(ALERT_DRY, "Alert: soil is dry. Watering started.");
  } else if (valveOpen && soilValue < SOIL_DRY) {
    setValve(false);
  }
}

// ---------------- Display ----------------
void showScreen() {
  lcd.clear();
  lcd.setCursor(0, 0);

  if (screenPage == 0) {
    lcd.print("Moisture: ");
    lcd.print(soilStatus());
    lcd.setCursor(0, 1);
    if (isnan(humidity)) {
      lcd.print("DHT11 no data");
    } else {
      lcd.print("H:");
      lcd.print((int)humidity);
      lcd.print("% T:");
      lcd.print((int)temperature);
      lcd.print((char)223);              // degree symbol
      lcd.print("C");
    }
  } else {
    if (waterDistance < 0)               lcd.print("Tank: no reading");
    else if (waterDistance > TANK_LOW_CM)  lcd.print("Tank low");
    else if (waterDistance < TANK_FULL_CM) lcd.print("Tank full");
    else                                   lcd.print("Tank OK");
    lcd.setCursor(0, 1);
    int level = waterLevelPercent();
    if (pumpOn)         lcd.print("Pumping...");
    else if (valveOpen) lcd.print("Watering...");
    else if (level >= 0) {
      lcd.print("Water lvl: ");
      lcd.print(level);
      lcd.print("%");
    }
  }
}

// ---------------- Setup and loop ----------------
void setup() {
  pinMode(SOIL_PIN, INPUT);
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(PUMP_RELAY, OUTPUT);
  pinMode(VALVE_RELAY, OUTPUT);
  setPump(false);
  setValve(false);

  Serial.begin(9600);
  sim800l.begin(9600);
  dht.begin();

  lcd.begin(16, 2);
  lcd.setCursor(0, 0);
  lcd.print("ARDUINO BASED");
  lcd.setCursor(0, 1);
  lcd.print("SMART FARM");
  delay(2000);

  // Give the SIM800L time to register on the network
  lcd.clear();
  lcd.print("Starting GSM...");
  delay(8000);
  sim800l.println("AT");
  delay(500);
  sim800l.println("AT+CMGF=1");
  delay(500);

  readSensors();
  sendSms("Irrigation system started. " + statusReport());
  lastStatusSms = millis();
}

void loop() {
  unsigned long now = millis();

  if (now - lastSensorRead >= SENSOR_INTERVAL_MS) {
    lastSensorRead = now;
    readSensors();
    controlTank();
    controlIrrigation();

    Serial.print("Soil: ");     Serial.print(soilValue);
    Serial.print("  Dist cm: "); Serial.print(waterDistance);
    Serial.print("  H: ");       Serial.print(humidity);
    Serial.print("  T: ");       Serial.print(temperature);
    Serial.print("  Pump: ");    Serial.print(pumpOn);
    Serial.print("  Valve: ");   Serial.println(valveOpen);
  }

  if (now - lastScreen >= SCREEN_INTERVAL_MS) {
    lastScreen = now;
    showScreen();
    screenPage = (screenPage + 1) % 2;
  }

  if (now - lastStatusSms >= STATUS_SMS_MS) {
    lastStatusSms = now;
    sendSms(statusReport());
  }

  // Pass any replies from the SIM800L to the Serial Monitor for debugging
  while (sim800l.available()) {
    Serial.write(sim800l.read());
  }
}
