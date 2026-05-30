/*
 * main.cpp — WrithDeck ESP32 entry point
 *
 * Flow:
 *   1. Mount SPIFFS (documents + config + TCL scripts)
 *   2. Configure Serial (UART) as stdin/stdout for the TUI
 *   3. Create a JimTcl interpreter
 *   4. Register ESP32-specific Tcl extensions (display, etc.)
 *   5. Source /spiffs/writhdeck-esp32.tcl via streaming eval (see below)
 *   6. JimTcl's own event loop handles keyboard input and timers
 *
 * WHY streaming eval instead of Jim_EvalFile:
 *   Jim_EvalFile() loads the entire script into a single Jim_Obj string before
 *   evaluating it. The WrithDeck script is ~190 KB; the ESP32-WROOM-32 has only
 *   ~200-250 KB free heap after RTOS+Arduino init. The string allocation fails
 *   mid-way (malloc returns NULL), then memcpy(NULL+offset) crashes.
 *   esp32_eval_file_stream() evaluates one top-level command at a time, keeping
 *   only the current command (~1-10 KB) in RAM.
 *
 * Serial wiring:
 *   Connect any ANSI-capable terminal at 115200 baud.
 *   PlatformIO: `pio device monitor`
 *   Linux/macOS: screen /dev/ttyUSB0 115200
 */

#include <Arduino.h>
#include <SPIFFS.h>
#include <cstdlib>
#include <cstring>

#ifdef BOARD_HAS_FABGL
#include <fabgl.h>
#include "esp_vfs.h"

static fabgl::VGAController DisplayController;
static fabgl::PS2Controller  PS2Controller;
static fabgl::Terminal       Terminal;

static ssize_t fabgl_vfs_write(int fd, const void *data, size_t size)
{
    for (size_t i = 0; i < size; i++)
        Terminal.write(((const uint8_t *)data)[i]);
    return (ssize_t)size;
}

static ssize_t fabgl_vfs_read(int fd, void *data, size_t size)
{
    /* Non-blocking read — blocking is handled by jim_esp32_serial_read hook */
    uint8_t *buf = (uint8_t *)data;
    size_t got = 0;
    while (got < size && Terminal.available())
        buf[got++] = (uint8_t)Terminal.read();
    return (ssize_t)got;
}

static void fabgl_stdio_init(void)
{
    static const esp_vfs_t vfs = {
        .flags = ESP_VFS_FLAG_DEFAULT,
        .write = fabgl_vfs_write,
        .read  = fabgl_vfs_read,
    };
    esp_vfs_register("/dev/tty0", &vfs, NULL);
    freopen("/dev/tty0", "w", stdout);
    setvbuf(stdout, NULL, _IONBF, 0);  /* unbuffered — ANSI sequences must not be split */
    freopen("/dev/tty0", "r", stdin);
}
#endif

/* JimTcl needs a large stack — default Arduino task (8 KB) is not enough */
SET_LOOP_TASK_STACK_SIZE(65536);

#ifdef BOARD_HAS_PSRAM
/*
 * PSRAM fallback allocator.
 * JimTcl uses malloc/realloc for all its data (proc bodies, token arrays, etc.).
 * proc tui-editor alone needs ~130 KB; DRAM (~270 KB free) is insufficient.
 * When DRAM runs out, these wrappers retry from PSRAM (4 MB on WROVER/VGA32).
 * Enabled by -Wl,--wrap=malloc -Wl,--wrap=realloc in platformio.ini.
 */
extern "C" {
    extern void *__real_malloc(size_t s);
    extern void *__real_realloc(void *p, size_t s);

    void *__wrap_malloc(size_t s) {
        void *r = __real_malloc(s);
        if (!r && s > 0)
            r = heap_caps_malloc(s, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        return r;
    }

    void *__wrap_realloc(void *p, size_t s) {
        if (!s) { free(p); return nullptr; }
        void *r = __real_realloc(p, s);
        if (!r)
            r = heap_caps_realloc(p, s, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        return r;
    }
}
#endif

extern "C" {
#include "jim.h"

/*
 * Blocking Serial read for JimTcl stdin.
 *
 * The Arduino framework sets UART VFS to non-blocking mode, so the standard
 * read(0,buf,1) syscall returns 0 bytes immediately when no data is
 * available — even after fcntl clears O_NDELAY.  This function is set as
 * a callback in jimimports.c so JimReadCmd uses it for "read stdin N"
 * when stdin is in blocking mode.
 *
 * Declared extern "C" so that the C translation unit (jimimports.c) can
 * reference it via the jim_esp32_serial_read function pointer.
 */
extern int (*jim_esp32_serial_avail)(void);
extern int (*jim_esp32_serial_read)(char *buf, int n);

static int esp32_serial_avail(void)
{
    return Serial.available();
}

static int esp32_serial_read_blocking(char *buf, int n)
{
    for (int i = 0; i < n; i++) {
        while (!Serial.available()) {
            vTaskDelay(1 / portTICK_PERIOD_MS);
        }
        buf[i] = (char)Serial.read();
    }
    return n;
}

} // extern "C"

#include "jim_display.h"

#define WRITHDECK_BAUD   115200
#define WRITHDECK_SCRIPT "/spiffs/writhdeck-esp32.tcl"

static Jim_Interp *interp = nullptr;

static int esp32_log_vprintf(const char *fmt, va_list args) {
    (void)fmt; (void)args;
    return 0;
}

/*
 * esp32_eval_file_stream — evaluate a TCL file one top-level command at a time.
 *
 * Tracks { } depth and string/comment/escape state to detect command boundaries.
 * When depth returns to 0 at a newline (no backslash continuation), the
 * accumulated buffer is eval'd and freed before reading the next command.
 * Peak memory = size of the largest single proc definition, typically < 10 KB.
 */
static int esp32_eval_file_stream(Jim_Interp *interp, const char *filename)
{
    FILE *fp = fopen(filename, "r");
    if (!fp) {
        Jim_SetResultString(interp, "couldn't open script file", -1);
        return JIM_ERR;
    }

    char  *buf     = nullptr;
    size_t buf_cap = 0;
    size_t buf_len = 0;

    /* Parser state */
    int depth   = 0;   /* nesting depth of { } pairs              */
    int in_str  = 0;   /* inside double-quoted "string"           */
    int escaped = 0;   /* previous char was backslash             */
    int in_cmt  = 0;   /* inside # comment                        */
    int at_bol  = 1;   /* at beginning of a logical command       */

    int rc = JIM_OK;
    int ch;

    while ((ch = fgetc(fp)) != EOF) {
        char c = (char)ch;

        /* Grow buffer as needed (doubles each time) */
        if (buf_len + 2 > buf_cap) {
            buf_cap = buf_cap ? buf_cap * 2 : 512;
            char *nb = (char *)realloc(buf, buf_cap);
            if (!nb) { rc = JIM_ERR; goto done; }
            buf = nb;
        }
        buf[buf_len++] = c;
        buf[buf_len]   = '\0';

        /* --- state machine --- */

        if (escaped) {
            escaped = 0;
            /* backslash-newline is a continuation: don't treat \n as separator */
            continue;
        }
        if (c == '\\') {
            escaped = 1;
            at_bol  = 0;
            continue;
        }

        if (in_cmt) {
            if (c == '\n') { in_cmt = 0; at_bol = 1; }
            continue;
        }

        if (in_str) {
            if (c == '"') in_str = 0;
            /* don't update depth inside strings */
            continue;
        }

        /* Normal character */
        switch (c) {
        case '{':                   depth++;                     break;
        case '}': if (depth > 0)   depth--;                     break;
        /* Inside {…} (depth>0) the " is a literal character, not a string
         * delimiter — only enter string mode at the top level (depth==0). */
        case '"': if (depth == 0)   in_str = 1;                  break;
        case '#':
            if (at_bol && depth == 0) { in_cmt = 1; continue; }
            break;
        }

        if (c == '\n') {
            at_bol = 1;
            if (depth == 0 && !in_str && buf_len > 0) {
                rc = Jim_Eval(interp, buf);
                if (rc == JIM_RETURN) { rc = JIM_OK; goto done; }
                if (rc != JIM_OK)     goto done;
                buf_len  = 0;
                buf[0]   = '\0';
                /* at_bol already 1 */
            }
        } else if (c != ' ' && c != '\t') {
            at_bol = 0;
        }
    }

    /* Trailing content without final newline */
    if (rc == JIM_OK && buf && buf_len > 0) {
        rc = Jim_Eval(interp, buf);
        if (rc == JIM_RETURN) rc = JIM_OK;
    }

done:
    free(buf);
    fclose(fp);
    return rc;
}

void setup() {
#ifdef BOARD_HAS_FABGL
    /*
     * Phase 3 — VGA + PS/2 via FabGL.
     *
     * Initialise FabGL before everything else so that stdin/stdout (fd 0/1)
     * are redirected to the VGA terminal before JimTcl's aio layer creates
     * the stdin/stdout channel objects.
     *
     * FabGL VGA32 pinout (ESP32-WROVER-B):
     *   VGA: R1=22 R2=21 G1=19 G2=18 B1=5 B2=4 HSync=23 VSync=15
     *   PS/2: CLK=32 DATA=33
     */
    PS2Controller.begin(GPIO_NUM_33, GPIO_NUM_32);
    DisplayController.begin();
    DisplayController.setResolution(VGA_640x480_60Hz);

    Terminal.begin(&DisplayController);
    Terminal.connectLocally();
    Terminal.setBackgroundColor(fabgl::Color::Black);
    Terminal.setForegroundColor(fabgl::Color::BrightWhite);
    Terminal.clear();
    Terminal.write("\033[?25l");  /* hide cursor during init */

    fabgl_stdio_init();           /* redirect fd 0/1 → FabGL Terminal */
#else
    Serial.begin(WRITHDECK_BAUD);
    while (!Serial) { delay(10); }
#endif

    esp_log_set_vprintf(esp32_log_vprintf);

    if (!SPIFFS.begin(/*formatOnFail=*/true)) {
        fprintf(stdout, "\r\nSPIFFS mount failed — cannot start WrithDeck\r\n");
        fflush(stdout);
        return;
    }

    {
        FILE *f = fopen(WRITHDECK_SCRIPT, "r");
        if (!f) {
            fprintf(stdout, "\r\n[ERROR] " WRITHDECK_SCRIPT " not found.\r\nRun:  pio run -t uploadfs\r\n");
            fflush(stdout);
            return;
        }
        fclose(f);
    }

    interp = Jim_CreateInterp();
    if (!interp) {
        fprintf(stdout, "\r\n[ERROR] Jim_CreateInterp() failed\r\n");
        fflush(stdout);
        return;
    }

    Jim_RegisterCoreCommands(interp);
    Jim_InitStaticExtensions(interp);
    Jim_DisplayInit(interp);

#ifdef BOARD_HAS_FABGL
    /* FabGL keyboard hooks — replace Serial hooks with Terminal hooks */
    jim_esp32_serial_avail = []() -> int { return Terminal.available(); };
    jim_esp32_serial_read  = [](char *buf, int n) -> int {
        for (int i = 0; i < n; i++) {
            while (!Terminal.available()) { vTaskDelay(1 / portTICK_PERIOD_MS); }
            buf[i] = (char)Terminal.read();
        }
        return n;
    };
#else
    /* Provide Serial I/O hooks for stdin — UART VFS is non-blocking by default */
    jim_esp32_serial_avail = esp32_serial_avail;
    jim_esp32_serial_read  = esp32_serial_read_blocking;
#endif

    /*
     * Set stdout to unbuffered (WBUF_OPT_NONE).
     *
     * By default JimTcl uses line-buffering for tty channels.  Since
     * WrithDeck uses puts -nonewline for all ANSI output, data accumulates
     * in the write buffer and is only flushed at explicit "flush stdout"
     * calls.  When that buffer lives in PSRAM, partial UART writes +
     * heap_caps_realloc can corrupt mid-sequence bytes, producing NUL bytes
     * in the middle of ANSI escape sequences.  Unbuffered mode flushes
     * every write immediately, eliminating the issue.
     */
    Jim_Eval(interp, "stdout buffering none");

#ifdef BOARD_HAS_FABGL
    /* Override terminal size for VGA 640×480 with FabGL default 8×16 font.
     * Query the actual size from the terminal object; fall back to 80×30. */
    {
        int cols = Terminal.getColumns();
        int rows = Terminal.getRows();
        if (cols <= 0) cols = 80;
        if (rows <= 0) rows = 30;
        char cmd[64];
        snprintf(cmd, sizeof(cmd), "set ::tui_size_cache {%d %d}", rows, cols);
        Jim_Eval(interp, cmd);
        /* Show cursor now that WrithDeck will manage it */
        Terminal.write("\033[?25h");
    }
#endif

    /* ESP32 has no command-line args — set ::argv and ::argc before the script reads them */
    Jim_Eval(interp, "set ::argv {}; set ::argc 0");

    int rc = esp32_eval_file_stream(interp, WRITHDECK_SCRIPT);
    if (rc != JIM_OK) {
        const char *err = Jim_GetString(Jim_GetResult(interp), nullptr);
        fprintf(stdout, "\r\n[WrithDeck error] %s\r\n", err ? err : "(unknown)");
        Jim_Obj *ei = Jim_GetGlobalVariableStr(interp, "errorInfo", JIM_ERRMSG);
        if (ei)
            fprintf(stdout, "Stack:\r\n%s\r\n", Jim_GetString(ei, nullptr));
        fflush(stdout);
    }

    Jim_FreeInterp(interp);
    interp = nullptr;

    fprintf(stdout, "\r\n[WrithDeck exited — reset to restart]\r\n");
    fflush(stdout);
}

void loop() {
    delay(1000);
}
