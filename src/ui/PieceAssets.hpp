#pragma once
#include <SDL.h>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <utility>
namespace chess
{
struct Piece;
}
namespace ui
{
class PieceAssets
{
public:
    PieceAssets(SDL_Renderer* renderer, std::filesystem::path assetDirectory)
        : renderer_(renderer), assetDirectory_(std::move(assetDirectory)) {}
    ~PieceAssets();
    SDL_Texture* texture(const chess::Piece& piece, int pixelSize);

private:
    SDL_Renderer* renderer_{};
    std::filesystem::path assetDirectory_;
    std::unordered_map<std::string, SDL_Texture*> textures_;
};
} // namespace ui
