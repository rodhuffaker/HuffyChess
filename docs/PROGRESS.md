# Progress

## Current Status

**Version 1.0 is effectively met.** Checked directly against DEV_PLAN.md §73's 20-item Definition of Done rather than the milestone list below (milestones are a planning aid; the Definition of Done is the actual bar):

1. Runs/installs on Windows — done (NSIS installer, built and verified both on real Windows builds and via a Linux→Windows cross-build, smoke-tested under Wine).
2. All standard chess rules work — done.
3. Core passes perft — done (depths 1–5, plus special-rule positions).
4. Local play works — done.
5. Stockfish play works — **deliberately not implemented as originally planned.** Stockfish was intentionally repurposed as a post-game review tool rather than a live opponent (see Completed log and Architecture Decisions); this is a conscious design change, not an open gap.
6. AI difficulty works — done, via the built-in Club AI rather than Stockfish strength settings (same intentional substitution as #5).
7. LAN hosting works — done.
8. Automatic LAN discovery works — done.
9. Manual IP connection works — done.
10. Full LAN games work — done (protocol, clocks, draws, rematch, resignation, disconnects all automated and tested).
11. Clocks work — done.
12. Resignation works — done.
13. Draw offers work — done.
14. Promotion works — done.
15. PGN save works — done.
16. Settings persist — done.
17. Disconnects do not crash — done (thorough automated coverage, both directions, both clean and abrupt).
18. Stockfish failure does not crash — done (automated coverage for missing/unrunnable executables and malformed engine output; the live-process crash path is inherently Windows-only and untested here, see Known Issues).
19. UI remains responsive — plausible by design (async engine/network I/O, a visible computer-thinking delay with input protection) but not covered by an automated test.
20. No known critical rule bugs — none known.

Everything remaining in this document (the rest of Milestone 13's Quality Pass, the optional physical two-PC LAN pass) is hardening and polish on top of a complete, shippable 1.0, not a blocker to it.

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
- Published the project to GitHub (`rodhuffaker/HuffyChess`, public), with personal chess.com data, local save state, and build output excluded via `.gitignore`.
- Added native Linux packaging: CPack `DEB` generator (shared-lib dependency auto-detection, `.desktop` entry, icon, `Recommends: stockfish`), and a Linux default-path probe for a system Stockfish binary (`/usr/games/stockfish`, etc.) alongside the existing Windows auto-detect.
- Added a fully reproducible Windows installer build path that runs from Linux: `tools/windows/build-windows-installer.sh` cross-compiles with mingw-w64 against the official SDL2/SDL2_ttf/SDL2_mixer mingw devel packages (statically linking the MinGW runtime so no extra DLLs are needed beyond the three SDL ones), then packages with NSIS (`tools/windows/huffy-chess.nsi`) into a self-contained installer. Verified end-to-end under Wine: silent install lays down the exe/DLLs/assets, a Start Menu shortcut, and an Add/Remove Programs entry; silent uninstall removes all of it. Fixed a real bug found during that verification — the desktop-shortcut confirmation dialog previously hung forever on a silent install. Both the `.deb` and the Windows installer are attached to the `v0.1.0` GitHub release.
- Started Milestone 13 (Quality Pass): a Debug build with `-Wall -Wextra -Wpedantic` on Linux produces zero warnings; all CTest targets (`chess_core_tests`, `lan_session_tests`, `audio_smoke`) pass clean under AddressSanitizer + UndefinedBehaviorSanitizer; a 5-second headless run of the actual SDL/ImGui app under the same sanitizers (dummy video/audio drivers) produced no reports.
- Added malformed/hostile-input LAN tests covering the host's receive loop (previously only the guest side had this): a malformed payload with no newline, an unexpected message type, a frame header declaring a payload past the 64 KiB protocol limit, a frame that declares a body and then drops mid-transfer (TCP partial read), a zero-length frame, and a `parseMessage` type-field length boundary (32 chars accepted, 33 rejected). All assert a clean `Disconnected`/`Error` outcome with no hang or crash.
- Running those new tests under ASan+UBSan caught a real pre-existing bug: `LanDiscovery::browse()`'s select loop re-read the shared socket handle separately for `FD_SET`, `select`, and `FD_ISSET`; a concurrent `stop()` could close and invalidate it mid-iteration, feeding `-1` into `FD_ISSET` (UBSan: "shift exponent -1 is negative"). Fixed by snapshotting the socket once per loop iteration.
- Fixed test-suite flakiness: the LAN test ports (42420s) fell inside this machine's ephemeral port auto-assignment range (`32768`-`60999`), so an unrelated outgoing connection could occasionally steal one and fail a `bind()`. Moved them to the 29420s, below that range.
- Added LAN disconnect tests: a real guest-side `LanSession::close()` mid-game, detected cleanly by the host (the previously-missing direction — prior coverage only closed from the host side); and abrupt no-data disconnects in both directions (process-killed style, distinct from the malformed/unexpected-message disconnects above) via raw scripted peers.
- Added `stockfish_wrapper_tests`, a new cross-platform CTest target (the existing `stockfish_smoke` only builds on Windows against the real vendored engine, so it never ran here and never exercised failure paths). Covers `parseInfoLine` against empty/malformed/truncated UCI output lines, `locate()` path validation, and `start()`/`running()`/`analyze()`/`stop()` safety against a nonexistent executable and against a path that exists but can never actually run as a process — the closest proxy to "the engine crashed or isn't really Stockfish" obtainable without a platform-specific fake-engine fixture.
- Added a repeated new-game stress test mirroring what the UI's `resetGame()` actually does: 300 cycles of constructing a fresh `Game`, reusing one autosave path across all of them, ending each game a different way (moves+undo, resignation, draw agreement, undo-on-empty-history). Confirms every fresh instance starts clean regardless of the previous game's outcome and that the autosave file stays valid, parsable PGN after hundreds of overwrites. Clean under ASan+UBSan — no leaks across the cycles.
- Display/scaling tests: with the user's permission, launched the real app (not the dummy SDL driver) on the actual desktop and screenshotted it at all 5 documented window-size presets (1280x800 through 2560x1440) plus fullscreen, on hardware with a real high-DPI setting (`Xft.dpi=192`, giving `UiScale=2.0`). Found and fixed a real bug: the "Start Huffy Chess" dialog and four other `boardCenter`-anchored dialogs (game result, LAN game, save/load PGN, promotion) had no upper bound on `width * UiScale`, so at the two smallest presets the dialog was wider than the available workspace and spilled off the left edge of the window, rendering unreadable ("rt Huffy Chess" instead of "Start Huffy Chess"). Fixed by clamping each dialog's width to the workspace area left of the sidebar (`layout.splitter.x`), not `layout.board.w` (the square board's own size, which shrinks independently whenever height is the limiting dimension — an initial fix using that bound caused a regression at 1600x900, caught by re-screenshotting all 5 presets after the change and comparing). Re-verified all 5 presets and fullscreen after the fix: no clipping anywhere, and the three largest presets plus fullscreen render identically to before (no regression).
- Known minor, non-blocking cosmetic issue found during the same pass: the WHITE/BLACK player-name column in the right-hand sidebar truncates long labels (e.g. "Player" renders as "Pla‌)") at the two smallest presets under 2x UI scale. Pre-existing, unrelated to the dialog-width bug above, and left as a documented follow-up rather than fixed now.
- Added a "Chessmaster Grandmaster Edition"-inspired visual pass: a wood-panel board theme (now the default), captured-piece trays rendered as thin, semi-transparent strips above and below the board (with a single backdrop behind each side's icon cluster rather than per-icon chips, and a `+N` material-lead indicator for whichever side is ahead), a more visible background grid, and a sidebar "GAME" line showing the current mode (local/computer/LAN) with a one-click "Change" button.
- Reworked window chrome: the window now starts genuinely maximized (native `_NET_WM_STATE_MAXIMIZED_*`, not just sized to match) while keeping the app's own borderless top bar instead of an OS title bar; added a minimize and a maximize/restore button next to Exit; implemented `SDL_SetWindowHitTest` so the window is still drag-resizable from its edges/corners despite having no OS decorations, and made the blank stretches of the top bar drag-move the window the way a native title bar would. Drag-resizing is now floored at 75% of the display's usable size in each dimension, rather than an arbitrary small minimum.
- Changed the default game mode from local 2-player to vs-computer, fixed a crash (`ImGui::EndChild()` not called when `BeginChild()` returns false, hit when a child's height shrinks to near-zero during a real window resize) in three dialogs, and fixed a board-sizing regression where a small/resized window shrank the board disproportionately because frame/tray margins were fixed pixel amounts rather than capped as a share of the available space.
- Optimized the chess core and AI search. Cached each side's king square on `Position` instead of rescanning all 64 squares on every check test (the single costliest operation in move generation, called at every node of search and perft): raw perft throughput measured 9.9M -> 12.5M nodes/sec (+26%). Replaced SimpleAI's move-ordering heuristic, which was calling the full `evaluate()` (material, pawn structure, and piece activity, each its own 64-square scan) for every candidate move at every node just to sort them, with a much cheaper material/placement-only term. Measured on fixed-depth searches (no time cutoff, identical best-move scores before and after): depth 4 0.044s -> 0.017s, depth 5 1.12s -> 0.36s (and 21% fewer nodes visited, i.e. better pruning, not just faster per-node), depth 6 1.77s -> 0.60s.
- Added a synthesized "check" sound (a low percussive thump/click under a bright two-note chime) distinct from the existing synthesized checkmate fanfare, playing whenever a move delivers check without ending the game.

## In Progress

Post-1.0 hardening (none of this blocks the Definition of Done above):

- Milestone 13 Quality Pass is complete: malformed-packet tests, LAN disconnect tests, engine-unavailable/misbehaving-output tests, repeated-new-game tests, and display/scaling tests are all done, per DEV_PLAN.md §73. A true "real engine process crashes mid-search" test remains Windows-only and unwritten, since `Stockfish::start()` has no implementation on non-Windows at all (see Known Issues).
- Optional physical two-computer LAN UI pass of host/join, UDP discovery, clock synchronization, and disconnect feedback.
- Minor cosmetic sidebar player-name truncation at the two smallest window presets under 2x UI scale (see Completed log) is unfixed.

## Known Issues

- The built-in Club AI is intentionally lightweight; it is a deeper local search, not a full engine.
- `Stockfish::start()` is Windows-only: on every other platform it returns `false` unconditionally (no process-launch code path exists yet), so the engine-review feature is silently unavailable on Linux even though the `.deb` package `Recommends: stockfish`. The UI already degrades gracefully (`available()`/`running()` report false, no crash), but a real UCI subprocess has never actually been launched or analyzed on Linux.
- A manual localhost UI pass verified randomized color assignment, move synchronization in both directions, and resignation propagation. Host-authoritative clock synchronization, draw negotiation, and rematch protocol are automated and transport-tested. A physical two-computer discovery/UI pass remains optional; reconnect/state recovery is not yet implemented.
- Some Windows/MSBuild shells expose both `Path` and `PATH`, which can cause Visual Studio builds to fail with `MSB6001` from `CL.exe`. Normalize the environment so only one casing is exported before running `cmake --build`.

## Next Steps

Version 1.0 is met; these are optional post-1.0 hardening/polish items, not blockers:

1. Milestone 13 (Quality Pass) is complete; no further items queued there.
2. Optionally perform a physical two-computer LAN UI pass (the protocol and loopback coverage are automated).
3. Consider whether to revisit Stockfish-as-live-opponent (item 5/6 of the Definition of Done) given it was intentionally dropped in favor of the Club AI + post-game review design — only if that trade-off is later reconsidered.
4. Optionally fix the minor sidebar player-name truncation noted above.

## Architecture Decisions

- Chess core has no UI, engine, or network dependency.
- Move legality is produced by pseudo-legal generation plus make/undo and check filtering.
- The board uses `a1 = 0` through `h8 = 63`.
- SDL2 is used temporarily because it is already installed locally; its rendering API is isolated in `src/ui/SdlApp.cpp` to make an SDL3 migration straightforward.
- LAN games use a direct TCP connection; the peer that hosts is authoritative, while colors are randomly assigned when the guest joins.

## Testing Status

- CTest covers FEN round trips, UCI conversion, starting-position perft depths 1–5, castling, en passant, promotion, make/undo, game-end adjudication (mate, stalemate, fifty-move, repetition, insufficient material, resignation, and draw agreement), monotonic clocks (elapsed time, increment, pause, timeout, and late-move rejection), SAN/PGN, discovery-message validation, LAN message framing, a real Stockfish UCI analysis smoke test, and an end-to-end loopback host/guest session including accepted, rejected, and illegal move requests. The full Debug build and all four CTest targets pass. Both the `.deb` and the NSIS installer have been smoke-installed/uninstalled and inspected for bundled dependencies and absence of personal data. A Linux Debug build is warning-clean under `-Wall -Wextra -Wpedantic`, and all CTest targets plus a headless run of the SDL app pass under AddressSanitizer + UndefinedBehaviorSanitizer with no reports.
