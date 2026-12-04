# Continuum 93 only: an R36S clone card that boots straight into Continuum

This is for the R36S **clone** with a HiChip MIPS chip and the vendor game menu (not the Rockchip R36S).
The card holds only what the handheld's own boot needs, plus Continuum 93. When you power on, it shows the
vendor splash and then goes straight into Continuum 93, with no game menu.

## What you need

- Your handheld's **stock card**, or a full copy of it on your PC. The kernel, sound/video firmware and drivers
  are encrypted and made for your device, so they are copied from your card rather than shipped here.
- An **empty microSD card formatted as FAT32** (one partition; 1 GB is plenty).

## Make the card (macOS / Linux)

```sh
sh make-card.sh /Volumes/STOCK /Volumes/C93
```

The first path is the stock card (or its copy), the second is the empty card. The script copies the boot files
and then Continuum, and changes nothing on the stock card. Eject the card, put it in the handheld and power on.
To update Continuum later, run the same command again on the same card.

On Windows, run it from Git Bash or WSL with the drive paths (for example `/e` and `/f` in Git Bash).

## Using it

- Halcyon (the desktop) starts. The D-pad moves the pointer. Volume, brightness and power work as before.
- To start something else at power-on, edit the first line of `Continuum93/start.c93`. For example,
  `programs/lantern/lantern.lua` starts Lantern instead of Halcyon (`halcyon` is the default).
- When a program ends, Continuum starts again.
- Logs are in `Continuum93/logs/`: `continuum.log` (the machine) and `host.log` (screen, sound, buttons).

## How it works

The handheld's boot loader and kernel stay the vendor's. After the kernel checks its files and mounts the card,
it reads `rootfs/etc/inittab` from the card. Ours starts `cubevol` (the vendor's button, volume and battery
service) and `Continuum93/start.sh`. That script stops the vendor menu and runs `c93host`. `c93host` is a small
libretro frontend: it draws and plays sound through the vendor's `driver.so`, reads the buttons from `cubevol`,
and runs `libemu_continuum.so`.

To go back to the vendor system, use your stock card.
