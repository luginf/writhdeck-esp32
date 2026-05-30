/* jimimports.c — static extension registration for ESP32
 *
 * Lists exactly the JimTcl modules compiled into the firmware.
 * Must match the srcFilter list in library.json.
 *
 * JimTcl naming convention: Jim_<module>Init  (module starts lowercase)
 * e.g. jim-array.c → Jim_arrayInit   (NOT Jim_ArrayInit)
 *
 * Order matters: aio must come before stdio (stdio depends on aio channels).
 */

#include "jim.h"
#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

/*
 * ESP32 Serial I/O hooks.
 *
 * The Arduino framework sets UART0 VFS to non-blocking mode
 * (esp_vfs_dev_uart_use_nonblocking), so read(0,buf,1) always returns 0
 * bytes immediately even when O_NDELAY is cleared.  We hook all stdin
 * reads through two function pointers set by main.cpp:
 *
 *   jim_esp32_serial_avail  — returns Serial.available() count
 *   jim_esp32_serial_read   — blocks until n bytes are read via Serial.read()
 *
 * JimReadCmd uses them for both the blocking and non-blocking paths:
 *   blocking=1 → wait for n chars (jim_esp32_serial_read)
 *   blocking=0 → return "" if no data, else read available chars
 */
int (*jim_esp32_serial_avail)(void)       = NULL;
int (*jim_esp32_serial_read)(char *buf, int n) = NULL;

/* Tracks the blocking state of stdin as set by fconfigure -blocking */
int jim_stdin_blocking = 1;  /* 1 = blocking (default), 0 = non-blocking */

extern int Jim_clockInit(Jim_Interp *interp);
extern int Jim_aioInit(Jim_Interp *interp);
extern int Jim_eventloopInit(Jim_Interp *interp);
extern int Jim_fileInit(Jim_Interp *interp);
extern int Jim_arrayInit(Jim_Interp *interp);
extern int Jim_regexpInit(Jim_Interp *interp);

/* ---- readdir + glob -------------------------------------------------------- */

/*
 * readdir ?-nocomplain? dirPath
 *
 * Returns a list of filenames in dirPath (skipping . and ..).
 * Works on SPIFFS via ESP-IDF VFS opendir/readdir/closedir.
 */
static int Jim_ReaddirCmd(Jim_Interp *interp, int argc, Jim_Obj *const *argv)
{
    const char *dirPath;
    DIR *dirPtr;
    struct dirent *entryPtr;
    int nocomplain = 0;

    if (argc == 3 && Jim_CompareStringImmediate(interp, argv[1], "-nocomplain"))
        nocomplain = 1;
    if (argc != 2 && !nocomplain) {
        Jim_WrongNumArgs(interp, 1, argv, "?-nocomplain? dirPath");
        return JIM_ERR;
    }
    dirPath = Jim_String(argv[1 + nocomplain]);
    dirPtr  = opendir(dirPath);
    if (!dirPtr) {
        if (nocomplain) return JIM_OK;
        Jim_SetResultString(interp, strerror(errno), -1);
        return JIM_ERR;
    }
    Jim_Obj *list = Jim_NewListObj(interp, NULL, 0);
    while ((entryPtr = readdir(dirPtr)) != NULL) {
        if (entryPtr->d_name[0] == '.') {
            if (entryPtr->d_name[1] == '\0') continue;
            if (entryPtr->d_name[1] == '.' && entryPtr->d_name[2] == '\0') continue;
        }
        Jim_ListAppendElement(interp, list, Jim_NewStringObj(interp, entryPtr->d_name, -1));
    }
    closedir(dirPtr);
    Jim_SetResult(interp, list);
    return JIM_OK;
}

/* glob Tcl implementation (from JimTcl autosetup/jimsh0.c).
 * Depends on "readdir" being registered first. */
static int Jim_globInit(Jim_Interp *interp)
{
    return Jim_EvalSource(interp, "glob.tcl", 1,
"proc glob.globdir {dir pattern} {\n"
"    if {[file exists $dir/$pattern]} { return [list $pattern] }\n"
"    set result {}\n"
"    foreach name [readdir -nocomplain $dir] {\n"
"        if {[string match $pattern $name]} {\n"
"            if {[string index $name 0] eq \".\" && [string index $pattern 0] ne \".\"} { continue }\n"
"            lappend result $name\n"
"        }\n"
"    }\n"
"    return $result\n"
"}\n"
"proc glob.explode {pattern} {\n"
"    set oldexp {}\n"
"    set newexp {\"\"}\n"
"    while 1 {\n"
"        set oldexp $newexp\n"
"        set newexp {}\n"
"        set ob [string first \\{ $pattern]\n"
"        set cb [string first \\} $pattern]\n"
"        if {$ob < $cb && $ob != -1} {\n"
"            set mid [string range $pattern 0 $ob-1]\n"
"            set subexp [lassign [glob.explode [string range $pattern $ob+1 end]] pattern]\n"
"            if {$pattern eq \"\"} { error \"unmatched open brace in glob pattern\" }\n"
"            set pattern [string range $pattern 1 end]\n"
"            foreach subs $subexp {\n"
"                foreach sub [split $subs ,] {\n"
"                    foreach old $oldexp { lappend newexp $old$mid$sub }\n"
"                }\n"
"            }\n"
"        } elseif {$cb != -1} {\n"
"            set suf [string range $pattern 0 $cb-1]\n"
"            set rest [string range $pattern $cb end]\n"
"            break\n"
"        } else {\n"
"            set suf $pattern\n"
"            set rest \"\"\n"
"            break\n"
"        }\n"
"    }\n"
"    foreach old $oldexp { lappend newexp $old$suf }\n"
"    list $rest {*}$newexp\n"
"}\n"
"proc glob.glob {base pattern} {\n"
"    set dir [file dirname $pattern]\n"
"    if {$pattern eq $dir || $pattern eq \"\"} {\n"
"        return [list [file join $base $dir] $pattern]\n"
"    } elseif {$pattern eq [file tail $pattern]} {\n"
"        set dir \"\"\n"
"    }\n"
"    set dirlist [glob.glob $base $dir]\n"
"    set pattern [file tail $pattern]\n"
"    set result {}\n"
"    foreach {realdir dir} $dirlist {\n"
"        if {![file isdir $realdir]} { continue }\n"
"        if {[string index $dir end] ne \"/\" && $dir ne \"\"} { append dir / }\n"
"        foreach name [glob.globdir $realdir $pattern] {\n"
"            lappend result [file join $realdir $name] $dir$name\n"
"        }\n"
"    }\n"
"    return $result\n"
"}\n"
"proc glob {args} {\n"
"    set nocomplain 0; set base \"\"; set tails 0; set n 0\n"
"    foreach arg $args {\n"
"        if {[info exists param]} {\n"
"            set $param $arg; unset param; incr n; continue\n"
"        }\n"
"        switch -glob -- $arg {\n"
"            -d* { set switch $arg; set param base }\n"
"            -n* { set nocomplain 1 }\n"
"            -ta* { set tails 1 }\n"
"            -- { incr n; break }\n"
"            -* { return -code error \"bad option \\\"$arg\\\": must be -directory, -nocomplain, -tails, or --\" }\n"
"            *  { break }\n"
"        }\n"
"        incr n\n"
"    }\n"
"    if {[info exists param]} { return -code error \"missing argument to \\\"$switch\\\"\" }\n"
"    if {[llength $args] <= $n} { return -code error \"wrong # args: should be \\\"glob ?options? pattern ?pattern ...?\\\"\" }\n"
"    set args [lrange $args $n end]\n"
"    set result {}\n"
"    foreach pattern $args {\n"
"        set escpattern [string map {\\\\\\\\ \\x01 \\\\\\{ \\x02 \\\\\\} \\x03 \\\\, \\x04} $pattern]\n"
"        set patexps [lassign [glob.explode $escpattern] rest]\n"
"        if {$rest ne \"\"} { return -code error \"unmatched close brace in glob pattern\" }\n"
"        foreach patexp $patexps {\n"
"            set patexp [string map {\\x01 \\\\\\\\ \\x02 \\{ \\x03 \\} \\x04 ,} $patexp]\n"
"            foreach {realname name} [glob.glob $base $patexp] {\n"
"                if {$tails} { lappend result $name } else { lappend result [file join $base $name] }\n"
"            }\n"
"        }\n"
"    }\n"
"    if {!$nocomplain && [llength $result] == 0} {\n"
"        set s [expr {([llength $args] > 1) ? \"s\" : \"\"}]\n"
"        return -code error \"no files matched glob pattern$s \\\"[join $args]\\\"\"\n"
"    }\n"
"    return $result\n"
"}\n"
    );
}

/* ---- dict ensemble subcommands missing from the C switch ------------------- */

/*
 * "dict for" {keyVar valVar} dictValue body
 *
 * Jim_DictCoreCommand handles many dict subcommands in a C switch, but
 * falls through to Jim_EvalEnsemble for others (append, for, incr, …).
 * The ensemble lookup tries to call a command literally named "dict for"
 * (with a space).  Register it here so it works without a Tcl stdlib.
 *
 * Ensemble calling convention: argv[0]="dict for", argv[1]=varlist,
 * argv[2]=dictValue, argv[3]=body  (argc=4).
 */
static int JimDictForCmd(Jim_Interp *interp, int argc, Jim_Obj *const *argv)
{
    Jim_Obj *varlist, *keyVar, *valVar, *body;
    Jim_Obj **pairs;
    int npairs, i, rc;

    if (argc != 4) {
        Jim_WrongNumArgs(interp, 1, argv, "vars dictionary script");
        return JIM_ERR;
    }
    varlist = argv[1];
    if (Jim_ListLength(interp, varlist) != 2) {
        Jim_SetResultString(interp, "vars must be a two-element list", -1);
        return JIM_ERR;
    }
    keyVar = Jim_ListGetIndex(interp, varlist, 0);
    valVar = Jim_ListGetIndex(interp, varlist, 1);
    body   = argv[3];

    pairs = Jim_DictPairs(interp, argv[2], &npairs);
    if (!pairs) return JIM_ERR;

    rc = JIM_OK;
    for (i = 0; i < npairs; i += 2) {
        Jim_SetVariable(interp, keyVar, pairs[i]);
        Jim_SetVariable(interp, valVar, pairs[i + 1]);
        rc = Jim_EvalObj(interp, body);
        if (rc == JIM_CONTINUE) { rc = JIM_OK; continue; }
        if (rc == JIM_BREAK)    { rc = JIM_OK; break; }
        if (rc != JIM_OK)       break;
    }
    Jim_Free(pairs);
    if (rc == JIM_OK) Jim_SetResultString(interp, "", 0);
    return rc;
}

/*
 * "dict incr" varName key ?increment?
 *
 * Increments dict[key] in the variable varName by increment (default 1).
 * Ensemble argv[0]="dict incr", argv[1]=varName, argv[2]=key, argv[3]=incr?
 */
static int JimDictIncrCmd(Jim_Interp *interp, int argc, Jim_Obj *const *argv)
{
    Jim_Obj *dictObj, *valObj, *newVal;
    jim_wide cur = 0, inc = 1;

    if (argc < 3 || argc > 4) {
        Jim_WrongNumArgs(interp, 1, argv, "varName key ?increment?");
        return JIM_ERR;
    }
    if (argc == 4 && Jim_GetWide(interp, argv[3], &inc) != JIM_OK) return JIM_ERR;

    dictObj = Jim_GetVariable(interp, argv[1], JIM_ERRMSG);
    if (!dictObj) return JIM_ERR;

    /* Get current value (0 if key absent) */
    if (Jim_DictKeysVector(interp, dictObj, argv + 2, 1, &valObj, JIM_NONE) == JIM_OK) {
        if (Jim_GetWide(interp, valObj, &cur) != JIM_OK) return JIM_ERR;
    }
    cur += inc;
    newVal = Jim_NewIntObj(interp, cur);
    if (Jim_SetDictKeysVector(interp, argv[1], argv + 2, 1, newVal,
                              JIM_ERRMSG | JIM_UNSHARED) != JIM_OK) return JIM_ERR;
    Jim_SetResult(interp, newVal);
    return JIM_OK;
}

/*
 * Global I/O command wrappers.
 *
 * In JimTcl, I/O operations are subcommands of channel objects ($fh close,
 * $fh read, etc.).  Standard Tcl uses free-standing commands (close $fh,
 * read $fh, ...).  WrithDeck uses the standard form, so we register global
 * wrappers that dispatch each call to the appropriate channel subcommand.
 *
 * All wrappers use Jim_EvalObjVector which runs in the caller's frame, so
 * variable-storing commands like "gets $fh varname" set the variable in the
 * correct scope.
 */

/* close channelId */
static int JimCloseCmd(Jim_Interp *interp, int argc, Jim_Obj *const *argv)
{
    Jim_Obj *inv[2];
    if (argc != 2) { Jim_WrongNumArgs(interp, 1, argv, "channelId"); return JIM_ERR; }
    inv[0] = argv[1]; inv[1] = Jim_NewStringObj(interp, "close", -1);
    return Jim_EvalObjVector(interp, 2, inv);
}

/* flush channelId */
static int JimFlushCmd(Jim_Interp *interp, int argc, Jim_Obj *const *argv)
{
    Jim_Obj *inv[2];
    if (argc != 2) { Jim_WrongNumArgs(interp, 1, argv, "channelId"); return JIM_ERR; }
    inv[0] = argv[1]; inv[1] = Jim_NewStringObj(interp, "flush", -1);
    return Jim_EvalObjVector(interp, 2, inv);
}

/* eof channelId */
static int JimEofCmd(Jim_Interp *interp, int argc, Jim_Obj *const *argv)
{
    Jim_Obj *inv[2];
    if (argc != 2) { Jim_WrongNumArgs(interp, 1, argv, "channelId"); return JIM_ERR; }
    inv[0] = argv[1]; inv[1] = Jim_NewStringObj(interp, "eof", -1);
    return Jim_EvalObjVector(interp, 2, inv);
}

/* gets channelId ?varname? */
static int JimGetsCmd(Jim_Interp *interp, int argc, Jim_Obj *const *argv)
{
    Jim_Obj *inv[3];
    if (argc < 2 || argc > 3) { Jim_WrongNumArgs(interp, 1, argv, "channelId ?varname?"); return JIM_ERR; }
    inv[0] = argv[1]; inv[1] = Jim_NewStringObj(interp, "gets", -1);
    if (argc == 3) { inv[2] = argv[2]; return Jim_EvalObjVector(interp, 3, inv); }
    return Jim_EvalObjVector(interp, 2, inv);
}

/* read ?-nonewline? channelId ?numChars? */
static int JimReadCmd(Jim_Interp *interp, int argc, Jim_Obj *const *argv)
{
    Jim_Obj *inv[3];
    int chidx = 1;
    if (argc >= 2 && Jim_CompareStringImmediate(interp, argv[1], "-nonewline"))
        chidx = 2;  /* strip -nonewline flag (JimTcl read always strips trailing \n on EOF) */
    if (argc < chidx + 1 || argc > chidx + 2) {
        Jim_WrongNumArgs(interp, 1, argv, "?-nonewline? channelId ?numChars?");
        return JIM_ERR;
    }

    /*
     * ESP32 Serial stdin read — bypasses UART VFS non-blocking limitation.
     *
     * The Arduino framework inits UART VFS in non-blocking mode, so
     * read(fd=0, buf, n) always returns 0 bytes immediately regardless of
     * fcntl O_NDELAY state.  We intercept all "read stdin N" calls here:
     *
     *   blocking=1 (jim_stdin_blocking): wait until n bytes arrive
     *   blocking=0 (non-blocking peek):  return "" if no data available,
     *                                    else read what's there (up to n)
     */
    if (argc == chidx + 2
            && Jim_CompareStringImmediate(interp, argv[chidx], "stdin")
            && jim_esp32_serial_read) {
        long n;
        char *buf;
        int got;
        if (Jim_GetLong(interp, argv[chidx + 1], &n) != JIM_OK) return JIM_ERR;
        if (n <= 0) { Jim_SetResultString(interp, "", 0); return JIM_OK; }

        if (!jim_stdin_blocking) {
            /* Non-blocking peek: return "" if nothing in the Serial buffer */
            if (jim_esp32_serial_avail && jim_esp32_serial_avail() == 0) {
                Jim_SetResultString(interp, "", 0);
                return JIM_OK;
            }
            /* Data is available — fall through to read it (won't block) */
        }

        buf = (char *)malloc((int)n + 1);
        if (!buf) { Jim_SetResultString(interp, "out of memory", -1); return JIM_ERR; }
        got = jim_esp32_serial_read(buf, (int)n);
        buf[got] = '\0';
        Jim_SetResultString(interp, buf, got);
        free(buf);
        return JIM_OK;
    }

    inv[0] = argv[chidx]; inv[1] = Jim_NewStringObj(interp, "read", -1);
    if (argc == chidx + 2) { inv[2] = argv[chidx + 1]; return Jim_EvalObjVector(interp, 3, inv); }
    return Jim_EvalObjVector(interp, 2, inv);
}

/*
 * fconfigure channelId ?-option value ...?
 *
 * Maps standard Tcl options to JimTcl channel subcommands:
 *   -blocking 1/0  →  $ch ndelay 0/1   (inverted: blocking=1 → ndelay=0)
 *   -translation v →  $ch translation v
 *   -buffering v   →  $ch buffering v
 *   -encoding *    →  silently ignored (JimTcl is natively UTF-8)
 *   other options  →  silently ignored
 * ndelay errors are ignored (fcntl may not be available on all platforms).
 */
static int JimFconfigureCmd(Jim_Interp *interp, int argc, Jim_Obj *const *argv)
{
    Jim_Obj *ch, *inv[3];
    int i;
    if (argc < 2) { Jim_WrongNumArgs(interp, 1, argv, "channelId ?option value ...?"); return JIM_ERR; }
    ch = argv[1];
    for (i = 2; i + 1 < argc; i += 2) {
        const char *opt = Jim_String(argv[i]);
        Jim_Obj *val    = argv[i + 1];
        if (strcmp(opt, "-encoding") == 0) {
            /* ignore — JimTcl is natively UTF-8 */
        } else if (strcmp(opt, "-blocking") == 0) {
            long blocking;
            if (Jim_GetLong(interp, val, &blocking) != JIM_OK) return JIM_ERR;
            /* Track stdin blocking state for JimReadCmd's Serial hook */
            if (Jim_CompareStringImmediate(interp, ch, "stdin"))
                jim_stdin_blocking = (int)blocking;
            inv[0] = ch; inv[1] = Jim_NewStringObj(interp, "ndelay", -1);
            inv[2] = Jim_NewIntObj(interp, !blocking);
            Jim_EvalObjVector(interp, 3, inv);  /* best-effort; ignore errors */
        } else if (strcmp(opt, "-translation") == 0) {
            inv[0] = ch; inv[1] = Jim_NewStringObj(interp, "translation", -1); inv[2] = val;
            if (Jim_EvalObjVector(interp, 3, inv) != JIM_OK) return JIM_ERR;
        } else if (strcmp(opt, "-buffering") == 0) {
            inv[0] = ch; inv[1] = Jim_NewStringObj(interp, "buffering", -1); inv[2] = val;
            if (Jim_EvalObjVector(interp, 3, inv) != JIM_OK) return JIM_ERR;
        }
        /* unknown options silently ignored */
    }
    Jim_SetResultString(interp, "", 0);
    return JIM_OK;
}

/*
 * Proper global "puts" command.
 *
 * jim.c registers a debug-only Jim_PutsCoreCommand that does not support
 * "puts channelId string" (3 args, channel in position 1) — it requires
 * the second arg to be -nonewline and errors otherwise.  WrithDeck uses the
 * full standard Tcl syntax, so we override it here.
 *
 * Dispatches to the channel object's "puts" subcommand, which is the real
 * I/O implementation provided by jim-aio.c.
 *
 * Supported forms:
 *   puts string
 *   puts -nonewline string
 *   puts channelId string
 *   puts -nonewline channelId string
 */
static int JimPutsCmd(Jim_Interp *interp, int argc, Jim_Obj *const *argv)
{
    int nonewline = 0;
    Jim_Obj *channel;
    Jim_Obj *str;
    Jim_Obj *invoke[4];
    int ninvoke;

    switch (argc) {
    case 2:
        channel = Jim_NewStringObj(interp, "stdout", -1);
        str = argv[1];
        break;
    case 3:
        if (Jim_CompareStringImmediate(interp, argv[1], "-nonewline")) {
            nonewline = 1;
            channel = Jim_NewStringObj(interp, "stdout", -1);
            str = argv[2];
        } else {
            channel = argv[1];
            str = argv[2];
        }
        break;
    case 4:
        if (!Jim_CompareStringImmediate(interp, argv[1], "-nonewline")) {
            Jim_WrongNumArgs(interp, 1, argv, "?-nonewline? ?channelId? string");
            return JIM_ERR;
        }
        nonewline = 1;
        channel = argv[2];
        str = argv[3];
        break;
    default:
        Jim_WrongNumArgs(interp, 1, argv, "?-nonewline? ?channelId? string");
        return JIM_ERR;
    }

    /* Invoke: $channel puts ?-nonewline? string
     * Jim_EvalObjVector handles refcounting for all objects. */
    invoke[0] = channel;
    invoke[1] = Jim_NewStringObj(interp, "puts", -1);
    if (nonewline) {
        invoke[2] = Jim_NewStringObj(interp, "-nonewline", -1);
        invoke[3] = str;
        ninvoke = 4;
    } else {
        invoke[2] = str;
        ninvoke = 3;
    }
    return Jim_EvalObjVector(interp, ninvoke, invoke);
}

int Jim_InitStaticExtensions(Jim_Interp *interp)
{
    Jim_clockInit(interp);
    Jim_aioInit(interp);      /* I/O core — creates stdin/stdout/stderr channels */
    Jim_eventloopInit(interp);
    Jim_fileInit(interp);
    Jim_arrayInit(interp);
    Jim_regexpInit(interp);

    /* readdir + glob — not in any compiled module; provided here */
    Jim_CreateCommand(interp, "readdir", Jim_ReaddirCmd, NULL, NULL);
    Jim_globInit(interp);     /* defines glob, glob.glob, glob.globdir, glob.explode procs */

    /* dict ensemble subcommands not handled in the C switch in jim.c */
    Jim_CreateCommand(interp, "dict for",  JimDictForCmd,  NULL, NULL);
    Jim_CreateCommand(interp, "dict incr", JimDictIncrCmd, NULL, NULL);

    /* Global I/O wrappers — standard Tcl forms that JimTcl only has as channel subcommands */
    Jim_CreateCommand(interp, "close",      JimCloseCmd,      NULL, NULL);
    Jim_CreateCommand(interp, "flush",      JimFlushCmd,      NULL, NULL);
    Jim_CreateCommand(interp, "eof",        JimEofCmd,        NULL, NULL);
    Jim_CreateCommand(interp, "gets",       JimGetsCmd,       NULL, NULL);
    Jim_CreateCommand(interp, "read",       JimReadCmd,       NULL, NULL);
    Jim_CreateCommand(interp, "fconfigure", JimFconfigureCmd, NULL, NULL);
    /* Override the debug-only puts from jim.c with a proper channel-aware version */
    Jim_CreateCommand(interp, "puts",       JimPutsCmd,       NULL, NULL);

    return JIM_OK;
}
