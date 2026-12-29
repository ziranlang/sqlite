"""Check that the Linux provider also starts with an older or smaller system SQLite.

Packaged apps load the library of the computer they run on. A function that such a
library can lack must be a weak reference, which the provider checks before use.
"""
import ctypes
import os
from pathlib import Path
import subprocess
import tempfile

module = Path(__file__).resolve().parents[1]
sdk = module.parents[1]
home = Path(os.environ.get('SQLITE_HOME', module / 'build/linux'))
# In every SQLite since 3.38 that is built without extra options.
system = Path(os.environ.get('SQLITE_SYSTEM_LIBRARY', '/usr/lib/x86_64-linux-gnu/libsqlite3.so.0'))
if not system.is_file():
    raise SystemExit('Set SQLITE_SYSTEM_LIBRARY to the SQLite library of the Linux distribution')

with tempfile.TemporaryDirectory(prefix='sqlite-library-') as tmp:
    target = Path(tmp) / 'database.o'
    subprocess.run(['cc', '-std=gnu11', '-fPIC', '-I', sdk / 'src', '-I', home / 'include', '-c',
                    module / 'database.c', '-o', target], check=True)
    rows = subprocess.run(['nm', '--undefined-only', target], check=True, text=True, capture_output=True).stdout
names = {(kind, name) for kind, name in map(str.split, rows.splitlines()) if name.startswith('sqlite3')}
library = ctypes.CDLL(str(system))
missing = sorted(name for kind, name in names if kind == 'U' and not hasattr(library, name))
if missing:
    raise SystemExit(f'{system} cannot start the provider. Mark these as weak: {", ".join(missing)}')
absent = [name for kind, name in names if not hasattr(library, name)]
print(f'PASS provider loads with {system} ({len(names)} functions, {len(absent)} optional ones absent)')
