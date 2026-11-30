#!/bin/sh
# Self-check for c93-setup: install, install again, uninstall on a fake card made of the vendor files
# (r36s/vendor), plus a card the user modded. Prints "c93-setup test: ok" or exits 1.
#   sh r36s/setup/test.sh                          install.sh
#   sh r36s/setup/test.sh r36s/setup/install.ps1   install.ps1 (needs pwsh on the PATH)
set -e
R=$(cd "$(dirname "$0")/../.." && pwd)
INSTALL=${1:-$R/r36s/setup/install.sh}
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
fail() { echo "c93-setup test: FAIL: $*"; exit 1; }
run() {
    case $INSTALL in
        *.ps1) pwsh -NoProfile -File "$INSTALL" $([ "$1" = -u ] && echo -Remove) ;;
        *) sh "$INSTALL" "$@" ;;
    esac > "$W/out" || fail "install $* exited non-zero: $(cat "$W/out")"
}

mkdir -p "$W/orig/cubegm/cores" "$W/orig/ATARI"
cp "$R/r36s/vendor/config.xml" "$R/r36s/vendor/filelist.xml" "$W/orig/cubegm/cores/"
cp "$R/r36s/vendor/ATARI-filelist.csv" "$W/orig/ATARI/filelist.csv"
cp -R "$W/orig" "$W/card"
cp -R "$R/r36s/probe/card/c93-setup" "$W/card/"
cp "$R"/r36s/setup/install.* "$R"/r36s/setup/uninstall.* "$W/card/c93-setup/"
INSTALL="$W/card/c93-setup/$(basename "$INSTALL")"
cd "$W/card"

run
grep -q 'file="libemu_c93probe.so"' cubegm/cores/config.xml || fail "config.xml block missing"
[ "$(tail -n 1 cubegm/cores/filelist.xml)" = '<file name="ATARI/C93 Probe B.C93" core="libemu_c93probe.so" />' ] || fail "filelist.xml line"
[ "$(tail -c 2 ATARI/filelist.csv | od -An -c | tr -d ' ')" = '\r\n' ] || fail "CSV rows lost their CRLF"
[ "$(head -c 3 CONTINUUM/filelist.csv | od -An -tx1 | tr -d ' ')" = efbbbf ] || fail "new CSV has no BOM"
[ "$(grep -c 'C93 Probe' ATARI/filelist.csv)" = 2 ] || fail "ATARI rows"

for f in cubegm/cores/config.xml cubegm/cores/filelist.xml ATARI/filelist.csv CONTINUUM/filelist.csv; do cp "$f" "$W/once.$(echo "$f" | tr / _)"; done
run
for f in cubegm/cores/config.xml cubegm/cores/filelist.xml ATARI/filelist.csv CONTINUUM/filelist.csv; do
    cmp -s "$f" "$W/once.$(echo "$f" | tr / _)" || fail "second install changed $f"
done

run -u
for f in cubegm/cores/config.xml cubegm/cores/filelist.xml ATARI/filelist.csv; do
    cmp -s "$f" "$W/orig/$f" || fail "uninstall did not restore $f byte for byte"
done

# A modded card: the user's row after ours with no final newline, our row first in an LF-only CSV.
run
printf 'My Game.A26,My Game,My Game' >> ATARI/filelist.csv
printf '\357\273\277C93 Probe C.C93,C93 Probe C,C93 Probe C\nOther.ws,Other,Other\n' > CONTINUUM/filelist.csv
run
[ "$(grep -c 'C93 Probe' ATARI/filelist.csv)" = 2 ] || fail "reinstall duplicated rows"
run -u
grep -q '^My Game.A26' ATARI/filelist.csv || fail "uninstall lost the user's row"
grep -q 'C93 Probe' ATARI/filelist.csv CONTINUUM/filelist.csv && fail "uninstall left our rows"
printf '\357\273\277Other.ws,Other,Other\n' | cmp -s - CONTINUUM/filelist.csv || fail "uninstall: want BOM + the user's row"
echo "c93-setup test: ok"
