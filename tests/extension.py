"""Build the native test extensions and run programs that load them.

Without arguments, compare extension.c natively and on ZX, and check a program that has
not allowed extensions. With a command, run it with the extensions in place.
"""
from difflib import unified_diff
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve().parent
MODULE = HERE.parent
SDK = MODULE.parents[1]
HOME = Path(os.environ.get('SQLITE_HOME', MODULE / 'build/linux'))
SETTING = '[app]\nnative_extensions = "sqlite"\n'
CC = ['cc', '-std=c99', '-Wall', '-Wextra', '-Werror', '-I', HOME / 'include']


def build(directory):
    """Compile the extensions into DIRECTORY."""
    for source, name in (('extension_library.c', 'library.so'), ('extension_named.c', 'libNamed-2.so')):
        subprocess.run([*CC, '-shared', '-fPIC', HERE / source, '-o', Path(directory) / name], check=True)


def run(command, folder, files):
    files.mkdir()
    env = dict(os.environ, SQLITE_TEST_EXTENSIONS=str(folder), SQLITE_TEST_DIR=str(files), SQLITE_HOME=str(HOME),
               ZIRAN_ROOT=str(SDK), LD_LIBRARY_PATH=str(HOME / 'lib'))
    result = subprocess.run(command, cwd=SDK, env=env, capture_output=True, text=True, timeout=60)
    if result.returncode:
        raise SystemExit(f'{command[-1]} failed: {result.returncode}\n{result.stdout[-3000:]}{result.stderr[-3000:]}')
    return result.stdout


def zx(work, name, setting, *options):
    """Compile a program in its own folder, whose ziran.toml says whether it may load extensions."""
    project = work / (name.replace('.', '-') + ('-on' if setting else '-off'))
    project.mkdir()
    (project / 'ziran.toml').write_text(setting or '[app]\n')
    source = Path(shutil.copy(HERE / name, project))
    image = source.with_suffix('.zx')
    subprocess.run([SDK / 'build/ziran-compile', 'build', source, '--target', 'zx', '-o', image, *options],
                   cwd=SDK, env=dict(os.environ, ZIRAN_ROOT=str(SDK)), check=True, stdout=subprocess.DEVNULL,
                   timeout=60)
    return image


def main():
    with TemporaryDirectory(prefix='sqlite-x-') as tmp:
        work = Path(tmp)
        folder = work / 'extensions'
        folder.mkdir()
        build(folder)
        if len(sys.argv) > 1:
            env = dict(os.environ, SQLITE_TEST_EXTENSIONS=str(folder))
            raise SystemExit(subprocess.run(sys.argv[1:], env=env).returncode)
        native = work / 'native'
        subprocess.run([*CC, HERE / 'extension.c', '-L', HOME / 'lib', f'-Wl,-rpath,{HOME / "lib"}', '-lsqlite3', '-o',
                        native], check=True)
        image = zx(work, 'extension.c', SETTING)
        launch = [SDK / 'ziran', 'run']
        texts = run([native], folder, work / '1'), run([*launch, image], folder, work / '2')
        if texts[0] != texts[1]:
            print(*unified_diff(*(text.splitlines() for text in texts), 'native', 'ZX', lineterm='', n=1), sep='\n')
            raise SystemExit('extension.c printed different text natively and on ZX')
        print(f'PASS extension.c prints the same {len(texts[0].splitlines())} lines natively and on ZX')
        print(run([*launch, zx(work, 'extension_off.c', None)], folder, work / '3'), end='')
        # Both the app and the connection have to allow it.
        for setting, first, last in ((SETTING, 'not authorized', ['answer 42', 'no error']),
                                     (None, 'native_extensions = "sqlite"', ['native_extensions = "sqlite"'])):
            files = work / ('typed-' + ('on' if setting else 'off'))
            typed = run([*launch, zx(work, 'extension.ts', setting)], folder, files).splitlines()
            if first not in typed[0] or not all(map(str.__contains__, typed[1:], last)) or len(typed) != 1 + len(last):
                raise SystemExit(f'extension.ts printed {typed}')
        print('PASS extension.ts loads an extension through SQL when its app allows it')


if __name__ == '__main__':
    main()
