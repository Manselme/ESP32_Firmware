#include "lora_hal.h"
#include <heltec_unofficial.h>

#ifndef HELTEC_NO_RADIO_INSTANCE

void loraHalInit(long frequencyHz) {
  radio.begin(frequencyHz);
  radio.startReceive();
}

bool loraHalSend(const uint8_t* buf, size_t len) {
  if (!buf || len == 0) return false;
  int state = radio.startTransmit(buf, len);
  if (state != 0) return false;
  while (radio.isTransmitting()) {
    delay(1);
  }
  radio.startReceive();
  return true;
}

int loraHalReceive(uint8_t* buf, size_t maxLen) {
  if (!buf || maxLen == 0) return 0;
  if (!radio.available()) return 0;
  size_t len = radio.getPacketLength();
  if (len > maxLen) len = maxLen;
  int state = radio.readData(buf, len);
  radio.startReceive();
  return (state == 0) ? (int)len : 0;
}

#else

void loraHalInit(long) {}
bool loraHalSend(const uint8_t*, size_t) { return false; }
int loraHalReceive(uint8_t*, size_t) { return 0; }

#endif
