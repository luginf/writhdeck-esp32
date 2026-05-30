# JimTcl — ESP32 library

Place the JimTcl source files here before building.

## Getting the sources

`lib/jimtcl/` already contains `library.json`, `jimimports.c` and this README,
so a direct `git clone .` will fail. Clone to a temporary location instead, then
merge the sources in:

```bash
git clone https://github.com/msteveb/jimtcl.git /tmp/jimtcl
cp -a /tmp/jimtcl/. lib/jimtcl/

cd lib/jimtcl
./configure --minimal          # generate jimautoconf.h for your host
cd ../..
python3 tools/patch-jimtcl.py  # immediately patch it for ESP32

# patch-jimtcl.py disables PTY, fork, dlopen, Unix sockets and other Linux-only
# features, and sets TCL_LIBRARY=/spiffs and TCL_PLATFORM_OS=esp32.
# Run it every time you re-run ./configure.
```

## Required modules

Enable these in `jim_config.h` (or pass as `-D` build flags):

| Module            | Required | Notes |
|-------------------|----------|-------|
| `jim-stdio.c`     | Yes      | `open`, `read`, `puts`, `flush` |
| `jim-eventloop.c` | Yes      | `after`, `vwait` (timer + autosave) |
| `jim-regexp.c`    | Yes      | Syntax highlighting, INI parser |
| `jim-clock.c`     | Yes      | `clock seconds`, `clock format` |
| `jim-string.c`    | Yes      | Extended string operations |
| `jim-array.c`     | Yes      | `array` command |
| `jim-file.c`      | Yes      | `file exists`, `file join`, etc. |
| `jim-exec.c`      | **No**   | No `exec` on ESP32 |
| `jim-posix.c`     | **No**   | Not available on ESP32 |
| `jim-ssl.c`       | **No**   | Not needed |
| `jim-readline.c`  | **No**   | Not needed |

## ESP32-specific notes

- JimTcl reads `stdin` / writes `stdout` via the C stdlib FILE handles.
  On ESP32-Arduino, these are mapped to UART0 (Serial) automatically.
- SPIFFS is mounted at `/spiffs` by `main.cpp` before JimTcl starts.
  All `file` operations use POSIX paths (`/spiffs/docs/myfile.txt`).
- `exec` is not available — the `compat-jim.tcl` shim handles this
  gracefully (it only uses `exec stty` which is overridden by the ESP32 boot).
- Recommended build flags for minimum flash size: `-Os -DJIM_EMBEDDED=1`
