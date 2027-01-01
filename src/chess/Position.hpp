#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace chess
{

enum class Color : std::uint8_t
{
    White,
    Black
};
constexpr Color opposite(Color color)
{
    return color == Color::White ? Color::Black : Color::White;
}

enum class PieceType : std::uint8_t
{
    None,
    Pawn,
    Knight,
    Bishop,
    Rook,
    Queen,
    King
};
struct Piece
{
    PieceType type{PieceType::None};
    Color color{Color::White};
};

constexpr int NoSquare = -1;
int squareFromAlgebraic(const std::string& text);
std::string algebraicFromSquare(int square);

enum MoveFlag : std::uint8_t
{
    Quiet = 0,
    Capture = 1,
    DoublePawnPush = 2,
    EnPassant = 4,
    Castle = 8,
    Promotion = 16
};
struct Move
{
    int from{NoSquare};
    int to{NoSquare};
    PieceType promotion{PieceType::None};
    std::uint8_t flags{Quiet};
    [[nodiscard]] std::string uci() const;
    static std::optional<Move> fromUci(const std::string& text);
    bool operator==(const Move&) const = default;
};

struct UndoState
{
    std::array<Piece, 64> board{};
    Color sideToMove{Color::White};
    std::uint8_t castlingRights{};
    int enPassantSquare{NoSquare};
    int halfmoveClock{};
    int fullmoveNumber{1};
    int whiteKingSquare{NoSquare};
    int blackKingSquare{NoSquare};
};

class Position
{
public:
    static constexpr std::uint8_t WhiteKingSide = 1, WhiteQueenSide = 2, BlackKingSide = 4, BlackQueenSide = 8;
    static Position starting();
    static std::optional<Position> fromFen(const std::string& fen);
    [[nodiscard]] std::string fen() const;
    [[nodiscard]] const Piece& at(int square) const;
    [[nodiscard]] Color sideToMove() const
    {
        return sideToMove_;
    }
    [[nodiscard]] int halfmoveClock() const
    {
        return halfmoveClock_;
    }
    [[nodiscard]] int fullmoveNumber() const
    {
        return fullmoveNumber_;
    }
    [[nodiscard]] std::uint8_t castlingRights() const
    {
        return castlingRights_;
    }
    [[nodiscard]] int enPassantSquare() const
    {
        return enPassantSquare_;
    }
    [[nodiscard]] std::vector<Move> pseudoLegalMoves() const;
    [[nodiscard]] std::vector<Move> legalMoves();
    [[nodiscard]] bool isSquareAttacked(int square, Color by) const;
    [[nodiscard]] bool inCheck(Color side) const;
    bool makeMove(const Move& move, UndoState& undo);
    void makeNullMove(UndoState& undo);
    void undoMove(const UndoState& undo);
    [[nodiscard]] std::uint64_t perft(int depth);

private:
    std::array<Piece, 64> board_{};
    Color sideToMove_{Color::White};
    std::uint8_t castlingRights_{};
    int enPassantSquare_{NoSquare};
    int halfmoveClock_{};
    int fullmoveNumber_{1};
    int whiteKingSquare_{NoSquare};
    int blackKingSquare_{NoSquare};
    void addMove(std::vector<Move>& moves,
                 int from,
                 int to,
                 std::uint8_t flags = Quiet,
                 PieceType promotion = PieceType::None) const;
    [[nodiscard]] int kingSquare(Color color) const;
};
} // namespace chess
