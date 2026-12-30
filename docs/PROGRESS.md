# Progress

## Current Status

Milestones 1–4 and 7–8 are complete. LAN games support host-authoritative validation, clocks, and automatic UDP discovery; Internet features remain deferred. A self-contained Windows installer is now produced and validated.

## Completed

- CMake C++20 project, executable, and CTest test target.
- Dependency-free chess core: 0–63 squares, FEN, UCI moves, attack detection, pseudo/legal move generation, make/undo, castling, en passant, promotion, and perft.
- Standard start-position perft tests through depth 5 plus special-rule tests.
- `Game` orchestration with validated history, undo, checkmate/stalemate, fifty-move and repetition draws, resignation, draw agreement, insufficient-material detection, clocks, SAN, and PGN export.
- SDL local two-player board with selection, legal-target highlights, all promotion choices, board flip, restart, undo, and a monotonic clock loop.
- Local product additions: a resizable main menu and game setup flow, a dedicated pre-game setup screen, explicit autosave recovery, Cburnett SVG piece assets, configurable move interpolation, persisted board themes, the full local clock preset set, local/computer side selection, two-ply computer undo, compact player/clock/material HUD, paired recent-move history, confirmed rematch/new-game/resign/draw actions, draw/resign controls, a local PGN file browser, FEN-aware PGN loading, built-in offline move hints, first/previous/next/last replay navigation, editable player name, board annotations, keyboard menu navigation with modal dismissal, an in-app controls reference, local move/capture sound assets, a short visible computer-thinking delay with input protection, save feedback, and widget-rendered sidebar controls and overlays.
- Release ZIP validation: package includes the executable, 12 Cburnett SVG assets, local move/capture MP3 files, SDL2, SDL2_ttf, SDL2_mixer, mpg123, and font runtime dependencies.
- UDP LAN discovery: versioned host announcements on port 42421, browser-side discovered-host list with stale cleanup, and one-click joining from the LAN menu.
- Reworked the SDL UI around Dear ImGui (vendored from its official repository) as a compact desktop chess workspace: File/Game/Settings menu, narrow toolbar, square board workspace, and a docked sidebar with a scrollable SAN move table, reserved engine information, and a board-settings popup. Board-theme selection now lives in that settings popup instead of consuming permanent board space.
- Added persisted window-resolution choices (1280x800 through 2560x1440), monitor-bounds clamping, and a draggable board/sidebar splitter whose 20–45% sidebar ratio persists between launches.
- Fullscreen is now the persisted default. The centered Board Settings popup provides a Fullscreen toggle and window-size choices when using windowed mode.
- Consolidated every settings entry point onto the centered Dear ImGui Board Settings popup, removing the remaining fixed-position SDL settings overlay from normal navigation.
- Migrated the startup/new-game surface to Dear ImGui and made Dear ImGui capture pointer/keyboard input before legacy board handling. Remaining legacy setup, LAN, library, and help overlays are scheduled for the same migration.
- All user-facing menus and modal workflows now render through Dear ImGui: startup/new game, LAN host/join and discovery, game options, PGN loading, controls, confirmation, promotion, and appearance/display settings. The legacy SDL overlay paths are no longer drawn in normal use.
- Added persistent application-wide ImGui/desktop themes: Dark, Light, Classic, Nord, and Solarized Dark. Board palettes remain independently selectable. The former green accent has been removed; File → Quit is available in fullscreen.
- Expanded LAN QA with automated loopback host/guest coverage for both color assignments, direct connection, accepted/rejected moves, clock synchronization, draw offer/acceptance, rematch protocol, resignation, and disconnect feedback. LAN draw offers now surface an acceptance dialog in the UI.
- Integrated Stockfish 18 through a Windows UCI process adapter. The Engine dock can start and stop analysis for the current FEN, showing evaluation, search depth, and principal variation. The executable path is configurable in Appearance & Display; a supplied Stockfish smoke test verifies a real engine search.
- Renamed the application to Huffy Chess, including its window title, package/executable name, LAN advertising, and new PGN event labels.
- Added a Huffy visual polish pass: the default desktop theme now uses an obsidian-and-bronze palette, the toolbar has a compact wordmark, the board sits on a thin desktop-style mat, and pieces render with a subtle silhouette shadow for legibility across board palettes.
- Made Stockfish strictly a post-game/review tool rather than a live-play aid. The sidebar now exposes icon-based replay controls for review mode, including beginning, previous, next, and final position navigation.
- Added a post-game Stockfish performance review. It assesses each played move against a bounded engine search, reports separate White/Black accuracy bands, and produces clearly labeled provisional performance-Elo estimates rather than claiming an official rating.
- Promoted player identity into the game workflow: local setup now records distinct White and Black names, computer setup records the human name, the active sidebar/status display both names with clocks, and PGN exports preserve those names.
- Added LAN player-name exchange to protocol version 2 so each connected peer receives the opponent's name and sees it in the correct White/Black slot. Review navigation now plays move/capture feedback, and a distinct generated checkmate cue plays when a game-ending mating move is made or reviewed.
- Packaged Huffy Chess as a single NSIS Windows installer (`dist/Huffy Chess-0.1.0-win64.exe`) with SDL runtimes, assets, splash artwork, and Stockfish bundled. It installs cleanly without prior player names, settings, PGNs, autosaves, or other user history.
- Moved persistent settings and game-history storage to each user's Local AppData `Huffy Chess` directory. Fresh installs begin with neutral player defaults (`Player`, `White`, and `Black`) rather than developer/test data.
- Added a multi-resolution Huffy Chess application icon: a gold H medallion is embedded in both the game executable and installer. The installer creates a Start Menu shortcut, offers an optional desktop shortcut, and offers to launch the game on completion.
- Corrected installed asset resolution: SVG pieces and move/capture audio are now loaded relative to the executable's `bin/assets` directory, so Start Menu and desktop shortcuts work regardless of their working directory.

## In Progress

- Optional physical two-computer LAN UI pass of host/join, UDP discovery, clock synchronization, and disconnect feedback.
- Visual QA of the redesigned home screen at the supported window sizes.

## Known Issues

- The built-in Club AI is intentionally lightweight; it is a deeper local search, not a full engine.
- A manual localhost UI pass verified randomized color assignment, move synchronization in both directions, and resignation propagation. Host-authoritative clock synchronization, draw negotiation, and rematch protocol are automated and transport-tested. A physical two-computer discovery/UI pass remains optional; reconnect/state recovery is not yet implemented.
- Some Windows/MSBuild shells expose both `Path` and `PATH`, which can cause Visual Studio builds to fail with `MSB6001` from `CL.exe`. Normalize the environment so only one casing is exported before running `cmake --build`.

## Next Steps

1. Optionally perform a physical two-computer LAN UI pass (the protocol and loopback coverage are automated).

## Architecture Decisions

- Chess core has no UI, engine, or network dependency.
- Move legality is produced by pseudo-legal generation plus make/undo and check filtering.
- The board uses `a1 = 0` through `h8 = 63`.
- SDL2 is used temporarily because it is already installed locally; its rendering API is isolated in `src/ui/SdlApp.cpp` to make an SDL3 migration straightforward.
- LAN games use a direct TCP connection; the peer that hosts is authoritative, while colors are randomly assigned when the guest joins.

## Testing Status

- CTest covers FEN round trips, UCI conversion, starting-position perft depths 1–5, castling, en passant, promotion, make/undo, game-end adjudication (mate, stalemate, fifty-move, repetition, insufficient material, resignation, and draw agreement), monotonic clocks (elapsed time, increment, pause, timeout, and late-move rejection), SAN/PGN, discovery-message validation, LAN message framing, a real Stockfish UCI analysis smoke test, and an end-to-end loopback host/guest session including accepted, rejected, and illegal move requests. The full Debug build and all four CTest targets pass; the NSIS installer has also been smoke-installed and inspected for bundled dependencies and absence of personal data.
