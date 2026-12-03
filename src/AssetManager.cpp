#include "AssetManager.hpp"

#include <SDL3/SDL.h>

#include <cstdio>
#include <memory>
#include <string>
#include <utility>

namespace hackathon {

AssetManager::~AssetManager() {
    shutdown();
}

bool AssetManager::init(SDL_Renderer* renderer) {
    if (renderer == nullptr) {
        std::fprintf(stderr, "AssetManager::init requires a valid renderer\n");
        return false;
    }

    renderer_ = renderer;

    const char* basePath = SDL_GetBasePath();
    if (basePath == nullptr) {
        std::fprintf(stderr, "SDL_GetBasePath failed: %s\n", SDL_GetError());
        assetRoot_ = std::filesystem::path("assets");
    } else {
        const std::u8string utf8BasePath(
            reinterpret_cast<const char8_t*>(basePath));
        assetRoot_ = std::filesystem::path(utf8BasePath) / "assets";
    }

    return true;
}

void AssetManager::shutdown() {
    textures_.clear();
    renderer_ = nullptr;
    assetRoot_.clear();
}

bool AssetManager::loadAll() {
    if (!loadTexture("placeholder", "textures/placeholder.png")) {
        std::fprintf(stderr, "Failed to load required assets\n");
        return false;
    }

    return true;
}

bool AssetManager::loadTexture(const std::string& key, const std::string& relativePath) {
    if (renderer_ == nullptr) {
        std::fprintf(stderr, "AssetManager::loadTexture called before init\n");
        return false;
    }

    auto texture = std::make_unique<Texture>();
    const std::filesystem::path path = assetRoot_ / relativePath;
    if (!texture->load(renderer_, path)) {
        return false;
    }

    textures_.insert_or_assign(key, std::move(texture));
    return true;
}

const Texture* AssetManager::getTexture(const std::string& key) const {
    const auto it = textures_.find(key);
    return it == textures_.end() ? nullptr : it->second.get();
}

}
