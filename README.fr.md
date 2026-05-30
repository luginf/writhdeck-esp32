# WrithDeck ESP32

Port de [WrithDeck](../writhdeck/) sur ESP32 via **JimTcl embarqué**.

L'éditeur tourne entièrement en Tcl, inchangé par rapport à la version bureau. La
couche C se limite à initialiser le matériel et l'interpréteur JimTcl. Un script
Python applique 8 patches ciblés pour adapter le build JimTcl à l'environnement
ESP32 (chemins SPIFFS, suppression des appels `stty`).

```
PC/terminal  ←──── USB série 115200 ────→  ESP32 WROVER-B (FabGL VGA32)
                       ANSI/VT100              JimTcl
                                               writhdeck-esp32.tcl
                                               SPIFFS /spiffs/docs/
```

Ou en Phase 3 :

```
Clavier PS/2 ──→  FabGL Terminal  ←──→  JimTcl  ←──→  SPIFFS
                       ↓ ANSI
                   VGA 640×480
```

---

## Phases de développement

| Phase | Interface | État |
|---|---|---|
| **Phase 1** | Terminal ANSI via UART/USB | ✅ Fonctionnel |
| **Phase 2** | OLED I2C/SPI (SSD1306) | Stubs en place (`src/jim_display.c`) |
| **Phase 3** | VGA 640×480 + clavier PS/2 via FabGL | ✅ Code écrit (`env:vga32-fabgl`) |

---

## Matériel

**Exigence minimum : ESP32 avec PSRAM.**
`proc tui-editor` seul compile en ~130 Ko de token array JimTcl — dépasse la RAM
disponible (~270 Ko) d'un ESP32-WROOM-32. N'importe quel WROVER convient.

| Carte | env PlatformIO | Notes |
|---|---|---|
| **FabGL VGA32** (ESP32-WROVER-B, 4 Mo PSRAM) | `vga32` / `vga32-fabgl` | **Recommandée** — Phase 3 prête |
| LilyGO TTGO T-Display (WROVER, 4 Mo PSRAM) | `ttgo` | UART uniquement |
| ESP32-WROVER-32 générique | `vga32` | UART uniquement |
| ESP32-WROOM-32 (sans PSRAM) | `esp32dev` | **RAM insuffisante** |

---

## Prérequis

```bash
# PlatformIO CLI
pip install -U platformio --break-system-packages

# Outils de compilation (pour configurer JimTcl)
sudo apt install build-essential   # Ubuntu/Debian

# Python 3
python3 --version
```

---

## Démarrage rapide

```bash
# ── 1. Sources JimTcl (une seule fois) ────────────────────────────────────
cd lib/jimtcl
git clone https://github.com/msteveb/jimtcl.git .
./configure --minimal
cd ../..
python3 tools/patch-jimtcl.py    # patch jimautoconf.h pour ESP32

# ── 2. Générer le script TCL patché ────────────────────────────────────────
python3 tools/patch-esp32.py

# ── 3. Flasher (UART, défaut) ──────────────────────────────────────────────
pio run -e vga32 -t upload
pio run -e vga32 -t uploadfs
pio device monitor               # terminal 115200 baud en mode ANSI

# ── 3b. Flasher (VGA + PS/2, Phase 3) ─────────────────────────────────────
pio run -e vga32-fabgl -t upload
pio run -e vga32-fabgl -t uploadfs
```

---

## Phase 3 — VGA + PS/2 (FabGL)

Flasher avec :

```bash
pio run -e vga32-fabgl -t upload
pio run -e vga32-fabgl -t uploadfs
```

Pas besoin de terminal série — WrithDeck s'affiche directement sur l'écran VGA
et lit le clavier PS/2. Les séquences ANSI/VT100 sont interprétées nativement
par `fabgl::Terminal`.

### Brochage FabGL VGA32

| Signal | GPIO |
|---|---|
| VGA R1/R2 | 22 / 21 |
| VGA G1/G2 | 19 / 18 |
| VGA B1/B2 | 5 / 4 |
| VGA HSync / VSync | 23 / 15 |
| PS/2 CLK / DATA | 32 / 33 |

Résolution par défaut : **640×480 60 Hz** → 80 colonnes × 30 lignes (police 8×16).

---

## Ce que tu dois voir

Au démarrage, WrithDeck affiche le navigateur de fichiers :

```
 Writhdeck
──────────────────────────────────────────────────────────────────────────────
  Aucun document. Appuie sur n pour en créer un.

 h:aide  n:nouveau  t:brouillon  f:favori  s:stats  b:sauvegarde  d:supprimer
 ~/docs                                                          0 fichiers  00:00
```

**Raccourcis clavier** (configurables dans `data/writhdeck.ini`) :

| Touche | Action |
|---|---|
| `n` | Nouveau fichier |
| `Entrée` | Ouvrir le fichier sélectionné |
| `t` | Brouillon (scratchpad) |
| `Ctrl+S` | Sauvegarder |
| `Ctrl+F` | Rechercher |
| `Ctrl+Q` | Fermer / Quitter |
| `ESC` | Retour / Mode commande |
| `h` | Aide |

---

## Structure du projet

```
writhdeck-esp32/
├── platformio.ini          ← environnements de build (vga32, vga32-fabgl, ttgo, esp32dev)
├── partitions.csv          ← table custom : app 1,4 Mo + SPIFFS 2,5 Mo
├── src/
│   ├── main.cpp            ← init SPIFFS + UART/FabGL + JimTcl
│   ├── jim_display.c/h     ← extension Tcl "display" (stubs Phase 2)
├── lib/jimtcl/
│   ├── README.md           ← instructions JimTcl
│   ├── library.json        ← modules PlatformIO à compiler
│   ├── jimimports.c        ← toutes les corrections de compatibilité ESP32
│   └── (sources JimTcl — cloner ici, voir ci-dessus)
├── tools/
│   ├── patch-esp32.py      ← génère data/writhdeck-esp32.tcl
│   └── patch-jimtcl.py     ← patch jimautoconf.h pour ESP32
└── data/                   ← image SPIFFS
    ├── writhdeck-esp32.tcl ← généré (ne pas éditer)
    └── writhdeck.ini       ← configuration (éditable)
```

---

## Workflow de mise à jour

```bash
# Après modification du code source WrithDeck (../writhdeck/src/) :
cd ../writhdeck && make jimtcl && cd ../writhdeck-esp32
python3 tools/patch-esp32.py
pio run -e vga32 -t uploadfs

# Après modification de src/main.cpp ou lib/jimtcl/jimimports.c :
pio run -e vga32 -t upload

# Après modification de data/writhdeck.ini :
pio run -e vga32 -t uploadfs
```

---

## Dépannage

| Symptôme | Cause probable | Solution |
|---|---|---|
| Port non détecté | Droits manquants | `sudo usermod -aG dialout $USER` puis reconnexion |
| Garbage à l'écran | Terminal pas en VT100 | Utiliser `pio device monitor` ou `screen` |
| SPIFFS mount failed | Première utilisation | Normal — SPIFFS formaté automatiquement |
| `writhdeck-esp32.tcl` not found | SPIFFS non uploadé | `pio run -t uploadfs` |
| `invalid command name "..."` | Problème compat JimTcl | Voir `lib/jimtcl/jimimports.c` |
| Octets NUL dans l'affichage | Ancien firmware | Recompiler — corrigé par `stdout buffering none` |
| 7/8 patches applied | Code WrithDeck mis à jour | Mettre à jour la constante dans `tools/patch-esp32.py` |

---

## Références

- [WrithDeck (source principale)](../writhdeck/)
- [JimTcl](https://github.com/msteveb/jimtcl) — interpréteur Tcl embarqué
- [FabGL](https://github.com/fdivitto/FabGL) — bibliothèque VGA + PS/2 pour ESP32
- [PlatformIO ESP32](https://docs.platformio.org/en/latest/platforms/espressif32.html)
