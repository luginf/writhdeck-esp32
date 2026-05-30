# WrithDeck ESP32

Port of [WrithDeck](../writhdeck/) to ESP32 via **embedded JimTcl**.

The editor runs entirely in Tcl, unchanged from the desktop version. The C layer
initialises hardware and the JimTcl interpreter. A Python script applies 8 targeted
patches to adapt the JimTcl build to the ESP32 environment.

```
PC/terminal  ←─── USB serial 115200 ───→  ESP32 WROVER-B (FabGL VGA32)
                      ANSI/VT100              JimTcl
                                              writhdeck-esp32.tcl
                                              SPIFFS /spiffs/docs/
```

Or with Phase 3:

```
PS/2 keyboard ──→  FabGL Terminal  ←──→  JimTcl  ←──→  SPIFFS
                        ↓ ANSI
                    VGA 640×480
```

---

## Development phases

| Phase | Interface | Status |
|---|---|---|
| **Phase 1** | ANSI terminal over UART/USB serial | ✅ Working |
| **Phase 2** | OLED I2C/SPI (SSD1306) | Stubs ready in `src/jim_display.c` |
| **Phase 3** | VGA 640×480 + PS/2 keyboard via FabGL | ✅ Code written (`env:vga32-fabgl`) |

---

## Hardware

**Minimum requirement: ESP32 with PSRAM.**
`proc tui-editor` alone compiles to a ~130 KB JimTcl token array — more than the
~270 KB free heap of an ESP32-WROOM-32. Any WROVER variant works.

| Board | PlatformIO env | Notes |
|---|---|---|
| **FabGL VGA32** (ESP32-WROVER-B, 4 MB PSRAM) | `vga32` / `vga32-fabgl` | **Recommended** — Phase 3 ready |
| LilyGO TTGO T-Display (WROVER, 4 MB PSRAM) | `ttgo` | UART only |
| Generic ESP32-WROVER-32 | `vga32` | UART only |
| ESP32-WROOM-32 (no PSRAM) | `esp32dev` | **Insufficient RAM** |

---

## Prerequisites

```bash
# PlatformIO CLI
pip install -U platformio --break-system-packages

# Build tools (to configure JimTcl once)
sudo apt install build-essential   # Ubuntu/Debian

# Python 3 — for the patch scripts
python3 --version
```

---

## Quick start

```bash
# ── 1. JimTcl sources (once) ───────────────────────────────────────────────
cd lib/jimtcl
git clone https://github.com/msteveb/jimtcl.git .
./configure --minimal
cd ../..
python3 tools/patch-jimtcl.py    # patch jimautoconf.h for ESP32

# ── 2. Generate patched TCL script ─────────────────────────────────────────
python3 tools/patch-esp32.py

# ── 3. Flash (UART, default) ────────────────────────────────────────────────
pio run -e vga32 -t upload
pio run -e vga32 -t uploadfs
pio device monitor               # connect at 115200 baud in an ANSI terminal

# ── 3b. Flash (VGA + PS/2, Phase 3) ────────────────────────────────────────
pio run -e vga32-fabgl -t upload
pio run -e vga32-fabgl -t uploadfs
```

---

## Full installation

### 1 — JimTcl sources

JimTcl is not packaged for PlatformIO and must be cloned once:

```bash
cd lib/jimtcl
git clone https://github.com/msteveb/jimtcl.git .
./configure --minimal    # generates jimautoconf.h
cd ../..
python3 tools/patch-jimtcl.py
```

`patch-jimtcl.py` disables all Linux-only features (`pty.h`, `fork`, `dlopen`,
Unix sockets…) and sets ESP32 platform strings. Re-run it every time you
re-run `./configure`.

Expected output:
```
Patched lib/jimtcl/jimautoconf.h
  49 define(s) disabled for ESP32
  2 value(s) updated (TCL_LIBRARY, TCL_PLATFORM_OS)
```

### 2 — Generate the patched TCL script

```bash
python3 tools/patch-esp32.py
```

Generates `data/writhdeck-esp32.tcl` from `../writhdeck/writhdeck-jim.tcl`.
Re-run after every WrithDeck source update.

Expected output:
```
Generated data/writhdeck-esp32.tcl  (8/8 patches applied, 1 i18n block removed, 184356 bytes)
```

### 3 — Serial port permissions (Linux, once)

```bash
sudo usermod -aG dialout $USER    # log out and back in
```

### 4 — Flash and run

```bash
pio run -e vga32 -t upload        # firmware
pio run -e vga32 -t uploadfs      # SPIFFS (scripts + config + documents)
pio device monitor                 # 115200 baud, ANSI terminal
```

---

## Phase 3 — VGA + PS/2 (FabGL)

Build and flash with:

```bash
pio run -e vga32-fabgl -t upload
pio run -e vga32-fabgl -t uploadfs
```

No serial monitor needed — WrithDeck renders directly on the VGA display and reads
from the PS/2 keyboard. ANSI/VT100 is interpreted natively by `fabgl::Terminal`.

### FabGL VGA32 connections

| Signal | GPIO |
|---|---|
| VGA R1/R2 | 22 / 21 |
| VGA G1/G2 | 19 / 18 |
| VGA B1/B2 | 5 / 4 |
| VGA HSync / VSync | 23 / 15 |
| PS/2 CLK / DATA | 32 / 33 |

Default resolution: **640×480 60 Hz** → 80 columns × 30 rows (8×16 font).

---

## What you should see

On boot, WrithDeck displays the file browser:

```
 Writhdeck
──────────────────────────────────────────────────────────────────────────────
  No documents yet. Press n to create one.



 h:help  n:new  t:scratchpad  f:fav  s:stats  b:backup  d:delete  r:rename
 ~/docs                                                          0 files  00:00
```

**Key shortcuts** (configurable in `data/writhdeck.ini`):

| Key | Action |
|---|---|
| `n` | New file |
| `Enter` | Open selected file |
| `t` | Scratchpad |
| `Ctrl+S` | Save |
| `Ctrl+F` | Find |
| `Ctrl+Q` | Close / Quit |
| `ESC` | Back / Command mode |
| `h` | Help |

---

## Project structure

```
writhdeck-esp32/
├── platformio.ini          ← build environments (vga32, vga32-fabgl, ttgo, esp32dev)
├── partitions.csv          ← custom table: app 1.4 MB + SPIFFS 2.5 MB
├── src/
│   ├── main.cpp            ← SPIFFS + UART/FabGL + JimTcl init
│   ├── jim_display.c/h     ← Tcl "display" extension (Phase 2 stubs)
├── lib/jimtcl/
│   ├── README.md           ← JimTcl setup instructions
│   ├── library.json        ← PlatformIO modules list
│   ├── jimimports.c        ← all ESP32 compatibility fixes + extension registration
│   └── (JimTcl sources — clone here, see above)
├── tools/
│   ├── patch-esp32.py      ← generates data/writhdeck-esp32.tcl
│   └── patch-jimtcl.py     ← patches jimautoconf.h for ESP32
└── data/                   ← SPIFFS filesystem image
    ├── writhdeck-esp32.tcl ← generated (do not edit)
    └── writhdeck.ini       ← configuration (edit freely)
```

---

## Update workflow

```bash
# After editing WrithDeck Tcl source (../writhdeck/src/):
cd ../writhdeck && make jimtcl && cd ../writhdeck-esp32
python3 tools/patch-esp32.py
pio run -e vga32 -t uploadfs

# After editing src/main.cpp or lib/jimtcl/jimimports.c:
pio run -e vga32 -t upload

# After editing data/writhdeck.ini:
pio run -e vga32 -t uploadfs
```

---

## Troubleshooting

| Symptom | Likely cause | Fix |
|---|---|---|
| Port not detected | Missing permissions | `sudo usermod -aG dialout $USER`, log out/in |
| Garbage on screen | Terminal not ANSI | Use `pio device monitor` or `screen /dev/ttyUSB0 115200` |
| SPIFFS mount failed | First boot | Normal — formatted automatically |
| `writhdeck-esp32.tcl` not found | SPIFFS not uploaded | `pio run -t uploadfs` |
| `invalid command name "..."` | JimTcl compat issue | Check `lib/jimtcl/jimimports.c` |
| NUL bytes in display | Old firmware | Rebuild — fixed by `stdout buffering none` in main.cpp |
| `Unknown board ID` | Wrong env | Use `esp-wrover-kit` board id in platformio.ini |
| 7/8 patches applied | WrithDeck source updated | Update the matching constant in `tools/patch-esp32.py` |

---

## References

- [WrithDeck (main source)](../writhdeck/)
- [JimTcl](https://github.com/msteveb/jimtcl) — embedded Tcl interpreter
- [FabGL](https://github.com/fdivitto/FabGL) — VGA + PS/2 library for ESP32
- [PlatformIO ESP32](https://docs.platformio.org/en/latest/platforms/espressif32.html)
