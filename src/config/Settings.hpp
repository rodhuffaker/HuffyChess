#pragma once
#include <filesystem>
#include <string>

namespace chess::config
{
struct Settings
{
    std::string playerName{"Player"};
    std::string whitePlayerName{"White"};
    std::string blackPlayerName{"Black"};
    std::string stockfishPath{};
    bool showCoordinates{true};
    bool showLegalHints{true};
    bool animateMoves{true};
    bool soundEnabled{true};
    bool flipBoard{false};
    int boardTheme{6};
    int applicationTheme{0};
    int aiDifficulty{1};
    int displayResolution{0};
    int sidebarRatio{30};
    float boardZoom{1.0f};
    bool fullscreen{true};
};
std::filesystem::path defaultSettingsPath();
std::filesystem::path applicationDataDirectory();
Settings load(const std::filesystem::path& path = defaultSettingsPath());
bool save(const Settings& settings, const std::filesystem::path& path = defaultSettingsPath());
} // namespace chess::config
