#include "chess/Position.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace chess
{
namespace
{
constexpr bool valid(int s)
{
    return s >= 0 && s < 64;
}
constexpr int fileOf(int s)
{
    return s & 7;
}
constexpr int rankOf(int s)
{
    return s >> 3;
}
constexpr bool sameRankStep(int from, int to, int delta)
{
    return valid(to) && (delta == 1 || delta == -1 ? rankOf(from) == rankOf(to) : true);
}
char pieceChar(Piece p)
{
    if (p.type == PieceType::None)
        return '1';
    char c = " PNBRQK"[static_cast<int>(p.type)];
    return p.color == Color::White ? c : static_cast<char>(std::tolower(c));
}
std::optional<Piece> pieceFromChar(char c)
{
    const Color color = std::isupper(static_cast<unsigned char>(c)) ? Color::White : Color::Black;
    switch (std::tolower(static_cast<unsigned char>(c)))
    {
        case 'p':
            return Piece{PieceType::Pawn, color};
        case 'n':
            return Piece{PieceType::Knight, color};
        case 'b':
            return Piece{PieceType::Bishop, color};
        case 'r':
            return Piece{PieceType::Rook, color};
        case 'q':
            return Piece{PieceType::Queen, color};
        case 'k':
            return Piece{PieceType::King, color};
        default:
            return std::nullopt;
    }
}
} // namespace

int squareFromAlgebraic(const std::string& text)
{
    if (text.size() != 2 || text[0] < 'a' || text[0] > 'h' || text[1] < '1' || text[1] > '8')
        return NoSquare;
    return (text[0] - 'a') + 8 * (text[1] - '1');
}
std::string algebraicFromSquare(int square)
{
    if (!valid(square))
        return "-";
    return {static_cast<char>('a' + fileOf(square)), static_cast<char>('1' + rankOf(square))};
}
std::string Move::uci() const
{
    std::string result = algebraicFromSquare(from) + algebraicFromSquare(to);
    if (promotion != PieceType::None)
        result += static_cast<char>(std::tolower(" PNBRQK"[static_cast<int>(promotion)]));
    return result;
}
std::optional<Move> Move::fromUci(const std::string& text)
{
    if (text.size() != 4 && text.size() != 5)
        return std::nullopt;
    Move m;
    m.from = squareFromAlgebraic(text.substr(0, 2));
    m.to = squareFromAlgebraic(text.substr(2, 2));
    if (!valid(m.from) || !valid(m.to))
        return std::nullopt;
    if (text.size() == 5)
    {
        switch (std::tolower(static_cast<unsigned char>(text[4])))
        {
            case 'q':
                m.promotion = PieceType::Queen;
                break;
            case 'r':
                m.promotion = PieceType::Rook;
                break;
            case 'b':
                m.promotion = PieceType::Bishop;
                break;
            case 'n':
                m.promotion = PieceType::Knight;
                break;
            default:
                return std::nullopt;
        }
    }
    return m;
}

Position Position::starting()
{
    return *fromFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
}
std::optional<Position> Position::fromFen(const std::string& fenText)
{
    std::istringstream in(fenText);
    std::string board, side, castle, ep, half, full;
    if (!(in >> board >> side >> castle >> ep >> half >> full) || (in >> std::ws && !in.eof()))
        return std::nullopt;
    Position p;
    int rank = 7, file = 0;
    for (char c : board)
    {
        if (c == '/')
        {
            if (file != 8 || --rank < 0)
                return std::nullopt;
            file = 0;
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c)))
        {
            file += c - '0';
            if (file > 8)
                return std::nullopt;
            continue;
        }
        auto piece = pieceFromChar(c);
        if (!piece || file >= 8 || rank < 0)
            return std::nullopt;
        const int square = rank * 8 + file++;
        p.board_[square] = *piece;
        if (piece->type == PieceType::King)
            (piece->color == Color::White ? p.whiteKingSquare_ : p.blackKingSquare_) = square;
    }
    if (rank != 0 || file != 8 || (side != "w" && side != "b"))
        return std::nullopt;
    p.sideToMove_ = side == "w" ? Color::White : Color::Black;
    if (castle != "-")
        for (char c : castle)
        {
            std::uint8_t bit = c == 'K'   ? WhiteKingSide
                               : c == 'Q' ? WhiteQueenSide
                               : c == 'k' ? BlackKingSide
                               : c == 'q' ? BlackQueenSide
                                          : 0;
            if (!bit || (p.castlingRights_ & bit))
                return std::nullopt;
            p.castlingRights_ |= bit;
        }
    p.enPassantSquare_ = ep == "-" ? NoSquare : squareFromAlgebraic(ep);
    if (ep != "-" && !valid(p.enPassantSquare_))
        return std::nullopt;
    try
    {
        p.halfmoveClock_ = std::stoi(half);
        p.fullmoveNumber_ = std::stoi(full);
    }
    catch (...)
    {
        return std::nullopt;
    }
    if (p.halfmoveClock_ < 0 || p.fullmoveNumber_ < 1 || p.kingSquare(Color::White) == NoSquare ||
        p.kingSquare(Color::Black) == NoSquare)
        return std::nullopt;
    return p;
}
std::string Position::fen() const
{
    std::string out;
    for (int r = 7; r >= 0; --r)
    {
        int empty = 0;
        for (int f = 0; f < 8; ++f)
        {
            auto p = board_[r * 8 + f];
            if (p.type == PieceType::None)
                ++empty;
            else
            {
                if (empty)
                    out += char('0' + empty), empty = 0;
                out += pieceChar(p);
            }
        }
        if (empty)
            out += char('0' + empty);
        if (r)
            out += '/';
    }
    out += sideToMove_ == Color::White ? " w " : " b ";
    std::string rights;
    if (castlingRights_ & WhiteKingSide)
        rights += 'K';
    if (castlingRights_ & WhiteQueenSide)
        rights += 'Q';
    if (castlingRights_ & BlackKingSide)
        rights += 'k';
    if (castlingRights_ & BlackQueenSide)
        rights += 'q';
    out += rights.empty() ? "-" : rights;
    out += ' ';
    out += enPassantSquare_ == NoSquare ? "-" : algebraicFromSquare(enPassantSquare_);
    return out + " " + std::to_string(halfmoveClock_) + " " + std::to_string(fullmoveNumber_);
}
const Piece& Position::at(int square) const
{
    static const Piece empty{};
    return valid(square) ? board_[square] : empty;
}
int Position::kingSquare(Color color) const
{
    return color == Color::White ? whiteKingSquare_ : blackKingSquare_;
}
void Position::addMove(std::vector<Move>& ms, int from, int to, std::uint8_t flags, PieceType promo) const
{
    if (valid(to))
        ms.push_back({from, to, promo, flags});
}

bool Position::isSquareAttacked(int square, Color by) const
{
    const int f = fileOf(square), r = rankOf(square);
    const int pawnDir = by == Color::White ? -1 : 1;
    for (int df : {-1, 1})
    {
        int s = square + pawnDir * 8 + df;
        if (valid(s) && std::abs(fileOf(s) - f) == 1 && board_[s].color == by && board_[s].type == PieceType::Pawn)
            return true;
    }
    for (auto [df, dr] : {std::pair{-2, -1}, {-2, 1}, {-1, -2}, {-1, 2}, {1, -2}, {1, 2}, {2, -1}, {2, 1}})
    {
        int nf = f + df, nr = r + dr;
        if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8)
        {
            auto p = board_[nr * 8 + nf];
            if (p.color == by && p.type == PieceType::Knight)
                return true;
        }
    }
    for (auto [df, dr] : {std::pair{-1, -1}, {-1, 0}, {-1, 1}, {0, -1}, {0, 1}, {1, -1}, {1, 0}, {1, 1}})
    {
        int nf = f + df, nr = r + dr;
        if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8)
        {
            auto p = board_[nr * 8 + nf];
            if (p.color == by && p.type == PieceType::King)
                return true;
        }
    }
    for (auto [df, dr, diag] : {std::tuple{-1, -1, true},
                                {-1, 1, true},
                                {1, -1, true},
                                {1, 1, true},
                                {-1, 0, false},
                                {1, 0, false},
                                {0, -1, false},
                                {0, 1, false}})
    {
        for (int nf = f + df, nr = r + dr; nf >= 0 && nf < 8 && nr >= 0 && nr < 8; nf += df, nr += dr)
        {
            auto p = board_[nr * 8 + nf];
            if (p.type == PieceType::None)
                continue;
            if (p.color == by &&
                (p.type == PieceType::Queen || (diag ? p.type == PieceType::Bishop : p.type == PieceType::Rook)))
                return true;
            break;
        }
    }
    return false;
}
bool Position::inCheck(Color side) const
{
    int k = kingSquare(side);
    return k == NoSquare || isSquareAttacked(k, opposite(side));
}

std::vector<Move> Position::pseudoLegalMoves() const
{
    std::vector<Move> ms;
    const Color us = sideToMove_;
    for (int from = 0; from < 64; ++from)
    {
        const Piece p = board_[from];
        if (p.type == PieceType::None || p.color != us)
            continue;
        int f = fileOf(from), r = rankOf(from);
        auto target = [&](int to)
        {
            return valid(to) && board_[to].type != PieceType::None && board_[to].type != PieceType::King &&
                   board_[to].color != us;
        };
        auto quiet = [&](int to) { return valid(to) && board_[to].type == PieceType::None; };
        if (p.type == PieceType::Pawn)
        {
            int d = us == Color::White ? 8 : -8, start = us == Color::White ? 1 : 6, last = us == Color::White ? 7 : 0;
            int one = from + d;
            auto pawnMove = [&](int to, std::uint8_t fl)
            {
                if (rankOf(to) == last)
                    for (auto pt : {PieceType::Queen, PieceType::Rook, PieceType::Bishop, PieceType::Knight})
                        addMove(ms, from, to, fl | Promotion, pt);
                else
                    addMove(ms, from, to, fl);
            };
            if (quiet(one))
            {
                pawnMove(one, Quiet);
                if (r == start && quiet(from + 2 * d))
                    addMove(ms, from, from + 2 * d, DoublePawnPush);
            }
            for (int df : {-1, 1})
            {
                int to = from + d + df;
                if (valid(to) && std::abs(fileOf(to) - f) == 1)
                {
                    if (target(to))
                        pawnMove(to, Capture);
                    else if (to == enPassantSquare_)
                        addMove(ms, from, to, EnPassant | Capture);
                }
            }
        }
        else if (p.type == PieceType::Knight)
        {
            for (auto [df, dr] : {std::pair{-2, -1}, {-2, 1}, {-1, -2}, {-1, 2}, {1, -2}, {1, 2}, {2, -1}, {2, 1}})
            {
                int nf = f + df, nr = r + dr;
                if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8)
                {
                    int to = nr * 8 + nf;
                    if (quiet(to) || target(to))
                        addMove(ms, from, to, target(to) ? Capture : Quiet);
                }
            }
        }
        else if (p.type == PieceType::Bishop || p.type == PieceType::Rook || p.type == PieceType::Queen)
        {
            for (auto [df, dr] : {std::pair{-1, -1}, {-1, 0}, {-1, 1}, {0, -1}, {0, 1}, {1, -1}, {1, 0}, {1, 1}})
            {
                bool diag = df && dr;
                if ((p.type == PieceType::Bishop && !diag) || (p.type == PieceType::Rook && diag))
                    continue;
                for (int nf = f + df, nr = r + dr; nf >= 0 && nf < 8 && nr >= 0 && nr < 8; nf += df, nr += dr)
                {
                    int to = nr * 8 + nf;
                    if (quiet(to))
                        addMove(ms, from, to);
                    else
                    {
                        if (target(to))
                            addMove(ms, from, to, Capture);
                        break;
                    }
                }
            }
        }
        else if (p.type == PieceType::King)
        {
            for (auto [df, dr] : {std::pair{-1, -1}, {-1, 0}, {-1, 1}, {0, -1}, {0, 1}, {1, -1}, {1, 0}, {1, 1}})
            {
                int nf = f + df, nr = r + dr;
                if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8)
                {
                    int to = nr * 8 + nf;
                    if (quiet(to) || target(to))
                        addMove(ms, from, to, target(to) ? Capture : Quiet);
                }
            }
            int home = us == Color::White ? 4 : 60;
            if (from == home && !inCheck(us))
            {
                std::uint8_t ks = us == Color::White ? WhiteKingSide : BlackKingSide,
                             qs = us == Color::White ? WhiteQueenSide : BlackQueenSide;
                if ((castlingRights_ & ks) && board_[home + 1].type == PieceType::None &&
                    board_[home + 2].type == PieceType::None && !isSquareAttacked(home + 1, opposite(us)) &&
                    !isSquareAttacked(home + 2, opposite(us)) && board_[home + 3].type == PieceType::Rook &&
                    board_[home + 3].color == us)
                    addMove(ms, home, home + 2, Castle);
                if ((castlingRights_ & qs) && board_[home - 1].type == PieceType::None &&
                    board_[home - 2].type == PieceType::None && board_[home - 3].type == PieceType::None &&
                    !isSquareAttacked(home - 1, opposite(us)) && !isSquareAttacked(home - 2, opposite(us)) &&
                    board_[home - 4].type == PieceType::Rook && board_[home - 4].color == us)
                    addMove(ms, home, home - 2, Castle);
            }
        }
    }
    return ms;
}
bool Position::makeMove(const Move& m, UndoState& u)
{
    if (!valid(m.from) || !valid(m.to) || board_[m.from].type == PieceType::None || board_[m.from].color != sideToMove_)
        return false;
    u = {board_,          sideToMove_,     castlingRights_, enPassantSquare_,
         halfmoveClock_,  fullmoveNumber_, whiteKingSquare_, blackKingSquare_};
    Piece moving = board_[m.from];
    Piece captured = board_[m.to];
    board_[m.to] = moving;
    board_[m.from] = {};
    if (moving.type == PieceType::King)
        (moving.color == Color::White ? whiteKingSquare_ : blackKingSquare_) = m.to;
    if (m.flags & EnPassant)
    {
        int cap = m.to + (moving.color == Color::White ? -8 : 8);
        captured = board_[cap];
        board_[cap] = {};
    }
    if (m.flags & Castle)
    {
        int rookFrom = m.to > m.from ? m.from + 3 : m.from - 4, rookTo = m.to > m.from ? m.from + 1 : m.from - 1;
        board_[rookTo] = board_[rookFrom];
        board_[rookFrom] = {};
    }
    if (m.promotion != PieceType::None)
        board_[m.to].type = m.promotion;
    if (moving.type == PieceType::King)
        castlingRights_ &=
            moving.color == Color::White ? ~(WhiteKingSide | WhiteQueenSide) : ~(BlackKingSide | BlackQueenSide);
    auto clearRook = [&](int s)
    {
        if (s == 0)
            castlingRights_ &= ~WhiteQueenSide;
        if (s == 7)
            castlingRights_ &= ~WhiteKingSide;
        if (s == 56)
            castlingRights_ &= ~BlackQueenSide;
        if (s == 63)
            castlingRights_ &= ~BlackKingSide;
    };
    if (moving.type == PieceType::Rook)
        clearRook(m.from);
    if (captured.type == PieceType::Rook)
        clearRook(m.to);
    enPassantSquare_ = (m.flags & DoublePawnPush) ? m.from + (moving.color == Color::White ? 8 : -8) : NoSquare;
    halfmoveClock_ = (moving.type == PieceType::Pawn || captured.type != PieceType::None) ? 0 : halfmoveClock_ + 1;
    if (sideToMove_ == Color::Black)
        ++fullmoveNumber_;
    sideToMove_ = opposite(sideToMove_);
    return true;
}
void Position::makeNullMove(UndoState& u)
{
    u = {board_,          sideToMove_,     castlingRights_, enPassantSquare_,
         halfmoveClock_,  fullmoveNumber_, whiteKingSquare_, blackKingSquare_};
    enPassantSquare_ = NoSquare;
    ++halfmoveClock_;
    if (sideToMove_ == Color::Black)
        ++fullmoveNumber_;
    sideToMove_ = opposite(sideToMove_);
}
void Position::undoMove(const UndoState& u)
{
    board_ = u.board;
    sideToMove_ = u.sideToMove;
    castlingRights_ = u.castlingRights;
    enPassantSquare_ = u.enPassantSquare;
    halfmoveClock_ = u.halfmoveClock;
    fullmoveNumber_ = u.fullmoveNumber;
    whiteKingSquare_ = u.whiteKingSquare;
    blackKingSquare_ = u.blackKingSquare;
}
std::vector<Move> Position::legalMoves()
{
    std::vector<Move> legal;
    Color us = sideToMove_;
    for (auto m : pseudoLegalMoves())
    {
        UndoState u;
        if (makeMove(m, u))
        {
            if (!inCheck(us))
                legal.push_back(m);
            undoMove(u);
        }
    }
    return legal;
}
std::uint64_t Position::perft(int depth)
{
    if (depth == 0)
        return 1;
    std::uint64_t n = 0;
    for (auto m : legalMoves())
    {
        UndoState u;
        makeMove(m, u);
        n += perft(depth - 1);
        undoMove(u);
    }
    return n;
}
} // namespace chess
