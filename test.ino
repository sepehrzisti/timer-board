#include <Wire.h>
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <LittleFS.h>

// ================= WIFI & API =================
#define WIFI_SSID     "Galaxy A20s1975"
#define WIFI_PASSWORD "123123123"

#define DJANGO_URL "https://django-iy5t4l.chbk.dev/api/sensor/"

// ================= SENSOR =====================
#define SENSOR_PIN A0
#define SENSOR_INTERVAL 3000

#define NUM_SAMPLES 300
#define AVG_COUNT 50
#define THRESHOLD_P2P 0.03
#define VCC 5.0
#define ADC_MAX 1023

// ================= LOGGING ====================
#define LOG_SUCCESS(msg) Serial.println(msg)
#define LOG_STATUS(msg)  Serial.println(msg)

// ================= STATE ======================
unsigned long lastCheck = 0;
unsigned long lastStateChange = 0;
int sensor_state = LOW;

bool wifiWasConnected = false;

// =================================================
// ================= FILE STORAGE ===================
// =================================================
void saveOfflineData(int state, unsigned long duration) {

  StaticJsonDocument<128> doc;
  doc["state"] = state;
  doc["duration"] = duration;

  File file = LittleFS.open("/offline.txt", "a");
  if (!file) return;

  serializeJson(doc, file);
  file.println();
  file.close();
}

// =================================================
// ================= SENSOR READ ===================
// =================================================
int readP2PSensor() {

  float sum = 0;

  for (int j = 0; j < AVG_COUNT; j++) {

    float vMin = VCC;
    float vMax = 0;

    for (int i = 0; i < NUM_SAMPLES; i++) {
      float v = analogRead(SENSOR_PIN) * VCC / ADC_MAX;
      if (v < vMin) vMin = v;
      if (v > vMax) vMax = v;
    }

    sum += (vMax - vMin);
    yield();
  }

  return ((sum / AVG_COUNT) > THRESHOLD_P2P) ? HIGH : LOW;
}

// =================================================
// ================= HTTP SEND =====================
// =================================================
bool sendToDjango(int state, unsigned long duration) {

  if (WiFi.status() != WL_CONNECTED)
    return false;

  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient https;
  if (!https.begin(client, DJANGO_URL))
    return false;

  https.addHeader("Content-Type", "application/json");

  StaticJsonDocument<128> doc;
  doc["state"] = state;
  doc["duration"] = duration;

  String payload;
  serializeJson(doc, payload);

  int httpCode = https.POST(payload);
  https.end();

  if (httpCode == 200 || httpCode == 201) {
    LOG_SUCCESS("SEND OK");
    return true;
  }

  return false;
}

// =================================================
// ================= ONLINE / OFFLINE LOG =========
// =================================================
void logOnlineOffline(bool online) {

  static bool lastState = false;

  if (online != lastState) {
    LOG_STATUS(online ? "ONLINE" : "OFFLINE");
    lastState = online;
  }
}

// =================================================
// ================= SYNC OFFLINE =================
// =================================================
void sendOfflineData() {

  if (!LittleFS.exists("/offline.txt")) return;

  File file = LittleFS.open("/offline.txt", "r");
  if (!file || file.size() == 0) {
    file.close();
    LittleFS.remove("/offline.txt");
    return;
  }

  File temp = LittleFS.open("/temp.txt", "w");

  while (file.available()) {

    String line = file.readStringUntil('\n');

    StaticJsonDocument<128> doc;
    if (deserializeJson(doc, line)) continue;

    int state = doc["state"];
    unsigned long duration = doc["duration"];

    if (!sendToDjango(state, duration)) {
      serializeJson(doc, temp);
      temp.println();
    }
  }

  file.close();
  temp.close();

  LittleFS.remove("/offline.txt");
  LittleFS.rename("/temp.txt", "/offline.txt");
}

// =================================================
// ================= SETUP =========================
// =================================================
void setup() {

  Serial.begin(115200);

  if (!LittleFS.begin()) {
    while (1);
  }

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) {
    delay(300);
  }

  lastStateChange = millis();
}

// =================================================
// ================= LOOP ==========================
// =================================================
void loop() {

  bool wifiNow = (WiFi.status() == WL_CONNECTED);

  // ✅ سینک فقط لحظه reconnect
  if (wifiNow && !wifiWasConnected) {
    sendOfflineData();
  }
  wifiWasConnected = wifiNow;

  if (millis() - lastCheck >= SENSOR_INTERVAL) {

    lastCheck = millis();
    int currentState = readP2PSensor();

    if (currentState != sensor_state) {

      unsigned long duration =
        (millis() - lastStateChange) / 1000;

      lastStateChange = millis();
      sensor_state = currentState;

      int invertedState = !sensor_state;

      bool sent = sendToDjango(invertedState, duration);

      // ✅ لاگ وضعیت فقط هنگام تغییر
      logOnlineOffline(sent);

      if (!sent) {
        saveOfflineData(invertedState, duration);
      }
    }
  }
}
