/**
 * Module Mère - Config CeresAnalytics V2 Plug & Play.
 * Portail : SSID + mot de passe. Firebase : gateways/MERE-{MAC}.
 * La Mère utilise la connexion anonyme (pas d'email). À activer dans Firebase Console :
 * Authentication > Sign-in method > Anonymous > Enable.
 */
#ifndef CONFIG_H
#define CONFIG_H

#define FIREBASE_API_KEY        "AIzaSyC7KAIFkkqG8FS7IS28cTi5vqEKSMFskus"
#define FIREBASE_DATABASE_URL   "https://esp32-spi-projet-default-rtdb.europe-west1.firebasedatabase.app"

#define LORA_BAND               868E6

#define CMD_RETRIES             12
#define CMD_RETRY_MS            1000
#define PING_INTERVAL_MS        (5 * 60 * 1000)
#define MAX_PUMPS_ON            8

#endif
