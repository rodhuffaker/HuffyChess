#include "chess/Game.hpp"
#include "chess/Position.hpp"
#include "config/Settings.hpp"
#include "engine/Stockfish.hpp"
#include "network/LanSession.hpp"
#include "players/SimpleAI.hpp"

#include <cstdlib>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>

namespace
{
int failures = 0;
void check(bool value, const char* name)
{
    if (!value)
    {
        ++failures;
        std::cerr << "FAIL: " << name << '\n';
    }
}
chess::Move move(const char* text)
{
    return *chess::Move::fromUci(text);
}
} // namespace
int main()
{
    using namespace chess;
    check(squareFromAlgebraic("a1") == 0 && squareFromAlgebraic("h8") == 63 && algebraicFromSquare(28) == "e4",
          "square conversion");
    auto start = Position::starting();
    check(start.fen() == "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", "starting FEN");
    for (auto [d, n] : {std::pair{1, 20ULL}, {2, 400ULL}, {3, 8902ULL}, {4, 197281ULL}, {5, 4865609ULL}})
    {
        auto p = Position::starting();
        check(p.perft(d) == n, "start perft");
    }
    auto tactical = *Position::fromFen("8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1");
    check(tactical.perft(1) == 14 && tactical.perft(2) == 191 && tactical.perft(3) == 2812 &&
              tactical.perft(4) == 43238,
          "tactical perft");
    auto ep = *Position::fromFen("rnbqkbnr/ppp1pppp/8/3pP3/8/8/PPP2PPP/RNBQKBNR w KQkq d6 0 3");
    bool hasEp = false;
    for (auto m : ep.legalMoves())
        if (m.uci() == "e5d6")
            hasEp = true;
    check(hasEp, "en passant generation");
    auto promo = *Position::fromFen("7k/P7/8/8/8/8/8/7K w - - 0 1");
    int promotions = 0;
    for (auto m : promo.legalMoves())
        if (m.from == squareFromAlgebraic("a7"))
            ++promotions;
    check(promotions == 4, "all promotions");
    auto castle = *Position::fromFen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1");
    bool shortCastle = false, longCastle = false;
    for (auto m : castle.legalMoves())
    {
        shortCastle |= m.uci() == "e1g1";
        longCastle |= m.uci() == "e1c1";
    }
    check(shortCastle && longCastle, "castling generation");
    auto p = Position::starting();
    auto before = p.fen();
    UndoState u;
    check(p.makeMove(move("e2e4"), u), "make move");
    p.undoMove(u);
    check(p.fen() == before, "undo move");
    Game game;
    check(game.submitMove(move("e2e4")) && game.submitMove(move("e7e5")) && game.submitMove(move("g1f3")),
          "game accepts legal moves");
    check(game.history().size() == 3 && game.pgn().find("1. e4 e5 2. Nf3 *") != std::string::npos,
          "SAN and PGN export");
    check(game.undo() && game.history().size() == 2, "game undo");
    auto checkmate = Game{*Position::fromFen("7k/6Q1/6K1/8/8/8/8/8 b - - 0 1")};
    check(checkmate.status() == GameStatus::Checkmate && checkmate.pgn().find("1-0") != std::string::npos,
          "checkmate detection and result");
    auto stalemate = Game{*Position::fromFen("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1")};
    check(stalemate.status() == GameStatus::Stalemate, "stalemate detection");
    auto fiftyMove = Game{*Position::fromFen("7k/8/8/8/8/8/8/K7 w - - 100 1")};
    check(fiftyMove.status() == GameStatus::DrawFiftyMove, "fifty-move draw detection");
    auto knightsOnly = Game{*Position::fromFen("7k/8/8/8/8/8/6NN/7K w - - 0 1")};
    check(knightsOnly.status() == GameStatus::DrawInsufficientMaterial,
          "two knights versus king insufficient material");
    auto sameColorBishops = Game{*Position::fromFen("5b1k/8/8/8/8/8/8/2B4K w - - 0 1")};
    check(sameColorBishops.status() == GameStatus::DrawInsufficientMaterial,
          "same-color bishops insufficient material");
    Game repeated;
    repeated.setAutosavePath({});
    for (auto m : {"g1f3", "g8f6", "f3g1", "f6g8", "g1f3", "g8f6", "f3g1", "f6g8"})
        check(repeated.submitMove(move(m)), "threefold repetition move accepted");
    check(repeated.status() == GameStatus::DrawThreefold, "threefold repetition detection");
    Game resigned;
    resigned.setAutosavePath({});
    resigned.resign(Color::White);
    check(resigned.status() == GameStatus::WhiteResigned && resigned.pgn().find("0-1") != std::string::npos,
          "resignation and result");
    Game agreedDraw;
    agreedDraw.setAutosavePath({});
    agreedDraw.agreeDraw();
    check(agreedDraw.status() == GameStatus::DrawAgreement && agreedDraw.pgn().find("1/2-1/2") != std::string::npos,
          "draw agreement and result");
    Game clocked{Position::starting(), {std::chrono::milliseconds{60}, std::chrono::milliseconds{25}}};
    clocked.setAutosavePath({});
    clocked.startClock();
    std::this_thread::sleep_for(std::chrono::milliseconds{20});
    clocked.tick();
    const auto whiteBeforeMove = clocked.clocks().white;
    check(whiteBeforeMove < std::chrono::milliseconds{60} && whiteBeforeMove > std::chrono::milliseconds{0},
          "monotonic clock consumes elapsed time");
    check(clocked.submitMove(move("e2e4")) && clocked.clocks().white > whiteBeforeMove,
          "clock increment applied after a move");
    const auto pausedWhite = clocked.clocks().white;
    clocked.pauseClock();
    std::this_thread::sleep_for(std::chrono::milliseconds{20});
    clocked.tick();
    check(clocked.clocks().white == pausedWhite, "paused clock does not consume time");
    Game flagged{Position::starting(), {std::chrono::milliseconds{10}, {}}};
    flagged.setAutosavePath({});
    flagged.startClock();
    std::this_thread::sleep_for(std::chrono::milliseconds{25});
    check(!flagged.submitMove(move("e2e4")) && flagged.status() == GameStatus::WhiteFlagged &&
              flagged.clocks().white == std::chrono::milliseconds{0} && !flagged.clocks().running,
          "timeout ends game and rejects late move");
    auto fenPgn = Game::fromPgn("[SetUp \"1\"]\n[FEN \"8/8/8/8/8/8/P3K3/7k w - - 0 1\"]\n\n1. Kf2 *\n");
    check(fenPgn && fenPgn->history().size() == 1 &&
              fenPgn->position().at(squareFromAlgebraic("f2")).type == PieceType::King,
          "PGN FEN import");
    Game timeline;
    timeline.submitMove(move("e2e4"));
    timeline.submitMove(move("e7e5"));
    check(timeline.positionAt(1).fen().find(" b KQkq e3 ") != std::string::npos &&
              timeline.positionAt(2).sideToMove() == Color::White,
          "history position reconstruction");
    auto savePath = std::filesystem::temp_directory_path() / "chesslan_test_game.pgn";
    check(game.savePgn(savePath), "PGN save");
    check(std::filesystem::exists(savePath), "PGN file exists");
    std::filesystem::remove(savePath);
    auto settingsPath = std::filesystem::temp_directory_path() / "chesslan_test_settings.ini";
    config::Settings settings;
    settings.playerName = "Test Player";
    settings.whitePlayerName = "White Test";
    settings.blackPlayerName = "Black Test";
    settings.flipBoard = true;
    settings.aiDifficulty = 2;
    settings.showLegalHints = false;
    settings.animateMoves = false;
    settings.soundEnabled = false;
    settings.displayResolution = 3;
    settings.sidebarRatio = 33;
    settings.fullscreen = false;
    settings.applicationTheme = 4;
    check(config::save(settings, settingsPath) && config::load(settingsPath).playerName == "Test Player" &&
              config::load(settingsPath).whitePlayerName == "White Test" &&
              config::load(settingsPath).blackPlayerName == "Black Test" &&
              config::load(settingsPath).flipBoard && config::load(settingsPath).aiDifficulty == 2 &&
              !config::load(settingsPath).showLegalHints && !config::load(settingsPath).animateMoves &&
              !config::load(settingsPath).soundEnabled && config::load(settingsPath).displayResolution == 3 &&
              config::load(settingsPath).sidebarRatio == 33 && !config::load(settingsPath).fullscreen &&
              config::load(settingsPath).applicationTheme == 4,
          "settings persistence");
    std::filesystem::remove(settingsPath);
    check(!engine::Stockfish{}.available(), "empty Stockfish path rejected");
    auto analysis = engine::Stockfish::parseInfoLine("info depth 18 score cp 37 nodes 12345 pv e2e4 e7e5 g1f3");
    check(analysis && analysis->depth == 18 && analysis->centipawns == 37 &&
              analysis->principalVariation == "e2e4 e7e5 g1f3",
          "Stockfish UCI analysis parsing");
    auto mate = engine::Stockfish::parseInfoLine("info depth 22 score mate -3 pv h7h5");
    check(mate && mate->mateIn == -3 && mate->principalVariation == "h7h5", "Stockfish mate parsing");
    auto tacticalAi = *Position::fromFen("7k/8/8/8/8/1q6/8/KQ6 b - - 0 1");
    auto aiMove = players::SimpleAI{}.chooseMove(tacticalAi);
    auto aiLegal = tacticalAi.legalMoves();
    check(aiMove && std::find(aiLegal.begin(), aiLegal.end(), *aiMove) != aiLegal.end(),
          "simple AI returns legal move");
    auto kings = *Position::fromFen("7k/8/8/8/8/8/1q6/K7 b - - 0 1");
    bool capturesKing = false;
    for (auto candidate : kings.legalMoves())
        capturesKing |= candidate.uci() == "b2a1";
    check(!capturesKing, "legal moves never capture a king");
    std::string type, value;
    check(network::parseMessage(network::frameMessage("move_request", "e2e4"), type, value) && type == "move_request" &&
              value == "e2e4",
          "LAN message framing");
    check(!network::parseMessage("not-a-frame", type, value), "LAN malformed message rejected");

    // Repeated new-game stress: the UI's resetGame() replaces the App's Game with
    // a fresh instance on every New Game / rematch / resign-confirm, reusing one
    // autosave path across all of them. Simulate many such cycles, ending each
    // game a different way, to catch state bleeding between instances or autosave
    // corruption from being overwritten hundreds of times in a row.
    {
        constexpr int cycles = 300;
        const auto autosavePath = std::filesystem::temp_directory_path() / "chesslan_repeated_new_game_test.pgn";
        for (int i = 0; i < cycles; ++i)
        {
            Game cycle;
            cycle.setAutosavePath(autosavePath);
            check(cycle.history().empty() && cycle.status() == GameStatus::InProgress &&
                      cycle.position().fen() == Position::starting().fen(),
                  "repeated new game starts clean regardless of the previous game's outcome");
            switch (i % 4)
            {
            case 0:
                check(cycle.submitMove(move("e2e4")) && cycle.submitMove(move("e7e5")) && cycle.submitMove(move("g1f3")) &&
                          cycle.undo() && cycle.history().size() == 2,
                      "repeated new game plays and undoes moves");
                break;
            case 1:
                cycle.resign(Color::White);
                check(cycle.status() == GameStatus::WhiteResigned, "repeated new game resignation");
                break;
            case 2:
                cycle.agreeDraw();
                check(cycle.status() == GameStatus::DrawAgreement, "repeated new game draw agreement");
                break;
            case 3:
                check(!cycle.undo(), "repeated new game undo with empty history is safe");
                break;
            }
        }
        check(std::filesystem::exists(autosavePath), "autosave file exists after repeated cycles");
        check(Game::loadPgn(autosavePath).has_value(), "autosave file remains valid PGN after repeated overwrites");
        std::filesystem::remove(autosavePath);
    }

    if (failures)
    {
        std::cerr << failures << " test(s) failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "All chess core tests passed\n";
}
