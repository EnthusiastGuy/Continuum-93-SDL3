#!/bin/sh
# Makes a Continuum-only microSD card for the R36S clone (D-48):  sh make-card.sh <stock card or its backup> <card>
# The target is an empty FAT32 card (or one this script made, to update it). From the stock card it copies only what
# the handheld's own boot loads or verifies: the encrypted kernel, AVP and device tree (both name sets: the loader
# picks one by RAM size), the 18 files the boot's integrity check lists, the C library, busybox and cubevol (the
# pad scan, volume, battery and power-off). Nothing from the stock card is changed; everything else is Continuum's.
set -e
SRC=${1:?usage: sh make-card.sh <stock card or backup> <empty card>}
DST=${2:?usage: sh make-card.sh <stock card or backup> <empty card>}
HERE=$(cd "$(dirname "$0")" && pwd)
[ -f "$SRC/cubegm/AcXtrnal" ] && [ -d "$SRC/rootfs" ] || { echo "make-card: $SRC is not a stock R36S clone card"; exit 1; }
if [ -d "$DST/cubegm" ] && [ ! -f "$DST/Continuum93/c93host" ]; then
    echo "make-card: $DST already holds a stock system; use an empty FAT32 card"; exit 1
fi

copy() {   # copy <dir> <files...>: from the stock card to the same place on the target
    d=$1; shift
    mkdir -p "$DST/$d"
    for f in "$@"; do
        [ -f "$SRC/$d/$f" ] || { echo "make-card: $SRC/$d/$f is missing"; exit 1; }
        cp "$SRC/$d/$f" "$DST/$d/$f"
    done
}
copy cubegm advapi32.dll ApplicationFrame.dll Bubbles.scr vmlinux.uImage avp.uImage dtb.bin xgame-logo.bmp \
    AcXtrnal rkgame driver.so pagefile.sys cubepoweroff.bmp joystick.cpd
copy cubegm/lib ld.so.1 libc.so.6 libdl.so.2 libfreetype.so.6 libgcc_s.so.1 libm.so.6 libpthread.so.0 librt.so.1 \
    libstdc++.so.6 libz.so.1
copy cubegm/usr/lib libhcfota.so libpng16.so.16 libSDL-1.2.so.0 libts.so.0
copy rootfs/lib ld.so.1 libc.so.6 libdl.so.2 libgcc_s.so.1 libm.so.6 libpthread.so.0 librt.so.1 libstdc++.so.6
copy rootfs/usr/lib liblvgl.so libzip.so.5 libfreetype.so.6 libz.so.1
copy rootfs/usr/bin cubevol
mkdir -p "$DST/rootfs/etc"
cp -R "$SRC/rootfs/etc/." "$DST/rootfs/etc/"

# FAT has no links: busybox once per command the boot scripts and init call after the card is mounted over /bin.
bb() {   # bb <dir> <applets...>
    mkdir -p "$DST/rootfs/$1"
    d=$1; shift
    for a in "$@"; do cp "$SRC/rootfs/bin/busybox" "$DST/rootfs/$d/$a"; done
}
bb bin busybox sh ash cat chmod echo grep kill ln ls mkdir mount mv rm sleep umount usleep
bb sbin init swapon swapoff mkswap poweroff reboot halt mdev
bb usr/bin awk free killall fallocate

# Continuum: the core, its host, the launcher and Data; the inittab that starts it instead of the menu.
cp -R "$HERE/Continuum93" "$DST/"
cp "$HERE/inittab" "$DST/rootfs/etc/inittab"
command -v dot_clean >/dev/null && dot_clean -m "$DST" 2>/dev/null || true   # macOS: no ._ files on the card
sync
echo "make-card: $DST is a Continuum 93 card; eject it and power the handheld on"
