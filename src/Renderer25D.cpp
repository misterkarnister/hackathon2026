#include "Renderer25D.hpp"

#include "AssetManager.hpp"
#include "Enemy.hpp"
#include "Notebook.hpp"
#include "Player.hpp"
#include "Room.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <numbers>
#include <sstream>

namespace hackathon {

namespace {
constexpr float kPlayerAuraRadius = 104.0f;
constexpr float kPlayerCoreGlowRadius = 52.0f;

std::string firstContentLine(const std::string& content) {
    std::size_t pos = 0;
    while (pos <= content.size()) {
        const std::size_t breakPos = content.find('\n', pos);
        const std::size_t lineEnd =
            (breakPos == std::string::npos) ? content.size() : breakPos;

        std::size_t first = pos;
        while (first < lineEnd &&
               (content[first] == ' ' || content[first] == '\t' ||
                content[first] == '\r')) {
            ++first;
        }
        std::size_t last = lineEnd;
        while (last > first &&
               (content[last - 1] == ' ' || content[last - 1] == '\t' ||
                content[last - 1] == '\r')) {
            --last;
        }
        if (last > first) {
            return content.substr(first, last - first);
        }

        if (breakPos == std::string::npos) {
            break;
        }
        pos = breakPos + 1;
    }
    return {};
}

// Wall inscriptions reuse the first content line from the Notebook catalog:
// numeric codes are compacted ("4 7 _ _" -> "47__"), word-like inscriptions
// keep a single short word that fits the wall face.
std::string posterWallGlyph(const Notebook& notebook, const std::string& posterId) {
    const NoteEntry* entry = notebook.findNote(posterId);
    if (entry == nullptr) {
        return {};
    }

    const std::string line = firstContentLine(entry->content);
    if (line.empty()) {
        return {};
    }

    bool codeLike = true;
    std::string compact;
    for (const char c : line) {
        const unsigned char uc = static_cast<unsigned char>(c);
        if (std::isdigit(uc) != 0 || c == '_') {
            compact.push_back(c);
        } else if (c == ' ' || c == '\t' || c == '.' || c == '-' || c == '/' ||
                   c == ':') {
            continue;
        } else {
            codeLike = false;
            break;
        }
    }
    if (codeLike && !compact.empty()) {
        compact.resize(std::min<std::size_t>(compact.size(), 8));
        return compact;
    }

    std::istringstream words(line);
    std::string word;
    words >> word;
    word.resize(std::min<std::size_t>(word.size(), 8));
    return word;
}

const char* enemyFacingKey(EnemyFacing facing) {
    switch (facing) {
        case EnemyFacing::Up:
            return "back";
        case EnemyFacing::Left:
            return "left";
        case EnemyFacing::Right:
            return "right";
        case EnemyFacing::Down:
        default:
            return "front";
    }
}
} // namespace

Renderer25D::~Renderer25D() {
    shutdown();
}

bool Renderer25D::init(SDL_Renderer* renderer) {
    if (renderer == nullptr) {
        std::fprintf(stderr, "Renderer25D::init requires a valid SDL_Renderer\n");
        return false;
    }

    renderer_ = renderer;
    SDL_GetRenderOutputSize(renderer_, &viewportWidth_, &viewportHeight_);
    if (viewportWidth_ <= 0) {
        viewportWidth_ = 1280;
    }
    if (viewportHeight_ <= 0) {
        viewportHeight_ = 720;
    }

    return ensureLightmapSize(viewportWidth_, viewportHeight_);
}

void Renderer25D::shutdown() {
    if (lightmapTexture_ != nullptr) {
        SDL_DestroyTexture(lightmapTexture_);
        lightmapTexture_ = nullptr;
    }
    lightmapWidth_ = 0;
    lightmapHeight_ = 0;
    renderQueue_.clear();
    renderer_ = nullptr;
}

void Renderer25D::clearFogOfWar() {
    std::fill(discoveredFogTiles_.begin(), discoveredFogTiles_.end(), 0);
}

void Renderer25D::updateCamera(Vec2 playerWorldPos) {
    if (renderer_ != nullptr) {
        SDL_GetRenderOutputSize(renderer_, &viewportWidth_, &viewportHeight_);
    }

    cameraWorld_ = Vec2{std::round(playerWorldPos.x), std::round(playerWorldPos.y)};
}

Vec2 Renderer25D::worldToScreen(Vec2 worldPos) const {
    return Vec2{
        worldPos.x - cameraWorld_.x + static_cast<float>(viewportWidth_) * 0.5f,
        worldPos.y - cameraWorld_.y + static_cast<float>(viewportHeight_) * 0.5f,
    };
}

Vec2 Renderer25D::screenToWorld(Vec2 screenPos) const {
    return Vec2{
        screenPos.x - static_cast<float>(viewportWidth_) * 0.5f + cameraWorld_.x,
        screenPos.y - static_cast<float>(viewportHeight_) * 0.5f + cameraWorld_.y,
    };
}

bool Renderer25D::isPointInFlashlightCone(const Room& room,
                                          const Player& player,
                                          Vec2 targetWorldPos) {
    const Vec2 origin = player.flashlightOriginWorld();
    const Vec2 toTarget = targetWorldPos - origin;
    const float dist = toTarget.length();
    if (dist <= 12.0f) {
        return true;
    }
    if (player.senses().flashlightDisabled) {
        // Wypalone Zyly keeps a 224 px (3.5-tile) personal visibility circle.
        return dist <= 224.0f && room.hasLineOfSight(origin, targetWorldPos);
    }
    if (dist <= 86.0f && room.hasLineOfSight(origin, targetWorldPos)) {
        return true;
    }
    if (dist > player.senses().visionRange) {
        return false;
    }

    const Vec2 dir = toTarget * (1.0f / dist);
    const Vec2 aim = player.aimDirection();
    const float dot = dir.x * aim.x + dir.y * aim.y;
    const float cross = aim.x * dir.y - aim.y * dir.x;
    const float relativeAngle = std::atan2(cross, dot);
    const float coneCenter = player.senses().visionConeCenterRad;
    const float halfAngle = player.senses().visionHalfAngleRad;
    if (relativeAngle < coneCenter - halfAngle ||
        relativeAngle > coneCenter + halfAngle) {
        return false;
    }

    return room.hasLineOfSight(origin, targetWorldPos);
}

bool Renderer25D::isFogTileDiscovered(int tx, int ty) const {
    if (tx < 0 || ty < 0) {
        return false;
    }
    const std::size_t index =
        static_cast<std::size_t>(ty) * static_cast<std::size_t>(fogWidth_);
    if (fogWidth_ <= 0 || index >= discoveredFogTiles_.size()) {
        return false;
    }
    const std::size_t tileIndex =
        index + static_cast<std::size_t>(tx);
    return tileIndex < discoveredFogTiles_.size() &&
           discoveredFogTiles_[tileIndex] != 0;
}

void Renderer25D::updateFogOfWar(const Room& room,
                                 const Player& player,
                                 const SceneOverlayState& overlay) {
    (void)overlay;
    const std::size_t tileCount =
        static_cast<std::size_t>(room.width()) *
        static_cast<std::size_t>(room.height());
    if (discoveredFogTiles_.size() != tileCount ||
        fogWidth_ != room.width()) {
        discoveredFogTiles_.assign(tileCount, 0);
        fogWidth_ = room.width();
    }

    for (int ty = 0; ty < room.height(); ++ty) {
        for (int tx = 0; tx < room.width(); ++tx) {
            const Vec2 center = room.tileCenterWorld(tx, ty);
            if (isPointInFlashlightCone(room, player, center)) {
                discoveredFogTiles_[static_cast<std::size_t>(ty) *
                                        static_cast<std::size_t>(room.width()) +
                                    static_cast<std::size_t>(tx)] = 1;
            }
        }
    }
}

bool Renderer25D::isWorldPositionVisible(const Room& room,
                                         const Player& player,
                                         const SceneOverlayState& overlay,
                                         Vec2 worldPos) const {
    if (overlay.menuBackground) {
        // The title screen keeps the player's darkness. No dynamic world objects
        // (hex altars, glass, props, enemies, notes, items) are drawn there, so
        // the flythrough only shows the dim static architecture.
        return false;
    }

    if (isPointInFlashlightCone(room, player, worldPos)) {
        return true;
    }

    if (overlay.echolocationPulses != nullptr) {
        for (const auto& pulse : *overlay.echolocationPulses) {
            const float dist = (worldPos - pulse.originWorld).length();
            const float progress =
                1.0f - std::clamp(pulse.timer /
                                      std::max(0.001f, pulse.duration),
                                  0.0f,
                                  1.0f);
            const float radius = pulse.maxRadius * progress;
            if (std::abs(dist - radius) <= Room::kTileSize * 0.55f &&
                dist <= pulse.maxRadius &&
                room.hasLineOfSight(pulse.originWorld, worldPos)) {
                return true;
            }
        }
    }
    return false;
}

bool Renderer25D::ensureLightmapSize(int width, int height) {
    if (renderer_ == nullptr || width <= 0 || height <= 0) {
        return false;
    }

    if (lightmapTexture_ != nullptr && lightmapWidth_ == width && lightmapHeight_ == height) {
        return true;
    }

    if (lightmapTexture_ != nullptr) {
        SDL_DestroyTexture(lightmapTexture_);
        lightmapTexture_ = nullptr;
    }

    lightmapTexture_ = SDL_CreateTexture(
        renderer_, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, width, height);
    if (lightmapTexture_ == nullptr) {
        std::fprintf(stderr, "SDL_CreateTexture (lightmap) failed: %s\n", SDL_GetError());
        return false;
    }

    if (!SDL_SetTextureBlendMode(lightmapTexture_, SDL_BLENDMODE_MOD)) {
        std::fprintf(stderr, "SDL_SetTextureBlendMode (MOD) failed: %s\n", SDL_GetError());
    }

    lightmapWidth_ = width;
    lightmapHeight_ = height;
    return true;
}

void Renderer25D::drawTextureOrRect(const AssetManager& assets,
                                    const std::string& textureKey,
                                    const SDL_FRect& dstRect,
                                    ColorRGBA fallbackColor) {
    drawTextureTintedOrRect(
        assets, textureKey, dstRect, ColorRGBA{255, 255, 255, 255}, fallbackColor);
}

void Renderer25D::drawTextureTintedOrRect(const AssetManager& assets,
                                          const std::string& textureKey,
                                          const SDL_FRect& dstRect,
                                          ColorRGBA tint,
                                          ColorRGBA fallbackColor) {
    if (const Texture* tex = assets.getTexture(textureKey);
        tex != nullptr && tex->valid()) {
        tex->setColorMod(tint.r, tint.g, tint.b);
        tex->render(renderer_, dstRect);
        tex->setColorMod(255, 255, 255);
        return;
    }

    SDL_SetRenderDrawBlendMode(
        renderer_, fallbackColor.a < 255 ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(
        renderer_, fallbackColor.r, fallbackColor.g, fallbackColor.b, fallbackColor.a);
    SDL_RenderFillRect(renderer_, &dstRect);
}

void Renderer25D::drawItemGraphic(const AssetManager& assets,
                                  const ItemInstance& item,
                                  const SDL_FRect& dstRect) {
    if (const Texture* tex = assets.getTexture(item.textureKey());
        tex != nullptr && tex->valid()) {
        tex->render(renderer_, dstRect);
        return;
    }

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    switch (item.type) {
        case ItemType::MeleeWeapon: {
            const SDL_FRect shaft{
                dstRect.x + dstRect.w * 0.15f,
                dstRect.y + dstRect.h * 0.36f,
                dstRect.w * 0.70f,
                dstRect.h * 0.28f,
            };
            const SDL_FRect flange{
                dstRect.x + dstRect.w * 0.68f,
                dstRect.y + dstRect.h * 0.24f,
                dstRect.w * 0.20f,
                dstRect.h * 0.52f,
            };
            SDL_SetRenderDrawColor(renderer_, 154, 160, 172, 255);
            SDL_RenderFillRect(renderer_, &shaft);
            SDL_SetRenderDrawColor(renderer_, 118, 86, 68, 255);
            SDL_RenderFillRect(renderer_, &flange);
            break;
        }
        case ItemType::Pistol: {
            const SDL_FRect slide{
                dstRect.x + dstRect.w * 0.16f,
                dstRect.y + dstRect.h * 0.26f,
                dstRect.w * 0.68f,
                dstRect.h * 0.26f,
            };
            const SDL_FRect grip{
                dstRect.x + dstRect.w * 0.22f,
                dstRect.y + dstRect.h * 0.48f,
                dstRect.w * 0.26f,
                dstRect.h * 0.34f,
            };
            SDL_SetRenderDrawColor(renderer_, 92, 102, 118, 255);
            SDL_RenderFillRect(renderer_, &slide);
            SDL_SetRenderDrawColor(renderer_, 58, 52, 48, 255);
            SDL_RenderFillRect(renderer_, &grip);
            break;
        }
        case ItemType::PistolAmmo: {
            const SDL_FRect box{
                dstRect.x + dstRect.w * 0.18f,
                dstRect.y + dstRect.h * 0.25f,
                dstRect.w * 0.64f,
                dstRect.h * 0.52f,
            };
            const SDL_FRect brassStrip{
                dstRect.x + dstRect.w * 0.24f,
                dstRect.y + dstRect.h * 0.32f,
                dstRect.w * 0.52f,
                dstRect.h * 0.18f,
            };
            SDL_SetRenderDrawColor(renderer_, 76, 94, 68, 255);
            SDL_RenderFillRect(renderer_, &box);
            SDL_SetRenderDrawColor(renderer_, 224, 186, 84, 255);
            SDL_RenderFillRect(renderer_, &brassStrip);
            break;
        }
        case ItemType::Medkit: {
            const SDL_FRect pouch{
                dstRect.x + dstRect.w * 0.16f,
                dstRect.y + dstRect.h * 0.20f,
                dstRect.w * 0.68f,
                dstRect.h * 0.60f,
            };
            const SDL_FRect crossH{
                dstRect.x + dstRect.w * 0.30f,
                dstRect.y + dstRect.h * 0.43f,
                dstRect.w * 0.40f,
                dstRect.h * 0.14f,
            };
            const SDL_FRect crossV{
                dstRect.x + dstRect.w * 0.43f,
                dstRect.y + dstRect.h * 0.30f,
                dstRect.w * 0.14f,
                dstRect.h * 0.40f,
            };
            SDL_SetRenderDrawColor(renderer_, 224, 228, 232, 255);
            SDL_RenderFillRect(renderer_, &pouch);
            SDL_SetRenderDrawColor(renderer_, 52, 168, 92, 255);
            SDL_RenderFillRect(renderer_, &crossH);
            SDL_RenderFillRect(renderer_, &crossV);
            break;
        }
        case ItemType::Key: {
            const SDL_FRect bow{
                dstRect.x + dstRect.w * 0.16f,
                dstRect.y + dstRect.h * 0.30f,
                dstRect.w * 0.30f,
                dstRect.h * 0.40f,
            };
            const SDL_FRect blade{
                dstRect.x + dstRect.w * 0.44f,
                dstRect.y + dstRect.h * 0.42f,
                dstRect.w * 0.40f,
                dstRect.h * 0.14f,
            };
            const SDL_FRect teeth{
                dstRect.x + dstRect.w * 0.66f,
                dstRect.y + dstRect.h * 0.54f,
                dstRect.w * 0.14f,
                dstRect.h * 0.18f,
            };
            SDL_SetRenderDrawColor(renderer_, 232, 192, 72, 255);
            SDL_RenderFillRect(renderer_, &bow);
            SDL_RenderFillRect(renderer_, &blade);
            SDL_RenderFillRect(renderer_, &teeth);
            break;
        }
    }
}

void Renderer25D::drawScaledText(float x,
                                 float y,
                                 float scale,
                                 ColorRGBA color,
                                 const std::string& text) {
    if (renderer_ == nullptr || text.empty() || scale <= 0.0f) {
        return;
    }

    float prevScaleX = 1.0f;
    float prevScaleY = 1.0f;
    SDL_GetRenderScale(renderer_, &prevScaleX, &prevScaleY);

    SDL_SetRenderScale(renderer_, prevScaleX * scale, prevScaleY * scale);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);

    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, color.a);
    SDL_RenderDebugText(renderer_, (x + 1.5f) / scale, (y + 1.5f) / scale, text.c_str());

    SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a);
    SDL_RenderDebugText(renderer_, x / scale, y / scale, text.c_str());

    SDL_SetRenderScale(renderer_, prevScaleX, prevScaleY);
}

void Renderer25D::renderFloorPass(const Room& room,
                                  const AssetManager& assets,
                                  const Player& player,
                                  const SceneOverlayState& overlay,
                                  int minTx,
                                  int maxTx,
                                  int minTy,
                                  int maxTy) {
    constexpr float tileSize = Room::kTileSize;

    for (int ty = minTy; ty <= maxTy; ++ty) {
        for (int tx = minTx; tx <= maxTx; ++tx) {
            const TileType type = room.tileAt(tx, ty);
            if (type != TileType::Floor && type != TileType::Door) {
                continue;
            }

            const Vec2 worldCenter = room.tileCenterWorld(tx, ty);
            const bool safeTile = room.isSafeZoneAt(worldCenter);
            const Vec2 topLeft = worldToScreen(Vec2{
                static_cast<float>(tx) * tileSize,
                static_cast<float>(ty) * tileSize,
            });
            const SDL_FRect tileRect{topLeft.x, topLeft.y, tileSize, tileSize};

            const std::uint32_t tileHash =
                static_cast<std::uint32_t>(tx * 73856093) ^
                static_cast<std::uint32_t>(ty * 19349663);
            int shade = 216 + static_cast<int>(tileHash % 36u);
            if (((tileHash >> 8) % 7u) == 0u) {
                shade -= 16;
            }
            const auto clampChannel = [](int v) -> std::uint8_t {
                return static_cast<std::uint8_t>(std::clamp(v, 0, 255));
            };
            const ColorRGBA floorTint =
                safeTile
                    ? ColorRGBA{clampChannel(shade + 6), clampChannel(shade - 4),
                                clampChannel(shade - 14), 255}
                    : ColorRGBA{clampChannel(shade - 10), clampChannel(shade - 4),
                                clampChannel(shade), 255};

            const bool alt = ((tx + ty) & 1) != 0;
            const ColorRGBA floorColor = safeTile
                                             ? (alt ? ColorRGBA{52, 45, 40, 255}
                                                    : ColorRGBA{46, 39, 34, 255})
                                             : (alt ? ColorRGBA{42, 46, 56, 255}
                                                    : ColorRGBA{37, 41, 50, 255});
            drawTextureTintedOrRect(assets, "tile_floor", tileRect, floorTint, floorColor);

            SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer_, 12, 14, 20,
                                   assets.getTexture("tile_floor") != nullptr ? 48 : 90);
            SDL_RenderRect(renderer_, &tileRect);

            // Open doorway threshold on floor (closed doors render as 2.5D blocks!)
            if (type == TileType::Door) {
                const WorldDoor* door = room.findDoorAtTile(tx, ty);
                if (door == nullptr || door->open) {
                    const SDL_FRect threshold{
                        topLeft.x + 6.0f,
                        topLeft.y + 6.0f,
                        tileSize - 12.0f,
                        tileSize - 12.0f,
                    };
                    drawTextureTintedOrRect(assets,
                                            "tile_door",
                                            threshold,
                                            ColorRGBA{175, 175, 185, 255},
                                            ColorRGBA{68, 62, 54, 255});
                }
            }
        }
    }

    // Wall ambient occlusion floor shadows
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 4, 6, 10, 125);
    for (int ty = minTy; ty <= maxTy; ++ty) {
        for (int tx = minTx; tx <= maxTx; ++tx) {
            const TileType type = room.tileAt(tx, ty);
            if (type != TileType::Floor && type != TileType::Door) {
                continue;
            }

            const Vec2 topLeft = worldToScreen(Vec2{
                static_cast<float>(tx) * tileSize,
                static_cast<float>(ty) * tileSize,
            });

            if (room.isBlockingTile(tx, ty - 1)) {
                const SDL_FRect southShadow{topLeft.x, topLeft.y, tileSize, 16.0f};
                SDL_RenderFillRect(renderer_, &southShadow);
            }
            if (room.isBlockingTile(tx - 1, ty)) {
                const SDL_FRect eastShadow{topLeft.x, topLeft.y, 10.0f, tileSize};
                SDL_RenderFillRect(renderer_, &eastShadow);
            }
        }
    }

    renderFloorDecals(room, assets, player, overlay, minTx, maxTx, minTy, maxTy);
}

void Renderer25D::renderFloorDecals(const Room& room,
                                    const AssetManager& assets,
                                    const Player& player,
                                    const SceneOverlayState& overlay,
                                    int minTx,
                                    int maxTx,
                                    int minTy,
                                    int maxTy) {
    const auto drawRotatedQuad = [this](Vec2 center,
                                        float halfW,
                                        float halfH,
                                        float angleDeg,
                                        SDL_FColor c0,
                                        SDL_FColor c1) {
        const float rad = angleDeg * (std::numbers::pi_v<float> / 180.0f);
        const float cs = std::cos(rad);
        const float sn = std::sin(rad);
        const auto rot = [&](float lx, float ly) -> SDL_FPoint {
            return SDL_FPoint{
                center.x + lx * cs - ly * sn,
                center.y + lx * sn + ly * cs,
            };
        };
        const SDL_Vertex verts[4] = {
            {rot(-halfW, -halfH), c0, {0.0f, 0.0f}},
            {rot(halfW, -halfH), c1, {1.0f, 0.0f}},
            {rot(halfW, halfH), c1, {1.0f, 1.0f}},
            {rot(-halfW, halfH), c0, {0.0f, 1.0f}},
        };
        constexpr int indices[6] = {0, 1, 2, 0, 2, 3};
        SDL_RenderGeometry(renderer_, nullptr, verts, 4, indices, 6);
    };

    const auto drawPolygonFan = [this](Vec2 center,
                                       const float* radii,
                                       int count,
                                       float rotRad,
                                       float flattenY,
                                       SDL_FColor centerCol,
                                       SDL_FColor edgeCol) {
        if (count < 3 || count > 16) {
            return;
        }
        SDL_Vertex verts[17]{};
        verts[0] = {{center.x, center.y}, centerCol, {0.5f, 0.5f}};
        for (int i = 0; i < count; ++i) {
            const float theta =
                rotRad + (2.0f * std::numbers::pi_v<float> * static_cast<float>(i)) /
                             static_cast<float>(count);
            verts[i + 1] = {
                {center.x + std::cos(theta) * radii[i],
                 center.y + std::sin(theta) * radii[i] * flattenY},
                edgeCol,
                {0.0f, 0.0f},
            };
        }
        int indices[48]{};
        for (int i = 0; i < count; ++i) {
            indices[i * 3 + 0] = 0;
            indices[i * 3 + 1] = 1 + i;
            indices[i * 3 + 2] = 1 + ((i + 1) % count);
        }
        SDL_RenderGeometry(renderer_, nullptr, verts, count + 1, indices, count * 3);
    };

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);

    for (const auto& decal : room.decals()) {
        if (decal.kind == DecalKind::WallBlood) {
            continue;
        }
        if (decal.kind == DecalKind::BrokenGlass &&
            !isWorldPositionVisible(room, player, overlay, decal.position)) {
            continue;
        }
        if (decal.tileX < minTx - 1 || decal.tileX > maxTx + 1 ||
            decal.tileY < minTy - 1 || decal.tileY > maxTy + 1) {
            continue;
        }

        const Vec2 screenPos = worldToScreen(decal.position);
        const float s = decal.scale;

        const char* texKey = nullptr;
        switch (decal.kind) {
            case DecalKind::BloodPool:
                texKey = "prop_blood_pool";
                break;
            case DecalKind::BloodDrag:
                texKey = "prop_blood_drag";
                break;
            case DecalKind::OverturnedStroller:
                texKey = "prop_stroller";
                break;
            case DecalKind::CreepyTeddy:
                texKey = "prop_teddy";
                break;
            case DecalKind::ScatteredPapers:
                texKey = "prop_papers";
                break;
            case DecalKind::BrokenGlass:
                texKey = "prop_glass";
                break;
            case DecalKind::WallBlood:
                break;
        }

        if (texKey != nullptr) {
            if (const Texture* tex = assets.getTexture(texKey);
                tex != nullptr && tex->valid()) {
                const float size = 54.0f * s;
                const SDL_FRect dst{
                    screenPos.x - size * 0.5f,
                    screenPos.y - size * 0.5f,
                    size,
                    size,
                };
                tex->renderRotated(renderer_, dst, static_cast<double>(decal.angleDegrees));
                continue;
            }
        }

        const float rotRad = decal.angleDegrees * (std::numbers::pi_v<float> / 180.0f);

        switch (decal.kind) {
            case DecalKind::BloodPool: {
                float outerRadii[8]{};
                float innerRadii[8]{};
                for (int i = 0; i < 8; ++i) {
                    const std::uint32_t h =
                        (decal.variant * 2654435761u) ^ static_cast<std::uint32_t>(i * 977);
                    const float jitter = 0.72f + static_cast<float>(h % 45u) * 0.012f;
                    outerRadii[i] = 22.0f * s * jitter;
                    innerRadii[i] = 11.5f * s * jitter;
                }
                drawPolygonFan(screenPos,
                               outerRadii,
                               8,
                               rotRad,
                               0.72f,
                               SDL_FColor{0.36f, 0.04f, 0.06f, 0.85f},
                               SDL_FColor{0.26f, 0.03f, 0.05f, 0.76f});
                drawPolygonFan(Vec2{screenPos.x + 2.0f * s, screenPos.y + 1.0f * s},
                               innerRadii,
                               8,
                               rotRad + 0.4f,
                               0.68f,
                               SDL_FColor{0.19f, 0.02f, 0.03f, 0.92f},
                               SDL_FColor{0.24f, 0.03f, 0.04f, 0.82f});

                SDL_SetRenderDrawColor(renderer_, 86, 10, 14, 195);
                const SDL_FRect drop1{
                    screenPos.x + 20.0f * s, screenPos.y - 9.0f * s, 5.0f * s, 4.0f * s};
                const SDL_FRect drop2{
                    screenPos.x - 23.0f * s, screenPos.y + 7.0f * s, 4.0f * s, 3.0f * s};
                SDL_RenderFillRect(renderer_, &drop1);
                SDL_RenderFillRect(renderer_, &drop2);
                break;
            }

            case DecalKind::BloodDrag: {
                const float cs = std::cos(rotRad);
                const float sn = std::sin(rotRad);
                const Vec2 perp{-sn, cs};
                drawRotatedQuad(screenPos,
                                26.0f * s,
                                8.5f * s,
                                decal.angleDegrees,
                                SDL_FColor{0.34f, 0.04f, 0.06f, 0.84f},
                                SDL_FColor{0.24f, 0.03f, 0.04f, 0.34f});
                drawRotatedQuad(Vec2{screenPos.x + perp.x * 5.0f * s,
                                     screenPos.y + perp.y * 5.0f * s},
                                28.0f * s,
                                2.4f * s,
                                decal.angleDegrees,
                                SDL_FColor{0.44f, 0.05f, 0.07f, 0.86f},
                                SDL_FColor{0.28f, 0.03f, 0.05f, 0.25f});
                drawRotatedQuad(Vec2{screenPos.x - perp.x * 5.5f * s,
                                     screenPos.y - perp.y * 5.5f * s},
                                25.0f * s,
                                2.2f * s,
                                decal.angleDegrees,
                                SDL_FColor{0.40f, 0.04f, 0.06f, 0.82f},
                                SDL_FColor{0.26f, 0.03f, 0.05f, 0.22f});
                break;
            }

            case DecalKind::OverturnedStroller: {
                const float cs = std::cos(rotRad);
                const float sn = std::sin(rotRad);
                const auto toScreen = [&](float lx, float ly) -> Vec2 {
                    return Vec2{
                        screenPos.x + (lx * cs - ly * sn) * s,
                        screenPos.y + (lx * sn + ly * cs) * s,
                    };
                };

                float bloodR[6] = {15.0f * s, 12.0f * s, 16.0f * s, 11.0f * s, 14.0f * s, 13.0f * s};
                drawPolygonFan(toScreen(5.0f, 9.0f),
                               bloodR,
                               6,
                               rotRad + 0.3f,
                               0.65f,
                               SDL_FColor{0.28f, 0.03f, 0.05f, 0.82f},
                               SDL_FColor{0.20f, 0.02f, 0.04f, 0.68f});

                const Vec2 hoodA = toScreen(-16.0f, -10.0f);
                const Vec2 hoodB = toScreen(-2.0f, -15.0f);
                const Vec2 hoodC = toScreen(1.0f, 3.0f);
                const Vec2 hoodD = toScreen(-15.0f, 4.0f);
                const SDL_Vertex hoodVerts[4] = {
                    {{hoodA.x, hoodA.y}, SDL_FColor{0.26f, 0.22f, 0.19f, 0.96f}, {0.0f, 0.0f}},
                    {{hoodB.x, hoodB.y}, SDL_FColor{0.34f, 0.28f, 0.23f, 0.96f}, {1.0f, 0.0f}},
                    {{hoodC.x, hoodC.y}, SDL_FColor{0.22f, 0.18f, 0.16f, 0.96f}, {1.0f, 1.0f}},
                    {{hoodD.x, hoodD.y}, SDL_FColor{0.20f, 0.16f, 0.14f, 0.96f}, {0.0f, 1.0f}},
                };
                constexpr int hoodIdx[6] = {0, 1, 2, 0, 2, 3};
                SDL_RenderGeometry(renderer_, nullptr, hoodVerts, 4, hoodIdx, 6);

                drawRotatedQuad(toScreen(2.0f, -2.0f),
                                15.0f * s,
                                2.2f * s,
                                decal.angleDegrees - 8.0f,
                                SDL_FColor{0.22f, 0.24f, 0.28f, 1.0f},
                                SDL_FColor{0.22f, 0.24f, 0.28f, 1.0f});
                drawRotatedQuad(toScreen(15.0f, -8.0f),
                                9.0f * s,
                                1.8f * s,
                                decal.angleDegrees - 40.0f,
                                SDL_FColor{0.26f, 0.28f, 0.32f, 1.0f},
                                SDL_FColor{0.26f, 0.28f, 0.32f, 1.0f});

                const auto drawWheel = [&](Vec2 wc, float radius, float twist) {
                    const float wheelR[8] = {radius, radius, radius, radius,
                                             radius, radius, radius, radius};
                    drawPolygonFan(wc,
                                   wheelR,
                                   8,
                                   twist,
                                   0.78f,
                                   SDL_FColor{0.10f, 0.11f, 0.13f, 0.95f},
                                   SDL_FColor{0.16f, 0.17f, 0.20f, 0.98f});
                    SDL_SetRenderDrawColor(renderer_, 115, 120, 128, 220);
                    SDL_RenderLine(renderer_, wc.x - radius * 0.7f, wc.y, wc.x + radius * 0.7f, wc.y);
                    SDL_RenderLine(renderer_, wc.x, wc.y - radius * 0.55f, wc.x, wc.y + radius * 0.55f);
                };
                drawWheel(toScreen(-11.0f, 10.0f), 7.5f * s, 0.2f);
                drawWheel(toScreen(10.0f, 8.0f), 7.0f * s, -0.35f);
                break;
            }

            case DecalKind::CreepyTeddy: {
                const float cs = std::cos(rotRad);
                const float sn = std::sin(rotRad);
                const auto toScreen = [&](float lx, float ly) -> Vec2 {
                    return Vec2{
                        screenPos.x + (lx * cs - ly * sn) * s,
                        screenPos.y + (lx * sn + ly * cs) * s,
                    };
                };

                float stainR[6] = {10.0f * s, 8.5f * s, 11.0f * s, 7.5f * s, 9.5f * s, 8.0f * s};
                drawPolygonFan(toScreen(5.0f, -6.0f),
                               stainR,
                               6,
                               rotRad,
                               0.80f,
                               SDL_FColor{0.38f, 0.04f, 0.06f, 0.85f},
                               SDL_FColor{0.25f, 0.03f, 0.04f, 0.72f});

                drawRotatedQuad(toScreen(-8.0f, 2.0f),
                                5.5f * s,
                                3.0f * s,
                                decal.angleDegrees - 25.0f,
                                SDL_FColor{0.36f, 0.25f, 0.16f, 1.0f},
                                SDL_FColor{0.32f, 0.22f, 0.14f, 1.0f});
                drawRotatedQuad(toScreen(8.0f, 2.0f),
                                5.5f * s,
                                3.0f * s,
                                decal.angleDegrees + 22.0f,
                                SDL_FColor{0.36f, 0.25f, 0.16f, 1.0f},
                                SDL_FColor{0.32f, 0.22f, 0.14f, 1.0f});
                drawRotatedQuad(toScreen(-5.5f, 10.5f),
                                4.5f * s,
                                3.2f * s,
                                decal.angleDegrees + 60.0f,
                                SDL_FColor{0.34f, 0.23f, 0.15f, 1.0f},
                                SDL_FColor{0.30f, 0.20f, 0.13f, 1.0f});
                drawRotatedQuad(toScreen(5.5f, 10.5f),
                                4.5f * s,
                                3.2f * s,
                                decal.angleDegrees - 58.0f,
                                SDL_FColor{0.34f, 0.23f, 0.15f, 1.0f},
                                SDL_FColor{0.30f, 0.20f, 0.13f, 1.0f});

                drawRotatedQuad(toScreen(0.0f, 3.5f),
                                7.0f * s,
                                7.0f * s,
                                decal.angleDegrees,
                                SDL_FColor{0.42f, 0.30f, 0.19f, 1.0f},
                                SDL_FColor{0.36f, 0.25f, 0.16f, 1.0f});

                const float earR[6] = {3.6f * s, 3.6f * s, 3.6f * s, 3.6f * s, 3.6f * s, 3.6f * s};
                drawPolygonFan(toScreen(-6.0f, -11.0f),
                               earR,
                               6,
                               rotRad,
                               1.0f,
                               SDL_FColor{0.36f, 0.25f, 0.16f, 1.0f},
                               SDL_FColor{0.32f, 0.22f, 0.14f, 1.0f});
                drawPolygonFan(toScreen(6.0f, -11.0f),
                               earR,
                               6,
                               rotRad,
                               1.0f,
                               SDL_FColor{0.36f, 0.25f, 0.16f, 1.0f},
                               SDL_FColor{0.32f, 0.22f, 0.14f, 1.0f});

                const float headR[8] = {8.0f * s, 8.0f * s, 8.0f * s, 8.0f * s,
                                        8.0f * s, 8.0f * s, 8.0f * s, 8.0f * s};
                drawPolygonFan(toScreen(0.0f, -6.0f),
                               headR,
                               8,
                               rotRad,
                               0.92f,
                               SDL_FColor{0.46f, 0.33f, 0.21f, 1.0f},
                               SDL_FColor{0.40f, 0.28f, 0.18f, 1.0f});

                const float snoutR[6] = {3.4f * s, 3.2f * s, 3.4f * s, 3.2f * s, 3.4f * s, 3.2f * s};
                drawPolygonFan(toScreen(0.0f, -4.0f),
                               snoutR,
                               6,
                               rotRad,
                               0.80f,
                               SDL_FColor{0.60f, 0.46f, 0.32f, 1.0f},
                               SDL_FColor{0.55f, 0.41f, 0.28f, 1.0f});

                const Vec2 leftEye = toScreen(-3.0f, -7.8f);
                const Vec2 rightEye = toScreen(3.0f, -7.8f);
                const SDL_FRect buttonEye{
                    leftEye.x - 1.6f * s, leftEye.y - 1.6f * s, 3.2f * s, 3.2f * s};
                SDL_SetRenderDrawColor(renderer_, 16, 16, 20, 255);
                SDL_RenderFillRect(renderer_, &buttonEye);

                const SDL_FRect bloodyRing{
                    rightEye.x - 2.6f * s, rightEye.y - 2.4f * s, 5.2f * s, 5.0f * s};
                SDL_SetRenderDrawColor(renderer_, 168, 20, 26, 235);
                SDL_RenderFillRect(renderer_, &bloodyRing);
                const SDL_FRect hollowSocket{
                    rightEye.x - 1.5f * s, rightEye.y - 1.5f * s, 3.0f * s, 3.0f * s};
                SDL_SetRenderDrawColor(renderer_, 26, 5, 7, 255);
                SDL_RenderFillRect(renderer_, &hollowSocket);
                break;
            }

            case DecalKind::ScatteredPapers: {
                struct SheetSpec {
                    float dx;
                    float dy;
                    float ang;
                    float shade;
                };
                const SheetSpec sheets[3] = {
                    {-8.0f, -4.0f, decal.angleDegrees - 22.0f, 0.72f},
                    {6.0f, 5.0f, decal.angleDegrees + 18.0f, 0.78f},
                    {1.0f, -1.0f, decal.angleDegrees + 5.0f, 0.84f},
                };
                for (int i = 0; i < 3; ++i) {
                    const Vec2 sc{screenPos.x + sheets[i].dx * s,
                                  screenPos.y + sheets[i].dy * s};
                    const float sh = sheets[i].shade;
                    drawRotatedQuad(sc,
                                    7.5f * s,
                                    9.5f * s,
                                    sheets[i].ang,
                                    SDL_FColor{sh, sh - 0.02f, sh - 0.06f, 0.88f},
                                    SDL_FColor{sh - 0.06f, sh - 0.08f, sh - 0.12f, 0.86f});
                    SDL_SetRenderDrawColor(renderer_, 58, 60, 68, 165);
                    SDL_RenderLine(renderer_, sc.x - 4.0f * s, sc.y - 3.0f * s, sc.x + 4.0f * s, sc.y - 3.0f * s);
                    SDL_RenderLine(renderer_, sc.x - 4.0f * s, sc.y + 1.0f * s, sc.x + 3.0f * s, sc.y + 1.0f * s);
                    if (i == 2) {
                        const SDL_FRect stain{sc.x + 1.5f * s, sc.y + 2.5f * s, 5.0f * s, 4.5f * s};
                        SDL_SetRenderDrawColor(renderer_, 118, 16, 22, 195);
                        SDL_RenderFillRect(renderer_, &stain);
                    }
                }
                break;
            }

            case DecalKind::BrokenGlass: {
                struct ShardSpec {
                    float ox;
                    float oy;
                    float size;
                    float ang;
                };
                const ShardSpec shards[6] = {
                    {-10.0f, -6.0f, 8.5f, 0.3f},
                    {4.0f, -9.0f, 7.0f, 1.4f},
                    {11.0f, 2.0f, 9.5f, 2.2f},
                    {-4.0f, 8.0f, 8.0f, 3.8f},
                    {2.0f, 1.0f, 6.5f, 0.9f},
                    {-13.0f, 5.0f, 6.0f, 5.1f},
                };
                for (const auto& sh : shards) {
                    const float a = rotRad + sh.ang;
                    const Vec2 p0{screenPos.x + sh.ox * s + std::cos(a) * sh.size * s,
                                  screenPos.y + sh.oy * s + std::sin(a) * sh.size * s};
                    const Vec2 p1{
                        screenPos.x + sh.ox * s + std::cos(a + 2.2f) * sh.size * 0.55f * s,
                        screenPos.y + sh.oy * s + std::sin(a + 2.2f) * sh.size * 0.55f * s};
                    const Vec2 p2{
                        screenPos.x + sh.ox * s + std::cos(a - 2.4f) * sh.size * 0.45f * s,
                        screenPos.y + sh.oy * s + std::sin(a - 2.4f) * sh.size * 0.45f * s};

                    const SDL_Vertex tri[3] = {
                        {{p0.x, p0.y}, SDL_FColor{0.82f, 0.94f, 0.98f, 0.72f}, {0.0f, 0.0f}},
                        {{p1.x, p1.y}, SDL_FColor{0.62f, 0.80f, 0.88f, 0.48f}, {1.0f, 0.0f}},
                        {{p2.x, p2.y}, SDL_FColor{0.52f, 0.72f, 0.82f, 0.45f}, {0.0f, 1.0f}},
                    };
                    constexpr int idx[3] = {0, 1, 2};
                    SDL_RenderGeometry(renderer_, nullptr, tri, 3, idx, 3);
                    SDL_SetRenderDrawColor(renderer_, 225, 245, 255, 175);
                    SDL_RenderLine(renderer_, p0.x, p0.y, p1.x, p1.y);
                }
                break;
            }

            case DecalKind::WallBlood:
                break;
        }
    }
}

void Renderer25D::renderCorpsesItemsAndNotesPass(const Room& room,
                                                 const AssetManager& assets,
                                                 const Player& player,
                                                 const SceneOverlayState& overlay) {
    for (const auto& enemyPtr : room.enemies()) {
        if (enemyPtr == nullptr || enemyPtr->isAlive() || enemyPtr->isDying()) {
            continue;
        }
        if (!isWorldPositionVisible(room, player, overlay, enemyPtr->position())) {
            continue;
        }

        const Vec2 screenPos = worldToScreen(enemyPtr->position());
        const SDL_FRect bloodPool{
            screenPos.x - 22.0f,
            screenPos.y - 12.0f,
            44.0f,
            24.0f,
        };
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, 92, 14, 20, 190);
        SDL_RenderFillRect(renderer_, &bloodPool);

        const SDL_FRect corpseRect{
            screenPos.x - 18.0f,
            screenPos.y - 9.0f,
            36.0f,
            18.0f,
        };
        drawTextureOrRect(assets,
                          enemyPtr->isBoss() ? "enemy_boss_dead" : "enemy_dead",
                          corpseRect,
                          ColorRGBA{58, 42, 46, 255});
    }

    for (const auto& note : room.groundNotes()) {
        if (!isWorldPositionVisible(room, player, overlay, note.position)) {
            continue;
        }
        const Vec2 screenPos = worldToScreen(note.position);
        const SDL_FRect pageGlow{
            screenPos.x - 14.0f,
            screenPos.y - 12.0f,
            28.0f,
            24.0f,
        };
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, 240, 225, 165, 65);
        SDL_RenderFillRect(renderer_, &pageGlow);

        const SDL_FRect pageRect{
            screenPos.x - 10.0f,
            screenPos.y - 12.0f,
            20.0f,
            24.0f,
        };
        if (const Texture* tex = assets.getTexture("item_note");
            tex != nullptr && tex->valid()) {
            tex->render(renderer_, pageRect);
        } else {
            SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
            SDL_SetRenderDrawColor(renderer_, 236, 226, 198, 255);
            SDL_RenderFillRect(renderer_, &pageRect);

            SDL_SetRenderDrawColor(renderer_, 88, 76, 62, 255);
            for (int line = 0; line < 3; ++line) {
                const SDL_FRect ink{
                    pageRect.x + 3.0f,
                    pageRect.y + 5.0f + static_cast<float>(line) * 5.0f,
                    14.0f,
                    2.0f,
                };
                SDL_RenderFillRect(renderer_, &ink);
            }
        }
    }

    for (const auto& groundItem : room.groundItems()) {
        if (!isWorldPositionVisible(room, player, overlay, groundItem.position)) {
            continue;
        }
        const Vec2 screenPos = worldToScreen(groundItem.position);

        const SDL_FRect glowPad{
            screenPos.x - 15.0f,
            screenPos.y - 11.0f,
            30.0f,
            22.0f,
        };
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, 210, 195, 130, 55);
        SDL_RenderFillRect(renderer_, &glowPad);

        const SDL_FRect iconRect{
            screenPos.x - 14.0f,
            screenPos.y - 14.0f,
            28.0f,
            28.0f,
        };
        drawItemGraphic(assets, groundItem.item, iconRect);
    }
}

void Renderer25D::renderClosedDoorBlock(const WorldDoor& door,
                                        const AssetManager& assets) {
    constexpr float tileSize = Room::kTileSize;
    constexpr float wallHeight = Room::kWallHeight;

    const Vec2 groundTopLeft = worldToScreen(Vec2{
        static_cast<float>(door.tileX) * tileSize,
        static_cast<float>(door.tileY) * tileSize,
    });
    const float groundBottomY = groundTopLeft.y + tileSize;

    const bool codeLocked = (door.lockType == DoorLockType::CodePuzzle);

    // 2.5D heavy security door front face
    const SDL_FRect frontRect{
        groundTopLeft.x,
        groundBottomY - wallHeight,
        tileSize,
        wallHeight,
    };
    drawTextureTintedOrRect(
        assets,
        "tile_door",
        frontRect,
        ColorRGBA{175, 175, 185, 255},
        codeLocked ? ColorRGBA{72, 68, 56, 255} : ColorRGBA{84, 52, 48, 255});

    // 2.5D heavy security door top cap
    const SDL_FRect roofRect{
        groundTopLeft.x,
        groundTopLeft.y - wallHeight,
        tileSize,
        tileSize,
    };
    drawTextureTintedOrRect(
        assets,
        "tile_door",
        roofRect,
        ColorRGBA{235, 235, 242, 255},
        codeLocked ? ColorRGBA{102, 96, 78, 255} : ColorRGBA{118, 74, 66, 255});

    if (assets.getTexture("tile_door") == nullptr) {
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(renderer_, 34, 36, 42, 255);
        SDL_RenderRect(renderer_, &roofRect);
        SDL_RenderRect(renderer_, &frontRect);
    }

    // Lock indicator bar across the door (rendered over both texture & fallback)
    const SDL_FRect lockBar{
        frontRect.x + 12.0f,
        frontRect.y + 18.0f,
        frontRect.w - 24.0f,
        8.0f,
    };
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    if (codeLocked) {
        SDL_SetRenderDrawColor(renderer_, 238, 186, 62, 255);
    } else {
        SDL_SetRenderDrawColor(renderer_, 224, 58, 64, 255);
    }
    SDL_RenderFillRect(renderer_, &lockBar);
}

void Renderer25D::renderInteractiveProp(const InteractiveObject& prop,
                                        const AssetManager& assets) {
    const Vec2 screenPos = worldToScreen(prop.position);

    if (prop.kind == InteractiveKind::Chest) {
        const SDL_FRect shadow{screenPos.x - 26.0f, screenPos.y - 8.0f, 52.0f, 24.0f};
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, 4, 5, 8, 150);
        SDL_RenderFillRect(renderer_, &shadow);

        const SDL_FRect fullRect{screenPos.x - 24.0f, screenPos.y - 34.0f, 48.0f, 46.0f};
        if (const Texture* tex = assets.getTexture("obj_chest");
            tex != nullptr && tex->valid()) {
            tex->render(renderer_, fullRect);
            return;
        }

        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        const SDL_FRect frontBody{screenPos.x - 24.0f, screenPos.y - 16.0f, 48.0f, 28.0f};
        SDL_SetRenderDrawColor(renderer_, 92, 62, 38, 255);
        SDL_RenderFillRect(renderer_, &frontBody);

        const SDL_FRect lidTop{screenPos.x - 24.0f, screenPos.y - 34.0f, 48.0f, 20.0f};
        SDL_SetRenderDrawColor(renderer_, 128, 88, 52, 255);
        SDL_RenderFillRect(renderer_, &lidTop);

        SDL_SetRenderDrawColor(renderer_, 58, 64, 74, 255);
        SDL_RenderRect(renderer_, &frontBody);
        SDL_RenderRect(renderer_, &lidTop);

        const SDL_FRect clasp{screenPos.x - 5.0f, screenPos.y - 18.0f, 10.0f, 12.0f};
        SDL_SetRenderDrawColor(renderer_, 228, 186, 76, 255);
        SDL_RenderFillRect(renderer_, &clasp);
    } else if (prop.kind == InteractiveKind::HexAltar) {
        const SDL_FRect shadow{screenPos.x - 28.0f, screenPos.y - 8.0f, 56.0f, 26.0f};
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, 8, 4, 8, 165);
        SDL_RenderFillRect(renderer_, &shadow);

        const SDL_FRect fullRect{screenPos.x - 24.0f, screenPos.y - 46.0f, 48.0f, 58.0f};
        if (const Texture* tex = assets.getTexture("obj_hex_altar");
            tex != nullptr && tex->valid()) {
            tex->render(renderer_, fullRect);
            return;
        }

        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        const SDL_FRect pillarFront{screenPos.x - 22.0f, screenPos.y - 24.0f, 44.0f, 36.0f};
        SDL_SetRenderDrawColor(
            renderer_, prop.used ? 36 : 46, prop.used ? 36 : 32, prop.used ? 40 : 52, 255);
        SDL_RenderFillRect(renderer_, &pillarFront);

        const SDL_FRect altarCap{screenPos.x - 25.0f, screenPos.y - 44.0f, 50.0f, 22.0f};
        SDL_SetRenderDrawColor(
            renderer_, prop.used ? 52 : 70, prop.used ? 52 : 48, prop.used ? 56 : 78, 255);
        SDL_RenderFillRect(renderer_, &altarCap);

        const SDL_FRect basin{screenPos.x - 15.0f, screenPos.y - 39.0f, 30.0f, 12.0f};
        if (prop.used) {
            // Extinguished ash-gray basin once the single Hex pact is consumed
            SDL_SetRenderDrawColor(renderer_, 68, 66, 70, 255);
        } else {
            SDL_SetRenderDrawColor(renderer_, 218, 36, 54, 255);
        }
        SDL_RenderFillRect(renderer_, &basin);
    } else if (prop.kind == InteractiveKind::Keypad) {
        const SDL_FRect fullRect{screenPos.x - 14.0f, screenPos.y - 36.0f, 28.0f, 42.0f};
        if (const Texture* tex = assets.getTexture("obj_keypad");
            tex != nullptr && tex->valid()) {
            tex->render(renderer_, fullRect);
            return;
        }

        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        const SDL_FRect stand{screenPos.x - 6.0f, screenPos.y - 16.0f, 12.0f, 22.0f};
        SDL_SetRenderDrawColor(renderer_, 58, 64, 76, 255);
        SDL_RenderFillRect(renderer_, &stand);

        const SDL_FRect head{screenPos.x - 13.0f, screenPos.y - 36.0f, 26.0f, 22.0f};
        SDL_SetRenderDrawColor(renderer_, 86, 96, 114, 255);
        SDL_RenderFillRect(renderer_, &head);
        SDL_SetRenderDrawColor(renderer_, 32, 36, 44, 255);
        SDL_RenderRect(renderer_, &head);

        const SDL_FRect led{screenPos.x - 7.0f, screenPos.y - 32.0f, 14.0f, 6.0f};
        if (prop.solved) {
            SDL_SetRenderDrawColor(renderer_, 64, 224, 112, 255);
        } else {
            SDL_SetRenderDrawColor(renderer_, 238, 178, 52, 255);
        }
        SDL_RenderFillRect(renderer_, &led);
    } else if (prop.kind == InteractiveKind::AlarmTerminal) {
        const SDL_FRect fullRect{screenPos.x - 14.0f, screenPos.y - 38.0f, 28.0f, 44.0f};
        if (const Texture* tex = assets.getTexture("obj_alarm");
            tex != nullptr && tex->valid()) {
            tex->render(renderer_, fullRect);
            return;
        }

        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        const SDL_FRect pedestal{screenPos.x - 7.0f, screenPos.y - 16.0f, 14.0f, 22.0f};
        SDL_SetRenderDrawColor(renderer_, 48, 44, 52, 255);
        SDL_RenderFillRect(renderer_, &pedestal);

        const SDL_FRect box{screenPos.x - 14.0f, screenPos.y - 34.0f, 28.0f, 22.0f};
        SDL_SetRenderDrawColor(renderer_, 84, 38, 44, 255);
        SDL_RenderFillRect(renderer_, &box);
        SDL_SetRenderDrawColor(renderer_, 28, 22, 26, 255);
        SDL_RenderRect(renderer_, &box);

        const SDL_FRect beacon{screenPos.x - 6.0f, screenPos.y - 42.0f, 12.0f, 8.0f};
        if (prop.used) {
            SDL_SetRenderDrawColor(renderer_, 250, 48, 56, 255);
        } else {
            SDL_SetRenderDrawColor(renderer_, 230, 165, 45, 255);
        }
        SDL_RenderFillRect(renderer_, &beacon);
    } else if (prop.kind == InteractiveKind::ExitDoor) {
        const SDL_FRect shadow{screenPos.x - 30.0f, screenPos.y - 6.0f, 60.0f, 18.0f};
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, 4, 8, 6, 150);
        SDL_RenderFillRect(renderer_, &shadow);

        const SDL_FRect fullRect{screenPos.x - 28.0f, screenPos.y - 48.0f, 56.0f, 56.0f};
        if (const Texture* tex = assets.getTexture("obj_exit_door");
            tex != nullptr && tex->valid()) {
            tex->render(renderer_, fullRect);
            return;
        }

        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        const SDL_FRect frame{screenPos.x - 28.0f, screenPos.y - 48.0f, 56.0f, 56.0f};
        SDL_SetRenderDrawColor(renderer_, 48, 64, 58, 255);
        SDL_RenderFillRect(renderer_, &frame);

        const SDL_FRect innerDoor{screenPos.x - 22.0f, screenPos.y - 38.0f, 44.0f, 42.0f};
        SDL_SetRenderDrawColor(renderer_, 66, 86, 78, 255);
        SDL_RenderFillRect(renderer_, &innerDoor);

        SDL_SetRenderDrawColor(renderer_, 24, 34, 30, 255);
        SDL_RenderLine(
            renderer_, screenPos.x, screenPos.y - 38.0f, screenPos.x, screenPos.y + 4.0f);

        const SDL_FRect exitStrip{screenPos.x - 20.0f, screenPos.y - 45.0f, 40.0f, 6.0f};
        SDL_SetRenderDrawColor(renderer_, 58, 224, 118, 255);
        SDL_RenderFillRect(renderer_, &exitStrip);
    }
}

void Renderer25D::renderWallBlock(const Room& room,
                                  const AssetManager& assets,
                                  const Notebook& notebook,
                                  int tx,
                                  int ty) {
    constexpr float tileSize = Room::kTileSize;
    constexpr float wallHeight = Room::kWallHeight;

    const Vec2 groundTopLeft = worldToScreen(Vec2{
        static_cast<float>(tx) * tileSize,
        static_cast<float>(ty) * tileSize,
    });
    const float groundBottomY = groundTopLeft.y + tileSize;

    const std::uint32_t wallHash =
        static_cast<std::uint32_t>(tx * 73856093) ^
        static_cast<std::uint32_t>(ty * 19349663);
    const std::uint8_t var = static_cast<std::uint8_t>(wallHash % 22u);

    if (!room.isWallTile(tx, ty + 1)) {
        const SDL_FRect frontRect{
            groundTopLeft.x,
            groundBottomY - wallHeight,
            tileSize,
            wallHeight,
        };

        const ColorRGBA frontTint{
            static_cast<std::uint8_t>(154u + var),
            static_cast<std::uint8_t>(158u + var),
            static_cast<std::uint8_t>(172u + var),
            255,
        };
        drawTextureTintedOrRect(
            assets, "tile_wall_front", frontRect, frontTint, ColorRGBA{64, 71, 88, 255});

        const bool hasFrontTex = (assets.getTexture("tile_wall_front") != nullptr);
        const SDL_FColor topShade =
            hasFrontTex ? SDL_FColor{0.0f, 0.0f, 0.0f, 0.06f}
                        : SDL_FColor{0.31f, 0.35f, 0.43f, 1.0f};
        const SDL_FColor bottomShade =
            hasFrontTex ? SDL_FColor{0.02f, 0.02f, 0.05f, 0.45f}
                        : SDL_FColor{0.16f, 0.18f, 0.24f, 1.0f};
        const SDL_Vertex quadVerts[4] = {
            {{frontRect.x, frontRect.y}, topShade, {0.0f, 0.0f}},
            {{frontRect.x + frontRect.w, frontRect.y}, topShade, {1.0f, 0.0f}},
            {{frontRect.x + frontRect.w, frontRect.y + frontRect.h},
             bottomShade,
             {1.0f, 1.0f}},
            {{frontRect.x, frontRect.y + frontRect.h}, bottomShade, {0.0f, 1.0f}},
        };
        constexpr int quadIndices[6] = {0, 1, 2, 0, 2, 3};
        SDL_SetRenderDrawBlendMode(
            renderer_, hasFrontTex ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
        SDL_RenderGeometry(renderer_, nullptr, quadVerts, 4, quadIndices, 6);

        const SDL_FRect baseboard{
            frontRect.x,
            frontRect.y + frontRect.h - 5.0f,
            frontRect.w,
            5.0f,
        };
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, 16, 18, 26, hasFrontTex ? 155 : 255);
        SDL_RenderFillRect(renderer_, &baseboard);

        renderWallFrontDetails(room, assets, notebook, tx, ty, frontRect);
    }

    const SDL_FRect roofRect{
        groundTopLeft.x,
        groundTopLeft.y - wallHeight,
        tileSize,
        tileSize,
    };
    const ColorRGBA topTint{
        static_cast<std::uint8_t>(224u + var),
        static_cast<std::uint8_t>(228u + var),
        static_cast<std::uint8_t>(233u + var),
        255,
    };
    drawTextureTintedOrRect(
        assets, "tile_wall_top", roofRect, topTint, ColorRGBA{98, 108, 130, 255});

    const bool hasTopTex = (assets.getTexture("tile_wall_top") != nullptr);
    SDL_SetRenderDrawBlendMode(
        renderer_, hasTopTex ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer_, 150, 165, 195, hasTopTex ? 64 : 255);
    if (!room.isWallTile(tx, ty - 1)) {
        const SDL_FRect northLip{roofRect.x, roofRect.y, roofRect.w, 3.0f};
        SDL_RenderFillRect(renderer_, &northLip);
    }
    if (!room.isWallTile(tx, ty + 1)) {
        const SDL_FRect southLip{
            roofRect.x,
            roofRect.y + roofRect.h - 3.0f,
            roofRect.w,
            3.0f,
        };
        SDL_RenderFillRect(renderer_, &southLip);
    }
    SDL_SetRenderDrawColor(renderer_, 24, 28, 38, hasTopTex ? 85 : 255);
    if (!room.isWallTile(tx - 1, ty)) {
        const SDL_FRect westLip{roofRect.x, roofRect.y, 2.0f, roofRect.h};
        SDL_RenderFillRect(renderer_, &westLip);
    }
    if (!room.isWallTile(tx + 1, ty)) {
        const SDL_FRect eastLip{
            roofRect.x + roofRect.w - 2.0f,
            roofRect.y,
            2.0f,
            roofRect.h,
        };
        SDL_RenderFillRect(renderer_, &eastLip);
    }
}

void Renderer25D::renderWallFrontDetails(const Room& room,
                                         const AssetManager& assets,
                                         const Notebook& notebook,
                                         int tx,
                                         int ty,
                                         const SDL_FRect& frontRect) {
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);

    // Keep Safe Room #1 (zone_safe_01) relatively clean
    const RoomZone* southZone = room.findZoneAt(room.tileCenterWorld(tx, ty + 1));
    const bool inFirstSafeRoom =
        (southZone != nullptr && southZone->id == "zone_safe_01") ||
        (tx >= 2 && tx <= 13 && ty >= 0 && ty <= 9);
    if (!inFirstSafeRoom) {
        const int h = ((tx * 37 + ty * 17) & 0x7FFFFFFF);
        if ((h % 11) < 5) {
            const float xOff = 10.0f + static_cast<float>((h * 13) % 40);
            const float streakH = 14.0f + static_cast<float>((h * 7) % 20);
            const SDL_FRect dampStreak{frontRect.x + xOff, frontRect.y + 2.0f, 3.0f, streakH};
            SDL_SetRenderDrawColor(renderer_, 16, 24, 20, 130);
            SDL_RenderFillRect(renderer_, &dampStreak);

            SDL_SetRenderDrawColor(renderer_, 12, 14, 18, 165);
            SDL_RenderLine(renderer_,
                           frontRect.x + xOff + 1.0f,
                           frontRect.y + 1.0f,
                           frontRect.x + xOff - 2.0f,
                           frontRect.y + streakH * 0.55f);
            SDL_RenderLine(renderer_,
                           frontRect.x + xOff - 2.0f,
                           frontRect.y + streakH * 0.55f,
                           frontRect.x + xOff + 2.0f,
                           frontRect.y + streakH);

            const float cornerX = ((h % 2) == 0) ? (frontRect.x + 2.0f)
                                                 : (frontRect.x + frontRect.w - 28.0f);
            const SDL_FRect mossBase{
                cornerX,
                frontRect.y + frontRect.h - 11.0f,
                24.0f,
                11.0f,
            };
            SDL_SetRenderDrawColor(renderer_, 26, 62, 30, 175);
            SDL_RenderFillRect(renderer_, &mossBase);

            const SDL_FRect mossLobeA{
                cornerX + 4.0f,
                frontRect.y + frontRect.h - 17.0f,
                13.0f,
                8.0f,
            };
            SDL_SetRenderDrawColor(renderer_, 34, 76, 36, 165);
            SDL_RenderFillRect(renderer_, &mossLobeA);

            const SDL_FRect mossLobeB{
                cornerX + 12.0f,
                frontRect.y + frontRect.h - 14.0f,
                10.0f,
                6.0f,
            };
            SDL_SetRenderDrawColor(renderer_, 22, 52, 26, 170);
            SDL_RenderFillRect(renderer_, &mossLobeB);
        }
    }

    for (const auto& poster : room.posters()) {
        if (poster.tileX != tx || poster.tileY != ty || poster.faceDy != 1) {
            continue;
        }

        if (poster.style == PosterStyle::Paper) {
            constexpr float kPaperWidth = 30.0f;
            const SDL_FRect paper{
                frontRect.x + (frontRect.w - kPaperWidth) * 0.5f,
                frontRect.y + 7.0f,
                kPaperWidth,
                frontRect.h - 14.0f,
            };
            const SDL_FRect frame{
                paper.x - 2.0f,
                paper.y - 2.0f,
                paper.w + 4.0f,
                paper.h + 4.0f,
            };

            SDL_SetRenderDrawColor(renderer_, 20, 18, 16, 235);
            SDL_RenderFillRect(renderer_, &frame);
            SDL_SetRenderDrawColor(renderer_, 208, 198, 172, 250);
            SDL_RenderFillRect(renderer_, &paper);

            const SDL_FRect headerStrip{paper.x, paper.y, paper.w, 6.0f};
            SDL_SetRenderDrawColor(renderer_, 128, 32, 30, 240);
            SDL_RenderFillRect(renderer_, &headerStrip);

            SDL_SetRenderDrawColor(renderer_, 58, 50, 42, 210);
            for (int line = 0; line < 5; ++line) {
                const float lineWidth =
                    paper.w - 8.0f - static_cast<float>((line * 5) % 7);
                const SDL_FRect textLine{
                    paper.x + 4.0f,
                    paper.y + 11.0f + static_cast<float>(line) * 4.0f,
                    lineWidth,
                    1.6f,
                };
                SDL_RenderFillRect(renderer_, &textLine);
            }

            const SDL_FRect eye{
                paper.x + paper.w - 9.0f,
                paper.y + paper.h - 9.0f,
                5.0f,
                4.0f,
            };
            SDL_SetRenderDrawColor(renderer_, 96, 24, 22, 220);
            SDL_RenderFillRect(renderer_, &eye);
            const SDL_FRect pupil{eye.x + 1.5f, eye.y + 1.0f, 2.0f, 2.0f};
            SDL_SetRenderDrawColor(renderer_, 220, 206, 176, 230);
            SDL_RenderFillRect(renderer_, &pupil);
            continue;
        }

        const bool blood = (poster.style == PosterStyle::Blood);
        const std::string glyph = posterWallGlyph(notebook, poster.id);
        const unsigned int hash =
            static_cast<unsigned int>(poster.tileX) * 73856093u ^
            static_cast<unsigned int>(poster.tileY) * 19349663u;

        // Both scratch and blood inscriptions sit directly on the wall texture.

        if (!glyph.empty()) {
            const float maxTextWidth = frontRect.w - 12.0f;
            const float textScale = std::clamp(
                maxTextWidth / (static_cast<float>(glyph.size()) * 8.0f),
                0.58f,
                1.30f);
            const float textWidth =
                static_cast<float>(glyph.size()) * 8.0f * textScale;
            const float textX = frontRect.x + (frontRect.w - textWidth) * 0.5f;
            const float textY = frontRect.y + frontRect.h - 21.0f;

            if (blood) {
                // Dried blood: #5c0000 shadow, #8a0303 core, no background box.
                drawScaledText(textX + 1.2f,
                               textY + 0.8f,
                               textScale,
                               ColorRGBA{92, 0, 0, 205},
                               glyph);
                drawScaledText(textX - 0.9f,
                               textY - 0.4f,
                               textScale,
                               ColorRGBA{110, 2, 2, 140},
                               glyph);
                drawScaledText(textX,
                               textY,
                               textScale,
                               ColorRGBA{138, 3, 3, 225},
                               glyph);

                for (int i = 0; i < 3; ++i) {
                    const float dripX =
                        textX + static_cast<float>(i) * (textWidth / 3.0f) + 2.0f;
                    const float dripH =
                        4.0f + static_cast<float>(
                                   (hash + static_cast<unsigned int>(i) * 7u) % 8u);
                    const SDL_FRect drip{dripX, textY + 7.0f, 1.6f, dripH};
                    SDL_SetRenderDrawColor(renderer_, 92, 0, 0, 195);
                    SDL_RenderFillRect(renderer_, &drip);
                }
            } else {
                drawScaledText(textX + 0.7f,
                               textY + 0.7f,
                               textScale,
                               ColorRGBA{24, 26, 30, 150},
                               glyph);
                drawScaledText(textX,
                               textY,
                               textScale,
                               ColorRGBA{206, 206, 196, 205},
                               glyph);
            }
            continue;
        }

        // Fallback when the catalog is missing: generic marks on the lower edge.
        if (blood) {
            const float cx = frontRect.x + frontRect.w * 0.5f;
            const float baseY = frontRect.y + frontRect.h - 18.0f;

            // Irregular smears instead of a solid background rectangle.
            SDL_SetRenderDrawColor(renderer_, 138, 3, 3, 165);
            for (int i = 0; i < 3; ++i) {
                const float smearW =
                    10.0f + static_cast<float>(
                                (hash + static_cast<unsigned int>(i) * 13u) % 18u);
                const float smearX =
                    cx - smearW * 0.5f + static_cast<float>((i % 2) * 4 - 2);
                const float smearY = baseY + static_cast<float>(i) * 2.4f;
                SDL_RenderLine(renderer_,
                               smearX,
                               smearY,
                               smearX + smearW,
                               smearY + (i == 1 ? -1.0f : 1.0f));
            }

            for (int i = 0; i < 4; ++i) {
                const float dripH =
                    6.0f + static_cast<float>(
                               (hash + static_cast<unsigned int>(i) * 5u) % 7u);
                const SDL_FRect drip{
                    cx - 12.0f + static_cast<float>(i) * 7.0f,
                    frontRect.y + frontRect.h - 16.0f,
                    1.5f,
                    dripH,
                };
                SDL_SetRenderDrawColor(renderer_, 92, 0, 0, 195);
                SDL_RenderFillRect(renderer_, &drip);
            }
        } else {
            SDL_SetRenderDrawColor(renderer_, 200, 200, 190, 170);
            for (int i = 0; i < 4; ++i) {
                const float x =
                    frontRect.x + 12.0f + static_cast<float>(i) * 10.0f;
                const float jag = static_cast<float>(
                                      (hash + static_cast<unsigned int>(i) * 11u) %
                                      4u) -
                                  1.5f;
                SDL_RenderLine(renderer_,
                               x,
                               frontRect.y + frontRect.h - 20.0f,
                               x + jag,
                               frontRect.y + frontRect.h - 9.0f);
            }
        }
    }

    for (const auto& decal : room.decals()) {
        if (decal.kind != DecalKind::WallBlood || decal.tileX != tx || decal.tileY != ty) {
            continue;
        }

        if (const Texture* tex = assets.getTexture("prop_wall_blood");
            tex != nullptr && tex->valid()) {
            const SDL_FRect dst{
                frontRect.x + (frontRect.w - 40.0f) * 0.5f,
                frontRect.y + 6.0f,
                40.0f,
                frontRect.h - 8.0f,
            };
            tex->render(renderer_, dst);
            continue;
        }

        const float cx = frontRect.x + frontRect.w * 0.5f;
        const float cy = frontRect.y + frontRect.h * 0.42f;
        const SDL_FRect palmSmear{cx - 8.0f, cy - 3.0f, 15.0f, 12.0f};
        SDL_SetRenderDrawColor(renderer_, 118, 14, 20, 215);
        SDL_RenderFillRect(renderer_, &palmSmear);

        for (int f = 0; f < 4; ++f) {
            const float fx = cx - 7.0f + static_cast<float>(f) * 4.2f;
            const SDL_FRect fingerStreak{
                fx,
                cy - 10.0f + static_cast<float>(f % 2) * 2.0f,
                2.4f,
                14.0f + static_cast<float>(f == 1 ? 8 : 3),
            };
            SDL_SetRenderDrawColor(renderer_, 136, 18, 24, 205);
            SDL_RenderFillRect(renderer_, &fingerStreak);
        }

        const SDL_FRect dripA{cx - 4.0f, cy + 8.0f, 2.5f, 15.0f};
        const SDL_FRect dripB{cx + 3.0f, cy + 6.0f, 2.0f, 18.0f};
        SDL_SetRenderDrawColor(renderer_, 78, 8, 12, 220);
        SDL_RenderFillRect(renderer_, &dripA);
        SDL_RenderFillRect(renderer_, &dripB);
    }
}

void Renderer25D::renderEnemy(const Enemy& enemy, const AssetManager& assets) {
    const Vec2 feetScreen = worldToScreen(enemy.position());
    const float visW = enemy.visualWidth();
    const float visH = enemy.visualHeight();
    const bool boss = enemy.isBoss();

    const SDL_FRect shadowRect{
        feetScreen.x - visW * 0.48f,
        feetScreen.y - 5.0f,
        visW * 0.96f,
        12.0f,
    };
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 5, 6, 10, 165);
    SDL_RenderFillRect(renderer_, &shadowRect);

    const SDL_FRect spriteRect{
        feetScreen.x - visW * 0.5f,
        feetScreen.y - visH + 4.0f,
        visW,
        visH,
    };

    const int frame =
        std::clamp(enemy.animationFrame(), 0, Enemy::kAnimationFrameCount - 1) + 1;
    const char* directionKey = enemyFacingKey(enemy.facing());
    char spriteKey[64]{};
    switch (enemy.animation()) {
        case EnemyAnimation::Walk:
            if (enemy.isBoss()) {
                std::snprintf(
                    spriteKey, sizeof(spriteKey), "enemy_boss_walk_%s_%d", directionKey, frame);
            } else {
                std::snprintf(spriteKey,
                              sizeof(spriteKey),
                              "enemy_common_walk_%s_%d",
                              directionKey,
                              frame);
            }
            break;
        case EnemyAnimation::Attack:
            if (enemy.isBoss()) {
                std::snprintf(spriteKey,
                              sizeof(spriteKey),
                              "enemy_boss_attack%d_%d",
                              enemy.attackVariant() + 1,
                              frame);
            } else {
                std::snprintf(spriteKey,
                              sizeof(spriteKey),
                              "enemy_common_attack_%s_%d",
                              directionKey,
                              frame);
            }
            break;
        case EnemyAnimation::Death:
            if (enemy.isBoss()) {
                std::snprintf(spriteKey, sizeof(spriteKey), "enemy_boss_death_%d", frame);
            } else {
                std::snprintf(spriteKey, sizeof(spriteKey), "enemy_common_death_%d", frame);
            }
            break;
        case EnemyAnimation::Idle:
        default:
            std::snprintf(spriteKey, sizeof(spriteKey), "%s", enemy.textureKey());
            break;
    }

    const bool flash = enemy.hitFlashRatio() > 0.15f;
    const Texture* tex = assets.getTexture(spriteKey);
    if (tex == nullptr || !tex->valid()) {
        tex = assets.getTexture(enemy.textureKey());
    }
    if (tex != nullptr && tex->valid()) {
        if (flash) {
            tex->setColorMod(255, 125, 125);
        }
        tex->render(renderer_, spriteRect);
        tex->setColorMod(255, 255, 255);
    } else {
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);

        const float scaleX = visW / Enemy::kVisualWidth;
        const float scaleY = visH / Enemy::kVisualHeight;

        const SDL_FRect legs{
            feetScreen.x - 11.0f * scaleX,
            feetScreen.y - 14.0f * scaleY,
            22.0f * scaleX,
            16.0f * scaleY,
        };
        SDL_SetRenderDrawColor(
            renderer_, flash ? 235 : (boss ? 42 : 52), flash ? 210 : (boss ? 22 : 38),
            flash ? 210 : (boss ? 30 : 44), 255);
        SDL_RenderFillRect(renderer_, &legs);

        const SDL_FRect hunchTorso{
            feetScreen.x - 15.0f * scaleX,
            feetScreen.y - 36.0f * scaleY,
            30.0f * scaleX,
            24.0f * scaleY,
        };
        SDL_SetRenderDrawColor(
            renderer_, flash ? 250 : (boss ? 132 : 108), flash ? 225 : (boss ? 34 : 52),
            flash ? 225 : (boss ? 42 : 58), 255);
        SDL_RenderFillRect(renderer_, &hunchTorso);

        const SDL_FRect head{
            feetScreen.x - 10.0f * scaleX,
            feetScreen.y - 47.0f * scaleY,
            20.0f * scaleX,
            13.0f * scaleY,
        };
        SDL_SetRenderDrawColor(
            renderer_, flash ? 255 : (boss ? 168 : 146), flash ? 240 : (boss ? 112 : 124),
            flash ? 240 : (boss ? 108 : 118), 255);
        SDL_RenderFillRect(renderer_, &head);

        const SDL_FRect leftEye{
            feetScreen.x - 6.0f * scaleX, feetScreen.y - 42.0f * scaleY, 4.0f * scaleX, 4.0f};
        const SDL_FRect rightEye{
            feetScreen.x + 2.0f * scaleX, feetScreen.y - 42.0f * scaleY, 4.0f * scaleX, 4.0f};
        if (boss) {
            SDL_SetRenderDrawColor(renderer_, 255, 130, 35, 255);
        } else {
            SDL_SetRenderDrawColor(renderer_, 245, 50, 55, 255);
        }
        SDL_RenderFillRect(renderer_, &leftEye);
        SDL_RenderFillRect(renderer_, &rightEye);
    }

    if (boss && enemy.isAlive() && enemy.health() < enemy.maxHealth() - 0.1f) {
        const float ratio = std::clamp(enemy.health() / std::max(1.0f, enemy.maxHealth()), 0.0f, 1.0f);
        const float barW = 46.0f;
        const SDL_FRect barBg{feetScreen.x - barW * 0.5f, feetScreen.y - visH - 10.0f, barW, 6.0f};
        const SDL_FRect barFg{
            barBg.x + 1.0f, barBg.y + 1.0f, (barW - 2.0f) * ratio, 4.0f};
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(renderer_, 16, 12, 16, 255);
        SDL_RenderFillRect(renderer_, &barBg);
        SDL_SetRenderDrawColor(renderer_, 224, 48, 56, 255);
        SDL_RenderFillRect(renderer_, &barFg);
    }
}

void Renderer25D::renderPlayer(const Player& player,
                               const AssetManager& assets,
                               const HexTransformationVfx* transformation) {
    const Vec2 feetScreen = worldToScreen(player.position());

    renderEllipseShadow(Vec2{feetScreen.x, feetScreen.y - 2.0f},
                        26.0f,
                        13.0f,
                        SDL_FColor{5.0f / 255.0f,
                                   7.0f / 255.0f,
                                   12.0f / 255.0f,
                                   150.0f / 255.0f});

    // Attack animations always win over walk/idle so a swing or shot is never
    // masked by the locomotion cycle. The sheets are 4x4 grids: row = facing
    // (left, right, front, back) and column = frame.
    if (player.isAttackAnimating()) {
        // Only melee attacks have a dedicated sheet now; pistol shots keep the
        // normal weapon-in-hand walk/idle pose.
        const char* sheetKey = "player_knife_swing_sheet";
        const Texture* sheet = assets.getTexture(sheetKey);
        if (sheet != nullptr && sheet->valid()) {
            int row = 2;
            switch (player.attackFacing()) {
            case Player::Facing::Left:
                row = 0;
                break;
            case Player::Facing::Right:
                row = 1;
                break;
            case Player::Facing::Up:
                row = 3;
                break;
            case Player::Facing::Down:
            default:
                row = 2;
                break;
            }
            const int column = std::clamp(
                player.attackAnimationFrame(), 0, Player::kAttackFrameCount - 1);

            const float cellWidth = sheet->width() / 4.0f;
            const float cellHeight = sheet->height() / 4.0f;
            SDL_FRect source{static_cast<float>(column) * cellWidth,
                             static_cast<float>(row) * cellHeight,
                             cellWidth,
                             cellHeight};
            float feetAnchorX = source.x + source.w * 0.5f;
            if (const std::vector<SpriteSheetFrame>* frames = assets.getSpriteFrames(sheetKey);
                frames != nullptr &&
                frames->size() >= static_cast<std::size_t>(4 * Player::kAttackFrameCount)) {
                const SpriteSheetFrame& frame = (*frames)[static_cast<std::size_t>(row) *
                                                              Player::kAttackFrameCount +
                                                          static_cast<std::size_t>(column)];
                source = frame.source;
                feetAnchorX = frame.feetAnchorX;
            }

            // Keep the body at roughly the idle sprite's scale while letting the
            // weapon extend past the usual silhouette. The frame is cropped to its
            // content, so offset the destination by where the feet sit inside that
            // crop instead of assuming the cell centre is the character.
            constexpr float kAttackScale = 0.27f;
            constexpr float kAttackFeetOffset = 3.0f;
            const SDL_FRect attackRect{
                feetScreen.x - (feetAnchorX - source.x) * kAttackScale,
                feetScreen.y - kAttackFeetOffset - source.h * kAttackScale,
                source.w * kAttackScale,
                source.h * kAttackScale,
            };

            const float hurt = player.hurtFlashRatio();
            if (hurt > 0.001f) {
                const Uint8 tint = static_cast<Uint8>(255.0f - 120.0f * hurt);
                SDL_SetTextureColorMod(sheet->get(), 255, tint, tint);
            }
            sheet->render(renderer_, source, attackRect);
            SDL_SetTextureColorMod(sheet->get(), 255, 255, 255);
            renderMeleePactOverlays(
                player, assets, attackRect, source, kAttackScale, row, column);
            return;
        }
    }

    // Hero walk frames are 64x64 with the tallest body measuring about 56 px. The
    // idle sheets are normalized so the figure fills the 96 px frame, so scale the
    // walk art up by the same amount to keep both the same on-screen size.
    constexpr float kSpriteSize = 96.0f;
    constexpr float kWalkSourceSize = 64.0f;
    constexpr float kWalkSourceBodyHeight = 56.0f;
    constexpr float kWalkSpriteSize = kWalkSourceSize * (kSpriteSize / kWalkSourceBodyHeight);
    constexpr float kWalkFeetSourceEdge = 60.0f;
    constexpr float kVisibleFeetOffset = 3.0f;
    const SDL_FRect walkSpriteRect{
        feetScreen.x - kWalkSpriteSize * 0.5f,
        feetScreen.y - kVisibleFeetOffset -
            kWalkFeetSourceEdge * (kWalkSpriteSize / kWalkSourceSize),
        kWalkSpriteSize,
        kWalkSpriteSize,
    };

    // Idle sheets are authored at 96x96 with the figure filling the frame and the
    // feet on the last row. Draw them 1:1 and align that row with the walk art's
    // visible feet line so transitions stay planted.
    constexpr float kIdleFeetSourceRow = 95.0f;
    const SDL_FRect idleSpriteRect{
        feetScreen.x - kSpriteSize * 0.5f,
        feetScreen.y - kVisibleFeetOffset - kIdleFeetSourceRow,
        kSpriteSize,
        kSpriteSize,
    };

    const char* directionKey = "front";
    switch (player.facing()) {
    case Player::Facing::Up:
        directionKey = "back";
        break;
    case Player::Facing::Left:
        directionKey = "left";
        break;
    case Player::Facing::Right:
        directionKey = "right";
        break;
    case Player::Facing::Down:
    default:
        directionKey = "front";
        break;
    }

    const bool walking = player.isWalking();
    const char* overlayState = "idle";
    switch (player.facing()) {
    case Player::Facing::Up:
        overlayState = "chod_tyl";
        break;
    case Player::Facing::Left:
        overlayState = "chod_lewo";
        break;
    case Player::Facing::Right:
        overlayState = "chod_prawo";
        break;
    case Player::Facing::Down:
    default:
        overlayState = walking ? "chod_przod" : "idle";
        break;
    }

    const auto drawPactOverlays = [&](const SDL_FRect& destination,
                                      const char* state,
                                      float alpha = 1.0f) {
        // The right-facing eye and hand art was exported blank, so those layers
        // are mirrored from the left drawings; the veins art exists on the right.
        const bool mirrorEyeHand = std::strcmp(state, "chod_prawo") == 0;

        // Per-pose vertical nudges measured against the sprite art. The left and
        // right eye sit a few pixels too low in the source, and the idle front
        // eye a few pixels too high.
        float offsetY = 0.0f;
        if (std::strcmp(state, "chod_lewo") == 0 ||
            std::strcmp(state, "chod_prawo") == 0) {
            offsetY = walking ? -5.0f : -8.0f;
        } else if (std::strcmp(state, "idle") == 0) {
            offsetY = 4.0f;
        }

        const auto drawOverlay = [&](const char* effect,
                                     bool active,
                                     const char* stateKey,
                                     bool mirrored) {
            if (!active) {
                return;
            }
            char textureKey[64]{};
            std::snprintf(
                textureKey, sizeof(textureKey), "hex_overlay_%s_%s", effect, stateKey);
            const Texture* overlay = assets.getTexture(textureKey);
            if (overlay == nullptr || !overlay->valid()) {
                return;
            }
            SDL_FRect dst = destination;
            dst.y += offsetY;
            const Uint8 a =
                static_cast<Uint8>(std::clamp(alpha * 255.0f, 0.0f, 255.0f));
            if (a < 255) {
                overlay->setAlphaMod(a);
            }
            if (mirrored) {
                overlay->renderRotated(
                    renderer_, dst, 0.0, nullptr, SDL_FLIP_HORIZONTAL);
            } else {
                overlay->render(renderer_, dst);
            }
            if (a < 255) {
                overlay->setAlphaMod(255);
            }
        };

        const PlayerHexBonuses& bonuses = player.hexBonuses();
        drawOverlay("veins", bonuses.overlayVeinsActive, state, false);
        drawOverlay("hand",
                    bonuses.overlayHandActive,
                    mirrorEyeHand ? "chod_lewo" : state,
                    mirrorEyeHand);
        drawOverlay("eye",
                    bonuses.overlayEyeActive,
                    mirrorEyeHand ? "chod_lewo" : state,
                    mirrorEyeHand);
    };

    if (transformation != nullptr && transformation->active) {
        const int frame = std::clamp(transformation->frame, 1, 4);
        const bool afterglow = transformation->afterglow;
        const float afterglowT =
            std::clamp(transformation->afterglowProgress, 0.0f, 1.0f);
        const bool entranceFade =
            frame == 1 && !afterglow && transformation->frameElapsedSeconds < 0.14f;

        // Draws the normal idle body so the ritual can dissolve into it at the
        // start (entrance) and at the end (afterglow) instead of popping.
        const auto drawIdleBody = [&]() {
            const char* idlePrefix = "player_idle";
            if (const ItemInstance* equipped = player.inventory().equippedItem();
                equipped != nullptr) {
                if (equipped->type == ItemType::Pistol) {
                    idlePrefix = "player_idle_pistol";
                } else if (equipped->type == ItemType::MeleeWeapon) {
                    idlePrefix = "player_idle_knife";
                }
            }
            char idleKey[48]{};
            std::snprintf(
                idleKey, sizeof(idleKey), "%s_%s", idlePrefix, directionKey);
            const Texture* idle = assets.getTexture(idleKey);
            if (idle == nullptr || !idle->valid()) {
                std::snprintf(idleKey, sizeof(idleKey), "player_idle_%s", directionKey);
                idle = assets.getTexture(idleKey);
            }
            if (idle != nullptr && idle->valid()) {
                idle->render(renderer_, idleSpriteRect);
            }
        };

        if (entranceFade || afterglow) {
            drawIdleBody();
        }

        float bodyAlpha = 1.0f;
        if (entranceFade) {
            bodyAlpha = std::clamp(
                transformation->frameElapsedSeconds / 0.14f, 0.0f, 1.0f);
        } else if (afterglow) {
            bodyAlpha = 1.0f - afterglowT;
        }

        char transformKey[64]{};
        std::snprintf(transformKey,
                      sizeof(transformKey),
                      "hex_transform_%s_%d",
                      directionKey,
                      frame);
        if (const Texture* transform = assets.getTexture(transformKey);
            transform != nullptr && transform->valid() && bodyAlpha > 0.001f) {
            const Uint8 a =
                static_cast<Uint8>(std::clamp(bodyAlpha * 255.0f, 0.0f, 255.0f));
            if (a < 255) {
                transform->setAlphaMod(a);
            }
            transform->render(renderer_, walkSpriteRect);
            if (a < 255) {
                transform->setAlphaMod(255);
            }
        }

        // Energy overlay: follows the ritual frames, then lingers on frame 3 and
        // fades during the afterglow so the culmination keeps glowing.
        const int overlayFrame = afterglow ? 3 : frame;
        char transformOverlayKey[48]{};
        std::snprintf(transformOverlayKey,
                      sizeof(transformOverlayKey),
                      "hex_transform_overlay_%d",
                      overlayFrame);
        if (const Texture* overlay = assets.getTexture(transformOverlayKey);
            overlay != nullptr && overlay->valid()) {
            float overlayAlpha = 1.0f;
            if (afterglow) {
                overlayAlpha = 1.0f - afterglowT;
            } else if (frame == 4) {
                overlayAlpha = std::clamp(
                    transformation->frameElapsedSeconds / 0.22f, 0.0f, 1.0f);
            }
            if (overlayAlpha > 0.001f) {
                const Uint8 a = static_cast<Uint8>(
                    std::clamp(overlayAlpha * 255.0f, 0.0f, 255.0f));
                if (a < 255) {
                    overlay->setAlphaMod(a);
                }
                overlay->render(renderer_, walkSpriteRect);
                if (a < 255) {
                    overlay->setAlphaMod(255);
                }
            }
        }

        // The pact prosthetics fade in on the climax and stay for the afterglow.
        // During the afterglow the body is the idle pose, so anchor them there.
        if (frame >= 4) {
            float pactAlpha = 1.0f;
            if (!afterglow) {
                pactAlpha = std::clamp(
                    transformation->frameElapsedSeconds / 0.25f, 0.0f, 1.0f);
            }
            drawPactOverlays(afterglow ? idleSpriteRect : walkSpriteRect,
                             overlayState,
                             pactAlpha);
        }
        return;
    }

    const int frame = walking
                          ? std::clamp(player.walkFrame(), 0, Player::kWalkFrameCount - 1) + 1
                          : 1;

    // The equipped weapon decides which character sheet is shown. Every melee
    // weapon uses the dedicated knife set. While standing
    // still we use the dedicated idle pose for the current facing direction.
    const char* walkPrefix = "player_walk";
    const char* idlePrefix = "player_idle";
    if (const ItemInstance* equipped = player.inventory().equippedItem();
        equipped != nullptr) {
        if (equipped->type == ItemType::Pistol) {
            walkPrefix = "player_pistol";
            idlePrefix = "player_idle_pistol";
        } else if (equipped->type == ItemType::MeleeWeapon) {
            walkPrefix = "player_knife";
            idlePrefix = "player_idle_knife";
        }
    }

    char spriteKey[48]{};
    if (walking) {
        std::snprintf(spriteKey, sizeof(spriteKey), "%s_%s_%d", walkPrefix, directionKey, frame);
    } else {
        std::snprintf(spriteKey, sizeof(spriteKey), "%s_%s", idlePrefix, directionKey);
    }

    bool usingIdlePose = false;
    const Texture* tex = assets.getTexture(spriteKey);
    if (!walking && tex != nullptr && tex->valid()) {
        usingIdlePose = true;
    }
    if ((tex == nullptr || !tex->valid()) && !walking) {
        char armedWalkKey[48]{};
        std::snprintf(
            armedWalkKey, sizeof(armedWalkKey), "%s_%s_1", walkPrefix, directionKey);
        tex = assets.getTexture(armedWalkKey);
    }
    if (tex == nullptr || !tex->valid()) {
        char unarmedKey[48]{};
        std::snprintf(unarmedKey, sizeof(unarmedKey), "player_walk_%s_%d", directionKey, frame);
        tex = assets.getTexture(unarmedKey);
    }
    if (tex == nullptr || !tex->valid()) {
        char unarmedIdleKey[48]{};
        std::snprintf(
            unarmedIdleKey, sizeof(unarmedIdleKey), "player_idle_%s", directionKey);
        tex = assets.getTexture(unarmedIdleKey);
        if (tex != nullptr && tex->valid()) {
            usingIdlePose = true;
        }
    }
    if (tex == nullptr || !tex->valid()) {
        tex = assets.getTexture("player_idle");
    }
    if (tex != nullptr && tex->valid()) {
        const float hurt = player.hurtFlashRatio();
        if (hurt > 0.001f) {
            const Uint8 tint = static_cast<Uint8>(255.0f - 120.0f * hurt);
            SDL_SetTextureColorMod(tex->get(), 255, tint, tint);
        }
        tex->render(renderer_, usingIdlePose ? idleSpriteRect : walkSpriteRect);
        SDL_SetTextureColorMod(tex->get(), 255, 255, 255);
        drawPactOverlays(usingIdlePose ? idleSpriteRect : walkSpriteRect, overlayState);
        return;
    }

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    const bool hurt = player.hurtFlashRatio() > 0.2f;

    const SDL_FRect legsRect{
        feetScreen.x - 10.0f,
        feetScreen.y - 14.0f,
        20.0f,
        16.0f,
    };
    SDL_SetRenderDrawColor(renderer_, hurt ? 190 : 42, hurt ? 60 : 52, hurt ? 60 : 66, 255);
    SDL_RenderFillRect(renderer_, &legsRect);

    const SDL_FRect torsoRect{
        feetScreen.x - 13.0f,
        feetScreen.y - 34.0f,
        26.0f,
        22.0f,
    };
    SDL_SetRenderDrawColor(
        renderer_, hurt ? 235 : 74, hurt ? 80 : 118, hurt ? 80 : 132, 255);
    SDL_RenderFillRect(renderer_, &torsoRect);

    const SDL_FRect headRect{
        feetScreen.x - 9.0f,
        feetScreen.y - 46.0f,
        18.0f,
        15.0f,
    };
    SDL_SetRenderDrawColor(
        renderer_, hurt ? 250 : 218, hurt ? 140 : 188, hurt ? 140 : 162, 255);
    SDL_RenderFillRect(renderer_, &headRect);

    if (!player.senses().flashlightDisabled) {
        const Vec2 lampOrigin = worldToScreen(player.flashlightOriginWorld());
        const SDL_FRect lampRect{lampOrigin.x - 4.0f, lampOrigin.y - 4.0f, 8.0f, 8.0f};
        SDL_SetRenderDrawColor(renderer_, 250, 232, 165, 255);
        SDL_RenderFillRect(renderer_, &lampRect);
    }
    drawPactOverlays(walkSpriteRect, overlayState);
}

void Renderer25D::renderMeleePactOverlays(const Player& player,
                                          const AssetManager& assets,
                                          const SDL_FRect& attackRect,
                                          const SDL_FRect& source,
                                          float spriteScale,
                                          int faceRow,
                                          int frameColumn) {
    const PlayerHexBonuses& bonuses = player.hexBonuses();
    if (!bonuses.overlayEyeActive && !bonuses.overlayHandActive &&
        !bonuses.overlayVeinsActive) {
        return;
    }

    struct Anchor {
        float x;
        float y;
    };

    const int row = std::clamp(faceRow, 0, 3);
    const int column =
        std::clamp(frameColumn, 0, Player::kAttackFrameCount - 1);

    // The knife sheet is a different drawing from the walk cycle, so every
    // direction/frame gets its own anchor measured directly from the sheet.
    // Values are cell-local pixels (688x384 per cell).
    static constexpr Anchor kEyeTargets[4][4] = {
        {{292.0f, 154.0f}, {287.0f, 157.0f}, {305.0f, 157.0f}, {279.0f, 157.0f}},
        {{411.0f, 150.0f}, {413.0f, 152.0f}, {410.0f, 151.0f}, {401.0f, 148.0f}},
        {{385.0f, 128.0f}, {384.0f, 129.0f}, {384.0f, 129.0f}, {376.0f, 128.0f}},
        {{343.0f, 188.0f}, {343.0f, 190.0f}, {343.0f, 190.0f}, {343.0f, 188.0f}},
    };
    static constexpr Anchor kHandTargets[4][4] = {
        {{369.0f, 318.0f}, {349.0f, 274.0f}, {445.0f, 287.0f}, {364.0f, 319.0f}},
        {{430.0f, 269.0f}, {452.0f, 246.0f}, {451.0f, 268.0f}, {418.0f, 292.0f}},
        {{430.0f, 275.0f}, {430.0f, 275.0f}, {257.0f, 275.0f}, {418.0f, 275.0f}},
        {{430.0f, 269.0f}, {269.0f, 280.0f}, {264.0f, 280.0f}, {258.0f, 280.0f}},
    };
    static constexpr Anchor kTorsoTargets[4] = {
        {345.0f, 270.0f}, {350.0f, 265.0f}, {345.0f, 247.0f}, {347.0f, 240.0f}};

    // Feature point inside each 64x64 overlay texture. The right-facing eye and
    // hand art is blank, so those layers mirror the left drawings.
    static constexpr Anchor kEyeFeature[4] = {
        {22.0f, 26.1f}, {22.0f, 26.1f}, {37.2f, 25.3f}, {0.0f, 0.0f}};
    static constexpr Anchor kHandFeature[4] = {
        {25.6f, 45.7f}, {25.6f, 45.7f}, {41.8f, 45.5f}, {21.7f, 45.8f}};
    static constexpr Anchor kVeinFeature[4] = {
        {21.6f, 25.1f}, {41.6f, 24.3f}, {37.1f, 25.8f}, {31.5f, 49.0f}};

    static constexpr const char* kStateNames[4] = {
        "chod_lewo", "chod_prawo", "chod_przod", "chod_tyl"};
    const char* state = kStateNames[row];
    const bool mirrorEyeHand = row == 1;

    const float pulse =
        0.88f + 0.12f * std::sin(static_cast<float>(column) * 1.7f);

    const auto toScreen = [&](Anchor cell) {
        return Vec2{attackRect.x + (cell.x - source.x) * spriteScale,
                    attackRect.y + (cell.y - source.y) * spriteScale};
    };

    // Draws the whole 64x64 overlay so `feature` lands exactly on `target`.
    const auto drawAnchored = [&](const char* effect,
                                  const char* stateKey,
                                  bool mirrored,
                                  Anchor feature,
                                  float scale,
                                  Vec2 target,
                                  float alpha) {
        char textureKey[64]{};
        std::snprintf(
            textureKey, sizeof(textureKey), "hex_overlay_%s_%s", effect, stateKey);
        const Texture* overlay = assets.getTexture(textureKey);
        if (overlay == nullptr || !overlay->valid()) {
            return;
        }

        const float featureX = mirrored ? 64.0f - feature.x : feature.x;
        const SDL_FRect dst{
            target.x - featureX * scale,
            target.y - feature.y * scale,
            64.0f * scale,
            64.0f * scale,
        };

        const Uint8 alphaByte =
            static_cast<Uint8>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
        overlay->setAlphaMod(alphaByte);
        if (mirrored) {
            SDL_RenderTextureRotated(renderer_,
                                     overlay->get(),
                                     nullptr,
                                     &dst,
                                     0.0,
                                     nullptr,
                                     SDL_FLIP_HORIZONTAL);
        } else {
            overlay->render(renderer_, dst);
        }

        // Additive glow keeps the curse readable over the baked blue swing arc.
        overlay->setBlendMode(SDL_BLENDMODE_ADD);
        overlay->setAlphaMod(static_cast<Uint8>(alphaByte * 35 / 100));
        if (mirrored) {
            SDL_RenderTextureRotated(renderer_,
                                     overlay->get(),
                                     nullptr,
                                     &dst,
                                     0.0,
                                     nullptr,
                                     SDL_FLIP_HORIZONTAL);
        } else {
            overlay->render(renderer_, dst);
        }
        overlay->setBlendMode(SDL_BLENDMODE_BLEND);
        overlay->setAlphaMod(255);
    };

    if (bonuses.overlayVeinsActive) {
        const Anchor target =
            (row == 3) ? kTorsoTargets[3] : kEyeTargets[row][column];
        drawAnchored("veins",
                     state,
                     false,
                     kVeinFeature[row],
                     1.6f,
                     toScreen(target),
                     0.82f * pulse);
    }

    if (bonuses.overlayHandActive) {
        drawAnchored("hand",
                     mirrorEyeHand ? "chod_lewo" : state,
                     mirrorEyeHand,
                     kHandFeature[row],
                     1.2f,
                     toScreen(kHandTargets[row][column]),
                     0.95f);
    }

    if (bonuses.overlayEyeActive && row != 3) {
        drawAnchored("eye",
                     mirrorEyeHand ? "chod_lewo" : state,
                     mirrorEyeHand,
                     kEyeFeature[row],
                     1.5f,
                     toScreen(kEyeTargets[row][column]),
                     0.95f);
    }
}

void Renderer25D::renderCombatWorldVfx(const SceneOverlayState& overlay) {
    if (overlay.meleeSlashes != nullptr) {
        for (const auto& slash : *overlay.meleeSlashes) {
            const float progress =
                1.0f - std::clamp(slash.timer / std::max(0.001f, slash.duration), 0.0f, 1.0f);
            const float alpha = 1.0f - progress;
            const Vec2 center = worldToScreen(slash.originWorld);

            constexpr int kArcSegments = 12;
            constexpr float kHalfSweep = 0.85f;
            SDL_Vertex verts[(kArcSegments + 1) * 2]{};
            int indices[kArcSegments * 6]{};

            const float innerR = slash.range * 0.42f;
            const float outerR = slash.range;
            for (int i = 0; i <= kArcSegments; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(kArcSegments);
                const float a = slash.angleRadians - kHalfSweep + t * (2.0f * kHalfSweep);
                const float edgeFade = std::sin(t * std::numbers::pi_v<float>);
                const float vAlpha = alpha * edgeFade * 0.85f;

                verts[i * 2 + 0] = SDL_Vertex{
                    {center.x + std::cos(a) * innerR, center.y + std::sin(a) * innerR},
                    {slash.color.r, slash.color.g, slash.color.b, 0.0f},
                    {0.0f, 0.0f},
                };
                verts[i * 2 + 1] = SDL_Vertex{
                    {center.x + std::cos(a) * outerR, center.y + std::sin(a) * outerR},
                    {slash.color.r, slash.color.g, slash.color.b, vAlpha},
                    {0.0f, 0.0f},
                };
            }

            for (int i = 0; i < kArcSegments; ++i) {
                const int b = i * 2;
                indices[i * 6 + 0] = b;
                indices[i * 6 + 1] = b + 1;
                indices[i * 6 + 2] = b + 3;
                indices[i * 6 + 3] = b;
                indices[i * 6 + 4] = b + 3;
                indices[i * 6 + 5] = b + 2;
            }

            SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
            SDL_RenderGeometry(renderer_,
                               nullptr,
                               verts,
                               (kArcSegments + 1) * 2,
                               indices,
                               kArcSegments * 6);
        }
    }

    if (overlay.bulletTracers != nullptr) {
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        for (const auto& tracer : *overlay.bulletTracers) {
            const float ratio =
                std::clamp(tracer.timer / std::max(0.001f, tracer.duration), 0.0f, 1.0f);
            const std::uint8_t alpha = static_cast<std::uint8_t>(ratio * 245.0f);
            const Vec2 a = worldToScreen(tracer.startWorld);
            const Vec2 b = worldToScreen(tracer.endWorld);
            SDL_SetRenderDrawColor(renderer_, 255, 236, 168, alpha);
            SDL_RenderLine(renderer_, a.x, a.y, b.x, b.y);
        }
    }

}

void Renderer25D::renderProceduralRadialGlow(Vec2 center,
                                             float radius,
                                             SDL_FColor innerColor) {
    constexpr int kSegments = 28;
    // Two-ring smooth radial falloff (center -> 55% mid ring -> 100% feathered edge)
    SDL_Vertex vertices[1 + (kSegments + 1) * 2]{};
    int indices[kSegments * 9]{};

    vertices[0].position = SDL_FPoint{center.x, center.y};
    vertices[0].color = innerColor;

    const float midRadius = radius * 0.55f;
    const SDL_FColor midColor{
        innerColor.r * 0.52f,
        innerColor.g * 0.52f,
        innerColor.b * 0.54f,
        innerColor.a * 0.52f,
    };
    const SDL_FColor outerColor{0.0f, 0.0f, 0.0f, 0.0f};

    for (int i = 0; i <= kSegments; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(kSegments);
        const float angle = t * 2.0f * std::numbers::pi_v<float>;
        const float cs = std::cos(angle);
        const float sn = std::sin(angle);

        vertices[1 + i].position =
            SDL_FPoint{center.x + cs * midRadius, center.y + sn * midRadius};
        vertices[1 + i].color = midColor;

        const int outerBase = 1 + (kSegments + 1);
        vertices[outerBase + i].position =
            SDL_FPoint{center.x + cs * radius, center.y + sn * radius};
        vertices[outerBase + i].color = outerColor;
    }

    const int outerBase = 1 + (kSegments + 1);
    for (int i = 0; i < kSegments; ++i) {
        const int mA = 1 + i;
        const int mB = 1 + i + 1;
        const int oA = outerBase + i;
        const int oB = outerBase + i + 1;

        indices[i * 9 + 0] = 0;
        indices[i * 9 + 1] = mA;
        indices[i * 9 + 2] = mB;

        indices[i * 9 + 3] = mA;
        indices[i * 9 + 4] = oA;
        indices[i * 9 + 5] = oB;

        indices[i * 9 + 6] = mA;
        indices[i * 9 + 7] = oB;
        indices[i * 9 + 8] = mB;
    }

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_ADD);
    SDL_RenderGeometry(renderer_,
                       nullptr,
                       vertices,
                       1 + (kSegments + 1) * 2,
                       indices,
                       kSegments * 9);
}

void Renderer25D::renderEllipseShadow(Vec2 center,
                                      float radiusX,
                                      float radiusY,
                                      SDL_FColor innerColor) {
    constexpr int kSegments = 28;
    constexpr float kMidScale = 0.6f;

    // Soft-edged ellipse: opaque core -> translucent mid ring -> feathered edge.
    SDL_Vertex vertices[1 + (kSegments + 1) * 2]{};
    int indices[kSegments * 9]{};

    vertices[0].position = SDL_FPoint{center.x, center.y};
    vertices[0].color = innerColor;

    const SDL_FColor midColor{
        innerColor.r,
        innerColor.g,
        innerColor.b,
        innerColor.a * 0.55f,
    };
    const SDL_FColor outerColor{innerColor.r, innerColor.g, innerColor.b, 0.0f};

    const int outerBase = 1 + (kSegments + 1);
    for (int i = 0; i <= kSegments; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(kSegments);
        const float angle = t * 2.0f * std::numbers::pi_v<float>;
        const float cs = std::cos(angle);
        const float sn = std::sin(angle);

        vertices[1 + i].position = SDL_FPoint{
            center.x + cs * radiusX * kMidScale,
            center.y + sn * radiusY * kMidScale,
        };
        vertices[1 + i].color = midColor;

        vertices[outerBase + i].position =
            SDL_FPoint{center.x + cs * radiusX, center.y + sn * radiusY};
        vertices[outerBase + i].color = outerColor;
    }

    for (int i = 0; i < kSegments; ++i) {
        const int mA = 1 + i;
        const int mB = 1 + i + 1;
        const int oA = outerBase + i;
        const int oB = outerBase + i + 1;

        indices[i * 9 + 0] = 0;
        indices[i * 9 + 1] = mA;
        indices[i * 9 + 2] = mB;

        indices[i * 9 + 3] = mA;
        indices[i * 9 + 4] = oA;
        indices[i * 9 + 5] = oB;

        indices[i * 9 + 6] = mA;
        indices[i * 9 + 7] = oB;
        indices[i * 9 + 8] = mB;
    }

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(renderer_,
                       nullptr,
                       vertices,
                       1 + (kSegments + 1) * 2,
                       indices,
                       kSegments * 9);
}

void Renderer25D::renderWallClippedFlashlightCone(const Room& room,
                                                  const Player& player,
                                                  const Texture* optionalConeTex) {
    constexpr int kRays = 48;
    const Vec2 originWorld = player.flashlightOriginWorld();
    const Vec2 originScreen = worldToScreen(originWorld);
    const float aimRad = player.aimAngleRadians();
    const float halfAngleRad = player.senses().visionHalfAngleRad;
    const float coneCenterRad = player.senses().visionConeCenterRad;
    const float maxRange = player.senses().visionRange * 1.08f;

    std::array<float, kRays + 1> clippedRanges{};
    for (int i = 0; i <= kRays; ++i) {
        const float u = (static_cast<float>(i) / static_cast<float>(kRays)) * 2.0f - 1.0f;
        const float rayAngle = aimRad + coneCenterRad + u * halfAngleRad;
        const Vec2 rayDir{std::cos(rayAngle), std::sin(rayAngle)};

        const float hitDist =
            room.raycastWallDistance(player.position(), rayDir, maxRange);
        clippedRanges[static_cast<std::size_t>(i)] = std::min(maxRange, hitDist + 28.0f);
    }

    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    vertices.reserve(1 + (kRays + 1) * 2);
    indices.reserve(kRays * 9);

    const SDL_FColor originColor{1.0f, 0.98f, 0.88f, 1.0f};
    vertices.push_back(SDL_Vertex{{originScreen.x, originScreen.y}, originColor, {0.0f, 0.5f}});

    for (int i = 0; i <= kRays; ++i) {
        const float u = (static_cast<float>(i) / static_cast<float>(kRays)) * 2.0f - 1.0f;
        const float rayAngle = aimRad + coneCenterRad + u * halfAngleRad;
        const float r = clippedRanges[static_cast<std::size_t>(i)];
        const float midR = std::min(r * 0.82f, maxRange * 0.74f);

        const float angularWeight =
            std::max(0.0f, std::cos(u * std::numbers::pi_v<float> * 0.46f));
        const float distAtten = 1.0f - 0.18f * (midR / std::max(1.0f, maxRange));
        const float intensity = std::min(1.0f, angularWeight * distAtten * 1.05f);

        const SDL_FColor midColor{
            intensity * 1.0f,
            intensity * 0.95f,
            intensity * 0.82f,
            intensity,
        };
        const float vCoord = (u + 1.0f) * 0.5f;
        vertices.push_back(SDL_Vertex{
            {originScreen.x + std::cos(rayAngle) * midR,
             originScreen.y + std::sin(rayAngle) * midR},
            midColor,
            {midR / std::max(1.0f, maxRange), vCoord},
        });
    }

    const int outerStart = static_cast<int>(vertices.size());
    const SDL_FColor zeroColor{0.0f, 0.0f, 0.0f, 0.0f};
    for (int i = 0; i <= kRays; ++i) {
        const float u = (static_cast<float>(i) / static_cast<float>(kRays)) * 2.0f - 1.0f;
        const float rayAngle = aimRad + coneCenterRad + u * halfAngleRad;
        const float r = clippedRanges[static_cast<std::size_t>(i)];
        const float vCoord = (u + 1.0f) * 0.5f;

        vertices.push_back(SDL_Vertex{
            {originScreen.x + std::cos(rayAngle) * r,
             originScreen.y + std::sin(rayAngle) * r},
            zeroColor,
            {1.0f, vCoord},
        });
    }

    for (int i = 0; i < kRays; ++i) {
        const int midA = 1 + i;
        const int midB = 1 + i + 1;
        const int outA = outerStart + i;
        const int outB = outerStart + i + 1;

        indices.push_back(0);
        indices.push_back(midA);
        indices.push_back(midB);

        indices.push_back(midA);
        indices.push_back(outA);
        indices.push_back(outB);

        indices.push_back(midA);
        indices.push_back(outB);
        indices.push_back(midB);
    }

    SDL_Texture* rawTex =
        (optionalConeTex != nullptr && optionalConeTex->valid()) ? optionalConeTex->get()
                                                                 : nullptr;
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_ADD);
    SDL_RenderGeometry(renderer_,
                       rawTex,
                       vertices.data(),
                       static_cast<int>(vertices.size()),
                       indices.data(),
                       static_cast<int>(indices.size()));
}

void Renderer25D::renderLightingPass(const Room& room,
                                     const Player& player,
                                     const AssetManager& assets,
                                     const SceneOverlayState& overlay,
                                     int outputWidth,
                                     int outputHeight) {
    if (!ensureLightmapSize(outputWidth, outputHeight)) {
        return;
    }

    if (!SDL_SetRenderTarget(renderer_, lightmapTexture_)) {
        return;
    }

    const bool echolocationActive = player.hexBonuses().echolocationActive;
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(
        renderer_, echolocationActive ? 0 : 5, echolocationActive ? 0 : 7,
        echolocationActive ? 0 : 10, 255);
    SDL_RenderClear(renderer_);

    if (overlay.menuBackground) {
        // Title flythrough: same near-black lightmap as gameplay, with only the
        // soft player aura at the camera focus. No flashlight cone, no fog
        // memory, and no dynamic objects are revealed.
        const Vec2 focus = worldToScreen(cameraWorld_);
        renderProceduralRadialGlow(
            focus, kPlayerAuraRadius, SDL_FColor{0.56f, 0.56f, 0.62f, 1.0f});
        renderProceduralRadialGlow(
            focus, kPlayerCoreGlowRadius, SDL_FColor{0.52f, 0.50f, 0.44f, 1.0f});

        SDL_SetRenderTarget(renderer_, nullptr);
        SDL_RenderTexture(renderer_, lightmapTexture_, nullptr, nullptr);
        return;
    }

    const Vec2 fogTopLeft = screenToWorld(Vec2{0.0f, 0.0f});
    const Vec2 fogBottomRight =
        screenToWorld(Vec2{static_cast<float>(outputWidth),
                           static_cast<float>(outputHeight)});
    const int fogMinTx =
        std::max(0, static_cast<int>(std::floor(fogTopLeft.x / Room::kTileSize)));
    const int fogMaxTx =
        std::min(room.width() - 1,
                 static_cast<int>(std::ceil(fogBottomRight.x / Room::kTileSize)));
    const int fogMinTy =
        std::max(0, static_cast<int>(std::floor(fogTopLeft.y / Room::kTileSize)));
    const int fogMaxTy =
        std::min(room.height() - 1,
                 static_cast<int>(std::ceil(fogBottomRight.y / Room::kTileSize)));

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    for (int ty = fogMinTy; ty <= fogMaxTy; ++ty) {
        for (int tx = fogMinTx; tx <= fogMaxTx; ++tx) {
            const Vec2 topLeft = worldToScreen(
                Vec2{static_cast<float>(tx) * Room::kTileSize,
                     static_cast<float>(ty) * Room::kTileSize});
            const SDL_FRect tileRect{
                topLeft.x,
                topLeft.y,
                Room::kTileSize,
                Room::kTileSize,
            };

            if (echolocationActive) {
                continue;
            }

            if (isFogTileDiscovered(tx, ty)) {
                SDL_SetRenderDrawColor(renderer_, 24, 28, 34, 255);
                SDL_RenderFillRect(renderer_, &tileRect);
                SDL_SetRenderDrawColor(renderer_, 12, 16, 22, 255);
                SDL_RenderRect(renderer_, &tileRect);
            } else {
                const std::uint32_t hash =
                    static_cast<std::uint32_t>(tx * 73856093) ^
                    static_cast<std::uint32_t>(ty * 19349663);
                if ((hash & 31u) == 0u) {
                    const SDL_FRect grain{
                        tileRect.x + static_cast<float>(hash % 60u),
                        tileRect.y + static_cast<float>((hash >> 8) % 60u),
                        1.0f,
                        1.0f,
                    };
                    SDL_SetRenderDrawColor(renderer_, 8, 10, 13, 255);
                    SDL_RenderFillRect(renderer_, &grain);
                }
            }
        }
    }

    // Soft circular gradient around the player + warm inner core so player
    // texture and nearby walls stay readable. Wypalone Zyly keeps the standard
    // disabled-flashlight personal visibility; echolocation adds contours only.
    const bool flashlightOff = player.senses().flashlightDisabled;
    const Vec2 playerBodyScreen =
        worldToScreen(Vec2{player.position().x, player.position().y - 20.0f});
    renderProceduralRadialGlow(
        playerBodyScreen,
        flashlightOff ? 224.0f : kPlayerAuraRadius,
        flashlightOff ? SDL_FColor{0.32f, 0.30f, 0.34f, 1.0f}
                      : SDL_FColor{0.56f, 0.56f, 0.62f, 1.0f});
    renderProceduralRadialGlow(
        playerBodyScreen,
        flashlightOff ? 92.0f : kPlayerCoreGlowRadius,
        flashlightOff ? SDL_FColor{0.28f, 0.22f, 0.20f, 1.0f}
                      : SDL_FColor{0.52f, 0.50f, 0.44f, 1.0f});

    // Wider & brighter wall-clipped main flashlight cone
    if (!flashlightOff) {
        const Texture* coneTex = assets.getTexture("light_cone");
        if (coneTex != nullptr) {
            coneTex->setBlendMode(SDL_BLENDMODE_ADD);
        }
        renderWallClippedFlashlightCone(room, player, coneTex);
    }

    // Brief muzzle flash right at barrel when firing pistol
    if (!echolocationActive && overlay.bulletTracers != nullptr) {
        for (const auto& tracer : *overlay.bulletTracers) {
            const float ratio =
                std::clamp(tracer.timer / std::max(0.001f, tracer.duration), 0.0f, 1.0f);
            if (ratio > 0.45f) {
                const Vec2 flashPos = worldToScreen(tracer.startWorld);
                renderProceduralRadialGlow(
                    flashPos,
                    95.0f,
                    SDL_FColor{0.85f * ratio, 0.70f * ratio, 0.40f * ratio, 1.0f});
            }
        }
    }

    SDL_SetRenderTarget(renderer_, nullptr);
    SDL_RenderTexture(renderer_, lightmapTexture_, nullptr, nullptr);
}

void Renderer25D::renderEcholocationPass(const Room& room,
                                         const Player& player,
                                         const SceneOverlayState& overlay) {
    if (overlay.echolocationPulses == nullptr || overlay.echolocationPulses->empty()) {
        return;
    }

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);

    constexpr int kSegments = 96;
    std::array<SDL_FPoint, kSegments + 1> ringPoints{};

    for (const auto& pulse : *overlay.echolocationPulses) {
        const float progress =
            1.0f - std::clamp(pulse.timer / std::max(0.001f, pulse.duration), 0.0f, 1.0f);
        const float radius = pulse.maxRadius * progress;
        const float fade = std::sin(progress * std::numbers::pi_v<float>);
        const std::uint8_t alpha = static_cast<std::uint8_t>(fade * 190.0f);
        const Vec2 originScreen = worldToScreen(pulse.originWorld);

        for (int i = 0; i <= kSegments; ++i) {
            const float angle =
                (static_cast<float>(i) / static_cast<float>(kSegments)) *
                2.0f * std::numbers::pi_v<float>;
            const Vec2 dir{std::cos(angle), std::sin(angle)};
            const float wallDistance =
                room.raycastWallDistance(pulse.originWorld, dir, pulse.maxRadius);
            const float visibleRadius = std::min(radius, wallDistance);
            ringPoints[static_cast<std::size_t>(i)] = SDL_FPoint{
                originScreen.x + std::cos(angle) * visibleRadius,
                originScreen.y + std::sin(angle) * visibleRadius,
            };
        }

        SDL_SetRenderDrawColor(renderer_, 210, 232, 232, alpha);
        SDL_RenderLines(renderer_, ringPoints.data(), kSegments + 1);

    }

    (void)room;
    (void)player;
}

void Renderer25D::renderNoiseRingsPass(const SceneOverlayState& overlay) {
    if (overlay.noiseRings == nullptr || overlay.noiseRings->empty()) {
        return;
    }

    constexpr int kSegments = 48;
    std::array<SDL_FPoint, kSegments + 1> ringPoints{};

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    for (const auto& ring : *overlay.noiseRings) {
        const float progress =
            1.0f - std::clamp(ring.timer / std::max(0.001f, ring.duration), 0.0f, 1.0f);
        const float radius = ring.maxRadius * progress;
        const std::uint8_t alpha =
            static_cast<std::uint8_t>((1.0f - progress) * 185.0f);

        const Vec2 center = worldToScreen(ring.originWorld);
        for (int i = 0; i <= kSegments; ++i) {
            const float angle =
                (static_cast<float>(i) / static_cast<float>(kSegments)) * 2.0f *
                std::numbers::pi_v<float>;
            ringPoints[static_cast<std::size_t>(i)] = SDL_FPoint{
                center.x + std::cos(angle) * radius,
                center.y + std::sin(angle) * radius,
            };
        }

        SDL_SetRenderDrawColor(renderer_, 240, 185, 95, alpha);
        SDL_RenderLines(renderer_, ringPoints.data(), kSegments + 1);
    }
}

void Renderer25D::renderSixthSensePass(const SceneOverlayState& overlay) {
    if (overlay.sixthSensePulses == nullptr || overlay.sixthSensePulses->empty()) {
        return;
    }

    constexpr int kRingSegs = 32;
    std::array<SDL_FPoint, kRingSegs + 1> outerRing{};
    std::array<SDL_FPoint, kRingSegs + 1> innerRing{};

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    for (const auto& pulse : *overlay.sixthSensePulses) {
        const float progress =
            1.0f - std::clamp(pulse.timer / std::max(0.001f, pulse.duration), 0.0f, 1.0f);
        const float fade = std::sin(progress * std::numbers::pi_v<float>);
        const std::uint8_t outerAlpha = static_cast<std::uint8_t>(fade * 225.0f);
        const std::uint8_t innerAlpha = static_cast<std::uint8_t>(fade * 170.0f);

        const float rOuter = 8.0f + pulse.maxRadius * progress;
        const float rInner = std::max(4.0f, rOuter * 0.52f);

        const Vec2 center =
            worldToScreen(Vec2{pulse.originWorld.x, pulse.originWorld.y - 16.0f});

        for (int i = 0; i <= kRingSegs; ++i) {
            const float a =
                (static_cast<float>(i) / static_cast<float>(kRingSegs)) * 2.0f *
                std::numbers::pi_v<float>;
            const float cs = std::cos(a);
            const float sn = std::sin(a);
            outerRing[static_cast<std::size_t>(i)] =
                SDL_FPoint{center.x + cs * rOuter, center.y + sn * rOuter};
            innerRing[static_cast<std::size_t>(i)] =
                SDL_FPoint{center.x + cs * rInner, center.y + sn * rInner};
        }

        // Crimson outer wave + pale white-rose inner echo on top of pitch-black mask
        SDL_SetRenderDrawColor(renderer_, 235, 38, 52, outerAlpha);
        SDL_RenderLines(renderer_, outerRing.data(), kRingSegs + 1);

        SDL_SetRenderDrawColor(renderer_, 255, 205, 210, innerAlpha);
        SDL_RenderLines(renderer_, innerRing.data(), kRingSegs + 1);
    }
}

void Renderer25D::renderPostEffectsPass(const Player& player,
                                        const SceneOverlayState& overlay) {
    const float viewW = static_cast<float>(viewportWidth_);
    const float viewH = static_cast<float>(viewportHeight_);

    if (overlay.transformation != nullptr && overlay.transformation->active) {
        const HexTransformationVfx& ritual = *overlay.transformation;
        const Vec2 start = worldToScreen(ritual.altarPositionWorld);
        const Vec2 end = worldToScreen(ritual.playerPositionWorld);
        const Vec2 direction = end - start;
        const Vec2 perpendicular{-direction.y, direction.x};
        const Vec2 normal = perpendicular.normalized();
        constexpr int kParticleCount = 8;
        constexpr float kParticleFlightSeconds = 0.70f;
        constexpr float kParticleSpacingSeconds = 0.045f;

        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        for (int i = 0; i < kParticleCount; ++i) {
            const float delay = static_cast<float>(i) * kParticleSpacingSeconds;
            const float progress = std::clamp(
                (ritual.elapsedSeconds - delay) / kParticleFlightSeconds, 0.0f, 1.0f);
            if (ritual.elapsedSeconds < delay || progress >= 1.0f) {
                continue;
            }

            const float arc = std::sin(progress * std::numbers::pi_v<float>) *
                              (5.0f + static_cast<float>(i % 3) * 2.0f);
            const Vec2 position = start + direction * progress + normal * arc;
            const float fade = std::sin(progress * std::numbers::pi_v<float>);
            const Uint8 alpha = static_cast<Uint8>(fade * 230.0f);
            const float size = 2.0f + static_cast<float>(i % 3);
            const SDL_FRect particle{
                position.x - size * 0.5f,
                position.y - size * 0.5f,
                size,
                size,
            };
            SDL_SetRenderDrawColor(renderer_, 255, 44, 58, alpha);
            SDL_RenderFillRect(renderer_, &particle);
        }
    }

    // Visceral blood vignette when hit (replaces HUD health bar during live gameplay)
    const float hpRatio = std::clamp(
        player.senses().health / std::max(1.0f, player.senses().maxHealth), 0.0f, 1.0f);
    const float dangerPulse =
        hpRatio < 0.30f ? 0.14f : 0.0f;
    const float redIntensity = std::max(player.hurtFlashRatio() * 0.42f, dangerPulse);

    if (redIntensity > 0.01f) {
        const std::uint8_t redAlpha = static_cast<std::uint8_t>(redIntensity * 255.0f);
        const SDL_FRect screenRect{0.0f, 0.0f, viewW, viewH};
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, 175, 16, 24, redAlpha);
        SDL_RenderFillRect(renderer_, &screenRect);
    }

    if (overlay.transformation != nullptr && overlay.transformation->active) {
        const float elapsed = overlay.transformation->elapsedSeconds;
        // The band flash peaks when the final frame lands instead of expiring
        // before the culmination; a faint pre-roll glow keeps the build-up alive.
        constexpr float kCulminationSeconds = 0.74f;
        const float flash = elapsed >= kCulminationSeconds
                                ? std::exp(-(elapsed - kCulminationSeconds) * 3.2f)
                                : 0.30f * std::exp(-elapsed * 5.0f);
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        for (int band = 0; band < 8; ++band) {
            const float inset = static_cast<float>(band) * 18.0f;
            const float bandAlpha =
                flash * (64.0f - static_cast<float>(band) * 5.0f);
            const Uint8 alpha = static_cast<Uint8>(std::clamp(bandAlpha, 0.0f, 255.0f));
            const SDL_FRect edges[]{
                {0.0f, inset, viewW, 18.0f},
                {0.0f, viewH - inset - 18.0f, viewW, 18.0f},
                {inset, 0.0f, 18.0f, viewH},
                {viewW - inset - 18.0f, 0.0f, 18.0f, viewH},
            };
            SDL_SetRenderDrawColor(renderer_, 124, 8, 18, alpha);
            for (const SDL_FRect& edge : edges) {
                SDL_RenderFillRect(renderer_, &edge);
            }
        }
    }

    // Minimal diegetic world-anchored interaction tag right over the nearby object
    if (overlay.worldPrompt != nullptr && !overlay.worldPrompt->text.empty() &&
        player.isAlive()) {
        const Vec2 anchor = worldToScreen(overlay.worldPrompt->worldPos);
        const float textW =
            static_cast<float>(overlay.worldPrompt->text.size()) * 10.4f;
        drawScaledText(anchor.x - textW * 0.5f,
                       anchor.y - 44.0f,
                       1.3f,
                       ColorRGBA{238, 226, 178, 235},
                       overlay.worldPrompt->text);
    }

    // Death screen
    if (!player.isAlive()) {
        const SDL_FRect full{0.0f, 0.0f, viewW, viewH};
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, 14, 3, 5, 215);
        SDL_RenderFillRect(renderer_, &full);

        const std::string deadTitle = "NIE ZYJESZ";
        const std::string deadSub = "Wcisnij [R] aby rozpoczac od nowa";
        drawScaledText((viewW - static_cast<float>(deadTitle.size()) * 24.0f) * 0.5f,
                       viewH * 0.42f,
                       3.0f,
                       ColorRGBA{225, 48, 54, 255},
                       deadTitle);
        drawScaledText((viewW - static_cast<float>(deadSub.size()) * 14.0f) * 0.5f,
                       viewH * 0.52f,
                       1.75f,
                       ColorRGBA{220, 215, 210, 255},
                       deadSub);
    }
}

void Renderer25D::renderReticle(Vec2 mouseScreenPos) {
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 220, 212, 188, 130);

    const SDL_FRect horizontal{mouseScreenPos.x - 6.0f, mouseScreenPos.y - 1.0f, 12.0f, 2.0f};
    const SDL_FRect vertical{mouseScreenPos.x - 1.0f, mouseScreenPos.y - 6.0f, 2.0f, 12.0f};
    SDL_RenderFillRect(renderer_, &horizontal);
    SDL_RenderFillRect(renderer_, &vertical);
}

void Renderer25D::renderScene(const Room& room,
                              const Player& player,
                              const AssetManager& assets,
                              const Notebook& notebook,
                              Vec2 mouseScreenPos,
                              const SceneOverlayState& overlay) {
    if (renderer_ == nullptr) {
        return;
    }

    SDL_GetRenderOutputSize(renderer_, &viewportWidth_, &viewportHeight_);

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);

    // Compute visible tile bounds with generous padding for 2.5D wall height
    const Vec2 topLeftWorld = screenToWorld(Vec2{-128.0f, -128.0f});
    const Vec2 bottomRightWorld = screenToWorld(Vec2{
        static_cast<float>(viewportWidth_) + 128.0f,
        static_cast<float>(viewportHeight_) + 128.0f,
    });

    const int minTx = std::max(
        0, static_cast<int>(std::floor(topLeftWorld.x / Room::kTileSize)));
    const int maxTx = std::min(
        room.width() - 1,
        static_cast<int>(std::ceil(bottomRightWorld.x / Room::kTileSize)));
    const int minTy = std::max(
        0, static_cast<int>(std::floor(topLeftWorld.y / Room::kTileSize)));
    const int maxTy = std::min(
        room.height() - 1,
        static_cast<int>(std::ceil(bottomRightWorld.y / Room::kTileSize)));

    if (!overlay.menuBackground) {
        updateFogOfWar(room, player, overlay);
    }

    // Pass 1: Floor, open thresholds, AO shadows, corpses, notes, and ground items
    renderFloorPass(room, assets, player, overlay, minTx, maxTx, minTy, maxTy);
    renderCorpsesItemsAndNotesPass(room, assets, player, overlay);

    // Pass 2: Painter's Algorithm (Y-sorted visible 2.5D walls, closed doors, props, enemies, player)
    renderQueue_.clear();

    for (int ty = minTy; ty <= maxTy; ++ty) {
        for (int tx = minTx; tx <= maxTx; ++tx) {
            const TileType t = room.tileAt(tx, ty);
            if (t == TileType::Wall) {
                renderQueue_.push_back(RenderItem{
                    static_cast<float>(ty + 1) * Room::kTileSize,
                    RenderKind::Wall,
                    tx,
                    ty,
                    nullptr,
                    nullptr,
                    nullptr,
                });
            } else if (t == TileType::Door) {
                if (const WorldDoor* door = room.findDoorAtTile(tx, ty);
                    door != nullptr && !door->open) {
                    renderQueue_.push_back(RenderItem{
                        static_cast<float>(ty + 1) * Room::kTileSize,
                        RenderKind::ClosedDoor,
                        tx,
                        ty,
                        nullptr,
                        nullptr,
                        door,
                    });
                }
            }
        }
    }

    for (const auto& prop : room.interactiveObjects()) {
        if (!isWorldPositionVisible(room, player, overlay, prop.position)) {
            continue;
        }
        renderQueue_.push_back(RenderItem{
            prop.position.y + 12.0f,
            RenderKind::InteractiveProp,
            prop.tileX,
            prop.tileY,
            nullptr,
            &prop,
            nullptr,
        });
    }

    for (const auto& enemyPtr : room.enemies()) {
        if (enemyPtr != nullptr && (enemyPtr->isAlive() || enemyPtr->isDying())) {
            if (!isWorldPositionVisible(room, player, overlay, enemyPtr->position())) {
                continue;
            }
            renderQueue_.push_back(RenderItem{
                enemyPtr->position().y,
                RenderKind::Enemy,
                0,
                0,
                enemyPtr.get(),
                nullptr,
                nullptr,
            });
        }
    }

    if (!overlay.menuBackground) {
        renderQueue_.push_back(RenderItem{
            player.position().y,
            RenderKind::Player,
            0,
            0,
            nullptr,
            nullptr,
            nullptr,
        });
    }

    std::stable_sort(renderQueue_.begin(),
                     renderQueue_.end(),
                     [](const RenderItem& lhs, const RenderItem& rhs) {
                         return lhs.sortY < rhs.sortY;
                     });

    for (const auto& item : renderQueue_) {
        switch (item.kind) {
            case RenderKind::Wall:
                renderWallBlock(room, assets, notebook, item.tileX, item.tileY);
                break;
            case RenderKind::ClosedDoor:
                if (item.door != nullptr) {
                    renderClosedDoorBlock(*item.door, assets);
                }
                break;
            case RenderKind::InteractiveProp:
                if (item.prop != nullptr) {
                    renderInteractiveProp(*item.prop, assets);
                }
                break;
            case RenderKind::Enemy:
                if (item.enemy != nullptr) {
                    renderEnemy(*item.enemy, assets);
                }
                break;
            case RenderKind::Player:
                renderPlayer(player, assets, overlay.transformation);
                break;
        }
    }

    renderCombatWorldVfx(overlay);

    // Pass 3: 100% Pitch-Black Darkness Mask + Raycasted Flashlight Cone.
    // The title flythrough uses the same darkness mask (menu branch inside).
    renderLightingPass(room, player, assets, overlay, viewportWidth_, viewportHeight_);

    if (overlay.menuBackground) {
        return;
    }

    // Pass 4: Acoustic gunshot waves + Sixth Sense pulses ON TOP of darkness (no HUD bars!)
    renderNoiseRingsPass(overlay);
    renderSixthSensePass(overlay);
    renderEcholocationPass(room, player, overlay);
    renderPostEffectsPass(player, overlay);

    if (!overlay.hideReticle) {
        renderReticle(mouseScreenPos);
    }
}

} // namespace hackathon
