# Huffy Chess

![Huffy Chess](huffy.png)

A native C++20 chess application. It supports offline play plus LAN games with direct IPv4 joining or automatic UDP discovery, a graphical SDL board, complete FEN state, legal moves, promotion selection, clocks, SAN/PGN export, and perft validation. Internet features are not included.

## Build

```powershell
cmake -S . -B build
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

The project detects the installed SDL2 package from vcpkg on Windows. On other systems, install SDL2 development files or configure with your package manager's CMake toolchain.

Run `build/huffy-chess.exe` (or `build/Debug/huffy-chess.exe` for Visual Studio generators).

## Releases

Prebuilt installers are attached to each [GitHub release](https://github.com/rodhuffaker/HuffyChess/releases):

- **Linux:** a `.deb` built via `cpack -G DEB` (see `CMakeLists.txt`'s `CPACK_DEBIAN_*` settings). Installs a desktop launcher, icon, and recommends the `stockfish` apt package for engine analysis.
- **Windows:** an NSIS installer. Build it on Windows with CMake + the vendored `tools/nsis-3.12-setup.exe`, then `cpack -C Release -G NSIS64` from the build directory. It can also be cross-built from Linux with `tools/windows/build-windows-installer.sh` (uses mingw-w64 and the official SDL2 mingw devel packages).

## Troubleshooting

- Some Windows/MSBuild environments expose both `Path` and `PATH`. That can make Visual Studio builds fail with `MSB6001` from `CL.exe` because the environment dictionary treats those keys as duplicates. If that happens, normalize the environment so only one of them is exported before invoking `cmake --build`.

## Local controls

- Click or drag a piece to a highlighted square to move.
- Choose the desired promotion piece from the displayed chooser.
- The app opens to a local main menu with New Local Game, Play Computer, Resume Game, PGN loading, Settings, and a Controls reference. New games open a setup screen where opponent type, computer color, AI level, and time control are chosen before play. The board window is resizable and scales its interface while preserving the board proportions.
- Choose `Host or join LAN game` to host a LAN match, join by IPv4 address, or choose a detected host from the discovered-host list. The hosting computer is authoritative; colors are randomized when the guest joins. TCP port `42420` and UDP discovery port `42421` must be allowed through the host's firewall. LAN clock synchronization and automatic discovery are supported.
- The sidebar provides local/opponent setup (including computer as White or Black), all standard local clock presets, board themes, save/load, resignation/draw, replay, and settings. New games, resignations, draws, and rematches ask for confirmation. `Load PGN` opens a local browser for `.pgn` files in the game folder. Board themes and settings persist locally.
- In replay mode, use the first/previous/next/last buttons or the left/right arrow keys to step through PGN move history.
- `Hint` highlights a move suggested by the configured built-in local AI; it never requires an engine download or network access.
- Keyboard: `N` local game, `C` computer game, `Enter` resume, `L` load, and `O` settings from the main menu. In a game, `M` returns to the menu safely; `U`, `R`, `F`, `S`, arrows, and `Esc` remain available. `Esc` closes an open overlay before it exits the application.
- The computer visibly thinks for a short moment before moving; its pieces cannot be moved by the local player during that turn. Settings allow player-name editing, AI strength, coordinate labels, legal-move hints, move animation, and optional local sound feedback. Right-click any square to add or remove a red board annotation.
- `U`: undo; `R`: new game; `F`: flip; `S`: save `local_game.pgn`; `Esc`: exit.
