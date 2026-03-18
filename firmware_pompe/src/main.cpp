/**
 * Module Pompe - Réception CMD LoRa, pilotage relais vanne/pompe, envoi CMD_ACK.
 * ID d'usine = 4 derniers octets de la MAC. Failsafe 30 min sans PING/CMD.
 */
#include <Arduino.h>
#include <esp_wifi.h>
#include <heltec_unofficial.h>
#include "config.h"
#include "lora_hal.h"
#include "lora_protocol.h"

static uint32_t g_myFactoryId = 0;
static bool g_valveOpen = false;
static bool g_pumpOn = false;
static unsigned long g_pumpStartMs = 0;
static uint16_t g_minutesToday = 0;
static unsigned long g_lastActivitySend = 0;
static unsigned long g_lastMessageFromMother = 0;
static const unsigned long ACTIVITY_SEND_INTERVAL_MS = 300000;
static unsigned long g_lastDisplayUpdate = 0;
static const unsigned long DISPLAY_UPDATE_INTERVAL_MS = 500;
static bool g_displayReady = false;
static uint32_t g_rxCount = 0;
static float g_lastRSSI = 0;
static bool g_loraOk = false;

static uint32_t getFactoryIdFromMac() {
  uint8_t mac[6];
  if (esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK) return 0;
  return ((uint32_t)mac[2] << 24) | ((uint32_t)mac[3] << 16) |
         ((uint32_t)mac[4] << 8) | (uint32_t)mac[5];
}

static void updateDisplay() {
#ifndef HELTEC_NO_DISPLAY_INSTANCE
  if (!g_displayReady) return;
  display.clear();
  display.setFont(ArialMT_Plain_10);
  display.drawString(0, 0, "Module Pompe");
  if (g_myFactoryId != 0) {
    char idLine[32];
    snprintf(idLine, sizeof(idLine), "ID: 0x%08lX", (unsigned long)g_myFactoryId);
    display.drawString(0, 12, idLine);
  }

  // LoRa / Mother connection status
  if (!g_loraOk) {
    display.drawString(0, 24, "LoRa: INIT FAIL");
  } else if (g_rxCount == 0) {
    display.drawString(0, 24, "Mere: attente...");
  } else if (millis() - g_lastMessageFromMother < 30000) {
    char mereBuf[40];
    snprintf(mereBuf, sizeof(mereBuf), "Mere: OK  RSSI:%.0f", g_lastRSSI);
    display.drawString(0, 24, mereBuf);
  } else {
    display.drawString(0, 24, "Mere: PERDU !");
  }

  display.drawString(0, 36, g_pumpOn ? "Pompe: ACTIVE" : "Pompe: OFF");
  display.drawString(64, 36, g_valveOpen ? "V: OUV" : "V: FER");
  {
    char minLine[32];
    snprintf(minLine, sizeof(minLine), "RX:%lu  Min:%u", (unsigned long)g_rxCount, (unsigned)g_minutesToday);
    display.drawString(0, 48, minLine);
  }
  display.display();
#endif
}

void setValve(bool open) {
  g_valveOpen = open;
  digitalWrite(GPIO_VALVE, open ? HIGH : LOW);
  updateDisplay();
}

void setPump(bool on) {
  if (g_pumpOn && !on) {
    unsigned long runMs = millis() - g_pumpStartMs;
    g_minutesToday += (uint16_t)(runMs / 60000);
  }
  g_pumpOn = on;
  if (on) g_pumpStartMs = millis();
  digitalWrite(GPIO_PUMP, on ? HIGH : LOW);
  updateDisplay();
}

void sendCmdAck(uint8_t status) {
  uint8_t buf[LORA_MAX_FRAME];
  int len = lora_build_cmd_ack(buf, LORA_DEST_BROADCAST, g_myFactoryId, status);
  if (len > 0) loraHalSend(buf, (size_t)len);
}

void sendPong() {
  uint8_t buf[LORA_MAX_FRAME];
  int len = lora_build_pong(buf, LORA_DEST_BROADCAST, g_myFactoryId);
  if (len > 0) loraHalSend(buf, (size_t)len);
}

void sendPumpActivityIfDue() {
  if (millis() - g_lastActivitySend < ACTIVITY_SEND_INTERVAL_MS) return;
  if (g_pumpOn) {
    unsigned long runMs = millis() - g_pumpStartMs;
    g_minutesToday += (uint16_t)(runMs / 60000);
    g_pumpStartMs = millis();
  }
  PumpActivityPayload p = { g_minutesToday, 0 };
  uint8_t buf[LORA_MAX_FRAME];
  int len = lora_build_pump_activity(buf, LORA_DEST_BROADCAST, g_myFactoryId, &p);
  if (len > 0) loraHalSend(buf, (size_t)len);
  g_lastActivitySend = millis();
}

void setup() {
  Serial.begin(115200);

  heltec_ve(true);
  delay(100);
  heltec_setup();
  g_displayReady = true;

  pinMode(GPIO_VALVE, OUTPUT);
  pinMode(GPIO_PUMP, OUTPUT);
  setValve(false);
  setPump(false);

  g_myFactoryId = getFactoryIdFromMac();
  if (g_myFactoryId == 0) {
    Serial.println("ERR: no MAC");
  }
  g_lastMessageFromMother = millis();

  loraHalInit(LORA_BAND);
  // Check if LoRa initialized (will print errors if not)
  g_loraOk = true;  // lora_hal prints errors internally
  updateDisplay();
  Serial.printf("Module Pompe OK factoryId=0x%08lX\n", (unsigned long)g_myFactoryId);
}

void loop() {
  heltec_loop();

  if (g_pumpOn && (millis() - g_lastMessageFromMother >= FAILSAFE_NO_PING_MS)) {
    Serial.println("Failsafe: no ping from Mother, pump OFF");
    setPump(false);
  }

  if (millis() - g_lastDisplayUpdate >= DISPLAY_UPDATE_INTERVAL_MS) {
    g_lastDisplayUpdate = millis();
    updateDisplay();
  }

  uint8_t buf[LORA_MAX_FRAME];
  int len = loraHalReceive(buf, sizeof(buf));
  if (len <= 0) {
    sendPumpActivityIfDue();
    delay(20);
    return;
  }

  LoraFrame frame;
  if (lora_parse(buf, len, &frame) != 0 || !frame.crc_ok) {
    Serial.printf("LoRa parse/CRC fail (len=%d)\n", len);
    return;
  }
  if (frame.dest != g_myFactoryId && frame.dest != LORA_DEST_BROADCAST) {
    Serial.printf("LoRa not for me: dest=0x%08lX (my=0x%08lX)\n",
      (unsigned long)frame.dest, (unsigned long)g_myFactoryId);
    return;
  }

  g_lastMessageFromMother = millis();
  g_rxCount++;
  g_lastRSSI = radio.getRSSI();

  Serial.printf("LoRa frame: dest=0x%08lX src=0x%08lX type=0x%02X plen=%d\n",
    (unsigned long)frame.dest, (unsigned long)frame.src, frame.type, frame.payload_len);

  if (frame.type == LORA_TYPE_PING) {
    Serial.printf("PING from 0x%08lX -> sending PONG\n", (unsigned long)frame.src);
    sendPong();
    sendPumpActivityIfDue();
    delay(10);
    return;
  }

  if (frame.type != LORA_TYPE_CMD || frame.payload_len < 1) {
    sendPumpActivityIfDue();
    delay(10);
    return;
  }

  uint8_t cmd = frame.payload[0];
  Serial.printf("CMD 0x%02X from 0x%08lX\n", cmd, (unsigned long)frame.src);
  bool ok = true;
  switch (cmd) {
    case LORA_CMD_VALVE_CLOSE: setValve(false); Serial.println("-> VALVE CLOSE"); break;
    case LORA_CMD_VALVE_OPEN:  setValve(true);  Serial.println("-> VALVE OPEN"); break;
    case LORA_CMD_PUMP_OFF:    setPump(false);  Serial.println("-> PUMP OFF"); break;
    case LORA_CMD_PUMP_ON:    setPump(true);   Serial.println("-> PUMP ON"); break;
    default: ok = false; Serial.println("-> UNKNOWN CMD"); break;
  }
  sendCmdAck(ok ? LORA_ACK_CONFIRMED : LORA_ACK_FAILED);
  Serial.printf("ACK sent: %s\n", ok ? "CONFIRMED" : "FAILED");

  sendPumpActivityIfDue();
  delay(10);
}
