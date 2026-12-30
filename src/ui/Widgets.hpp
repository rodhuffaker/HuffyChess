#pragma once
#include <SDL.h>
#include <string>

struct TTF_Font;
namespace ui
{
struct Button
{
    SDL_Rect bounds{};
    std::string label;
    bool enabled{true};
    bool selected{false};
};
[[nodiscard]] bool contains(const Button& button, int x, int y);
void drawButton(SDL_Renderer* renderer, TTF_Font* font, const Button& button, bool hovered = false);
} // namespace ui
