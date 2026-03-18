/**
 * Module Champ - Lecture capteurs, envoi SENSOR_DATA vers la Mère (LoRa).
 * Prototypage : pas de deep sleep, écran allumé en permanence.
 */
#include <Arduino.h>
#include <esp_wifi.h>
#include <heltec_unofficial.h>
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

void setup() {
  Serial.begin(115200);
  heltec_ve(true);
  delay(10);
  heltec_setup();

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

  loraHalInit(LORA_BAND);
}

void loop() {
  if (s_factoryId == 0) {
    delay(1000);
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

#ifndef HELTEC_NO_DISPLAY_INSTANCE
  display.clear();
  display.drawString(0, 0, "Module Champ");
  {
    char idLine[32];
    snprintf(idLine, sizeof(idLine), "ID: 0x%08lX", (unsigned long)s_factoryId);
    display.drawString(0, 14, idLine);
  }
  display.drawString(0, 28, len > 0 ? "Envoi OK" : "Envoi ERR");
  display.display();
#endif

  delay(10000);  /* 10 s entre chaque envoi (prototypage) */
}
