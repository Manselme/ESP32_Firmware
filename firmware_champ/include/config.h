#ifndef CONFIG_H
#define CONFIG_H

#define LORA_BAND       868E6

/** Durée du deep sleep entre deux envois (secondes). 15 min = 900. */
#define DEEP_SLEEP_SEC  900

/** Sortie pompe (Heltec broche 3) : LOW = pompe ON, HIGH (3,3 V) = pompe OFF (relais actif bas). */
#define GPIO_PUMP       3

/**
 * GPS BN-220 (UART TTL, NMEA @ 9600 bauds)
 * Câblage (croisé):
 * - BN220_TX -> ESP_RX (GPIO_GPS_RX)
 * - BN220_RX -> ESP_TX (GPIO_GPS_TX)
 * +5V / GND selon votre module (attention niveau logique 3.3V côté ESP32).
 */
#define GPS_BAUD     9600
/**
 * IMPORTANT Heltec WiFi LoRa 32 V3: GPIO17/18 sont très souvent utilisés pour l’I2C OLED (SDA/SCL).
 * Si on met le GPS dessus, l’écran peut rester noir.
 * Par défaut on prend des GPIO libres et accessibles sur le header.
 */
#define GPIO_GPS_RX  48
#define GPIO_GPS_TX  47

/** Intervalle entre deux envois SENSOR_DATA (ms). */
#define SENSOR_INTERVAL_MS  10000

/** Couper la pompe si plus aucun message LoRa de la Mère pendant cette durée (ms). */
#define FAILSAFE_NO_PING_MS  (30 * 60 * 1000)

#endif
