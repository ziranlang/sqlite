#!/bin/sh
# Load Windows extensions and set the folders of SQLite, natively and from ZX, and compare
# what both print.
# Run through ../../tools/native-env ../../tools/private-app sh tests/extension-windows.sh
set -eu
: "${ZX_NAMESPACE_ROOT:?requires private-app}"
sdk=$(CDPATH= cd -- ../.. && pwd)
mkdir "$HOME/app" "$HOME/files"
printf '[app]\nnative_extensions = "sqlite"\n' > "$HOME/app/ziran.toml"
cp tests/extension.c tests/directories.c "$HOME/app/"
for program in extension directories; do
  ZIRAN_ROOT=$sdk "$sdk/build/ziran-compile" build "$HOME/app/$program.c" --target windows -o "$HOME/app/$program-zx.exe" 2> "$HOME/build.txt" ||
    { cat "$HOME/build.txt"; exit 1; }
done
# The Windows headers lack sqlite3ext.h. Extensions of an older SQLite load in newer ones.
cc="x86_64-w64-mingw32-gcc -std=gnu99 -Wall -Wextra -Werror"
$cc -Ibuild/linux/include -shared tests/extension_library.c -o "$HOME/files/library.dll"
$cc -Ibuild/linux/include -shared tests/extension_named.c -o "$HOME/files/libNamed-2.dll"
for program in extension directories; do
  $cc -I"$sdk/build/windows/include" "tests/$program.c" -L"$sdk/build/windows/lib" -lsqlite3 \
    -o "$HOME/app/$program-native.exe"
done
ln -sf "$sdk/build/sqlite3.dll" "$HOME/app/sqlite3.dll"
# A program with the library of a provider links the toolchain's threads as a DLL.
ln -s "$(x86_64-w64-mingw32-gcc -print-file-name=libwinpthread-1.dll)" "$HOME/app/"
. tests/wine.sh
export SQLITE_TEST_EXTENSIONS=P:/files SQLITE_TEST_SUFFIX=.dll
for program in extension directories; do
  for run in native zx; do
    run=$program-$run
    mkdir "$HOME/$run"
    SQLITE_TEST_DIR="P:/$run" timeout 30 wine "P:\\app\\$run.exe" > "$HOME/$run.txt" ||
      { echo "$run.exe failed: $?"; tail -5 "$HOME/$run.txt"; exit 1; }
  done
  diff "$HOME/$program-native.txt" "$HOME/$program-zx.txt"
  echo "PASS $program.c prints the same $(wc -l < "$HOME/$program-zx.txt") lines natively and on ZX on Windows"
done
