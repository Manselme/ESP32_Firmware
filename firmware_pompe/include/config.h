#ifndef CONFIG_H
#define CONFIG_H

#define LORA_BAND       868E6

/** Vannes : actif = LOW (relais), repos = HIGH. */
#define GPIO_VALVE_A    4
#define GPIO_VALVE_B    5
/** Pompe : actif = LOW, repos = HIGH. */
#define GPIO_PUMP       3

/**
 * Capteur de pression 0,5–4,5 V (150 PSI jauge), pont pour ADC 3,3 V max.
 * Heltec WiFi LoRa 32 V3 (ESP32-S3) : GPIO7 = ADC1_CH6.
 */
#define GPIO_PRESSURE_ADC  7

/** Pleine échelle capteur (PSI). */
#define PRESSURE_PSI_FULL       150.0f
/** Tension côté capteur (V) : 0 PSI et pleine échelle (sortie 0,5–4,5 V typique). */
#define PRESSURE_VOLT_ZERO      0.5f
#define PRESSURE_VOLT_FULL      4.5f
/** Pont : 5 V côté capteur → 3,3 V max à l’entrée ADC (linéaire). */
#define PRESSURE_ADC_VREF       3.3f
#define PRESSURE_SENSOR_VMAX    5.0f

/**
 * Calibration terrain (appliquée après conversion théorique):
 * - À vide: mesuré ~13 PSI, attendu 0 PSI
 * - Haut régime: mesuré ~9.6 bar (~139.2 PSI), attendu 8 bar (~116 PSI)
 * => truePsi = max(0, (rawPsi - ZERO_RAW_PSI) * SPAN_SCALE)
 */
#define PRESSURE_CAL_ZERO_RAW_PSI 13.0f
#define PRESSURE_CAL_SPAN_SCALE   0.919f

/** Failsafe : couper la pompe si plus de communication Mère pendant cette durée (ms). */
#define FAILSAFE_NO_PING_MS  (30 * 60 * 1000)

#endif
