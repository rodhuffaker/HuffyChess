#pragma once

#include "chess/Position.hpp"

#include <chrono>
#include <filesystem>
#include <map>

namespace chess
{
enum class GameStatus
{
    InProgress,
    Checkmate,
    Stalemate,
    DrawFiftyMove,
    DrawThreefold,
    DrawInsufficientMaterial,
    DrawAgreement,
    WhiteResigned,
    BlackResigned,
    WhiteFlagged,
    BlackFlagged
};
struct TimeControl
{
    std::chrono::milliseconds initial{0};
    std::chrono::milliseconds increment{0};
};
struct ClockState
{
    std::chrono::milliseconds white{0}, black{0};
    bool running{false};
};
struct GameMove
{
    Move move;
    std::string san;
    UndoState undo;
};

class Game
{
public:
    explicit Game(Position initial = Position::starting(), TimeControl control = {});
    [[nodiscard]] const Position& position() const
    {
        return position_;
    }
    [[nodiscard]] GameStatus status() const
    {
        return status_;
    }
    [[nodiscard]] const std::vector<GameMove>& history() const
    {
        return history_;
    }
    [[nodiscard]] Position positionAt(std::size_t ply) const;
    [[nodiscard]] const ClockState& clocks() const
    {
        return clocks_;
    }
    bool submitMove(const Move& move);
    bool undo();
    void resign(Color player);
    void agreeDraw();
    void startClock();
    void pauseClock();
    void tick();
    void applyAuthoritativeClock(ClockState clocks, GameStatus status);
    [[nodiscard]] std::string pgn(const std::map<std::string, std::string>& headers = {}) const;
    bool savePgn(const std::filesystem::path& path, const std::map<std::string, std::string>& headers = {}) const;
    [[nodiscard]] static std::optional<Game> fromPgn(const std::string& text);
    [[nodiscard]] static std::optional<Game> loadPgn(const std::filesystem::path& path);
    void setAutosavePath(std::filesystem::path path)
    {
        autosavePath_ = std::move(path);
    }
    [[nodiscard]] static std::string statusResult(GameStatus status);

private:
    Position position_;
    Position initial_;
    TimeControl control_;
    ClockState clocks_;
    GameStatus status_{GameStatus::InProgress};
    std::vector<GameMove> history_;
    std::map<std::string, int> repetitions_;
    std::chrono::steady_clock::time_point lastTick_{};
    std::filesystem::path autosavePath_{};
    [[nodiscard]] std::string sanFor(const Move& move, const std::vector<Move>& legal) const;
    [[nodiscard]] std::string repetitionKey() const;
    void evaluateStatus();
};
} // namespace chess
