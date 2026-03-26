/**
 * Lecture capteurs - Module Champ.
 * Valeurs simulées si pas de capteurs branchés (ADC / I2C à brancher).
 */
#include "sensors.h"

void sensorsRead(SensorDataPayload* out) {
  if (!out) return;
  out->humidity       = 450;
  out->battery       = 85;
  out->tension_cb    = 120;
  out->humidity_10cm = 420;
  out->humidity_30cm = 480;
  out->gps_fix       = 0;
  out->reserved_pad  = 0;
  out->lat_e7        = 0;
  out->lng_e7        = 0;
}
