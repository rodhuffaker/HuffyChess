#include "ui/DesktopUi.hpp"

#include <algorithm>

namespace ui
{
namespace
{
DesktopTheme CurrentTheme{};
}

const DesktopTheme& desktopTheme()
{
    return CurrentTheme;
}

void setDesktopTheme(int selection)
{
    static constexpr DesktopTheme themes[] = {
        {{22, 22, 21, 255}, {29, 29, 27, 255}, {36, 35, 32, 255}, {44, 42, 37, 255}, {75, 68, 57, 255}, {235, 229, 216, 255}, {173, 162, 141, 255}, {163, 117, 56, 255}, {59, 55, 47, 255}},
        {{239, 239, 239, 255}, {225, 225, 225, 255}, {248, 248, 248, 255}, {235, 235, 235, 255}, {190, 190, 190, 255}, {35, 35, 35, 255}, {100, 100, 100, 255}, {55, 110, 170, 255}, {220, 228, 238, 255}},
        {{42, 42, 42, 255}, {52, 52, 52, 255}, {61, 61, 61, 255}, {70, 70, 70, 255}, {92, 92, 92, 255}, {238, 238, 238, 255}, {190, 190, 190, 255}, {82, 121, 167, 255}, {83, 83, 83, 255}},
        {{35, 38, 50, 255}, {42, 46, 60, 255}, {48, 52, 68, 255}, {57, 62, 80, 255}, {75, 80, 100, 255}, {232, 235, 245, 255}, {166, 176, 204, 255}, {112, 140, 196, 255}, {66, 72, 93, 255}},
        {{0, 43, 54, 255}, {7, 54, 66, 255}, {11, 61, 72, 255}, {15, 71, 82, 255}, {35, 92, 103, 255}, {238, 232, 213, 255}, {147, 161, 161, 255}, {38, 139, 210, 255}, {21, 81, 91, 255}}};
    CurrentTheme = themes[std::clamp(selection, 0, 4)];
}

int boardFrameMargin(float uiScale)
{
    return static_cast<int>(26 * uiScale + 0.5f);
}
int capturedTrayHeight(float uiScale)
{
    return static_cast<int>(30 * uiScale + 0.5f);
}
WorkspaceLayout workspaceLayout(int width, int height, int sidebarRatio, float uiScale)
{
    const auto& theme = desktopTheme();
    const int menuHeight = static_cast<int>(theme.menuHeight * uiScale + 0.5f);
    const int toolbarHeight = static_cast<int>(theme.toolbarHeight * uiScale + 0.5f);
    const int statusHeight = static_cast<int>(theme.statusHeight * uiScale + 0.5f);
    const int dockWidth = std::clamp(width * sidebarRatio / 100, 220, std::max(220, width - 320));
    const int contentTop = menuHeight + toolbarHeight;
    const int contentBottom = height - statusHeight;
    const int workspaceWidth = width - dockWidth - 4;
    const int contentHeight = contentBottom - contentTop;
    // The frame and captured-piece trays want a fixed pixel margin, but on a
    // small or narrow window that fixed amount can eat most of the space
    // meant for the board; cap each as a share of what is actually available
    // so the board always gets the lion's share of the room.
    const int smallerDim = std::min(workspaceWidth, contentHeight);
    const int rawMargin = 8 + boardFrameMargin(uiScale);
    const int margin = std::min(rawMargin, std::max(4, static_cast<int>(smallerDim * 0.08f)));
    const int rawVerticalMargin = rawMargin + capturedTrayHeight(uiScale);
    const int verticalMargin = std::min(rawVerticalMargin, std::max(margin, static_cast<int>(contentHeight * 0.14f)));
    int boardSize = std::min(workspaceWidth - margin * 2, contentHeight - verticalMargin * 2);
    boardSize = std::max(160, boardSize - boardSize % 8);
    const int boardX = std::max(margin, (workspaceWidth - boardSize) / 2);
    const int boardY = contentTop + std::max(verticalMargin, (contentBottom - contentTop - boardSize) / 2);
    return {{0, 0, width, menuHeight},
            {0, menuHeight, width, toolbarHeight},
            {boardX, boardY, boardSize, boardSize},
            {workspaceWidth, contentTop, 4, contentBottom - contentTop},
            {workspaceWidth + 4, contentTop, dockWidth, contentBottom - contentTop},
            {0, contentBottom, width, statusHeight}};
}

void fill(SDL_Renderer* renderer, SDL_Rect rect, SDL_Color color)
{
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(renderer, &rect);
}

void separator(SDL_Renderer* renderer, int x1, int y1, int x2, int y2)
{
    const auto color = desktopTheme().separator;
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderDrawLine(renderer, x1, y1, x2, y2);
}
} // namespace ui
