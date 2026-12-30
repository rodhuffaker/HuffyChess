#include "ui/Widgets.hpp"

#include <SDL_ttf.h>

namespace ui
{
bool contains(const Button& button, int x, int y)
{
    return button.enabled && x >= button.bounds.x && y >= button.bounds.y && x < button.bounds.x + button.bounds.w &&
           y < button.bounds.y + button.bounds.h;
}
void drawButton(SDL_Renderer* renderer, TTF_Font* font, const Button& button, bool hovered)
{
    auto fill = button.selected ? SDL_Color{58, 116, 173, 255}
                : hovered       ? SDL_Color{68, 82, 101, 255}
                                : SDL_Color{48, 59, 75, 255};
    SDL_SetRenderDrawColor(renderer, fill.r, fill.g, fill.b, fill.a);
    SDL_RenderFillRect(renderer, &button.bounds);
    SDL_SetRenderDrawColor(renderer, 120, 139, 160, 255);
    SDL_RenderDrawRect(renderer, &button.bounds);
    if (!font)
        return;
    auto surface = TTF_RenderUTF8_Blended(
        font, button.label.c_str(), button.enabled ? SDL_Color{240, 243, 247, 255} : SDL_Color{140, 148, 160, 255});
    if (!surface)
        return;
    auto texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_Rect text{button.bounds.x + 12, button.bounds.y + (button.bounds.h - surface->h) / 2, surface->w, surface->h};
    SDL_Rect clip{button.bounds.x + 10, button.bounds.y + 2, button.bounds.w - 20, button.bounds.h - 4};
    SDL_RenderSetClipRect(renderer, &clip);
    SDL_RenderCopy(renderer, texture, nullptr, &text);
    SDL_RenderSetClipRect(renderer, nullptr);
    SDL_DestroyTexture(texture);
    SDL_FreeSurface(surface);
}
} // namespace ui
