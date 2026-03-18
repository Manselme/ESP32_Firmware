# Module Champ

Lit les capteurs (humidité, batterie, tension cb, etc.) et envoie **SENSOR_DATA** à la Mère en LoRa (périodiquement ou sur REQ_SENSORS).

## Configuration

Dans `include/config.h` : `LORA_ADDR` (ex. 0x10), `LORA_BAND`, `SEND_INTERVAL_MS` (ex. 5 min).

## Capteurs

`src/sensors.cpp` fournit des valeurs de démo. Remplacer par lecture ADC/I2C réelle selon le matériel.

## Build

```bash
cd firmware_champ
pio run -t upload
```
