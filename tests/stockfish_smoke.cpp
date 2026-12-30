#include "engine/Stockfish.hpp"
#include "chess/Position.hpp"

#include <chrono>
#include <iostream>
#include <thread>

int main(int argc, char** argv)
{
    if (argc != 2)
        return 1;
    chess::engine::Stockfish stockfish{argv[1]};
    if (!stockfish.start())
    {
        std::cerr << "Could not start Stockfish\n";
        return 1;
    }
    if (!stockfish.analyzeDepth(chess::Position::starting().fen(), 8))
    {
        stockfish.stop();
        return 1;
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{15};
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (auto analysis = stockfish.poll(); analysis && analysis->depth > 0 && !analysis->principalVariation.empty())
        {
            stockfish.stop();
            std::cout << "Stockfish smoke test passed at depth " << analysis->depth << '\n';
            return 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }
    stockfish.stop();
    std::cerr << "Timed out waiting for Stockfish analysis\n";
    return 1;
}
