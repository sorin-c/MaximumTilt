# Maximum Tilt!
Modern wrapper for the Full Tilt! 1 and 2 games to enable them to work correctly on Windows 11 with full controller support.

MaximumTilt contains no game files. You need your own copy of the games.

## Status
All six tables work: borderless scaled full screen, centred window, music crash fixes, remappable keyboard and gamepad controls, and an in-game menu.
- **Full Tilt! Pinball**: Space Cadet, Dragon's Keep, Skulduggery.
- **Full Tilt! 2 Pinball**: Alien Daze, Captain Hero, Mad Scientist. The CD music plays from files, so the disc is not needed.

The launcher installs either game, or both, and starts the tables.

## Getting started
1. Download the zip from the [latest release](https://github.com/sorin-c/MaximumTilt/releases/latest), put `MaximumTilt.exe` in a folder of its own and run it. Windows may warn you because the program isn't signed; choose **More info**, then **Run anyway**.
2. Choose your copy of a game, or drop it on the window. It can be:
   - a CD image: `.iso`, `.img`, or `.bin` with its `.cue`
   - a `.zip` with a CD image or the game's files in it
   - the CD itself, or a folder with the game in it
3. Pick a table and press Play. On a gamepad, choose with a stick or the D-pad (up and down switch between the games) and press A or Start. Music is off until you turn it on in the table's menu (Esc) or with Ctrl+M.

Either game works without the other. They are installed beside `MaximumTilt.exe` in `FullTilt1` and `FullTilt2`, or in `%LOCALAPPDATA%\MaximumTilt` if that folder can't be written to. To remove a game, delete its folder. The Full Tilt! 2 CD music is only copied from a `.bin` image with its `.cue`, not from a real disc.

`MaximumTilt.exe /install <file or folder>` installs without opening the window.

## Trying it by hand
You need the 32-bit Windows 95 version of a game: `WIN95\FULLTILT` on the Full Tilt! CD, or `WIN95` on the Full Tilt! 2 CD. The Windows 3.1 versions cannot run on 64-bit Windows.

1. Copy that folder to your hard drive.
2. Copy `DSOUND.dll` into each table's folder (`CADET`, `DRAGON`, `PIRATE`, or `ALIEN`, `HERO`, `MAD`).
3. Copy `MaximumTilt.ini` into the folder that holds those.
4. Run a table's EXE. The logo video is skipped.

The game's own files are never changed; to undo everything, delete `DSOUND.dll`.

### Full Tilt! 2 CD music
Put the disc's audio tracks beside the table folders as `CDMusic\Track02.wav` to `CDMusic\Track23.wav` (uncompressed WAV). Without them the game uses a real disc if there is one, or its simpler MIDI music.

## In-game menu and controls
Press **Esc**, or **Start** on a gamepad. The menu pauses the game and works with the keyboard, mouse and gamepad (either stick or the D-pad). It has:
- new game, for one to four players, and another table without going back to the launcher
- the high scores; after a game, the name you entered last is filled in already
- sounds and music
- vibration of the gamepad with the flippers, light to strong
- in full screen, **Zoom**, which makes the table up to one and a half times as large, with the flippers always in sight
- in full screen on the Full Tilt! 1 tables, **Backbox**: the whole score panel, only its texts beside the table, or only its texts at the right
- the frame rate

Choose keys and gamepad buttons with **Controls** in the launcher, which sets them for all the tables, or in this menu, which sets them for the game you are playing. They are saved in `MaximumTilt.ini` in each game's folder, which you can also edit by hand: it lists every key and button name, and changes apply while the game is running.

## Building
Run `./build.sh` with the 32-bit MinGW-w64 compiler installed.

## Credits
Zip files are read with [miniz](https://github.com/richgel999/miniz) (MIT licence, in `third_party/miniz`). The menu's font is [Chakra Petch](https://github.com/m4rc1e/Chakra-Petch) (SIL Open Font License, in `third_party/chakra-petch`).
