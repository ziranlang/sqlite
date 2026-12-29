"""Compare one C99 caller on SQLite 3.50.4, the portable core and ZX."""
import os
from pathlib import Path
import subprocess
import tempfile


module = Path(__file__).resolve().parents[1]
sdk = module.parents[1]
home = Path(os.environ.get('SQLITE_HOME', Path.home() / '.local/sqlite3'))
source = module / 'tests/str.c'
compiler = sdk / 'build/ziran-compile'


def run(*args):
    return subprocess.check_output(args, cwd=sdk, timeout=60).splitlines()


def compare(label, actual, expected):
    if actual != expected:
        for i, (a, b) in enumerate(zip(actual, expected)):
            if a != b:
                raise AssertionError((label, i, a, b))
        raise AssertionError((label, len(actual), len(expected)))
    print(f'{label} matched SQLite 3.50.4 on {len(actual)} rows')


with tempfile.TemporaryDirectory(prefix='sqlite-c-') as tmp:
    binary = Path(tmp) / 'caller'
    image = Path(tmp) / 'caller.zx'
    cc = ['cc', '-std=c99', '-Wall', '-Wextra', '-Werror', source, '-o', binary]
    run(*cc, '-I', home / 'include', home / 'lib/libsqlite3.so',
        '-Wl,-rpath,' + str(home / 'lib'), '-DTEST_SQLITE_REFERENCE')
    expected = run(binary)
    run(*cc)
    compare('C99 core', run(binary), expected)
    run(compiler, 'encode', source, '-o', image)
    compare('ZX', run(sdk / 'build/ziran-run', image), expected)
