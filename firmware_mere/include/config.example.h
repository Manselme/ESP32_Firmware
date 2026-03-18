/**
 * Copier vers config.h.
 *
 * Le module est PORTABLE : tout (WiFi, compte site, ID module mère, liste Champ/Pompe)
 * se configure via le portail WiFi (ModuleMere-Setup → http://192.168.4.1).
 * Dans config.h on ne garde que ce qui est commun à tous les modules :
 * - Base de données Firebase (même URL pour tout le projet)
 * - Paramètres matériel (bande LoRa, taille max des listes)
 */
#ifndef CONFIG_EXAMPLE_H
#define CONFIG_EXAMPLE_H

#define FIREBASE_API_KEY        "your_web_api_key"
#define FIREBASE_DATABASE_URL   "https://your-project.firebaseio.com"

#define LORA_BAND               915E6
#define MAX_MODULES             16

struct ModuleEntry {
  uint8_t  lora_addr;
  const char* module_id;
  bool     is_pump;
};

#endif
