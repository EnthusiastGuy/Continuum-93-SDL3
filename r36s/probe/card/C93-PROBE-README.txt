C93 PROBE - a one-off test for the R36S clone (HiChip HC1600A) before Continuum 93 itself.

0. Back up the whole SD card (an image, or copy every file to your PC).
1. Copy everything in this folder onto the card's root. Nothing of the card's is overwritten: these are all
   new files.
2. With the card still in the PC, run c93-setup\install.cmd from the card (Windows, double-click), or
   sh /Volumes/<card>/c93-setup/install.sh (macOS; Linux: the card's mount point).
   It appends our lines to 3 of the menu's files, only where missing, and keeps everything else as it is:
   cubegm/cores/config.xml (registers the core), cubegm/cores/filelist.xml, ATARI/filelist.csv.
3. Eject the card safely, put it back and restart the console.
4. Look for:
   - a CONTINUUM system in the main menu (unlikely: the menu's systems are built in),
   - "C93 Probe A" and "C93 Probe B" in the ATARI list, and in All emulators.
5. Start each probe you can see. On screen: colour bars, a white 1-pixel border, a moving black bar,
   and 16 boxes at the bottom. Press every button (also L2/R2, FN, volume) for a second each; boxes light
   and it beeps. Try the in-game menu (SELECT+START), quick save FN+A, quick load FN+B, then quit.
   Note: is the picture stretched (16:9 into 4:3) or letterboxed? Is the border visible on all 4 sides?
   Does the moving bar glide smoothly?
6. Optional, the boot-straight-into-Continuum test (setting.xml autorun): copy cubegm/setting.xml to your PC
   as a backup, then in the card's copy (all one line) change <autorun file="" driver="" /> to
       <autorun file="ATARI/C93 Probe A.C93" driver="libemu_c93probe.so" />
   and restart. Does the probe start by itself? If not, try file="/mnt/sdcard/ATARI/C93 Probe A.C93".
   Note how many seconds from power-on to the colour bars. Afterwards put the backup back.
7. Send back c93probe.log from the card's root (or the ATARI folder) and your notes.

Undo: run c93-setup\uninstall.cmd (or uninstall.sh): it takes out exactly our lines. Then delete
cubegm/cores/libemu_c93probe.so, the .C93 files, the CONTINUUM folder, c93-setup and this file.
