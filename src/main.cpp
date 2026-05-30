/*
 * main.cpp — WrithDeck ESP32 entry point
 *
 * Flow:
 *   1. Mount SPIFFS (documents + config + TCL scripts)
 *   2. Configure Serial (UART) as stdin/stdout for the TUI
 *   3. Create a JimTcl interpreter
 *   4. Register ESP32-specific Tcl extensions (display, etc.)
 *   5. Source /spiffs/writhdeck-esp32.tcl  ← runs the full editor
 *   6. JimTcl's own event loop handles keyboard input and timers
 *
 * Serial wiring:
 *   Connect any ANSI-capable terminal at 115200 baud.
 *   PlatformIO: `pio device monitor`
 *   Linux/macOS: screen /dev/ttyUSB0 115200
 *
 * SPIFFS must be uploaded before first run:
 *   pio run -t uploadfs
 *
 * To regenerate writhdeck-esp32.tcl after updating the main codebase:
 *   python3 tools/patch-esp32.py
 *   pio run -t uploadfs
 */

#include <Arduino.h>
#include <SPIFFS.h>

extern "C" {
#include "jim.h"
}

#include "jim_display.h"

/* UART baud rate — match your terminal emulator */
#define WRITHDECK_BAUD 115200

/* Path to the main TCL script on SPIFFS */
#define WRITHDECK_SCRIPT "/spiffs/writhdeck-esp32.tcl"

static Jim_Interp *interp = nullptr;

/* Redirect ESP32 log output away from the TUI serial port */
static int esp32_log_vprintf(const char *fmt, va_list args) {
    (void)fmt; (void)args;
    return 0;
}

void setup() {
    Serial.begin(WRITHDECK_BAUD);
    while (!Serial) { delay(10); }

    /* Silence ESP32 kernel logs so they don't corrupt the TUI */
    esp_log_set_vprintf(esp32_log_vprintf);

    /* Mount SPIFFS — format on first boot if not yet initialised */
    if (!SPIFFS.begin(/*formatOnFail=*/true)) {
        Serial.println("\r\nSPIFFS mount failed — cannot start WrithDeck");
        return;
    }

    /* Verify the TCL script is present */
    if (!SPIFFS.exists(WRITHDECK_SCRIPT)) {
        Serial.println("\r\n[ERROR] " WRITHDECK_SCRIPT " not found.");
        Serial.println("Run:  pio run -t uploadfs");
        return;
    }

    /* Create JimTcl interpreter */
    interp = Jim_CreateInterp();
    if (!interp) {
        Serial.println("\r\n[ERROR] Jim_CreateInterp() failed");
        return;
    }

    Jim_RegisterCoreCommands(interp);

    /*
     * Register static extensions compiled into the firmware.
     * Adjust the list in Jim_InitStaticExtensions() to match
     * the modules enabled in lib/jimtcl/jim_config.h.
     */
    Jim_InitStaticExtensions(interp);

    /* Phase 2: OLED display commands (no-ops in Phase 1) */
    Jim_DisplayInit(interp);

    /* Source the writhdeck script — this runs the full editor */
    int rc = Jim_EvalFile(interp, WRITHDECK_SCRIPT);
    if (rc != JIM_OK) {
        Jim_MakeErrorMessage(interp);
        const char *err = Jim_GetString(Jim_GetResult(interp), nullptr);
        Serial.printf("\r\n[WrithDeck error] %s\r\n", err ? err : "(unknown)");
    }

    Jim_FreeInterp(interp);
    interp = nullptr;

    Serial.println("\r\n[WrithDeck exited — reset to restart]");
}

void loop() {
    /*
     * JimTcl's event loop runs entirely inside setup() via tui-main.
     * After the editor exits, we idle here.
     */
    delay(1000);
}
