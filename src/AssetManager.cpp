#include "AssetManager.hpp"

#include <SDL3/SDL.h>

#include <array>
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
        const std::u8string utf8BasePath(reinterpret_cast<const char8_t*>(basePath));
        assetRoot_ = std::filesystem::path(utf8BasePath) / "assets";
    }

    return true;
}

void AssetManager::shutdown() {
    textures_.clear();
    renderer_ = nullptr;
    assetRoot_.clear();
}

std::filesystem::path AssetManager::resolvePath(const std::string& relativePath) const {
    const std::u8string u8Rel(reinterpret_cast<const char8_t*>(relativePath.data()),
                              relativePath.size());
    const std::filesystem::path relPath(u8Rel);

    std::error_code ec;
    const std::filesystem::path primary = assetRoot_ / relPath;
    if (std::filesystem::exists(primary, ec)) {
        return primary;
    }

    const std::array<std::filesystem::path, 3> candidates{{
        std::filesystem::path("assets") / relPath,
        std::filesystem::path("..") / "assets" / relPath,
        std::filesystem::path("../..") / "assets" / relPath,
    }};
    for (const auto& candidate : candidates) {
        if (std::filesystem::exists(candidate, ec)) {
            return candidate;
        }
    }

    return primary;
}

std::string AssetManager::resolvePathUtf8(const std::string& relativePath) const {
    const std::u8string u8 = resolvePath(relativePath).u8string();
    return std::string(reinterpret_cast<const char*>(u8.c_str()), u8.size());
}

bool AssetManager::loadAll() {
    struct FallbackTextureEntry {
        const char* key;
        const char* primaryPath;
        const char* fallbackPath;
    };

    constexpr std::array<FallbackTextureEntry, 11> kCoreTexturesWithFallbacks{{
        {"tile_floor", "textures/tile_floor.png", "textures/podloga_testowa.png"},
        {"tile_wall_top", "textures/tile_wall_top.png", "textures/sciana_testowa.png"},
        {"tile_wall_front", "textures/tile_wall_front.png", "textures/sciana_testowa.png"},
        {"tile_door", "textures/tile_door.png", "textures/drzwi_test.png"},
        {"enemy_common", "textures/enemy_common.png", "textures/potwor_test.png"},
        {"enemy_boss", "textures/enemy_boss.png", "textures/potwor_test.png"},
        {"obj_chest", "textures/obj_chest.png", "textures/skrzynka_test.png"},
        {"item_melee", "textures/item_melee.png", "textures/bron_test.png"},
        {"item_medkit", "textures/item_medkit.png", "textures/apteczka.png"},
        {"item_key", "textures/item_key.png", "textures/klucz.png"},
        {"item_note", "textures/item_note.png", "textures/kartka.png"},
    }};

    for (const auto& entry : kCoreTexturesWithFallbacks) {
        loadOptionalTextureWithFallback(entry.key, entry.primaryPath, entry.fallbackPath);
    }

    struct TextureEntry {
        const char* key;
        const char* relativePath;
    };

    constexpr std::array<TextureEntry, 18> kExpectedTextures{{
        {"placeholder", "textures/placeholder.png"},
        {"tile_floor", "textures/tile_floor.png"},
        {"tile_wall_top", "textures/tile_wall_top.png"},
        {"tile_wall_front", "textures/tile_wall_front.png"},
        {"tile_door", "textures/tile_door.png"},
        {"player_idle", "textures/Klatki_Bohater/przod_1.png"},
        {"light_cone", "textures/light_cone.png"},
        {"enemy_dead", "textures/enemy_dead.png"},
        {"item_melee", "textures/item_melee.png"},
        {"item_knife", "textures/postac_z_nozem/noz_64x64.png"},
        {"item_pistol", "textures/postac_z_pistoletem/pistolet_64x64.png"},
        {"item_ammo", "textures/item_ammo.png"},
        {"obj_hex_altar", "textures/obj_hex_altar.png"},
        {"obj_keypad", "textures/obj_keypad.png"},
        {"obj_alarm", "textures/obj_alarm.png"},
        {"obj_exit_door", "textures/obj_exit_door.png"},
        {"prop_blood_pool", "textures/props/blood_pool.png"},
        {"prop_blood_drag", "textures/props/blood_drag.png"},
        {"prop_stroller", "textures/props/overturned_stroller.png"},
        {"prop_teddy", "textures/props/creepy_teddy.png"},
        {"prop_papers", "textures/props/scattered_papers.png"},
        {"prop_glass", "textures/props/broken_glass.png"},
        {"prop_wall_blood", "textures/props/wall_blood.png"},
    }};

    for (const auto& entry : kExpectedTextures) {
        loadOptionalTexture(entry.key, entry.relativePath);
    }

    if (const Texture* cone = getTexture("light_cone"); cone != nullptr) {
        cone->setBlendMode(SDL_BLENDMODE_ADD);
    }

    return true;
}

bool AssetManager::loadTexture(const std::string& key, const std::string& relativePath) {
    if (renderer_ == nullptr) {
        std::fprintf(stderr, "AssetManager::loadTexture called before init\n");
        return false;
    }

    auto texture = std::make_unique<Texture>();
    const std::filesystem::path path = resolvePath(relativePath);
    if (!texture->load(renderer_, path)) {
        return false;
    }

    textures_.insert_or_assign(key, std::move(texture));
    return true;
}

bool AssetManager::loadOptionalTexture(const std::string& key,
                                       const std::string& relativePath) {
    if (renderer_ == nullptr) {
        return false;
    }

    const std::filesystem::path path = resolvePath(relativePath);
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        std::printf("[AssetManager] Optional texture '%s' missing; fallback rect active.\n",
                    relativePath.c_str());
        return false;
    }

    return loadTexture(key, relativePath);
}

bool AssetManager::loadOptionalTextureWithFallback(const std::string& key,
                                                   const std::string& primaryRelativePath,
                                                   const std::string& fallbackRelativePath) {
    if (renderer_ == nullptr) {
        return false;
    }

    std::error_code ec;
    const std::filesystem::path primaryPath = resolvePath(primaryRelativePath);
    if (std::filesystem::exists(primaryPath, ec) &&
        loadTexture(key, primaryRelativePath)) {
        return true;
    }

    if (!fallbackRelativePath.empty()) {
        const std::filesystem::path fallbackPath = resolvePath(fallbackRelativePath);
        if (std::filesystem::exists(fallbackPath, ec) &&
            loadTexture(key, fallbackRelativePath)) {
            std::printf("[AssetManager] Loaded fallback texture '%s' for key '%s'.\n",
                        fallbackRelativePath.c_str(), key.c_str());
            return true;
        }
    }

    std::printf("[AssetManager] Optional texture '%s' missing; procedural fallback active.\n",
                primaryRelativePath.c_str());
    return false;
}

const Texture* AssetManager::getTexture(const std::string& key) const {
    const auto it = textures_.find(key);
    return it == textures_.end() ? nullptr : it->second.get();
}

} // namespace hackathon
