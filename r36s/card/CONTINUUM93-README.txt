CONTINUUM 93 for the R36S handheld (HiChip HC1600A clone)
=========================================================

Continuum 93 is a fantasy retro computer. This package adds it to the handheld's own game menu as a
libretro core: its programs show up as games in the ATARI list, and Halcyon (its desktop) is one of them.

Which R36S is this for? The clone whose SD card has a "cubegm" folder and system folders such as ATARI,
FC, GBA. The original R36S (Rockchip, ArkOS) is a different machine: this package does not apply there.

INSTALL
1. Back up your SD card (copy everything on it to your PC).
2. Copy everything in this package onto the card's root. These are all new files; nothing on the card is
   overwritten.
3. With the card still in the PC, run the setup once:
     Windows:      double-click c93-setup\install.cmd on the card
     macOS/Linux:  sh <card>/c93-setup/install.sh
   It appends Continuum 93's lines to two of the menu's own files (only where missing; running it again
   changes nothing): cubegm/cores/config.xml and ATARI/filelist.csv.
4. Eject the card safely, put it back in the handheld and turn it on.

PLAY
Open ATARI. The "Continuum 93 - ..." entries are the Continuum programs:
  Halcyon          the desktop; opens every program on the machine
  Lantern          a platformer
  Prismfall        a falling-blocks game
  Neon Ricochet    a bat-and-ball game
  Bubble Universe, Cube 3D   demos
Halcyon: the d-pad moves the pointer (faster the longer you hold it), B clicks, A right-clicks.
Buttons: d-pad, A/B/X/Y, L/R, START and SELECT as the program says on screen. SELECT+START opens the
handheld's own menu, which is also how you leave a program. When a program ends, you are back in the list.
This version has no sound yet.

FILES
  Continuum93/Data       the machine: its OS, programs, fonts and your saved files
  Continuum93/logs       continuum.log, if something goes wrong
  cubegm/cores/libemu_continuum.so   the core
  ATARI/C93 *.C93        one small launcher per entry: its first line names the program to run

UNINSTALL
Run c93-setup\uninstall.cmd (or uninstall.sh): it takes out exactly the lines setup added. Then delete
Continuum93, cubegm/cores/libemu_continuum.so, the ATARI/C93 *.C93 files and c93-setup.
