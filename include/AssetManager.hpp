#pragma once

#include "Texture.hpp"

#include <SDL3/SDL_render.h>

#include <filesystem>
#include <initializer_list>
#include <memory>
#include <string>
#include <unordered_map>

namespace hackathon {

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

    [[nodiscard]] const Texture* getTexture(const std::string& key) const;
    [[nodiscard]] std::filesystem::path resolvePath(const std::string& relativePath) const;
    [[nodiscard]] std::string resolvePathUtf8(const std::string& relativePath) const;

private:
    std::filesystem::path assetRoot_;
    SDL_Renderer* renderer_ = nullptr;
    std::unordered_map<std::string, std::unique_ptr<Texture>> textures_;
};

} // namespace hackathon
