/*
 * jim_display.c — JimTcl extension: OLED display commands (Phase 2)
 *
 * Phase 1 (UART only): all commands are no-ops — the TUI renders via ANSI
 * over the serial terminal, no local display needed.
 *
 * Phase 2: replace the stub functions below with real Adafruit SSD1306 calls.
 * Link against Adafruit_SSD1306 + Adafruit_GFX (see platformio.ini lib_deps).
 *
 * TCL backend for OLED rendering lives in data/tui-oled.tcl — it intercepts
 * writhdeck's draw calls and maps them to these C commands.
 */

#include "jim.h"
#include "jim_display.h"

/* ---- Hardware stubs (replace for Phase 2) -------------------------------- */

static void jim_display_impl_init(void)    { /* TODO: Wire.begin(); display.begin() */ }
static void jim_display_impl_clear(void)   { /* TODO: display.clearDisplay() */ }
static void jim_display_impl_flip(void)    { /* TODO: display.display() */ }
static void jim_display_impl_invert(int v) { (void)v; /* TODO: display.invertDisplay(v) */ }

/* Character grid dimensions for SSD1306 128x64 with 6x8 font */
#define DISPLAY_COLS 21
#define DISPLAY_ROWS  8

static void jim_display_impl_text(int row, int col, const char *str) {
    (void)row; (void)col; (void)str;
    /*
     * TODO (Phase 2):
     *   display.setCursor(col * 6, row * 8);
     *   display.setTextSize(1);
     *   display.setTextColor(WHITE);
     *   display.print(str);
     */
}

/* ---- Tcl command handlers ------------------------------------------------ */

static int DisplayCmd(Jim_Interp *interp, int argc, Jim_Obj *const *argv) {
    const char *sub;
    if (argc < 2) {
        Jim_WrongNumArgs(interp, 1, argv, "subcommand ?args?");
        return JIM_ERR;
    }
    sub = Jim_GetString(argv[1], NULL);

    if (strcmp(sub, "init") == 0) {
        jim_display_impl_init();
        return JIM_OK;
    }
    if (strcmp(sub, "clear") == 0) {
        jim_display_impl_clear();
        return JIM_OK;
    }
    if (strcmp(sub, "flip") == 0) {
        jim_display_impl_flip();
        return JIM_OK;
    }
    if (strcmp(sub, "invert") == 0) {
        long v = 0;
        if (argc < 3) { Jim_WrongNumArgs(interp, 2, argv, "0|1"); return JIM_ERR; }
        Jim_GetLong(interp, argv[2], &v);
        jim_display_impl_invert((int)v);
        return JIM_OK;
    }
    if (strcmp(sub, "text") == 0) {
        long row = 0, col = 0;
        const char *str;
        if (argc < 5) { Jim_WrongNumArgs(interp, 2, argv, "row col string"); return JIM_ERR; }
        Jim_GetLong(interp, argv[2], &row);
        Jim_GetLong(interp, argv[3], &col);
        str = Jim_GetString(argv[4], NULL);
        jim_display_impl_text((int)row, (int)col, str);
        return JIM_OK;
    }
    if (strcmp(sub, "size") == 0) {
        Jim_Obj *result = Jim_NewListObj(interp, NULL, 0);
        Jim_ListAppendElement(interp, result, Jim_NewIntObj(interp, DISPLAY_ROWS));
        Jim_ListAppendElement(interp, result, Jim_NewIntObj(interp, DISPLAY_COLS));
        Jim_SetResult(interp, result);
        return JIM_OK;
    }

    Jim_SetResultFormatted(interp, "unknown display subcommand: %s", sub);
    return JIM_ERR;
}

int Jim_DisplayInit(Jim_Interp *interp) {
    Jim_CreateCommand(interp, "display", DisplayCmd, NULL, NULL);
    return JIM_OK;
}
