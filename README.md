# MaximumTilt
Modern wrapper for the Full Tilt! 1 and 2 games to enable them to work correctly on Windows 11.

MaximumTilt contains no game files. You need your own copy of the games.

## Status
All six tables work: borderless scaled full screen, centred window, music crash fixes, remappable keyboard and gamepad controls, and an in-game menu.
- **Full Tilt! Pinball**: Space Cadet, Dragon's Keep, Skulduggery.
- **Full Tilt! 2 Pinball**: Alien Daze, Captain Hero, Mad Scientist. The CD music plays from files, so the disc is not needed.

The launcher and installer are in progress.

## Trying it by hand
You need the 32-bit Windows 95 version of a game: `WIN95\FULLTILT` on the Full Tilt! CD, or `WIN95` on the Full Tilt! 2 CD. The Windows 3.1 versions cannot run on 64-bit Windows.

1. Copy that folder to your hard drive.
2. Copy `DSOUND.dll` into each table's folder (`CADET`, `DRAGON`, `PIRATE`, or `ALIEN`, `HERO`, `MAD`).
3. Copy `MaximumTilt.ini` into the folder that holds those.
4. Run a table's EXE. The logo video is skipped. Music is off until you turn it on in the menu or with Ctrl+M; after that it stays on for all three tables of that game.

The game's own files are never changed; to undo everything, delete `DSOUND.dll`.

### Full Tilt! 2 CD music
Put the disc's audio tracks beside the table folders as `CDMusic\Track02.wav` to `CDMusic\Track23.wav` (uncompressed WAV). Without them the game uses a real disc if there is one, or its simpler MIDI music.

## In-game menu and controls
Press **Esc**, or **Start** on a gamepad. The menu pauses the game and has new game, players, full screen, sounds, music, high scores and exit. It works with the keyboard, mouse and gamepad.

Choose **Controls** there to change any key or button. Changes are saved to `MaximumTilt.ini`, which you can also edit by hand: it lists every key and button name, and changes apply while the game is running.

## Building
Run `./build.sh` with the 32-bit MinGW-w64 compiler installed.
