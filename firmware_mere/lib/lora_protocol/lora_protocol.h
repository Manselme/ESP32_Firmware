/**
 * Protocole LoRa partagé : Module Mère, Module Champ, Module Pompe.
 * Trame : [Dest_ID:4][Src_ID:4][Type:1][Payload:N][CRC8:1]
 * Dest_ID 0x00000000 = Mère / broadcast local. Filles = 4 derniers octets MAC (ID d'usine).
 */
#ifndef LORA_PROTOCOL_H
#define LORA_PROTOCOL_H

#include <stdint.h>

#define LORA_DEST_BROADCAST  0x00000000U

#define LORA_HEADER_LEN  9
#define LORA_CRC_LEN     1
#define LORA_MAX_PAYLOAD 32
#define LORA_MAX_FRAME   (LORA_HEADER_LEN + LORA_MAX_PAYLOAD + LORA_CRC_LEN)

/* Types de messages */
#define LORA_TYPE_CMD            0x01
#define LORA_TYPE_CMD_ACK       0x02
#define LORA_TYPE_REQ_SENSORS   0x03
#define LORA_TYPE_SENSOR_DATA   0x04
#define LORA_TYPE_PING          0x05
#define LORA_TYPE_PONG          0x06
#define LORA_TYPE_PUMP_ACTIVITY 0x07

/* CMD (Mère -> Pompe): payload 1 octet */
#define LORA_CMD_VALVE_CLOSE    0
#define LORA_CMD_VALVE_OPEN     1
#define LORA_CMD_PUMP_OFF       2
#define LORA_CMD_PUMP_ON        3
#define LORA_CMD_VALVE_A_OPEN   4
#define LORA_CMD_VALVE_A_CLOSE  5
#define LORA_CMD_VALVE_B_OPEN   6
#define LORA_CMD_VALVE_B_CLOSE  7

/* CMD_ACK (Pompe -> Mère): payload 1 octet */
#define LORA_ACK_FAILED      0
#define LORA_ACK_CONFIRMED    1

/* SENSOR_DATA (Champ -> Mère): payload fixe (voir SensorDataPayload) */
typedef struct __attribute__((packed)) {
  uint16_t humidity;
  uint8_t  battery;
  uint16_t tension_cb;
  uint16_t humidity_10cm;
  uint16_t humidity_30cm;
  /** 1 = lat_e7/lng_e7 valides (WGS84). 0 si pas de fix GPS. */
  uint8_t  gps_fix;
  uint8_t  reserved_pad;
  int32_t  lat_e7;
  int32_t  lng_e7;
} SensorDataPayload;

/** Taille trame v2 (GPS). Les anciens modules envoient 11 octets (sans GPS) — la Mère accepte les deux. */
#define SENSOR_DATA_PAYLOAD_LEN 19

/* PUMP_ACTIVITY (Pompe -> Mère): minutes + pression (centi-PSI, ex. 1234 = 12,34 PSI) */
typedef struct __attribute__((packed)) {
  uint16_t minutes_today;
  uint16_t pressure_centi_psi;
} PumpActivityPayload;

#define PUMP_ACTIVITY_PAYLOAD_LEN 4

/* Parsing: trame reçue (IDs 4 octets) */
typedef struct {
  uint32_t dest;
  uint32_t src;
  uint8_t  type;
  uint8_t  payload[LORA_MAX_PAYLOAD];
  uint8_t  payload_len;
  uint8_t  crc_ok;
} LoraFrame;

#ifdef __cplusplus
extern "C" {
#endif
uint8_t lora_crc8(const uint8_t *data, int len);
int lora_parse(const uint8_t *buf, int len, LoraFrame *out);
int lora_build_cmd(uint8_t *buf, uint32_t dest_id, uint32_t src_id, uint8_t cmd_byte);
int lora_build_cmd_ack(uint8_t *buf, uint32_t dest_id, uint32_t src_id, uint8_t status);
int lora_build_sensor_data(uint8_t *buf, uint32_t dest_id, uint32_t src_id, const SensorDataPayload *s);
int lora_build_pump_activity(uint8_t *buf, uint32_t dest_id, uint32_t src_id, const PumpActivityPayload *p);
int lora_build_ping(uint8_t *buf, uint32_t dest_id, uint32_t src_id);
int lora_build_pong(uint8_t *buf, uint32_t dest_id, uint32_t src_id);
#ifdef __cplusplus
}
#endif

#endif
