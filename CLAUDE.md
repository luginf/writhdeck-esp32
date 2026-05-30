# CLAUDE.md

This file provides guidance to Claude Code when working with the WrithDeck ESP32 port.

## Project overview

WrithDeck running on ESP32 via JimTcl. The TCL codebase is **unchanged** — a Python script patches the JimTcl build for the ESP32 environment (paths, stty removal). The C layer initialises SPIFFS and the JimTcl interpreter; the full editor logic stays in Tcl.

- **Phase 1** — UART terminal (ANSI TUI over USB serial) ✅ working
- **Phase 2** — OLED I2C/SPI via `jim_display.c` extension (stubs only)
- **Phase 3** — VGA output + PS/2 keyboard via FabGL (`env:vga32-fabgl`, code written)

## Build environments

| env | Board | Interface | PSRAM | Notes |
|---|---|---|---|---|
| `vga32` | FabGL VGA32 (WROVER-B) | UART 115200 | ✓ | **default** |
| `vga32-fabgl` | FabGL VGA32 (WROVER-B) | VGA + PS/2 | ✓ | Phase 3 |
| `ttgo` | LilyGO TTGO (WROVER) | UART 115200 | ✓ | |
| `esp32dev` | Generic DevKit | UART 115200 | ✗ | Insufficient RAM for WrithDeck |

**ESP32-WROOM-32 without PSRAM is insufficient.** `proc tui-editor` alone compiles to ~130 KB token array — requires PSRAM.

## Build workflow

```sh
# 1. Add JimTcl sources (once)
cd lib/jimtcl && git clone https://github.com/msteveb/jimtcl.git .
./configure --minimal && cd ../..
python3 tools/patch-jimtcl.py

# 2. Regenerate patched TCL script whenever writhdeck-jim.tcl changes
python3 tools/patch-esp32.py

# 3. Flash firmware + SPIFFS
pio run -e vga32 -t upload
pio run -e vga32 -t uploadfs

# 4. Open terminal (UART)
pio device monitor

# For VGA+PS/2 (Phase 3):
pio run -e vga32-fabgl -t upload
pio run -e vga32-fabgl -t uploadfs
```

## Key files

| File | Purpose |
|---|---|
| `src/main.cpp` | ESP32 entry point — SPIFFS, UART/FabGL, JimTcl interpreter |
| `src/jim_display.c/h` | JimTcl `display` commands (stubs in Phase 1/3) |
| `data/writhdeck-esp32.tcl` | **Generated** — do not edit by hand |
| `data/writhdeck.ini` | Default config for ESP32 (edit freely) |
| `tools/patch-esp32.py` | Generates `writhdeck-esp32.tcl` from `writhdeck-jim.tcl` |
| `lib/jimtcl/jimimports.c` | JimTcl static extensions + all ESP32 compatibility fixes |
| `partitions.csv` | Custom partition table: app 1.4 MB + SPIFFS 2.5 MB |

## What `patch-esp32.py` changes

Eight targeted text substitutions + one regex pass on `../writhdeck/writhdeck-jim.tcl`:

1. Replace the `#!/bin/sh` polyglot header with an ESP32 comment
2. `HOME_DIR` → hardcoded `/spiffs`
3. `DOCS_DIR_DEFAULT` → `/spiffs/docs`, `INI_FILE` → `/spiffs/writhdeck.ini`
4. `tui-init` — remove `stty raw -echo` calls
5. `tui-cleanup` — remove `stty` restore
6. `tui-size` — remove `stty size` poll; query via `esp32-terminal-size` C command if registered
7. `tui-main` — remove Windows platform guard and `stty -g` terminal check
8. `file mkdir` — no-op on SPIFFS (flat filesystem)
9. (regex) Remove all non-English `dict set ::i18n LANG {…}` blocks (~7 KB RAM)

## Key rules

**Never edit `data/writhdeck-esp32.tcl` directly.** All fixes go into the source under `../writhdeck/src/` or into a new patch in `patch-esp32.py`.

**SPIFFS paths are absolute.** All document paths start with `/spiffs/docs/`.

**`exec` is not available.** Build JimTcl without `jim-exec.c`.

**After/vwait require the eventloop.** Build with `jim-eventloop.c`.

## `jimimports.c` — all compatibility fixes

All ESP32 JimTcl compatibility lives in `lib/jimtcl/jimimports.c`:

### Global I/O wrappers
JimTcl only exposes I/O as channel subcommands (`$fh close`, `$fh read`). WrithDeck uses standard Tcl free-standing forms. Registered global wrappers:
- `close`, `flush`, `eof` — dispatch to `$ch close/flush/eof`
- `gets channelId ?varname?` — dispatches to `$ch gets`
- `read ?-nonewline? channelId ?n?` — dispatches to `$ch read` (with ESP32 Serial hook, see below)
- `fconfigure ch ?-blocking 0/1? ?-translation v? ?-buffering v?` — maps to `ndelay`, `translation`, `buffering` subcommands; silently ignores `-encoding`
- `puts` — replaces the debug-only `Jim_PutsCoreCommand` with full 4-form support

### readdir + glob
- `readdir ?-nocomplain? dir` — POSIX opendir/readdir (works on SPIFFS via VFS)
- `glob` — Tcl proc implementation using `readdir` (ported from `jimtcl/autosetup/jimsh0.c`)

### dict ensemble subcommands
JimTcl's C switch falls through to `Jim_EvalEnsemble` for some dict subcommands. That lookup expects a command named with a literal space (e.g. `"dict for"`):
- `"dict for"` — iterates dict key-value pairs using `Jim_DictPairs`
- `"dict incr"` — increments a dict value by key

### ESP32 Serial stdin hooks
```c
int (*jim_esp32_serial_avail)(void)       = NULL;  /* → Serial.available() */
int (*jim_esp32_serial_read)(char *buf, int n) = NULL;  /* → Serial.read() loop */
int jim_stdin_blocking = 1;
```

`JimReadCmd` intercepts ALL `read stdin N` calls:
- **Non-blocking** (`jim_stdin_blocking=0`): returns `""` if `serial_avail()==0`, else reads immediately
- **Blocking** (`jim_stdin_blocking=1`): calls `serial_read()` which waits via `Serial.available()` loop

`JimFconfigureCmd` updates `jim_stdin_blocking` when `-blocking` is set for stdin.

**Why:** The Arduino framework calls `esp_vfs_dev_uart_use_nonblocking(0)`, making `read(fd=0, buf, 1)` return 0 bytes immediately even when O_NDELAY is cleared. Both blocking and non-blocking reads must go through the Serial API.

## stdout unbuffered — NUL byte fix

`main.cpp` evals `stdout buffering none` after `Jim_InitStaticExtensions`.

**Why:** JimTcl line-buffers tty channels. Since WrithDeck uses `puts -nonewline` for all ANSI output (no newlines), data accumulates in `af->writebuf`. When that buffer lives in PSRAM and is realloc'd during partial UART TX writes, `heap_caps_realloc` can corrupt mid-sequence bytes, producing NUL bytes inside ANSI escape codes.

## Phase 3 — VGA + PS/2 via FabGL

Conditional on `#ifdef BOARD_HAS_FABGL` in `main.cpp`.

**Init order** (must be before `Jim_CreateInterp`):
1. `PS2Controller.begin(GPIO_NUM_33, GPIO_NUM_32)`
2. `DisplayController.begin()` + `setResolution(VGA_640x480_60Hz)`
3. `Terminal.begin(&DisplayController)` + `connectLocally()`
4. `fabgl_stdio_init()` — registers VFS `/dev/tty0`, `freopen` stdin/stdout to it

**Why before interpreter:** `Jim_aioInit` creates stdin/stdout channels from `fileno(stdin/stdout)`. After `freopen`, fd 0/1 point to FabGL VFS. The channel objects reference fd 0/1 by number, so subsequent `write(1,...)` / `read(0,...)` go to FabGL automatically.

**Keyboard hooks:** After init, `jim_esp32_serial_avail` and `jim_esp32_serial_read` are replaced with lambdas using `Terminal.available()` / `Terminal.read()`.

**Terminal size:** `Terminal.getColumns()` / `Terminal.getRows()` → `set ::tui_size_cache {rows cols}`.

## Streaming eval (`esp32_eval_file_stream`)

`Jim_EvalFile` loads the entire script (184 KB) at once — crash. `esp32_eval_file_stream` evaluates one top-level command at a time.

Parser rules:
- Track `{` / `}` depth; eval when depth returns to 0 at a newline
- `\` escapes the next character (no depth or string change)
- `#` at start of command and depth 0 → comment
- **`"` starts string mode only at depth 0** — inside `{…}`, `"` is a literal

The depth-0 rule for `"` is critical: `set re {"regex}"}` inside a proc body (depth > 0) would otherwise mis-track the closing `}`.

## RAM requirements

| Stage | Heap used |
|---|---|
| JimTcl init (CreateInterp + CoreCmds + extensions) | ~22 KB |
| Script loading (325 evals) | ~130 KB |
| First proc call (JimTcl compiles token arrays) | ~120 KB+ |
| **Total needed** | **≥ 270 KB** |

**WROOM-32 without PSRAM is insufficient.** Use any PSRAM board. PSRAM fallback: `--wrap=malloc/realloc` + `heap_caps_malloc(MALLOC_CAP_SPIRAM)` in `main.cpp`.

**Future:** Refactor `proc tui-editor` (52 KB source → ~130 KB token array) into sub-procs < 10 KB each to reduce peak allocation.

## Debugging

Serial output at 115200 baud. ESP32 kernel logs are suppressed in `main.cpp` to avoid corrupting the TUI. To re-enable: remove the `esp_log_set_vprintf` call.

JimTcl errors are printed via `fprintf(stdout, ...)` after `tui-cleanup`, then the device idles in `loop()`.
