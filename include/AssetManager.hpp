#pragma once

#include "Texture.hpp"

#include <SDL3/SDL_render.h>

#include <filesystem>
#include <initializer_list>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace hackathon {

struct SpriteSheetFrame {
    SDL_FRect source{};
    // Horizontal position (in texture pixels) of the character's feet, used to
    // keep every animation frame planted on the same spot.
    float feetAnchorX = 0.0f;
};

class AssetManager {
public:
    AssetManager() = default;
    ~AssetManager();

    AssetManager(const AssetManager&) = delete;
    AssetManager& operator=(const AssetManager&) = delete;

    bool init(SDL_Renderer* renderer);
    void shutdown();

    bool loadAll();
    bool loadTexture(const std::string& key, const std::string& relativePath);
    bool loadOptionalTexture(const std::string& key, const std::string& relativePath);
    bool loadOptionalTextureWithFallback(const std::string& key,
                                         const std::string& primaryRelativePath,
                                         const std::string& fallbackRelativePath);
    bool loadOptionalTextureWithFallbacks(
        const std::string& key,
        std::initializer_list<const char*> candidateRelativePaths);

    // Loads a sprite sheet whose background is an opaque checkerboard (the usual
    // "transparency" placeholder baked into PNG exports) and keys that background
    // out so the sheet can be drawn with alpha blending. The sheet is expected to
    // be laid out as a 4x4 grid (rows = directions, columns = frames); the content
    // bounds of every cell are recorded and exposed via getSpriteFrames().
    bool loadKeyedSpriteSheet(const std::string& key, const std::string& relativePath);

    [[nodiscard]] const Texture* getTexture(const std::string& key) const;
    [[nodiscard]] const std::vector<SpriteSheetFrame>* getSpriteFrames(
        const std::string& key) const;
    [[nodiscard]] std::filesystem::path resolvePath(const std::string& relativePath) const;
    [[nodiscard]] std::string resolvePathUtf8(const std::string& relativePath) const;

private:
    std::filesystem::path assetRoot_;
    SDL_Renderer* renderer_ = nullptr;
    std::unordered_map<std::string, std::unique_ptr<Texture>> textures_;
    std::unordered_map<std::string, std::vector<SpriteSheetFrame>> spriteFrames_;
};

} // namespace hackathon
