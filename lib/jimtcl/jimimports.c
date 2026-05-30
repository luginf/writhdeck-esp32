/* jimimports.c — static extension registration for ESP32
 *
 * Lists exactly the JimTcl modules compiled into the firmware.
 * Must match the srcFilter list in library.json.
 *
 * Generated manually for ESP32 (replaces the ./configure-generated version).
 */

#include "jim.h"

extern int Jim_clockInit(Jim_Interp *interp);
extern int Jim_ArrayInit(Jim_Interp *interp);
extern int Jim_EventloopInit(Jim_Interp *interp);
extern int Jim_RegexpInit(Jim_Interp *interp);
extern int Jim_FileInit(Jim_Interp *interp);
extern int Jim_StdioInit(Jim_Interp *interp);

void Jim_InitStaticExtensions(Jim_Interp *interp)
{
    Jim_clockInit(interp);
    Jim_ArrayInit(interp);
    Jim_EventloopInit(interp);
    Jim_RegexpInit(interp);
    Jim_FileInit(interp);
    Jim_StdioInit(interp);
}
