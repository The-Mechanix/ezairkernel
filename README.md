This is my version of the EZFlash Air Kernel based on Firmware 5, Kernel 1.06

You NEED to be on Firmware 5 and Kernel 1.06 to update to this.

Fixes are as follows.
 
 Fixes:

-Gave the whole menu a proper NES-style overhaul, with cleaner colours, better contrast and easier-to-read menus.

-Added a Tools menu so the new features are easy to find.

-Added save history with three previous versions of each save and a restore option.

-Reworked saving so the existing save is kept while its replacement is written and checked.

-Fixed incorrect save sizes, including short imported Mario Kart saves and larger saves getting cut down during manual backups.

-Fixed failed save operations being reported as successful. Pending saves now stay flagged until the backup is checked.

-Added warnings when two games would use the same save filename.

-Added automatic verification after writing games to NOR. It checks the actual game data, patches, allocation map and game list.

-Fixed a bug where browsing NOR could clear its game index after a failed scan.

-Fixed problems with cancelling a format, deleting games from a full list and handling damaged game records.

-Added better NOR storage information, including the largest free gap, remaining game slots and the game actually used by Mode B.

-Added favourites for both SD games and installed games—24 SD bookmarks and up to 64 installed favourites.

-Added a recently played list for the last 10 games launched through Mode A.

-Added game search, an on-screen keyboard and filters for GBA, GB, GBC and NES.

-Added per-game settings for Clean/Addon installs, save type, reset and cheats.

-Fixed cheat selections carrying over between games, hotkey toggling and several bugs in the reset/cheat patches.

-Fixed ROM patching errors that could alter the wrong bytes or overlap other patches.

-Fixed Mode B save handling when games are deleted or replaced, including emulator games occupying the first NOR slot.

-Cleaned up folder navigation, long filenames, thumbnails, scrolling and button combinations.

-Fixed SD and filesystem error handling, including mirrored FAT writes and exFAT directory issues.

-Cut down on repeat SD reads and memory copies when loading games, sorting folders and figuring out which save type a game needs.

-Fixed how GB, GBC and NES games sit in NOR so the emulator reads the ROM from the right spot.

-Switched GB and GBC games over to Satoru and updated PocketNES for NES games.

-Added per-game emulator settings to the NES-style menu. You can pick the screen size, colours and brightness for each game before writing it to NOR.

-Added green, amber, blue and greyscale palettes for original Game Boy games, plus an option to give GBC games the colours of the original LCD.

-Sped up drawing backgrounds and sprites in GB and GBC games, especially when using Fit mode. Fixed Fit cutting off the far-right edge of the picture.

-Fixed GB and GBC timer issues that could make a game wait too long before it started running again.

-Fixed GB and GBC quick-loads freezing and quick-saves messing up the graphics when using a scaled screen size.

-Fixed a GB and GBC save bug where filling the save-state space exactly could overwrite the first byte of your in-game save.

-Sped up NES games that use the MMC1 mapper. Fixed cases where a game could jump to the wrong part of the ROM and added support for more NES CPU instructions.

-Fixed sampled NES audio playing from the wrong spot when a game switched ROM banks. Loading a new save state now resumes the sample where you left off.

-Gave GB/GBC and NES their own save files. GB and GBC use .ssv, NES uses .nsv, and GBA keeps .sav. You can import matching in-game progress from an older .esv and keep the original file.

-Added checks for damaged emulator saves and saves that belong to another game.

-Sped up NOR installs by skipping blank padding. The cart still checks the whole block after writing. For the first NOR game, it now writes the Mode B boot header last, after the game data has been written and checked.

-Added a check that your GBA save made it from the SD card into the cart’s memory before the game starts.

-Made reset and cheats work independently in Addon mode, so you can enable either one on its own.

-Made it harder to throw away a save by accident. With Auto Save off, pressing B brings up a warning and it takes a separate press of Start to discard your progress. Delete prompts now show the full filename too.

-Added a Snezziboy tool for turning supported SNES games into standalone .gba files. Speed and sound depend on the game.

-Added diagnostics for the FPGA version, SD card format, read errors and the exact spot where a NOR write failed verification. Removed the old FPGA updater from the kernel. This build is for Air carts already on FW5. 

-Updated Satoru from 0.91-rc1 to 0.99-rc1, including a fix for stray grey marks that could show up in the top-left corner when some games started.

-Sped up sideways scrolling in GBC games. As the camera moves, Satoru reuses background pixels it’s already drawn. When a sprite moves, it can redraw just the rows the sprite moved from and the rows it moved into.

-Fixed a stutter in Fit, Wide and Full where one slow frame could make the next one wait too. Auto draws more often when the game keeps up and skips frames in heavier scenes.

-Fixed a thin line that could show up between a stationary status bar and the scrolling level underneath it.

-Improved support for games that change colours or sprites partway down the screen, or switch ROM banks while copying graphics. Sped up games that spend a lot of time waiting for a particular screen line.

-Fixed how Digimon 2 and Digimon 4 switch between sections of the ROM. Also fixed a freeze that could happen when a GB or GBC game read the controls and then read from $FFF0.

-Added ten colour schemes for Satoru’s in-game menu and an optional Satoru border for games without their own Super Game Boy border.

-Added a clock menu for GB and GBC games that have a built-in clock. It tells you when a change will only last until you quit, and keeps your edits if saving fails so you can try again.

-Fixed a bug where using L + Left to switch back to Normal could send a GB or GBC game into fast-forward when it briefly turned its screen off.

-Fixed the FPS counter showing an old or half-counted reading after changing screen size, switching speed or coming back from the emulator menu.

-Cut down on repeat work when drawing sprites and figuring out which colours and flipped tiles to use in Fit, Wide and Full.

-Sped up vertical and diagonal scrolling in GBC games. When the camera moves, Satoru can reuse a background row it already drew, even after that row moves to a different spot on the screen.

-Fixed pressing A on Write to NOR Addon doing nothing when Reset and Cheats were both off. It now opens Game setup so you can turn one on, then takes you back to Addon when you save.

-Improved full-screen scrolling in Super Mario Bros. Deluxe. Satoru now draws matching rows of solid colour once and reuses them across neighbouring tiles, which cuts down on the work it does drawing the sky in World 1-1. Other GB and GBC games with similar backgrounds can use the same shortcut.

#EZ-FLASH  Air Kernel

### How to build 

    1.We use devkitARM_r53, you can use the current version or newer.
    2.Set the following environment variables in system, or modify the value in build.bat, based on your installation path
 
        PATH,DEVKITARM,DEVKITPRO,LIBGBA

    3.Double click on build.bat under winodws. If it goes well, you will get ezairkernel.gba
    4.Double click on  Link_kernel_image.exe link the ezairkernel.gba and image.bin to ezairkernel.bin, that is the Air kernel upgrade file
