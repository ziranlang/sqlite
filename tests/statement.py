"""Run one C99 caller against native SQLite and the registered ZX service."""
import os
from pathlib import Path
import subprocess
import tempfile

module = Path(__file__).resolve().parents[1]
sdk = module.parents[1]
home = Path(os.environ.get('SQLITE_HOME', module / 'build/linux'))
if not (home / 'lib/libsqlite3.so').is_file():
    raise SystemExit('Build SQLite with column metadata and scan statistics using python3 -B build-linux.py or set SQLITE_HOME')
flags = ['-I', home / 'include', '-L', home / 'lib', '-Wl,-rpath,' + str(home / 'lib'), '-lsqlite3']
cc = ['cc', '-std=c99', '-D_GNU_SOURCE', '-Wall', '-Wextra', '-Werror']
source = module / 'tests/statement.c'


def run(*args):
    result = subprocess.run(args, cwd=sdk, timeout=30)
    if result.returncode:
        raise SystemExit(result.returncode)


with tempfile.TemporaryDirectory(prefix='sqlite-c-') as tmp:
    binary = Path(tmp) / 'caller'
    image = Path(tmp) / 'caller.zx'
    run(*cc, source, '-DNATIVE_REFERENCE', *flags, '-o', binary)
    run(binary)
    run(sdk / 'build/ziran-compile', 'encode', source, '-o', image)
    run(*cc, '-I', sdk / 'src', module / 'tests/statement_host.c', module / 'posix.c',
        module / 'file.c', sdk / 'src/zx/context.c', sdk / 'build/libzx.a',
        *flags, '-lm', '-ldl', '-lpthread', '-o', binary)
    run(binary, image, Path(tmp) / 'logs.sqlite')
