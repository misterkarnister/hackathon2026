#include "AssetManager.hpp"

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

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
    spriteFrames_.clear();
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
    const auto loadPixelTexture = [this](const char* key, const char* path) {
        if (!loadOptionalTexture(key, path)) {
            return;
        }
        const Texture* texture = getTexture(key);
        if (texture != nullptr && texture->valid() &&
            !SDL_SetTextureScaleMode(texture->get(), SDL_SCALEMODE_NEAREST)) {
            std::fprintf(stderr,
                         "[AssetManager] Could not set nearest-neighbor scaling for '%s': %s\n",
                         path,
                         SDL_GetError());
        }
    };

    struct FallbackTextureEntry {
        const char* key;
        std::initializer_list<const char*> candidates;
    };

    const FallbackTextureEntry kCoreTexturesWithFallbacks[] = {
        {"tile_floor", {"textures/tile_floor.png"}},
        {"tile_wall_top", {"textures/tile_wall_top.png"}},
        {"tile_wall_front", {"textures/tile_wall_front.png"}},
        {"tile_door", {"textures/tile_door.png"}},
        {"player_idle",
         {"textures/Klatki_Bohater/przod_1.png", "textures/player_idle.png"}},
        {"enemy_common",
         {"textures/enemy_common.png",
          "textures/slimak_4kierunki_64x64_paczka/slimak_baza_64x64.png",
          "textures/slimak_mutant_incomplete/slimak_baza_64x64.png"}},
        {"enemy_dead",
         {"textures/enemy_dead.png",
          "textures/slimak_4kierunki_64x64_paczka/smierc_4.png",
          "textures/slimak_mutant_incomplete/smierc_4.png"}},
        {"enemy_boss",
         {"textures/enemy_boss.png",
          "textures/boss_kakapotwor_96x96_komplet/boss_baza_96x96.png",
          "textures/Boss_Incomplete/kakapotwor.png"}},
        {"enemy_boss_dead",
         {"textures/enemy_boss_dead.png",
          "textures/boss_kakapotwor_96x96_komplet/smierc_4.png"}},
        {"item_melee",
         {"textures/item_melee.png",
          "textures/bron_test.png",
          "textures/bro\xC5\x84_test.png"}},
        {"item_knife", {"textures/postac_z_nozem/noz_64x64.png"}},
        {"item_pistol",
         {"textures/postac_z_pistoletem/pistolet_64x64.png",
          "textures/item_pistol.png"}},
        {"item_medkit", {"textures/item_medkit.png", "textures/apteczka.png"}},
        {"item_key", {"textures/item_key.png", "textures/klucz.png"}},
        {"item_note",
         {"textures/item_note.png",
          "textures/kartka.png",
          "textures/stronanotatnik_test.png"}},
    };

    for (const auto& entry : kCoreTexturesWithFallbacks) {
        loadOptionalTextureWithFallbacks(entry.key, entry.candidates);
    }

    struct TextureEntry {
        const char* key;
        const char* relativePath;
    };

    constexpr TextureEntry kExpectedTextures[] = {
        {"placeholder", "textures/placeholder.png"},
        {"light_cone", "textures/light_cone.png"},
        {"item_ammo", "textures/item_ammo.png"},
        {"obj_chest", "textures/obj_chest.png"},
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
    };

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
                loadPixelTexture(key, path);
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
            loadPixelTexture(key, path);
        }
    }

    struct HexOverlaySet {
        const char* key;
        const char* directory;
        const char* filePrefix;
    };
    static constexpr HexOverlaySet kHexOverlaySets[] = {
        {"eye", "oko", "oko"},
        {"hand", "reka", "reka"},
        {"veins", "zyly", "zyly"},
    };
    for (const auto& set : kHexOverlaySets) {
        for (const char* state : {"idle", "chod_przod", "chod_lewo", "chod_prawo", "chod_tyl"}) {
            char key[64]{};
            char path[160]{};
            std::snprintf(key, sizeof(key), "hex_overlay_%s_%s", set.key, state);
            std::snprintf(path,
                          sizeof(path),
                          "textures/nakladki_5_stanow_v2_64x64/%s/%s_%s.png",
                          set.directory,
                          set.filePrefix,
                          state);
            loadPixelTexture(key, path);
        }
    }

    for (std::size_t dir = 0; dir < kDirectionKeys.size(); ++dir) {
        for (int frame = 1; frame <= 4; ++frame) {
            char key[64]{};
            char path[160]{};
            std::snprintf(key,
                          sizeof(key),
                          "hex_transform_%s_%d",
                          kDirectionKeys[dir],
                          frame);
            std::snprintf(path,
                          sizeof(path),
                          "textures/przemiana_idle_64x64/klatki/przemiana_%s_%d.png",
                          kDirectionFiles[dir],
                          frame);
            loadPixelTexture(key, path);
        }
    }
    for (int frame = 1; frame <= 4; ++frame) {
        char key[64]{};
        char path[128]{};
        std::snprintf(key, sizeof(key), "hex_transform_overlay_%d", frame);
        std::snprintf(path,
                      sizeof(path),
                      "textures/przemiana_idle_64x64/nakladki/nakladka_przemiany_%d.png",
                      frame);
        loadPixelTexture(key, path);
    }

    // Player attack sheets are single-image 4x4 grids (rows = directions,
    // columns = frames) exported with an opaque checkerboard instead of alpha,
    // so they are loaded through the background-keying path.
    // Only the melee swing has a dedicated sheet. Pistol shots keep the normal
    // weapon-in-hand walk/idle pose, so the gunshot sheet is no longer loaded.
    loadKeyedSpriteSheet("player_knife_swing_sheet",
                         "textures/animation_player_knife_swing.png");

    // Enemy animation frames. The common enemy (slimak) has directional walk and
    // attack cycles, while the boss uses one walk cycle and three attack variants.
    constexpr int kEnemyFrameCount = 4;
    for (std::size_t dir = 0; dir < kDirectionKeys.size(); ++dir) {
        for (int frame = 1; frame <= kEnemyFrameCount; ++frame) {
            char key[64]{};
            char path[160]{};

            std::snprintf(key,
                          sizeof(key),
                          "enemy_common_walk_%s_%d",
                          kDirectionKeys[dir],
                          frame);
            std::snprintf(path,
                          sizeof(path),
                          "textures/slimak_4kierunki_64x64_paczka/%s_%d.png",
                          kDirectionFiles[dir],
                          frame);
            loadOptionalTexture(key, path);

            std::snprintf(key,
                          sizeof(key),
                          "enemy_common_attack_%s_%d",
                          kDirectionKeys[dir],
                          frame);
            std::snprintf(path,
                          sizeof(path),
                          "textures/slimak_4kierunki_64x64_paczka/atak_%s_%d.png",
                          kDirectionFiles[dir],
                          frame);
            loadOptionalTexture(key, path);

            std::snprintf(key,
                          sizeof(key),
                          "enemy_boss_walk_%s_%d",
                          kDirectionKeys[dir],
                          frame);
            std::snprintf(path,
                          sizeof(path),
                          "textures/boss_kakapotwor_96x96_komplet/%s_%d.png",
                          kDirectionFiles[dir],
                          frame);
            loadOptionalTexture(key, path);

            for (int variant = 1; variant <= 3; ++variant) {
                std::snprintf(key,
                              sizeof(key),
                              "enemy_boss_attack%d_%d",
                              variant,
                              frame);
                std::snprintf(path,
                              sizeof(path),
                              "textures/boss_kakapotwor_96x96_komplet/atak%d_%d.png",
                              variant,
                              frame);
                loadOptionalTexture(key, path);
            }
        }
    }

    for (int frame = 1; frame <= kEnemyFrameCount; ++frame) {
        char key[64]{};
        char path[160]{};

        std::snprintf(key, sizeof(key), "enemy_common_death_%d", frame);
        std::snprintf(path,
                      sizeof(path),
                      "textures/slimak_4kierunki_64x64_paczka/smierc_%d.png",
                      frame);
        loadOptionalTexture(key, path);

        std::snprintf(key, sizeof(key), "enemy_boss_death_%d", frame);
        std::snprintf(path,
                      sizeof(path),
                      "textures/boss_kakapotwor_96x96_komplet/smierc_%d.png",
                      frame);
        loadOptionalTexture(key, path);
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
    return loadOptionalTextureWithFallbacks(
        key, {primaryRelativePath.c_str(), fallbackRelativePath.c_str()});
}

bool AssetManager::loadOptionalTextureWithFallbacks(
    const std::string& key,
    std::initializer_list<const char*> candidateRelativePaths) {
    if (renderer_ == nullptr) {
        return false;
    }

    std::error_code ec;
    int index = 0;
    const char* firstPath = nullptr;
    for (const char* candidate : candidateRelativePaths) {
        if (candidate == nullptr || candidate[0] == '\0') {
            ++index;
            continue;
        }
        if (firstPath == nullptr) {
            firstPath = candidate;
        }
        const std::filesystem::path resolved = resolvePath(candidate);
        if (std::filesystem::exists(resolved, ec) && loadTexture(key, candidate)) {
            if (index > 0) {
                std::printf("[AssetManager] Loaded fallback texture '%s' for key '%s'.\n",
                            candidate, key.c_str());
            }
            return true;
        }
        ++index;
    }

    std::printf("[AssetManager] Optional texture '%s' missing; procedural fallback active.\n",
                firstPath != nullptr ? firstPath : key.c_str());
    return false;
}

bool AssetManager::loadKeyedSpriteSheet(const std::string& key,
                                        const std::string& relativePath) {
    if (renderer_ == nullptr) {
        return false;
    }

    const std::filesystem::path resolved = resolvePath(relativePath);
    std::error_code ec;
    if (!std::filesystem::exists(resolved, ec)) {
        std::printf("[AssetManager] Optional sprite sheet '%s' missing; skipped.\n",
                    relativePath.c_str());
        return false;
    }

    const std::string utf8Path = resolvePathUtf8(relativePath);
    SDL_Surface* raw = IMG_Load(utf8Path.c_str());
    if (raw == nullptr) {
        std::fprintf(stderr, "IMG_Load failed for '%s': %s\n", utf8Path.c_str(), SDL_GetError());
        return false;
    }

    SDL_Surface* surface = SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(raw);
    if (surface == nullptr) {
        std::fprintf(stderr, "SDL_ConvertSurface failed for '%s': %s\n",
                     utf8Path.c_str(), SDL_GetError());
        return false;
    }

    const int width = surface->w;
    const int height = surface->h;
    const int pitch = surface->pitch;
    auto* pixels = static_cast<std::uint8_t*>(surface->pixels);

    // The exported checkerboard uses two near-neutral tones (gray ~219 and white
    // ~254) with no meaningful saturation, but the knife blade is also painted in
    // near-white. Keying every bright neutral pixel would punch holes in the
    // blade, so instead: flood-fill the background in from the sheet border, then
    // remove enclosed pockets only when they contain both checker tones.
    const auto pixelAt = [&](int x, int y) -> std::uint8_t* {
        return pixels + static_cast<std::size_t>(y) * pitch +
               static_cast<std::size_t>(x) * 4;
    };
    const auto brightNeutral = [&](int x, int y) {
        const std::uint8_t* px = pixelAt(x, y);
        const int r = px[0];
        const int g = px[1];
        const int b = px[2];
        const int maxChannel = std::max({r, g, b});
        const int minChannel = std::min({r, g, b});
        const int luma = (r + g + b) / 3;
        return maxChannel - minChannel <= 16 && luma >= 195;
    };

    const std::size_t pixelCount =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    // 0 = unvisited, 1 = keyed background, 2 = preserved enclosed art.
    std::vector<std::uint8_t> state(pixelCount, 0);
    std::vector<int> stack;
    stack.reserve(4096);

    const auto seedBackground = [&](int x, int y) {
        const std::size_t index = static_cast<std::size_t>(y) * width + x;
        if (state[index] != 0 || !brightNeutral(x, y)) {
            return;
        }
        state[index] = 1;
        stack.push_back(static_cast<int>(index));
    };

    for (int x = 0; x < width; ++x) {
        seedBackground(x, 0);
        seedBackground(x, height - 1);
    }
    for (int y = 1; y + 1 < height; ++y) {
        seedBackground(0, y);
        seedBackground(width - 1, y);
    }
    while (!stack.empty()) {
        const int index = stack.back();
        stack.pop_back();
        const int x = index % width;
        const int y = index / width;
        if (x > 0) {
            seedBackground(x - 1, y);
        }
        if (x + 1 < width) {
            seedBackground(x + 1, y);
        }
        if (y > 0) {
            seedBackground(x, y - 1);
        }
        if (y + 1 < height) {
            seedBackground(x, y + 1);
        }
    }

    // Enclosed background pockets (between an arm and the body, for example)
    // contain both checker tones. Flat white regions such as the knife blade do
    // not, so they are kept.
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const std::size_t startIndex =
                static_cast<std::size_t>(y) * width + x;
            if (state[startIndex] != 0 || !brightNeutral(x, y)) {
                continue;
            }
            std::vector<int> cells;
            state[startIndex] = 2;
            stack.push_back(static_cast<int>(startIndex));
            std::size_t grayTone = 0;
            while (!stack.empty()) {
                const int index = stack.back();
                stack.pop_back();
                cells.push_back(index);
                const int cx = index % width;
                const int cy = index / width;
                const std::uint8_t* px = pixelAt(cx, cy);
                if ((px[0] + px[1] + px[2]) / 3 <= 242) {
                    ++grayTone;
                }
                const auto visit = [&](int nx, int ny) {
                    const std::size_t next =
                        static_cast<std::size_t>(ny) * width + nx;
                    if (state[next] == 0 && brightNeutral(nx, ny)) {
                        state[next] = 2;
                        stack.push_back(static_cast<int>(next));
                    }
                };
                if (cx > 0) {
                    visit(cx - 1, cy);
                }
                if (cx + 1 < width) {
                    visit(cx + 1, cy);
                }
                if (cy > 0) {
                    visit(cx, cy - 1);
                }
                if (cy + 1 < height) {
                    visit(cx, cy + 1);
                }
            }
            if (grayTone * 5 >= cells.size()) {
                for (const int index : cells) {
                    state[static_cast<std::size_t>(index)] = 1;
                }
            }
        }
    }

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            if (state[static_cast<std::size_t>(y) * width + x] == 1) {
                pixelAt(x, y)[3] = 0;
            }
        }
    }

    // Record the visible bounds of every 4x4 cell so the renderer can draw each
    // frame cropped to its content and plant the character's feet correctly.
    std::vector<SpriteSheetFrame> frames;
    const int columns = 4;
    const int rows = 4;
    const int cellWidth = width / columns;
    const int cellHeight = height / rows;
    frames.reserve(static_cast<std::size_t>(columns * rows));
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            const int cellX0 = column * cellWidth;
            const int cellY0 = row * cellHeight;
            int minX = cellX0 + cellWidth;
            int minY = cellY0 + cellHeight;
            int maxX = cellX0 - 1;
            int maxY = cellY0 - 1;
            for (int y = cellY0; y < cellY0 + cellHeight; ++y) {
                const std::uint8_t* rowPixels =
                    pixels + static_cast<std::size_t>(y) * pitch;
                for (int x = cellX0; x < cellX0 + cellWidth; ++x) {
                    if (rowPixels[static_cast<std::size_t>(x) * 4 + 3] > 8) {
                        minX = std::min(minX, x);
                        minY = std::min(minY, y);
                        maxX = std::max(maxX, x);
                        maxY = std::max(maxY, y);
                    }
                }
            }

            SpriteSheetFrame frame{};
            if (maxX < minX || maxY < minY) {
                frame.source = SDL_FRect{static_cast<float>(cellX0),
                                         static_cast<float>(cellY0),
                                         static_cast<float>(cellWidth),
                                         static_cast<float>(cellHeight)};
                frame.feetAnchorX = static_cast<float>(cellX0) + cellWidth * 0.5f;
            } else {
                frame.source = SDL_FRect{
                    static_cast<float>(minX),
                    static_cast<float>(minY),
                    static_cast<float>(maxX - minX + 1),
                    static_cast<float>(maxY - minY + 1),
                };

                // Median x of the opaque pixels in the lowest fifth of the cell
                // approximates the spot between the feet, which is what should stay
                // fixed on screen while the arms and weapon move.
                const int footBandStart = minY + (maxY - minY + 1) * 4 / 5;
                std::vector<int> footXs;
                footXs.reserve(static_cast<std::size_t>(maxX - minX + 1) * 8);
                for (int y = footBandStart; y <= maxY; ++y) {
                    const std::uint8_t* rowPixels =
                        pixels + static_cast<std::size_t>(y) * pitch;
                    for (int x = minX; x <= maxX; ++x) {
                        if (rowPixels[static_cast<std::size_t>(x) * 4 + 3] > 8) {
                            footXs.push_back(x);
                        }
                    }
                }
                if (!footXs.empty()) {
                    const auto middle = footXs.begin() + footXs.size() / 2;
                    std::nth_element(footXs.begin(), middle, footXs.end());
                    frame.feetAnchorX = static_cast<float>(*middle);
                } else {
                    frame.feetAnchorX =
                        static_cast<float>(minX) + (maxX - minX + 1) * 0.5f;
                }
            }
            frames.push_back(frame);
        }
    }

    auto texture = std::make_unique<Texture>();
    if (!texture->loadFromSurface(renderer_, surface)) {
        SDL_DestroySurface(surface);
        return false;
    }
    SDL_DestroySurface(surface);

    textures_.insert_or_assign(key, std::move(texture));
    spriteFrames_.insert_or_assign(key, std::move(frames));
    return true;
}

const Texture* AssetManager::getTexture(const std::string& key) const {
    const auto it = textures_.find(key);
    return it == textures_.end() ? nullptr : it->second.get();
}

const std::vector<SpriteSheetFrame>* AssetManager::getSpriteFrames(
    const std::string& key) const {
    const auto it = spriteFrames_.find(key);
    return it == spriteFrames_.end() ? nullptr : &it->second;
}

} // namespace hackathon
