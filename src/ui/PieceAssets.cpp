#include "ui/PieceAssets.hpp"

#include "chess/Position.hpp"
#define NANOSVG_IMPLEMENTATION
#include "nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "nanosvgrast.h"

#include <algorithm>
#include <filesystem>
#include <vector>

namespace ui
{
PieceAssets::~PieceAssets()
{
    for (auto& [_, texture] : textures_)
        SDL_DestroyTexture(texture);
}
SDL_Texture* PieceAssets::texture(const chess::Piece& p, int pixelSize)
{
    if (p.type == chess::PieceType::None)
        return nullptr;
    static const char* ids[] = {"", "P", "N", "B", "R", "Q", "K"};
    const int textureSize = std::max(1, pixelSize);
    const std::string id =
        std::string(p.color == chess::Color::White ? "w" : "b") + ids[static_cast<int>(p.type)] + ":" + std::to_string(textureSize);
    if (auto it = textures_.find(id); it != textures_.end())
        return it->second;
    const auto svgId = std::string(p.color == chess::Color::White ? "w" : "b") + ids[static_cast<int>(p.type)];
    auto path = (assetDirectory_ / "pieces" / "cburnett" / (svgId + ".svg")).string();
    auto image = nsvgParseFromFile(path.data(), "px", 96.0F);
    if (!image)
        return nullptr;
    const float padding = std::max(1.0F, textureSize / 24.0F);
    const float scale = (textureSize - 2.0F * padding) / std::max(image->width, image->height);
    const float offsetX = (textureSize - image->width * scale) * 0.5F;
    const float offsetY = (textureSize - image->height * scale) * 0.5F;
    std::vector<unsigned char> pixels(textureSize * textureSize * 4);
    auto raster = nsvgCreateRasterizer();
    nsvgRasterize(raster, image, offsetX, offsetY, scale, pixels.data(), textureSize, textureSize, textureSize * 4);
    auto surface = SDL_CreateRGBSurfaceWithFormatFrom(pixels.data(),
                                                      textureSize,
                                                      textureSize,
                                                      32,
                                                      textureSize * 4,
                                                      SDL_PIXELFORMAT_RGBA32);
    auto result = surface ? SDL_CreateTextureFromSurface(renderer_, surface) : nullptr;
    if (surface)
        SDL_FreeSurface(surface);
    if (result)
        SDL_SetTextureBlendMode(result, SDL_BLENDMODE_BLEND);
    nsvgDeleteRasterizer(raster);
    nsvgDelete(image);
    textures_.emplace(id, result);
    return result;
}
} // namespace ui
