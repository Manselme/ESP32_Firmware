/**
 * Module Champ - Lecture capteurs, envoi SENSOR_DATA vers la Mère (LoRa).
 * Pilotage pompe sur GPIO_PUMP : LOW = marche, HIGH = arrêt (relais actif bas).
 * Prototypage : pas de deep sleep, écran allumé en permanence.
 */
#include <Arduino.h>
#include <esp_wifi.h>
#include <heltec_unofficial.h>
#include <TinyGPSPlus.h>
#include "config.h"
#include "lora_hal.h"
#include "lora_protocol.h"
#include "sensors.h"

static uint32_t getFactoryIdFromMac() {
  uint8_t mac[6];
  if (esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK) return 0;
  return ((uint32_t)mac[2] << 24) | ((uint32_t)mac[3] << 16) |
         ((uint32_t)mac[4] << 8) | (uint32_t)mac[5];
}

static uint32_t s_factoryId = 0;
static bool g_pumpOn = false;
static unsigned long g_lastMessageFromMother = 0;
static unsigned long g_lastSensorMs = 0;

static HardwareSerial g_gpsSerial(1);
static TinyGPSPlus g_gps;
static unsigned long g_lastGpsDisplayMs = 0;
static const unsigned long GPS_DISPLAY_INTERVAL_MS = 1000;
static uint32_t g_gpsRxBytes = 0;
static unsigned long g_lastGpsByteMs = 0;
static bool g_printedNmeaPreview = false;

static void gpsInit() {
  g_gpsSerial.begin(GPS_BAUD, SERIAL_8N1, GPIO_GPS_RX, GPIO_GPS_TX);
  Serial.printf("GPS UART1 init baud=%d RX=%d TX=%d\n", GPS_BAUD, GPIO_GPS_RX, GPIO_GPS_TX);
}

static void gpsPoll() {
  while (g_gpsSerial.available() > 0) {
    char c = (char)g_gpsSerial.read();
    g_gpsRxBytes++;
    g_lastGpsByteMs = millis();
    g_gps.encode(c);
    if (!g_printedNmeaPreview) {
      // Affiche quelques caractères NMEA pour confirmer RX (une seule fois).
      Serial.write(c);
      if (c == '\n') {
        Serial.println();
        g_printedNmeaPreview = true;
      }
    }
  }
}

static void drawGpsLine(int y) {
#ifndef HELTEC_NO_DISPLAY_INSTANCE
  if (g_gps.location.isValid() && g_gps.location.age() < 5000) {
    char buf[32];
    snprintf(buf, sizeof(buf), "GPS:%.5f %.5f", g_gps.location.lat(), g_gps.location.lng());
    display.drawString(0, y, buf);
  } else {
    char buf[32];
    /* Jamais d'octet reçu : souvent mauvais GPIO ou GPS éteint (pas "999 secondes"). */
    if (g_lastGpsByteMs == 0) {
      snprintf(buf, sizeof(buf), "GPS: verif RX=46");
    } else {
      unsigned long ageS = (millis() - g_lastGpsByteMs) / 1000UL;
      snprintf(buf, sizeof(buf), "GPS %lu o -%lus", (unsigned long)g_gpsRxBytes, ageS);
    }
    display.drawString(0, y, buf);
  }
#else
  (void)y;
#endif
}

static void setPump(bool on) {
  g_pumpOn = on;
  /* Actif bas : la pompe est alimentée quand la broche est à la masse. */
  digitalWrite(GPIO_PUMP, on ? LOW : HIGH);
}

static void sendCmdAck(uint8_t status) {
  uint8_t buf[LORA_MAX_FRAME];
  int len = lora_build_cmd_ack(buf, LORA_DEST_BROADCAST, s_factoryId, status);
  if (len > 0) loraHalSend(buf, (size_t)len);
}

static void sendPong() {
  uint8_t buf[LORA_MAX_FRAME];
  int len = lora_build_pong(buf, LORA_DEST_BROADCAST, s_factoryId);
  if (len > 0) loraHalSend(buf, (size_t)len);
}

static void processLoraRx() {
  uint8_t buf[LORA_MAX_FRAME];
  int len = loraHalReceive(buf, sizeof(buf));
  if (len <= 0) return;

  LoraFrame frame;
  if (lora_parse(buf, len, &frame) != 0 || !frame.crc_ok) return;
  if (frame.dest != s_factoryId && frame.dest != LORA_DEST_BROADCAST) return;

  g_lastMessageFromMother = millis();

  if (frame.type == LORA_TYPE_PING) {
    sendPong();
    return;
  }

  if (frame.type != LORA_TYPE_CMD || frame.payload_len < 1) return;

  uint8_t cmd = frame.payload[0];
  bool ok = false;
  switch (cmd) {
    case LORA_CMD_PUMP_OFF:
      setPump(false);
      ok = true;
      Serial.println("LoRa -> PUMP OFF");
      break;
    case LORA_CMD_PUMP_ON:
      setPump(true);
      ok = true;
      Serial.println("LoRa -> PUMP ON");
      break;
    default:
      Serial.printf("LoRa -> CMD 0x%02X (ignored)\n", cmd);
      break;
  }
  sendCmdAck(ok ? LORA_ACK_CONFIRMED : LORA_ACK_FAILED);
}

void setup() {
  Serial.begin(115200);
  heltec_ve(true);
  delay(10);
  heltec_setup();

  pinMode(GPIO_PUMP, OUTPUT);
  setPump(false);
  gpsInit();

  s_factoryId = getFactoryIdFromMac();
  if (s_factoryId == 0) {
    Serial.println("ERR: no MAC");
#ifndef HELTEC_NO_DISPLAY_INSTANCE
    display.clear();
    display.drawString(0, 0, "Module Champ");
    display.drawString(0, 20, "ERR: no MAC");
    display.display();
#endif
    return;
  }

  g_lastMessageFromMother = millis();
  loraHalInit(LORA_BAND);
}

void loop() {
  heltec_loop();

  if (s_factoryId == 0) {
    delay(1000);
    return;
  }

  if (g_pumpOn && (millis() - g_lastMessageFromMother >= FAILSAFE_NO_PING_MS)) {
    Serial.println("Failsafe: no message from Mother, pump OFF");
    setPump(false);
  }

  gpsPoll();
  processLoraRx();

  bool sendSensors = (g_lastSensorMs == 0 || (millis() - g_lastSensorMs >= SENSOR_INTERVAL_MS));
  if (!sendSensors) {
#ifndef HELTEC_NO_DISPLAY_INSTANCE
    if (millis() - g_lastGpsDisplayMs >= GPS_DISPLAY_INTERVAL_MS) {
      g_lastGpsDisplayMs = millis();
      display.clear();
      display.drawString(0, 0, "Module Champ");
      {
        char idLine[32];
        snprintf(idLine, sizeof(idLine), "ID: 0x%08lX", (unsigned long)s_factoryId);
        display.drawString(0, 14, idLine);
      }
      drawGpsLine(28);
      display.drawString(0, 42, g_pumpOn ? "Pompe: ON" : "Pompe: OFF");
      display.display();
    }
#endif
    delay(20);
    return;
  }

  SensorDataPayload s;
  sensorsRead(&s);

  uint8_t buf[LORA_MAX_FRAME];
  int len = lora_build_sensor_data(buf, LORA_DEST_BROADCAST, s_factoryId, &s);
  if (len > 0) {
    loraHalSend(buf, (size_t)len);
    Serial.printf("Champ 0x%08lX sent\n", (unsigned long)s_factoryId);
  }
  g_lastSensorMs = millis();

#ifndef HELTEC_NO_DISPLAY_INSTANCE
  display.clear();
  display.drawString(0, 0, "Module Champ");
  {
    char idLine[32];
    snprintf(idLine, sizeof(idLine), "ID: 0x%08lX", (unsigned long)s_factoryId);
    display.drawString(0, 14, idLine);
  }
  display.drawString(0, 28, len > 0 ? "Envoi OK" : "Envoi ERR");
  drawGpsLine(38);
  display.drawString(0, 48, g_pumpOn ? "Pompe: ON" : "Pompe: OFF");
  display.display();
#endif

  delay(20);
}
