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
  └── esp32_eval_file_stream("/spiffs/writhdeck-esp32.tcl")
        └── boot section       ← chemins /spiffs, HOME_DIR
        └── compat-jim.tcl     ← shims JimTcl (inclus dans le build)
        └── state.tcl          ← persistance JSON dans /spiffs/docs/
        └── config.tcl         ← INI /spiffs/writhdeck.ini
        └── common.tcl         ← utilitaires partagés
        └── tui.tcl            ← rendu ANSI sur UART / VGA
        └── tui-main           ← boucle principale
```

---

## Environnements de build

| env | Interface | PSRAM | Utilisation |
|---|---|---|---|
| `vga32` | UART 115200 | ✓ | Test et développement (défaut) |
| `vga32-fabgl` | VGA 640×480 + clavier PS/2 | ✓ | Phase 3 production |
| `ttgo` | UART 115200 | ✓ | LilyGO TTGO |
| `esp32dev` | UART 115200 | ✗ | Insuffisant pour WrithDeck |

---

## Workflow de génération

`data/writhdeck-esp32.tcl` est un **fichier généré** — ne jamais l'éditer directement.

```bash
# Depuis writhdeck-esp32/ :
python3 tools/patch-esp32.py          # régénère depuis ../writhdeck/writhdeck-jim.tcl
pio run -e vga32 -t uploadfs           # upload SPIFFS
pio run -e vga32 -t upload             # flash firmware
pio device monitor                     # terminal 115200 baud

# Pour VGA+PS/2 :
pio run -e vga32-fabgl -t upload
pio run -e vga32-fabgl -t uploadfs
```

---

## Patches appliqués par `patch-esp32.py`

Le script applique **8 substitutions textuelles + 1 passe regex** sur `writhdeck-jim.tcl`.

| # | Cible | Transformation |
|---|---|---|
| 1 | Header polyglot `#!/bin/sh` | Remplacé par un commentaire ESP32 |
| 2 | `set ::HOME_DIR [expr ...]` | Fixé à `/spiffs` |
| 3 | `set ::DOCS_DIR_DEFAULT` / `INI_FILE` | Redirigés vers `/spiffs/docs` et `/spiffs/writhdeck.ini` |
| 4 | Corps de `tui-init` | Suppression des appels `stty raw -echo` |
| 5 | Corps de `tui-cleanup` | Suppression de la restauration `stty` |
| 6 | Corps de `tui-size` | Suppression de `stty size`, requête via `esp32-terminal-size` si disponible |
| 7 | Début de `tui-main` | Suppression des gardes Windows + `stty -g` |
| 8 | `file mkdir` dans `proc file` | No-op sur SPIFFS (pas de répertoires réels) |
| regex | `dict set ::i18n LANG {…}` (LANG ≠ en) | Suppression des blocs i18n non-anglais (~7 KB RAM) |

**Règle** — si un patch échoue, comparer le texte exact dans `writhdeck-jim.tcl` avec la constante correspondante dans `PATCHES` au début de `patch-esp32.py`.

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
    └── backups/           ← sauvegardes horodatées
```

**Règle** — `SPIFFS.exists()` préfixe `/spiffs` en interne → double préfixe. Utiliser `fopen(path, "r")` directement.

**Règle** — `file mkdir` est rendu no-op (patch #8) car SPIFFS est plat. Les fichiers sont créés avec chemins complets.

---

## JimTcl — modules requis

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

## `jimimports.c` — toutes les corrections de compatibilité

### Wrappers I/O globaux
JimTcl n'expose les opérations I/O qu'en tant que sous-commandes de canaux (`$fh close`, etc.). WrithDeck utilise les formes standard Tcl. Wrappers enregistrés :

| Commande Tcl | Dispatch |
|---|---|
| `close $fh` | `$fh close` |
| `flush $fh` | `$fh flush` |
| `eof $fh` | `$fh eof` |
| `gets $fh ?varname?` | `$fh gets ?varname?` |
| `read ?-nonewline? $fh ?n?` | `$fh read ?n?` (+ hook ESP32 stdin, voir ci-dessous) |
| `fconfigure $fh ?opts?` | `-blocking` → `ndelay`, `-translation` → `translation`, `-buffering` → `buffering`, `-encoding` ignoré silencieusement |
| `puts` | Remplace `Jim_PutsCoreCommand` (stub debug) — toutes les 4 formes standard |

### readdir + glob
- `readdir ?-nocomplain? dir` — POSIX opendir/readdir (fonctionne sur SPIFFS via VFS)
- `glob` — procédure Tcl utilisant `readdir` (portée de `jimtcl/autosetup/jimsh0.c`)

### Sous-commandes dict manquantes
Le switch C de `Jim_DictCoreCommand` passe à `Jim_EvalEnsemble` pour certaines sous-commandes. La recherche d'ensemble attend une commande nommée avec un espace littéral :

| Commande enregistrée | Sémantique |
|---|---|
| `"dict for"` | Itère les paires clé-valeur via `Jim_DictPairs` |
| `"dict incr"` | Incrémente une valeur de dictionnaire |

### Hook stdin ESP32

```c
int (*jim_esp32_serial_avail)(void)        = NULL;  /* → Serial.available() */
int (*jim_esp32_serial_read)(char *buf, int n) = NULL;  /* → Serial.read() loop */
int jim_stdin_blocking = 1;
```

`JimReadCmd` intercepte **tous** les appels `read stdin N` :
- `blocking=0` : retourne `""` si `avail()==0`, sinon lit les octets disponibles
- `blocking=1` : attend via `serial_read()` qui boucle sur Serial.available()

`JimFconfigureCmd` met à jour `jim_stdin_blocking` quand `-blocking` est modifié pour stdin.

**Pourquoi** : `esp_vfs_dev_uart_use_nonblocking(0)` est appelé par le framework Arduino — `read(fd=0,buf,1)` retourne immédiatement 0 même quand O_NDELAY est effacé.

---

## Correctif NUL bytes dans les séquences ANSI

`main.cpp` évalue `stdout buffering none` après `Jim_InitStaticExtensions`.

**Pourquoi** : JimTcl met en buffer ligne par ligne les canaux tty. WrithDeck utilise exclusivement `puts -nonewline` (pas de newlines), donc les données s'accumulent dans `af->writebuf`. Quand ce buffer est en PSRAM et que `heap_caps_realloc` est appelé lors d'écritures UART partielles, des octets NUL apparaissent au milieu des séquences ANSI. Mode non-bufferisé = flush immédiat à chaque écriture.

---

## Hook stdin ESP32 — comment ça marche (diagramme)

```
tui-getch (timeout=50ms, éditeur)
  ├── chan configure stdin -blocking 0    → jim_stdin_blocking = 0
  ├── read stdin 1                         → JimReadCmd
  │     ├── serial_avail() == 0 ?          → retourne ""  (non-bloquant)
  │     └── serial_avail() > 0 ?           → lit le caractère disponible
  ├── chan configure stdin -blocking 1    → jim_stdin_blocking = 1
  └── si raw=="" et _block=1 :
        read stdin 1                       → JimReadCmd
              → serial_read() boucle       → BLOQUE jusqu'au caractère (browser)
```

---

## Extension C — ajouter une commande Tcl

```c
/* src/jim_foo.h */
int Jim_FooInit(Jim_Interp *interp);

/* src/jim_foo.c */
static int FooCmd(Jim_Interp *interp, int argc, Jim_Obj *const *argv) {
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
display text $row $col $string  ;# écrit du texte (grille 21×8)
display flip                    ;# envoie le framebuffer à l'écran
display invert $bool            ;# inverse les couleurs
display size                    ;# retourne {rows cols} de la grille
```

---

## Phase 3 — VGA + clavier PS/2 via FabGL

### Principe

WrithDeck émet du ANSI/VT100 pur sur stdout. FabGL fournit un terminal ANSI/VT100 complet qui rend sur VGA et lit un clavier PS/2. Rediriger stdin/stdout de JimTcl vers ce terminal — zéro modification du code TCL.

```
Clavier PS/2 → fabgl::Terminal → stdin JimTcl → WrithDeck
WrithDeck → stdout JimTcl → fabgl::Terminal → VGA
```

### Brochage FabGL VGA32 (ESP32-WROVER-B)

| Signal | GPIO |
|---|---|
| VGA R1 | 22 |
| VGA R2 | 21 |
| VGA G1 | 19 |
| VGA G2 | 18 |
| VGA B1 | 5 |
| VGA B2 | 4 |
| VGA HSync | 23 |
| VGA VSync | 15 |
| PS/2 CLK | 32 |
| PS/2 DATA | 33 |

### Implémentation dans `main.cpp` (`#ifdef BOARD_HAS_FABGL`)

**1. Ordre d'initialisation** (avant `Jim_CreateInterp`) :
```cpp
PS2Controller.begin(GPIO_NUM_33, GPIO_NUM_32);
DisplayController.begin();
DisplayController.setResolution(VGA_640x480_60Hz);
Terminal.begin(&DisplayController);
Terminal.connectLocally();
fabgl_stdio_init();  // freopen stdin/stdout → /dev/tty0 VFS → Terminal
```

**2. VFS FabGL** :
```cpp
static ssize_t fabgl_vfs_write(int fd, const void *data, size_t size) {
    for (size_t i = 0; i < size; i++) Terminal.write(((const uint8_t*)data)[i]);
    return size;
}
// registered as /dev/tty0, freopen stdout → unbuffered
```

**3. Hooks clavier** :
```cpp
jim_esp32_serial_avail = []() -> int { return Terminal.available(); };
jim_esp32_serial_read  = [](char *buf, int n) -> int {
    for (int i = 0; i < n; i++) {
        while (!Terminal.available()) vTaskDelay(1);
        buf[i] = Terminal.read();
    }
    return n;
};
```

**4. Taille du terminal** :
```cpp
snprintf(cmd, sizeof(cmd), "set ::tui_size_cache {%d %d}",
         Terminal.getRows(), Terminal.getColumns());
Jim_Eval(interp, cmd);
```

### Résolutions recommandées

| Résolution | Police FabGL | Grille |
|---|---|---|
| 640×480 60Hz | 8×16 | 80×30 (recommandée) |
| 640×480 60Hz | 8×8 | 80×60 |
| 800×600 60Hz | 8×8 | 100×75 |

---

## Contrainte RAM

| Composant | Heap utilisé |
|---|---|
| JimTcl init | ~22 KB |
| Chargement script (325 evals) | ~130 KB |
| Compilation lazy (token arrays) | ~120 KB+ |
| **Total nécessaire** | **≥ 270 KB** |

**ESP32-WROOM-32 sans PSRAM = insuffisant.**
`proc tui-editor` seul : 52 KB source → ~130 KB token array.

Solution court terme : carte avec PSRAM (WROVER-B, FabGL VGA32, etc.)
Solution long terme : refactorer `proc tui-editor` en sous-procs < 10 KB (session future).

---

## Streaming eval (`esp32_eval_file_stream`)

`Jim_EvalFile` chargerait 184 KB d'un coup — crash. L'évaluateur streaming évalue le fichier commande par commande.

**Règle critique** : `"` n'active le mode string **qu'à depth 0**.
À l'intérieur de `{…}` (depth > 0), `"` est un caractère littéral en Tcl.
Sans cette règle, `set re {"regex}"}` dans un corps de proc fait dérailler le suivi de profondeur.

---

## Débogage

- Logs ESP32 supprimés dans `main.cpp` pour ne pas corrompre le TUI. Retirer `esp_log_set_vprintf(...)` pour les réactiver.
- Erreurs JimTcl : imprimées via `fprintf(stdout, ...)` après `tui-cleanup`.
- Second UART (GPIO17/16) pour les logs sans perturber le TUI :
  ```cpp
  HardwareSerial DebugSerial(1);
  DebugSerial.begin(115200, SERIAL_8N1, 16, 17);
  ```

---

## Idées non implémentées

- **`esp32-terminal-size`** — commande C qui interroge la taille via ANSI DSR (`\033[18t`)
- **Mise en veille ESP32** — `esp_light_sleep_start()` pendant les `vwait` longs
- **LittleFS** à la place de SPIFFS — meilleure résistance aux coupures
- **Mode OLED autonome** — backend `tui-oled.tcl` remplaçant le rendu ANSI
- **Clavier USB HID** — ESP32-S2/S3 USB OTG host
- **Sauvegarde SD** — extension `jim_sdcard.c`
