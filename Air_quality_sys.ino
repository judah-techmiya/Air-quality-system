#define BLYNK_TEMPLATE_ID "TMPL3Cq2FnJ6D"
#define BLYNK_TEMPLATE_NAME "Air Quality System"
#define BLYNK_AUTH_TOKEN "f-T-FlajrYF2IwpUR2HNFUIGLNehIXHo"

#include <WiFi.h>
#include <HTTPClient.h>
#include <BlynkSimpleEsp32.h>
#include <DHT.h>

// ----------------- CONFIG - FILL THESE -----------------
const char* WIFI_SSID = "IT solutions";
const char* WIFI_PASS = "Python@786";

const char* THINGSPEAK_API_KEY = "PILGUQPV1Y5N3VXW";
// -------------------------------------------------------

// ThingSpeak endpoint
const char* THINGSPEAK_HOST = "http://api.thingspeak.com";


// ThingSpeak and Blynk send intervals
const unsigned long THINGSPEAK_INTERVAL_MS = 15UL * 1000UL; // 15s
const unsigned long WIFI_RECONNECT_MS = 10UL * 1000UL;      // 10s

// --------- PIN CONFIG ----------
#define MQ4_PIN 34
#define MQ3_PIN 35
#define MQ9_PIN 32
#define MQ135_PIN 33

#define DHT_PIN 4
#define DHT_TYPE DHT11
DHT dht(DHT_PIN, DHT_TYPE);

// LED Bar -> 2 Red, 2 Yellow, 2 Green, 2 Blue (in order)
int ledsAQ[] = {19, 18, 13, 12, 14, 27, 26, 25};
int totalAQLEDs = 8;

// Temp & Hum indicator LEDs
#define TEMP_LED 23
#define HUM_LED 22

#define BUZZER_PIN 15

// Calibration baseline (set after warm-up)
float base_MQ4 = 2000;
float base_MQ3 = 3000;
float base_MQ9 = 4000;
float base_MQ135 = 5000;

// smoothing
float aq_ema = 0;
float alpha = 0.15;

// WiFi helpers
unsigned long lastWifiCheck = 0;
unsigned long lastThingSpeak = 0;

// forward declarations
float normalize(float raw, float base);
void setAQBar(float aqi);
String getAirStatus(float aqi);
void sendToThingSpeak(float mq4, float mq3, float mq9, float mq135, float temp, float hum, float aqi);
void ensureWiFi();

void setup() {
  Serial.begin(115200);
  delay(100);
  Serial.println();
  Serial.println("=== Advanced Air Quality Monitor ===");

  dht.begin();

  // LED pins
  for (int i = 0; i < totalAQLEDs; ++i) pinMode(ledsAQ[i], OUTPUT);
  pinMode(TEMP_LED, OUTPUT);
  pinMode(HUM_LED, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  // start WiFi and Blynk
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(100);
  Serial.printf("Connecting to WiFi '%s'...\n", WIFI_SSID);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  // initialize Blynk (legacy)
  Blynk.begin(BLYNK_AUTH_TOKEN, WIFI_SSID, WIFI_PASS);

  lastWifiCheck = millis();
  lastThingSpeak = 0;
}

void loop() {
  // Keep Blynk running (will reconnect automatically if possible)
  Blynk.run();

  // Ensure WiFi connectivity with backoff
  ensureWiFi();

  // Read sensors
  float mq4 = (float)analogRead(MQ4_PIN);
  float mq3 = (float)analogRead(MQ3_PIN);
  float mq9 = (float)analogRead(MQ9_PIN);
  float mq135 = (float)analogRead(MQ135_PIN);

  float temp = dht.readTemperature();
  float hum  = dht.readHumidity();

  // Normalize values (0..100)
  float n4 = normalize(mq4, base_MQ4);
  float n3 = normalize(mq3, base_MQ3);
  float n9 = normalize(mq9, base_MQ9);
  float n135 = normalize(mq135, base_MQ135);

  // Weighted AQ score (0..100)
  float aq_score = (0.40 * n135 + 0.30 * n9 + 0.20 * n4 + 0.10 * n3);
  float aqi = aq_score;
  aq_ema = (alpha * aqi) + ((1.0 - alpha) * aq_ema);

  // Update LEDs & Buzzer
  setAQBar(aq_ema);

  // Temp/Humidity indicator LEDs
  if (!isnan(temp) && temp > 30.0) digitalWrite(TEMP_LED, HIGH);
  else digitalWrite(TEMP_LED, LOW);

  if (!isnan(hum) && hum > 60.0) digitalWrite(HUM_LED, HIGH);
  else digitalWrite(HUM_LED, LOW);

  // Serial debug
  Serial.println();
  Serial.println("===== SENSOR VALUES =====");
  Serial.printf("MQ4: %.0f   MQ3: %.0f   MQ9: %.0f   MQ135: %.0f\n", mq4, mq3, mq9, mq135);
  Serial.println("===== ENVIRONMENT =====");
  if (!isnan(temp)) Serial.printf("Temp: %.2f C   ", temp); else Serial.print("Temp: N/A   ");
  if (!isnan(hum))  Serial.printf("Hum: %.2f %%\n", hum); else Serial.println("Hum: N/A");
  Serial.println("===== AIR QUALITY =====");
  Serial.printf("AQ Index: %.2f  (EMA)\n", aq_ema);
  Serial.printf("Status: %s\n", getAirStatus(aq_ema).c_str());

  // Send to ThingSpeak periodically
  unsigned long now = millis();
  if (now - lastThingSpeak >= THINGSPEAK_INTERVAL_MS) {
    lastThingSpeak = now;
    // Send only if WiFi connected
    if (WiFi.status() == WL_CONNECTED) {
      sendToThingSpeak(mq4, mq3, mq9, mq135, temp, hum, aq_ema);
    } else {
      Serial.println("[ThingSpeak] Skipped: WiFi not connected");
    }
  }

  // Send to Blynk (virtual pins) every loop (Blynk.run() handles timing)
  // Virtual pin mapping example: V1..V7
  Blynk.virtualWrite(V1, mq4);     // MQ4 raw
  Blynk.virtualWrite(V2, mq3);     // MQ3 raw
  Blynk.virtualWrite(V3, mq9);     // MQ9 raw
  Blynk.virtualWrite(V4, mq135);   // MQ135 raw
  if (!isnan(temp)) Blynk.virtualWrite(V5, temp);
  if (!isnan(hum))  Blynk.virtualWrite(V6, hum);
  Blynk.virtualWrite(V7, aq_ema);  // AQI

  delay(900); // small delay to keep loop responsive
}

// ----------------- helper functions -----------------

float normalize(float raw, float base) {
  float norm = (raw - base) / (4095.0 - base);
  if (norm < 0) norm = 0;
  if (norm > 1) norm = 1;
  return norm * 100.0;
}

void setAQBar(float aqi) {
  int ledsToLight = map((int)round(aqi), 0, 100, 0, totalAQLEDs);
  for (int i = 0; i < totalAQLEDs; ++i) {
    digitalWrite(ledsAQ[i], (i < ledsToLight) ? HIGH : LOW);
  }
  // Buzzer if very dangerous
  if (aqi >= 95.0) {
    tone(BUZZER_PIN, 1500, 250);
  }
}

String getAirStatus(float aqi) {
  if (aqi <= 25.0) return String("Excellent (PURE)");
  if (aqi <= 50.0) return String("Good");
  if (aqi <= 75.0) return String("Moderate");
  return String("Dangerous ⚠️");
}

void ensureWiFi() {
  unsigned long now = millis();
  // basic check every WIFI_RECONNECT_MS
  if (now - lastWifiCheck < WIFI_RECONNECT_MS) return;
  lastWifiCheck = now;

  if (WiFi.status() == WL_CONNECTED) {
    // all good
    return;
  }

  Serial.println("[WiFi] Not connected. Attempting reconnect...");
  WiFi.disconnect();
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - start) < 8000) {
    delay(250);
    Serial.print(".");
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\n[WiFi] Reconnected. IP: " + WiFi.localIP().toString());
    // re-init Blynk connection
    Blynk.disconnect();
    Blynk.begin(BLYNK_AUTH_TOKEN, WIFI_SSID, WIFI_PASS);
  } else {
    Serial.println("\n[WiFi] Reconnect failed.");
  }
}

void sendToThingSpeak(float mq4, float mq3, float mq9, float mq135, float temp, float hum, float aqi) {
  // Build URL: http://api.thingspeak.com/update?api_key=KEY&field1=..&field2=..
  String url = String(THINGSPEAK_HOST) + "/update?api_key=" + THINGSPEAK_API_KEY;
  url += "&field1=" + String((int)mq4);
  url += "&field2=" + String((int)mq3);
  url += "&field3=" + String((int)mq9);
  url += "&field4=" + String((int)mq135);
  // optional fields
  if (!isnan(temp)) url += "&field5=" + String(temp);
  if (!isnan(hum))  url += "&field6=" + String(hum);
  url += "&field7=" + String((int)aqi);

  HTTPClient http;
  http.begin(url); // HTTP
  int httpCode = http.GET();
  if (httpCode > 0) {
    String payload = http.getString();
    Serial.printf("[ThingSpeak] HTTP %d Response: %s\n", httpCode, payload.c_str());
  } else {
    Serial.printf("[ThingSpeak] Failed, error: %d\n", httpCode);
  }
  http.end();
}
