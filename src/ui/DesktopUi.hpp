#pragma once

#include <SDL.h>

namespace ui
{
struct DesktopTheme
{
    SDL_Color window{30, 30, 30, 255};
    SDL_Color toolbar{30, 30, 30, 255};
    SDL_Color panel{43, 43, 43, 255};
    SDL_Color panelAlternate{48, 48, 48, 255};
    SDL_Color separator{62, 62, 62, 255};
    SDL_Color text{230, 230, 230, 255};
    SDL_Color textSecondary{166, 168, 173, 255};
    SDL_Color selection{61, 111, 168, 255};
    SDL_Color hover{52, 54, 60, 255};
    int menuHeight{32};
    int toolbarHeight{40};
    int statusHeight{26};
    int controlHeight{30};
    int panelPadding{8};
};

struct WorkspaceLayout
{
    SDL_Rect menu{};
    SDL_Rect toolbar{};
    SDL_Rect board{};
    SDL_Rect splitter{};
    SDL_Rect dock{};
    SDL_Rect status{};
};

const DesktopTheme& desktopTheme();
void setDesktopTheme(int theme);
int boardFrameMargin(float uiScale = 1.0f);
int capturedTrayHeight(float uiScale = 1.0f);
WorkspaceLayout workspaceLayout(int width, int height, int sidebarRatio, float uiScale = 1.0f);
void fill(SDL_Renderer* renderer, SDL_Rect rect, SDL_Color color);
void separator(SDL_Renderer* renderer, int x1, int y1, int x2, int y2);
} // namespace ui
