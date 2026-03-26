/**
 * Provisioning : portail CeresAnalytics V2 – SSID + mot de passe uniquement.
 * Affiche l'ID passerelle (MERE-xxxxxxxx) pour saisie sur le site.
 */
#include "provisioning.h"
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <nvs_flash.h>
#include <nvs.h>
#include <esp_wifi.h>

static WebServer server(80);
static DNSServer dnsServer;
static const byte DNS_PORT = 53;
static IPAddress apIP(192, 168, 4, 1);

static String getGatewayIdImpl() {
  uint8_t mac[6];
  if (esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK) return String("MERE-00000000");
  uint32_t id = ((uint32_t)mac[2] << 24) | ((uint32_t)mac[3] << 16) |
                ((uint32_t)mac[4] << 8) | (uint32_t)mac[5];
  char buf[16];
  snprintf(buf, sizeof(buf), "MERE-%08X", (unsigned int)id);
  return String(buf);
}

String getGatewayId(void) {
  return getGatewayIdImpl();
}

static void handleRoot() {
  String gwId = getGatewayIdImpl();
  String html;
  html += "<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>";
  html += "<title>CeresAnalytics - Configuration</title>";
  html += "<style>body{background:#ffffff;color:#333333;font-family:system-ui,-apple-system,sans-serif;margin:0;padding:24px;min-height:100vh;display:flex;align-items:center;justify-content:center;box-sizing:border-box;}";
  html += ".box{max-width:400px;width:100%;padding:32px;background:#fff;border-radius:12px;box-shadow:0 4px 20px rgba(0,0,0,0.08);}";
  html += "h1{font-size:1.5rem;margin:0 0 8px;}";
  html += ".gw-id{font-size:0.95rem;color:#555;margin-bottom:24px;}";
  html += "label{display:block;font-size:0.875rem;margin-top:16px;margin-bottom:4px;}";
  html += "input{width:100%;padding:10px 12px;font-size:1rem;border:1px solid #ccc;border-radius:8px;box-sizing:border-box;}";
  html += "button{width:100%;margin-top:24px;padding:14px;font-size:1rem;font-weight:600;color:#fff;background:#2563eb;border:none;border-radius:10px;cursor:pointer;}";
  html += "button:hover{background:#1d4ed8;}</style></head><body>";
  html += "<div class='box'>";
  html += "<h1>CeresAnalytics</h1>";
  html += "<p class='gw-id'>ID de votre Passerelle : <strong>" + gwId + "</strong></p>";
  html += "<p style='font-size:0.875rem;color:#666;'>Saisissez les identifiants WiFi de votre box. Notez l'ID ci-dessus pour l'ajouter sur le site.</p>";
  html += "<form method='POST' action='/save'>";
  html += "<label>SSID</label><input type='text' name='ssid' required maxlength='32' placeholder='Nom du réseau'>";
  html += "<label>Mot de passe</label><input type='password' name='wifi_pass' maxlength='64' placeholder='Mot de passe WiFi'>";
  html += "<button type='submit'>Valider et redémarrer</button>";
  html += "</form></div></body></html>";
  server.send(200, "text/html; charset=utf-8", html);
}

static void handleSave() {
  if (server.method() != HTTP_POST) { server.send(405, "text/plain", "Method Not Allowed"); return; }
  ProvisioningData d;
  d.wifiSsid = server.arg("ssid");
  d.wifiPass = server.arg("wifi_pass");
  if (d.wifiSsid.length() == 0) {
    server.send(400, "text/html; charset=utf-8",
      "<!DOCTYPE html><html><body style='font-family:system-ui'><p>SSID requis.</p><a href='/'>Retour</a></body></html>");
    return;
  }
  if (d.wifiSsid.length() > PROV_MAX_LEN) d.wifiSsid = d.wifiSsid.substring(0, PROV_MAX_LEN);
  if (d.wifiPass.length() > PROV_MAX_LEN) d.wifiPass = d.wifiPass.substring(0, PROV_MAX_LEN);
  if (provisioningSave(d)) {
    server.send(200, "text/html; charset=utf-8",
      "<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'></head>"
      "<body style='background:#ffffff;color:#333333;font-family:system-ui;margin:0;padding:24px;display:flex;align-items:center;justify-content:center;min-height:100vh'>"
      "<div style='text-align:center'><p style='font-size:1.1rem'>Redémarrage en cours...</p></div></body></html>");
    delay(1500);
    ESP.restart();
  } else {
    server.send(500, "text/plain", "Erreur NVS");
  }
}

bool provisioningLoad(ProvisioningData& out) {
  nvs_handle_t h;
  if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) return false;
  char buf[PROV_MAX_LEN + 1];
  size_t len = sizeof(buf);
  out.wifiSsid = "";
  out.wifiPass = "";
  if (nvs_get_str(h, NVS_KEY_SSID, buf, &len) != ESP_OK) { nvs_close(h); return false; }
  out.wifiSsid = String(buf);
  len = sizeof(buf);
  if (nvs_get_str(h, NVS_KEY_PASS, buf, &len) != ESP_OK) { nvs_close(h); return false; }
  out.wifiPass = String(buf);
  nvs_close(h);
  return out.wifiSsid.length() > 0;
}

bool provisioningSave(const ProvisioningData& data) {
  nvs_handle_t h;
  if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) return false;
  nvs_set_str(h, NVS_KEY_SSID, data.wifiSsid.c_str());
  nvs_set_str(h, NVS_KEY_PASS, data.wifiPass.c_str());
  bool ok = (nvs_commit(h) == ESP_OK);
  nvs_close(h);
  return ok;
}

void provisioningClear(void) {
  nvs_handle_t h;
  if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) return;
  nvs_erase_all(h);
  nvs_commit(h);
  nvs_close(h);
}

void provisioningRunPortal(void) {
  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(apIP, apIP, IPAddress(255, 255, 255, 0));
  WiFi.softAP(PROV_AP_SSID, PROV_AP_PASS);
  dnsServer.start(DNS_PORT, "*", apIP);
  server.on("/", handleRoot);
  server.on("/save", handleSave);
  server.onNotFound([]() {
    server.sendHeader("Location", "http://192.168.4.1/");
    server.send(302, "text/plain", "");
  });
  server.begin();

  Serial.println("MODE CONFIG - WiFi: " PROV_AP_SSID " - Ouvrez http://192.168.4.1");

  for (;;) {
    dnsServer.processNextRequest();
    server.handleClient();
    delay(10);
  }
}
