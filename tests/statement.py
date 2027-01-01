"""Run the C99 callers against native SQLite and the registered ZX service."""
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import subprocess
import tempfile

module = Path(__file__).resolve().parents[1]
sdk = module.parents[1]
home = Path(os.environ.get('SQLITE_HOME', module / 'build/linux'))
if not (home / 'lib/libsqlite3.so').is_file():
    raise SystemExit('Build SQLite with column metadata and scan statistics using python3 -B build-linux.py or set SQLITE_HOME')
debug = module / 'build/linux-debug'
if not (debug / 'lib/libsqlite3.so').is_file():
    raise SystemExit('Build SQLite for debugging with python3 -B build-linux.py --debug')
# The provider is built against the same SQLite.
packages = [str(home / 'lib/pkgconfig'), *filter(None, [os.environ.get('PKG_CONFIG_PATH')])]
os.environ.update(ZIRAN_ROOT=str(sdk), PKG_CONFIG_PATH=os.pathsep.join(packages))
cc = ['cc', '-std=c99', '-D_GNU_SOURCE', '-Wall', '-Wextra', '-Werror']
source = module / 'tests/statement.c'


def flags(home):
    return ['-I', home / 'include', '-L', home / 'lib', '-Wl,-rpath,' + str(home / 'lib'), '-lsqlite3']


def run(*args):
    result = subprocess.run(args, cwd=sdk, timeout=30)
    if result.returncode:
        raise SystemExit(result.returncode)


with tempfile.TemporaryDirectory(prefix='sqlite-c-') as tmp:
    binary = Path(tmp) / 'caller'
    image = Path(tmp) / 'caller.zx'
    run(*cc, source, '-DNATIVE_REFERENCE', *flags(home), '-o', binary)
    run(binary)
    run(sdk / 'build/ziran-compile', 'encode', source, '-o', image)
    run(*cc, '-I', sdk / 'src', module / 'tests/statement_host.c', module / 'posix.c',
        module / 'file.c', sdk / 'src/zx/context.c', sdk / 'build/libzx.a',
        *flags(home), '-lm', '-ldl', '-lpthread', '-o', binary)
    run(binary, image, Path(tmp) / 'logs.sqlite')


def compare(name, home=home):
    """Run one program natively and from a saved ZX image. Both print the same text."""
    with tempfile.TemporaryDirectory(prefix='sqlite-c-') as tmp:
        work = Path(tmp)
        source = module / 'tests' / (name + '.c')
        options = ['-DSQLITE_ENABLE_' + option for option in ('SESSION', 'PREUPDATE_HOOK', 'SNAPSHOT', 'NORMALIZE')]
        run(*cc, source, '-DNATIVE_REFERENCE', *options, *flags(home), '-o', work / 'caller')
        run(sdk / 'build/ziran-compile', 'build', source, '--target', 'zx', '-o', work / 'caller.zx')
        texts = []
        for command in ([work / 'caller'], [sdk / 'ziran', 'run', work / 'caller.zx']):
            directory = work / ('files' + str(len(texts)))
            directory.mkdir()
            env = dict(os.environ, SQLITE_TEST_DIR=str(directory), SQLITE_HOME=str(home),
                       LD_LIBRARY_PATH=str(home / 'lib'))
            texts.append(subprocess.run(command, cwd=sdk, env=env, check=True, capture_output=True, timeout=60).stdout)
        if texts[0] != texts[1]:
            raise SystemExit(f'{name}.c printed different text natively and on ZX')
        return f'PASS {name}.c prints the same {len(texts[0].splitlines())} lines natively and on ZX'


with ThreadPoolExecutor(3) as pool:
    jobs = [pool.submit(compare, name) for name in ('rows', 'functions', 'hooks', 'engine', 'vfs', 'vtab', 'session')]
    jobs.append(pool.submit(compare, 'debug', debug))
    for job in jobs:
        print(job.result())
