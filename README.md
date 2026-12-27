# MaximumTilt
Modern wrapper for the Full Tilt! 1 and 2 games to enable them to work correctly on Windows 11.

MaximumTilt contains no game files. You need your own copy of the games.

## Status
- **Full Tilt! Pinball** (Space Cadet, Dragon's Keep, Skulduggery): borderless scaled full screen, centred window, music crash fixes, remappable keyboard and gamepad controls.
- **Full Tilt! 2 Pinball**: not started.
- **Launcher and installer**: not started.

## Trying it with Full Tilt! 1
You need the 32-bit Windows 95 version, found in `WIN95\FULLTILT` on the CD. The Windows 3.1 version cannot run on 64-bit Windows.

1. Copy that folder to your hard drive.
2. Copy `DSOUND.dll` into each of the `CADET`, `DRAGON` and `PIRATE` folders.
3. Copy `MaximumTilt.ini` into the folder that holds those three.
4. Run `CADET.EXE`, `DRAGON.EXE` or `PIRATES.EXE`.

The game's own files are never changed; to undo everything, delete `DSOUND.dll`.

## Controls
Edit `MaximumTilt.ini`. The file lists every key and button name, and changes apply while the game is running.

## Building
Run `./build.sh` with the 32-bit MinGW-w64 compiler installed.
