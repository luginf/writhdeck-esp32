#ifndef JIM_DISPLAY_H
#define JIM_DISPLAY_H

/*
 * jim_display.h — JimTcl extension: OLED display commands (Phase 2)
 *
 * Exposes these Tcl commands:
 *
 *   display init                    — init I2C/SPI, clear screen
 *   display clear                   — fill screen with background color
 *   display text <row> <col> <str>  — write string at character grid position
 *   display flip                    — push framebuffer to physical display
 *   display invert <0|1>            — invert colors (1 = inverted / light mode)
 *   display size                    — returns {rows cols} of character grid
 *
 * Character grid:
 *   Font: 6x8 pixels (standard 5x7 + spacing)
 *   128x64 OLED  → 21 cols × 8 rows
 *   128x32 OLED  → 21 cols × 4 rows
 *
 * To enable: uncomment lib_deps in platformio.ini and implement the
 *            jim_display_impl_* stubs in jim_display.c.
 */

#ifdef __cplusplus
extern "C" {
#endif

struct Jim_Interp;
int Jim_DisplayInit(struct Jim_Interp *interp);

#ifdef __cplusplus
}
#endif

#endif /* JIM_DISPLAY_H */
