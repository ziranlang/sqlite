"""Build Ziran's Linux SQLite dependency under this module's build directory.

    python3 -B build-linux.py [--debug]

With --debug, the same library also checks itself and has the calls and pragmas for debugging.
Only tests use it. It goes to build/linux-debug.
"""
from hashlib import sha256, sha3_256
import os
from pathlib import Path
import shlex
import subprocess
import sys
from tempfile import TemporaryDirectory
from urllib.request import urlopen
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parent
DEBUG = '--debug' in sys.argv[1:]
PREFIX = ROOT / ('build/linux-debug' if DEBUG else 'build/linux')
ARCHIVE = 'sqlite-src-3500400'
URL = 'https://www.sqlite.org/2025/' + ARCHIVE + '.zip'
DIGEST = 'b7b4dc060f36053902fb65b344bbbed592e64b2291a26ac06fe77eec097850e9'
# https://www.sqlite.org/releaselog/3_50_4.html
SOURCE = '9145255e83da6529e70121ee4d7a4c88fe83ca4511da0c9ed13d10842df36782'
# Same upstream source, regenerated with the ordered UPDATE/DELETE grammar.
LIMIT_SOURCE = '1317a2bd0bd0aabb145fd2482f535fa8f4765020fe9b3023b0c1ac635e9fd339'
PARSER = '-DSQLITE_ENABLE_UPDATE_DELETE_LIMIT'
OPTIONS = ('ENABLE_MATH_FUNCTIONS', 'ENABLE_FTS3', 'ENABLE_FTS3_PARENTHESIS',
           'ENABLE_FTS4', 'ENABLE_FTS5', 'ENABLE_RTREE', 'ENABLE_GEOPOLY',
           'ENABLE_DBSTAT_VTAB', 'ENABLE_STMTVTAB', 'ENABLE_OFFSET_SQL_FUNC',
           'ENABLE_COLUMN_METADATA', 'ENABLE_SESSION', 'ENABLE_PREUPDATE_HOOK',
           'ENABLE_STMT_SCANSTATUS', 'ENABLE_DBPAGE_VTAB', 'ENABLE_SNAPSHOT',
           'ENABLE_NORMALIZE', 'ENABLE_UNLOCK_NOTIFY', 'ENABLE_SETLK_TIMEOUT',
           'DEFAULT_DEFENSIVE')


def verify_source(source, expected):
    digest = sha3_256()
    with source.open('rb') as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(chunk)
    if digest.hexdigest() != expected:
        raise SystemExit('Unexpected SQLite source digest ' + digest.hexdigest())


def build():
    if sys.platform != 'linux':
        raise SystemExit('This recipe builds a native Linux dependency')
    cc = shlex.split(os.environ.get('CC', 'cc'))
    flags = [PARSER] + ['-DSQLITE_' + option for option in OPTIONS] + ['-DSQLITE_DEBUG'] * DEBUG
    with TemporaryDirectory(prefix='sqlite-linux-') as tmp:
        work = Path(tmp)
        package = work / (ARCHIVE + '.zip')
        digest = sha256()
        with urlopen(URL, timeout=45) as response, package.open('wb') as out:
            for chunk in iter(lambda: response.read(1024 * 1024), b''):
                if out.tell() + len(chunk) > 16 * 1024 * 1024:
                    raise SystemExit('SQLite archive too large')
                digest.update(chunk)
                out.write(chunk)
        if digest.hexdigest() != DIGEST:
            raise SystemExit('Unexpected SQLite archive digest')
        with ZipFile(package) as archive:
            archive.extractall(work)
        top = work / ARCHIVE
        make = ['make', '-s', '-j1', '-f', top / 'Makefile.linux-generic',
                'TOP=' + str(top), 'sqlite3.c']
        source = work / 'sqlite3.c'
        subprocess.run(make, cwd=work, check=True)
        verify_source(source, SOURCE)
        # Force Lemon and its dependents to regenerate without touching parse.y.
        subprocess.run([*make, '-W', top / 'src/parse.y', 'OPTS=' + PARSER],
                       cwd=work, check=True)
        verify_source(source, LIMIT_SOURCE)
        lib = work / 'libsqlite3.so.0'
        subprocess.run([*cc, '-x', 'c', '-std=c99', '-D_GNU_SOURCE', '-O2', '-fPIC',
                        '-shared', '-Wl,-soname,libsqlite3.so.0', '-Wl,-z,defs', *flags,
                        source, '-o', lib, '-lm', '-ldl', '-pthread'], check=True)
        test = work / 'probe'
        subprocess.run([*cc, '-std=c99', '-I', work, ROOT / 'tests/linux.c', lib,
                        '-Wl,-rpath,' + tmp, '-o', test], check=True)
        subprocess.run([test], check=True)
        for name in ('sqlite3.h', 'sqlite3ext.h'):
            publish('include/' + name, (work / name).read_bytes())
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
