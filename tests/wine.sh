# Set up an empty Wine in $HOME, with that folder as drive P. Other scripts read this one.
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
timeout 200 wineboot -i
ln -s "$HOME" "$WINEPREFIX/dosdevices/p:"
