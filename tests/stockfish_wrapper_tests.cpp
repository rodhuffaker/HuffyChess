#include "engine/Stockfish.hpp"

#include <cstdlib>
#include <filesystem>
#include <iostream>

// Unlike stockfish_smoke.cpp (which only builds/runs on Windows against the real
// vendored engine), this test runs on every platform and never launches a real
// engine process. It covers two things a misbehaving or absent engine can do to
// the rest of the app: emit malformed/truncated UCI output, and simply not be
// there (or not be runnable) at all. Both must be handled without a crash or hang.

using chess::engine::Stockfish;

int main()
{
    // --- parseInfoLine must tolerate malformed/truncated/non-"info" lines, since a
    // crashing or buggy engine can write anything (or a partial line) to its stdout.
    if (Stockfish::parseInfoLine("").has_value())
        return EXIT_FAILURE;
    if (Stockfish::parseInfoLine("garbage line with no keyword").has_value())
        return EXIT_FAILURE;
    if (Stockfish::parseInfoLine("bestmove e2e4").has_value())
        return EXIT_FAILURE;
    if (Stockfish::parseInfoLine("info").has_value())
        return EXIT_FAILURE;
    if (Stockfish::parseInfoLine("info depth").has_value()) // truncated mid-write
        return EXIT_FAILURE;
    if (Stockfish::parseInfoLine("info score cp").has_value()) // truncated mid-write
        return EXIT_FAILURE;
    if (!Stockfish::parseInfoLine("info depth 1 pv")) // "pv" with nothing after it
        return EXIT_FAILURE;
    {
        const auto parsed = Stockfish::parseInfoLine("info depth 12 score cp 34 pv e2e4 e7e5");
        if (!parsed || parsed->depth != 12 || !parsed->centipawns || *parsed->centipawns != 34 ||
            parsed->mateIn.has_value() || parsed->principalVariation != "e2e4 e7e5")
            return EXIT_FAILURE;
    }
    {
        const auto parsed = Stockfish::parseInfoLine("info depth 5 score mate 3 pv g1f3");
        if (!parsed || !parsed->mateIn || *parsed->mateIn != 3 || parsed->centipawns.has_value())
            return EXIT_FAILURE;
    }

    // --- locate(): pure path validation, no process involved. ---
    const std::filesystem::path thisFile{__FILE__};
    if (Stockfish::locate({}).has_value())
        return EXIT_FAILURE;
    if (Stockfish::locate("/definitely/does/not/exist/stockfish").has_value())
        return EXIT_FAILURE;
    if (Stockfish::locate(thisFile.parent_path()).has_value()) // a directory, not a regular file
        return EXIT_FAILURE;
    if (!Stockfish::locate(thisFile)) // a real regular file
        return EXIT_FAILURE;

    // --- A missing engine executable: start() must fail cleanly and immediately,
    // and every other call must behave as a safe no-op rather than crash or hang. ---
    {
        Stockfish engine{"/definitely/does/not/exist/stockfish"};
        if (engine.available() || engine.start() || engine.running() || engine.analyze("fen") || engine.analyzeDepth("fen", 5) ||
            engine.poll().has_value())
            return EXIT_FAILURE;
        engine.stop(); // never started; must be a safe no-op
        engine.stop(); // calling stop() twice must also be safe
    }

    // --- A path that exists (so available() is true) but is not a runnable engine
    // at all: this source file. On every platform, attempting to launch it as a
    // process must fail (it is not an executable) rather than hang or crash, which
    // is the closest a crashing/corrupt engine binary gets without a platform-
    // specific test fixture. ---
    {
        Stockfish engine{thisFile};
        if (!engine.available())
            return EXIT_FAILURE;
        if (engine.start() || engine.running())
            return EXIT_FAILURE;
        engine.stop();
    }

    // --- setExecutable() must be safe to call repeatedly, with or without a prior
    // start(), and must never leave the engine reporting itself as running. ---
    {
        Stockfish engine;
        engine.setExecutable("/definitely/does/not/exist/stockfish");
        engine.setExecutable(thisFile);
        engine.setExecutable({});
        if (engine.running())
            return EXIT_FAILURE;
    }

    std::cout << "Stockfish wrapper robustness test passed\n";
    return EXIT_SUCCESS;
}
