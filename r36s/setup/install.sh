#!/bin/sh
# Adds our lines to the vendor menu's files on this SD card (D-47), or takes exactly those lines out again (-u).
# Run it on a computer with the card in it:  sh /path/to/card/c93-setup/install.sh   (uninstall.sh to undo)
# Each file in add/ mirrors a card file. A line is added only when missing, so running twice changes nothing;
# config.xml takes its <core> block whole. Bytes are kept as they are (BOM, CRLF, any encoding).
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
CARD=$(dirname "$HERE")
MODE=add DID=updated
[ "$1" = -u ] && MODE=remove DID=removed
[ -d "$CARD/cubegm/cores" ] || { echo "c93-setup: $CARD has no cubegm/cores; is c93-setup in the card's root?"; exit 1; }
cd "$HERE/add"
find . -type f ! -name '._*' | while read -r f; do
    f=${f#./}
    t="$CARD/$f"
    bom=0
    if [ ! -f "$t" ]; then
        [ $MODE = add ] || continue
        mkdir -p "$(dirname "$t")" && : > "$t"
        case $f in *.csv) bom=1 ;; esac   # the menu's CSVs start with a BOM
    fi
    block=0
    case $f in */config.xml) block=1 ;; esac
    LC_ALL=C awk -v mode=$MODE -v block=$block -v bom=$bom '
        function key(s) { sub(/\r$/, "", s); sub(/^\357\273\277/, "", s); return s }
        NR == FNR { a[na++] = $0; if (key($0) != "") { ours[key($0)] = 1; ak[nk++] = key($0) } next }
        { t[nt++] = $0; have[key($0)] = 1 }
        function out(s) { if (bom) { printf "\357\273\277"; bom = 0 } print s }   # the BOM stays at the top
        END {
            if (mode == "remove" && sub(/^\357\273\277/, "", t[0])) bom = 1
            if (mode == "add") {
                for (i = 0; i < nt; i++) out(t[i])
                if (block) {
                    for (i = 0; i < nk; i++) if (!(ak[i] in have)) { for (j = 0; j < na; j++) out(a[j]); break }
                } else
                    for (i = 0; i < na; i++) if (key(a[i]) != "" && !(key(a[i]) in have)) { out(a[i]); have[key(a[i])] = 1 }
            } else if (block) {
                for (s = 0; s + nk <= nt; s++) {   # find our block, then drop it and the blank line before it
                    for (i = 0; i < nk && key(t[s + i]) == ak[i]; i++) ;
                    if (i == nk) break
                }
                if (s + nk > nt) s = nt
                from = (s < nt && s > 0 && key(t[s - 1]) == "" && key(a[0]) == "") ? s - 1 : s
                for (i = 0; i < nt; i++) if (i < from || i >= s + nk) out(t[i])
            } else
                for (i = 0; i < nt; i++) if (!(key(t[i]) in ours)) out(t[i])
        }' "$f" "$t" > "$t.c93tmp"
    if cmp -s "$t" "$t.c93tmp"; then rm "$t.c93tmp"; echo "c93-setup: $f unchanged"
    else mv "$t.c93tmp" "$t"; echo "c93-setup: $f $DID"; fi
done
echo "c93-setup: done ($MODE). Eject the card safely, then restart the console."
