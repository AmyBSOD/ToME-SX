This is a random dungeon generator C program for ToME-SX, written by Amy.

Usage:
1. Run makedungeons.bat
2. Copy the d_info.txt file it creates over the existing d_info.txt file in lib/edit
3. Delete the d_info.raw file in the lib/data folder (IMPORTANT! if you don't, the changed file might not take effect)
4. Run ToME-SX

In order to revert back to the "standard" dungeon definition file:
1. Delete any d_info.txt file created by the "makedungeons" program
2. Copy the "orig d_info.txt" file to "d_info.txt"
3. Copy that file to the lib/edit folder
4. Delete the d_info.raw file in the lib/data folder (IMPORTANT! if you don't, the changed file might not take effect)
5. Run ToME-SX

*Make sure you don't accidentally delete the "orig d_info.txt" file; it contains the original dungeon definitions!*

It is intended that you run this utility before you start a character, and don't change the d_info.txt file after the character has been started because the dungeon towns are initialized upon starting a character, depending on which dungeons can have them. Changing the files while you have a character in progress can result in these towns erroring out. Once your character has died, you can roll up a new d_info.txt file (or revert to the default one) with no ill effects.

The file tomedungeons.c contains the source code of this utility.
The tomedung.exe is the compiled binary of this utility.

This utility has been tested on Windows XP. It should run on most other Windows OSes too.

Disclaimer: You may use this utility for whatever purpose you can think of and also modify it, but Amy takes no responsibility for damage caused by running the utility. If you make changes to this program and then use it for your own game, it'd be nice if you gave credit.
-- Amy Bluescreenofdeath, June 2024