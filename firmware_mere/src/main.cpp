/**
 * Module Mère - Heltec WiFi LoRa 32 V3 (CeresAnalytics V2 Plug & Play)
 * Pont Firebase <-> LoRa. Pas d'auth : gateways/MERE-{MAC}/commands|sensors|status|pumpActivity.
 */
#define ARDUINO_heltec_wifi_32_lora_V3
#include <Arduino.h>
#include <cctype>
#include <cstring>
#include <ctime>
#include <WiFi.h>
#include <Firebase_ESP_Client.h>
#include <heltec_unofficial.h>

#include "config.h"
#include "lora_protocol.h"
#include "provisioning.h"

/* ── LoRa HAL ── */
static volatile bool g_loraRxFlag = false;
static bool g_loraInitOk = false;

static void IRAM_ATTR loraRxISR() {
  g_loraRxFlag = true;
}

static void loraHalInit(long frequencyHz) {
  float freqMHz = (float)frequencyHz / 1000000.0f;
  // Heltec V3: TCXO 1.6V, DC-DC regulator
  int state = radio.begin(freqMHz, 125.0, 9, 7, 0x12, 22, 8, 1.6, false);
  if (state != RADIOLIB_ERR_NONE) {
    Serial.printf("!!! LoRa begin FAILED: %d\n", state);
    display.clear();
    display.drawString(0, 0, "LoRa ERREUR");
    char errBuf[32];
    snprintf(errBuf, sizeof(errBuf), "Code: %d", state);
    display.drawString(0, 14, errBuf);
    display.drawString(0, 28, "Verifiez le materiel");
    display.display();
    g_loraInitOk = false;
    return;
  }
  Serial.printf("LoRa OK: %.1f MHz, BW125, SF9, CR4/7, 22dBm\n", freqMHz);
  radio.setDio1Action(loraRxISR);
  state = radio.startReceive();
  if (state != RADIOLIB_ERR_NONE) {
    Serial.printf("!!! startReceive FAILED: %d\n", state);
  }
  g_loraInitOk = true;
}

static bool loraHalSend(const uint8_t* buf, size_t len) {
  if (!buf || len == 0 || !g_loraInitOk) return false;
  int state = radio.transmit(const_cast<uint8_t*>(buf), len);
  // Re-arm receive: startReceive clears IRQ, then clear false flag, then re-attach ISR
  radio.startReceive();
  g_loraRxFlag = false;
  radio.setDio1Action(loraRxISR);
  if (state != RADIOLIB_ERR_NONE) {
    Serial.printf("LoRa TX ERR: %d\n", state);
    return false;
  }
  Serial.printf("LoRa TX OK (%d bytes)\n", (int)len);
  return true;
}

static int loraHalReceive(uint8_t* buf, size_t maxLen) {
  if (!buf || maxLen == 0 || !g_loraInitOk) return 0;
  if (!g_loraRxFlag) return 0;
  g_loraRxFlag = false;
  size_t len = radio.getPacketLength();
  if (len == 0 || len > maxLen) {
    radio.startReceive();
    return 0;
  }
  int state = radio.readData(buf, len);
  radio.startReceive();
  if (state != RADIOLIB_ERR_NONE) {
    Serial.printf("LoRa readData ERR: %d\n", state);
    return 0;
  }
  float rssi = radio.getRSSI();
  Serial.printf("LoRa RX: %d bytes, RSSI=%.1f\n", (int)len, rssi);
  return (int)len;
}

/* ── LoRa link test ── */
static unsigned long g_lastTestPingMs = 0;
static unsigned long g_lastPongMs = 0;
static uint32_t g_testPingCount = 0;
static uint32_t g_testPongCount = 0;
static float g_lastPongRSSI = 0;
static const unsigned long TEST_PING_INTERVAL_MS = 10000;

FirebaseData stream;
FirebaseData fbdo;
FirebaseConfig config;
FirebaseAuth auth;

static String g_gatewayPath;
static volatile bool g_commandsChanged = false;
static unsigned long g_lastPingMs = 0;
static unsigned long g_lastSeenWriteMs = 0;
static const unsigned long LASTSEEN_WRITE_INTERVAL_MS = 30000;
static bool g_timeSynced = false;
static unsigned long g_lastClockSyncAttemptMs = 0;
static const unsigned long CLOCK_SYNC_RETRY_MS = 10 * 60 * 1000;

static struct {
  String dest;
  String commandId;
  String type;
  String valveSlot;
  uint32_t destFactoryId;
  unsigned long sentAt;
  int retries;
} g_pendingCmd;
static bool g_hasPendingCmd = false;

static String g_pumpOnDests[MAX_PUMPS_ON];
static int g_numPumpOn = 0;

static uint32_t parseHexFromDest(const char* dest) {
  if (!dest) return 0;
  const char* p = strchr(dest, '-');
  if (!p || (p - dest) < 4) return 0;
  p++;
  uint32_t v = 0;
  for (int i = 0; i < 8 && p[i]; i++) {
    char c = p[i];
    if (c >= '0' && c <= '9') v = (v << 4) | (c - '0');
    else if (c >= 'A' && c <= 'F') v = (v << 4) | (c - 'A' + 10);
    else if (c >= 'a' && c <= 'f') v = (v << 4) | (c - 'a' + 10);
    else return 0;
  }
  return v;
}

static void srcToDeviceId(uint32_t src, char* outChamp, char* outPompe, size_t cap) {
  if (outChamp && cap >= 14) snprintf(outChamp, cap, "CHAMP-%08X", (unsigned int)src);
  if (outPompe && cap >= 14) snprintf(outPompe, cap, "POMPE-%08X", (unsigned int)src);
}

static bool isEpochSane(time_t nowSec) {
  return nowSec > 1700000000;  // ~Nov 2023
}

static bool syncClockIfNeeded(bool force) {
  if (g_timeSynced && !force) return true;
  unsigned long nowMs = millis();
  if (!force && nowMs - g_lastClockSyncAttemptMs < CLOCK_SYNC_RETRY_MS) return g_timeSynced;
  g_lastClockSyncAttemptMs = nowMs;
  configTime(0, 0, "pool.ntp.org", "time.google.com", "time.windows.com");
  unsigned long start = millis();
  while (millis() - start < 12000) {
    time_t nowSec = time(nullptr);
    if (isEpochSane(nowSec)) {
      g_timeSynced = true;
      Serial.printf("NTP OK epoch=%lu\n", (unsigned long)nowSec);
      return true;
    }
    heltec_delay(200);
  }
  g_timeSynced = false;
  Serial.println("NTP sync timeout; fallback clock in use.");
  return false;
}

static uint64_t nowEpochMs() {
  time_t nowSec = time(nullptr);
  if (isEpochSane(nowSec)) {
    g_timeSynced = true;
    return (uint64_t)nowSec * 1000ULL + (uint64_t)(millis() % 1000UL);
  }
  // Fallback conservateur: garde la monotonie en attendant la sync NTP.
  return (uint64_t)millis();
}

static bool formatIsoDateFromEpochMs(uint64_t epochMs, char out[11]) {
  if (!out) return false;
  time_t sec = (time_t)(epochMs / 1000ULL);
  struct tm tmUtc;
  if (gmtime_r(&sec, &tmUtc) == nullptr) return false;
  snprintf(out, 11, "%04d-%02d-%02d", tmUtc.tm_year + 1900, tmUtc.tm_mon + 1, tmUtc.tm_mday);
  return true;
}

/** valveSlot: "A", "B", "AB" ou vide — sinon commande « les deux vannes » (0/1). */
static int valveSlotKind(const char* s) {
  if (!s || !s[0]) return 0;
  char u0 = (char)toupper((unsigned char)s[0]);
  char u1 = s[1] ? (char)toupper((unsigned char)s[1]) : 0;
  if (u0 == 'A' && u1 == 'B') return 3;
  if (u0 == 'A' && u1 == 0) return 1;
  if (u0 == 'B' && u1 == 0) return 2;
  return 0;
}

uint8_t commandTypeToLora(const char* type, const char* valveSlot) {
  if (!type) return 0xFF;
  if (strcmp(type, "PUMP_OFF") == 0) return LORA_CMD_PUMP_OFF;
  if (strcmp(type, "PUMP_ON") == 0) return LORA_CMD_PUMP_ON;

  int sk = valveSlotKind(valveSlot);
  if (strcmp(type, "VALVE_OPEN") == 0) {
    if (sk == 1) return LORA_CMD_VALVE_A_OPEN;
    if (sk == 2) return LORA_CMD_VALVE_B_OPEN;
    return LORA_CMD_VALVE_OPEN;
  }
  if (strcmp(type, "VALVE_CLOSE") == 0) {
    if (sk == 1) return LORA_CMD_VALVE_A_CLOSE;
    if (sk == 2) return LORA_CMD_VALVE_B_CLOSE;
    return LORA_CMD_VALVE_CLOSE;
  }
  return 0xFF;
}

void streamCallback(FirebaseStream data) {
  (void)data;
  g_commandsChanged = true;
}

void streamTimeoutCallback(bool timeout) {
  if (timeout) Serial.println("Stream timeout");
}

static void setPumpOnInRam(const String& dest, bool on) {
  int i = 0;
  for (; i < g_numPumpOn; i++)
    if (g_pumpOnDests[i] == dest) break;
  if (on) {
    if (i >= g_numPumpOn && g_numPumpOn < MAX_PUMPS_ON) {
      g_pumpOnDests[g_numPumpOn++] = dest;
    }
  } else {
    if (i < g_numPumpOn) {
      g_pumpOnDests[i] = g_pumpOnDests[--g_numPumpOn];
    }
  }
}

void processPendingCommands() {
  if (!g_commandsChanged || g_gatewayPath.length() == 0 || g_hasPendingCmd) return;

  String path = g_gatewayPath + "/commands/current";
  if (!Firebase.RTDB.getJSON(&fbdo, path.c_str()) || fbdo.dataType() != "json") {
    Serial.println("commands/current: getJSON failed");
    g_commandsChanged = false;
    return;
  }

  g_commandsChanged = false;

  FirebaseJson json = fbdo.jsonObject();
  FirebaseJsonData data;
  json.get(data, "status");
  String status = data.stringValue;
  json.get(data, "type");
  String type = data.stringValue;
  json.get(data, "dest");
  String dest = data.stringValue;
  json.get(data, "id");
  String cmdId = data.stringValue;
  json.get(data, "valveSlot");
  String valveSlot = data.stringValue;

  dest.trim();
  type.trim();

  if (status != "pending" || type.length() == 0 || dest.length() < 10) return;

  uint32_t destId = parseHexFromDest(dest.c_str());
  if (destId == 0) {
    Serial.printf("Command rejected: invalid dest (need POMPE-XXXXXXXX or CHAMP-XXXXXXXX): \"%s\"\n",
      dest.c_str());
    Firebase.RTDB.setString(&fbdo, (path + "/status").c_str(), "failed");
    return;
  }

  uint8_t loraCmd = commandTypeToLora(type.c_str(), valveSlot.c_str());
  if (loraCmd == 0xFF) {
    Serial.printf("Command rejected: unknown type \"%s\"\n", type.c_str());
    Firebase.RTDB.setString(&fbdo, (path + "/status").c_str(), "failed");
    return;
  }

  Serial.printf("Command queued: dest=0x%08lX (%s) type=%s slot=\"%s\" lora=0x%02X\n",
    (unsigned long)destId, dest.c_str(), type.c_str(), valveSlot.c_str(), (unsigned)loraCmd);

  g_hasPendingCmd = true;
  g_pendingCmd.dest = dest;
  g_pendingCmd.commandId = cmdId;
  g_pendingCmd.type = type;
  g_pendingCmd.valveSlot = valveSlot;
  g_pendingCmd.destFactoryId = destId;
  g_pendingCmd.sentAt = 0;
  g_pendingCmd.retries = 0;
}

void sendPendingCommandLoRa() {
  if (!g_hasPendingCmd) return;

  uint8_t loraCmd = commandTypeToLora(g_pendingCmd.type.c_str(), g_pendingCmd.valveSlot.c_str());
  if (loraCmd == 0xFF) return;

  uint8_t buf[LORA_MAX_FRAME];
  int len = lora_build_cmd(buf, g_pendingCmd.destFactoryId, LORA_DEST_BROADCAST, loraCmd);
  if (len <= 0) return;

  if (g_pendingCmd.sentAt == 0 || (millis() - g_pendingCmd.sentAt >= CMD_RETRY_MS)) {
    loraHalSend(buf, (size_t)len);
    g_pendingCmd.sentAt = millis();
    g_pendingCmd.retries++;
    Serial.printf("CMD sent to %s type %s lora=0x%02X (retry %d)\n",
      g_pendingCmd.dest.c_str(), g_pendingCmd.type.c_str(), (unsigned)loraCmd, g_pendingCmd.retries);
  }

  if (g_pendingCmd.retries > CMD_RETRIES) {
    String path = g_gatewayPath + "/commands/current/status";
    Firebase.RTDB.setString(&fbdo, path.c_str(), "failed");
    g_hasPendingCmd = false;
    Serial.println("CMD failed (timeout)");
  }
}

void confirmCommand(const char* status) {
  if (!g_hasPendingCmd) return;
  String path = g_gatewayPath + "/commands/current/status";
  Firebase.RTDB.setString(&fbdo, path.c_str(), status);
  if (strcmp(status, "confirmed") == 0) {
    if (g_pendingCmd.type == "PUMP_ON") setPumpOnInRam(g_pendingCmd.dest, true);
    else if (g_pendingCmd.type == "PUMP_OFF") setPumpOnInRam(g_pendingCmd.dest, false);
    String statePath = g_gatewayPath + "/status/" + g_pendingCmd.dest;
    bool pumpOn = false, valveOpen = false, valveAOpen = false, valveBOpen = false;
    String stateFull = statePath;
    if (Firebase.RTDB.getJSON(&fbdo, stateFull.c_str()) && fbdo.dataType() == "json") {
      FirebaseJson j = fbdo.jsonObject();
      FirebaseJsonData data;
      j.get(data, "pumpOn"); pumpOn = data.boolValue;
      j.get(data, "valveOpen"); valveOpen = data.boolValue;
      j.get(data, "valveAOpen"); valveAOpen = data.boolValue;
      j.get(data, "valveBOpen"); valveBOpen = data.boolValue;
      if (!valveAOpen && valveOpen) valveAOpen = true;
      if (!valveBOpen && valveOpen) valveBOpen = true;
    }
    if (g_pendingCmd.type == "PUMP_ON") pumpOn = true;
    else if (g_pendingCmd.type == "PUMP_OFF") pumpOn = false;
    else if (g_pendingCmd.type == "VALVE_OPEN") {
      if (g_pendingCmd.valveSlot == "A") valveAOpen = true;
      else if (g_pendingCmd.valveSlot == "B") valveBOpen = true;
      else { valveAOpen = true; valveBOpen = true; }
    } else if (g_pendingCmd.type == "VALVE_CLOSE") {
      if (g_pendingCmd.valveSlot == "A") valveAOpen = false;
      else if (g_pendingCmd.valveSlot == "B") valveBOpen = false;
      else { valveAOpen = false; valveBOpen = false; }
    }
    valveOpen = valveAOpen || valveBOpen;
    Firebase.RTDB.setBool(&fbdo, (statePath + "/pumpOn").c_str(), pumpOn);
    Firebase.RTDB.setBool(&fbdo, (statePath + "/valveOpen").c_str(), valveOpen);
    Firebase.RTDB.setBool(&fbdo, (statePath + "/valveAOpen").c_str(), valveAOpen);
    Firebase.RTDB.setBool(&fbdo, (statePath + "/valveBOpen").c_str(), valveBOpen);
    Firebase.RTDB.setDouble(&fbdo, (statePath + "/lastSeen").c_str(), (double)nowEpochMs());
  }
  g_hasPendingCmd = false;
}

void sendPingToPumpsWithPumpOn() {
  for (int i = 0; i < g_numPumpOn; i++) {
    uint32_t destId = parseHexFromDest(g_pumpOnDests[i].c_str());
    if (destId == 0) continue;
    uint8_t buf[LORA_MAX_FRAME];
    int len = lora_build_ping(buf, destId, LORA_DEST_BROADCAST);
    if (len > 0) loraHalSend(buf, (size_t)len);
  }
}

void sendTestBroadcastPing() {
  uint8_t buf[LORA_MAX_FRAME];
  int len = lora_build_ping(buf, LORA_DEST_BROADCAST, LORA_DEST_BROADCAST);
  if (len > 0 && loraHalSend(buf, (size_t)len)) {
    g_testPingCount++;
    Serial.printf("BROADCAST PING #%lu sent\n", (unsigned long)g_testPingCount);
  }
}

void processLoraReceived() {
  uint8_t buf[LORA_MAX_FRAME];
  int len = loraHalReceive(buf, sizeof(buf));
  if (len <= 0) return;

  LoraFrame frame;
  if (lora_parse(buf, len, &frame) != 0) {
    Serial.printf("LoRa parse FAIL (len=%d)\n", len);
    return;
  }
  if (!frame.crc_ok) {
    Serial.printf("LoRa CRC FAIL src=0x%08lX type=0x%02X\n",
      (unsigned long)frame.src, frame.type);
    return;
  }

  Serial.printf("LoRa FRAME OK: dest=0x%08lX src=0x%08lX type=0x%02X plen=%d\n",
    (unsigned long)frame.dest, (unsigned long)frame.src, frame.type, frame.payload_len);

  if (frame.dest != LORA_DEST_BROADCAST) return;

  char champId[16], pompeId[16];
  srcToDeviceId(frame.src, champId, pompeId, sizeof(champId));

  switch (frame.type) {
    case LORA_TYPE_CMD_ACK: {
      Serial.printf("CMD_ACK from %s status=%d\n", pompeId,
        frame.payload_len >= 1 ? frame.payload[0] : -1);
      if (frame.payload_len >= 1 && g_hasPendingCmd && g_pendingCmd.destFactoryId == frame.src) {
        confirmCommand(frame.payload[0] == LORA_ACK_CONFIRMED ? "confirmed" : "failed");
      } else if (g_hasPendingCmd && frame.payload_len >= 1) {
        Serial.printf("CMD_ACK ignored: waiting for src=0x%08lX (%s) got src=0x%08lX\n",
          (unsigned long)g_pendingCmd.destFactoryId, g_pendingCmd.dest.c_str(),
          (unsigned long)frame.src);
      }
      break;
    }
    case LORA_TYPE_SENSOR_DATA: {
      if (frame.payload_len < 11) break;
      SensorDataPayload s;
      memset(&s, 0, sizeof(s));
      {
        size_t n = (size_t)frame.payload_len;
        if (n > sizeof(s)) n = sizeof(s);
        memcpy(&s, frame.payload, n);
      }
      if (frame.payload_len < (int)sizeof(SensorDataPayload)) {
        s.gps_fix = 0;
        s.lat_e7 = 0;
        s.lng_e7 = 0;
        s.reserved_pad = 0;
      }
      Serial.printf("SENSOR from %s hum=%d bat=%d gps=%u\n", champId, s.humidity, s.battery,
                    (unsigned)s.gps_fix);
      uint64_t ts = nowEpochMs();
      String path = g_gatewayPath + "/sensors/" + String(champId);
      Firebase.RTDB.setDouble(&fbdo, (path + "/timestamp").c_str(), (double)ts);
      Firebase.RTDB.setFloat(&fbdo, (path + "/humidity").c_str(), (float)s.humidity / 10.0f);
      Firebase.RTDB.setInt(&fbdo, (path + "/battery").c_str(), s.battery);
      Firebase.RTDB.setInt(&fbdo, (path + "/tension_cb").c_str(), s.tension_cb);
      Firebase.RTDB.setFloat(&fbdo, (path + "/humidity_10cm").c_str(), (float)s.humidity_10cm / 10.0f);
      Firebase.RTDB.setFloat(&fbdo, (path + "/humidity_30cm").c_str(), (float)s.humidity_30cm / 10.0f);
      if (s.gps_fix) {
        Firebase.RTDB.setDouble(&fbdo, (path + "/lat").c_str(), (double)s.lat_e7 / 1.0e7);
        Firebase.RTDB.setDouble(&fbdo, (path + "/lng").c_str(), (double)s.lng_e7 / 1.0e7);
      }
      String statusPath = g_gatewayPath + "/status/" + String(champId);
      Firebase.RTDB.setDouble(&fbdo, (statusPath + "/lastSeen").c_str(), (double)ts);
      break;
    }
    case LORA_TYPE_PUMP_ACTIVITY: {
      if (frame.payload_len >= PUMP_ACTIVITY_PAYLOAD_LEN) {
        PumpActivityPayload p;
        memcpy(&p, frame.payload, PUMP_ACTIVITY_PAYLOAD_LEN);
        float pressurePsi = (float)p.pressure_centi_psi / 100.0f;
        Serial.printf("PUMP_ACTIVITY from %s min=%d P=%.2f PSI\n", pompeId, p.minutes_today, pressurePsi);
        uint64_t ts = nowEpochMs();
        char date[11];
        if (!formatIsoDateFromEpochMs(ts, date)) {
          strcpy(date, "1970-01-01");
        }
        String path = g_gatewayPath + "/pumpActivity/" + String(pompeId) + "/" + String(date);
        Firebase.RTDB.setInt(&fbdo, (path + "/minutes").c_str(), p.minutes_today);
        Firebase.RTDB.setFloat(&fbdo, (path + "/pressurePsi").c_str(), pressurePsi);
        String stPump = g_gatewayPath + "/status/" + String(pompeId);
        Firebase.RTDB.setFloat(&fbdo, (stPump + "/pressurePsi").c_str(), pressurePsi);
        Firebase.RTDB.setDouble(&fbdo, (stPump + "/lastSeen").c_str(), (double)ts);
      }
      break;
    }
    case LORA_TYPE_PONG: {
      g_testPongCount++;
      g_lastPongMs = millis();
      g_lastPongRSSI = radio.getRSSI();
      Serial.printf("PONG from %s (0x%08lX) RSSI=%.1f  [%lu/%lu]\n",
        pompeId, (unsigned long)frame.src, g_lastPongRSSI,
        (unsigned long)g_testPongCount, (unsigned long)g_testPingCount);
      String path = g_gatewayPath + "/status/" + String(pompeId) + "/lastSeen";
      Firebase.RTDB.setDouble(&fbdo, path.c_str(), (double)nowEpochMs());
      break;
    }
    default:
      Serial.printf("Unknown type 0x%02X from 0x%08lX\n", frame.type, (unsigned long)frame.src);
      break;
  }
}

void updateMereOled() {
  display.clear();
  display.setFont(ArialMT_Plain_10);
  display.drawString(0, 0, "Mere: " + getGatewayId());

  display.drawString(0, 14, WiFi.status() == WL_CONNECTED ? "WiFi: OK" : "WiFi: PERDU");
  display.drawString(64, 14, Firebase.ready() ? "FB: OK" : "FB: ERR");

  // LoRa: juste OK tant qu'on reçoit des pongs, sinon rien
  if (!g_loraInitOk) {
    display.drawString(0, 28, "LoRa: ERREUR");
  } else if (g_testPongCount > 0 && (millis() - g_lastPongMs < 30000)) {
    display.drawString(0, 28, "LoRa: OK");
  } else {
    display.drawString(0, 28, "LoRa: ...");
  }

  display.display();
}

void setup() {
  heltec_ve(true);
  delay(10);
  heltec_setup();

  Serial.begin(115200);
  display.clear();
  display.drawString(0, 0, "Module Mere");
  display.display();

  ProvisioningData prov;
  if (!provisioningLoad(prov)) {
    Serial.println("Pas de config: portail 192.168.4.1");
    provisioningRunPortal();
    return;
  }

  display.drawString(0, 14, "WiFi...");
  display.display();
  WiFi.begin(prov.wifiSsid.c_str(), prov.wifiPass.c_str());
  unsigned long wifiStart = millis();
  while (WiFi.status() != WL_CONNECTED) {
    heltec_delay(300);
    Serial.print(".");
    if (millis() - wifiStart > 20000) {
      Serial.println("WiFi timeout - relancez le portail (effacer NVS ou reflasher).");
      display.drawString(0, 35, "WiFi timeout");
      display.display();
      for (;;) heltec_delay(1000);
    }
  }
  display.drawString(0, 28, "WiFi OK");
  display.display();
  heltec_delay(1000);
  syncClockIfNeeded(true);

  display.drawString(0, 42, "Firebase...");
  display.display();

  g_gatewayPath = "gateways/" + getGatewayId();
  config.api_key = FIREBASE_API_KEY;
  config.database_url = FIREBASE_DATABASE_URL;
  Firebase.reconnectWiFi(true);

  /* La librairie Firebase-ESP-Client exige un token pour que ready() soit true.
   * Connexion anonyme (email/mot de passe vides) : activez "Anonymous" dans
   * Firebase Console > Authentication > Sign-in method. */
  if (!Firebase.signUp(&config, &auth, "", "")) {
    Serial.print("Firebase signUp (anonymous) failed: ");
    Serial.println(config.signer.signupError.message.c_str());
    display.drawString(0, 50, "Firebase FAIL");
    display.display();
    for (;;) heltec_delay(1000);
  }
  Firebase.begin(&config, &auth);
  unsigned long fbWait = millis();
  while (!Firebase.ready()) {
    heltec_delay(100);
    if (millis() - fbWait > 15000) {
      Serial.println("Firebase token timeout");
      display.drawString(0, 50, "Firebase FAIL");
      display.display();
      for (;;) heltec_delay(1000);
    }
  }
  Serial.println("Firebase OK path=" + g_gatewayPath);

  stream.setBSSLBufferSize(4096, 1024);
  stream.keepAlive(5, 5, 1);
  String streamPath = g_gatewayPath + "/commands";
  if (!Firebase.RTDB.beginStream(&stream, streamPath.c_str()))
    Serial.println("Stream error: " + stream.errorReason());
  Firebase.RTDB.setStreamCallback(&stream, streamCallback, streamTimeoutCallback);

  loraHalInit(LORA_BAND);
  display.drawString(0, 50, "LoRa OK");
  display.display();
  heltec_delay(500);

  g_lastPingMs = millis();
  String path = g_gatewayPath + "/lastSeen";
  if (!Firebase.RTDB.setTimestamp(&fbdo, path.c_str())) {
    Serial.println("lastSeen write FAIL: " + fbdo.errorReason());
    display.drawString(0, 54, "lastSeen ERR");
    display.display();
  }
  g_lastSeenWriteMs = millis();

  display.clear();
  display.drawString(0, 0, "Passerelle OK");
  display.drawString(0, 14, "ID: " + getGatewayId());
  display.drawString(0, 28, "Saisir cet ID sur le site");
  display.drawString(0, 42, "Matériel > Ajouter passerelle");
  display.display();
}

void loop() {
  heltec_loop();

  // LoRa test ping broadcast every 10s (even without Firebase)
  if (g_loraInitOk && (millis() - g_lastTestPingMs >= TEST_PING_INTERVAL_MS)) {
    sendTestBroadcastPing();
    g_lastTestPingMs = millis();
  }

  // Always try to receive LoRa
  processLoraReceived();

  // Update OLED every 500ms
  static unsigned long lastOled = 0;
  if (millis() - lastOled >= 500) {
    updateMereOled();
    lastOled = millis();
  }

  if (!Firebase.ready()) { heltec_delay(100); return; }

  processPendingCommands();
  sendPendingCommandLoRa();

  if (millis() - g_lastPingMs >= PING_INTERVAL_MS) {
    sendPingToPumpsWithPumpOn();
    g_lastPingMs = millis();
  }

  if (millis() - g_lastSeenWriteMs >= LASTSEEN_WRITE_INTERVAL_MS) {
    String path = g_gatewayPath + "/lastSeen";
    if (!Firebase.RTDB.setTimestamp(&fbdo, path.c_str())) {
      Serial.println("lastSeen write FAIL: " + fbdo.errorReason());
    }
    g_lastSeenWriteMs = millis();
  }

  if (!g_timeSynced) {
    syncClockIfNeeded(false);
  }

  heltec_delay(50);
}
