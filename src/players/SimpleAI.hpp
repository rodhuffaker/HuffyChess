#pragma once
#include "chess/Position.hpp"

#include <optional>

namespace chess::players
{
enum class Difficulty
{
    Beginner,
    Casual,
    Club
};
class SimpleAI
{
public:
    explicit SimpleAI(Difficulty difficulty = Difficulty::Casual) : difficulty_(difficulty) {}
    void setDifficulty(Difficulty difficulty)
    {
        difficulty_ = difficulty;
    }
    [[nodiscard]] Difficulty difficulty() const
    {
        return difficulty_;
    }
    [[nodiscard]] std::optional<Move> chooseMove(Position position) const;

private:
    Difficulty difficulty_;
};
} // namespace chess::players
