#!/usr/bin/env python3
"""
patch-jimtcl.py — Patch lib/jimtcl/jimautoconf.h for ESP32 after ./configure

./configure generates jimautoconf.h for the build HOST (Linux/macOS).
This script disables all features unavailable on ESP32/FreeRTOS/SPIFFS
and corrects the platform strings.

Usage (from writhdeck-esp32/ root):
    cd lib/jimtcl && ./configure --minimal && cd ../..
    python3 tools/patch-jimtcl.py
"""

import argparse
import os
import re
import sys

# ---------------------------------------------------------------------------
# Defines to disable: replace  #define XXX ...  with  /* #undef XXX */
# ---------------------------------------------------------------------------
DISABLE = [
    # PTY / pseudo-terminal
    "HAVE_PTY_H",
    "HAVE_POSIX_OPENPT",

    # Process control (no fork/exec on ESP32)
    "HAVE_DUP",
    "HAVE_EXECVPE",
    "HAVE_FORK",
    "HAVE_PIPE",
    "HAVE_SIGACTION",
    "HAVE_SYSTEM",
    "HAVE_UALARM",
    "HAVE_VFORK",
    "HAVE_WAITPID",

    # Dynamic loading
    "HAVE_DLFCN_H",
    "HAVE_DLOPEN",

    # Linux-specific headers / calls
    "HAVE_BACKTRACE",
    "HAVE_CFLAG_FNO_ASYNCHRONOUS_UNWIND_TABLES",
    "HAVE_CFLAG_FNO_UNWIND_TABLES",
    "HAVE_EXECINFO_H",
    "HAVE_GETEUID",
    "HAVE_STRUCT_SYSINFO_UPTIME",
    "HAVE_SYSINFO",
    "HAVE_SYS_SYSINFO_H",
    "HAVE_SYSLOG",
    "HAVE_UMASK",
    "HAVE_UTIMES",
    "HAVE_SYS_UN_H",     # no Unix domain sockets
    "HAVE_SOCKETPAIR",

    # Filesystem features absent on SPIFFS
    "HAVE_LINK",
    "HAVE_LSTAT",
    "HAVE_READLINK",
    "HAVE_SYMLINK",
    "HAVE_STRUCT_FLOCK",
    "HAVE_LFS",

    # JimTcl options not needed on ESP32
    "JIM_DOCS",
    "JIM_INSTALL",
    "JIM_TAINT",

    # Extensions not compiled for ESP32 (must match jimimports.c / library.json)
    "jim_ext_exec",
    "jim_ext_glob",
    "jim_ext_history",
    "jim_ext_interp",
    "jim_ext_load",
    "jim_ext_namespace",
    "jim_ext_nshelper",
    "jim_ext_oo",
    "jim_ext_pack",
    "jim_ext_package",
    "jim_ext_posix",
    "jim_ext_readdir",
    "jim_ext_signal",
    "jim_ext_syslog",
    "jim_ext_tree",
]

# ---------------------------------------------------------------------------
# Values to replace: (regex_pattern, replacement_string)
# ---------------------------------------------------------------------------
REPLACEMENTS = [
    # TCL_LIBRARY path
    (r'#define TCL_LIBRARY\s+"[^"]+"',
     '#define TCL_LIBRARY "/spiffs"'),

    # Platform OS
    (r'#define TCL_PLATFORM_OS\s+"[^"]+"',
     '#define TCL_PLATFORM_OS "esp32"'),
]


def patch(content: str) -> tuple[str, int, int]:
    """Return (patched_content, n_disabled, n_replaced)."""
    n_disabled = 0
    n_replaced = 0

    for name in DISABLE:
        # Match:  #define NAME ...  (with optional trailing comment)
        pattern = re.compile(
            r'^(#define ' + re.escape(name) + r'\b.*)$',
            re.MULTILINE
        )
        def replacer(m, name=name):
            return f'/* #undef {name} */  /* disabled for ESP32 */'
        new, count = pattern.subn(replacer, content)
        if count:
            content = new
            n_disabled += count

    for pattern_str, replacement in REPLACEMENTS:
        new, count = re.subn(pattern_str, replacement, content)
        if count:
            content = new
            n_replaced += count

    return content, n_disabled, n_replaced


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--file", default="lib/jimtcl/jimautoconf.h",
                        help="Path to jimautoconf.h (default: lib/jimtcl/jimautoconf.h)")
    args = parser.parse_args()

    path = os.path.abspath(args.file)
    if not os.path.isfile(path):
        print(f"ERROR: {path} not found.", file=sys.stderr)
        print("Run:  cd lib/jimtcl && ./configure --minimal && cd ../..  first.",
              file=sys.stderr)
        sys.exit(1)

    with open(path, "r", encoding="utf-8") as f:
        original = f.read()

    patched, n_dis, n_rep = patch(original)

    with open(path, "w", encoding="utf-8") as f:
        f.write(patched)

    print(f"Patched {path}")
    print(f"  {n_dis} define(s) disabled for ESP32")
    print(f"  {n_rep} value(s) updated (TCL_LIBRARY, TCL_PLATFORM_OS)")


if __name__ == "__main__":
    main()
