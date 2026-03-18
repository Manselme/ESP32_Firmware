# Module Pompe

Reçoit les commandes LoRa (VALVE_OPEN/CLOSE, PUMP_ON/OFF), pilote les relais vanne et pompe, envoie CMD_ACK. Optionnel : envoie PUMP_ACTIVITY (minutes, volume).

## Configuration

Dans `include/config.h` : `LORA_ADDR` (ex. 0x01), `LORA_BAND` (ex. 915E6), broches `GPIO_VALVE` et `GPIO_PUMP`.

## Build

```bash
cd firmware_pompe
pio run -t upload
```

Cible par défaut : `heltec_wireless_stick_lite_v3`. Adapter `platformio.ini` si la carte est différente.
