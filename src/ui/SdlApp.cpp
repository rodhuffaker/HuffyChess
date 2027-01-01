#include "ui/SdlApp.hpp"

#include "chess/Game.hpp"
#include "config/Settings.hpp"
#include "engine/Stockfish.hpp"
#include "network/LanDiscovery.hpp"
#include "network/LanSession.hpp"
#include "players/SimpleAI.hpp"
#include "ui/PieceAssets.hpp"
#include "ui/DesktopUi.hpp"
#include "ui/Widgets.hpp"

#include <SDL.h>
#include <SDL_mixer.h>
#include <SDL_ttf.h>
#ifdef CHESSLAN_WITH_X11
#include <X11/Xlib.h>
#undef None
#endif
#ifdef _WIN32
#define NOMINMAX
#include <wincodec.h>
#endif
#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_impl_sdl2.h>
#include <imgui_impl_sdlrenderer2.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <memory>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
using namespace chess;
ImFont* MonoUiFont{};
float UiScale = 1.0f;
constexpr int DefaultWindowWidth = 1280, DefaultWindowHeight = 800;
struct DisplayResolution
{
    int width;
    int height;
    const char* label;
};
constexpr std::array<DisplayResolution, 5> DisplayResolutions{{{1280, 800, "1280 x 800"},
                                                                 {1366, 768, "1366 x 768"},
                                                                 {1600, 900, "1600 x 900"},
                                                                 {1920, 1080, "1920 x 1080"},
                                                                 {2560, 1440, "2560 x 1440"}}};

enum class PanelAction
{
    Computer,
    Hint,
    Theme,
    Undo,
    Restart,
    Flip,
    More,
    Save,
    Load,
    Time,
    Resign,
    Draw,
    Replay,
    Settings,
    First,
    Previous,
    Next,
    Last
};
enum class ConfirmAction
{
    None,
    NewGame,
    Resign,
    Draw
};
struct PanelButton
{
    PanelAction action;
    ui::Button button;
};
struct Animation
{
    std::size_t historySize{};
    Move move{};
    Uint32 started{};
};

struct FlipAnimation
{
    bool active{};
    Uint32 started{};
};
constexpr Uint32 FlipAnimationDuration = 320;

float desktopUiScale()
{
#ifdef CHESSLAN_WITH_X11
    if (Display* display = XOpenDisplay(nullptr))
    {
        const char* resourceText = XResourceManagerString(display);
        if (resourceText)
        {
            const std::string_view resources{resourceText};
            const auto setting = resources.find("Xft.dpi:");
            if (setting != std::string_view::npos)
            {
                const char* value = resourceText + setting + std::string_view{"Xft.dpi:"}.size();
                char* end{};
                const double dpi = std::strtod(value, &end);
                if (end != value && dpi > 0.0)
                {
                    XCloseDisplay(display);
                    return static_cast<float>(std::clamp(dpi / 96.0, 1.0, 3.0));
                }
            }
        }
        XCloseDisplay(display);
    }
#endif
    return 1.0f;
}
enum class PerformanceStage
{
    BestMove,
    PlayedMove
};
struct PerformanceReview
{
    bool active{};
    bool complete{};
    std::size_t ply{};
    PerformanceStage stage{PerformanceStage::BestMove};
    std::optional<engine::Analysis> bestMove;
    int whiteLoss{};
    int blackLoss{};
    int whiteMoves{};
    int blackMoves{};
};
struct App
{
    Game game;
    config::Settings settings{config::load()};
    SDL_Window* window{};
    SDL_Renderer* renderer{};
    TTF_Font* font{};
    Mix_Chunk* moveSound{};
    Mix_Chunk* captureSound{};
    Mix_Chunk* checkSound{};
    Mix_Chunk* checkmateSound{};
    Mix_Chunk* menuSelectSound{};
    std::vector<Sint16> checkSamples;
    std::vector<Sint16> checkmateSamples;
    std::vector<Sint16> menuSelectSamples;
    ImGuiID lastHoveredItem{};
    Uint32 lastHoverSoundAt{};
    std::unique_ptr<ui::PieceAssets> assets;
    SDL_Texture* splashTexture{};
    int splashWidth{};
    int splashHeight{};
    players::SimpleAI ai;
    engine::Stockfish stockfish;
    int timePreset{};
    int computerSide{2}; // default to playing the computer (human as White)
    int newGameMode{1}; // 0 local, 1 computer, 2 LAN
    bool randomComputerColor{true};
    bool mainMenu{false};
    bool hasRecovery{};
    bool setupMenu{};
    bool lanMenu{};
    bool helpMenu{};
    bool themeMenu{};
    bool settingsMenu{};
    bool openBoardSettings{};
    bool moreMenu{};
    bool pgnLibrary{};
    bool savePgnDialog{};
    bool editingPlayerName{};
    bool editingLanAddress{};
    bool draggingSplitter{};
    bool replayMode{};
    bool running{true};
    bool flipped{settings.flipBoard};
    int selected{NoSquare};
    std::size_t replayPly{};
    std::array<bool, 64> markedSquares{};
    std::vector<std::filesystem::path> pgnFiles;
    std::vector<Move> legal;
    std::optional<Move> promotion;
    std::optional<Move> hint;
    std::optional<engine::Analysis> engineAnalysis;
    bool analysisEnabled{};
    bool engineSectionOpen{};
    std::string analyzedFen;
    PerformanceReview performanceReview{};
    std::optional<std::chrono::steady_clock::time_point> aiMoveDue;
    std::unique_ptr<network::LanSession> lan;
    std::unique_ptr<network::LanDiscovery> discovery;
    int lanSide{-1};
    std::string lanWhitePlayerName;
    std::string lanBlackPlayerName;
    Uint32 lastClockSync{};
    bool hostPlaysWhite{true};
    bool pendingNetworkDrawOffer{};
    ConfirmAction confirmAction{ConfirmAction::None};
    std::string lanAddress{"127.0.0.1"};
    std::string pgnSaveName{"local_game.pgn"};
    std::string toast;
    Uint32 toastUntil{};
    Animation animation{};
    FlipAnimation flipAnimation{};
    SDL_Texture* flipTexture{};
    int flipTextureW{};
    int flipTextureH{};
};

ui::WorkspaceLayout workspace(const App& a)
{
    int width = DefaultWindowWidth;
    int height = DefaultWindowHeight;
    if (a.window)
        SDL_GetWindowSize(a.window, &width, &height);
    auto layout = ui::workspaceLayout(width, height, a.settings.sidebarRatio, UiScale);
    if (a.settings.boardZoom < 1.0f)
    {
        int zoomed = static_cast<int>(layout.board.w * a.settings.boardZoom);
        zoomed = std::max(160, zoomed - zoomed % 8);
        const int cx = layout.board.x + layout.board.w / 2;
        const int cy = layout.board.y + layout.board.h / 2;
        layout.board = {cx - zoomed / 2, cy - zoomed / 2, zoomed, zoomed};
    }
    return layout;
}

SDL_Color rgb(Uint8 r, Uint8 g, Uint8 b)
{
    return {r, g, b, 255};
}

std::string clockSyncText(const Game& game)
{
    const auto& clocks = game.clocks();
    return std::to_string(clocks.white.count()) + "," + std::to_string(clocks.black.count()) + "," +
           std::to_string(clocks.running ? 1 : 0) + "," + std::to_string(static_cast<int>(game.status()));
}

bool applyClockSync(Game& game, const std::string& text)
{
    std::istringstream input{text};
    long long white{};
    long long black{};
    int running{};
    int status{};
    char separator{};
    if (!(input >> white >> separator) || separator != ',' || !(input >> black >> separator) || separator != ',' ||
        !(input >> running >> separator) || separator != ',' || !(input >> status) || status < 0 ||
        status > static_cast<int>(GameStatus::BlackFlagged))
    {
        return false;
    }
    game.applyAuthoritativeClock({std::chrono::milliseconds{white}, std::chrono::milliseconds{black}, running != 0},
                                 static_cast<GameStatus>(status));
    return true;
}
TimeControl timeControl(int preset)
{
    switch (preset)
    {
        case 1:
            return {std::chrono::minutes{1}, {}};
        case 2:
            return {std::chrono::minutes{3}, {}};
        case 3:
            return {std::chrono::minutes{3}, std::chrono::seconds{2}};
        case 4:
            return {std::chrono::minutes{5}, {}};
        case 5:
            return {std::chrono::minutes{5}, std::chrono::seconds{3}};
        case 6:
            return {std::chrono::minutes{10}, {}};
        case 7:
            return {std::chrono::minutes{10}, std::chrono::seconds{5}};
        case 8:
            return {std::chrono::minutes{15}, std::chrono::seconds{10}};
        case 9:
            return {std::chrono::minutes{30}, {}};
        default:
            return {};
    }
}
std::string timeControlName(int preset)
{
    static const char* names[] = {"Time: Unlimited",
                                  "Time: 1 + 0",
                                  "Time: 3 + 0",
                                  "Time: 3 + 2",
                                  "Time: 5 + 0",
                                  "Time: 5 + 3",
                                  "Time: 10 + 0",
                                  "Time: 10 + 5",
                                  "Time: 15 + 10",
                                  "Time: 30 + 0"};
    return names[preset % 10];
}
std::filesystem::path autosaveFileName()
{
    const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    static constexpr std::array months{"January", "February", "March", "April", "May", "June", "July",
                                       "August", "September", "October", "November", "December"};
    const int day = local.tm_mday;
    const char* suffix = day % 100 >= 11 && day % 100 <= 13 ? "th"
                         : day % 10 == 1                  ? "st"
                         : day % 10 == 2                  ? "nd"
                         : day % 10 == 3                  ? "rd"
                                                           : "th";
    return config::applicationDataDirectory() /
           ("AutoSave-" + std::string(months[local.tm_mon]) + "-" + std::to_string(day) + suffix + "-" +
            std::to_string(local.tm_year + 1900) + ".pgn");
}
std::optional<std::filesystem::path> mostRecentAutosave()
{
    std::optional<std::filesystem::path> newest;
    std::filesystem::file_time_type newestTime{};
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(config::applicationDataDirectory(), error))
    {
        if (error || !entry.is_regular_file(error))
            continue;
        const auto name = entry.path().filename().string();
        if (entry.path().extension() != ".pgn" || name.rfind("AutoSave-", 0) != 0)
            continue;
        const auto modified = entry.last_write_time(error);
        if (!error && (!newest || modified > newestTime))
        {
            newest = entry.path();
            newestTime = modified;
        }
    }
    if (!newest)
    {
        const auto legacy = config::applicationDataDirectory() / "autosave.pgn";
        if (std::filesystem::is_regular_file(legacy, error) && !error)
            newest = legacy;
    }
    return newest;
}
std::string themeName(int theme)
{
    static const char* names[] = {"Green Tournament", "Classic Wood", "Blue Slate", "Cool Gray", "Walnut", "Midnight"};
    return names[theme % 6];
}
std::string difficultyName(int difficulty)
{
    static const char* names[] = {"AI: Beginner", "AI: Casual", "AI: Club"};
    return names[difficulty % 3];
}
const DisplayResolution& displayResolution(int selection)
{
    return DisplayResolutions[std::clamp(selection, 0, static_cast<int>(DisplayResolutions.size()) - 1)];
}
SDL_Point usableDisplayResolution(int selection)
{
    const auto& requested = displayResolution(selection);
    SDL_Rect usable{};
    if (SDL_GetDisplayUsableBounds(0, &usable) != 0 || usable.w <= 0 || usable.h <= 0)
        return {requested.width, requested.height};
    const float scale = std::min(1.0f, std::min(static_cast<float>(usable.w) / requested.width,
                                                 static_cast<float>(usable.h) / requested.height));
    return {std::max(900, static_cast<int>(requested.width * scale)),
            std::max(640, static_cast<int>(requested.height * scale))};
}
// Since the window is borderless (no OS title bar), the window manager has no
// edges of its own to offer for drag-resizing; this hands it a margin near
// each edge/corner to treat as a resize handle, so dragging still works.
SDL_HitTestResult SDLCALL windowHitTest(SDL_Window* window, const SDL_Point* pt, void* data)
{
    int w{}, h{};
    SDL_GetWindowSize(window, &w, &h);
    const int margin = std::max(4, static_cast<int>(8 * UiScale));
    const bool left = pt->x < margin;
    const bool right = pt->x >= w - margin;
    const bool top = pt->y < margin;
    const bool bottom = pt->y >= h - margin;
    if (top && left) return SDL_HITTEST_RESIZE_TOPLEFT;
    if (top && right) return SDL_HITTEST_RESIZE_TOPRIGHT;
    if (bottom && left) return SDL_HITTEST_RESIZE_BOTTOMLEFT;
    if (bottom && right) return SDL_HITTEST_RESIZE_BOTTOMRIGHT;
    if (left) return SDL_HITTEST_RESIZE_LEFT;
    if (right) return SDL_HITTEST_RESIZE_RIGHT;
    if (top) return SDL_HITTEST_RESIZE_TOP;
    if (bottom) return SDL_HITTEST_RESIZE_BOTTOM;
    // Blank stretches of our own top bar (menu row and the HUFFY CHESS row
    // below it) double as a drag handle, the way a native title bar would;
    // the regions actually covered by menus/buttons/icons stay SDL_HITTEST_NORMAL
    // so clicking them still works.
    if (auto* app = static_cast<App*>(data))
    {
        const auto layout = workspace(*app);
        const int menuButtonsStart = w - static_cast<int>(150 * UiScale);
        const int menuLeftSafe = static_cast<int>(220 * UiScale);
        if (pt->y < layout.menu.h)
        {
            if (pt->x > menuLeftSafe && pt->x < menuButtonsStart)
                return SDL_HITTEST_DRAGGABLE;
        }
        else if (pt->y < layout.menu.h + layout.toolbar.h)
        {
            const int toolbarLeftSafe = static_cast<int>(260 * UiScale);
            if (pt->x > toolbarLeftSafe && pt->x < layout.splitter.x)
                return SDL_HITTEST_DRAGGABLE;
        }
    }
    return SDL_HITTEST_NORMAL;
}
SDL_Point fillDisplayBounds()
{
    SDL_Rect usable{};
    if (SDL_GetDisplayUsableBounds(0, &usable) != 0 || usable.w <= 0 || usable.h <= 0)
        return {DefaultWindowWidth, DefaultWindowHeight};
    return {usable.w, usable.h};
}
void applyDisplayResolution(App& a)
{
    if (a.settings.fullscreen)
        return;
    const auto resolution = usableDisplayResolution(a.settings.displayResolution);
    SDL_SetWindowSize(a.window, resolution.x, resolution.y);
    SDL_SetWindowPosition(a.window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
}
// "Fullscreen" here means starting maximized, not SDL's exclusive
// SDL_WINDOW_FULLSCREEN_DESKTOP mode: the window stays a normal borderless,
// resizable window (our own top bar replaces the OS title bar) that just
// happens to start maximized, so the window manager's own maximize/restore
// semantics (and our own minimize/restore button) keep working normally.
void applyFullscreen(App& a)
{
    if (a.settings.fullscreen)
        SDL_MaximizeWindow(a.window);
    else
        SDL_RestoreWindow(a.window);
}
void applyApplicationTheme(App& a)
{
    const int selection = std::clamp(a.settings.applicationTheme, 0, 4);
    auto& style = ImGui::GetStyle();
    if (selection == 1)
        ImGui::StyleColorsLight();
    else if (selection == 2)
        ImGui::StyleColorsClassic();
    else
        ImGui::StyleColorsDark();

    ui::setDesktopTheme(selection);
    const auto& desktop = ui::desktopTheme();
    const auto color = [](SDL_Color value, float alpha = 1.0f)
    {
        return ImVec4{value.r / 255.0f, value.g / 255.0f, value.b / 255.0f, alpha};
    };
    style.WindowRounding = 0.0f;
    style.ChildRounding = 0.0f;
    style.FrameRounding = 2.0f;
    style.WindowBorderSize = 0.0f;
    style.FrameBorderSize = 1.0f;
    style.WindowPadding = {12.0f, 10.0f};
    style.FramePadding = {8.0f, 5.0f};
    style.ItemSpacing = {10.0f, 8.0f};
    style.ScrollbarSize = 12.0f;
    style.ScaleAllSizes(UiScale);

    auto& colors = style.Colors;
    colors[ImGuiCol_WindowBg] = color(desktop.window);
    colors[ImGuiCol_ChildBg] = color(desktop.panel);
    colors[ImGuiCol_PopupBg] = color(desktop.panel);
    colors[ImGuiCol_Border] = color(desktop.separator, 0.78f);
    colors[ImGuiCol_Separator] = color(desktop.separator, 0.85f);
    colors[ImGuiCol_Text] = color(desktop.text);
    colors[ImGuiCol_TextDisabled] = color(desktop.textSecondary, 0.85f);
    colors[ImGuiCol_FrameBg] = color(desktop.panelAlternate);
    colors[ImGuiCol_FrameBgHovered] = color(desktop.hover);
    colors[ImGuiCol_FrameBgActive] = color(desktop.selection, 0.72f);
    colors[ImGuiCol_Button] = color(desktop.panelAlternate);
    colors[ImGuiCol_ButtonHovered] = color(desktop.hover);
    colors[ImGuiCol_ButtonActive] = color(desktop.selection, 0.82f);
    colors[ImGuiCol_Header] = color(desktop.selection, 0.55f);
    colors[ImGuiCol_HeaderHovered] = color(desktop.selection, 0.72f);
    colors[ImGuiCol_HeaderActive] = color(desktop.selection, 0.88f);
    colors[ImGuiCol_TitleBg] = color(desktop.toolbar);
    colors[ImGuiCol_TitleBgActive] = color(desktop.toolbar);
    colors[ImGuiCol_MenuBarBg] = color(desktop.toolbar);
    colors[ImGuiCol_TableHeaderBg] = color(desktop.panelAlternate);
    colors[ImGuiCol_TableBorderStrong] = color(desktop.separator, 0.90f);
    colors[ImGuiCol_TableBorderLight] = color(desktop.separator, 0.55f);
    colors[ImGuiCol_ScrollbarBg] = color(desktop.window);
    colors[ImGuiCol_ScrollbarGrab] = color(desktop.separator);
    colors[ImGuiCol_ScrollbarGrabHovered] = color(desktop.hover);
    colors[ImGuiCol_ScrollbarGrabActive] = color(desktop.selection);
}
std::string clockText(std::chrono::milliseconds value)
{
    if (value.count() == 0)
        return "Unlimited";
    auto seconds = value.count() / 1000;
    return std::to_string(seconds / 60) + ":" + (seconds % 60 < 10 ? "0" : "") + std::to_string(seconds % 60);
}
std::string gameStatusText(const Game& game)
{
    switch (game.status())
    {
        case GameStatus::InProgress:
            return game.position().sideToMove() == Color::White ? "White to move" : "Black to move";
        case GameStatus::Checkmate:
            return game.position().sideToMove() == Color::White ? "CHECKMATE - Black wins" : "CHECKMATE - White wins";
        case GameStatus::Stalemate:
            return "DRAW - stalemate";
        case GameStatus::DrawFiftyMove:
            return "DRAW - fifty-move rule";
        case GameStatus::DrawThreefold:
            return "DRAW - repetition";
        case GameStatus::DrawInsufficientMaterial:
            return "DRAW - insufficient material";
        case GameStatus::DrawAgreement:
            return "DRAW agreed";
        case GameStatus::WhiteResigned:
            return "White resigned - Black wins";
        case GameStatus::BlackResigned:
            return "Black resigned - White wins";
        case GameStatus::WhiteFlagged:
            return "White time expired";
        case GameStatus::BlackFlagged:
            return "Black time expired";
    }
    return "Game over";
}
std::string whitePlayerLabel(const App& a)
{
    if (a.lan)
        return a.lanWhitePlayerName.empty() ? "White (LAN)" : a.lanWhitePlayerName;
    if (a.computerSide == 1)
        return "Computer";
    if (a.computerSide == 2)
        return a.settings.playerName;
    return a.settings.whitePlayerName.empty() ? "White" : a.settings.whitePlayerName;
}
std::string blackPlayerLabel(const App& a)
{
    if (a.lan)
        return a.lanBlackPlayerName.empty() ? "Black (LAN)" : a.lanBlackPlayerName;
    if (a.computerSide == 2)
        return "Computer";
    if (a.computerSide == 1)
        return a.settings.playerName;
    return a.settings.blackPlayerName.empty() ? "Black" : a.settings.blackPlayerName;
}
int materialValue(PieceType type)
{
    switch (type)
    {
        case PieceType::Pawn:
            return 1;
        case PieceType::Knight:
        case PieceType::Bishop:
            return 3;
        case PieceType::Rook:
            return 5;
        case PieceType::Queen:
            return 9;
        default:
            return 0;
    }
}
int material(const Position& position, Color color)
{
    int total = 0;
    for (int square = 0; square < 64; ++square)
    {
        auto piece = position.at(square);
        if (piece.color == color)
            total += materialValue(piece.type);
    }
    return total;
}
int randomComputerSide()
{
    static std::mt19937 generator{std::random_device{}()};
    static std::uniform_int_distribution<int> side{1, 2};
    return side(generator);
}

SDL_Color squareColor(const App& a, int square)
{
    static constexpr SDL_Color themes[][2] = {{{238, 238, 210, 255}, {118, 150, 86, 255}},
                                              {{240, 217, 181, 255}, {181, 136, 99, 255}},
                                              {{229, 228, 200, 255}, {77, 116, 152, 255}},
                                              {{220, 225, 230, 255}, {96, 114, 135, 255}},
                                              {{242, 232, 215, 255}, {143, 98, 68, 255}},
                                              {{105, 125, 145, 255}, {37, 52, 70, 255}},
                                              {{224, 190, 142, 255}, {132, 78, 41, 255}}};
    return themes[a.settings.boardTheme][((square & 7) + (square >> 3)) % 2];
}
SDL_Rect squareRect(const App& a, int square)
{
    const auto layout = workspace(a);
    const int squareSize = layout.board.w / 8;
    int file = square & 7, rank = square >> 3;
    if (!a.flipped)
        rank = 7 - rank;
    else
        file = 7 - file;
    return {layout.board.x + file * squareSize, layout.board.y + rank * squareSize, squareSize, squareSize};
}
int screenSquare(const App& a, int x, int y)
{
    const auto layout = workspace(a);
    if (x < layout.board.x || y < layout.board.y || x >= layout.board.x + layout.board.w ||
        y >= layout.board.y + layout.board.h)
        return NoSquare;
    const int squareSize = layout.board.w / 8;
    int file = (x - layout.board.x) / squareSize, rank = (y - layout.board.y) / squareSize;
    if (!a.flipped)
        rank = 7 - rank;
    else
        file = 7 - file;
    return rank * 8 + file;
}
Position displayedPosition(const App& a)
{
    return a.replayMode ? a.game.positionAt(a.replayPly) : a.game.position();
}
void text(App& a, const std::string& value, int x, int y, SDL_Color color = {235, 235, 235, 255})
{
    if (!a.font)
        return;
    auto surface = TTF_RenderUTF8_Blended(a.font, value.c_str(), color);
    if (!surface)
        return;
    auto texture = SDL_CreateTextureFromSurface(a.renderer, surface);
    SDL_Rect rect{x, y, surface->w, surface->h};
    SDL_RenderCopy(a.renderer, texture, nullptr, &rect);
    SDL_DestroyTexture(texture);
    SDL_FreeSurface(surface);
}
void clippedText(App& a, const std::string& value, int x, int y, int maxWidth, SDL_Color color = {235, 235, 235, 255})
{
    if (!a.font || maxWidth <= 0)
        return;
    auto surface = TTF_RenderUTF8_Blended(a.font, value.c_str(), color);
    if (!surface)
        return;
    auto texture = SDL_CreateTextureFromSurface(a.renderer, surface);
    SDL_Rect rect{x, y, surface->w, surface->h};
    SDL_Rect clip{x, y, maxWidth, surface->h};
    SDL_RenderSetClipRect(a.renderer, &clip);
    SDL_RenderCopy(a.renderer, texture, nullptr, &rect);
    SDL_RenderSetClipRect(a.renderer, nullptr);
    SDL_DestroyTexture(texture);
    SDL_FreeSurface(surface);
}
void rightText(App& a, const std::string& value, int right, int y, SDL_Color color = {235, 235, 235, 255})
{
    int width{};
    if (a.font)
        TTF_SizeUTF8(a.font, value.c_str(), &width, nullptr);
    text(a, value, right - width, y, color);
}
void drawMenuCard(App& a,
                  SDL_Rect bounds,
                  const std::string& eyebrow,
                  const std::string& title,
                  const std::string& detail,
                  SDL_Color accent,
                  bool enabled = true)
{
    const auto fill = enabled ? SDL_Color{29, 39, 53, 255} : SDL_Color{25, 31, 40, 255};
    SDL_SetRenderDrawColor(a.renderer, fill.r, fill.g, fill.b, fill.a);
    SDL_RenderFillRect(a.renderer, &bounds);
    SDL_SetRenderDrawColor(a.renderer, accent.r, accent.g, accent.b, enabled ? 210 : 70);
    SDL_Rect stripe{bounds.x, bounds.y, 5, bounds.h};
    SDL_RenderFillRect(a.renderer, &stripe);
    SDL_SetRenderDrawColor(a.renderer, 68, 84, 103, enabled ? 220 : 70);
    SDL_RenderDrawRect(a.renderer, &bounds);
    const int textWidth = bounds.w - 48;
    clippedText(a, eyebrow, bounds.x + 24, bounds.y + 20, textWidth, enabled ? accent : rgb(106, 117, 132));
    clippedText(a, title, bounds.x + 24, bounds.y + 49, textWidth, enabled ? rgb(244, 247, 250) : rgb(145, 153, 165));
    clippedText(a, detail, bounds.x + 24, bounds.y + 83, textWidth, enabled ? rgb(177, 190, 205) : rgb(110, 120, 133));
}
void fillCircle(SDL_Renderer* renderer, int x, int y, int radius, SDL_Color color)
{
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, 255);
    for (int dy = -radius; dy <= radius; ++dy)
    {
        int dx = static_cast<int>(std::sqrt(radius * radius - dy * dy));
        SDL_RenderDrawLine(renderer, x - dx, y + dy, x + dx, y + dy);
    }
}
void circleOutline(SDL_Renderer* renderer, int x, int y, int radius, SDL_Color color)
{
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, 255);
    for (int dy = -radius; dy <= radius; ++dy)
    {
        int dx = static_cast<int>(std::sqrt(radius * radius - dy * dy));
        SDL_RenderDrawPoint(renderer, x - dx, y + dy);
        SDL_RenderDrawPoint(renderer, x + dx, y + dy);
    }
}
void playTone(App& a, bool capture = false)
{
    if (!a.settings.soundEnabled)
        return;
    auto sound = capture ? a.captureSound : a.moveSound;
    if (sound)
        Mix_PlayChannel(-1, sound, 0);
}
void playCheckmateTone(App& a)
{
    if (a.settings.soundEnabled && a.checkmateSound)
        Mix_PlayChannel(-1, a.checkmateSound, 0);
}
void playCheckTone(App& a)
{
    if (a.settings.soundEnabled && a.checkSound)
        Mix_PlayChannel(-1, a.checkSound, 0);
}
void playMenuSelect(App& a, bool hover = false)
{
    if (a.settings.soundEnabled && a.menuSelectSound)
    {
        const int channel = Mix_PlayChannel(-1, a.menuSelectSound, 0);
        if (hover && channel >= 0)
            Mix_Volume(channel, MIX_MAX_VOLUME / 4);
    }
}
void updateMenuHoverSound(App& a)
{
    const ImGuiID hoveredItem = ImGui::GetCurrentContext()->HoveredId;
    if (hoveredItem != 0 && hoveredItem != a.lastHoveredItem && SDL_GetTicks() - a.lastHoverSoundAt >= 80)
    {
        playMenuSelect(a, true);
        a.lastHoverSoundAt = SDL_GetTicks();
    }
    a.lastHoveredItem = hoveredItem;
}
void playMoveOutcome(App& a, bool capture)
{
    playTone(a, capture);
    if (a.game.status() == GameStatus::Checkmate)
        playCheckmateTone(a);
    else if (a.game.position().inCheck(a.game.position().sideToMove()))
        playCheckTone(a);
}
void loadMoveSound(App& a)
{
    char* basePath = SDL_GetBasePath();
    const std::filesystem::path assetDirectory = basePath ? std::filesystem::path{basePath} / "assets"
                                                          : std::filesystem::path{"assets"};
    SDL_free(basePath);
    a.moveSound = Mix_LoadWAV((assetDirectory / "sounds" / "move-self.mp3").string().c_str());
    a.captureSound = Mix_LoadWAV((assetDirectory / "sounds" / "capture.mp3").string().c_str());
    constexpr int sampleRate = 44100;
    constexpr int channels = 2;
    constexpr float Pi = 3.14159265f;
    // A percussive low "clunk" (a brief noise click plus a fast-decaying low
    // thump) with a bright two-note chime (a perfect fourth) layered just on
    // top, for "check": meant to feel weighty and satisfying, stronger than
    // the plain move/capture sounds, but not sharp or alarming.
    constexpr float checkDuration = 0.22f;
    constexpr float checkNoteLength = 0.075f;
    constexpr float chimeStart = 0.025f;
    const int checkFrames = static_cast<int>(sampleRate * checkDuration);
    a.checkSamples.resize(static_cast<std::size_t>(checkFrames * channels));
    std::uint32_t noiseState = 0x9e3779b9u;
    auto noise = [&noiseState]()
    {
        noiseState ^= noiseState << 13;
        noiseState ^= noiseState >> 17;
        noiseState ^= noiseState << 5;
        return (static_cast<float>(noiseState) / 2147483648.0f) - 1.0f;
    };
    for (int frame = 0; frame < checkFrames; ++frame)
    {
        const float time = static_cast<float>(frame) / sampleRate;

        const float thumpEnvelope = std::exp(-time * 30.0f);
        const float clickEnvelope = std::max(0.0f, 1.0f - time / 0.008f);
        const float thunk = std::sin(time * 150.0f * 2.0f * Pi) * thumpEnvelope + noise() * clickEnvelope * 0.5f;

        float chime = 0.0f;
        if (time >= chimeStart)
        {
            const float chimeTime = time - chimeStart;
            const float frequency = chimeTime < checkNoteLength ? 740.0f : 987.77f;
            const float localTime = std::fmod(chimeTime, checkNoteLength);
            const float chimeEnvelope =
                std::min(1.0f, localTime * 60.0f) * std::max(0.0f, 1.0f - localTime / checkNoteLength);
            chime = (std::sin(localTime * frequency * 2.0f * Pi) + 0.3f * std::sin(localTime * frequency * 4.0f * Pi)) *
                    chimeEnvelope;
        }

        const auto sample = static_cast<Sint16>(std::clamp(thunk * 7200.0f + chime * 4200.0f, -32000.0f, 32000.0f));
        a.checkSamples[frame * channels] = sample;
        a.checkSamples[frame * channels + 1] = sample;
    }
    a.checkSound = Mix_QuickLoad_RAW(reinterpret_cast<Uint8*>(a.checkSamples.data()),
                                      static_cast<Uint32>(a.checkSamples.size() * sizeof(Sint16)));
    constexpr float duration = 0.72f;
    const int frames = static_cast<int>(sampleRate * duration);
    a.checkmateSamples.resize(static_cast<std::size_t>(frames * channels));
    for (int frame = 0; frame < frames; ++frame)
    {
        const float time = static_cast<float>(frame) / sampleRate;
        const float frequency = time < 0.22f ? 523.25f : time < 0.44f ? 659.25f : 783.99f;
        const float localTime = std::fmod(time, 0.22f);
        const float envelope = std::min(1.0f, localTime * 24.0f) * std::max(0.0f, 1.0f - localTime / 0.24f);
        const auto sample = static_cast<Sint16>(std::sin(localTime * frequency * 2.0f * Pi) * envelope * 9000.0f);
        a.checkmateSamples[frame * channels] = sample;
        a.checkmateSamples[frame * channels + 1] = sample;
    }
    a.checkmateSound = Mix_QuickLoad_RAW(reinterpret_cast<Uint8*>(a.checkmateSamples.data()),
                                          static_cast<Uint32>(a.checkmateSamples.size() * sizeof(Sint16)));

    constexpr float selectionDuration = 0.045f;
    const int selectionFrames = static_cast<int>(sampleRate * selectionDuration);
    a.menuSelectSamples.resize(static_cast<std::size_t>(selectionFrames * channels));
    for (int frame = 0; frame < selectionFrames; ++frame)
    {
        const float time = static_cast<float>(frame) / sampleRate;
        const float envelope = std::pow(1.0f - time / selectionDuration, 2.0f);
        const float wave = std::sin(time * 2.0f * Pi * 1180.0f) + 0.28f * std::sin(time * 2.0f * Pi * 1760.0f);
        const auto sample = static_cast<Sint16>(wave * envelope * 5200.0f);
        a.menuSelectSamples[frame * channels] = sample;
        a.menuSelectSamples[frame * channels + 1] = sample;
    }
    a.menuSelectSound = Mix_QuickLoad_RAW(reinterpret_cast<Uint8*>(a.menuSelectSamples.data()),
                                           static_cast<Uint32>(a.menuSelectSamples.size() * sizeof(Sint16)));
}
void showToast(App& a, std::string message);
void handlePanelAction(App& a, PanelAction action);
void resetGame(App& a);
void startDiscovery(App& a)
{
    if (a.discovery)
        return;
    a.discovery = std::make_unique<network::LanDiscovery>();
    if (!a.discovery->browse())
    {
        a.discovery.reset();
        showToast(a, "LAN discovery is unavailable.");
    }
}
void hostLanGame(App& a)
{
    a.hostPlaysWhite = (std::random_device{}() & 1U) == 0;
    a.lan = std::make_unique<network::LanSession>();
    if (!a.lan->host(network::DefaultPort, a.hostPlaysWhite, a.timePreset, a.settings.playerName))
    {
        showToast(a, "Unable to host a LAN game.");
        return;
    }
    a.discovery = std::make_unique<network::LanDiscovery>();
    if (!a.discovery->host(a.settings.playerName + "'s game", network::DefaultPort))
        showToast(a, "Game hosted, but discovery is unavailable.");
    a.computerSide = 0;
    a.lanSide = -1;
    a.lanWhitePlayerName = a.hostPlaysWhite ? a.settings.playerName : "";
    a.lanBlackPlayerName = a.hostPlaysWhite ? "" : a.settings.playerName;
    resetGame(a);
    a.game.pauseClock();
    a.lanMenu = false;
    a.mainMenu = false;
    showToast(a, "Waiting for a LAN player...");
}
void joinLanGame(App& a, const std::string& address, unsigned short port = network::DefaultPort)
{
    a.lan = std::make_unique<network::LanSession>();
    if (!a.lan->join(address, port, a.settings.playerName))
    {
        showToast(a, "Unable to connect to LAN host.");
        return;
    }
    a.discovery.reset();
    a.computerSide = 0;
    a.lanSide = -1;
    a.lanWhitePlayerName.clear();
    a.lanBlackPlayerName.clear();
    resetGame(a);
    a.game.pauseClock();
    a.lanMenu = false;
    a.mainMenu = false;
    showToast(a, "Connecting to LAN host...");
}
bool networkGame(const App& a)
{
    return a.lan && a.lanSide >= 0;
}
void openNewGameSetup(App& a)
{
    if (a.lan)
    {
        a.lan->close();
        a.lan.reset();
        a.discovery.reset();
        a.lanSide = -1;
        a.lanWhitePlayerName.clear();
        a.lanBlackPlayerName.clear();
    }
    a.game.pauseClock();
    a.pendingNetworkDrawOffer = false;
    a.mainMenu = true;
}
bool submitMove(App& a, const Move& move)
{
    auto position = a.game.position();
    if (networkGame(a) && static_cast<int>(position.sideToMove()) != a.lanSide)
        return false;
    if (networkGame(a) && !a.lan->isHost())
    {
        a.lan->sendMoveRequest(move.uci());
        return true;
    }
    auto moving = position.at(move.from);
    bool capture = position.at(move.to).type != PieceType::None ||
                   (moving.type == PieceType::Pawn && (move.from & 7) != (move.to & 7));
    if (!a.game.submitMove(move))
        return false;
    if (networkGame(a))
        a.lan->sendAcceptedMove(move.uci());
    playMoveOutcome(a, capture);
    return true;
}
void playReviewMove(App& a, std::size_t moveIndex)
{
    if (moveIndex >= a.game.history().size())
        return;
    const auto before = a.game.positionAt(moveIndex);
    const auto move = a.game.history()[moveIndex].move;
    const auto moving = before.at(move.from);
    const bool capture = before.at(move.to).type != PieceType::None ||
                         (moving.type == PieceType::Pawn && (move.from & 7) != (move.to & 7));
    playTone(a, capture);
    if (moveIndex + 1 == a.game.history().size() && a.game.status() == GameStatus::Checkmate)
        playCheckmateTone(a);
}
void scanPgnLibrary(App& a)
{
    a.pgnFiles.clear();
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(config::applicationDataDirectory(), error))
        if (entry.is_regular_file() && entry.path().extension() == ".pgn")
            a.pgnFiles.push_back(entry.path());
    std::sort(a.pgnFiles.begin(), a.pgnFiles.end());
}
void drawPiece(App& a, SDL_Rect rect, Piece piece)
{
    if (a.assets)
        if (auto texture = a.assets->texture(piece, std::max(rect.w, rect.h)))
        {
            // A restrained silhouette keeps the SVG pieces readable over every
            // board palette without turning the board into a decorative card.
            SDL_Rect shadow{rect.x + std::max(1, rect.w / 42), rect.y + std::max(1, rect.h / 32), rect.w, rect.h};
            SDL_SetTextureColorMod(texture, 0, 0, 0);
            SDL_SetTextureAlphaMod(texture, 56);
            SDL_RenderCopy(a.renderer, texture, nullptr, &shadow);
            SDL_SetTextureColorMod(texture, 255, 255, 255);
            SDL_SetTextureAlphaMod(texture, 255);
            SDL_RenderCopy(a.renderer, texture, nullptr, &rect);
        }
}

bool loadSplashTexture(App& a)
{
#ifndef _WIN32
    return false;
#else
    const bool uninitializeCom = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
    char* basePath = SDL_GetBasePath();
    const std::filesystem::path path = basePath ? std::filesystem::path{basePath} / "huffy.png"
                                                : std::filesystem::path{"huffy.png"};
    SDL_free(basePath);
    IWICImagingFactory* factory{};
    IWICBitmapDecoder* decoder{};
    IWICBitmapFrameDecode* frame{};
    IWICFormatConverter* converter{};
    SDL_Surface* surface{};
    const auto release = [&]
    {
        if (converter)
            converter->Release();
        if (frame)
            frame->Release();
        if (decoder)
            decoder->Release();
        if (factory)
            factory->Release();
        if (surface)
            SDL_FreeSurface(surface);
        if (uninitializeCom)
            CoUninitialize();
    };
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateDecoderFromFilename(path.wstring().c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad,
                                                  &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(factory->CreateFormatConverter(&converter)))
    {
        release();
        return false;
    }
    UINT width{}, height{};
    if (FAILED(frame->GetSize(&width, &height)) || !width || !height ||
        FAILED(converter->Initialize(frame,
                                     GUID_WICPixelFormat32bppRGBA,
                                     WICBitmapDitherTypeNone,
                                     nullptr,
                                     0.0,
                                     WICBitmapPaletteTypeCustom)))
    {
        release();
        return false;
    }
    surface = SDL_CreateRGBSurfaceWithFormat(0, static_cast<int>(width), static_cast<int>(height), 32, SDL_PIXELFORMAT_RGBA32);
    if (!surface || FAILED(converter->CopyPixels(nullptr,
                                                  static_cast<UINT>(surface->pitch),
                                                  static_cast<UINT>(surface->pitch * surface->h),
                                                  static_cast<BYTE*>(surface->pixels))))
    {
        release();
        return false;
    }
    a.splashTexture = SDL_CreateTextureFromSurface(a.renderer, surface);
    a.splashWidth = static_cast<int>(width);
    a.splashHeight = static_cast<int>(height);
    release();
    return a.splashTexture != nullptr;
#endif
}
void resetGame(App& a)
{
    a.game = Game{Position::starting(), timeControl(a.timePreset)};
    a.game.setAutosavePath(autosaveFileName());
    a.game.startClock();
    if (a.computerSide == 1)
        a.flipped = true;
    else if (a.computerSide == 2)
        a.flipped = false;
    else
        a.flipped = a.settings.flipBoard;
    a.selected = NoSquare;
    a.legal.clear();
    a.hint.reset();
    a.aiMoveDue.reset();
    a.replayMode = false;
}
void updateAi(App& a)
{
    a.ai.setDifficulty(static_cast<players::Difficulty>(a.settings.aiDifficulty));
}
bool computerTurn(const App& a)
{
    return !networkGame(a) && a.computerSide != 0 && !a.replayMode && a.game.status() == GameStatus::InProgress &&
           static_cast<int>(a.game.position().sideToMove()) == a.computerSide - 1;
}
void maybeComputerMove(App& a)
{
    if (!computerTurn(a))
    {
        a.aiMoveDue.reset();
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (!a.aiMoveDue)
    {
        a.aiMoveDue = now + std::chrono::milliseconds{700};
        return;
    }
    if (now < *a.aiMoveDue)
        return;
    a.aiMoveDue.reset();
    updateAi(a);
    if (auto move = a.ai.chooseMove(a.game.position()))
        submitMove(a, *move);
}
std::string evaluationText(const engine::Analysis& analysis)
{
    if (analysis.mateIn)
        return "Mate " + std::string(*analysis.mateIn >= 0 ? "+" : "") + std::to_string(*analysis.mateIn);
    if (!analysis.centipawns)
        return "--";
    const int score = *analysis.centipawns;
    const int absolute = std::abs(score);
    return std::string(score >= 0 ? "+" : "-") + std::to_string(absolute / 100) + "." +
           (absolute % 100 < 10 ? "0" : "") + std::to_string(absolute % 100);
}

enum class ActionIcon
{
    NewGame,
    Undo,
    Flip,
    Draw,
    Resign,
    Review,
    First,
    Previous,
    Next,
    Last
};

bool iconButton(const char* id, ActionIcon icon, const char* tooltip, bool enabled = true)
{
    const ImVec2 size{34.0f, 28.0f};
    constexpr float Pi = 3.14159265f;
    ImGui::BeginDisabled(!enabled);
    const bool clicked = ImGui::InvisibleButton(id, size);
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    const ImVec2 center{(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f};
    auto* draw = ImGui::GetWindowDrawList();
    const ImU32 background = ImGui::GetColorU32(!enabled ? ImGuiCol_FrameBg : hovered ? ImGuiCol_ButtonHovered : ImGuiCol_Button);
    const ImU32 border = ImGui::GetColorU32(ImGuiCol_Border);
    const ImU32 ink = ImGui::GetColorU32(enabled ? ImGuiCol_Text : ImGuiCol_TextDisabled);
    draw->AddRectFilled(min, max, background, 2.0f);
    draw->AddRect(min, max, border, 2.0f);
    constexpr float stroke = 1.7f;
    switch (icon)
    {
        case ActionIcon::NewGame:
            draw->AddLine({center.x - 6.0f, center.y}, {center.x + 6.0f, center.y}, ink, stroke);
            draw->AddLine({center.x, center.y - 6.0f}, {center.x, center.y + 6.0f}, ink, stroke);
            break;
        case ActionIcon::Undo:
            draw->AddLine({center.x + 7.0f, center.y + 5.0f}, {center.x - 5.0f, center.y + 5.0f}, ink, stroke);
            draw->AddLine({center.x - 5.0f, center.y + 5.0f}, {center.x - 1.0f, center.y + 1.0f}, ink, stroke);
            draw->AddLine({center.x - 5.0f, center.y + 5.0f}, {center.x - 1.0f, center.y + 9.0f}, ink, stroke);
            draw->PathArcTo({center.x + 2.0f, center.y + 5.0f}, 6.0f, Pi, Pi * 1.72f);
            draw->PathStroke(ink, 0, stroke);
            break;
        case ActionIcon::Flip:
            draw->AddLine({center.x - 8.0f, center.y - 4.0f}, {center.x + 6.0f, center.y - 4.0f}, ink, stroke);
            draw->AddLine({center.x + 6.0f, center.y - 4.0f}, {center.x + 2.0f, center.y - 8.0f}, ink, stroke);
            draw->AddLine({center.x + 6.0f, center.y - 4.0f}, {center.x + 2.0f, center.y}, ink, stroke);
            draw->AddLine({center.x + 8.0f, center.y + 4.0f}, {center.x - 6.0f, center.y + 4.0f}, ink, stroke);
            draw->AddLine({center.x - 6.0f, center.y + 4.0f}, {center.x - 2.0f, center.y}, ink, stroke);
            draw->AddLine({center.x - 6.0f, center.y + 4.0f}, {center.x - 2.0f, center.y + 8.0f}, ink, stroke);
            break;
        case ActionIcon::Draw:
            draw->AddCircle(center, 7.0f, ink, 24, stroke);
            draw->AddLine({center.x - 4.0f, center.y}, {center.x + 4.0f, center.y}, ink, stroke);
            break;
        case ActionIcon::Resign:
            draw->AddLine({center.x - 6.0f, center.y + 8.0f}, {center.x - 6.0f, center.y - 8.0f}, ink, stroke);
            draw->AddTriangleFilled({center.x - 5.0f, center.y - 7.0f}, {center.x + 8.0f, center.y - 3.0f},
                                    {center.x - 5.0f, center.y + 1.0f}, ink);
            break;
        case ActionIcon::Review:
            draw->AddRect({center.x - 8.0f, center.y - 7.0f}, {center.x + 8.0f, center.y + 7.0f}, ink, 1.0f, 0, stroke);
            draw->AddLine({center.x - 5.0f, center.y - 3.0f}, {center.x + 5.0f, center.y - 3.0f}, ink, stroke);
            draw->AddLine({center.x - 5.0f, center.y + 2.0f}, {center.x + 2.0f, center.y + 2.0f}, ink, stroke);
            break;
        case ActionIcon::First:
            draw->AddLine({center.x - 7.0f, center.y - 7.0f}, {center.x - 7.0f, center.y + 7.0f}, ink, stroke);
            draw->AddTriangleFilled({center.x - 5.0f, center.y}, {center.x + 6.0f, center.y - 7.0f}, {center.x + 6.0f, center.y + 7.0f}, ink);
            break;
        case ActionIcon::Previous:
            draw->AddTriangleFilled({center.x - 6.0f, center.y}, {center.x + 6.0f, center.y - 7.0f}, {center.x + 6.0f, center.y + 7.0f}, ink);
            break;
        case ActionIcon::Next:
            draw->AddTriangleFilled({center.x + 6.0f, center.y}, {center.x - 6.0f, center.y - 7.0f}, {center.x - 6.0f, center.y + 7.0f}, ink);
            break;
        case ActionIcon::Last:
            draw->AddLine({center.x + 7.0f, center.y - 7.0f}, {center.x + 7.0f, center.y + 7.0f}, ink, stroke);
            draw->AddTriangleFilled({center.x + 5.0f, center.y}, {center.x - 6.0f, center.y - 7.0f}, {center.x - 6.0f, center.y + 7.0f}, ink);
            break;
    }
    ImGui::EndDisabled();
    if (hovered && enabled)
        ImGui::SetTooltip("%s", tooltip);
    return clicked;
}

void updateAnalysis(App& a)
{
    const bool analysisAllowed = a.replayMode || a.game.status() != GameStatus::InProgress;
    if (!analysisAllowed)
    {
        if (a.stockfish.running())
            a.stockfish.stop();
        a.analysisEnabled = false;
        a.analyzedFen.clear();
        return;
    }
    if (!a.analysisEnabled)
        return;
    if (!a.stockfish.running())
    {
        a.analysisEnabled = false;
        return;
    }
    const auto fen = a.game.position().fen();
    if (fen != a.analyzedFen && a.stockfish.analyze(fen))
        a.analyzedFen = fen;
    if (auto analysis = a.stockfish.poll())
        a.engineAnalysis = std::move(*analysis);
}

constexpr int PerformanceDepth = 10;

int whitePerspectiveScore(const engine::Analysis& analysis, Color sideToMove)
{
    int score = 0;
    if (analysis.mateIn)
        score = (*analysis.mateIn >= 0 ? 100000 : -100000) - *analysis.mateIn;
    else if (analysis.centipawns)
        score = *analysis.centipawns;
    return sideToMove == Color::White ? score : -score;
}

void requestPerformanceSearch(App& a)
{
    const std::size_t positionPly = a.performanceReview.ply +
                                    (a.performanceReview.stage == PerformanceStage::PlayedMove ? 1U : 0U);
    if (!a.stockfish.analyzeDepth(a.game.positionAt(positionPly).fen(), PerformanceDepth))
    {
        a.performanceReview.active = false;
        showToast(a, "Stockfish could not review this position.");
    }
}

void startPerformanceReview(App& a)
{
    if (a.game.history().empty())
        return;
    a.stockfish.stop();
    if (!a.stockfish.start())
    {
        showToast(a, "Could not start Stockfish.");
        return;
    }
    a.analysisEnabled = false;
    a.engineAnalysis.reset();
    a.analyzedFen.clear();
    a.performanceReview = {};
    a.performanceReview.active = true;
    requestPerformanceSearch(a);
}

void updatePerformanceReview(App& a)
{
    auto& review = a.performanceReview;
    if (!review.active)
        return;
    const auto analysis = a.stockfish.poll();
    if (!analysis || analysis->depth < PerformanceDepth)
        return;
    if (review.stage == PerformanceStage::BestMove)
    {
        review.bestMove = *analysis;
        review.stage = PerformanceStage::PlayedMove;
        requestPerformanceSearch(a);
        return;
    }

    const auto before = a.game.positionAt(review.ply);
    const int best = whitePerspectiveScore(*review.bestMove, before.sideToMove());
    const auto after = a.game.positionAt(review.ply + 1);
    const int played = whitePerspectiveScore(*analysis, after.sideToMove());
    const int loss = std::clamp(before.sideToMove() == Color::White ? best - played : played - best, 0, 1000);
    if (before.sideToMove() == Color::White)
    {
        review.whiteLoss += loss;
        ++review.whiteMoves;
    }
    else
    {
        review.blackLoss += loss;
        ++review.blackMoves;
    }
    ++review.ply;
    review.bestMove.reset();
    if (review.ply >= a.game.history().size())
    {
        review.active = false;
        review.complete = true;
        a.stockfish.stop();
        showToast(a, "Game performance review complete.");
        return;
    }
    review.stage = PerformanceStage::BestMove;
    requestPerformanceSearch(a);
}

int estimatedPerformanceElo(int totalLoss, int moveCount)
{
    if (!moveCount)
        return 0;
    const double averageLoss = static_cast<double>(totalLoss) / moveCount;
    return std::clamp(static_cast<int>(std::lround(2400.0 - averageLoss * 9.5)), 600, 2600);
}

const char* performanceLabel(int totalLoss, int moveCount)
{
    if (!moveCount)
        return "No moves";
    const double averageLoss = static_cast<double>(totalLoss) / moveCount;
    if (averageLoss <= 20.0)
        return "Master-level accuracy";
    if (averageLoss <= 45.0)
        return "Expert accuracy";
    if (averageLoss <= 80.0)
        return "Club accuracy";
    if (averageLoss <= 130.0)
        return "Intermediate accuracy";
    return "Developing accuracy";
}

std::vector<PanelButton> panelButtons(const App& a, const ui::WorkspaceLayout& layout)
{
    const auto& theme = ui::desktopTheme();
    const int panelX = layout.dock.x + theme.panelPadding;
    const int panelWidth = layout.dock.w - theme.panelPadding * 2;
    const int y0 = layout.dock.y + 118, row = 32;
    const int half = (panelWidth - 8) / 2;
    const std::string opponent = a.computerSide == 0   ? "Local game"
                                 : a.computerSide == 1 ? "Computer: White"
                                                       : "Computer: Black";
    return {
        {PanelAction::Computer, {{panelX, y0, panelWidth, theme.controlHeight}, opponent, !networkGame(a), a.computerSide != 0}},
        {PanelAction::Time, {{panelX, y0 + row, panelWidth, theme.controlHeight}, timeControlName(a.timePreset), !networkGame(a)}},
        {PanelAction::Undo, {{panelX, y0 + row * 2, half, theme.controlHeight}, "Undo", !networkGame(a) && !a.game.history().empty()}},
        {PanelAction::Restart, {{panelX + half + 8, y0 + row * 2, half, theme.controlHeight}, "New game", !networkGame(a)}},
        {PanelAction::Flip, {{panelX, y0 + row * 3, half, theme.controlHeight}, "Flip board", true, a.flipped}},
        {PanelAction::Replay,
         {{panelX + half + 8, y0 + row * 3, half, theme.controlHeight},
          a.replayMode ? "Live board" : "Replay",
          !a.game.history().empty(),
          a.replayMode}},
        {PanelAction::More, {{panelX, y0 + row * 4, panelWidth, theme.controlHeight}, "More game options"}},
        {PanelAction::First, {{panelX, y0 + row * 5 + 28, half / 2 - 3, theme.controlHeight}, "|<", a.replayMode && a.replayPly > 0}},
        {PanelAction::Previous, {{panelX + half / 2 + 4, y0 + row * 5 + 28, half / 2 - 3, theme.controlHeight}, "<", a.replayMode && a.replayPly > 0}},
        {PanelAction::Next, {{panelX + half + 8, y0 + row * 5 + 28, half / 2 - 3, theme.controlHeight}, ">", a.replayMode && a.replayPly < a.game.history().size()}},
        {PanelAction::Last,
         {{panelX + half + 8 + half / 2 + 4, y0 + row * 5 + 28, half / 2 - 3, theme.controlHeight}, ">|", a.replayMode && a.replayPly < a.game.history().size()}}};
}
void drawPanel(App& a)
{
    const auto layout = workspace(a);
    const auto& theme = ui::desktopTheme();
    const int panelX = layout.dock.x + theme.panelPadding;
    const int panelWidth = layout.dock.w - theme.panelPadding * 2;
    ui::fill(a.renderer, layout.dock, theme.panel);
    ui::separator(a.renderer, layout.dock.x, layout.dock.y, layout.dock.x, layout.dock.y + layout.dock.h);
    text(a, "GAME", panelX, layout.dock.y + 10, theme.textSecondary);
    text(a,
         computerTurn(a) ? "Computer is thinking..." : gameStatusText(a.game),
         panelX,
         layout.dock.y + 34,
         computerTurn(a) ? rgb(225, 185, 82) : theme.text);
    auto clocks = a.game.clocks();
    const std::string whiteName = a.computerSide == 1   ? "Computer"
                                  : a.computerSide == 2 ? a.settings.playerName
                                                        : "White player";
    const std::string blackName = a.computerSide == 2   ? "Computer"
                                  : a.computerSide == 1 ? a.settings.playerName
                                                        : "Black player";
    text(a, "BLACK", panelX, layout.dock.y + 60, theme.textSecondary);
    clippedText(a, blackName, panelX + 58, layout.dock.y + 60, panelWidth - 130, theme.text);
    rightText(a, clockText(clocks.black), panelX + panelWidth, layout.dock.y + 60, theme.text);
    text(a, "WHITE", panelX, layout.dock.y + 84, theme.textSecondary);
    clippedText(a, whiteName, panelX + 58, layout.dock.y + 84, panelWidth - 130, theme.text);
    rightText(a, clockText(clocks.white), panelX + panelWidth, layout.dock.y + 84, theme.text);
    ui::separator(a.renderer, layout.dock.x, layout.dock.y + 108, layout.dock.x + layout.dock.w, layout.dock.y + 108);
    for (const auto& entry : panelButtons(a, layout))
        ui::drawButton(a.renderer, a.font, entry.button);
    const int movesTop = layout.dock.y + 330;
    ui::separator(a.renderer, layout.dock.x, movesTop - 8, layout.dock.x + layout.dock.w, movesTop - 8);
    text(a, a.replayMode ? "MOVE HISTORY  •  REPLAY" : "MOVE HISTORY", panelX, movesTop, theme.textSecondary);
    int y = movesTop + 28;
    const auto& history = a.game.history();
    std::size_t first = history.size() > 26 ? history.size() - 26 : 0;
    if (first % 2)
        ++first;
    for (std::size_t i = first; i < history.size() && y < layout.dock.y + layout.dock.h - 28; i += 2)
    {
        std::string line = std::to_string(i / 2 + 1) + ". " + history[i].san;
        if (i + 1 < history.size())
            line += "   " + history[i + 1].san;
        const bool active = a.replayMode && (a.replayPly == i + 1 || a.replayPly == i + 2);
        if (active)
            line = "> " + line;
        clippedText(a, line, panelX, y, panelWidth, active ? rgb(225, 185, 82) : theme.text);
        y += 23;
    }
    if (a.toastUntil > SDL_GetTicks())
        clippedText(a, a.toast, panelX, layout.dock.y + layout.dock.h - 22, panelWidth, rgb(120, 196, 152));
}
void drawDesktopChrome(App& a)
{
    const auto layout = workspace(a);
    const auto& theme = ui::desktopTheme();
    ui::fill(a.renderer, layout.menu, theme.toolbar);
    ui::fill(a.renderer, layout.toolbar, theme.toolbar);
    ui::separator(a.renderer, 0, layout.menu.h - 1, layout.menu.w, layout.menu.h - 1);
    ui::separator(a.renderer, 0, layout.toolbar.y + layout.toolbar.h - 1, layout.toolbar.w, layout.toolbar.y + layout.toolbar.h - 1);
    text(a, "File", 10, 5, theme.text);
    text(a, "Game", 48, 5, theme.text);
    text(a, "View", 98, 5, theme.text);
    text(a, "Engine", 142, 5, theme.text);
    text(a, "Network", 202, 5, theme.text);
    text(a, "Help", 282, 5, theme.text);
    ui::drawButton(a.renderer, a.font, {{8, 30, 94, 24}, "New game"});
    ui::drawButton(a.renderer, a.font, {{108, 30, 60, 24}, "Undo", !networkGame(a) && !a.game.history().empty()});
    ui::drawButton(a.renderer, a.font, {{174, 30, 56, 24}, "Flip"});
    ui::drawButton(a.renderer, a.font, {{236, 30, 80, 24}, "Options"});
    ui::fill(a.renderer, layout.status, theme.toolbar);
    ui::separator(a.renderer, 0, layout.status.y, layout.status.w, layout.status.y);
    const std::string mode = networkGame(a) ? "LAN game" : a.computerSide ? "Computer game" : "Local game";
    text(a, gameStatusText(a.game) + "   |   " + mode + "   |   " + clockText(a.game.clocks().white) + " / " +
                clockText(a.game.clocks().black),
         8,
         layout.status.y + 2,
         theme.textSecondary);
}
void drawImGuiWorkspace(App& a)
{
    const auto layout = workspace(a);
    const auto& theme = ui::desktopTheme();
    const ImVec2 boardCenter{static_cast<float>(layout.board.x + layout.board.w / 2),
                             static_cast<float>(layout.board.y + layout.board.h / 2)};
    // Dialogs below are centered on boardCenter, which sits at the horizontal middle of
    // the workspace (left of the sidebar splitter), so a width wider than that workspace
    // would clip past its edge; clamp so small presets (1280x800) and high DPI scaling
    // can never push a dialog off-screen. Note layout.board.w is the square board's own
    // size (often much smaller, since it's also bounded by available height) and is not
    // the right bound here.
    const auto dialogWidth = [&layout](float desired) {
        return std::min(desired, static_cast<float>(layout.splitter.x) - 32.0f);
    };
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4{theme.panel.r / 255.0f, theme.panel.g / 255.0f, theme.panel.b / 255.0f, 1.0f});
    if (ImGui::BeginMainMenuBar())
    {
        if (ImGui::BeginMenu("File"))
        {
            if (ImGui::MenuItem("New Game"))
                a.confirmAction = ConfirmAction::NewGame;
            if (ImGui::MenuItem("Save Game (PGN)"))
                handlePanelAction(a, PanelAction::Save);
            if (ImGui::MenuItem("Load Game (PGN)"))
            {
                scanPgnLibrary(a);
                a.pgnLibrary = true;
            }
            if (a.hasRecovery && ImGui::MenuItem("Resume autosaved game"))
            {
                a.game.startClock();
                a.mainMenu = false;
                a.hasRecovery = false;
            }
            if (ImGui::MenuItem("Quit", "Alt+F4"))
                a.running = false;
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Settings"))
        {
            if (ImGui::MenuItem("Appearance and display"))
                a.openBoardSettings = true;
            ImGui::EndMenu();
        }
        ImGui::SameLine(ImGui::GetWindowWidth() - 150.0f * UiScale);
        if (ImGui::Button(a.settings.fullscreen ? "\u25a2" : "\u25a1", {34.0f * UiScale, 0.0f}))
        {
            a.settings.fullscreen = !a.settings.fullscreen;
            applyFullscreen(a);
        }
        ImGui::SameLine();
        if (ImGui::Button("\u2013", {34.0f * UiScale, 0.0f}))
            SDL_MinimizeWindow(a.window);
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{0.34f, 0.16f, 0.17f, 1.0f});
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4{0.52f, 0.21f, 0.22f, 1.0f});
        if (ImGui::Button("Exit", {48.0f * UiScale, 0.0f}))
            a.running = false;
        ImGui::PopStyleColor(2);
        ImGui::EndMainMenuBar();
    }

    if (a.mainMenu)
    {
        ImGui::SetNextWindowPos(boardCenter, ImGuiCond_Appearing, {0.5f, 0.5f});
        ImGui::SetNextWindowSize({dialogWidth(520.0f * UiScale), 0.0f}, ImGuiCond_Always);
        bool showStart = true;
        if (ImGui::Begin("Start Huffy Chess", &showStart,
                         ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize))
        {
        if (a.splashTexture && a.splashWidth > 0 && a.splashHeight > 0)
        {
            const float imageSize = std::min(360.0f, ImGui::GetContentRegionAvail().x);
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ImGui::GetContentRegionAvail().x - imageSize) * 0.5f);
            ImGui::Image(ImTextureRef{static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(a.splashTexture))},
                         {imageSize, imageSize});
            ImGui::Spacing();
        }
        ImGui::TextUnformatted("New game");
            ImGui::Separator();
            ImGui::RadioButton("Local two-player", &a.newGameMode, 0);
            ImGui::SameLine();
            ImGui::RadioButton("Computer", &a.newGameMode, 1);
            ImGui::SameLine();
            ImGui::RadioButton("LAN game", &a.newGameMode, 2);
            const auto nameField = [](const char* label, std::string& name)
            {
                char buffer[64]{};
                std::snprintf(buffer, sizeof(buffer), "%s", name.c_str());
                if (ImGui::InputText(label, buffer, sizeof(buffer)))
                    name = buffer;
            };
            if (a.newGameMode == 0)
            {
                nameField("White player", a.settings.whitePlayerName);
                nameField("Black player", a.settings.blackPlayerName);
            }
            else if (a.newGameMode == 1)
            {
                nameField("Your name", a.settings.playerName);
                const char* sides[] = {"Random", "Computer plays White", "Computer plays Black"};
                int side = a.randomComputerColor ? 0 : (a.computerSide == 1 ? 1 : 2);
                if (ImGui::Combo("Side", &side, sides, IM_ARRAYSIZE(sides)))
                {
                    a.randomComputerColor = side == 0;
                    if (!a.randomComputerColor)
                        a.computerSide = side == 1 ? 1 : 2;
                }
                const char* difficulty[] = {"Beginner", "Casual", "Club"};
                ImGui::Combo("Difficulty", &a.settings.aiDifficulty, difficulty, IM_ARRAYSIZE(difficulty));
            }
            const char* clocks[] = {"Unlimited", "1 + 0", "3 + 0", "3 + 2", "5 + 0", "5 + 3", "10 + 0", "10 + 5", "15 + 10", "30 + 0"};
            ImGui::Combo("Time control", &a.timePreset, clocks, IM_ARRAYSIZE(clocks));
            ImGui::Spacing();
            if (ImGui::Button(a.newGameMode == 2 ? "Configure LAN game" : "Start game", {170.0f * UiScale, 0.0f}))
            {
                if (a.newGameMode == 2)
                {
                    a.computerSide = 0;
                    a.mainMenu = false;
                    a.lanMenu = true;
                    startDiscovery(a);
                }
                else
                {
                    a.computerSide = a.newGameMode == 0 ? 0 : (a.randomComputerColor ? randomComputerSide() : a.computerSide);
                    resetGame(a);
                    a.hasRecovery = false;
                    a.mainMenu = false;
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Appearance", {100.0f * UiScale, 0.0f}))
            {
                a.mainMenu = false;
                a.openBoardSettings = true;
            }
            ImGui::End();
        }
        if (!showStart)
            a.mainMenu = false;
    }

    ImGui::SetNextWindowPos({0.0f, static_cast<float>(layout.toolbar.y)});
    ImGui::SetNextWindowSize({static_cast<float>(layout.toolbar.w), static_cast<float>(layout.toolbar.h)});
    ImGui::Begin("##toolbar", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_HeaderActive), "HUFFY");
    ImGui::SameLine();
    ImGui::TextDisabled("CHESS");
    ImGui::SameLine(0.0f, 20.0f);
    if (iconButton("toolbar_new", ActionIcon::NewGame, "New game"))
        a.confirmAction = ConfirmAction::NewGame;
    ImGui::SameLine();
    if (iconButton("toolbar_undo", ActionIcon::Undo, "Undo move", !networkGame(a) && !a.game.history().empty()))
        handlePanelAction(a, PanelAction::Undo);
    ImGui::End();

    ImGui::SetNextWindowPos({0.0f, static_cast<float>(layout.status.y)});
    ImGui::SetNextWindowSize({static_cast<float>(layout.status.w), static_cast<float>(layout.status.h)});
    ImGui::Begin("##status", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    const std::string mode = networkGame(a) ? "LAN game" : a.computerSide ? "Computer game" : "Local game";
    ImGui::TextDisabled("%s  |  %s  |  %s %s / %s %s", gameStatusText(a.game).c_str(), mode.c_str(),
                        whitePlayerLabel(a).c_str(), clockText(a.game.clocks().white).c_str(), blackPlayerLabel(a).c_str(),
                        clockText(a.game.clocks().black).c_str());
    if (a.toastUntil > SDL_GetTicks())
    {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4{0.47f, 0.77f, 0.6f, 1.0f}, "  \u2022  %s", a.toast.c_str());
    }
    ImGui::End();

    if (a.game.status() != GameStatus::InProgress && !a.replayMode && !a.mainMenu)
    {
        ImGui::SetNextWindowPos(boardCenter, ImGuiCond_Always, {0.5f, 0.5f});
        ImGui::SetNextWindowSize({dialogWidth(300.0f * UiScale), 0.0f}, ImGuiCond_Always);
        ImGui::Begin("##game_result", nullptr,
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                         ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::TextUnformatted("Game over");
        ImGui::Separator();
        ImGui::TextWrapped("%s", gameStatusText(a.game).c_str());
        ImGui::Spacing();
        if (ImGui::Button("Choose new game", {-1.0f, 0.0f}))
            openNewGameSetup(a);
        ImGui::End();
    }

    ImGui::SetNextWindowPos({static_cast<float>(layout.dock.x), static_cast<float>(layout.dock.y)});
    ImGui::SetNextWindowSize({static_cast<float>(layout.dock.w), static_cast<float>(layout.dock.h)});
    ImGui::Begin("##sidebar", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_Text), "GAME");
    ImGui::TextDisabled("%s", gameStatusText(a.game).c_str());
    {
        const std::string mode = networkGame(a) ? "LAN game"
                                  : a.computerSide ? ("Computer game \u00b7 " + difficultyName(a.settings.aiDifficulty))
                                                   : "Local game \u00b7 2 players";
        ImGui::TextColored(ImVec4{0.78f, 0.6f, 0.38f, 1.0f}, "%s", mode.c_str());
        const float modeTextWidth = ImGui::CalcTextSize(mode.c_str()).x;
        const float changeButtonSpace = 66.0f * UiScale;
        if (ImGui::GetWindowWidth() - modeTextWidth > changeButtonSpace + 16.0f * UiScale)
            ImGui::SameLine(ImGui::GetWindowWidth() - changeButtonSpace);
        if (ImGui::SmallButton("Change"))
            openNewGameSetup(a);
    }
    const auto clocks = a.game.clocks();
    if (ImGui::BeginTable("players", 3, ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_NoSavedSettings))
    {
        const float sideColumnWidth = ImGui::CalcTextSize("WHITE").x + 8.0f * UiScale;
        const float clockColumnWidth = ImGui::CalcTextSize("Unlimited").x + 8.0f * UiScale;
        ImGui::TableSetupColumn("side", ImGuiTableColumnFlags_WidthFixed, sideColumnWidth);
        ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("clock", ImGuiTableColumnFlags_WidthFixed, clockColumnWidth);
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextDisabled("WHITE");
        ImGui::TableSetColumnIndex(1);
        ImGui::TextUnformatted(whitePlayerLabel(a).c_str());
        ImGui::TableSetColumnIndex(2);
        ImGui::Text("%s", clockText(clocks.white).c_str());
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextDisabled("BLACK");
        ImGui::TableSetColumnIndex(1);
        ImGui::TextUnformatted(blackPlayerLabel(a).c_str());
        ImGui::TableSetColumnIndex(2);
        ImGui::Text("%s", clockText(clocks.black).c_str());
        ImGui::EndTable();
    }
    ImGui::TextDisabled("Board actions");
    if (ImGui::Button(a.flipped ? "\u21c4 Unflip board" : "\u21c4 Flip board", {-1.0f, 0.0f}))
        handlePanelAction(a, PanelAction::Flip);
    ImGui::BeginDisabled(a.game.status() != GameStatus::InProgress);
    const float halfWidth = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    if (ImGui::Button(networkGame(a) ? "Offer draw" : "Agree draw", {halfWidth, 0.0f}))
        handlePanelAction(a, PanelAction::Draw);
    ImGui::SameLine();
    if (ImGui::Button("Resign", {halfWidth, 0.0f}))
        a.confirmAction = ConfirmAction::Resign;
    ImGui::EndDisabled();
    if (!a.game.history().empty())
    {
        ImGui::Separator();
        ImGui::TextDisabled("Game review");
        if (iconButton("review_toggle", ActionIcon::Review, a.replayMode ? "Return to live board" : "Review game"))
            handlePanelAction(a, PanelAction::Replay);
        ImGui::SameLine(0.0f, 2.0f);
        const bool canReview = a.replayMode;
        if (iconButton("review_first", ActionIcon::First, "Beginning", canReview && a.replayPly > 0))
            handlePanelAction(a, PanelAction::First);
        ImGui::SameLine(0.0f, 2.0f);
        if (iconButton("review_previous", ActionIcon::Previous, "Previous move", canReview && a.replayPly > 0))
            handlePanelAction(a, PanelAction::Previous);
        ImGui::SameLine(0.0f, 2.0f);
        if (iconButton("review_next", ActionIcon::Next, "Next move", canReview && a.replayPly < a.game.history().size()))
            handlePanelAction(a, PanelAction::Next);
        ImGui::SameLine(0.0f, 2.0f);
        if (iconButton("review_last", ActionIcon::Last, "Final position", canReview && a.replayPly < a.game.history().size()))
            handlePanelAction(a, PanelAction::Last);
        if (a.replayMode)
            ImGui::TextDisabled("Ply %zu of %zu", a.replayPly, a.game.history().size());
    }
    ImGui::Separator();
    ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_Text), "MOVE LIST");
    // Size the move list to its actual content (so an empty or short game
    // doesn't leave a big empty box), but never beyond the space left over
    // after the collapsible engine section below it: just its header row
    // when collapsed, or enough for the evaluation/PV/controls when open.
    const float moveRowHeight = ImGui::GetTextLineHeightWithSpacing();
    const float movesContentHeight =
        moveRowHeight * 1.6f + std::ceil(a.game.history().size() / 2.0f) * moveRowHeight + 8.0f * UiScale;
    const float reservedBelow = a.engineSectionOpen ? 290.0f : 48.0f;
    const float movesMaxHeight = std::max(80.0f * UiScale, ImGui::GetContentRegionAvail().y - reservedBelow);
    const float movesHeight = std::clamp(movesContentHeight, 80.0f * UiScale, movesMaxHeight);
    if (ImGui::BeginChild("moves", {0.0f, movesHeight}, true))
    {
        if (ImGui::BeginTable("moves_table", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY))
        {
            ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 34.0f);
            ImGui::TableSetupColumn("White");
            ImGui::TableSetupColumn("Black");
            ImGui::TableHeadersRow();
            if (MonoUiFont)
                ImGui::PushFont(MonoUiFont);
            const auto& moves = a.game.history();
            for (std::size_t i = 0; i < moves.size(); i += 2)
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::Text("%zu", i / 2 + 1);
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(moves[i].san.c_str());
                ImGui::TableSetColumnIndex(2);
                if (i + 1 < moves.size())
                    ImGui::TextUnformatted(moves[i + 1].san.c_str());
            }
            if (MonoUiFont)
                ImGui::PopFont();
            ImGui::EndTable();
        }
    }
    ImGui::EndChild();
    ImGui::Separator();
    if (ImGui::ArrowButton("##engineToggle", a.engineSectionOpen ? ImGuiDir_Down : ImGuiDir_Right))
        a.engineSectionOpen = !a.engineSectionOpen;
    ImGui::SameLine();
    ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_Text), "ENGINE");
    if (a.engineSectionOpen)
    {
    const bool analysisAllowed = a.replayMode || a.game.status() != GameStatus::InProgress;
    if (!analysisAllowed)
    {
        ImGui::TextDisabled("Available in game review");
        ImGui::TextDisabled("Enter review mode or finish the game.");
    }
    else if (a.performanceReview.active)
    {
        const float fraction = a.game.history().empty()
                                   ? 0.0f
                                   : static_cast<float>(a.performanceReview.ply) / a.game.history().size();
        ImGui::TextDisabled("Reviewing both players at depth %d", PerformanceDepth);
        ImGui::ProgressBar(fraction, {-1.0f, 0.0f},
                           ("Move " + std::to_string(a.performanceReview.ply + 1) + " of " +
                            std::to_string(a.game.history().size()))
                               .c_str());
        ImGui::TextDisabled("This can take a few seconds per game.");
    }
    else if (a.performanceReview.complete)
    {
        const auto& review = a.performanceReview;
        ImGui::TextUnformatted("Performance estimate");
        ImGui::Text("White  %d", estimatedPerformanceElo(review.whiteLoss, review.whiteMoves));
        ImGui::TextDisabled("%s", performanceLabel(review.whiteLoss, review.whiteMoves));
        ImGui::Text("Black  %d", estimatedPerformanceElo(review.blackLoss, review.blackMoves));
        ImGui::TextDisabled("%s", performanceLabel(review.blackLoss, review.blackMoves));
        ImGui::TextDisabled("Heuristic estimate, not an official Elo.");
        if (ImGui::Button("Review game again", {-1.0f, 0.0f}))
            startPerformanceReview(a);
    }
    else if (a.analysisEnabled && a.stockfish.running())
    {
        ImGui::TextDisabled("Stockfish  •  continuous analysis");
        if (a.engineAnalysis)
        {
            ImGui::Text("Evaluation  %s", evaluationText(*a.engineAnalysis).c_str());
            ImGui::Text("Depth       %d", a.engineAnalysis->depth);
            ImGui::TextWrapped("Principal variation\n%s", a.engineAnalysis->principalVariation.empty()
                                                           ? "--"
                                                           : a.engineAnalysis->principalVariation.c_str());
        }
        else
            ImGui::TextDisabled("Waiting for analysis...");
        if (ImGui::Button("Stop analysis", {-1.0f, 0.0f}))
        {
            a.stockfish.stop();
            a.analysisEnabled = false;
            a.analyzedFen.clear();
        }
    }
    else if (a.stockfish.available())
    {
        ImGui::TextDisabled("Stockfish ready");
        if (ImGui::Button("Review game performance", {-1.0f, 0.0f}))
            startPerformanceReview(a);
        if (ImGui::Button("Start analysis", {-1.0f, 0.0f}))
        {
            a.engineAnalysis.reset();
            a.analyzedFen.clear();
            a.analysisEnabled = a.stockfish.start();
            if (!a.analysisEnabled)
                showToast(a, "Could not start Stockfish.");
        }
    }
    else
    {
        ImGui::TextDisabled("Engine not configured");
        if (ImGui::Button("Configure engine", {-1.0f, 0.0f}))
            a.openBoardSettings = true;
    }
    }
    ImGui::End();

    ImGui::SetNextWindowPos({static_cast<float>(layout.splitter.x), static_cast<float>(layout.splitter.y)});
    ImGui::SetNextWindowSize({static_cast<float>(layout.splitter.w), static_cast<float>(layout.splitter.h)});
    ImGui::Begin("##splitter", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::InvisibleButton("split", {static_cast<float>(layout.splitter.w), static_cast<float>(layout.splitter.h)});
    if (ImGui::IsItemActive())
    {
        int width{};
        SDL_GetWindowSize(a.window, &width, nullptr);
        a.settings.sidebarRatio = std::clamp((width - static_cast<int>(ImGui::GetIO().MousePos.x)) * 100 / width, 20, 45);
    }
    ImGui::End();

    if (a.openBoardSettings)
    {
        ImGui::OpenPopup("Appearance & Display");
        a.openBoardSettings = false;
    }
    ImGui::SetNextWindowPos(boardCenter, ImGuiCond_Appearing, {0.5f, 0.5f});
    if (ImGui::BeginPopupModal("Appearance & Display", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        const char* applicationThemes[] = {"Dark", "Light", "Classic", "Nord", "Solarized Dark"};
        if (ImGui::Combo("Application theme", &a.settings.applicationTheme, applicationThemes, IM_ARRAYSIZE(applicationThemes)))
            applyApplicationTheme(a);
        const char* themes[] = {"Green Tournament", "Classic Wood", "Blue Slate", "Cool Gray", "Walnut", "Midnight", "Chessmaster Wood"};
        ImGui::Combo("Board theme", &a.settings.boardTheme, themes, IM_ARRAYSIZE(themes));
        char playerName[64]{};
        std::snprintf(playerName, sizeof(playerName), "%s", a.settings.playerName.c_str());
        if (ImGui::InputText("LAN display name", playerName, sizeof(playerName)))
            a.settings.playerName = playerName;
        ImGui::Checkbox("Coordinates", &a.settings.showCoordinates);
        ImGui::Checkbox("Legal move hints", &a.settings.showLegalHints);
        ImGui::Checkbox("Animate moves", &a.settings.animateMoves);
        ImGui::Checkbox("Sound", &a.settings.soundEnabled);
        char stockfishPath[512]{};
        std::snprintf(stockfishPath, sizeof(stockfishPath), "%s", a.settings.stockfishPath.c_str());
        if (ImGui::InputText("Stockfish executable", stockfishPath, sizeof(stockfishPath)))
        {
            a.settings.stockfishPath = stockfishPath;
            a.stockfish.setExecutable(a.settings.stockfishPath);
            a.engineAnalysis.reset();
            a.analysisEnabled = false;
            a.analyzedFen.clear();
        }
        ImGui::TextDisabled("Path to stockfish.exe");
        bool fullscreen = a.settings.fullscreen;
        if (ImGui::Checkbox("Fullscreen", &fullscreen))
        {
            a.settings.fullscreen = fullscreen;
            applyFullscreen(a);
        }
        if (!a.settings.fullscreen)
        {
            const char* resolutions[] = {"1280 x 800", "1366 x 768", "1600 x 900", "1920 x 1080", "2560 x 1440"};
            if (ImGui::Combo("Window size", &a.settings.displayResolution, resolutions, IM_ARRAYSIZE(resolutions)))
                applyDisplayResolution(a);
        }
        if (ImGui::Button("Close"))
            ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    if (a.lanMenu)
    {
        ImGui::OpenPopup("LAN Game");
        ImGui::SetNextWindowPos(boardCenter, ImGuiCond_Appearing, {0.5f, 0.5f});
        ImGui::SetNextWindowSize({dialogWidth(430.0f * UiScale), 0.0f}, ImGuiCond_Appearing);
        if (ImGui::BeginPopupModal("LAN Game", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextUnformatted("Host or join a local network game");
            ImGui::Separator();
            const char* clocks[] = {"Unlimited", "1 + 0", "3 + 0", "3 + 2", "5 + 0", "5 + 3", "10 + 0", "10 + 5", "15 + 10", "30 + 0"};
            ImGui::Combo("Time control", &a.timePreset, clocks, IM_ARRAYSIZE(clocks));
            if (ImGui::Button("Host game", {120.0f * UiScale, 0.0f}))
            {
                hostLanGame(a);
                ImGui::CloseCurrentPopup();
            }
            ImGui::Separator();
            char address[128]{};
            std::snprintf(address, sizeof(address), "%s", a.lanAddress.c_str());
            if (ImGui::InputText("Host address", address, sizeof(address)))
                a.lanAddress = address;
            ImGui::SameLine();
            if (ImGui::Button("Join"))
            {
                joinLanGame(a, a.lanAddress);
                if (!a.lanMenu)
                    ImGui::CloseCurrentPopup();
            }
            ImGui::Spacing();
            ImGui::TextUnformatted("Discovered hosts");
            if (ImGui::BeginChild("discovered_hosts", {0.0f, 110.0f}, true))
            {
                const auto hosts = a.discovery ? a.discovery->hosts() : std::vector<network::DiscoveredHost>{};
                if (hosts.empty())
                    ImGui::TextDisabled("Searching for LAN games...");
                for (const auto& host : hosts)
                    if (ImGui::Selectable((host.name + "  (" + host.address + ")").c_str()))
                    {
                        joinLanGame(a, host.address, host.port);
                        if (!a.lanMenu)
                            ImGui::CloseCurrentPopup();
                    }
            }
            ImGui::EndChild();
            if (ImGui::Button("Cancel"))
            {
                a.lanMenu = false;
                a.discovery.reset();
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    if (a.savePgnDialog)
    {
        ImGui::OpenPopup("Save Game (PGN)");
        ImGui::SetNextWindowPos(boardCenter, ImGuiCond_Appearing, {0.5f, 0.5f});
        ImGui::SetNextWindowSize({dialogWidth(390.0f * UiScale), 0.0f}, ImGuiCond_Appearing);
        if (ImGui::BeginPopupModal("Save Game (PGN)", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextUnformatted("Save the current game as a PGN file.");
            char fileName[260]{};
            std::snprintf(fileName, sizeof(fileName), "%s", a.pgnSaveName.c_str());
            if (ImGui::InputText("File name", fileName, sizeof(fileName), ImGuiInputTextFlags_AutoSelectAll))
                a.pgnSaveName = fileName;
            if (ImGui::Button("Save Game", {110.0f * UiScale, 0.0f}))
            {
                std::filesystem::path path{a.pgnSaveName};
                if (path.is_relative())
                    path = config::applicationDataDirectory() / path;
                if (path.extension().empty())
                    path += ".pgn";
                a.pgnSaveName = path.filename().string();
                showToast(a,
                          a.game.savePgn(path,
                                         {{"Event", "Huffy Chess Local Game"},
                                          {"White", whitePlayerLabel(a)},
                                          {"Black", blackPlayerLabel(a)}})
                              ? "Saved " + path.filename().string()
                              : "Could not save " + path.filename().string());
                a.savePgnDialog = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel", {100.0f * UiScale, 0.0f}))
            {
                a.savePgnDialog = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    if (a.pgnLibrary)
    {
        ImGui::OpenPopup("Load Game (PGN)");
        ImGui::SetNextWindowPos(boardCenter, ImGuiCond_Appearing, {0.5f, 0.5f});
        if (ImGui::BeginPopupModal("Load Game (PGN)", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            if (ImGui::BeginChild("pgn_files", {440.0f, 240.0f}, true))
            {
                if (a.pgnFiles.empty()) ImGui::TextDisabled("No .pgn files in the game folder.");
                for (const auto& file : a.pgnFiles)
                    if (ImGui::Selectable(file.filename().string().c_str()))
                    {
                        if (auto loaded = Game::loadPgn(file))
                        {
                            a.game = *loaded;
                            a.game.setAutosavePath(autosaveFileName());
                            a.game.startClock();
                            a.replayMode = false;
                            a.selected = NoSquare;
                            a.mainMenu = false;
                        }
                        a.pgnLibrary = false;
                        ImGui::CloseCurrentPopup();
                    }
            }
            ImGui::EndChild();
            if (ImGui::Button("Cancel"))
            {
                a.pgnLibrary = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    if (a.helpMenu)
    {
        ImGui::OpenPopup("Controls");
        ImGui::SetNextWindowPos(boardCenter, ImGuiCond_Appearing, {0.5f, 0.5f});
        if (ImGui::BeginPopupModal("Controls", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextUnformatted("Click or drag a piece to a highlighted destination.");
            ImGui::TextUnformatted("Right-click a square to toggle an annotation.");
            ImGui::Separator();
            ImGui::TextUnformatted("U Undo    R New game    F Flip board    S Save Game (PGN)");
            ImGui::TextUnformatted("M Start menu    Left/Right Replay    H Controls");
            if (ImGui::Button("Close")) { a.helpMenu = false; ImGui::CloseCurrentPopup(); }
            ImGui::EndPopup();
        }
    }

    if (a.confirmAction != ConfirmAction::None)
    {
        ImGui::OpenPopup("Confirm action");
        ImGui::SetNextWindowPos(boardCenter, ImGuiCond_Appearing, {0.5f, 0.5f});
        if (ImGui::BeginPopupModal("Confirm action", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            const char* prompt = a.confirmAction == ConfirmAction::Resign ? "Resign this game?"
                                 : a.confirmAction == ConfirmAction::Draw ? (a.pendingNetworkDrawOffer ? "Accept opponent's draw offer?" : "Agree to a draw?")
                                                                          : "Start a new game?";
            ImGui::TextUnformatted(prompt);
            if (ImGui::Button("Confirm", {100.0f * UiScale, 0.0f}))
            {
                const auto action = a.confirmAction;
                a.confirmAction = ConfirmAction::None;
                if (action == ConfirmAction::NewGame) openNewGameSetup(a);
                else if (action == ConfirmAction::Resign)
                {
                    if (networkGame(a)) a.lan->sendResign();
                    a.game.resign(a.game.position().sideToMove());
                    playTone(a, true);
                }
                else
                {
                    if (a.pendingNetworkDrawOffer && networkGame(a))
                        a.lan->sendDrawAccepted();
                    a.pendingNetworkDrawOffer = false;
                    a.game.agreeDraw();
                    playTone(a);
                }
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel", {100.0f * UiScale, 0.0f})) { a.confirmAction = ConfirmAction::None; ImGui::CloseCurrentPopup(); }
            ImGui::EndPopup();
        }
    }

    if (a.promotion)
    {
        ImGui::OpenPopup("Choose promotion");
        ImGui::SetNextWindowPos(boardCenter, ImGuiCond_Appearing, {0.5f, 0.5f});
        ImGui::SetNextWindowSize({dialogWidth(400.0f * UiScale), 0.0f}, ImGuiCond_Appearing);
        if (ImGui::BeginPopupModal("Choose promotion", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextUnformatted("Promote pawn to");
            ImGui::Separator();
            const std::array<PieceType, 4> choices{PieceType::Queen, PieceType::Rook, PieceType::Bishop, PieceType::Knight};
            const char* labels[] = {"Queen", "Rook", "Bishop", "Knight"};
            for (int i = 0; i < 4; ++i)
            {
                if (i) ImGui::SameLine();
                const auto piece = Piece{choices[i], a.game.position().sideToMove()};
                const auto texture = a.assets ? a.assets->texture(piece, 78) : nullptr;
                const bool selected = texture
                                          ? ImGui::ImageButton(labels[i],
                                                               ImTextureRef{static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(texture))},
                                                               {78.0f, 78.0f})
                                          : ImGui::Button(labels[i], {78.0f * UiScale, 78.0f * UiScale});
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", labels[i]);
                if (selected)
                {
                    a.promotion->promotion = choices[i];
                    submitMove(a, *a.promotion);
                    a.promotion.reset();
                    a.hint.reset();
                    a.selected = NoSquare;
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndPopup();
        }
    }
    ImGui::PopStyleColor();
}
void drawThemeMenu(App& a)
{
    SDL_Rect box{760, 180, 340, 270};
    SDL_SetRenderDrawColor(a.renderer, 28, 35, 45, 255);
    SDL_RenderFillRect(a.renderer, &box);
    SDL_SetRenderDrawColor(a.renderer, 132, 151, 173, 255);
    SDL_RenderDrawRect(a.renderer, &box);
    text(a, "Choose board theme", 782, 198, rgb(246, 214, 74));
    for (int i = 0; i < 6; ++i)
    {
        ui::Button b{{782, 230 + i * 34, 296, 29}, themeName(i), true, i == a.settings.boardTheme};
        ui::drawButton(a.renderer, a.font, b);
    }
}
void drawSettingsMenu(App& a)
{
    SDL_Rect box{760, 180, 340, 374};
    SDL_SetRenderDrawColor(a.renderer, 28, 35, 45, 255);
    SDL_RenderFillRect(a.renderer, &box);
    SDL_SetRenderDrawColor(a.renderer, 132, 151, 173, 255);
    SDL_RenderDrawRect(a.renderer, &box);
    text(a, "Local settings", 782, 198, rgb(246, 214, 74));
    ui::drawButton(a.renderer,
                   a.font,
                   {{782, 230, 296, 29},
                    a.editingPlayerName ? "Player: " + a.settings.playerName + "_" : "Player: " + a.settings.playerName,
                    true,
                    a.editingPlayerName});
    ui::drawButton(a.renderer,
                   a.font,
                   {{782, 264, 296, 29},
                    a.settings.showCoordinates ? "Coordinates: On" : "Coordinates: Off",
                    true,
                    a.settings.showCoordinates});
    ui::drawButton(a.renderer, a.font, {{782, 298, 296, 29}, difficultyName(a.settings.aiDifficulty)});
    ui::drawButton(a.renderer,
                   a.font,
                   {{782, 332, 296, 29},
                    a.settings.showLegalHints ? "Legal hints: On" : "Legal hints: Off",
                    true,
                    a.settings.showLegalHints});
    ui::drawButton(a.renderer,
                   a.font,
                   {{782, 366, 296, 29},
                    a.settings.animateMoves ? "Move animation: On" : "Move animation: Off",
                    true,
                    a.settings.animateMoves});
    ui::drawButton(
        a.renderer,
        a.font,
        {{782, 400, 296, 29}, a.settings.soundEnabled ? "Sound: On" : "Sound: Off", true, a.settings.soundEnabled});
    ui::drawButton(a.renderer,
                   a.font,
                   {{782,
                     434,
                     296,
                     29},
                    "Window resolution: " + std::string(displayResolution(a.settings.displayResolution).label)});
    ui::drawButton(a.renderer, a.font, {{782, 498, 296, 29}, "Done"});
}
SDL_Rect mainDialog(const App& a)
{
    const auto layout = workspace(a);
    const int width = std::min(430, layout.board.w - 32);
    return {(layout.board.x + layout.board.w / 2) - width / 2, layout.board.y + 44, width, 332};
}
void drawMainMenu(App& a)
{
    (void)a;
}
void drawLanMenu(App& a)
{
    SDL_Rect box{292, 132, 440, 600};
    SDL_SetRenderDrawColor(a.renderer, 28, 35, 45, 250);
    SDL_RenderFillRect(a.renderer, &box);
    SDL_SetRenderDrawColor(a.renderer, 132, 151, 173, 255);
    SDL_RenderDrawRect(a.renderer, &box);
    text(a, "LAN game", 462, 164, rgb(246, 214, 74));
    text(a, "Host: this computer is authoritative.", 336, 204, rgb(185, 198, 213));
    text(a, "Colors are randomized when the guest joins.", 336, 232, rgb(185, 198, 213));
    ui::drawButton(a.renderer, a.font, {{350, 260, 324, 34}, timeControlName(a.timePreset)});
    ui::drawButton(a.renderer, a.font, {{350, 304, 324, 42}, "Host game (port 42420)"});
    text(a, "Join an existing host", 336, 368, rgb(185, 198, 213));
    ui::drawButton(a.renderer,
                   a.font,
                   {{350, 392, 324, 38},
                    a.editingLanAddress ? "IP: " + a.lanAddress + "_" : "IP: " + a.lanAddress,
                    true,
                    a.editingLanAddress});
    ui::drawButton(a.renderer, a.font, {{350, 442, 324, 42}, "Join game"});
    text(a, "Discovered hosts", 336, 510, rgb(185, 198, 213));
    const auto hosts = a.discovery ? a.discovery->hosts() : std::vector<network::DiscoveredHost>{};
    if (hosts.empty())
        text(a, "Searching for LAN games...", 350, 540, rgb(185, 198, 213));
    for (std::size_t i = 0; i < std::min<std::size_t>(hosts.size(), 3); ++i)
        ui::drawButton(a.renderer,
                       a.font,
                       {{350, 534 + static_cast<int>(i) * 38, 324, 32},
                        hosts[i].name + " (" + hosts[i].address + ")"});
    ui::drawButton(a.renderer, a.font, {{350, 682, 324, 38}, "Back"});
}
void drawSetupMenu(App& a)
{
    SDL_Rect box{302, 126, 420, 500};
    SDL_SetRenderDrawColor(a.renderer, 28, 35, 45, 250);
    SDL_RenderFillRect(a.renderer, &box);
    SDL_SetRenderDrawColor(a.renderer, 132, 151, 173, 255);
    SDL_RenderDrawRect(a.renderer, &box);
    text(a, "New local game", 422, 160, rgb(246, 214, 74));
    const bool versusComputer = a.computerSide != 0;
    ui::drawButton(
        a.renderer,
        a.font,
        {{350, 210, 324, 38}, versusComputer ? "Opponent: Computer" : "Opponent: Local player", true, versusComputer});
    ui::drawButton(a.renderer,
                   a.font,
                   {{350, 260, 324, 38},
                    versusComputer ? (a.computerSide == 1 ? "Computer plays White" : "Computer plays Black")
                                   : "Computer color: n/a",
                    versusComputer});
    ui::drawButton(a.renderer, a.font, {{350, 310, 324, 38}, difficultyName(a.settings.aiDifficulty), versusComputer});
    ui::drawButton(a.renderer, a.font, {{350, 360, 324, 38}, timeControlName(a.timePreset)});
    ui::drawButton(a.renderer, a.font, {{350, 430, 324, 42}, "Start game"});
    ui::drawButton(a.renderer, a.font, {{350, 484, 324, 38}, "Back"});
    text(a, "Choose everything before the board opens.", 355, 555, rgb(185, 198, 213));
}
void drawMoreMenu(App& a)
{
    SDL_Rect box{760, 180, 340, 344};
    SDL_SetRenderDrawColor(a.renderer, 28, 35, 45, 255);
    SDL_RenderFillRect(a.renderer, &box);
    SDL_SetRenderDrawColor(a.renderer, 132, 151, 173, 255);
    SDL_RenderDrawRect(a.renderer, &box);
    text(a, "Game options", 782, 198, rgb(246, 214, 74));
    ui::drawButton(a.renderer,
                   a.font,
                   {{782, 230, 296, 29},
                    "Show hint",
                    a.game.status() == GameStatus::InProgress && !a.replayMode,
                    a.hint.has_value()});
    ui::drawButton(a.renderer, a.font, {{782, 264, 296, 29}, "Save PGN"});
    ui::drawButton(a.renderer, a.font, {{782, 298, 296, 29}, "Load PGN"});
    ui::drawButton(a.renderer, a.font, {{782, 332, 296, 29}, "Resign", a.game.status() == GameStatus::InProgress});
    ui::drawButton(a.renderer, a.font, {{782, 366, 296, 29}, "Offer draw", a.game.status() == GameStatus::InProgress});
    ui::drawButton(a.renderer, a.font, {{782, 400, 296, 29}, "Board theme: " + themeName(a.settings.boardTheme)});
    ui::drawButton(a.renderer, a.font, {{782, 434, 296, 29}, "Settings"});
}
void drawPgnLibrary(App& a)
{
    SDL_Rect box{722, 126, 378, 430};
    SDL_SetRenderDrawColor(a.renderer, 28, 35, 45, 255);
    SDL_RenderFillRect(a.renderer, &box);
    SDL_SetRenderDrawColor(a.renderer, 132, 151, 173, 255);
    SDL_RenderDrawRect(a.renderer, &box);
    text(a, "Load saved PGN", 746, 146, rgb(246, 214, 74));
    if (a.pgnFiles.empty())
        text(a, "No .pgn files in the game folder", 746, 190);
    for (size_t i = 0; i < a.pgnFiles.size() && i < 9; ++i)
    {
        ui::drawButton(a.renderer, a.font, {{746, 180 + int(i) * 35, 330, 29}, a.pgnFiles[i].filename().string()});
    }
    ui::drawButton(a.renderer, a.font, {{746, 510, 330, 29}, "Cancel"});
}
void drawHelpMenu(App& a)
{
    SDL_Rect box{258, 154, 604, 430};
    SDL_SetRenderDrawColor(a.renderer, 28, 35, 45, 250);
    SDL_RenderFillRect(a.renderer, &box);
    SDL_SetRenderDrawColor(a.renderer, 132, 151, 173, 255);
    SDL_RenderDrawRect(a.renderer, &box);
    text(a, "Controls", 510, 185, rgb(246, 214, 74));
    text(a, "Click or drag a piece to a highlighted destination.", 290, 232);
    text(a, "Right-click a square: toggle a red annotation.", 290, 266);
    text(a, "U undo   R new game   F flip board   S save PGN", 290, 310);
    text(a, "M main menu   Left/Right replay moves   H controls", 290, 344);
    text(a, "Esc closes this panel (or exits if nothing is open).", 290, 378);
    ui::drawButton(a.renderer, a.font, {{440, 470, 240, 38}, "Close"});
}
void drawConfirmation(App& a)
{
    if (a.confirmAction == ConfirmAction::None)
        return;
    const char* prompt = a.confirmAction == ConfirmAction::Resign ? "Resign this game?"
                         : a.confirmAction == ConfirmAction::Draw ? "Agree to a draw?"
                                                                  : "Start a new game?";
    SDL_Rect box{342, 296, 340, 180};
    SDL_SetRenderDrawColor(a.renderer, 28, 35, 45, 250);
    SDL_RenderFillRect(a.renderer, &box);
    SDL_SetRenderDrawColor(a.renderer, 197, 145, 72, 255);
    SDL_RenderDrawRect(a.renderer, &box);
    text(a, prompt, 398, 326, rgb(246, 214, 74));
    ui::drawButton(a.renderer, a.font, {{370, 392, 132, 38}, "Confirm"});
    ui::drawButton(a.renderer, a.font, {{522, 392, 132, 38}, "Cancel"});
}
struct CapturedPieces
{
    std::vector<PieceType> byWhite; // black pieces White has captured
    std::vector<PieceType> byBlack; // white pieces Black has captured
};

int pieceValue(PieceType type)
{
    switch (type)
    {
        case PieceType::Pawn:
            return 1;
        case PieceType::Knight:
        case PieceType::Bishop:
            return 3;
        case PieceType::Rook:
            return 5;
        case PieceType::Queen:
            return 9;
        default:
            return 0;
    }
}

CapturedPieces computeCaptured(const Game& game)
{
    CapturedPieces result;
    for (const auto& gm : game.history())
    {
        if (!(gm.move.flags & Capture))
            continue;
        int square = gm.move.to;
        if (gm.move.flags & EnPassant)
            square = gm.move.to + (gm.undo.sideToMove == Color::White ? -8 : 8);
        const Piece captured = gm.undo.board[square];
        if (captured.type == PieceType::None)
            continue;
        if (gm.undo.sideToMove == Color::White)
            result.byWhite.push_back(captured.type);
        else
            result.byBlack.push_back(captured.type);
    }
    auto byValueDesc = [](PieceType x, PieceType y) { return pieceValue(x) > pieceValue(y); };
    std::sort(result.byWhite.begin(), result.byWhite.end(), byValueDesc);
    std::sort(result.byBlack.begin(), result.byBlack.end(), byValueDesc);
    return result;
}

void drawCapturedTrays(App& a)
{
    if (!a.assets)
        return;
    // Positioned from the unzoomed layout (not workspace(a)'s zoomed board
    // rect), so these strips stay put and stay full-width regardless of the
    // board's current zoom level.
    int winW{}, winH{};
    SDL_GetWindowSize(a.window, &winW, &winH);
    const auto layout = ui::workspaceLayout(winW, winH, a.settings.sidebarRatio, UiScale);
    const int frame = ui::boardFrameMargin(UiScale);
    const int boardTop = layout.board.y - frame;
    const int boardBottom = layout.board.y + layout.board.h + frame;
    const int stripLeft = 0;
    const int stripWidth = layout.splitter.x;
    const auto captured = computeCaptured(a.game);
    const bool whiteAtBottom = !a.flipped;
    const auto& bottomPieces = whiteAtBottom ? captured.byWhite : captured.byBlack;
    const auto& topPieces = whiteAtBottom ? captured.byBlack : captured.byWhite;
    const Color bottomColor = whiteAtBottom ? Color::White : Color::Black;
    const Color topColor = whiteAtBottom ? Color::Black : Color::White;
    int bottomValue = 0;
    for (auto type : bottomPieces)
        bottomValue += pieceValue(type);
    int topValue = 0;
    for (auto type : topPieces)
        topValue += pieceValue(type);
    const int iconSize = std::max(16, ui::capturedTrayHeight(UiScale) - 10);
    const int step = iconSize * 7 / 10;
    const int stripPad = std::max(2, static_cast<int>(4 * UiScale));
    auto drawTray = [&](const std::vector<PieceType>& pieces, Color color, int lead, int y)
    {
        const SDL_Rect strip{stripLeft, y - stripPad, stripWidth, iconSize + stripPad * 2};
        SDL_SetRenderDrawBlendMode(a.renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(a.renderer, 128, 128, 126, 36);
        SDL_RenderFillRect(a.renderer, &strip);
        const int startX = layout.board.x - frame + 4;
        if (!pieces.empty())
        {
            // One light backdrop behind the whole row of icons (rather than a
            // chip per icon, which overlapped messily) so a black piece still
            // reads clearly against this dark theme.
            const int clusterWidth = static_cast<int>(pieces.size() - 1) * step + iconSize;
            const SDL_Rect cluster{startX - 3, y - 3, clusterWidth + 6, iconSize + 6};
            SDL_SetRenderDrawColor(a.renderer, 214, 210, 200, 130);
            SDL_RenderFillRect(a.renderer, &cluster);
        }
        int x = startX;
        for (auto type : pieces)
        {
            if (auto* tex = a.assets->texture(Piece{type, color}, iconSize))
            {
                SDL_Rect dest{x, y, iconSize, iconSize};
                SDL_RenderCopy(a.renderer, tex, nullptr, &dest);
            }
            x += step;
        }
        if (lead > 0)
            text(a, "+" + std::to_string(lead), x + 6, y + iconSize / 2 - 8, rgb(196, 168, 110));
    };
    const int topGap = boardTop - (layout.toolbar.y + layout.toolbar.h);
    const int topY = layout.toolbar.y + layout.toolbar.h + std::max(0, (topGap - iconSize) / 2);
    drawTray(topPieces, topColor, topValue > bottomValue ? topValue - bottomValue : 0, topY);
    const int bottomGap = layout.status.y - boardBottom;
    const int bottomY = boardBottom + std::max(0, (bottomGap - iconSize) / 2);
    drawTray(bottomPieces, bottomColor, bottomValue > topValue ? bottomValue - topValue : 0, bottomY);
}

void paintBoardContents(App& a)
{
    const auto layout = workspace(a);
    const int squareSize = layout.board.w / 8;
    Position position = displayedPosition(a);
    const auto& desktop = ui::desktopTheme();
    SDL_SetRenderDrawBlendMode(a.renderer, SDL_BLENDMODE_BLEND);
    // Layered picture-frame mat around the board: a wood-toned outer band, a
    // lighter beveled highlight ring, and a thin brass inlay against the
    // squares, evoking a carved wooden board cabinet. The workspace layout
    // reserves exactly ui::boardFrameMargin() of space for this, so the two
    // must stay in sync.
    const auto lighten = [](SDL_Color c, float factor)
    {
        return SDL_Color{Uint8(std::min(255.0f, c.r * factor)), Uint8(std::min(255.0f, c.g * factor)),
                         Uint8(std::min(255.0f, c.b * factor)), 255};
    };
    const auto frameRect = [&](int m)
    { return SDL_Rect{layout.board.x - m, layout.board.y - m, layout.board.w + m * 2, layout.board.h + m * 2}; };
    const int frame = ui::boardFrameMargin(UiScale);
    const int bevelMargin = std::max(4, frame - static_cast<int>(8 * UiScale));
    const int brassMargin = std::max(2, static_cast<int>(4 * UiScale));
    SDL_Rect outerFrame = frameRect(frame);
    SDL_SetRenderDrawColor(a.renderer, desktop.panelAlternate.r, desktop.panelAlternate.g, desktop.panelAlternate.b, 255);
    SDL_RenderFillRect(a.renderer, &outerFrame);
    auto bevelColor = lighten(desktop.panelAlternate, 1.45f);
    SDL_Rect bevelFrame = frameRect(bevelMargin);
    SDL_SetRenderDrawColor(a.renderer, bevelColor.r, bevelColor.g, bevelColor.b, 255);
    SDL_RenderFillRect(a.renderer, &bevelFrame);
    SDL_Rect brassFrame = frameRect(brassMargin);
    SDL_SetRenderDrawColor(a.renderer, desktop.selection.r, desktop.selection.g, desktop.selection.b, 255);
    SDL_RenderFillRect(a.renderer, &brassFrame);
    SDL_SetRenderDrawColor(a.renderer, 0, 0, 0, 110);
    SDL_RenderDrawRect(a.renderer, &outerFrame);
    SDL_SetRenderDrawColor(a.renderer, 0, 0, 0, 70);
    SDL_Rect boardShadow{layout.board.x + 4, layout.board.y + 5, layout.board.w, layout.board.h};
    SDL_RenderFillRect(a.renderer, &boardShadow);
    const auto& history = a.game.history();
    if (!a.replayMode && !history.empty() && a.assets && history.size() != a.animation.historySize)
        a.animation = {history.size(), history.back().move, SDL_GetTicks()};
    const bool animating =
        a.settings.animateMoves && !a.replayMode && !history.empty() && SDL_GetTicks() - a.animation.started < 170;
    for (int square = 0; square < 64; ++square)
    {
        auto rect = squareRect(a, square);
        auto color = squareColor(a, square);
        SDL_SetRenderDrawColor(a.renderer, color.r, color.g, color.b, 255);
        SDL_RenderFillRect(a.renderer, &rect);
    }
    if (!a.replayMode && !a.game.history().empty())
        for (int square : {a.game.history().back().move.from, a.game.history().back().move.to})
        {
            auto rect = squareRect(a, square);
            SDL_SetRenderDrawColor(a.renderer, 226, 170, 60, 110);
            SDL_RenderFillRect(a.renderer, &rect);
        }
    if (a.hint && !a.replayMode)
        for (int square : {a.hint->from, a.hint->to})
        {
            auto rect = squareRect(a, square);
            circleOutline(a.renderer, rect.x + squareSize / 2, rect.y + squareSize / 2, squareSize * 2 / 5, rgb(75, 174, 238));
        }
    if (position.inCheck(position.sideToMove()))
        for (int square = 0; square < 64; ++square)
        {
            auto piece = position.at(square);
            if (piece.type == PieceType::King && piece.color == position.sideToMove())
            {
                auto rect = squareRect(a, square);
                SDL_SetRenderDrawColor(a.renderer, 204, 48, 48, 210);
                SDL_RenderFillRect(a.renderer, &rect);
                break;
            }
        }
    for (int square = 0; square < 64; ++square)
        if (a.markedSquares[square])
        {
            auto rect = squareRect(a, square);
            circleOutline(a.renderer, rect.x + squareSize / 2, rect.y + squareSize / 2, squareSize / 3, rgb(230, 76, 76));
        }
    if (a.settings.showCoordinates)
        for (int i = 0; i < 8; ++i)
        {
            int file = a.flipped ? 7 - i : i, rank = a.flipped ? i : 7 - i;
            text(a,
                 std::string(1, char('a' + file)),
                 layout.board.x + i * squareSize + 4,
                 layout.board.y + layout.board.h - 20,
                 rgb(54, 58, 62));
            text(a, std::to_string(rank + 1), layout.board.x + 5, layout.board.y + i * squareSize + 4, rgb(54, 58, 62));
        }
    for (int square = 0; square < 64; ++square)
    {
        auto rect = squareRect(a, square);
        if (square == a.selected)
        {
            SDL_SetRenderDrawColor(a.renderer, 246, 214, 74, 170);
            SDL_RenderFillRect(a.renderer, &rect);
        }
        if (a.settings.showLegalHints)
            for (auto move : a.legal)
                if (move.from == a.selected && move.to == square)
                    fillCircle(a.renderer, rect.x + squareSize / 2, rect.y + squareSize / 2, squareSize / 8, rgb(55, 115, 190));
        if (!animating || square != a.animation.move.to)
            drawPiece(a, rect, position.at(square));
    }
    if (animating)
    {
        auto from = squareRect(a, a.animation.move.from), to = squareRect(a, a.animation.move.to);
        float t = float(SDL_GetTicks() - a.animation.started) / 170.0F;
        SDL_Rect current{int(from.x + (to.x - from.x) * t), int(from.y + (to.y - from.y) * t), squareSize, squareSize};
        if (auto texture = a.assets->texture(a.game.position().at(a.animation.move.to), squareSize))
            SDL_RenderCopy(a.renderer, texture, nullptr, &current);
    }
}
void drawBoard(App& a)
{
    if (!a.flipAnimation.active)
    {
        paintBoardContents(a);
        return;
    }
    const Uint32 elapsed = SDL_GetTicks() - a.flipAnimation.started;
    if (elapsed >= FlipAnimationDuration)
    {
        a.flipAnimation.active = false;
        a.flipped = !a.flipped;
        paintBoardContents(a);
        return;
    }
    const float t = elapsed / float(FlipAnimationDuration);
    int winW{}, winH{};
    SDL_GetWindowSize(a.window, &winW, &winH);
    if (!a.flipTexture || a.flipTextureW != winW || a.flipTextureH != winH)
    {
        if (a.flipTexture)
            SDL_DestroyTexture(a.flipTexture);
        a.flipTexture = SDL_CreateTexture(a.renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, winW, winH);
        if (a.flipTexture)
            SDL_SetTextureBlendMode(a.flipTexture, SDL_BLENDMODE_BLEND);
        a.flipTextureW = winW;
        a.flipTextureH = winH;
    }
    if (!a.flipTexture)
    {
        paintBoardContents(a);
        return;
    }
    const auto layout = workspace(a);
    const int frame = ui::boardFrameMargin(UiScale);
    const SDL_Rect outerFrame{layout.board.x - frame, layout.board.y - frame, layout.board.w + frame * 2,
                              layout.board.h + frame * 2};
    SDL_SetRenderTarget(a.renderer, a.flipTexture);
    SDL_SetRenderDrawBlendMode(a.renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(a.renderer, 0, 0, 0, 0);
    SDL_RenderClear(a.renderer);
    paintBoardContents(a);
    SDL_SetRenderTarget(a.renderer, nullptr);
    // Spin the board flat, like a turntable seen from above: rotate a half
    // turn while easing out to a smaller size and back, so the board's
    // corners never swing past the space it normally occupies.
    constexpr float Pi = 3.14159265f;
    const float angleDegrees = 180.0f * t;
    const float zoomOut = 0.3f * std::sin(Pi * t);
    const float scale = 1.0f - zoomOut;
    const int destW = std::max(2, static_cast<int>(outerFrame.w * scale));
    const int destH = std::max(2, static_cast<int>(outerFrame.h * scale));
    const SDL_Rect dest{outerFrame.x + (outerFrame.w - destW) / 2, outerFrame.y + (outerFrame.h - destH) / 2, destW,
                        destH};
    SDL_SetRenderDrawBlendMode(a.renderer, SDL_BLENDMODE_BLEND);
    SDL_RenderCopyEx(a.renderer, a.flipTexture, &outerFrame, &dest, angleDegrees, nullptr, SDL_FLIP_NONE);
}
void processLan(App& a)
{
    if (!a.lan)
        return;
    while (auto event = a.lan->poll())
    {
        switch (event->type)
        {
            case network::EventType::Config:
                try
                {
                    a.timePreset = std::clamp(std::stoi(event->value), 0, 9);
                    resetGame(a);
                    a.game.pauseClock();
                }
                catch (...)
                {
                    showToast(a, "Invalid LAN time control.");
                }
                break;
            case network::EventType::Connected:
                if (a.lan->isHost())
                    a.lanSide = a.hostPlaysWhite ? 0 : 1;
                else
                    a.lanSide = event->value.find("white") != std::string::npos ? 0 : 1;
                if (a.lanSide == 0)
                    a.lanWhitePlayerName = a.settings.playerName;
                else
                    a.lanBlackPlayerName = a.settings.playerName;
                a.flipped = a.lanSide == 1;
                a.game.startClock();
                showToast(a, event->value);
                break;
            case network::EventType::PlayerName:
            {
                const auto divider = event->value.find('|');
                if (divider == std::string::npos || event->value.size() <= divider + 1)
                {
                    showToast(a, "Invalid LAN player name.");
                    break;
                }
                const auto color = event->value.substr(0, divider);
                const auto name = event->value.substr(divider + 1);
                if (color == "white")
                    a.lanWhitePlayerName = name;
                else if (color == "black")
                    a.lanBlackPlayerName = name;
                else
                    showToast(a, "Invalid LAN player color.");
                break;
            }
            case network::EventType::MoveRequest:
                if (a.lan->isHost())
                {
                    const bool guestTurn = static_cast<int>(a.game.position().sideToMove()) != (a.hostPlaysWhite ? 0 : 1);
                    if (guestTurn)
                        if (auto move = Move::fromUci(event->value))
                            if (a.game.submitMove(*move))
                            {
                                a.lan->sendAcceptedMove(move->uci());
                                playMoveOutcome(a, false);
                                break;
                            }
                    a.lan->sendMoveRejected("Move rejected by host.");
                }
                break;
            case network::EventType::MoveAccepted:
                if (!a.lan->isHost())
                    if (auto move = Move::fromUci(event->value))
                    {
                        if (a.game.submitMove(*move))
                            playMoveOutcome(a, false);
                    }
                break;
            case network::EventType::MoveRejected:
                if (!a.lan->isHost())
                    showToast(a, event->value.empty() ? "Move rejected by host." : event->value);
                break;
            case network::EventType::ClockSync:
                if (!a.lan->isHost() && !applyClockSync(a.game, event->value))
                    showToast(a, "Invalid clock update from host.");
                break;
            case network::EventType::DrawOffer:
                a.pendingNetworkDrawOffer = true;
                a.confirmAction = ConfirmAction::Draw;
                break;
            case network::EventType::DrawAccepted:
                a.pendingNetworkDrawOffer = false;
                a.game.agreeDraw();
                showToast(a, "Draw accepted.");
                break;
            case network::EventType::Resign:
                if (a.lanSide >= 0)
                    a.game.resign(opposite(static_cast<Color>(a.lanSide)));
                showToast(a, "Opponent resigned.");
                break;
            case network::EventType::Error:
                showToast(a, event->value);
                break;
            case network::EventType::Disconnected:
                showToast(a, "LAN peer disconnected.");
                break;
        }
    }
}
void drawBackgroundGrid(App& a)
{
    const auto layout = workspace(a);
    const auto& desktop = ui::desktopTheme();
    int width{}, height{};
    SDL_GetWindowSize(a.window, &width, &height);
    const int top = layout.toolbar.y + layout.toolbar.h;
    const int bottom = layout.status.y;
    const int spacing = std::max(8, static_cast<int>(28 * UiScale));
    const int majorEvery = 4;
    SDL_SetRenderDrawBlendMode(a.renderer, SDL_BLENDMODE_BLEND);
    int col = 0;
    for (int x = spacing; x < width; x += spacing, ++col)
    {
        const bool major = col % majorEvery == majorEvery - 1;
        SDL_SetRenderDrawColor(a.renderer, desktop.separator.r, desktop.separator.g, desktop.separator.b, major ? 150 : 80);
        SDL_RenderDrawLine(a.renderer, x, top, x, bottom);
    }
    int row = 0;
    for (int y = top + spacing; y < bottom; y += spacing, ++row)
    {
        const bool major = row % majorEvery == majorEvery - 1;
        SDL_SetRenderDrawColor(a.renderer, desktop.separator.r, desktop.separator.g, desktop.separator.b, major ? 150 : 80);
        SDL_RenderDrawLine(a.renderer, 0, y, width, y);
    }
}
void draw(App& a)
{
    processLan(a);
    if (!a.mainMenu && !a.setupMenu && !a.lanMenu && !a.helpMenu && a.confirmAction == ConfirmAction::None)
    {
        const bool hostControlsClock = !networkGame(a) || a.lan->isHost();
        if (hostControlsClock)
        {
            a.game.tick();
            if (networkGame(a) && SDL_GetTicks() - a.lastClockSync >= 250)
            {
                a.lan->sendClockSync(clockSyncText(a.game));
                a.lastClockSync = SDL_GetTicks();
            }
        }
        maybeComputerMove(a);
    }
    if (a.performanceReview.active)
        updatePerformanceReview(a);
    else
        updateAnalysis(a);
    const auto& desktop = ui::desktopTheme();
    SDL_SetRenderDrawColor(a.renderer, desktop.window.r, desktop.window.g, desktop.window.b, desktop.window.a);
    SDL_RenderClear(a.renderer);
    drawBackgroundGrid(a);
    drawBoard(a);
    drawCapturedTrays(a);
    drawImGuiWorkspace(a);
    updateMenuHoverSound(a);
    ImGui::Render();
    ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), a.renderer);
    SDL_RenderPresent(a.renderer);
}

void selectSquare(App& a, int square)
{
    if (computerTurn(a))
        return;
    auto piece = a.game.position().at(square);
    if (piece.type != PieceType::None && piece.color == a.game.position().sideToMove())
    {
        a.selected = square;
        auto position = a.game.position();
        a.legal = position.legalMoves();
    }
}
void showToast(App& a, std::string message)
{
    a.toast = std::move(message);
    a.toastUntil = SDL_GetTicks() + 2600;
}
void handlePanelAction(App& a, PanelAction action)
{
    if (networkGame(a) && (action == PanelAction::Computer || action == PanelAction::Time ||
                           action == PanelAction::Undo || action == PanelAction::Restart))
        return;
    switch (action)
    {
        case PanelAction::Computer:
            a.computerSide = (a.computerSide + 1) % 3;
            resetGame(a);
            break;
        case PanelAction::Hint:
            updateAi(a);
            a.hint = a.ai.chooseMove(a.game.position());
            a.moreMenu = false;
            break;
        case PanelAction::Theme:
            a.openBoardSettings = true;
            break;
        case PanelAction::Time:
            a.timePreset = (a.timePreset + 1) % 10;
            resetGame(a);
            break;
        case PanelAction::Undo:
            if (a.computerSide != 0 && a.game.history().size() >= 2)
            {
                a.game.undo();
                a.game.undo();
            }
            else
                a.game.undo();
            a.aiMoveDue.reset();
            a.selected = NoSquare;
            a.replayMode = false;
            a.hint.reset();
            break;
        case PanelAction::Restart:
            if (a.game.history().empty())
                resetGame(a);
            else
                a.confirmAction = ConfirmAction::NewGame;
            break;
        case PanelAction::Flip:
            a.flipAnimation = {true, SDL_GetTicks()};
            break;
        case PanelAction::More:
            a.moreMenu = false;
            break;
        case PanelAction::Replay:
            a.replayMode = !a.replayMode;
            a.replayPly = a.game.history().size();
            a.selected = NoSquare;
            a.hint.reset();
            break;
        case PanelAction::Save:
            a.savePgnDialog = true;
            a.moreMenu = false;
            break;
        case PanelAction::Load:
            scanPgnLibrary(a);
            a.pgnLibrary = true;
            a.moreMenu = false;
            break;
        case PanelAction::Resign:
            a.confirmAction = ConfirmAction::Resign;
            a.moreMenu = false;
            break;
        case PanelAction::Draw:
            if (networkGame(a))
            {
                a.lan->sendDrawOffer();
                showToast(a, "Draw offer sent.");
            }
            else
                a.confirmAction = ConfirmAction::Draw;
            a.moreMenu = false;
            break;
        case PanelAction::Settings:
            a.openBoardSettings = true;
            a.moreMenu = false;
            break;
        case PanelAction::First:
            if (a.replayPly > 0)
                playReviewMove(a, 0);
            a.replayPly = 0;
            break;
        case PanelAction::Previous:
            if (a.replayPly > 0)
            {
                playReviewMove(a, a.replayPly - 1);
                --a.replayPly;
            }
            break;
        case PanelAction::Next:
            if (a.replayPly < a.game.history().size())
            {
                playReviewMove(a, a.replayPly);
                ++a.replayPly;
            }
            break;
        case PanelAction::Last:
            if (a.replayPly < a.game.history().size())
                playReviewMove(a, a.game.history().size() - 1);
            a.replayPly = a.game.history().size();
            break;
    }
}
bool handleMainMenuClick(App& a, int x, int y)
{
    if (!a.mainMenu)
        return false;
    const auto box = mainDialog(a);
    if (x < box.x || x >= box.x + box.w || y < box.y || y >= box.y + box.h)
        return true;
    if (y >= box.y + 82 && y < box.y + 110)
    {
        a.computerSide = 0;
        a.setupMenu = true;
    }
    else if (y >= box.y + 116 && y < box.y + 144)
    {
        a.computerSide = 2;
        a.setupMenu = true;
    }
    else if (y >= box.y + 150 && y < box.y + 178)
    {
        a.lanMenu = true;
        startDiscovery(a);
    }
    else if (y >= box.y + 184 && y < box.y + 212 && a.hasRecovery)
    {
        a.game.startClock();
        a.mainMenu = false;
    }
    else if (y >= box.y + 218 && y < box.y + 246)
    {
        scanPgnLibrary(a);
        a.pgnLibrary = true;
    }
    else if (x < box.x + box.w / 2 && y >= box.y + 272 && y < box.y + 298)
        a.openBoardSettings = true;
    else if (x >= box.x + box.w / 2 && y >= box.y + 272 && y < box.y + 298)
        a.running = false;
    return true;
}
bool handleSetupClick(App& a, int x, int y)
{
    if (!a.setupMenu)
        return false;
    if (x < 350 || x >= 674)
        return true;
    if (y >= 210 && y < 248)
    {
        a.computerSide = a.computerSide == 0 ? 2 : 0;
    }
    else if (y >= 260 && y < 298 && a.computerSide != 0)
    {
        a.computerSide = a.computerSide == 1 ? 2 : 1;
    }
    else if (y >= 310 && y < 348 && a.computerSide != 0)
    {
        a.settings.aiDifficulty = (a.settings.aiDifficulty + 1) % 3;
    }
    else if (y >= 360 && y < 398)
    {
        a.timePreset = (a.timePreset + 1) % 10;
    }
    else if (y >= 430 && y < 472)
    {
        resetGame(a);
        a.setupMenu = false;
        a.mainMenu = false;
    }
    else if (y >= 484 && y < 522)
    {
        a.setupMenu = false;
    }
    return true;
}
bool handleLanClick(App& a, int x, int y)
{
    if (!a.lanMenu)
        return false;
    if (x < 350 || x >= 674)
        return true;
    if (y >= 260 && y < 294)
    {
        a.timePreset = (a.timePreset + 1) % 10;
    }
    else if (y >= 304 && y < 346)
    {
        a.hostPlaysWhite = (std::random_device{}() & 1U) == 0;
        a.lan = std::make_unique<network::LanSession>();
        if (a.lan->host(network::DefaultPort, a.hostPlaysWhite, a.timePreset))
        {
            a.discovery = std::make_unique<network::LanDiscovery>();
            if (!a.discovery->host(a.settings.playerName + "'s game", network::DefaultPort))
                showToast(a, "Game hosted, but discovery is unavailable.");
            a.computerSide = 0;
            a.lanSide = -1;
            resetGame(a);
            a.game.pauseClock();
            a.lanMenu = false;
            a.mainMenu = false;
            showToast(a, "Waiting for a LAN player...");
        }
    }
    else if (y >= 392 && y < 430)
    {
        a.editingLanAddress = !a.editingLanAddress;
        if (a.editingLanAddress)
            SDL_StartTextInput();
        else
            SDL_StopTextInput();
    }
    else if (y >= 442 && y < 484)
    {
        a.lan = std::make_unique<network::LanSession>();
        if (a.lan->join(a.lanAddress))
        {
            a.discovery.reset();
            a.computerSide = 0;
            a.lanSide = -1;
            resetGame(a);
            a.game.pauseClock();
            a.lanMenu = false;
            a.mainMenu = false;
            showToast(a, "Connecting to LAN host...");
        }
    }
    else if (y >= 534 && y < 648)
    {
        const auto hosts = a.discovery ? a.discovery->hosts() : std::vector<network::DiscoveredHost>{};
        const auto index = static_cast<std::size_t>((y - 534) / 38);
        if (index < hosts.size() && index < 3)
        {
            a.lan = std::make_unique<network::LanSession>();
            if (a.lan->join(hosts[index].address, hosts[index].port))
            {
                a.discovery.reset();
                a.computerSide = 0;
                a.lanSide = -1;
                resetGame(a);
                a.game.pauseClock();
                a.lanMenu = false;
                a.mainMenu = false;
                showToast(a, "Connecting to " + hosts[index].name + "...");
            }
        }
    }
    else if (y >= 682 && y < 720)
    {
        a.lanMenu = false;
        a.discovery.reset();
        a.editingLanAddress = false;
        SDL_StopTextInput();
    }
    return true;
}
bool handleModalClick(App& a, int x, int y)
{
    if (a.pgnLibrary)
    {
        if (x >= 746 && x < 1076 && y >= 180 && y < 180 + 35 * static_cast<int>(a.pgnFiles.size()))
        {
            size_t index = (y - 180) / 35;
            if (index < a.pgnFiles.size())
                if (auto loaded = Game::loadPgn(a.pgnFiles[index]))
                {
                    a.game = *loaded;
                    a.game.startClock();
                    a.replayMode = false;
                    a.selected = NoSquare;
                    a.mainMenu = false;
                }
            a.pgnLibrary = false;
        }
        else if (x >= 746 && x < 1076 && y >= 510 && y < 539)
            a.pgnLibrary = false;
        else if (x < 722 || x > 1100 || y < 126 || y > 556)
            a.pgnLibrary = false;
        return true;
    }
    if (a.moreMenu)
    {
        if (x >= 782 && x < 1078 && y >= 230 && y < 259)
            handlePanelAction(a, PanelAction::Hint);
        else if (x >= 782 && x < 1078 && y >= 264 && y < 293)
            handlePanelAction(a, PanelAction::Save);
        else if (x >= 782 && x < 1078 && y >= 298 && y < 327)
            handlePanelAction(a, PanelAction::Load);
        else if (x >= 782 && x < 1078 && y >= 332 && y < 361)
            handlePanelAction(a, PanelAction::Resign);
        else if (x >= 782 && x < 1078 && y >= 366 && y < 395)
            handlePanelAction(a, PanelAction::Draw);
        else if (x >= 782 && x < 1078 && y >= 400 && y < 429)
            handlePanelAction(a, PanelAction::Theme);
        else if (x >= 782 && x < 1078 && y >= 434 && y < 463)
            handlePanelAction(a, PanelAction::Settings);
        else if (x < 760 || x > 1100 || y < 180 || y > 524)
            a.moreMenu = false;
        return true;
    }
    if (a.themeMenu)
    {
        if (x >= 782 && x < 1078 && y >= 230 && y < 434)
        {
            a.settings.boardTheme = (y - 230) / 34;
            a.themeMenu = false;
        }
        else if (x < 760 || x > 1100 || y < 180 || y > 450)
            a.themeMenu = false;
        return true;
    }
    if (a.settingsMenu)
    {
        if (x >= 782 && x < 1078 && y >= 230 && y < 259)
        {
            a.editingPlayerName = !a.editingPlayerName;
            if (a.editingPlayerName)
                SDL_StartTextInput();
            else
                SDL_StopTextInput();
        }
        else if (x >= 782 && x < 1078 && y >= 264 && y < 293)
            a.settings.showCoordinates = !a.settings.showCoordinates;
        else if (x >= 782 && x < 1078 && y >= 298 && y < 327)
            a.settings.aiDifficulty = (a.settings.aiDifficulty + 1) % 3;
        else if (x >= 782 && x < 1078 && y >= 332 && y < 361)
            a.settings.showLegalHints = !a.settings.showLegalHints;
        else if (x >= 782 && x < 1078 && y >= 366 && y < 395)
            a.settings.animateMoves = !a.settings.animateMoves;
        else if (x >= 782 && x < 1078 && y >= 434 && y < 463)
        {
            a.settings.displayResolution = (a.settings.displayResolution + 1) % static_cast<int>(DisplayResolutions.size());
            applyDisplayResolution(a);
        }
        else if (x >= 782 && x < 1078 && y >= 498 && y < 527)
        {
            a.settingsMenu = false;
            a.editingPlayerName = false;
            SDL_StopTextInput();
        }
        else if (x < 760 || x > 1100 || y < 180 || y > 574)
        {
            a.settingsMenu = false;
            a.editingPlayerName = false;
            SDL_StopTextInput();
        }
        return true;
    }
    return false;
}
bool handleConfirmationClick(App& a, int x, int y)
{
    if (a.confirmAction == ConfirmAction::None)
        return false;
    if (x >= 370 && x < 502 && y >= 392 && y < 430)
    {
        const auto action = a.confirmAction;
        a.confirmAction = ConfirmAction::None;
        if (action == ConfirmAction::NewGame)
            openNewGameSetup(a);
        else if (action == ConfirmAction::Resign)
        {
            if (networkGame(a))
                a.lan->sendResign();
            a.game.resign(a.game.position().sideToMove());
            playTone(a, true);
        }
        else
        {
            a.game.agreeDraw();
            playTone(a, false);
        }
    }
    else
        a.confirmAction = ConfirmAction::None;
    return true;
}
void click(App& a, int x, int y)
{
    if (handleConfirmationClick(a, x, y))
        return;
    if (a.helpMenu)
    {
        a.helpMenu = false;
        return;
    }
    if (a.settingsMenu && x >= 782 && x < 1078 && y >= 400 && y < 429)
    {
        a.settings.soundEnabled = !a.settings.soundEnabled;
        return;
    }
    if (handleModalClick(a, x, y))
        return;
    if (handleSetupClick(a, x, y))
        return;
    if (handleLanClick(a, x, y))
        return;
    if (handleMainMenuClick(a, x, y))
        return;
    if (a.promotion)
    {
        if (y >= 310 && y < 410 && x >= 200 && x < 600)
        {
            a.promotion->promotion =
                std::array{PieceType::Queen, PieceType::Rook, PieceType::Bishop, PieceType::Knight}[(x - 200) / 100];
            submitMove(a, *a.promotion);
            a.promotion.reset();
            a.hint.reset();
            a.selected = NoSquare;
        }
        return;
    }
    for (const auto& entry : panelButtons(a, workspace(a)))
        if (ui::contains(entry.button, x, y))
        {
            handlePanelAction(a, entry.action);
            return;
        }
    if (a.replayMode)
    {
        const auto layout = workspace(a);
        if (x >= layout.board.x && x < layout.board.x + layout.board.w)
        {
            a.replayPly = (a.replayPly + 1) % (a.game.history().size() + 1);
        }
        return;
    }
    int square = screenSquare(a, x, y);
    if (square == NoSquare)
        return;
    if (a.game.status() != GameStatus::InProgress)
        return;
    if (a.selected != NoSquare)
        for (auto move : a.legal)
            if (move.from == a.selected && move.to == square)
            {
                if (move.flags & Promotion)
                {
                    a.promotion = move;
                    return;
                }
                submitMove(a, move);
                a.selected = NoSquare;
                a.hint.reset();
                return;
            }
    a.selected = NoSquare;
    selectSquare(a, square);
}
void beginDrag(App& a, int x, int y)
{
    if (a.confirmAction != ConfirmAction::None || a.setupMenu || a.lanMenu || a.helpMenu || a.themeMenu ||
        a.settingsMenu || a.moreMenu || a.pgnLibrary || a.savePgnDialog || a.replayMode || a.promotion)
        return;
    int square = screenSquare(a, x, y);
    if (square != NoSquare)
        selectSquare(a, square);
}
bool dismissModal(App& a)
{
    if (a.confirmAction != ConfirmAction::None)
    {
        a.confirmAction = ConfirmAction::None;
        return true;
    }
    if (!a.setupMenu && !a.lanMenu && !a.helpMenu && !a.themeMenu && !a.settingsMenu && !a.moreMenu && !a.pgnLibrary && !a.savePgnDialog &&
        !a.promotion)
        return false;
    a.setupMenu = false;
    a.lanMenu = false;
    if (!a.lan || !a.lan->active())
        a.discovery.reset();
    a.helpMenu = false;
    a.themeMenu = false;
    a.settingsMenu = false;
    a.moreMenu = false;
    a.pgnLibrary = false;
    a.savePgnDialog = false;
    a.promotion.reset();
    a.editingPlayerName = false;
    a.editingLanAddress = false;
    SDL_StopTextInput();
    return true;
}
void handleKeyUp(App& a, SDL_Keycode key)
{
    if (a.editingPlayerName)
    {
        if (key == SDLK_BACKSPACE && !a.settings.playerName.empty())
            a.settings.playerName.pop_back();
        else if (key == SDLK_RETURN)
        {
            a.editingPlayerName = false;
            SDL_StopTextInput();
        }
        else if (key == SDLK_ESCAPE)
            dismissModal(a);
        return;
    }
    if (a.editingLanAddress)
    {
        if (key == SDLK_BACKSPACE && !a.lanAddress.empty())
            a.lanAddress.pop_back();
        else if (key == SDLK_RETURN)
        {
            a.editingLanAddress = false;
            SDL_StopTextInput();
        }
        else if (key == SDLK_ESCAPE)
            dismissModal(a);
        return;
    }
    if (key == SDLK_ESCAPE && dismissModal(a))
        return;
    if (a.mainMenu)
    {
        switch (key)
        {
            case SDLK_n:
                a.newGameMode = 0;
                break;
            case SDLK_c:
                a.newGameMode = 1;
                break;
            case SDLK_p:
                a.lanMenu = true;
                startDiscovery(a);
                break;
            case SDLK_RETURN:
                if (a.hasRecovery)
                {
                    a.game.startClock();
                    a.mainMenu = false;
                }
                break;
            case SDLK_l:
                scanPgnLibrary(a);
                a.pgnLibrary = true;
                break;
            case SDLK_o:
                a.openBoardSettings = true;
                break;
            case SDLK_h:
                a.helpMenu = true;
                break;
            case SDLK_ESCAPE:
                a.running = false;
                break;
            default:
                break;
        }
        return;
    }
    switch (key)
    {
        case SDLK_ESCAPE:
            a.running = false;
            break;
        case SDLK_h:
            a.helpMenu = true;
            break;
        case SDLK_m:
            a.mainMenu = true;
            a.hasRecovery = true;
            a.game.pauseClock();
            break;
        case SDLK_u:
            handlePanelAction(a, PanelAction::Undo);
            break;
        case SDLK_r:
            handlePanelAction(a, PanelAction::Restart);
            break;
        case SDLK_f:
            handlePanelAction(a, PanelAction::Flip);
            break;
        case SDLK_s:
            handlePanelAction(a, PanelAction::Save);
            break;
        case SDLK_LEFT:
            if (a.replayMode && a.replayPly > 0)
                --a.replayPly;
            break;
        case SDLK_RIGHT:
            if (a.replayMode && a.replayPly < a.game.history().size())
                ++a.replayPly;
            break;
        default:
            break;
    }
}
void adjustBoardZoom(App& a, int direction)
{
    a.settings.boardZoom = std::clamp(a.settings.boardZoom + (direction > 0 ? 0.08f : -0.08f), 0.5f, 1.0f);
}
void setTitle(App& a)
{
    std::string title =
        "Huffy Chess | " + gameStatusText(a.game) + (a.computerSide ? " | vs Computer" : " | Local game");
    SDL_SetWindowTitle(a.window, title.c_str());
}
std::filesystem::path systemFontPath(bool monospace)
{
    std::vector<std::filesystem::path> candidates;
#ifdef _WIN32
    candidates.push_back(monospace ? "C:/Windows/Fonts/consola.ttf" : "C:/Windows/Fonts/arial.ttf");
#else
    candidates.push_back(monospace ? "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"
                                   : "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf");
    candidates.push_back(monospace ? "/usr/share/fonts/truetype/liberation2/LiberationMono-Regular.ttf"
                                   : "/usr/share/fonts/truetype/liberation2/LiberationSans-Regular.ttf");
#endif
    for (const auto& candidate : candidates)
        if (std::filesystem::is_regular_file(candidate))
            return candidate;
    return {};
}
} // namespace

int runSdlApp()
{
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_AUDIO) != 0 || TTF_Init() != 0)
        return 1;
    UiScale = desktopUiScale();
    App a;
    if (a.settings.stockfishPath.empty())
    {
        char* basePath = SDL_GetBasePath();
        const auto installedStockfish = basePath ? std::filesystem::path{basePath} / "stockfish" / "stockfish-windows-x86-64.exe"
                                                 : std::filesystem::path{};
        SDL_free(basePath);
        const auto developmentStockfish =
            std::filesystem::current_path() / "external" / "stockfish" / "stockfish" / "stockfish-windows-x86-64.exe";
        if (std::filesystem::is_regular_file(installedStockfish))
            a.settings.stockfishPath = installedStockfish.string();
        else if (std::filesystem::is_regular_file(developmentStockfish))
            a.settings.stockfishPath = developmentStockfish.string();
#ifndef _WIN32
        else
        {
            for (const char* candidate : {"/usr/games/stockfish", "/usr/bin/stockfish", "/usr/local/bin/stockfish"})
            {
                if (std::filesystem::is_regular_file(candidate))
                {
                    a.settings.stockfishPath = candidate;
                    break;
                }
            }
        }
#endif
    }
    a.stockfish.setExecutable(a.settings.stockfishPath);
    a.game.setAutosavePath(autosaveFileName());
    if (auto autosave = mostRecentAutosave(); autosave)
        if (auto recovered = Game::loadPgn(*autosave))
    {
        a.game = std::move(*recovered);
        a.game.setAutosavePath(autosaveFileName());
        a.hasRecovery = true;
        showToast(a, "Resumed autosaved game.");
    }
    updateAi(a);
    const auto startupSize = usableDisplayResolution(a.settings.displayResolution);
    a.window = SDL_CreateWindow("Huffy Chess", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, startupSize.x,
                                startupSize.y,
                                SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI |
                                    SDL_WINDOW_BORDERLESS);
    if (a.window)
    {
        // Drag-resizing should only shrink the window a modest amount from
        // the full display size, not all the way down to something tiny, so
        // floor it at 75% of the usable display.
        const auto fillBounds = fillDisplayBounds();
        SDL_SetWindowMinimumSize(a.window, std::max(900, static_cast<int>(fillBounds.x * 0.75f)),
                                  std::max(640, static_cast<int>(fillBounds.y * 0.75f)));
        SDL_SetWindowHitTest(a.window, windowHitTest, &a);
        if (a.settings.fullscreen)
            SDL_MaximizeWindow(a.window);
    }
    a.renderer = a.window ? SDL_CreateRenderer(a.window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC)
                          : nullptr;
    if (!a.renderer && a.window)
        a.renderer = SDL_CreateRenderer(a.window, -1, SDL_RENDERER_SOFTWARE);
    if (a.renderer && a.window)
    {
        int width{}, height{};
        SDL_GetWindowSize(a.window, &width, &height);
        SDL_RenderSetLogicalSize(a.renderer, width, height);
    }
    const auto regularFont = systemFontPath(false);
    const auto monoFont = systemFontPath(true);
#ifdef _WIN32
    constexpr int UiFontSize = 16;
    constexpr float ImGuiFontSize = 18.0f;
    constexpr float ImGuiMonoFontSize = 17.0f;
#else
    constexpr int UiFontSize = 16;
    constexpr float ImGuiFontSize = 18.0f;
    constexpr float ImGuiMonoFontSize = 17.0f;
#endif
    a.font = regularFont.empty() ? nullptr
                                 : TTF_OpenFont(regularFont.string().c_str(), std::max(1, static_cast<int>(UiFontSize * UiScale)));
    Mix_Init(MIX_INIT_OGG | MIX_INIT_MP3);
    Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 1024);
    loadMoveSound(a);
    if (!a.renderer || !a.font)
    {
        if (a.moveSound)
            Mix_FreeChunk(a.moveSound);
        if (a.captureSound)
            Mix_FreeChunk(a.captureSound);
        if (a.checkSound)
            Mix_FreeChunk(a.checkSound);
        if (a.checkmateSound)
            Mix_FreeChunk(a.checkmateSound);
        if (a.menuSelectSound)
            Mix_FreeChunk(a.menuSelectSound);
        Mix_CloseAudio();
        Mix_Quit();
        if (a.renderer)
            SDL_DestroyRenderer(a.renderer);
        if (a.window)
            SDL_DestroyWindow(a.window);
        TTF_Quit();
        SDL_Quit();
        return 1;
    }
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    if (auto* uiFont = regularFont.empty() ? nullptr
                                          : io.Fonts->AddFontFromFileTTF(regularFont.string().c_str(), ImGuiFontSize * UiScale))
        io.FontDefault = uiFont;
    MonoUiFont = monoFont.empty() ? nullptr
                                  : io.Fonts->AddFontFromFileTTF(monoFont.string().c_str(), ImGuiMonoFontSize * UiScale);
    applyApplicationTheme(a);
    ImGui_ImplSDL2_InitForSDLRenderer(a.window, a.renderer);
    ImGui_ImplSDLRenderer2_Init(a.renderer);
    char* assetBasePath = SDL_GetBasePath();
    const std::filesystem::path assetDirectory = assetBasePath ? std::filesystem::path{assetBasePath} / "assets"
                                                                : std::filesystem::path{"assets"};
    SDL_free(assetBasePath);
    a.assets = std::make_unique<ui::PieceAssets>(a.renderer, assetDirectory);
    loadSplashTexture(a);
    a.game.startClock();
    while (a.running)
    {
        SDL_Event event;
        while (SDL_PollEvent(&event))
        {
            if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED && a.renderer &&
                event.window.data1 > 0 && event.window.data2 > 0)
                SDL_RenderSetLogicalSize(a.renderer, event.window.data1, event.window.data2);
            ImGui_ImplSDL2_ProcessEvent(&event);
            const auto& io = ImGui::GetIO();
            if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT && io.WantCaptureMouse)
                playMenuSelect(a);
            if (event.type == SDL_KEYUP && io.WantCaptureKeyboard && !io.WantTextInput)
            {
                const auto key = event.key.keysym.sym;
                if (key == SDLK_UP || key == SDLK_DOWN || key == SDLK_LEFT || key == SDLK_RIGHT || key == SDLK_TAB ||
                    key == SDLK_RETURN || key == SDLK_SPACE || key == SDLK_ESCAPE)
                    playMenuSelect(a);
            }
            if (event.type == SDL_QUIT)
                a.running = false;
            else if (!io.WantCaptureMouse && event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT)
                beginDrag(a, event.button.x, event.button.y);
            else if (!io.WantCaptureMouse && event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT)
                click(a, event.button.x, event.button.y);
            else if (!io.WantCaptureMouse && event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_RIGHT)
            {
                int square = screenSquare(a, event.button.x, event.button.y);
                if (square != NoSquare)
                    a.markedSquares[square] = !a.markedSquares[square];
            }
            else if (!io.WantCaptureMouse && event.type == SDL_MOUSEWHEEL)
                adjustBoardZoom(a, event.wheel.y);
            else if (!io.WantCaptureKeyboard && event.type == SDL_TEXTINPUT && a.editingPlayerName && a.settings.playerName.size() < 20)
                a.settings.playerName += event.text.text;
            else if (!io.WantCaptureKeyboard && event.type == SDL_TEXTINPUT && a.editingLanAddress && a.lanAddress.size() < 45)
                a.lanAddress += event.text.text;
            else if (!io.WantCaptureKeyboard && event.type == SDL_KEYUP)
                handleKeyUp(a, event.key.keysym.sym);
        }
        ImGui_ImplSDLRenderer2_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();
        setTitle(a);
        draw(a);
    }
    a.settings.flipBoard = a.flipped;
    config::save(a.settings);
    ImGui_ImplSDLRenderer2_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    if (a.moveSound)
        Mix_FreeChunk(a.moveSound);
    if (a.captureSound)
        Mix_FreeChunk(a.captureSound);
    if (a.checkSound)
        Mix_FreeChunk(a.checkSound);
    if (a.checkmateSound)
        Mix_FreeChunk(a.checkmateSound);
    if (a.menuSelectSound)
        Mix_FreeChunk(a.menuSelectSound);
    Mix_CloseAudio();
    Mix_Quit();
    a.assets.reset();
    if (a.splashTexture)
        SDL_DestroyTexture(a.splashTexture);
    if (a.flipTexture)
        SDL_DestroyTexture(a.flipTexture);
    TTF_CloseFont(a.font);
    SDL_DestroyRenderer(a.renderer);
    SDL_DestroyWindow(a.window);
    TTF_Quit();
    SDL_Quit();
    return 0;
}
