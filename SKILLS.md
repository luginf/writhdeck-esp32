# WrithDeck ESP32 — référence développement

## Architecture générale

WrithDeck tourne sur ESP32 via **JimTcl embarqué**. Tout le code de l'éditeur reste en
Tcl, inchangé par rapport au build JimTcl de la version principale. La couche C se
limite à l'initialisation matérielle et à l'interpréteur.

```
main.cpp
  └── SPIFFS mount  →  /spiffs/
  └── Jim_CreateInterp()
  └── Jim_DisplayInit()        ← extension OLED (Phase 2)
  └── Jim_EvalFile("/spiffs/writhdeck-esp32.tcl")
        └── boot section       ← chemins /spiffs, HOME_DIR
        └── compat-jim.tcl     ← shims JimTcl (inclus dans le build)
        └── state.tcl          ← persistance JSON dans /spiffs/docs/
        └── config.tcl         ← INI /spiffs/writhdeck.ini
        └── common.tcl         ← utilitaires partagés
        └── tui.tcl            ← rendu ANSI sur UART
        └── tui-main           ← boucle principale
```

---

## Workflow de génération

`data/writhdeck-esp32.tcl` est un **fichier généré** — ne jamais l'éditer directement.

```bash
# Depuis writhdeck-esp32/ :
python3 tools/patch-esp32.py          # régénère depuis ../writhdeck/writhdeck-jim.tcl
pio run -t uploadfs                    # upload SPIFFS
pio run -t upload                      # flash firmware
pio device monitor                     # terminal 115200 baud
```

La source à modifier est `../writhdeck/src/*.tcl` + `make jimtcl` dans `writhdeck/`,
puis re-lancer `patch-esp32.py`.

---

## Patches appliqués par `patch-esp32.py`

Le script applique **7 substitutions textuelles exactes** sur `writhdeck-jim.tcl`.
Si une section source a changé, le script affiche un warning avec les patches manqués.

| # | Cible | Transformation |
|---|---|---|
| 1 | Header polyglot `#!/bin/sh` | Remplacé par un commentaire ESP32 |
| 2 | `set ::HOME_DIR [expr ...]` | Fixé à `/spiffs` |
| 3 | `set ::DOCS_DIR_DEFAULT` / `INI_FILE` | Redirigés vers `/spiffs/docs` et `/spiffs/writhdeck.ini` |
| 4 | Corps de `tui-init` | Suppression des appels `stty raw -echo` |
| 5 | Corps de `tui-cleanup` | Suppression de la restauration `stty` |
| 6 | Corps de `tui-size` | Suppression de `stty size`, requête via `esp32-terminal-size` si disponible |
| 7 | Début de `tui-main` | Suppression des gardes Windows + `stty -g` |

**Règle** — si un patch échoue, comparer le texte exact dans `writhdeck-jim.tcl` avec
la constante correspondante dans `PATCHES` au début de `patch-esp32.py`.

---

## Système de fichiers SPIFFS

Monté par `main.cpp` avant tout. L'image est uploadée séparément du firmware.

```
/spiffs/
├── writhdeck-esp32.tcl    ← script principal (généré)
├── writhdeck.ini          ← configuration
└── docs/
    ├── .writhdeck.json    ← état (curseurs, favoris, stats)
    ├── autosave_ws01.txt  ← sauvegarde automatique WS1
    ├── autosave_ws02.txt  ← sauvegarde automatique WS2
    └── backups/           ← sauvegardes horodatées
```

**Règle** — tous les chemins dans `.writhdeck.json` sont absolus (`/spiffs/docs/...`).
`::HOME_DIR` est `/spiffs`, donc `~/Documents/writhdeck` devient `/spiffs/docs` via
`file join $::HOME_DIR Documents writhdeck`.

**Règle** — `file mkdir $::DOCS_DIR_DEFAULT` est appelé au boot (dans `state.tcl`).
SPIFFS crée les répertoires automatiquement à l'écriture ; l'appel est inoffensif.

---

## JimTcl — modules requis

JimTcl doit être compilé avec ces modules (`lib/jimtcl/README.md`) :

| Module | Pourquoi |
|---|---|
| `jim-stdio.c` | `open`, `read`, `puts`, `flush`, `gets` |
| `jim-eventloop.c` | `after`, `vwait` — timer et autosave |
| `jim-regexp.c` | Coloration syntaxique, parseur INI |
| `jim-clock.c` | `clock seconds`, `clock format` — horodatages |
| `jim-string.c` | Opérations string étendues |
| `jim-array.c` | Commande `array` |
| `jim-file.c` | `file exists`, `file join`, `file normalize` |

Modules à **désactiver** : `jim-exec`, `jim-posix`, `jim-ssl`, `jim-readline`.

---

## Extension C — ajouter une commande Tcl

Pattern à suivre pour toute nouvelle extension (ex. `jim_foo`) :

```c
/* src/jim_foo.h */
int Jim_FooInit(Jim_Interp *interp);

/* src/jim_foo.c */
static int FooCmd(Jim_Interp *interp, int argc, Jim_Obj *const *argv) {
    /* ... */
    Jim_SetResultString(interp, "result", -1);
    return JIM_OK;
}
int Jim_FooInit(Jim_Interp *interp) {
    Jim_CreateCommand(interp, "foo", FooCmd, NULL, NULL);
    return JIM_OK;
}

/* src/main.cpp — après Jim_InitStaticExtensions */
Jim_FooInit(interp);
```

---

## Extension OLED — Phase 2

### Commandes Tcl exposées par `jim_display.c`

```tcl
display init                    ;# init I2C/SPI, clear
display clear                   ;# efface le framebuffer
display text $row $col $string  ;# écrit du texte à la position (grille 21×8)
display flip                    ;# envoie le framebuffer à l'écran physique
display invert $bool            ;# inverse les couleurs (mode clair = 1)
display size                    ;# retourne {rows cols} de la grille
```

Grille de caractères (police 6×8 px) :
- SSD1306 128×64 → **21 cols × 8 rows**
- SSD1306 128×32 → **21 cols × 4 rows**

### Implémentation des stubs

```c
/* Remplacer dans jim_display.c : */
static void jim_display_impl_init(void) {
    Wire.begin(SDA_PIN, SCL_PIN);
    display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
    display.clearDisplay();
    display.setTextColor(WHITE);
    display.setTextSize(1);
}
static void jim_display_impl_clear(void)  { display.clearDisplay(); }
static void jim_display_impl_flip(void)   { display.display(); }
static void jim_display_impl_invert(int v){ display.invertDisplay(v); }
static void jim_display_impl_text(int row, int col, const char *str) {
    display.setCursor(col * 6, row * 8);
    display.print(str);
}
```

### Backend `tui-oled.tcl` (à créer en Phase 2)

Ce fichier intercepte les procs de rendu TUI et les redirige vers `display text`
au lieu des codes ANSI. Il sera sourcé après `writhdeck-esp32.tcl` depuis `main.cpp`
(second appel `Jim_EvalFile`).

---

## Taille de terminal

La taille par défaut est `{24 80}` (constante `::tui_size_cache` dans `tui.tcl`).

Pour la modifier sans recompiler, surcharger dans un fichier Tcl sourcé au démarrage :
```tcl
set ::tui_size_cache {20 60}   ;# ex. 20 lignes × 60 colonnes
```

En Phase 2, la commande C `esp32-terminal-size` peut retourner la taille réelle de
l'OLED. Elle est appelée automatiquement par `tui-size` toutes les 15 invocations si
la commande est enregistrée.

---

## Débogage

Les logs ESP32 (`ESP_LOG*`) sont supprimés dans `main.cpp` pour ne pas corrompre
l'affichage TUI sur l'UART. Pour les réactiver, retirer `esp_log_set_vprintf(...)`.

Erreurs JimTcl : imprimées sur `Serial` après `tui-cleanup`, puis idle dans `loop()`.
Redémarrer l'ESP32 pour relancer writhdeck.

Brancher un second UART (ex. UART1 sur GPIO17/16) pour les logs debug sans perturber
le TUI sur UART0 :
```cpp
HardwareSerial DebugSerial(1);
DebugSerial.begin(115200, SERIAL_8N1, 16, 17);
```

---

## Idées non implémentées

- **`esp32-terminal-size`** — commande C qui interroge le terminal via ANSI DSR
  (`\033[18t`) et parse la réponse pour retourner `{rows cols}` dynamiquement.
- **Mise en veille ESP32** — appeler `esp_light_sleep_start()` pendant les `vwait`
  longs (ex. quand aucun timer actif) pour économiser la batterie.
- **Partition LittleFS** à la place de SPIFFS — meilleure résistance aux coupures
  d'alimentation. Changer `board_build.filesystem = littlefs` dans `platformio.ini`
  et remplacer `#include <SPIFFS.h>` par `#include <LittleFS.h>` dans `main.cpp`.
- **Mode OLED autonome** — backend `tui-oled.tcl` qui remplace complètement le rendu
  ANSI ; nécessite de gérer le défilement et la mise à jour partielle de l'écran.
- **Clavier USB HID** — ESP32-S2/S3 supportent USB OTG host ; un clavier USB pourrait
  remplacer le terminal série. Nécessiterait une extension `jim_keyboard.c`.
- **Bluetooth HID** — clavier BT via l'API ESP32 BLE HID host.
- **Sauvegarde SD** — extension `jim_sdcard.c` pour monter une carte SD en FAT32
  et étendre `DOCS_DIR` au-delà du SPIFFS.
