#!/bin/sh
# Builds Continuum 93 on Linux/macOS (needs cmake, ninja or make, a C++20 compiler, and SDL3's
# build deps: on Debian/Ubuntu see https://wiki.libsdl.org/SDL3/README-linux).
#   ./build.sh          Release -> build/release/continuum
#   ./build.sh debug    Debug   -> build/debug/continuum
#   ./build.sh linux    Docker  -> build/linux-x64, build/linux-arm64 (glibc 2.36+: Raspberry Pi OS bookworm too)
#   ./build.sh web      Docker  -> build/web (serve with COOP/COEP headers, docs/WEB.md)
#   ./build.sh all      release + linux + web + r36s
#   ./build.sh boot [x64|x86|rpi]  Docker -> bootable images (PCs, Raspberry Pi), dist/continuum93-boot-*.zip (docs/BOOT.md)
#   ./build.sh r36s     Docker  -> build/r36s: the R36S clone (HiChip MIPS) libretro core and SD card tree (D-47)
set -e
ROOT="$(cd "$(dirname "$0")" && pwd)"
EMSDK=emscripten/emsdk:6.0.13

native() {
    DIR="$ROOT/build/$(echo $1 | tr A-Z a-z)"
    GEN=""; command -v ninja >/dev/null && GEN="-G Ninja"
    cmake -S "$ROOT" -B "$DIR" $GEN -DCMAKE_BUILD_TYPE=$1 >/dev/null
    cmake --build "$DIR" --parallel
    echo "build: $DIR/continuum"
}

# docked <image> <build dir> <configure command> [docker args]: builds as root in the container,
# then hands the outputs back to the calling user.
docked() {
    img=$1 dir=$2 cfg=$3; shift 3
    docker run --rm "$@" -v "$ROOT:/src" -w /src "$img" sh -c \
        "$cfg >/dev/null && cmake --build $dir --parallel && chown -R $(id -u):$(id -g) $dir"
    echo "build: $ROOT/$dir"
}

linux() {
    for a in amd64:x64 arm64:arm64; do
        p=${a%:*} n=${a#*:}
        # arm64 runs emulated (QEMU, built into Docker Desktop; on Linux: docker run --privileged --rm tonistiigi/binfmt --install arm64)
        docker build -q --platform linux/$p -t continuum93-linux:$p -f "$ROOT/docker/linux.Dockerfile" "$ROOT/docker" >/dev/null
        docked continuum93-linux:$p build/linux-$n "cmake -S . -B build/linux-$n -G Ninja -DCMAKE_BUILD_TYPE=Release" --platform linux/$p
    done
}

# The named volume keeps Emscripten's compiled system libraries between runs.
web() {
    docked $EMSDK build/web "emcmake cmake -S . -B build/web -DCMAKE_BUILD_TYPE=Release" \
        -v continuum93-emcache:/emsdk/upstream/emscripten/cache
}

# Each arch builds in its own container (x86 runs natively as linux/386); the volume keeps the kernel trees.
boot() {
    # The Pi: its userland in an emulated arm64 container, then its kernel and image cross-built on amd64.
    for a in amd64:x64:all 386:x86:all arm64:rpi:userland amd64:rpi:image; do
        p=${a%%:*} s=${a##*:} n=${a#*:}
        n=${n%:*}
        [ -z "$1" ] || [ "$1" = $n ] || continue
        docker build -q --platform linux/$p -t continuum93-boot:$p "$ROOT/boot" >/dev/null
        docker run --rm --platform linux/$p -v "$ROOT:/src" -v continuum93-boot:/cache continuum93-boot:$p sh /src/boot/build.sh $n $s
    done
}

# The R36S clone's toolchain is built into the image once (about an hour); later runs only compile.
r36s() {
    docker build -q -t continuum93-r36s "$ROOT/r36s" >/dev/null
    docker run --rm -v "$ROOT:/src" -w /src continuum93-r36s sh -c "sh r36s/build.sh && chown -R $(id -u):$(id -g) build/r36s"
}

case "$1" in
    "")    native Release ;;
    debug) native Debug ;;
    linux) linux ;;
    web)   web ;;
    all)   native Release; linux; web; r36s ;;
    boot)  boot "$2" ;;
    r36s)  r36s ;;
    *)     echo "usage: $0 [debug|linux|web|all|boot [x64|x86|rpi]|r36s]"; exit 1 ;;
esac
