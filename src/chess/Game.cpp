#include "chess/Game.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace chess
{
namespace
{
char letter(PieceType t)
{
    return " PNBRQK"[static_cast<int>(t)];
}
} // namespace
Game::Game(Position initial, TimeControl control) : position_(initial), initial_(initial), control_(control)
{
    clocks_.white = clocks_.black = control.initial;
    repetitions_[repetitionKey()] = 1;
    evaluateStatus();
}
Position Game::positionAt(std::size_t ply) const
{
    Position snapshot = initial_;
    const auto count = std::min(ply, history_.size());
    for (std::size_t i = 0; i < count; ++i)
    {
        UndoState undo;
        snapshot.makeMove(history_[i].move, undo);
    }
    return snapshot;
}
std::string Game::repetitionKey() const
{
    auto f = position_.fen();
    int cuts = 0;
    for (size_t i = 0; i < f.size(); ++i)
        if (f[i] == ' ' && ++cuts == 4)
            return f.substr(0, i);
    return f;
}
std::string Game::sanFor(const Move& move, const std::vector<Move>& legal) const
{
    const auto moving = position_.at(move.from);
    bool castle = moving.type == PieceType::King && std::abs(move.to - move.from) == 2;
    std::string san = castle ? (move.to > move.from ? "O-O" : "O-O-O") : "";
    if (!castle)
    {
        bool capture = position_.at(move.to).type != PieceType::None;
        capture = capture || (moving.type == PieceType::Pawn && (move.from & 7) != (move.to & 7) &&
                              position_.at(move.to).type == PieceType::None);
        if (moving.type == PieceType::Pawn)
        {
            if (capture)
                san += static_cast<char>('a' + (move.from & 7));
        }
        else
        {
            san += letter(moving.type);
            bool sameFile = false, sameRank = false, other = false;
            for (auto x : legal)
                if (x.to == move.to && x.from != move.from && position_.at(x.from).type == moving.type)
                {
                    other = true;
                    sameFile |= (x.from & 7) == (move.from & 7);
                    sameRank |= (x.from >> 3) == (move.from >> 3);
                }
            if (other)
            {
                if (!sameFile)
                    san += static_cast<char>('a' + (move.from & 7));
                else if (!sameRank)
                    san += static_cast<char>('1' + (move.from >> 3));
                else
                    san += algebraicFromSquare(move.from);
            }
        }
        if (capture)
            san += 'x';
        san += algebraicFromSquare(move.to);
        if (move.promotion != PieceType::None)
        {
            san += '=';
            san += letter(move.promotion);
        }
    }
    Position next = position_;
    UndoState undo;
    next.makeMove(move, undo);
    if (next.inCheck(next.sideToMove()))
        san += next.legalMoves().empty() ? '#' : '+';
    return san;
}
bool Game::submitMove(const Move& request)
{
    if (status_ != GameStatus::InProgress)
        return false;
    tick();
    if (status_ != GameStatus::InProgress)
        return false;
    auto legal = position_.legalMoves();
    auto it =
        std::find_if(legal.begin(),
                     legal.end(),
                     [&](const Move& m)
                     { return m.from == request.from && m.to == request.to && m.promotion == request.promotion; });
    if (it == legal.end())
        return false;
    const auto mover = position_.sideToMove();
    GameMove played{*it, sanFor(*it, legal), {}};
    position_.makeMove(*it, played.undo);
    history_.push_back(played);
    if (control_.initial.count() > 0)
    {
        auto& clock = mover == Color::White ? clocks_.white : clocks_.black;
        clock += control_.increment;
    }
    repetitions_[repetitionKey()]++;
    lastTick_ = std::chrono::steady_clock::now();
    evaluateStatus();
    if (!autosavePath_.empty())
        savePgn(autosavePath_, {{"Event", "Huffy Chess Autosave"}});
    return true;
}
bool Game::undo()
{
    if (history_.empty() || status_ == GameStatus::WhiteResigned || status_ == GameStatus::BlackResigned)
        return false;
    auto key = repetitionKey();
    if (--repetitions_[key] == 0)
        repetitions_.erase(key);
    position_.undoMove(history_.back().undo);
    history_.pop_back();
    status_ = GameStatus::InProgress;
    if (!autosavePath_.empty())
        savePgn(autosavePath_, {{"Event", "Huffy Chess Autosave"}});
    return true;
}
void Game::resign(Color player)
{
    if (status_ == GameStatus::InProgress)
        status_ = player == Color::White ? GameStatus::WhiteResigned : GameStatus::BlackResigned;
    pauseClock();
    if (!autosavePath_.empty())
        savePgn(autosavePath_, {{"Event", "Huffy Chess Autosave"}});
}
void Game::agreeDraw()
{
    if (status_ == GameStatus::InProgress)
        status_ = GameStatus::DrawAgreement;
    pauseClock();
    if (!autosavePath_.empty())
        savePgn(autosavePath_, {{"Event", "Huffy Chess Autosave"}});
}
void Game::startClock()
{
    if (control_.initial.count() > 0 && status_ == GameStatus::InProgress)
    {
        clocks_.running = true;
        lastTick_ = std::chrono::steady_clock::now();
    }
}
void Game::pauseClock()
{
    clocks_.running = false;
}
void Game::tick()
{
    if (!clocks_.running || status_ != GameStatus::InProgress)
        return;
    auto now = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastTick_);
    lastTick_ = now;
    auto& active = position_.sideToMove() == Color::White ? clocks_.white : clocks_.black;
    if (elapsed >= active)
    {
        active = std::chrono::milliseconds{0};
        status_ = position_.sideToMove() == Color::White ? GameStatus::WhiteFlagged : GameStatus::BlackFlagged;
        pauseClock();
    }
    else
        active -= elapsed;
}
void Game::applyAuthoritativeClock(ClockState clocks, GameStatus status)
{
    clocks_ = clocks;
    status_ = status;
    lastTick_ = std::chrono::steady_clock::now();
}
void Game::evaluateStatus()
{
    auto legal = position_.legalMoves();
    if (legal.empty())
    {
        status_ = position_.inCheck(position_.sideToMove()) ? GameStatus::Checkmate : GameStatus::Stalemate;
        pauseClock();
        return;
    }
    if (position_.halfmoveClock() >= 100)
    {
        status_ = GameStatus::DrawFiftyMove;
        pauseClock();
        return;
    }
    if (repetitions_[repetitionKey()] >= 3)
    {
        status_ = GameStatus::DrawThreefold;
        pauseClock();
        return;
    }
    int bishops = 0;
    int knights = 0;
    int whiteKnights = 0;
    int blackKnights = 0;
    int bishopSquareColor = -1;
    bool bishopsShareColor = true;
    for (int s = 0; s < 64; ++s)
    {
        auto p = position_.at(s);
        if (p.type == PieceType::Pawn || p.type == PieceType::Rook || p.type == PieceType::Queen)
            return;
        if (p.type == PieceType::Bishop)
        {
            ++bishops;
            const int squareColor = ((s & 7) + (s >> 3)) & 1;
            if (bishopSquareColor == -1)
                bishopSquareColor = squareColor;
            else if (bishopSquareColor != squareColor)
                bishopsShareColor = false;
        }
        else if (p.type == PieceType::Knight)
        {
            ++knights;
            if (p.color == Color::White)
                ++whiteKnights;
            else
                ++blackKnights;
        }
    }
    const bool onlySameColorBishops = knights == 0 && bishopsShareColor;
    const bool loneSideHasAtMostTwoKnights = bishops == 0 && knights <= 2 &&
                                             (knights <= 1 || whiteKnights == 0 || blackKnights == 0);
    if (onlySameColorBishops || loneSideHasAtMostTwoKnights)
    {
        status_ = GameStatus::DrawInsufficientMaterial;
        pauseClock();
    }
}
std::string Game::statusResult(GameStatus s)
{
    switch (s)
    {
        case GameStatus::WhiteResigned:
        case GameStatus::WhiteFlagged:
            return "0-1";
        case GameStatus::BlackResigned:
        case GameStatus::BlackFlagged:
            return "1-0";
        case GameStatus::Checkmate:
            return "";
        case GameStatus::InProgress:
            return "*";
        default:
            return "1/2-1/2";
    }
}
bool Game::savePgn(const std::filesystem::path& path, const std::map<std::string, std::string>& headers) const
{
    std::ofstream out(path, std::ios::binary);
    if (!out)
        return false;
    out << pgn(headers);
    return static_cast<bool>(out);
}
std::optional<Game> Game::fromPgn(const std::string& text)
{
    std::istringstream lines(text);
    std::string line, moves, fen;
    while (std::getline(lines, line))
    {
        if (!line.empty() && line.front() == '[')
        {
            auto keyEnd = line.find(' '), firstQuote = line.find('"'), lastQuote = line.rfind('"');
            if (keyEnd != std::string::npos && firstQuote != std::string::npos && lastQuote > firstQuote &&
                line.substr(1, keyEnd - 1) == "FEN")
                fen = line.substr(firstQuote + 1, lastQuote - firstQuote - 1);
            continue;
        }
        moves += line + ' ';
    }
    Position initial = Position::starting();
    if (!fen.empty())
    {
        auto parsed = Position::fromFen(fen);
        if (!parsed)
            return std::nullopt;
        initial = *parsed;
    }
    Game game{initial};
    std::istringstream in(moves);
    std::string token;
    while (in >> token)
    {
        if (token.find('.') != std::string::npos)
        {
            auto cut = token.rfind('.');
            token = token.substr(cut + 1);
            if (token.empty())
                continue;
        }
        while (!token.empty() && (token.back() == '!' || token.back() == '?'))
            token.pop_back();
        if (token.empty() || token == "*" || token == "1-0" || token == "0-1" || token == "1/2-1/2")
            continue;
        bool matched = false;
        for (auto move : game.position_.legalMoves())
        {
            Game trial = game;
            if (trial.submitMove(move) && trial.history_.back().san == token)
            {
                game = std::move(trial);
                matched = true;
                break;
            }
        }
        if (!matched)
            return std::nullopt;
    }
    return game;
}
std::optional<Game> Game::loadPgn(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return std::nullopt;
    std::ostringstream contents;
    contents << in.rdbuf();
    return fromPgn(contents.str());
}
std::string Game::pgn(const std::map<std::string, std::string>& headers) const
{
    std::ostringstream out;
    for (auto& [k, v] : headers)
        out << '[' << k << " \"" << v << "\"]\n";
    std::string result = statusResult(status_);
    if (status_ == GameStatus::Checkmate)
        result = position_.sideToMove() == Color::White ? "0-1" : "1-0";
    out << "[Result \"" << result << "\"]\n\n";
    for (size_t i = 0; i < history_.size(); ++i)
    {
        if (i % 2 == 0)
            out << (i / 2 + 1) << ". ";
        out << history_[i].san << ' ';
    }
    return out << result << '\n', out.str();
}
} // namespace chess
