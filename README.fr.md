# WrithDeck ESP32

Port de [WrithDeck](../writhdeck/) sur ESP32 via **JimTcl embarqué**.

L'éditeur tourne entièrement en Tcl, inchangé par rapport à la version bureau. La
couche C se limite à initialiser le matériel et l'interpréteur JimTcl. Un script
Python applique 7 patches ciblés pour adapter le build JimTcl à l'environnement
ESP32 (chemins SPIFFS, suppression des appels `stty`).

```
PC/terminal  ←──── USB série 115200 baud ────→  ESP32 TTGO
                        ANSI/VT100                 JimTcl
                                                   writhdeck-esp32.tcl
                                                   SPIFFS /spiffs/docs/
```

---

## Compatibilité matérielle

| Carte | Board ID PlatformIO | Notes |
|---|---|---|
| TTGO T-Display (1.14" / 1.9") | `esp32dev` | Configuration par défaut |
| TTGO T-Display-S3 | `lilygo-t-display-s3` | Changer dans `platformio.ini` |
| TTGO LoRa32 V1/V2 | `ttgo-lora32-v1` | Changer dans `platformio.ini` |
| TTGO T-Call | `esp32dev` | |
| ESP32 DevKit générique | `esp32dev` | |

Si tu vois **ESP32-D0WDQ6**, **ESP32-WROOM** ou **ESP32-WROVER** sur la puce, utilise
`esp32dev` — c'est la valeur par défaut dans `platformio.ini`.

---

## Phases de développement

| Phase | Interface | État |
|---|---|---|
| **Phase 1** | Terminal ANSI via UART/USB | ✅ Implémenté |
| **Phase 2** | OLED I2C/SPI (SSD1306/SH1106) + UART | Stubs en place (`src/jim_display.c`) |

---

## Prérequis

```bash
# PlatformIO CLI
pip install platformio

# Outils de compilation (pour configurer JimTcl)
sudo apt install build-essential   # Ubuntu/Debian
# brew install gcc                 # macOS

# Python 3 (pour le script de patch)
python3 --version
```

---

## Installation complète

### 1 — Récupérer les sources JimTcl

JimTcl n'est pas packagé pour PlatformIO : il faut le cloner et le configurer
une fois sur la machine de développement.

```bash
# Cloner dans un dossier temporaire (lib/jimtcl/ contient déjà nos fichiers de config)
git clone https://github.com/msteveb/jimtcl.git /tmp/jimtcl

# Fusionner les sources dans lib/jimtcl/ sans écraser nos fichiers
cp -a /tmp/jimtcl/. lib/jimtcl/

# Générer jimautoconf.h (nécessite gcc en local)
cd lib/jimtcl
./configure --minimal
```

`./configure --minimal` génère `jimautoconf.h` dans le dossier courant et
désactive toutes les extensions optionnelles (posix, exec, ssl…) — aucun flag
supplémentaire n'est nécessaire. Les fichiers `library.json` et `jimimports.c`
sont déjà présents dans `lib/jimtcl/` — ils indiquent à PlatformIO quels modules
compiler et lesquels activer.

### 2 — Générer le script TCL patché

```bash
cd ../..        # revenir à la racine writhdeck-esp32/
python3 tools/patch-esp32.py
```

Génère `data/writhdeck-esp32.tcl` depuis `../writhdeck/writhdeck-jim.tcl` en
appliquant 7 patches (chemins, stty, taille terminal). À relancer à chaque mise
à jour du code source WrithDeck.

Sortie attendue :
```
Generated .../data/writhdeck-esp32.tcl  (7/7 patches applied, 190856 bytes)
```

### 3 — Brancher la carte et vérifier le port

```bash
# Linux — le port apparaît au branchement USB
dmesg | tail -5
# cherche :  ttyUSB0  ou  ttyACM0

# Donner les droits série (une seule fois, puis déconnecte/reconnecte la session)
sudo usermod -aG dialout $USER
```

### 4 — Flasher le firmware

```bash
pio run -t upload

# Si le port n'est pas détecté automatiquement :
pio run -t upload --upload-port /dev/ttyUSB0
```

### 5 — Uploader le SPIFFS

Le SPIFFS contient les scripts TCL, la configuration et les documents.
Il s'uploade séparément du firmware.

```bash
pio run -t uploadfs
```

À refaire si tu modifies `data/writhdeck.ini`, `data/writhdeck-esp32.tcl`, ou
si tu ajoutes des fichiers dans `data/`.

### 6 — Ouvrir le terminal

```bash
pio device monitor
```

Le terminal PlatformIO est automatiquement en mode ANSI/VT100. Avec d'autres
outils :

```bash
screen /dev/ttyUSB0 115200          # Linux/macOS
minicom -D /dev/ttyUSB0 -b 115200 --color=on
```

---

## Ce que tu dois voir

Au démarrage, l'ESP32 monte SPIFFS, lance JimTcl, et WrithDeck affiche le
navigateur de fichiers directement dans le terminal.

```
╔══════════════════════════════════════════════╗
║  /spiffs/docs/                               ║
║                                              ║
║  (aucun fichier — appuie sur n pour créer)   ║
║                                              ║
║  h:aide  n:nouveau  f:favori  s:stats  q:quitter ║
╚══════════════════════════════════════════════╝
```

**Raccourcis clavier** (configurables dans `data/writhdeck.ini`) :

| Touche | Action |
|---|---|
| `n` | Nouveau fichier |
| `Entrée` | Ouvrir le fichier sélectionné |
| `Ctrl+S` | Sauvegarder |
| `Ctrl+Z` / `Ctrl+Y` | Annuler / Refaire |
| `Ctrl+F` | Rechercher |
| `Ctrl+Q` | Fermer / Quitter |
| `ESC` | Mode commande (timer, stats, quitter) |
| `h` | Aide complète |

**Si l'écran affiche du garbage** : vérifie que ton terminal est en mode VT100
à 115200 baud, pas en mode "raw hex".

---

## Structure du projet

```
writhdeck-esp32/
├── platformio.ini          ← build PlatformIO (env:ttgo par défaut)
├── partitions.csv          ← table custom : app 1,4 Mo + SPIFFS 2,5 Mo
├── src/
│   ├── main.cpp            ← init SPIFFS + UART + JimTcl + source script
│   ├── jim_display.c       ← extension Tcl "display" pour OLED (stubs Phase 2)
│   └── jim_display.h
├── lib/jimtcl/
│   ├── README.md           ← instructions détaillées JimTcl
│   ├── library.json        ← modules PlatformIO à compiler
│   ├── jimimports.c        ← liste des extensions statiques
│   └── (sources JimTcl — cloner ici, voir README)
├── tools/
│   └── patch-esp32.py      ← génère data/writhdeck-esp32.tcl
└── data/                   ← image SPIFFS
    ├── writhdeck-esp32.tcl ← généré par patch-esp32.py (ne pas éditer)
    └── writhdeck.ini       ← configuration (éditable)
```

---

## Workflow de mise à jour

```bash
# Après modification du code source WrithDeck (../writhdeck/src/) :
cd ../writhdeck && make jimtcl && cd ../writhdeck-esp32
python3 tools/patch-esp32.py
pio run -t uploadfs

# Après modification de src/main.cpp ou src/jim_display.c :
pio run -t upload

# Après modification de data/writhdeck.ini :
pio run -t uploadfs
```

---

## Phase 2 — Affichage OLED

Les stubs sont en place dans `src/jim_display.c`. Pour activer l'OLED :

**1. Décommenter `lib_deps` dans `platformio.ini` :**
```ini
lib_deps =
    adafruit/Adafruit SSD1306 @ ^2.5.7
    adafruit/Adafruit GFX Library @ ^1.11.9
```

**2. Implémenter les stubs dans `src/jim_display.c` :**
```c
static void jim_display_impl_init(void) {
    Wire.begin(SDA_PIN, SCL_PIN);
    display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
}
static void jim_display_impl_clear(void)  { display.clearDisplay(); }
static void jim_display_impl_flip(void)   { display.display(); }
static void jim_display_impl_text(int row, int col, const char *str) {
    display.setCursor(col * 6, row * 8);
    display.print(str);
}
```

Grille de caractères (police 6×8 px) : SSD1306 128×64 → **21 cols × 8 rows**.

**3. Créer `data/tui-oled.tcl`** comme backend qui redirige le rendu TUI vers
les commandes `display text` au lieu des codes ANSI.

---

## Dépannage

| Symptôme | Cause probable | Solution |
|---|---|---|
| Port non détecté | Droits manquants | `sudo usermod -aG dialout $USER` puis reconnexion |
| Garbage à l'écran | Terminal pas en VT100 | Utiliser `pio device monitor` ou `screen` |
| SPIFFS mount failed | Première utilisation | Normal — SPIFFS est formaté automatiquement au premier boot |
| `writhdeck-esp32.tcl` not found | SPIFFS non uploadé | `pio run -t uploadfs` |
| JimTcl compile error | `jimautoconf.h` absent | Lancer `./configure` dans `lib/jimtcl/` |
| 6/7 patches applied | Code source WrithDeck mis à jour | Mettre à jour la constante correspondante dans `tools/patch-esp32.py` |

---

## Références

- [WrithDeck (source principale)](../writhdeck/) — code TCL, CLAUDE.md, SKILLS.md
- [JimTcl](https://github.com/msteveb/jimtcl) — interpréteur Tcl embarqué
- [PlatformIO ESP32](https://docs.platformio.org/en/latest/platforms/espressif32.html)
- [LilyGO TTGO](https://github.com/Xinyuan-LilyGO) — schémas et pinouts
