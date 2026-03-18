#ifndef LORA_HAL_H
#define LORA_HAL_H

#include <stddef.h>
#include <stdint.h>

void loraHalInit(long frequencyHz);
bool loraHalSend(const uint8_t* buf, size_t len);
int  loraHalReceive(uint8_t* buf, size_t maxLen);

#endif
