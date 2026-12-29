"""Build Ziran's Linux SQLite dependency under this module's build directory."""
from hashlib import sha256, sha3_256
from io import BytesIO
import os
from pathlib import Path
import shlex
import subprocess
import sys
from tempfile import TemporaryDirectory
from urllib.request import urlopen
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parent
PREFIX = ROOT / 'build/linux'
ARCHIVE = 'sqlite-amalgamation-3500400'
URL = 'https://www.sqlite.org/2025/' + ARCHIVE + '.zip'
DIGEST = '1d3049dd0f830a025a53105fc79fd2ab9431aea99e137809d064d8ee8356b032'
# https://www.sqlite.org/releaselog/3_50_4.html
SOURCE = '9145255e83da6529e70121ee4d7a4c88fe83ca4511da0c9ed13d10842df36782'
OPTIONS = ('ENABLE_MATH_FUNCTIONS', 'ENABLE_FTS3', 'ENABLE_FTS3_PARENTHESIS',
           'ENABLE_FTS4', 'ENABLE_FTS5', 'ENABLE_RTREE', 'ENABLE_GEOPOLY',
           'ENABLE_DBSTAT_VTAB', 'ENABLE_STMTVTAB', 'ENABLE_OFFSET_SQL_FUNC',
           'ENABLE_COLUMN_METADATA', 'ENABLE_SESSION', 'ENABLE_PREUPDATE_HOOK',
           'ENABLE_STMT_SCANSTATUS', 'ENABLE_DBPAGE_VTAB', 'DEFAULT_DEFENSIVE')


def build():
    if sys.platform != 'linux':
        raise SystemExit('This recipe builds a native Linux dependency')
    with urlopen(URL, timeout=45) as response:
        raw = response.read(4 * 1024 * 1024)
    if sha256(raw).hexdigest() != DIGEST:
        raise SystemExit('Unexpected SQLite archive digest')
    with ZipFile(BytesIO(raw)) as archive:
        source = archive.read(ARCHIVE + '/sqlite3.c')
        if sha3_256(source).hexdigest() != SOURCE:
            raise SystemExit('Unexpected SQLite source digest')
        headers = {name: archive.read(ARCHIVE + '/' + name)
                   for name in ['sqlite3.h', 'sqlite3ext.h']}
    cc = shlex.split(os.environ.get('CC', 'cc'))
    flags = ['-DSQLITE_' + option for option in OPTIONS]
    with TemporaryDirectory(prefix='sqlite-linux-') as tmp:
        work = Path(tmp)
        lib = work / 'libsqlite3.so.0'
        subprocess.run([*cc, '-x', 'c', '-std=c99', '-D_GNU_SOURCE', '-O2', '-fPIC',
                        '-shared', '-Wl,-soname,libsqlite3.so.0', '-Wl,-z,defs', *flags,
                        '-', '-o', lib, '-lm', '-ldl', '-pthread'], input=source, check=True)
        for name, data in headers.items():
            (work / name).write_bytes(data)
        test = work / 'probe'
        subprocess.run([*cc, '-std=c99', '-I', work, ROOT / 'tests/linux.c', lib,
                        '-Wl,-rpath,' + tmp, '-o', test], check=True)
        subprocess.run([test], check=True)
        for name, data in headers.items():
            publish('include/' + name, data)
        publish('lib/libsqlite3.so.0', lib.read_bytes())
        link = PREFIX / 'lib/libsqlite3.so'
        if not link.is_symlink():
            link.symlink_to('libsqlite3.so.0')
        if link.resolve() != (PREFIX / 'lib/libsqlite3.so.0').resolve():
            raise SystemExit('Unexpected SQLite library link')
        publish('lib/pkgconfig/sqlite3.pc', b'''prefix=${pcfiledir}/../..
Name: SQLite
Description: SQLite for Ziran on Linux
Version: 3.50.4
Cflags: -I${prefix}/include
Libs: -L${prefix}/lib -Wl,-rpath,${prefix}/lib -lsqlite3
''')
    print('SQLITE_HOME=' + shlex.quote(str(PREFIX)))


def publish(name, data):
    dest = PREFIX / name
    dest.parent.mkdir(parents=True, exist_ok=True)
    partial = dest.with_name(dest.name + '.' + str(os.getpid()))
    try:
        partial.write_bytes(data)
        partial.replace(dest)
    finally:
        partial.unlink(missing_ok=True)


if __name__ == '__main__':
    build()
