#!/bin/sh
# Continuum-only boot (D-48), respawned by the card's inittab. The vendor's boot has already checked its files,
# decrypted driver.so to /tmp/cubegm and started its menu launcher (icube -> rkgame): stop both, then run Continuum.
cd /mnt/sdcard/Continuum93 || exit 1
mkdir -p logs
for i in 1 2 3 4 5; do   # icube may not have forked rkgame yet: a few passes over the first second
    busybox killall -9 icube rkgame 2>/dev/null
    busybox usleep 200000
done
exec ./c93host >>logs/host.log 2>&1
