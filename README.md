# Will it rain? ePaper

Station météo sur écran e-paper 4 couleurs : un nuage ou un soleil à bouille humoristique annonce le temps de la plage 7 h-9 h (ou des deux prochaines heures sur demande), avec température, vent, probabilité de pluie et une barre horaire pour la journée. L'ESP32-S3 dort la plupart du temps et ne se réveille qu'une fois par jour.

> **English summary** — Deep-sleeping weather display for the Waveshare ESP32-S3-ePaper-1.54G (200×200, black/white/yellow/red). It wakes once a day, fetches an hourly forecast from [Open-Meteo](https://open-meteo.com/), draws one of 16 randomly chosen cartoon mascots (cloud, sun, snowman…) with temperature, wind and rain probability, then goes back to sleep. A button press forces a refresh for the next two hours. Personal settings live in an untracked `config.h`. Documentation below is in French.

<!-- Ajoutez ici une photo de l'écran : ![Aperçu](docs/preview.jpg) -->

## Sommaire

- [Fonctionnalités](#fonctionnalités)
- [Matériel](#matériel)
- [Fonctionnement](#fonctionnement)
- [Disposition de l'écran](#disposition-de-lécran)
- [Mascottes](#mascottes)
- [Installation](#installation)
- [Configuration](#configuration)
- [Utilisation](#utilisation)
- [Dépannage](#dépannage)
- [Structure du dépôt](#structure-du-dépôt)
- [Vie privée](#vie-privée)
- [Crédits et licences](#crédits-et-licences)

## Fonctionnalités

- Réveil quotidien à l'heure choisie (6 h 30 par défaut), puis veille profonde.
- Plage affichée dans le titre : **7H-9H** au réveil programmé, **les deux prochaines heures** quand vous appuyez sur un bouton.
- Classement du titre : **SEC**, **BRUINE**, **PLUIE** ou **NEIGE**, d'après le code météo et le cumul de précipitations.
- Température, vent et probabilité de pluie en colonne à droite, unité en petit dessous.
- Barre de la journée (8 h-20 h) : une case par heure, blanche / jaune / rouge selon la probabilité de pluie, avec un résumé (« PLUIE 12H-15H » ou « JOURNEE SECHE »).
- 16 mascottes originales, tirées au hasard pour un même événement, jamais deux fois la même d'un jour à l'autre.
- Aucun service tiers autre que l'API publique Open-Meteo, sans clé ni compte.

## Matériel

| Élément | Détail |
|---|---|
| Carte | Waveshare ESP32-S3-ePaper-1.54G (écran 200×200 noir / blanc / jaune / rouge) |
| Alimentation | USB-C ou batterie lithium reliée à la carte |
| Boutons | BOOT (GPIO 0) et PWR (GPIO 18), tous deux utilisables pour forcer un rafraîchissement |

Broches utilisées par le croquis (carte Waveshare 1.54G) :

| Fonction | GPIO |
|---|---|
| Alimentation de l'écran (niveau bas = allumé) | 6 |
| Maintien de l'alimentation batterie (doit rester haut) | 17 |
| Boutons BOOT / PWR | 0 / 18 |

Le brochage SPI de l'écran est géré par le pilote Waveshare. Le firmware n'initialise ni le microphone, ni le codec audio, ni le Bluetooth.

## Fonctionnement

1. Réveil (minuteur ou bouton).
2. Connexion Wi-Fi, synchronisation de l'heure par NTP.
3. Choix de la plage de 2 h, puis appel à l'API Open-Meteo (prévisions horaires sur 48 h).
4. Dessin de l'écran dans un tampon de 10 Ko, puis affichage (un rafraîchissement complet prend plusieurs secondes sur un e-paper 4 couleurs).
5. Veille profonde jusqu'au prochain 6 h 30. L'écran est mis hors tension et l'image reste affichée sans consommation.

Règles de classement de la plage (heures `a` à `a+2`) :

| Titre | Condition |
|---|---|
| PLUIE | code météo pluie ou orage (61-67, 80-82, 95-99), ou plus de 1 mm cumulé |
| BRUINE | code météo bruine (51-57), ou plus de 0,1 mm cumulé |
| NEIGE | code météo neige (71-77, 85-86) |
| SEC | sinon, ou si la probabilité de pluie reste sous `DRY_LOW` |

Les probabilités et cumuls d'Open-Meteo portent sur l'**heure précédente** : la plage 7 h-9 h utilise donc les entrées de 8:00 et 9:00. Température, vent et code météo sont des valeurs instantanées lues à `a+1` (8 h pour 7 h-9 h).

## Disposition de l'écran

```
+----------------------------------+
|  7H-9H PLUIE 15/10   (bandeau)   |
+------------------------+---------+
|                        |   11    |
|       mascotte         |   °C    |
|       (gauche)         |   22    |
|                        |  KM/H   |
|                        |   85    |
|                        |    %    |
+------------------------+---------+
|  barre horaire 8h-20h + résumé   |
+----------------------------------+
```

Couleurs du bandeau : jaune (sec), noir et jaune (bruine), rouge (pluie ou neige). Les unités passent en rouge en cas d'alerte forte (température ≥ 30 °C ou ≤ 0 °C, vent ≥ 40 km/h, pluie ≥ `RAIN_THR`).

## Mascottes

| Événement | Variantes |
|---|---|
| Pluie | grognon avec éclair, joyeux, sous un parapluie, étourdi |
| Bruine | triste, grelottant avec écharpe |
| Soleil | souriant, lunettes de soleil, clin d'œil |
| Éclaircies | nuage et soleil, soleil timide |
| Couvert | content, blasé |
| Brouillard | endormi, fantôme |
| Neige | bonhomme de neige |

Les personnages sont dessinés par le code à partir de formes simples (cercles, triangles, rectangles). Ils sont originaux : ils s'inspirent seulement du style « mascotte de jeu vidéo » et ne reprennent aucun personnage existant. Ce projet n'est affilié à aucune marque.

## Installation

### Prérequis

- Arduino IDE 2.x ou `arduino-cli`.
- Paquet de cartes **esp32** d'Espressif (3.2.0 ou plus).
- Bibliothèques : **Adafruit GFX Library**, **ArduinoJson** (version 7 ou plus).
- `git` et `bash` pour le script de récupération du pilote.

### 1. Récupérer le projet

```bash
git clone https://github.com/timound/Will-it-rain-Waveshare-ESP32-S3-1.54inch-4-colors.git
cd Will-it-rain-Waveshare-ESP32-S3-1.54inch-4-colors
```

### 2. Récupérer le pilote Waveshare

Le pilote de l'écran n'est pas redistribué ici. Le script le copie depuis le dépôt officiel de la carte (licence Apache-2.0) :

```bash
./scripts/fetch_waveshare_driver.sh
```

Il copie dans `WeatherMascots/` les fichiers de l'exemple `08_E_paper_test` (hors `.ino`) : `EPD_1in54g.cpp/.h`, `DEV_Config.cpp/.h`, etc. Si la structure du dépôt Waveshare a changé, copiez-les à la main.

Le croquis suppose les fonctions `DEV_Module_Init()`, `EPD_1IN54G_Init()`, `EPD_1IN54G_Display(buffer)`, `EPD_1IN54G_Sleep()` et `DEV_Module_Exit()`. Si vos fichiers utilisent d'autres noms, adaptez seulement les trois petites fonctions `epdBegin`, `epdShow` et `epdSleep` en haut de `WeatherMascots.ino`.

Format attendu par le pilote : 2 bits par pixel, 4 pixels par octet (premier pixel dans les bits 7-6), couleurs noir `0`, blanc `1`, jaune `2`, rouge `3`, soit 10 000 octets pour 200×200.

### 3. Créer votre configuration

```bash
cp WeatherMascots/config.example.h WeatherMascots/config.h
```

Éditez `config.h` : Wi-Fi, coordonnées, fuseau horaire. Ce fichier est ignoré par Git.

### 4. Compiler et téléverser

Dans Arduino IDE, ouvrez `WeatherMascots/WeatherMascots.ino`, puis réglez :

| Option | Valeur |
|---|---|
| Carte | ESP32S3 Dev Module |
| USB CDC On Boot | Enabled |
| Flash Size | 8MB |
| Partition Scheme | Default 4MB with spiffs |
| PSRAM | Disabled ou OPI PSRAM (non utilisée) |

Si le port série n'apparaît pas : maintenez BOOT, branchez l'USB, puis relâchez BOOT. Sous Linux, ajoutez votre utilisateur au groupe série de la distribution (`dialout` sur Debian/Ubuntu, `uucp` sur Arch).

Avec `arduino-cli` (les noms d'options peuvent varier selon la version du paquet) :

```bash
arduino-cli core install esp32:esp32
arduino-cli lib install "Adafruit GFX Library" ArduinoJson
arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc WeatherMascots
arduino-cli upload -p /dev/ttyACM0 --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc WeatherMascots
```

### 5. Premier essai

Mettez `DEBUG_NO_SLEEP` à `1` dans `config.h`, téléversez, ouvrez le moniteur série à 115200 bauds. Vous devez voir : connexion Wi-Fi, heure, plage choisie, ligne météo, mascotte tirée, puis `Display updated`. Remettez `DEBUG_NO_SLEEP` à `0` pour la veille.

## Configuration

Tous les réglages personnels sont dans `WeatherMascots/config.h`.

| Constante | Rôle | Défaut |
|---|---|---|
| `WIFI_SSID`, `WIFI_PASSWORD` | Réseau 2,4 GHz (SSID masqué accepté) | à renseigner |
| `LATITUDE`, `LONGITUDE` | Lieu de la prévision | Paris (exemple) |
| `TZ_INFO` | Fuseau POSIX pour l'heure de réveil | `CET-1CEST,M3.5.0,M10.5.0/3` |
| `WAKE_HOUR`, `WAKE_MIN` | Heure du réveil quotidien | 6 h 30 |
| `DEFAULT_START` | Début de la plage au réveil programmé | 7 (soit 7H-9H) |
| `RAIN_THR` | Seuil « pluie probable » (%) | 30 |
| `DRY_LOW` | Sous ce seuil, la plage est « sèche » (%) | 15 |
| `ALERT_RED_TEXT` | Unité en rouge si alerte forte | 1 |
| `DEBUG_NO_SLEEP` | Reste éveillé pour le débogage | 0 |

Pour traduire les mots du titre, modifiez le tableau `LVL_NAME` et la chaîne « JOURNEE SECHE » / « PLUIE » dans `drawBar()`.

## Utilisation

- **Réveil de 6 h 30 :** le titre affiche `7H-9H` et le classement du matin.
- **Appui sur BOOT ou PWR :** la carte se réveille, vérifie la météo et affiche les deux heures pleines suivantes (appui à 14 h 20 : `15H-17H`). Entre 22 h et minuit, la plage passe sur le lendemain (`23H-1H`) et la date s'adapte.
- **Premier démarrage ou reset :** même comportement qu'un appui sur bouton.
- **Sans heure NTP :** repli sur la plage par défaut.

Évitez les appuis longs sur PWR : sur cette carte, un appui prolongé peut couper l'alimentation.

Autonomie : elle dépend de la batterie et de la consommation en veille de la carte, que ce projet n'a pas mesurée. Un seul réveil par jour de quelques dizaines de secondes est le principal levier ; le courant de veille de la carte complète (régulateur, composants annexes) reste à mesurer.

## Dépannage

| Symptôme | Piste |
|---|---|
| `config.h: No such file or directory` | Copiez `config.example.h` en `config.h` |
| `DEV_Module_Init was not declared` ou erreur similaire | Les fichiers du pilote Waveshare manquent ou ont d'autres noms : relancez le script ou adaptez `epdBegin/epdShow/epdSleep` |
| Écran blanc, texte dans le moniteur série | Vérifiez l'alimentation de l'écran (GPIO 6 bas) et que le pilote correspond à la version G |
| Wi-Fi en échec | Réseau 2,4 GHz uniquement ; vérifiez SSID et mot de passe ; un SSID masqué est accepté |
| Date `--/--` ou plage incohérente | Échec NTP ou réponse Open-Meteo incomplète : relisez le moniteur série |
| Rien dans le moniteur série | Activez USB CDC On Boot ; la carte dort entre deux réveils (appuyez sur un bouton ou passez `DEBUG_NO_SLEEP` à 1) |
| Avertissement « Plusieurs bibliothèques trouvées pour SD.h » | Sans gravité : l'IDE choisit la version du paquet ESP32 |
| Réveil quelques minutes en avance ou en retard | L'horloge interne dérive un peu ; l'heure est recalculée à chaque réveil |

## Structure du dépôt

```
Will-it-rain-Waveshare-ESP32-S3-1.54inch-4-colors/
├── WeatherMascots/
│   ├── WeatherMascots.ino     croquis principal
│   └── config.example.h       modèle de configuration (copier en config.h)
├── scripts/
│   └── fetch_waveshare_driver.sh
├── .gitignore                 ignore config.h et le pilote tiers
├── LICENSE                    MIT
└── README.md
```

## Vie privée

- Aucune donnée personnelle dans le dépôt : Wi-Fi et coordonnées sont dans `config.h`, ignoré par Git.
- Le croquis envoie à Open-Meteo les coordonnées de `config.h` pour obtenir la prévision, et rien d'autre.
- La connexion HTTPS utilise `setInsecure()` (pas de vérification du certificat) car seules des données publiques sont échangées et aucun secret n'est transmis. Remplacez par un certificat racine si vous préférez.
- Avant de publier un fork, vérifiez qu'aucun mot de passe n'est passé dans l'historique Git : `git log -p | grep -i password`.

## Crédits et licences

- **Code du projet :** MIT, voir [LICENSE](LICENSE).
- **Données météo :** [Open-Meteo.com](https://open-meteo.com/), sous licence [CC BY 4.0](https://open-meteo.com/en/licence) : attribution obligatoire. *Weather data by [Open-Meteo.com](https://open-meteo.com/).* L'API gratuite est réservée à un usage non commercial (moins de 10 000 appels par jour) ; ce projet en fait un par réveil.
- **Pilote d'écran :** Waveshare, dépôt [ESP32-S3-ePaper-1.54G](https://github.com/waveshareteam/ESP32-S3-ePaper-1.54G) sous licence Apache-2.0. Il n'est pas inclus ; si vous le redistribuez, conservez ses en-têtes et son fichier de licence.
- **Bibliothèques :** Adafruit GFX (BSD) et ArduinoJson (MIT) ; consultez leurs dépôts pour les termes exacts.
- **Mascottes :** dessins originaux, publiés sous la même licence MIT que le code.

Contributions bienvenues : nouvelles mascottes, traductions, autres cartes.
