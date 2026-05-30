# WrithDeck ESP32

Port of [WrithDeck](../writhdeck/) to ESP32 via **embedded JimTcl**.

The editor runs entirely in Tcl, unchanged from the desktop version. The C layer
only initialises the hardware and the JimTcl interpreter. A Python script applies
7 targeted patches to adapt the JimTcl build to the ESP32 environment (SPIFFS
paths, removal of `stty` calls).

```
PC/terminal  ←──── USB serial 115200 baud ────→  ESP32 TTGO
                        ANSI/VT100                  JimTcl
                                                    writhdeck-esp32.tcl
                                                    SPIFFS /spiffs/docs/
```

---

## Hardware compatibility

| Board | PlatformIO board ID | Notes |
|---|---|---|
| TTGO T-Display (1.14" / 1.9") | `esp32dev` | Default configuration |
| TTGO T-Display-S3 | `lilygo-t-display-s3` | Change in `platformio.ini` |
| TTGO LoRa32 V1/V2 | `ttgo-lora32-v1` | Change in `platformio.ini` |
| TTGO T-Call | `esp32dev` | |
| Generic ESP32 DevKit | `esp32dev` | |

If you see **ESP32-D0WDQ6**, **ESP32-WROOM** or **ESP32-WROVER** on the chip, use
`esp32dev` — that is the default value in `platformio.ini`.

---

## Development phases

| Phase | Interface | Status |
|---|---|---|
| **Phase 1** | ANSI terminal over UART/USB | ✅ Implemented |
| **Phase 2** | OLED I2C/SPI (SSD1306/SH1106) + UART | Stubs ready (`src/jim_display.c`) |

---

## Prerequisites

```bash
# PlatformIO CLI
pip install platformio

# Build tools (to configure JimTcl)
sudo apt install build-essential   # Ubuntu/Debian
# brew install gcc                 # macOS

# Python 3 (for the patch script)
python3 --version
```

---

## Full installation

### 1 — Get JimTcl sources

JimTcl is not packaged for PlatformIO: it must be cloned and configured once on
the development machine.

```bash
# Clone to a temporary location (lib/jimtcl/ already contains our config files)
git clone https://github.com/msteveb/jimtcl.git /tmp/jimtcl

# Merge the sources into lib/jimtcl/ without overwriting our files
cp -a /tmp/jimtcl/. lib/jimtcl/

# Generate jimautoconf.h (requires a local gcc)
cd lib/jimtcl
./configure --minimal
```

`./configure --minimal` generates `jimautoconf.h` in the current directory and
disables all optional extensions (posix, exec, ssl…) — no extra flags needed.
The files `library.json` and `jimimports.c` are already present in `lib/jimtcl/`
— they tell PlatformIO which modules to compile and which extensions to register.

### 2 — Generate the patched TCL script

```bash
cd ../..        # back to writhdeck-esp32/ root
python3 tools/patch-esp32.py
```

Generates `data/writhdeck-esp32.tcl` from `../writhdeck/writhdeck-jim.tcl` by
applying 7 patches (paths, stty, terminal size). Re-run this whenever the
WrithDeck source code is updated.

Expected output:
```
Generated .../data/writhdeck-esp32.tcl  (7/7 patches applied, 190856 bytes)
```

### 3 — Connect the board and check the port

```bash
# Linux — the port appears when the board is plugged in via USB
dmesg | tail -5
# look for:  ttyUSB0  or  ttyACM0

# Grant serial port permissions (once, then log out and back in)
sudo usermod -aG dialout $USER
```

### 4 — Flash the firmware

```bash
pio run -t upload

# If the port is not detected automatically:
pio run -t upload --upload-port /dev/ttyUSB0
```

### 5 — Upload SPIFFS

The SPIFFS filesystem holds the TCL scripts, configuration, and documents.
It is uploaded separately from the firmware.

```bash
pio run -t uploadfs
```

Repeat this step whenever you modify `data/writhdeck.ini`, `data/writhdeck-esp32.tcl`,
or add files to `data/`.

### 6 — Open the terminal

```bash
pio device monitor
```

PlatformIO Monitor is automatically in ANSI/VT100 mode. With other tools:

```bash
screen /dev/ttyUSB0 115200          # Linux/macOS
minicom -D /dev/ttyUSB0 -b 115200 --color=on
```

---

## What you should see

On boot, the ESP32 mounts SPIFFS, starts JimTcl, and WrithDeck displays the file
browser directly in the terminal.

```
╔══════════════════════════════════════════════╗
║  /spiffs/docs/                               ║
║                                              ║
║  (no files — press n to create one)          ║
║                                              ║
║  h:help  n:new  f:favorite  s:stats  q:quit  ║
╚══════════════════════════════════════════════╝
```

**Keyboard shortcuts** (configurable in `data/writhdeck.ini`):

| Key | Action |
|---|---|
| `n` | New file |
| `Enter` | Open selected file |
| `Ctrl+S` | Save |
| `Ctrl+Z` / `Ctrl+Y` | Undo / Redo |
| `Ctrl+F` | Find |
| `Ctrl+Q` | Close / Quit |
| `ESC` | Command mode (timer, stats, quit) |
| `h` | Full help |

**If the screen shows garbage**: make sure your terminal is in VT100 mode at
115200 baud, not in "raw hex" mode.

---

## Project structure

```
writhdeck-esp32/
├── platformio.ini          ← PlatformIO build (env:ttgo by default)
├── partitions.csv          ← custom table: app 1.4 MB + SPIFFS 2.5 MB
├── src/
│   ├── main.cpp            ← init SPIFFS + UART + JimTcl + source script
│   ├── jim_display.c       ← Tcl "display" extension for OLED (Phase 2 stubs)
│   └── jim_display.h
├── lib/jimtcl/
│   ├── README.md           ← detailed JimTcl instructions
│   ├── library.json        ← PlatformIO modules to compile
│   ├── jimimports.c        ← static extension list
│   └── (JimTcl sources — clone here, see README)
├── tools/
│   └── patch-esp32.py      ← generates data/writhdeck-esp32.tcl
└── data/                   ← SPIFFS filesystem image
    ├── writhdeck-esp32.tcl ← generated by patch-esp32.py (do not edit)
    └── writhdeck.ini       ← configuration (edit freely)
```

---

## Update workflow

```bash
# After modifying WrithDeck source code (../writhdeck/src/):
cd ../writhdeck && make jimtcl && cd ../writhdeck-esp32
python3 tools/patch-esp32.py
pio run -t uploadfs

# After modifying src/main.cpp or src/jim_display.c:
pio run -t upload

# After modifying data/writhdeck.ini:
pio run -t uploadfs
```

---

## Phase 2 — OLED display

The stubs are already in place in `src/jim_display.c`. To enable the OLED:

**1. Uncomment `lib_deps` in `platformio.ini`:**
```ini
lib_deps =
    adafruit/Adafruit SSD1306 @ ^2.5.7
    adafruit/Adafruit GFX Library @ ^1.11.9
```

**2. Implement the stubs in `src/jim_display.c`:**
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

Character grid (6×8 px font): SSD1306 128×64 → **21 cols × 8 rows**.

**3. Create `data/tui-oled.tcl`** as a backend that redirects TUI draw calls to
`display text` commands instead of ANSI escape codes.

---

## Troubleshooting

| Symptom | Likely cause | Fix |
|---|---|---|
| Port not detected | Missing permissions | `sudo usermod -aG dialout $USER` then log out/in |
| Garbage on screen | Terminal not in VT100 mode | Use `pio device monitor` or `screen` |
| SPIFFS mount failed | First boot | Normal — SPIFFS is formatted automatically on first boot |
| `writhdeck-esp32.tcl` not found | SPIFFS not uploaded | `pio run -t uploadfs` |
| JimTcl compile error | `jimautoconf.h` missing | Run `./configure` inside `lib/jimtcl/` |
| 6/7 patches applied | WrithDeck source updated | Update the matching constant in `tools/patch-esp32.py` |

---

## References

- [WrithDeck (main source)](../writhdeck/) — TCL code, CLAUDE.md, SKILLS.md
- [JimTcl](https://github.com/msteveb/jimtcl) — embedded Tcl interpreter
- [PlatformIO ESP32](https://docs.platformio.org/en/latest/platforms/espressif32.html)
- [LilyGO TTGO](https://github.com/Xinyuan-LilyGO) — schematics and pinouts
