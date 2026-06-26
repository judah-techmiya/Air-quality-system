#include <WiFi.h>
#include <HTTPClient.h>
#include <DHT.h>
#include <LiquidCrystal_I2C.h>

LiquidCrystal_I2C lcd(0x27, 16, 2);

const char* WIFI_SSID = "IT solutions";
const char* WIFI_PASS = "Python@786";
const char* THINGSPEAK_API_KEY = "XVKDKO3XFGZGTY24";
const char* THINGSPEAK_HOST = "http://api.thingspeak.com";

// MQ Sensor Pins
#define MQ4_PIN 34     // Methane (CH4) MQ-4
#define MQ3_PIN 35     // Propane/Butane MQ-3
#define MQ7_PIN 32     // Carbon Monoxide (CO) MQ-7
#define MQ2_PIN 33     // LPG / Smoke / Hydrogen MQ-2

#define DHT_PIN 4
#define DHT_TYPE DHT11
DHT dht(DHT_PIN, DHT_TYPE);

// LEDs and Buzzer
int ledsAQ[] = {19,18,13,12,14,27,26,25};
int totalAQLEDs = 8;
#define TEMP_LED 23
#define HUM_LED 2
#define BUZZER_PIN 15

// Base calibration values (adjust after calibration)
float base_MQ4 = 2000, base_MQ3 = 3000, base_MQ7 = 5000, base_MQ2 = 4000;
float aq_ema = 50;
float alpha = 0.15;

unsigned long lastThingSpeak = 0;
unsigned long lastDisplaySwitch = 0;

int currentPage = 0;
const int DISPLAY_PAGES = 5;
const unsigned long PAGE_INTERVAL = 2000;

// -------------------- Helper Functions --------------------
String getGasStatus(float raw, float base, String type) {
  float diff = raw - base;
  if (type == "CO") { // MQ7
    if (diff <= 500) return "LOW";
    if (diff <= 1500) return "MED";
    return "HIGH";
  } else {
    if (diff <= 800) return "LOW";
    if (diff <= 1800) return "MED";
    return "HIGH";
  }
}

void setAQBar(float aqi) {
  int ledsToLight = map((int)aqi, 0, 100, 0, totalAQLEDs);
  for (int i = 0; i < totalAQLEDs; i++)
    digitalWrite(ledsAQ[i], i < ledsToLight ? HIGH : LOW);
  if (aqi > 70) tone(BUZZER_PIN, 1500, 200);
}

String getAirStatus(float aqi) {
  if (aqi <= 25) return "Excellent";
  if (aqi <= 50) return "Good";
  if (aqi <= 75) return "Moderate";
  return "Dangerous";
}

void sendToThingSpeak(float mq4, float mq3, float mq7, float mq2, float temp, float hum, float aqi,
                      String st3, String st4, String st7, String st2) {
  
  String url = String(THINGSPEAK_HOST) + "/update?api_key=" + THINGSPEAK_API_KEY +
    "&field1=" + (int)mq4 +
    "&field2=" + (int)mq3 +
    "&field3=" + (int)mq7 +
    "&field4=" + (int)mq2 +
    "&field5=" + temp +
    "&field6=" + hum +
    "&field7=" + (int)aqi +
    "&field8=" + st2; // MQ2 gas status
  
  HTTPClient http;
  http.begin(url);
  http.GET();
  http.end();
}

// -------------------- Setup --------------------
void setup() {
  Serial.begin(115200);
  dht.begin();
  lcd.init();
  lcd.backlight();
  lcd.clear();
  lcd.print("Air Quality sys");
  delay(1200);

  for (int i = 0; i < totalAQLEDs; i++) pinMode(ledsAQ[i], OUTPUT);
  pinMode(TEMP_LED, OUTPUT);
  pinMode(HUM_LED, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\n✅ WiFi Connected!");
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP());
}

// -------------------- Main Loop --------------------
void loop() {
  // Read raw sensor values
  float mq4 = analogRead(MQ4_PIN);
  float mq3 = analogRead(MQ3_PIN);
  float mq7 = analogRead(MQ7_PIN);
  float mq2 = analogRead(MQ2_PIN);
  float temp = dht.readTemperature();
  float hum = dht.readHumidity();

  // AQI weighted estimate (based on relative importance)
  float n4 = (mq4 - base_MQ4) / (4095.0 - base_MQ4) * 100;
  float n3 = (mq3 - base_MQ3) / (4095.0 - base_MQ3) * 100;
  float n7 = (mq7 - base_MQ7) / (4095.0 - base_MQ7) * 100;
  float n2 = (mq2 - base_MQ2) / (4095.0 - base_MQ2) * 100;
  n4 = constrain(n4, 0, 100);
  n3 = constrain(n3, 0, 100);
  n7 = constrain(n7, 0, 100);
  n2 = constrain(n2, 0, 100);

  float aqi = (0.4*n2 + 0.3*n7 + 0.2*n4 + 0.1*n3);
  aq_ema = alpha * aqi + (1 - alpha) * aq_ema;

  // Gas condition levels (based on raw readings)
  String st3 = getGasStatus(mq3, base_MQ3, ""); 
  String st4 = getGasStatus(mq4, base_MQ4, "");
  String st7 = getGasStatus(mq7, base_MQ7, "CO");
  String st2 = getGasStatus(mq2, base_MQ2, "");

  // Update LEDs and buzzer
  setAQBar(aq_ema);

  // ---------------- Serial Monitor Output ----------------
  Serial.println("=====================================");
  Serial.println("🌫️  Air Quality System Readings (Raw Values)");
  Serial.print("Methane (MQ4): "); Serial.print(mq4, 0); Serial.print("  -> "); Serial.println(st4);
  Serial.print("Propane/Butane (MQ3): "); Serial.print(mq3, 0); Serial.print("  -> "); Serial.println(st3);
  Serial.print("CO Gas (MQ7): "); Serial.print(mq7, 0); Serial.print("  -> "); Serial.println(st7);
  Serial.print("LPG/Smoke (MQ2): "); Serial.print(mq2, 0); Serial.print("  -> "); Serial.println(st2);
  Serial.print("Temperature: "); Serial.print(temp, 1); Serial.println(" °C");
  Serial.print("Humidity: "); Serial.print(hum, 1); Serial.println(" %");
  Serial.print("AQI: "); Serial.print(aq_ema, 1); Serial.print(" -> "); Serial.println(getAirStatus(aq_ema));
  Serial.println("=====================================\n");

  // Send data to ThingSpeak every 15 seconds
  if (millis() - lastThingSpeak >= 15000) {
    lastThingSpeak = millis();
    if (WiFi.status() == WL_CONNECTED)
      sendToThingSpeak(mq4, mq3, mq7, mq2, temp, hum, aq_ema, st3, st4, st7, st2);
  }

  // ---- LCD Page Display ----
  if (millis() - lastDisplaySwitch > PAGE_INTERVAL) {
    lastDisplaySwitch = millis();
    currentPage = (currentPage + 1) % DISPLAY_PAGES;
    lcd.clear();

    switch (currentPage) {
      case 0:
        lcd.setCursor(0,0); lcd.print("AQI:");
        lcd.print((int)aq_ema);
        lcd.print(" ");
        lcd.print(getAirStatus(aq_ema).substring(0,3));
        lcd.setCursor(0,1);
        lcd.print(temp,1); lcd.print("C ");
        lcd.print(hum,0); lcd.print("%");
      break;

      case 1:
        lcd.setCursor(0,0); lcd.print("Methane (MQ4):");
        lcd.setCursor(0,1); lcd.print((int)mq4); lcd.print(" "); lcd.print(st4);
      break;

      case 2:
        lcd.setCursor(0,0); lcd.print("Propane/Butane:");
        lcd.setCursor(0,1); lcd.print((int)mq3); lcd.print(" "); lcd.print(st3);
      break;

      case 3:
        lcd.setCursor(0,0); lcd.print("CO Gas (MQ7):");
        lcd.setCursor(0,1); lcd.print((int)mq7); lcd.print(" "); lcd.print(st7);
      break;

      case 4:
        lcd.setCursor(0,0); lcd.print("LPG/Smoke (MQ2):");
        lcd.setCursor(0,1); lcd.print((int)mq2); lcd.print(" "); lcd.print(st2);
      break;
    }
  }

  delay(500);
}
