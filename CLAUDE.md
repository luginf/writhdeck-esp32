# CLAUDE.md

This file provides guidance to Claude Code when working with the WrithDeck ESP32 port.

## Project overview

WrithDeck running on ESP32 via JimTcl. The TCL codebase is **unchanged** — a Python script patches the JimTcl build for the ESP32 environment (paths, stty removal). The C layer initialises SPIFFS and the JimTcl interpreter; the full editor logic stays in Tcl.

- **Phase 1** — UART terminal (ANSI TUI over USB serial, no local display)
- **Phase 2** — OLED I2C/SPI via `jim_display.c` extension + `tui-oled.tcl` backend

## Build workflow

```sh
# 1. Add JimTcl sources (once)
cd lib/jimtcl && git clone https://github.com/msteveb/jimtcl.git .

# 2. Regenerate the patched TCL script whenever writhdeck-jim.tcl changes
python3 tools/patch-esp32.py

# 3. Flash firmware
pio run -t upload

# 4. Upload SPIFFS (documents + scripts + config)
pio run -t uploadfs

# 5. Open serial terminal
pio device monitor          # 115200 baud, ANSI terminal
```

## Key files

| File | Purpose |
|---|---|
| `src/main.cpp` | ESP32 entry point — init SPIFFS, UART, JimTcl interpreter |
| `src/jim_display.c/h` | JimTcl `display` commands (stubs in Phase 1) |
| `data/writhdeck-esp32.tcl` | **Generated** — do not edit by hand |
| `data/writhdeck.ini` | Default config for ESP32 (edit freely) |
| `tools/patch-esp32.py` | Generates `writhdeck-esp32.tcl` from `writhdeck-jim.tcl` |
| `partitions.csv` | Custom partition table: app 1.4 MB + SPIFFS 2.5 MB |
| `lib/jimtcl/` | JimTcl sources (not committed — see README inside) |

## What `patch-esp32.py` changes

Seven targeted text substitutions applied to `../writhdeck/writhdeck-jim.tcl`:

1. Replace the `#!/bin/sh` polyglot header with an ESP32 comment
2. `HOME_DIR` → hardcoded `/spiffs`
3. `DOCS_DIR_DEFAULT` → `/spiffs/docs`, `INI_FILE` → `/spiffs/writhdeck.ini`
4. `tui-init` — remove `stty raw -echo` calls (UART configured by C setup)
5. `tui-cleanup` — remove `stty` restore
6. `tui-size` — remove `stty size` poll; query via `esp32-terminal-size` C command if registered
7. `tui-main` — remove Windows platform guard and `stty -g` terminal check

If the main codebase changes a patched section, `patch-esp32.py` prints a warning listing unmatched patches.

## Key rules

**Never edit `data/writhdeck-esp32.tcl` directly.** It is a generated file. All fixes go either into the source files under `../writhdeck/src/` (and then `make jimtcl` is re-run there) or into a new patch in `patch-esp32.py`.

**SPIFFS paths are absolute.** All document paths start with `/spiffs/docs/`. The `tilde-expand` proc maps `~` to `/spiffs` on ESP32 (set via `::HOME_DIR`).

**`exec` is not available.** JimTcl on ESP32 must be compiled without `jim-exec.c`. The `compat-jim.tcl` shim (already included in the build) handles the `stty` calls that would have gone through `exec`; the patches remove them entirely.

**After command requires JimTcl eventloop.** Build JimTcl with `jim-eventloop.c` enabled. The timer and autosave in writhdeck rely on `after 50` + `vwait` — these will silently break if the eventloop module is absent.

**Terminal size defaults to 24×80.** The `::tui_size_cache` variable is initialised to `{24 80}` by the TUI code. To change the default, set it in `data/writhdeck.ini` or override it in `boot-esp32.tcl` (if you add one). Phase 2 can implement the `esp32-terminal-size` C command to read size dynamically.

**Adding a C extension.** Create `src/jim_foo.c` + `src/jim_foo.h`, implement `Jim_FooInit(Jim_Interp *interp)`, call it in `main.cpp` after `Jim_InitStaticExtensions`, and add `jim_foo.c` to the PlatformIO `src_filter`.

## OLED display (Phase 2)

Implement the `jim_display_impl_*` stubs in `src/jim_display.c`:

```c
// Replace these no-ops with Adafruit SSD1306 calls:
static void jim_display_impl_init(void)             { /* Wire.begin(); display.begin(SSD1306_SWITCHCAPVCC, 0x3C); */ }
static void jim_display_impl_clear(void)            { /* display.clearDisplay(); */ }
static void jim_display_impl_flip(void)             { /* display.display(); */ }
static void jim_display_impl_invert(int v)          { /* display.invertDisplay(v); */ }
static void jim_display_impl_text(int r, int c, …) { /* display.setCursor(c*6, r*8); display.print(str); */ }
```

Character grid for SSD1306 128×64 with 6×8 font: **21 cols × 8 rows**.

Uncomment `lib_deps` in `platformio.ini` to add Adafruit SSD1306 + Adafruit GFX.

Then create `data/tui-oled.tcl` to intercept writhdeck's draw calls and route them to `display text` instead of ANSI escape codes.

## Debugging

Serial output at 115200 baud. ESP32 kernel logs are suppressed in `main.cpp` to avoid corrupting the TUI. To re-enable them, remove the `esp_log_set_vprintf` call.

JimTcl errors are printed to Serial after `tui-cleanup` (screen is already cleared), then the device idles in `loop()`. Reset the ESP32 to restart writhdeck.
