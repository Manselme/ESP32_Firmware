# Module Mère (Heltec WiFi LoRa 32 V3)

Pont Firebase ↔ LoRa : écoute les commandes pompe sur Firebase, envoie les CMD en LoRa, reçoit CMD_ACK et SENSOR_DATA, met à jour lastSeen, sensorData, pumpActivity, actuatorState.

## Configuration 100 % portable (rien dans le code)

1. **Premier démarrage** : le module crée un WiFi **ModuleMere-Setup** (mot de passe : `config1234`).
2. Connectez-vous à ce WiFi, ouvrez **http://192.168.4.1**.
3. Remplissez le formulaire (une seule fois) : **WiFi**, **compte site** (email + mot de passe), **ID module mère** (ex. MERE_01). Les modules Champ/Pompe se gèrent sur le site : ajoutez-les depuis l’IHM en indiquant l’**adresse LoRa** (0–255) pour chaque module.
4. Le module enregistre la config en NVS, redémarre, se connecte à Firebase et charge la liste des modules depuis la base (routage LoRa ↔ moduleId).

Dans **config.h** il ne reste que la **base de données** (URL Firebase, commune à tous les modules) et les constantes **matériel** (bande LoRa). La fonction « module mère » est fixée par le firmware.

## Build / flash

```bash
cd firmware_mere
pio run -t upload
```

## Contrat Firebase

- **Stream** sur `users/{uid}/commands` pour détecter les commandes en attente.
- **Écrit** : `modules/{moduleId}.lastSeen`, `sensorData/{moduleId}/latest`, `commands/{moduleId}.status`, `actuatorState/{moduleId}`, `pumpActivity/{moduleId}/{date}`.
