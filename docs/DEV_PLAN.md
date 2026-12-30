# Chess LAN — Complete Development Plan

## 1. Project Goal

Build a polished native desktop chess application that supports:

1. Player vs Computer using Stockfish.
2. Player vs Player over a local area network.
3. Local two-player play on one computer for testing and optional use.
4. Automatic discovery of available chess games on the LAN.
5. Manual connection by IP address as a fallback.
6. Full standard chess rules.
7. Chess clocks and configurable time controls.
8. PGN import/export.
9. Game history and move navigation.
10. A clean graphical desktop interface suitable for normal end users.

The primary target is Windows, but the codebase should remain reasonably portable to Linux where practical.

The application must not depend on an Internet connection for normal operation.

---

## 2. Core Design Principles

The architecture must keep the chess rules, UI, AI, and networking separate.

Do not tightly couple game logic to SDL events, networking code, or Stockfish.

The chess engine must be capable of running independently in unit tests.

Use a single authoritative `Game`/`GameState` model regardless of player type.

Human, AI, local, and network players should ultimately submit moves through the same game interface.

Networking must transmit moves and game commands rather than attempting to synchronize GUI state.

The host should be authoritative during LAN games.

Avoid premature optimization.

Correct chess rules and deterministic game state are more important than performance during early development.

---

## 3. Recommended Technology Stack

### Language
C++20 or newer.

### Build System
CMake 3.25+.

### GUI / Rendering
SDL3.

Use SDL for window creation, rendering, mouse/keyboard input, audio, and timers. Use SDL_ttf or an equivalent compatible text rendering solution.

Do not use Vulkan unless there is a compelling future requirement.

### Networking
Prefer standalone Asio or Boost.Asio. Standalone Asio is preferable if minimizing dependencies.

- TCP for actual games.
- UDP broadcast or multicast for LAN discovery.
- IPv4 initially.
- Architecture should allow IPv6 later.

### Computer Chess Engine
Stockfish through the standard UCI protocol. Run Stockfish as an external subprocess initially.

### Serialization
Use JSON for network protocol messages and settings. Recommended: `nlohmann/json`.

### Testing
Use Catch2 or GoogleTest. Prefer Catch2 for dependency simplicity.

---

## 4. Repository Structure

```text
ChessLAN/
├── CMakeLists.txt
├── README.md
├── LICENSE
├── DEV_PLAN.md
├── PROGRESS.md
├── cmake/
├── assets/
│   ├── fonts/
│   ├── pieces/
│   ├── sounds/
│   └── themes/
├── config/
├── external/
├── src/
│   ├── app/
│   ├── chess/
│   ├── players/
│   ├── engine/
│   ├── network/
│   ├── ui/
│   ├── graphics/
│   ├── audio/
│   ├── config/
│   └── main.cpp
├── tests/
│   ├── chess/
│   ├── network/
│   ├── engine/
│   └── integration/
└── tools/
```

Keep separation of responsibilities even if the exact layout evolves.

---

## 5. Progress Tracking Requirement

Create and maintain `PROGRESS.md` with:

- Current Status
- Completed
- In Progress
- Known Issues
- Next Steps
- Architecture Decisions
- Testing Status

Codex must update it whenever it implements a milestone, fixes a significant bug, changes architecture, introduces a dependency, discovers an unresolved problem, completes tests, or changes the roadmap.

Do not leave progress information solely in chat output.

---

## 6. Chess Data Model

Use `Color`, `PieceType`, and a small `Piece` structure. Avoid storing excessive mutable state directly on individual pieces; most chess state belongs in `Position`.

## 7. Square Representation

Use an efficient 0–63 square representation, with helpers for algebraic conversion such as `e4`.

## 8. Move Representation

Moves must support normal moves, captures, double pawn pushes, castling, en passant, and all promotion choices. Moves must convert to/from UCI coordinate notation such as `e2e4` and `e7e8q`.

## 9. Position State

`Position` must contain all state needed to reconstruct a position:

- board contents
- side to move
- castling rights
- en passant target
- halfmove clock
- fullmove number
- king locations if useful
- position hash eventually

Never derive critical game state from GUI state.

## 10. FEN Support

Implement complete FEN parsing and generation for all six fields. Add known-position tests.

## 11. Legal Move Generation

Implement pseudo-legal generation and then legal filtering for pawns, knights, bishops, rooks, queens, kings, castling, en passant, and all four promotion types.

Castling must correctly reject positions where rights are absent, pieces are missing/blocked, the king is in check, or the king crosses/lands on an attacked square.

## 12. Attack Detection

Implement a reliable `isSquareAttacked()` function for check detection, castling, king moves, mate detection, and legality checking.

## 13. Move Make/Undo

Implement robust make/undo with an `UndoState` preserving captured piece, castling rights, en passant target, halfmove clock, and all other changed state.

## 14. Game Termination Rules

Implement:

- check/checkmate
- stalemate
- resignation
- draw by agreement
- fifty-move rule
- threefold repetition
- insufficient material
- time expiration

Represent game status explicitly.

## 15. Position Repetition

Implement reliable repetition tracking. Eventually use Zobrist hashing. The repetition key must consider piece placement, side to move, castling rights, and relevant en passant state.

## 16. Perft Testing

Implement `perft(Position&, int depth)` and validate standard positions.

Starting position must produce:

```text
Depth 1 = 20
Depth 2 = 400
Depth 3 = 8902
Depth 4 = 197281
Depth 5 = 4865609
```

Add complex positions covering castling, en passant, promotion, checks, and pins.

Do not call the chess core complete until perft is reliable.

## 17. SAN Notation

Implement Standard Algebraic Notation including captures, castling, promotions, checks, checkmates, and disambiguation.

## 18. PGN Support

Implement PGN export with standard headers and move history. Later implement PGN import.

## 19. Game Object

Create a central `Game` class responsible for:

- current position
- move requests/validation
- clocks
- history
- result detection
- repetition
- draw/resignation handling
- snapshots/notifications

Do not allow arbitrary external mutation of game state.

## 20. Player Abstraction

Implement a common player abstraction for:

- HumanPlayer
- ComputerPlayer
- NetworkPlayer

The chess game should not care where a legal move originates.

---

## 21. Basic UI

Create a clean, scalable SDL application. Initial target: 1280×800, resizable.

Main menu:

- Play vs Computer
- Play Local Game
- Play on Local Network
- Load Game
- Settings
- Exit

## 22. Chessboard UI

Support:

- square aspect ratio
- optional coordinates
- board rotation
- selected-square highlight
- legal destinations
- capture targets
- previous move
- king-in-check highlight
- click-to-move
- drag-and-drop
- illegal-drop rejection/snapback

## 23. Piece Graphics

Use replaceable piece sets loaded through an asset manager by semantic identity.

## 24. Promotion Interface

Show Queen/Rook/Bishop/Knight selection. Never force queen promotion.

## 25. Game HUD

Display player names, colors, clocks, material/captured pieces, current turn, status, and SAN move history.

Controls should include Resign, Offer Draw, Save PGN, and Flip Board. Computer mode may additionally support Undo and Restart.

## 26. Chess Clock

Implement an independent monotonic clock subsystem with presets:

- 1+0
- 3+0
- 3+2
- 5+0
- 5+3
- 10+0
- 10+5
- 15+10
- 30+0
- Unlimited

LAN host is authoritative for clocks.

---

## 27. Stockfish Integration

Create a reusable UCI engine wrapper. Launch Stockfish as a subprocess.

Support `uci`, `isready`, `ucinewgame`, `position`, `go`, `stop`, `quit`, and `setoption`.

Wait for `uciok` and `readyok`; never assume the engine is instantly ready.

## 28. Stockfish Position Updates

Support `position startpos moves ...` and FEN. Parse `bestmove`.

Use clock-aware `go` commands where appropriate.

## 29. AI Difficulty

Expose friendly levels from Beginner through Maximum. Map them to Stockfish `UCI_LimitStrength`, `UCI_Elo`, `Skill Level`, and/or thinking constraints.

## 30. AI Threading

Stockfish communication must never freeze the UI. Use worker-thread/asynchronous I/O and marshal completed moves back to the main thread.

---

## 31. LAN Network Architecture

Use a host-authoritative model.

Host owns:

- position
- move validity
- clocks
- result
- color assignment

Guest sends requests; host validates and broadcasts authoritative results.

## 32. TCP Game Connection

Use a configurable default TCP port such as 42420.

Lifecycle:

1. connect
2. exchange protocol/app versions
3. exchange player identity
4. assign colors
5. transmit settings
6. ready handshake
7. start
8. play
9. game end
10. optional rematch

## 33. Network Protocol

Use length-prefixed JSON for robust framing.

Include protocol version, application version, player name, assigned color, and game configuration.

## 34. Move Messages

Guest sends `move_request`; host validates and sends `move_accepted` with authoritative move/state/clocks or `move_rejected`.

## 35. Additional Network Messages

Support at minimum:

- hello
- welcome
- game_config
- ready
- start_game
- move_request
- move_accepted
- move_rejected
- clock_sync
- draw_offer
- draw_accept
- draw_decline
- resign
- game_over
- ping
- pong
- disconnect
- error
- rematch_request
- rematch_accept

## 36. LAN Discovery

Use UDP broadcast/multicast on a configurable default such as UDP 42421.

Hosts periodically advertise protocol, host/game name, TCP port, and waiting status.

Clients maintain a live discovered-host list and remove stale entries.

## 37. Manual IP Connection

Always provide manual IP/port connection as a fallback with input validation and useful error messages.

## 38. LAN Lobby

Automatically list discovered games with game name, host, IP, status, and Join action. Include Host Game, Refresh, manual connection, and Back.

## 39. Host Game Settings

Allow game name, host color (White/Black/Random), time control, rematch option, and LAN port.

## 40. Network Reliability

Handle:

- client/host disconnect
- malformed packets
- protocol mismatch
- invalid/duplicate/unexpected messages
- TCP partial reads
- connection timeout

Never trust remote move validation.

## 41. Network Synchronization

Host sends complete initial state. Periodically send authoritative clock state. Include FEN/state sync capability for desync recovery.

---

## 42. Settings

Persist JSON settings for player name, board/piece themes, coordinates, legal move hints, sound, default AI level, time control, Stockfish path, and network ports.

## 43. Audio

Add optional sounds for move, capture, castle, check, game start, and game end.

## 44. Logging

Implement Debug/Info/Warning/Error logging. Log startup, Stockfish lifecycle, network events, protocol problems, invalid packets, asset failures, and save errors.

## 45. Error Handling

Show friendly user-facing errors while keeping technical details in logs.

## 46. Windows Firewall

Document TCP/UDP ports and likely firewall requirements. Later packaging may add firewall rules.

## 47. Save Games

Save PGN files and autosave current games, preferably after each move.

## 48. History Navigation

Support first/previous/next/last navigation for completed/offline games without mutating live state.

## 49. Computer Undo

Allow optional undo in computer mode, normally undoing the human+computer move pair. Disable by default for LAN.

## 50. Rematch

Support rematch after game end, including network request/accept and configurable color behavior.

## 51. Version Information

Centralize application and network protocol versions. Protocol compatibility must not depend solely on app version.

## 52. Dependency Management

Prefer CMake FetchContent where appropriate. Keep dependencies limited to necessities such as SDL3, SDL_ttf, Asio, nlohmann/json, and Catch2.

Document Stockfish licensing/distribution decisions.

---

## 53. Testing Strategy

Unit-test:

- square conversion
- FEN
- movement
- promotion
- castling
- en passant
- check/pins
- mate/stalemate
- repetition
- 50-move rule
- insufficient material
- SAN
- PGN
- clocks
- protocol serialization

Perft tests are mandatory.

Integration-test host/client behavior, legal and illegal network moves, disconnects, Stockfish startup, and bestmove parsing.

## 54. Developer Features

Developer builds should provide helpers for loading/copying FEN, copying PGN, legal-move display, attacked-square display, network packet logs, and Stockfish console/logging.

## 55. Performance

Normal legal move generation should feel instantaneous. UI should remain near 60 FPS while Stockfish thinks or network activity occurs.

No blocking socket/process reads on the UI thread.

## 56. Threading Model

Main thread owns SDL, UI, rendering, and Game mutation.

Workers handle Stockfish, network I/O, and LAN discovery.

Use synchronized queues/events to return work to the main thread.

## 57. Security

Treat LAN input as untrusted. Validate message sizes, JSON structure, message types, strings, moves, and protocol versions.

Set a maximum message size such as 64 KB.

Never deserialize arbitrary native objects or execute peer-provided commands.

## 58. UI State Architecture

Use explicit screens/states such as:

- MainMenu
- ComputerSetup
- LocalSetup
- LanLobby
- HostingLobby
- Connecting
- Game
- Settings
- GameOver

Avoid a giant web of mode booleans.

---

# MILESTONES

## 59. Milestone 0 — Repository Bootstrap

Deliver repository structure, CMake, README, DEV_PLAN.md, PROGRESS.md, SDL window, clean shutdown, logging, and dependency setup.

Acceptance: fresh clone configures, builds, runs, and opens the window cleanly.

## 60. Milestone 1 — Chess Core

Implement board, pieces, squares, moves, FEN, move generation, attack/check detection, legal filtering, make/undo, castling, en passant, promotion, and tests.

Acceptance: starting-position perft passes depths 1–5 and core has no SDL/network/Stockfish dependency.

## 61. Milestone 2 — Complete Game Rules

Implement Game, history, mate/stalemate, repetition, fifty-move, insufficient material, resignation, draws, SAN, and PGN export.

Acceptance: complete games work through a test harness.

## 62. Milestone 3 — Interactive Local Chessboard

Implement board graphics, pieces, selection, drag/drop, highlighting, promotion UI, move history, and check indication.

Acceptance: two people can complete a legal game on one computer.

Do not proceed to Stockfish/LAN before this milestone works.

## 63. Milestone 4 — Chess Clocks

Implement presets, increments, timeout, and HUD.

Acceptance: clocks remain accurate independent of frame rate.

## 64. Milestone 5 — Stockfish

Implement process launch, UCI handshake, parsing, position sync, bestmove, asynchronous operation, and error recovery.

Acceptance: complete computer game with responsive UI.

## 65. Milestone 6 — AI Difficulty

Implement color selection, random color, difficulty, AI time allocation, restart, undo, and Stockfish path settings.

## 66. Milestone 7 — Basic LAN Multiplayer

Implement TCP host/client, protocol, handshake, colors, configuration, move validation/sync, resign, game-over, and disconnect handling.

Acceptance: two PCs can complete a game using manual IP entry.

## 67. Milestone 8 — LAN Discovery

Implement UDP announcements/listening, host list, stale cleanup, and Join.

Acceptance: a hosted game automatically appears on another LAN PC.

## 68. Milestone 9 — Network Clocks and Draws

Implement authoritative clocks, clock sync, draw offers, timeout, and rematch.

## 69. Milestone 10 — Save/Load and PGN

Implement PGN save/load, game viewer, move navigation, and autosave.

## 70. Milestone 11 — Settings and Polish

Implement persistent player name, themes, sounds, coordinates, legal move hints, defaults, and network settings.

## 71. Milestone 12 — Packaging

Produce a Windows release including executable, runtime dependencies, assets, engine/distribution instructions, licenses, and preferably an installer (WiX, Inno Setup, or NSIS).

Acceptance: runs on a clean Windows machine without Visual Studio.

## 72. Milestone 13 — Quality Pass

Perform static analysis, warning cleanup, sanitizer/memory testing where practical, malformed-packet tests, engine crash tests, disconnect tests, repeated-new-game tests, and display/scaling tests.

Use MSVC `/W4`; do not blindly use `/WX` until third-party warnings are isolated.

---

## 73. Definition of Done — Version 1.0

Version 1.0 requires:

1. Runs/installs on Windows.
2. All standard chess rules work.
3. Core passes perft.
4. Local play works.
5. Stockfish play works.
6. AI difficulty works.
7. LAN hosting works.
8. Automatic LAN discovery works.
9. Manual IP connection works.
10. Full LAN games work.
11. Clocks work.
12. Resignation works.
13. Draw offers work.
14. Promotion works.
15. PGN save works.
16. Settings persist.
17. Disconnects do not crash.
18. Stockfish failure does not crash.
19. UI remains responsive.
20. No known critical rule bugs.

## 74. Deferred Until After 1.0

Do not let these delay the core product:

- Internet matchmaking
- central accounts
- ranked Elo
- cloud saves
- friends
- online chat
- spectators
- tournaments
- voice chat
- puzzles
- opening database
- analysis graphs
- multiple engines
- Chess960/variants
- mobile/web versions
- anti-cheat

## 75. Recommended Post-1.0 Features

Consider analysis mode, evaluation bar, opening recognition/database, puzzles, spectator mode, Chess960, and eventually Internet play.

---

## 76. Coding Standards

Use RAII, smart pointers, const correctness, `enum class`, `std::chrono`, `std::filesystem`, `std::optional`, and `std::variant` where appropriate.

Avoid raw owning pointers, global mutable state, unnecessary singletons, manual memory management, and platform-specific APIs in the chess core.

Prefer clear maintainable code over clever metaprogramming.

## 77. Documentation

Maintain README.md, DEV_PLAN.md, and PROGRESS.md.

README must cover project purpose, features, build instructions, dependencies, running, Stockfish setup, LAN ports, and controls.

## 78. Codex Working Rules

Codex must:

1. Inspect the repository before modifying it.
2. Read DEV_PLAN.md.
3. Read PROGRESS.md.
4. Build before major changes when possible.
5. Preserve working functionality.
6. Implement one coherent milestone/subsystem at a time.
7. Add/update tests with core changes.
8. Build after implementation.
9. Run relevant tests.
10. Fix introduced warnings when reasonable.
11. Update PROGRESS.md.
12. Document unresolved problems.
13. Never claim something works unless actually built/tested, or explicitly state the limitation.
14. Do not replace working architecture merely because another design is fashionable.
15. Prefer completing existing systems before introducing parallel replacements.

## 79. Codex First Assignment

Begin with Milestones 0 and 1:

1. Inspect repository.
2. Establish structure.
3. Set up CMake.
4. Set up tests.
5. Create logging.
6. Ensure basic application builds.
7. Implement chess core.
8. Implement FEN.
9. Implement move generation.
10. Implement attack detection.
11. Implement legal move generation.
12. Implement make/undo.
13. Implement castling.
14. Implement en passant.
15. Implement promotions.
16. Implement perft.
17. Add comprehensive tests.
18. Validate starting-position perft through depth 5.
19. Add several complex standard perft positions.
20. Update PROGRESS.md.

Do not begin Stockfish, graphical chessboard work, or networking until the core passes required tests.

## 80. First Development Target

```text
ChessLAN builds successfully.

All chess-core unit tests pass.

Starting-position perft:
Depth 1: 20
Depth 2: 400
Depth 3: 8902
Depth 4: 197281
Depth 5: 4865609

The chess core has no dependency on SDL, networking, or Stockfish.
```

Once achieved, proceed to the interactive local chessboard.

## 81. Overall Product Vision

The finished application should feel like a real desktop chess program rather than a programming demonstration.

A normal user should be able to launch the game and choose:

```text
Play Computer
Play Local
Play LAN
Load Game
Settings
```

Computer play should require only choosing color, difficulty, and time control.

LAN play should automatically discover nearby hosted games and allow one-click joining, while retaining manual IP entry as a fallback.

Users should not need to understand networking, Stockfish, ports, FEN, UCI, or chess-engine internals.

The architecture should nevertheless remain clean enough to evolve into a substantially more advanced chess platform.
