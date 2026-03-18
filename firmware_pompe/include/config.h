#ifndef CONFIG_H
#define CONFIG_H

#define LORA_BAND       868E6

#define GPIO_VALVE      4
#define GPIO_PUMP       5

/** Failsafe : couper la pompe si plus de communication Mère pendant cette durée (ms). */
#define FAILSAFE_NO_PING_MS  (30 * 60 * 1000)

#endif
