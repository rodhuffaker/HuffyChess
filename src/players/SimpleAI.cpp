#include "players/SimpleAI.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <unordered_map>

namespace chess::players
{
namespace
{
constexpr int MateScore = 900000;
constexpr int SearchInfinity = 1000000;
constexpr int CaptureBias = 10000;
constexpr int PromotionBias = 8000;
constexpr int CheckBias = 500;
constexpr int QuiescenceDepthLimit = 6;
constexpr int NullMoveReduction = 2;
using Clock = std::chrono::steady_clock;

enum class BoundType
{
    Exact,
    Lower,
    Upper
};
struct TranspositionEntry
{
    int depth{};
    int score{};
    Move bestMove{};
    BoundType bound{BoundType::Exact};
};

std::uint64_t splitmix64(std::uint64_t x)
{
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}
std::uint64_t zobristPiece(Piece piece, int square)
{
    const int color = piece.color == Color::White ? 0 : 1;
    const int type = static_cast<int>(piece.type);
    return splitmix64(0x1000ULL + static_cast<std::uint64_t>((color * 7 + type) * 64 + square));
}
std::uint64_t positionKey(const Position& position)
{
    std::uint64_t key = 0;
    for (int square = 0; square < 64; ++square)
    {
        const auto piece = position.at(square);
        if (piece.type != PieceType::None)
            key ^= zobristPiece(piece, square);
    }
    if (position.sideToMove() == Color::Black)
        key ^= splitmix64(0x2000ULL);
    key ^= splitmix64(0x3000ULL + position.castlingRights());
    if (position.enPassantSquare() != NoSquare)
        key ^= splitmix64(0x4000ULL + static_cast<std::uint64_t>(position.enPassantSquare()));
    return key;
}

int value(PieceType type)
{
    switch (type)
    {
        case PieceType::Pawn:
            return 100;
        case PieceType::Knight:
        case PieceType::Bishop:
            return 320;
        case PieceType::Rook:
            return 500;
        case PieceType::Queen:
            return 900;
        case PieceType::King:
            return 20000;
        default:
            return 0;
    }
}
int positional(Piece piece, int square)
{
    int file = square & 7, rank = square >> 3;
    int center = (file >= 2 && file <= 5 && rank >= 2 && rank <= 5) ? 1 : 0;
    int advance = piece.color == Color::White ? rank : 7 - rank;
    switch (piece.type)
    {
        case PieceType::Pawn:
            return advance * 6 + (center ? 10 : 0);
        case PieceType::Knight:
            return center ? 24 : 0;
        case PieceType::Bishop:
            return center ? 12 : 0;
        case PieceType::King:
            return (file == 6 || file == 2) ? 35 : 0;
        default:
            return 0;
    }
}
int fileOf(int square)
{
    return square & 7;
}
int rankOf(int square)
{
    return square >> 3;
}
bool isEndgame(const Position& position)
{
    int queens = 0;
    int rooks = 0;
    int minors = 0;
    for (int square = 0; square < 64; ++square)
    {
        const auto piece = position.at(square);
        switch (piece.type)
        {
            case PieceType::Queen:
                ++queens;
                break;
            case PieceType::Rook:
                ++rooks;
                break;
            case PieceType::Knight:
            case PieceType::Bishop:
                ++minors;
                break;
            default:
                break;
        }
    }
    return queens == 0 || (queens == 2 && rooks <= 1 && minors <= 2);
}
int pawnStructureScore(const Position& position, Color perspective)
{
    int score = 0;
    for (Color color : {Color::White, Color::Black})
    {
        std::array<int, 8> pawnsPerFile{};
        std::vector<int> pawnSquares;
        pawnSquares.reserve(8);
        for (int square = 0; square < 64; ++square)
        {
            const auto piece = position.at(square);
            if (piece.type == PieceType::Pawn && piece.color == color)
            {
                ++pawnsPerFile[fileOf(square)];
                pawnSquares.push_back(square);
            }
        }

        int sideScore = 0;
        for (int file = 0; file < 8; ++file)
        {
            if (pawnsPerFile[file] > 1)
                sideScore -= 14 * (pawnsPerFile[file] - 1);
        }

        for (int square : pawnSquares)
        {
            const int file = fileOf(square);
            const int rank = rankOf(square);
            const bool isolated = (file == 0 || pawnsPerFile[file - 1] == 0) && (file == 7 || pawnsPerFile[file + 1] == 0);
            if (isolated)
                sideScore -= 10;

            bool passed = true;
            for (int other = 0; other < 64 && passed; ++other)
            {
                const auto piece = position.at(other);
                if (piece.type != PieceType::Pawn || piece.color == color)
                    continue;
                if (std::abs(fileOf(other) - file) > 1)
                    continue;
                if ((color == Color::White && rankOf(other) > rank) || (color == Color::Black && rankOf(other) < rank))
                    passed = false;
            }
            if (passed)
            {
                const int advance = color == Color::White ? rank : 7 - rank;
                sideScore += 18 + advance * 10;
            }
        }

        score += color == perspective ? sideScore : -sideScore;
    }
    return score;
}
int pieceActivityScore(const Position& position, Color perspective)
{
    int score = 0;
    int whiteBishops = 0;
    int blackBishops = 0;
    std::array<int, 8> whitePawnFiles{};
    std::array<int, 8> blackPawnFiles{};
    int whiteKingSquare = NoSquare;
    int blackKingSquare = NoSquare;
    const bool endgame = isEndgame(position);

    for (int square = 0; square < 64; ++square)
    {
        const auto piece = position.at(square);
        if (piece.type == PieceType::None)
            continue;
        if (piece.type == PieceType::Pawn)
        {
            if (piece.color == Color::White)
                ++whitePawnFiles[fileOf(square)];
            else
                ++blackPawnFiles[fileOf(square)];
        }
        else if (piece.type == PieceType::Bishop)
        {
            if (piece.color == Color::White)
                ++whiteBishops;
            else
                ++blackBishops;
        }
        else if (piece.type == PieceType::King)
        {
            if (piece.color == Color::White)
                whiteKingSquare = square;
            else
                blackKingSquare = square;
        }
    }

    for (int square = 0; square < 64; ++square)
    {
        const auto piece = position.at(square);
        if (piece.type == PieceType::None)
            continue;

        int sideScore = 0;
        switch (piece.type)
        {
            case PieceType::Knight:
            {
                const int centerDistance = std::abs(fileOf(square) - 3) + std::abs(rankOf(square) - 3);
                sideScore += 14 - centerDistance * 3;
                break;
            }
            case PieceType::Bishop:
            {
                const int centerDistance = std::abs(fileOf(square) - 3) + std::abs(rankOf(square) - 3);
                sideScore += 10 - centerDistance * 2;
                break;
            }
            case PieceType::Rook:
            {
                const int advance = piece.color == Color::White ? rankOf(square) : 7 - rankOf(square);
                sideScore += advance * 2;
                break;
            }
            case PieceType::Queen:
            {
                const int centerDistance = std::abs(fileOf(square) - 3) + std::abs(rankOf(square) - 3);
                sideScore += 6 - centerDistance;
                break;
            }
            default:
                break;
        }

        if (piece.type == PieceType::Rook)
        {
            const int file = fileOf(square);
            const bool ownPawn = piece.color == Color::White ? whitePawnFiles[file] > 0 : blackPawnFiles[file] > 0;
            const bool enemyPawn = piece.color == Color::White ? blackPawnFiles[file] > 0 : whitePawnFiles[file] > 0;
            if (!ownPawn && !enemyPawn)
                sideScore += 18;
            else if (!ownPawn)
                sideScore += 10;
        }

        if (piece.type == PieceType::King && endgame)
        {
            const int distanceFromCenter = std::abs(fileOf(square) - 3) + std::abs(rankOf(square) - 3);
            sideScore += 18 - distanceFromCenter * 3;
        }

        score += piece.color == perspective ? sideScore : -sideScore;
    }

    if (whiteBishops >= 2)
        score += perspective == Color::White ? 30 : -30;
    if (blackBishops >= 2)
        score += perspective == Color::Black ? 30 : -30;

    if (whiteKingSquare != NoSquare && blackKingSquare != NoSquare && endgame)
    {
        const int kingDistance = std::abs(fileOf(whiteKingSquare) - fileOf(blackKingSquare)) +
                                 std::abs(rankOf(whiteKingSquare) - rankOf(blackKingSquare));
        score += perspective == Color::White ? -kingDistance : kingDistance;
    }

    return score;
}
int materialAndPlacement(const Position& position, Color perspective)
{
    int score = 0;
    for (int square = 0; square < 64; ++square)
    {
        auto piece = position.at(square);
        if (piece.type != PieceType::None)
            score += (piece.color == perspective ? 1 : -1) * (value(piece.type) + positional(piece, square));
    }
    return score;
}
int evaluate(const Position& position, Color perspective)
{
    int score = materialAndPlacement(position, perspective);
    score += pawnStructureScore(position, perspective);
    score += pieceActivityScore(position, perspective);
    return score;
}
bool hasSignificantMaterial(const Position& position)
{
    for (int square = 0; square < 64; ++square)
    {
        const auto piece = position.at(square);
        if (piece.type == PieceType::Knight || piece.type == PieceType::Bishop || piece.type == PieceType::Rook ||
            piece.type == PieceType::Queen)
            return true;
    }
    return false;
}
int moveOrderingScore(Position& position, const Move& move, const UndoState& undo, Color perspective,
                      const std::optional<Move>& ttMove)
{
    if (ttMove && move == *ttMove)
        return SearchInfinity;

    int score = 0;
    const auto moved = undo.board[move.from];
    const auto captured =
        (move.flags & EnPassant) ? undo.board[move.to + (moved.color == Color::White ? -8 : 8)] : undo.board[move.to];

    if (captured.type != PieceType::None)
        score += CaptureBias + value(captured.type) - value(moved.type) / 10;
    if (move.promotion != PieceType::None)
        score += PromotionBias + value(move.promotion);
    if (position.inCheck(position.sideToMove()))
        score += CheckBias;
    // A cheap material/placement-only term (no pawn-structure or piece-activity
    // scan) keeps ordering quality close to a full evaluate() without paying for
    // the two expensive O(64) submodules on every candidate move at every node.
    score += materialAndPlacement(position, perspective) / 20;
    return score;
}
std::vector<std::pair<Move, int>> orderedMoves(Position& position, Color perspective,
                                                const std::optional<Move>& ttMove = std::nullopt)
{
    std::vector<std::pair<Move, int>> ordered;
    ordered.reserve(32);
    for (auto move : position.legalMoves())
    {
        UndoState undo;
        position.makeMove(move, undo);
        ordered.emplace_back(move, moveOrderingScore(position, move, undo, perspective, ttMove));
        position.undoMove(undo);
    }
    std::sort(ordered.begin(), ordered.end(), [](const auto& left, const auto& right) { return left.second > right.second; });
    return ordered;
}
std::vector<std::pair<Move, int>> orderedTacticalMoves(Position& position, Color perspective)
{
    std::vector<std::pair<Move, int>> ordered;
    ordered.reserve(16);
    for (auto move : position.legalMoves())
    {
        if (!(move.flags & Capture) && move.promotion == PieceType::None)
            continue;
        UndoState undo;
        position.makeMove(move, undo);
        ordered.emplace_back(move, moveOrderingScore(position, move, undo, perspective, std::nullopt));
        position.undoMove(undo);
    }
    std::sort(ordered.begin(), ordered.end(), [](const auto& left, const auto& right) { return left.second > right.second; });
    return ordered;
}
bool searchExpired(const Clock::time_point deadline)
{
    return Clock::now() >= deadline;
}
int quiescence(Position& position,
               Color perspective,
               int alpha,
               int beta,
               const Clock::time_point deadline,
               bool& aborted,
               int remainingDepth)
{
    if (searchExpired(deadline))
    {
        aborted = true;
        return 0;
    }

    const int standPat = evaluate(position, perspective);
    if (position.sideToMove() == perspective)
    {
        if (standPat >= beta)
            return standPat;
        alpha = std::max(alpha, standPat);
    }
    else
    {
        if (standPat <= alpha)
            return standPat;
        beta = std::min(beta, standPat);
    }

    if (remainingDepth <= 0)
        return standPat;

    auto moves = orderedTacticalMoves(position, perspective);
    if (moves.empty())
        return standPat;

    const bool maximizing = position.sideToMove() == perspective;
    int best = standPat;
    for (const auto& [move, _] : moves)
    {
        UndoState undo;
        position.makeMove(move, undo);
        const int score = quiescence(position, perspective, alpha, beta, deadline, aborted, remainingDepth - 1);
        position.undoMove(undo);
        if (aborted)
            return 0;
        if (maximizing)
        {
            best = std::max(best, score);
            alpha = std::max(alpha, best);
        }
        else
        {
            best = std::min(best, score);
            beta = std::min(beta, best);
        }
        if (beta <= alpha)
            break;
    }
    return best;
}
int alphaBeta(Position& position,
              Color perspective,
              int depth,
              int alpha,
              int beta,
              const Clock::time_point deadline,
              bool& aborted,
              std::unordered_map<std::uint64_t, TranspositionEntry>& table)
{
    if (searchExpired(deadline))
    {
        aborted = true;
        return 0;
    }

    if (depth == 0)
        return quiescence(position, perspective, alpha, beta, deadline, aborted, QuiescenceDepthLimit);

    const int originalAlpha = alpha;
    const int originalBeta = beta;
    const auto key = positionKey(position);
    std::optional<Move> ttMove;
    if (auto found = table.find(key); found != table.end())
    {
        ttMove = found->second.bestMove;
        if (found->second.depth >= depth)
        {
            if (found->second.bound == BoundType::Exact)
                return found->second.score;
            if (found->second.bound == BoundType::Lower)
                alpha = std::max(alpha, found->second.score);
            else
                beta = std::min(beta, found->second.score);
            if (alpha >= beta)
                return found->second.score;
        }
    }

    auto moves = orderedMoves(position, perspective, ttMove);
    if (moves.empty())
        return position.inCheck(position.sideToMove()) ? (position.sideToMove() == perspective ? -MateScore : MateScore) : 0;

    if (depth > NullMoveReduction + 1 && !position.inCheck(position.sideToMove()) && hasSignificantMaterial(position))
    {
        UndoState nullUndo;
        position.makeNullMove(nullUndo);
        const int nullScore =
            alphaBeta(position, perspective, depth - 1 - NullMoveReduction, alpha, beta, deadline, aborted, table);
        position.undoMove(nullUndo);
        if (aborted)
            return 0;
        if (position.sideToMove() == perspective)
        {
            if (nullScore >= beta)
                return nullScore;
        }
        else if (nullScore <= alpha)
            return nullScore;
    }

    bool maximizing = position.sideToMove() == perspective;
    int best = maximizing ? -SearchInfinity : SearchInfinity;
    Move bestMove = moves.front().first;
    for (const auto& [move, _] : moves)
    {
        UndoState undo;
        position.makeMove(move, undo);
        int score = alphaBeta(position, perspective, depth - 1, alpha, beta, deadline, aborted, table);
        position.undoMove(undo);
        if (aborted)
            return 0;
        if (maximizing)
        {
            if (score > best)
            {
                best = score;
                bestMove = move;
            }
            alpha = std::max(alpha, best);
        }
        else
        {
            if (score < best)
            {
                best = score;
                bestMove = move;
            }
            beta = std::min(beta, best);
        }
        if (beta <= alpha)
            break;
    }
    BoundType bound = BoundType::Exact;
    if (best <= originalAlpha)
        bound = BoundType::Upper;
    else if (best >= originalBeta)
        bound = BoundType::Lower;
    table[key] = {depth, best, bestMove, bound};
    return best;
}
int maxDepth(Difficulty difficulty)
{
    switch (difficulty)
    {
        case Difficulty::Beginner:
            return 1;
        case Difficulty::Casual:
            return 3;
        case Difficulty::Club:
            return 5;
    }
    return 1;
}
std::chrono::milliseconds timeBudget(Difficulty difficulty)
{
    switch (difficulty)
    {
        case Difficulty::Beginner:
            return std::chrono::milliseconds{10};
        case Difficulty::Casual:
            return std::chrono::milliseconds{30};
        case Difficulty::Club:
            return std::chrono::milliseconds{75};
    }
    return std::chrono::milliseconds{10};
}
} // namespace
std::optional<Move> SimpleAI::chooseMove(Position position) const
{
    const Color side = position.sideToMove();
    auto legal = orderedMoves(position, side);
    if (legal.empty())
        return std::nullopt;

    if (difficulty_ == Difficulty::Beginner)
        return legal.front().first;

    Move best = legal.front().first;
    const auto deadline = Clock::now() + timeBudget(difficulty_);
    std::unordered_map<std::uint64_t, TranspositionEntry> table;
    table.reserve(4096);
    for (int depth = 1; depth <= maxDepth(difficulty_); ++depth)
    {
        Move iterationBest = best;
        int iterationBestScore = -SearchInfinity;
        bool aborted = false;
        for (const auto& [move, _] : legal)
        {
            UndoState undo;
            position.makeMove(move, undo);
            int score = alphaBeta(position, side, depth - 1, -SearchInfinity, SearchInfinity, deadline, aborted, table);
            position.undoMove(undo);
            if (aborted)
                break;
            if (score > iterationBestScore)
            {
                iterationBestScore = score;
                iterationBest = move;
            }
        }
        if (aborted)
            break;
        best = iterationBest;
        std::stable_sort(legal.begin(), legal.end(), [&](const auto& left, const auto& right)
                         { return left.first == best || (right.first != best && left.second > right.second); });
    }
    return best;
}
} // namespace chess::players
