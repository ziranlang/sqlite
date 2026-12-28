#!/bin/sh
# Run through ../../tools/native-env ../../tools/private-app sh tests/windows.sh
set -eu
: "${ZX_NAMESPACE_ROOT:?requires private-app}"
x86_64-w64-mingw32-gcc -DZX_PORTABLE -std=gnu99 -Wall -Wextra -Werror -I../../src \
  -I../../build/windows/include -L../../build/windows/lib -O2 -flto -fwhole-program \
  tests/windows.c windows.c ../../src/platform/windows/host.c -o "$HOME/sql.exe" \
  -lsqlite3 -lshell32 -ladvapi32 -luser32 -lbcrypt
ln -s "$PWD/../../build/sqlite3.dll" "$HOME/sqlite3.dll"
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
timeout 30 wine 'P:\sql.exe'
