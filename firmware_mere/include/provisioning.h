/**
 * Configuration du Module Mère via portail WiFi (CeresAnalytics V2 Plug & Play).
 * Au premier démarrage : WiFi "CeresAnalytics-Setup" → http://192.168.4.1
 * Formulaire : SSID + Mot de passe uniquement. ID passerelle affiché (MERE-xxxxxxxx).
 */
#ifndef PROVISIONING_H
#define PROVISIONING_H

#include <Arduino.h>

#define NVS_NAMESPACE       "mere"
#define NVS_KEY_SSID        "wifi_ssid"
#define NVS_KEY_PASS        "wifi_pass"

#define PROV_AP_SSID        "CeresAnalytics-Setup"
#define PROV_AP_PASS        "config1234"
#define PROV_MAX_LEN        64

struct ProvisioningData {
  String wifiSsid;
  String wifiPass;
};

/** Retourne l'ID passerelle (ex. "MERE-A842E35C") à partir des 4 derniers octets MAC. */
String getGatewayId(void);

/** Charge la config WiFi depuis NVS. Retourne true si SSID non vide. */
bool provisioningLoad(ProvisioningData& out);

/** Sauvegarde en NVS (après soumission du formulaire). */
bool provisioningSave(const ProvisioningData& data);

/** Lance le portail : AP + serveur web. Bloque jusqu'à soumission puis redémarre. */
void provisioningRunPortal(void);

/** Efface la config en NVS (forcer une nouvelle configuration). */
void provisioningClear(void);

#endif
