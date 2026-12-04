#!/bin/sh
# Runs inside the r36s container (`./build.sh r36s`, D-47), at the repo root. Cross-builds for the R36S clone
# and lays out SD card trees: new files only, copied over the card's root, plus c93-setup/ (r36s/setup), which
# adds our lines to the vendor's own files from a PC (sh r36s/setup/test.sh checks it).
#   build/r36s/probe-card/   the probe core: which ways into the vendor menu work, and how fast the chip is
#   build/r36s/card/         Continuum 93: its core, Data, one launcher per program, c93-setup (the package)
#   build/r36s/exclusive/    the Continuum-only card: make-card.sh + our files (D-48)
set -e
T=mipsel-c93-linux-gnu
CFLAGS="-march=mips32r2 -mhard-float -O2 -fPIC -fvisibility=hidden"
OUT=build/r36s
mkdir -p $OUT

# Cores are dlopened by the vendor menu next to other cores: no undefined symbols, libgcc inside,
# and nothing newer than the device's glibc 2.20.
checked() {   # checked <so>: stripped, and refused if it needs more than the device has
    so=$1
    $T-strip --strip-unneeded "$so"
    if $T-readelf -V "$so" | grep -E 'GLIBC_2\.(2[1-9]|[3-9][0-9])' >/dev/null; then
        echo "r36s: $so needs a glibc newer than the device's 2.20"; exit 1
    fi
    echo "r36s: $so ($(wc -c < "$so") bytes; exports: $($T-nm -D --defined-only "$so" | grep -vc ' retro_') non-retro)"
}
core() {   # core <out.so> <C sources and flags...>
    so=$1; shift
    $T-gcc $CFLAGS -shared -static-libgcc -Wl,--no-undefined -o "$so" "$@"
    checked "$so"
}

# --- probe card (D-47 step 1) ---------------------------------------------------------------------------
# A card tree: only new files, copied over the card's root; c93-setup/ then amends the vendor files on a PC.
C=$OUT/probe-card
rm -rf $C && cp -R r36s/probe/card $C && mkdir -p $C/cubegm/cores
cp r36s/setup/install.* r36s/setup/uninstall.* $C/c93-setup/
core $C/cubegm/cores/libemu_c93probe.so -std=c99 r36s/probe/probe.c -ldl
echo "r36s: $C"

# --- Continuum 93 card (D-47) ------------------------------------------------------------------------------
M="-march=mips32r2 -mhard-float"
cmake -S . -B $OUT/cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=mips \
    -DCMAKE_C_COMPILER=$T-gcc -DCMAKE_CXX_COMPILER=$T-g++ -DCMAKE_C_FLAGS="$M" -DCMAKE_CXX_FLAGS="$M" \
    -DC93_APP=OFF -DC93_LIBRETRO=ON >/dev/null
cmake --build $OUT/cmake --target continuum_libretro
C=$OUT/card
rm -rf $C && cp -R r36s/card $C && mkdir -p $C/cubegm/cores $C/Continuum93
cp r36s/setup/install.* r36s/setup/uninstall.* $C/c93-setup/
cp -R Data $C/Continuum93/   # the repo's clean Data, as package.sh does for the desktop zips
cp $OUT/cmake/continuum_libretro.so $C/cubegm/cores/libemu_continuum.so
checked $C/cubegm/cores/libemu_continuum.so
echo "r36s: $C"

# --- Continuum-only card (D-48) ----------------------------------------------------------------------------
# Our half of the card; make-card.sh adds the handheld's own boot files from the user's stock card.
C=$OUT/exclusive
rm -rf $C && mkdir -p $C/Continuum93/logs
cp r36s/exclusive/make-card.sh r36s/exclusive/inittab r36s/exclusive/README.md $C/
cp r36s/exclusive/start.sh r36s/exclusive/start.c93 $C/Continuum93/
cp -R Data $C/Continuum93/
cp $OUT/card/cubegm/cores/libemu_continuum.so $C/Continuum93/
$T-gcc $CFLAGS -std=gnu99 -Isrc/third_party -o $C/Continuum93/c93host r36s/exclusive/host.c -ldl
checked $C/Continuum93/c93host
echo "r36s: $C"

sh r36s/setup/test.sh   # c93-setup under this awk too (Debian mawk; macOS has BWK awk)
