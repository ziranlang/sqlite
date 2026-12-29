#!/bin/sh
# Load Windows extensions natively and from ZX, and compare what both print.
# Run through ../../tools/native-env ../../tools/private-app sh tests/extension-windows.sh
set -eu
: "${ZX_NAMESPACE_ROOT:?requires private-app}"
sdk=$(CDPATH= cd -- ../.. && pwd)
mkdir "$HOME/app" "$HOME/files"
printf '[app]\nnative_extensions = "sqlite"\n' > "$HOME/app/ziran.toml"
cp tests/extension.c "$HOME/app/"
"$sdk/ziran" build "$HOME/app/extension.c" --target windows -o "$HOME/app/zx.exe" 2> "$HOME/build.txt" ||
  { cat "$HOME/build.txt"; exit 1; }
# The Windows headers lack sqlite3ext.h. Extensions of an older SQLite load in newer ones.
cc="x86_64-w64-mingw32-gcc -std=gnu99 -Wall -Wextra -Werror"
$cc -Ibuild/linux/include -shared tests/extension_library.c -o "$HOME/files/library.dll"
$cc -Ibuild/linux/include -shared tests/extension_named.c -o "$HOME/files/libNamed-2.dll"
$cc -I"$sdk/build/windows/include" tests/extension.c -L"$sdk/build/windows/lib" -lsqlite3 -o "$HOME/app/native.exe"
ln -sf "$sdk/build/sqlite3.dll" "$HOME/app/sqlite3.dll"
# A program with the library of a provider links the toolchain's threads as a DLL.
ln -s "$(x86_64-w64-mingw32-gcc -print-file-name=libwinpthread-1.dll)" "$HOME/app/"
unset TMPDIR
export WINEPREFIX="$HOME/prefix" WINEARCH=win64 WINEDEBUG=-all WINEDLLOVERRIDES='mscoree,mshtml='
mkdir -m 700 "$WINEPREFIX"
socket=$(mktemp -d /tmp/wine-XXXXXX)
printf %s "${socket##*/}" > "$WINEPREFIX/wineserver"
chmod 400 "$WINEPREFIX/wineserver"
cleanup() {
  wineserver -k || true
  wineserver -w || true
  find "$socket" -depth -delete
}
trap cleanup EXIT
timeout 50 wineboot -i
ln -s "$HOME" "$WINEPREFIX/dosdevices/p:"
export SQLITE_TEST_EXTENSIONS=P:/files SQLITE_TEST_SUFFIX=.dll
for run in native zx; do
  mkdir "$HOME/$run"
  SQLITE_TEST_DIR="P:/$run" timeout 30 wine "P:\\app\\$run.exe" > "$HOME/$run.txt" ||
    { echo "$run.exe failed: $?"; tail -5 "$HOME/$run.txt"; exit 1; }
done
diff "$HOME/native.txt" "$HOME/zx.txt"
echo "PASS extension.c prints the same $(wc -l < "$HOME/zx.txt") lines natively and on ZX on Windows"
