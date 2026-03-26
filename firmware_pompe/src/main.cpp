/**
 * Module Pompe - Réception CMD LoRa, pilotage relais vanne/pompe, envoi CMD_ACK.
 * ID d'usine = 4 derniers octets de la MAC. Failsafe 30 min sans PING/CMD.
 * Capteur pression 0,5–4,5 V / 150 PSI sur ADC (GPIO7), pont 5 V → 3,3 V.
 */
#include <Arduino.h>
#include <esp_wifi.h>
#include <heltec_unofficial.h>
#include "config.h"
#include "lora_hal.h"
#include "lora_protocol.h"

static uint32_t g_myFactoryId = 0;
static bool g_valveAOpen = false;
static bool g_valveBOpen = false;
static bool g_pumpOn = false;
static unsigned long g_pumpStartMs = 0;
static uint16_t g_minutesToday = 0;
static unsigned long g_lastActivitySend = 0;
static unsigned long g_lastMessageFromMother = 0;
/** Remontée plus fréquente pour afficher rapidement la pression côté site. */
static const unsigned long ACTIVITY_SEND_INTERVAL_MS = 5000;
static unsigned long g_lastDisplayUpdate = 0;
static const unsigned long DISPLAY_UPDATE_INTERVAL_MS = 500;
static unsigned long g_lastPressureSampleMs = 0;
static const unsigned long PRESSURE_SAMPLE_INTERVAL_MS = 100;
static bool g_displayReady = false;
static uint32_t g_rxCount = 0;
static float g_lastRSSI = 0;
static bool g_loraOk = false;
static float g_pressurePsi = 0.f;

/** ADC mesure la tension après pont : V_adc = V_capteur * (3,3/5). */
static float adcVoltsToPsi(float v_adc) {
  float v_sensor = v_adc * (PRESSURE_SENSOR_VMAX / PRESSURE_ADC_VREF);
  float span = PRESSURE_VOLT_FULL - PRESSURE_VOLT_ZERO;
  float psi_raw = (v_sensor - PRESSURE_VOLT_ZERO) / span * PRESSURE_PSI_FULL;
  float psi = (psi_raw - PRESSURE_CAL_ZERO_RAW_PSI) * PRESSURE_CAL_SPAN_SCALE;
  if (psi < 0.f) psi = 0.f;
  if (psi > PRESSURE_PSI_FULL) psi = PRESSURE_PSI_FULL;
  return psi;
}

static void samplePressurePsi() {
  uint32_t sum_mv = 0;
  const int n = 32;
  for (int i = 0; i < n; i++) sum_mv += analogReadMilliVolts(GPIO_PRESSURE_ADC);
  float v_adc = (sum_mv / (float)n) / 1000.0f;
  g_pressurePsi = adcVoltsToPsi(v_adc);
}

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
  {
    char vline[24];
    snprintf(vline, sizeof(vline), "A:%s B:%s",
             g_valveAOpen ? "ON" : "off", g_valveBOpen ? "ON" : "off");
    display.drawString(64, 36, vline);
  }
  {
    char minLine[40];
    snprintf(minLine, sizeof(minLine), "P:%.1fPSI RX:%lu M:%u",
             g_pressurePsi, (unsigned long)g_rxCount, (unsigned)g_minutesToday);
    display.drawString(0, 48, minLine);
  }
  display.display();
#endif
}

/** Relais actif bas : vanne ouverte -> LOW, fermée -> HIGH */
static void setValveA(bool open) {
  g_valveAOpen = open;
  digitalWrite(GPIO_VALVE_A, open ? LOW : HIGH);
  updateDisplay();
}

static void setValveB(bool open) {
  g_valveBOpen = open;
  digitalWrite(GPIO_VALVE_B, open ? LOW : HIGH);
  updateDisplay();
}

/** Anciennes commandes 0/1 : les deux vannes ensemble */
static void setBothValves(bool open) {
  g_valveAOpen = open;
  g_valveBOpen = open;
  digitalWrite(GPIO_VALVE_A, open ? LOW : HIGH);
  digitalWrite(GPIO_VALVE_B, open ? LOW : HIGH);
  updateDisplay();
}

void setPump(bool on) {
  if (g_pumpOn && !on) {
    unsigned long runMs = millis() - g_pumpStartMs;
    g_minutesToday += (uint16_t)(runMs / 60000);
  }
  g_pumpOn = on;
  if (on) g_pumpStartMs = millis();
  digitalWrite(GPIO_PUMP, on ? LOW : HIGH);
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
  samplePressurePsi();
  uint32_t centi = (uint32_t)(g_pressurePsi * 100.0f + 0.5f);
  if (centi > 65535U) centi = 65535U;
  PumpActivityPayload p = { g_minutesToday, (uint16_t)centi };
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

  pinMode(GPIO_VALVE_A, OUTPUT);
  pinMode(GPIO_VALVE_B, OUTPUT);
  pinMode(GPIO_PUMP, OUTPUT);
  pinMode(GPIO_PRESSURE_ADC, INPUT);
  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);
  Serial.printf("Pressure ADC: GPIO %d (ADC1_CH6, board pin 18)\n", GPIO_PRESSURE_ADC);
  setBothValves(false);
  setPump(false);

  g_myFactoryId = getFactoryIdFromMac();
  if (g_myFactoryId == 0) {
    Serial.println("ERR: no MAC");
  }
  g_lastMessageFromMother = millis();

  loraHalInit(LORA_BAND);
  // Check if LoRa initialized (will print errors if not)
  g_loraOk = true;  // lora_hal prints errors internally
  // Force un premier envoi pression dès le boot (sinon attente de l'intervalle).
  g_lastActivitySend = millis() - ACTIVITY_SEND_INTERVAL_MS;
  sendPumpActivityIfDue();
  updateDisplay();
  Serial.printf("Module Pompe OK factoryId=0x%08lX\n", (unsigned long)g_myFactoryId);
}

void loop() {
  heltec_loop();

  if (g_lastPressureSampleMs == 0 || (millis() - g_lastPressureSampleMs >= PRESSURE_SAMPLE_INTERVAL_MS)) {
    g_lastPressureSampleMs = millis();
    samplePressurePsi();
  }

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
    case LORA_CMD_VALVE_CLOSE:
      setBothValves(false);
      Serial.println("-> VALVE CLOSE (A+B)");
      break;
    case LORA_CMD_VALVE_OPEN:
      setBothValves(true);
      Serial.println("-> VALVE OPEN (A+B)");
      break;
    case LORA_CMD_VALVE_A_CLOSE:
      setValveA(false);
      Serial.println("-> VALVE A CLOSE");
      break;
    case LORA_CMD_VALVE_A_OPEN:
      setValveA(true);
      Serial.println("-> VALVE A OPEN");
      break;
    case LORA_CMD_VALVE_B_CLOSE:
      setValveB(false);
      Serial.println("-> VALVE B CLOSE");
      break;
    case LORA_CMD_VALVE_B_OPEN:
      setValveB(true);
      Serial.println("-> VALVE B OPEN");
      break;
    case LORA_CMD_PUMP_OFF:
      setPump(false);
      Serial.println("-> PUMP OFF");
      break;
    case LORA_CMD_PUMP_ON:
      setPump(true);
      Serial.println("-> PUMP ON");
      break;
    default:
      ok = false;
      Serial.println("-> UNKNOWN CMD");
      break;
  }
  sendCmdAck(ok ? LORA_ACK_CONFIRMED : LORA_ACK_FAILED);
  Serial.printf("ACK sent: %s\n", ok ? "CONFIRMED" : "FAILED");

  sendPumpActivityIfDue();
  delay(10);
}
