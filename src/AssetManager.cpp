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
    const std::filesystem::path primary = assetRoot_ / relativePath;
    std::error_code ec;
    if (std::filesystem::exists(primary, ec)) {
        return primary;
    }

    const std::filesystem::path fallback = std::filesystem::path("assets") / relativePath;
    if (std::filesystem::exists(fallback, ec)) {
        return fallback;
    }

    return primary;
}

bool AssetManager::loadAll() {
    struct TextureEntry {
        const char* key;
        const char* relativePath;
    };

    constexpr std::array<TextureEntry, 19> kExpectedTextures{{
        {"placeholder", "textures/placeholder.png"},
        {"tile_floor", "textures/tile_floor.png"},
        {"tile_wall_top", "textures/tile_wall_top.png"},
        {"tile_wall_front", "textures/tile_wall_front.png"},
        {"tile_door", "textures/tile_door.png"},
        {"player_idle", "textures/Klatki_Bohater/przod_1.png"},
        {"light_cone", "textures/light_cone.png"},
        {"enemy_common", "textures/enemy_common.png"},
        {"enemy_dead", "textures/enemy_dead.png"},
        {"item_melee", "textures/item_melee.png"},
        {"item_knife", "textures/postac_z_nozem/noz_64x64.png"},
        {"item_pistol", "textures/postac_z_pistoletem/pistolet_64x64.png"},
        {"item_ammo", "textures/item_ammo.png"},
        {"item_medkit", "textures/item_medkit.png"},
        {"item_key", "textures/item_key.png"},
        {"obj_chest", "textures/obj_chest.png"},
        {"obj_hex_altar", "textures/obj_hex_altar.png"},
        {"obj_keypad", "textures/obj_keypad.png"},
        {"item_note", "textures/item_note.png"},
    }};

    for (const auto& entry : kExpectedTextures) {
        loadOptionalTexture(entry.key, entry.relativePath);
    }

    // Player walk cycle: 4 frames for each of the 4 facing directions. The unarmed,
    // knife and pistol variants live in different folders but share the same naming.
    struct WalkSet {
        const char* keyPrefix;
        const char* folder;
    };
    static constexpr std::array<WalkSet, 3> kWalkSets{{
        {"player_walk", "Klatki_Bohater"},
        {"player_knife", "postac_z_nozem"},
        {"player_pistol", "postac_z_pistoletem"},
    }};
    static constexpr std::array<const char*, 4> kDirectionKeys{{"front", "back", "left", "right"}};
    static constexpr std::array<const char*, 4> kDirectionFiles{{"przod", "tyl", "lewo", "prawo"}};
    for (const auto& set : kWalkSets) {
        for (std::size_t dir = 0; dir < kDirectionKeys.size(); ++dir) {
            for (int frame = 1; frame <= 4; ++frame) {
                char key[48]{};
                char path[128]{};
                std::snprintf(
                    key, sizeof(key), "%s_%s_%d", set.keyPrefix, kDirectionKeys[dir], frame);
                std::snprintf(path,
                              sizeof(path),
                              "textures/%s/%s_%d.png",
                              set.folder,
                              kDirectionFiles[dir],
                              frame);
                loadOptionalTexture(key, path);
            }
        }
    }

    // Idle pose per facing direction, with unarmed, knife and pistol variants.
    struct IdleSet {
        const char* keyPrefix;
        const char* filePrefix;
    };
    static constexpr std::array<IdleSet, 3> kIdleSets{{
        {"player_idle", "unarmed"},
        {"player_idle_knife", "knife"},
        {"player_idle_pistol", "pistol"},
    }};
    for (const auto& set : kIdleSets) {
        for (const char* dir : kDirectionKeys) {
            char key[48]{};
            char path[96]{};
            std::snprintf(key, sizeof(key), "%s_%s", set.keyPrefix, dir);
            std::snprintf(
                path, sizeof(path), "textures/spoczynek/%s_%s.png", set.filePrefix, dir);
            loadOptionalTexture(key, path);
        }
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

const Texture* AssetManager::getTexture(const std::string& key) const {
    const auto it = textures_.find(key);
    return it == textures_.end() ? nullptr : it->second.get();
}

} // namespace hackathon
