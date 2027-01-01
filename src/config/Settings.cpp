#include "config/Settings.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>

namespace chess::config
{
std::filesystem::path applicationDataDirectory()
{
#ifdef _WIN32
    if (const char* localAppData = std::getenv("LOCALAPPDATA"); localAppData && *localAppData)
    {
        const std::filesystem::path directory = std::filesystem::path{localAppData} / "Huffy Chess";
        std::error_code error;
        std::filesystem::create_directories(directory, error);
        return directory;
    }
#endif
    return std::filesystem::current_path();
}
std::filesystem::path defaultSettingsPath()
{
    return applicationDataDirectory() / "settings.ini";
}
Settings load(const std::filesystem::path& path)
{
    Settings s;
    bool hasWhitePlayerName = false;
    bool hasBlackPlayerName = false;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line))
    {
        auto cut = line.find('=');
        if (cut == std::string::npos)
            continue;
        auto key = line.substr(0, cut), value = line.substr(cut + 1);
        if (key == "player_name")
            s.playerName = value;
        else if (key == "white_player_name")
        {
            s.whitePlayerName = value;
            hasWhitePlayerName = true;
        }
        else if (key == "black_player_name")
        {
            s.blackPlayerName = value;
            hasBlackPlayerName = true;
        }
        else if (key == "stockfish_path")
            s.stockfishPath = value;
        else if (key == "coordinates")
            s.showCoordinates = value == "1";
        else if (key == "legal_hints")
            s.showLegalHints = value == "1";
        else if (key == "animate_moves")
            s.animateMoves = value == "1";
        else if (key == "sound")
            s.soundEnabled = value == "1";
        else if (key == "flip_board")
            s.flipBoard = value == "1";
        else if (key == "board_theme")
            try
            {
                s.boardTheme = std::clamp(std::stoi(value), 0, 6);
            }
            catch (...)
            {
            }
        else if (key == "application_theme")
            try
            {
                s.applicationTheme = std::clamp(std::stoi(value), 0, 4);
            }
            catch (...)
            {
            }
        else if (key == "ai_difficulty")
            try
            {
                s.aiDifficulty = std::clamp(std::stoi(value), 0, 2);
            }
            catch (...)
            {
            }
        else if (key == "display_resolution")
            try
            {
                s.displayResolution = std::clamp(std::stoi(value), 0, 4);
            }
            catch (...)
            {
            }
        else if (key == "sidebar_ratio")
            try
            {
                s.sidebarRatio = std::clamp(std::stoi(value), 20, 45);
            }
            catch (...)
            {
            }
        else if (key == "board_zoom")
            try
            {
                s.boardZoom = std::clamp(std::stof(value), 0.5f, 1.0f);
            }
            catch (...)
            {
            }
        else if (key == "fullscreen")
            s.fullscreen = value == "1";
    }
    // Preserve the existing single-player identity when migrating older settings.
    if (!hasWhitePlayerName)
        s.whitePlayerName = s.playerName;
    if (!hasBlackPlayerName)
        s.blackPlayerName = s.playerName;
    return s;
}
bool save(const Settings& s, const std::filesystem::path& path)
{
    std::ofstream out(path);
    if (!out)
        return false;
    out << "player_name=" << s.playerName << "\nwhite_player_name=" << s.whitePlayerName
        << "\nblack_player_name=" << s.blackPlayerName << "\nstockfish_path=" << s.stockfishPath
        << "\ncoordinates=" << (s.showCoordinates ? 1 : 0) << "\nlegal_hints=" << (s.showLegalHints ? 1 : 0)
        << "\nanimate_moves=" << (s.animateMoves ? 1 : 0) << "\nsound=" << (s.soundEnabled ? 1 : 0)
        << "\nflip_board=" << (s.flipBoard ? 1 : 0) << "\nboard_theme=" << s.boardTheme
        << "\napplication_theme=" << s.applicationTheme
        << "\nai_difficulty=" << s.aiDifficulty << "\ndisplay_resolution=" << s.displayResolution
        << "\nsidebar_ratio=" << s.sidebarRatio << "\nboard_zoom=" << s.boardZoom
        << "\nfullscreen=" << (s.fullscreen ? 1 : 0) << '\n';
    return static_cast<bool>(out);
}
} // namespace chess::config
