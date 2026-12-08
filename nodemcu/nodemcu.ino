#include <WiFi.h>
#include <SoftwareSerial.h>
#include <esp32-hal-rgb-led.h>
#include <esp_arduino_version.h>
#include <time.h>
#include <Firebase_ESP_Client.h>
#include <addons/RTDBHelper.h>
#include "secrets.h"
// ================= 1. ตั้งค่า Wi-Fi และ Firebase =================
#define DATABASE_URL    "https://smart-pill-58c31-default-rtdb.asia-southeast1.firebasedatabase.app"

#define DEVICE_ID       "STATION_01"

// ESP32-S3 SoftwareSerial: GPIO5 (RX) <- STM32 PA9 (TX), GPIO4 (TX) -> PA10 (RX)
static constexpr int STM32_RX_PIN = 5;
static constexpr int STM32_TX_PIN = 4;
static constexpr int STM32_ALARM_INPUT_PIN = 17;
static constexpr int ONBOARD_RGB_LED_PIN = 48;
SoftwareSerial stmSerial;

FirebaseData fbdo;
FirebaseConfig config;
FirebaseAuth auth;

String rxBuffer = "";
String lastSchedCmd = "";
bool bootSynced = false;
bool scheduleSyncPending = false;
bool timeSyncPending = false;

unsigned long lastHeartbeatMs = 0;
unsigned long lastCommandPollMs = 0;
unsigned long lastSchedPollMs = 0;
unsigned long lastScheduleSyncAttemptMs = 0;
static int lastAlarmInputState = -1;

void setRgbLedColor(uint8_t redLevel, uint8_t greenLevel, uint8_t blueLevel) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  rgbLedWrite(ONBOARD_RGB_LED_PIN, redLevel, greenLevel, blueLevel);
#else
  neopixelWrite(ONBOARD_RGB_LED_PIN, redLevel, greenLevel, blueLevel);
#endif
}

void setAlarmIndicator(bool alarmActive) {
  setRgbLedColor(alarmActive ? 32U : 0U, 0U, 0U);
}

void updateAlarmIndicatorFromSTM32() {
  int inputState = digitalRead(STM32_ALARM_INPUT_PIN);
  if (inputState == lastAlarmInputState) return;

  lastAlarmInputState = inputState;
  bool alarmActive = (inputState == HIGH);
  setAlarmIndicator(alarmActive);
  Serial.println(alarmActive ? "[ALARM LED] on" : "[ALARM LED] off");
}

// ================= 2. ฟังก์ชันจัดการเวลา (UTC+7) =================
String getISOTimestamp() {
  time_t now = time(nullptr);
  struct tm* t = localtime(&now);
  char buf[32];
  snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02d+07:00",
           t->tm_year + 1900, t->tm_mon + 1, t->tm_mday,
           t->tm_hour, t->tm_min, t->tm_sec);
  return String(buf);
}

String getLocalDate() {
  time_t now = time(nullptr);
  struct tm* t = localtime(&now);
  char buf[16];
  snprintf(buf, sizeof(buf), "%04d-%02d-%02d",
           t->tm_year + 1900, t->tm_mon + 1, t->tm_mday);
  return String(buf);
}

String getLocalHHMMSS() {
  time_t now = time(nullptr);
  struct tm* t = localtime(&now);
  char buf[9];
  snprintf(buf, sizeof(buf), "%02d:%02d:%02d",
           t->tm_hour, t->tm_min, t->tm_sec);
  return String(buf);
}

// ================= 3. ฟังก์ชันคุยกับ STM32 =================
void sendToSTM32(const String& cmd) {
  stmSerial.print(cmd);
  stmSerial.print("\n");
  Serial.print("[To STM32] ");
  Serial.println(cmd);
}

bool syncSchedulesFromFirebase(bool forceSend);

// ================= 4. Upstream: STM32 -> Firebase =================
void handleSTM32Line(const String& line) {
  if (line.startsWith("ACK|TIME|")) {
    Serial.print("[STM32 ACK] Time sync accepted: ");
    Serial.println(line.substring(9));
    return;
  }
  if (line == "ACK|SCHED|UPDATED") {
    Serial.println("[STM32 ACK] Schedules updated");
    return;
  }
  if (line == "GET|TIME") {
    Serial.println("[STM32] Time sync requested");
    if (time(nullptr) > 100000) {
      sendToSTM32("TIME|" + getLocalHHMMSS());
      timeSyncPending = false;
    } else {
      timeSyncPending = true;
    }
    return;
  }
  if (line == "GET|SCHED") {
    Serial.println("[STM32] Schedule sync requested");
    scheduleSyncPending = !syncSchedulesFromFirebase(true);
    lastScheduleSyncAttemptMs = millis();
    return;
  }
  if (line.startsWith("NACK|")) {
    Serial.print("[STM32 NACK] ");
    Serial.println(line.substring(5));
    return;
  }

  Serial.print("[From STM32] ");
  Serial.println(line);

  if (!Firebase.ready()) {
    if (line.startsWith("DOSE|")) {
      Serial.println("[Firebase] Dose event not saved: Firebase not ready");
    }
    return;
  }

  if (line.startsWith("STATE|")) {
    String state = line.substring(6);
    Firebase.RTDB.setString(&fbdo, "devices/" DEVICE_ID "/alarm_state", state);

  } else if (line.startsWith("WATER|")) {
    bool waterOk = (line.substring(6) == "1");
    Firebase.RTDB.setBool(&fbdo, "devices/" DEVICE_ID "/water_ok", waterOk);

  } else if (line.startsWith("FILL|")) {
    bool filling = (line.substring(5) == "1");
    Firebase.RTDB.setBool(&fbdo, "devices/" DEVICE_ID "/water_filling", filling);

  } else if (line.startsWith("DOSE|")) {
    // รูปแบบ: DOSE|TAKEN_ON_TIME|08:00 หรือ DOSE|MISSED|08:00
    int secondPipe = line.indexOf('|', 5);
    if (secondPipe > 5) {
      String status = line.substring(5, secondPipe);
      String schedTime = line.substring(secondPipe + 1);

      FirebaseJson logJson;
      logJson.set("date", getLocalDate());
      logJson.set("scheduled_time", schedTime);
      logJson.set("status", status);
      logJson.set("actual_timestamp", (status == "TAKEN_ON_TIME") ? getISOTimestamp() : "");

      if (Firebase.RTDB.pushJSON(&fbdo, "dose_logs/" DEVICE_ID, &logJson)) {
        Serial.println("[Firebase] Dose event saved");
      } else {
        Serial.print("[Firebase] Dose event save failed: ");
        Serial.println(fbdo.errorReason());
      }
    } else {
      Serial.println("[ESP32] Invalid DOSE line");
    }
  }
}

void sendHeartbeat() {
  if (!Firebase.ready()) return;
  FirebaseJson hb;
  hb.set("status", "ONLINE");
  hb.set("last_seen", getISOTimestamp());
  Firebase.RTDB.updateNode(&fbdo, "devices/" DEVICE_ID, &hb);
}

// ================= 5. Downstream: Firebase -> STM32 =================
bool syncSchedulesFromFirebase(bool forceSend) {
  if (!Firebase.ready()) return false;

  String cmd = "SCHED|";
  if (Firebase.RTDB.getJSON(&fbdo, "schedules/" DEVICE_ID)) {
    FirebaseJson& json = fbdo.jsonObject();
    String times[16];
    int count = 0;

    size_t len = json.iteratorBegin();
    for (size_t i = 0; i < len && count < 16; i++) {
      int type = 0;
      String key, value;
      json.iteratorGet(i, type, key, value);

      FirebaseJson item;
      item.setJsonData(value);
      FirebaseJsonData enabledData, timeData;

      if (item.get(enabledData, "enabled") && enabledData.boolValue) {
        if (item.get(timeData, "time") && timeData.stringValue.length() == 5) {
          times[count++] = timeData.stringValue;
        }
      }
    }
    json.iteratorEnd();

    // เรียงเวลาจากน้อยไปมาก (HH:MM)
    for (int i = 0; i < count - 1; i++) {
      for (int j = i + 1; j < count; j++) {
        if (times[j] < times[i]) {
          String tmp = times[i];
          times[i] = times[j];
          times[j] = tmp;
        }
      }
    }

    // จำกัดสูงสุด 8 รายการตามกฎ STM32
    if (count > 8) count = 8;

    if (count == 0) {
      cmd += "NONE";
    } else {
      for (int i = 0; i < count; i++) {
        if (i > 0) cmd += ",";
        cmd += times[i];
      }
    }
  } else {
    String error = fbdo.errorReason();
    if (error == "path not exist") {
      cmd += "NONE";
    } else {
      Serial.print("[Firebase] Schedule read failed: ");
      Serial.println(error);
      return false;
    }
  }

  if (forceSend || cmd != lastSchedCmd) {
    lastSchedCmd = cmd;
    sendToSTM32(cmd);
  }
  return true;
}

void pollFillCommand() {
  if (!Firebase.ready()) return;
  if (Firebase.RTDB.getBool(&fbdo, "commands/" DEVICE_ID "/fill")) {
    if (fbdo.boolData()) {
      sendToSTM32("FILL|1");
      Firebase.RTDB.setBool(&fbdo, "commands/" DEVICE_ID "/fill", false);
    }
  }
}

// ================= 6. Setup & Loop =================
void setup() {
  Serial.begin(115200);
  Serial.print("\x1b[2J\x1b[H");
  pinMode(STM32_ALARM_INPUT_PIN, INPUT_PULLDOWN);
  setAlarmIndicator(false);
  stmSerial.begin(9600, SWSERIAL_8N1, STM32_RX_PIN, STM32_TX_PIN);

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("Connecting to Wi-Fi");
  while (WiFi.status() != WL_CONNECTED) {
    updateAlarmIndicatorFromSTM32();
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWi-Fi Connected!");

  // ตั้งเวลา NTP โซนไทย (UTC+7)
  configTime(7 * 3600, 0, "pool.ntp.org", "time.nist.gov");

  // ตั้งค่าเชื่อมต่อ Firebase
  config.api_key = API_KEY;
  config.database_url = DATABASE_URL;
  if (Firebase.signUp(&config, &auth, "", "")) {
    Serial.println("[Firebase] Anonymous sign-up successful");
  } else {
    Serial.print("[Firebase] Anonymous sign-up failed: ");
    Serial.println(config.signer.signupError.message.c_str());
  }
  Firebase.begin(&config, &auth);
  Firebase.reconnectWiFi(true);
}

void loop() {
  updateAlarmIndicatorFromSTM32();
  unsigned long nowMs = millis();

  // 1. ซิงก์ครั้งแรกหลังได้เวลา NTP และต่อ Firebase ติด
  if (!bootSynced && Firebase.ready() && time(nullptr) > 100000) {
    sendToSTM32("TIME|" + getLocalHHMMSS());
    timeSyncPending = false;
    delay(200);
    syncSchedulesFromFirebase(true);
    delay(200);
    sendToSTM32("SYNC");
    sendHeartbeat();
    lastHeartbeatMs = nowMs;
    bootSynced = true;
  }

  // 2. รับข้อมูลจาก STM32 ตลอดเวลา
  while (stmSerial.available()) {
    char c = (char)stmSerial.read();
    if (c == '\n' || c == '\r') {
      if (rxBuffer.length() > 0) {
        handleSTM32Line(rxBuffer);
        rxBuffer = "";
      }
    } else {
      rxBuffer += c;
    }
  }

  if (timeSyncPending && time(nullptr) > 100000) {
    sendToSTM32("TIME|" + getLocalHHMMSS());
    timeSyncPending = false;
  }

  if (scheduleSyncPending &&
      millis() - lastScheduleSyncAttemptMs >= 2000UL) {
    lastScheduleSyncAttemptMs = millis();
    scheduleSyncPending = !syncSchedulesFromFirebase(true);
  }

  // 3. งานตามรอบเวลา (Heartbeat 30s, เช็กปุ่มเติมน้ำ 2s, เช็กตารางยา 5s)
  if (bootSynced) {
    if (nowMs - lastHeartbeatMs >= 30000UL) {
      lastHeartbeatMs = nowMs;
      sendHeartbeat();
    }
    if (nowMs - lastCommandPollMs >= 2000UL) {
      lastCommandPollMs = nowMs;
      pollFillCommand();
    }
    if (nowMs - lastSchedPollMs >= 5000UL) {
      lastSchedPollMs = nowMs;
      syncSchedulesFromFirebase(false);
    }
  }
}