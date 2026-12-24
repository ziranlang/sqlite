#!/usr/bin/env python3
"""Focused native adapter tests against the existing SDK runtime archive."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

MODULE = Path(__file__).resolve().parents[1]
SDK = MODULE.parents[1]
build = MODULE / "build"
build.mkdir(exist_ok=True)
binary = build / "sqlite-focused"
sqlite = Path(os.environ.get("SQLITE_HOME", str(Path.home() / ".local/sqlite3")))
sqlite_flags = (["-I" + str(sqlite / "include"), "-L" + str(sqlite / "lib"),
                 "-Wl,-rpath," + str(sqlite / "lib")] if (sqlite / "include/sqlite3.h").is_file()
                else shlex.split(subprocess.check_output(["pkg-config", "--cflags", "--libs", "sqlite3"], text=True)))
command = shlex.split(os.environ.get("CC", "cc")) + [
    "-std=c11", "-D_GNU_SOURCE", "-Wall", "-Wextra", "-Werror", "-g",
    "-I" + str(SDK / "src"), str(MODULE / "tests/focused.c"),
    str(MODULE / "posix.c"), str(MODULE / "file.c"),
    str(SDK / "src/zx/context.c"),
    str(SDK / "build/libzx.a"), "-lsqlite3", "-lm", "-ldl", "-lpthread",
    "-o", str(binary),
] + sqlite_flags
subprocess.run(command, check=True)
image = build / "typed.zx"
subprocess.run([str(SDK / "build/ziran-compile"), "encode", str(MODULE / "tests/typed.ts"), "-o", str(image)], check=True)
with tempfile.TemporaryDirectory(prefix="sqlite-", dir=os.environ.get("TMPDIR")) as root:
    subprocess.run([str(binary), root, str(image)], check=True, timeout=10)

journal = build / "sqlite-journal"
subprocess.run(shlex.split(os.environ.get("CC", "cc")) + [
    "-std=c99", "-Wall", "-Wextra", "-Werror", str(MODULE / "tests/journal.c"),
    "-o", str(journal), *sqlite_flags, "-lsqlite3",
], check=True)
with tempfile.TemporaryDirectory(prefix="journal-", dir=os.environ.get("TMPDIR")) as root:
    subprocess.run([str(journal), root], check=True, timeout=10)
