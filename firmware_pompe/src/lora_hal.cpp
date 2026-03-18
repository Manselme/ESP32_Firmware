#include "lora_hal.h"
#include <Arduino.h>
#include <RadioLib.h>

#ifndef HELTEC_NO_RADIO_INSTANCE
extern SX1262 radio;

static volatile bool g_loraRxFlag = false;

static void IRAM_ATTR loraRxISR() {
  g_loraRxFlag = true;
}

void loraHalInit(long frequencyHz) {
  float freqMHz = (float)frequencyHz / 1000000.0f;
  // Heltec V3: TCXO 1.6V, DC-DC regulator
  int state = radio.begin(freqMHz, 125.0, 9, 7, 0x12, 22, 8, 1.6, false);
  if (state != RADIOLIB_ERR_NONE) {
    Serial.printf("!!! LoRa begin FAILED: %d\n", state);
  } else {
    Serial.printf("LoRa OK: %.1f MHz, BW125, SF9, CR4/7, 22dBm\n", freqMHz);
  }
  radio.setDio1Action(loraRxISR);
  state = radio.startReceive();
  if (state != RADIOLIB_ERR_NONE) {
    Serial.printf("!!! startReceive FAILED: %d\n", state);
  }
}

bool loraHalSend(const uint8_t* buf, size_t len) {
  if (!buf || len == 0) return false;
  int state = radio.transmit(const_cast<uint8_t*>(buf), len);
  // Re-arm: startReceive clears IRQ, then clear false flag, then re-attach ISR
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

int loraHalReceive(uint8_t* buf, size_t maxLen) {
  if (!buf || maxLen == 0) return 0;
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
  Serial.printf("LoRa RX: %d bytes, RSSI=%.1f\n", (int)len, radio.getRSSI());
  return (int)len;
}

#else

void loraHalInit(long) {}
bool loraHalSend(const uint8_t*, size_t) { return false; }
int loraHalReceive(uint8_t*, size_t) { return 0; }

#endif
