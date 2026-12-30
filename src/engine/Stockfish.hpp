#pragma once
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace chess::engine
{
struct Analysis
{
    int depth{};
    std::optional<int> centipawns;
    std::optional<int> mateIn;
    std::string principalVariation;
};

// Small UCI process adapter. It deliberately exposes analysis only; game rules remain
// in the chess core and the UI owns the decision to start or stop analysis.
class Stockfish
{
public:
    explicit Stockfish(std::filesystem::path executable = {});
    ~Stockfish();
    Stockfish(const Stockfish&) = delete;
    Stockfish& operator=(const Stockfish&) = delete;
    [[nodiscard]] bool available() const;
    void setExecutable(std::filesystem::path executable);
    [[nodiscard]] const std::filesystem::path& executable() const
    {
        return executable_;
    }
    [[nodiscard]] bool start();
    void stop();
    [[nodiscard]] bool running() const;
    bool analyze(const std::string& fen);
    // A bounded search is used for post-game performance review. It leaves
    // the engine running so successive positions can be reviewed efficiently.
    bool analyzeDepth(const std::string& fen, int depth);
    [[nodiscard]] std::optional<Analysis> poll();
    [[nodiscard]] static std::optional<Analysis> parseInfoLine(const std::string& line);
    [[nodiscard]] static std::optional<std::filesystem::path> locate(const std::filesystem::path& configured);

private:
    struct Impl;
    std::filesystem::path executable_;
    std::unique_ptr<Impl> impl_;
    bool analyzing_{};
};
} // namespace chess::engine
