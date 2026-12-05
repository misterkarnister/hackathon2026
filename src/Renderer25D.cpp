#include "Renderer25D.hpp"

#include "AssetManager.hpp"
#include "Enemy.hpp"
#include "Player.hpp"
#include "Room.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace hackathon {

namespace {
constexpr float kCameraFollowSpeed = 8.5f;
constexpr float kCameraMaxLookAhead = 46.0f;
constexpr float kPlayerAuraRadius = 104.0f;
constexpr float kPlayerCoreGlowRadius = 52.0f;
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

void Renderer25D::snapCamera(Vec2 worldPos) {
    cameraWorld_ = worldPos;
}

void Renderer25D::updateCamera(Vec2 playerWorldPos, Vec2 mouseScreenPos, float deltaSeconds) {
    if (renderer_ != nullptr) {
        SDL_GetRenderOutputSize(renderer_, &viewportWidth_, &viewportHeight_);
    }

    const Vec2 screenCenter{
        static_cast<float>(viewportWidth_) * 0.5f,
        static_cast<float>(viewportHeight_) * 0.5f,
    };
    const Vec2 mouseOffset = mouseScreenPos - screenCenter;
    const float maxRadius = std::max(1.0f, std::min(screenCenter.x, screenCenter.y));
    const float factor = std::clamp(mouseOffset.length() / maxRadius, 0.0f, 1.0f);
    const Vec2 lookAhead = mouseOffset.normalized() * (factor * kCameraMaxLookAhead);

    const Vec2 targetWorld = playerWorldPos + lookAhead;
    const float alpha = 1.0f - std::exp(-kCameraFollowSpeed * deltaSeconds);
    cameraWorld_ += (targetWorld - cameraWorld_) * alpha;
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
    if (const Texture* tex = assets.getTexture(textureKey);
        tex != nullptr && tex->valid()) {
        tex->render(renderer_, dstRect);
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

            const bool alt = ((tx + ty) & 1) != 0;
            const ColorRGBA floorColor = safeTile
                                             ? (alt ? ColorRGBA{52, 45, 40, 255}
                                                    : ColorRGBA{46, 39, 34, 255})
                                             : (alt ? ColorRGBA{42, 46, 56, 255}
                                                    : ColorRGBA{37, 41, 50, 255});
            drawTextureOrRect(assets, "tile_floor", tileRect, floorColor);

            if (assets.getTexture("tile_floor") == nullptr) {
                SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(renderer_, 20, 22, 28, 90);
                SDL_RenderRect(renderer_, &tileRect);
            }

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
                    drawTextureOrRect(
                        assets, "tile_door", threshold, ColorRGBA{68, 62, 54, 255});
                }
            }
        }
    }

    // Wall ambient occlusion floor shadows
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 4, 6, 10, 120);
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
}

void Renderer25D::renderCorpsesItemsAndNotesPass(const Room& room,
                                                 const AssetManager& assets) {
    for (const auto& enemyPtr : room.enemies()) {
        if (enemyPtr == nullptr || enemyPtr->isAlive()) {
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
        drawTextureOrRect(assets, "enemy_dead", corpseRect, ColorRGBA{58, 42, 46, 255});
    }

    for (const auto& note : room.groundNotes()) {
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
    drawTextureOrRect(
        assets,
        "tile_door",
        frontRect,
        codeLocked ? ColorRGBA{72, 68, 56, 255} : ColorRGBA{84, 52, 48, 255});

    // 2.5D heavy security door top cap
    const SDL_FRect roofRect{
        groundTopLeft.x,
        groundTopLeft.y - wallHeight,
        tileSize,
        tileSize,
    };
    drawTextureOrRect(
        assets,
        "tile_door",
        roofRect,
        codeLocked ? ColorRGBA{102, 96, 78, 255} : ColorRGBA{118, 74, 66, 255});

    if (assets.getTexture("tile_door") == nullptr) {
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(renderer_, 34, 36, 42, 255);
        SDL_RenderRect(renderer_, &roofRect);
        SDL_RenderRect(renderer_, &frontRect);

        // Lock indicator bar across the door
        const SDL_FRect lockBar{
            frontRect.x + 12.0f,
            frontRect.y + 18.0f,
            frontRect.w - 24.0f,
            8.0f,
        };
        if (codeLocked) {
            SDL_SetRenderDrawColor(renderer_, 238, 186, 62, 255);
        } else {
            SDL_SetRenderDrawColor(renderer_, 224, 58, 64, 255);
        }
        SDL_RenderFillRect(renderer_, &lockBar);
    }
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
    }
}

void Renderer25D::renderWallBlock(const Room& room,
                                  const AssetManager& assets,
                                  int tx,
                                  int ty) {
    constexpr float tileSize = Room::kTileSize;
    constexpr float wallHeight = Room::kWallHeight;

    const Vec2 groundTopLeft = worldToScreen(Vec2{
        static_cast<float>(tx) * tileSize,
        static_cast<float>(ty) * tileSize,
    });
    const float groundBottomY = groundTopLeft.y + tileSize;

    if (!room.isWallTile(tx, ty + 1)) {
        const SDL_FRect frontRect{
            groundTopLeft.x,
            groundBottomY - wallHeight,
            tileSize,
            wallHeight,
        };

        drawTextureOrRect(assets, "tile_wall_front", frontRect, ColorRGBA{64, 71, 88, 255});

        if (assets.getTexture("tile_wall_front") == nullptr) {
            const SDL_FColor topShade{0.31f, 0.35f, 0.43f, 1.0f};
            const SDL_FColor bottomShade{0.16f, 0.18f, 0.24f, 1.0f};
            const SDL_Vertex quadVerts[4] = {
                {{frontRect.x, frontRect.y}, topShade, {0.0f, 0.0f}},
                {{frontRect.x + frontRect.w, frontRect.y}, topShade, {1.0f, 0.0f}},
                {{frontRect.x + frontRect.w, frontRect.y + frontRect.h},
                 bottomShade,
                 {1.0f, 1.0f}},
                {{frontRect.x, frontRect.y + frontRect.h}, bottomShade, {0.0f, 1.0f}},
            };
            constexpr int quadIndices[6] = {0, 1, 2, 0, 2, 3};
            SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
            SDL_RenderGeometry(renderer_, nullptr, quadVerts, 4, quadIndices, 6);

            const SDL_FRect baseboard{
                frontRect.x,
                frontRect.y + frontRect.h - 6.0f,
                frontRect.w,
                6.0f,
            };
            SDL_SetRenderDrawColor(renderer_, 28, 31, 40, 255);
            SDL_RenderFillRect(renderer_, &baseboard);
        }
    }

    const SDL_FRect roofRect{
        groundTopLeft.x,
        groundTopLeft.y - wallHeight,
        tileSize,
        tileSize,
    };
    drawTextureOrRect(assets, "tile_wall_top", roofRect, ColorRGBA{98, 108, 130, 255});

    if (assets.getTexture("tile_wall_top") == nullptr) {
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(renderer_, 132, 144, 170, 255);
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
        SDL_SetRenderDrawColor(renderer_, 76, 84, 102, 255);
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
}

void Renderer25D::renderEnemy(const Enemy& enemy, const AssetManager& assets) {
    const Vec2 feetScreen = worldToScreen(enemy.position());

    const SDL_FRect shadowRect{
        feetScreen.x - 16.0f,
        feetScreen.y - 5.0f,
        32.0f,
        11.0f,
    };
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 5, 6, 10, 155);
    SDL_RenderFillRect(renderer_, &shadowRect);

    const SDL_FRect spriteRect{
        feetScreen.x - Enemy::kVisualWidth * 0.5f,
        feetScreen.y - Enemy::kVisualHeight + 4.0f,
        Enemy::kVisualWidth,
        Enemy::kVisualHeight,
    };

    if (const Texture* tex = assets.getTexture(enemy.textureKey());
        tex != nullptr && tex->valid()) {
        tex->render(renderer_, spriteRect);
    } else {
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);

        const bool flash = enemy.hitFlashRatio() > 0.15f;
        const SDL_FRect legs{
            feetScreen.x - 11.0f,
            feetScreen.y - 14.0f,
            22.0f,
            16.0f,
        };
        SDL_SetRenderDrawColor(
            renderer_, flash ? 235 : 52, flash ? 210 : 38, flash ? 210 : 44, 255);
        SDL_RenderFillRect(renderer_, &legs);

        const SDL_FRect hunchTorso{
            feetScreen.x - 15.0f,
            feetScreen.y - 36.0f,
            30.0f,
            24.0f,
        };
        SDL_SetRenderDrawColor(
            renderer_, flash ? 250 : 108, flash ? 225 : 52, flash ? 225 : 58, 255);
        SDL_RenderFillRect(renderer_, &hunchTorso);

        const SDL_FRect head{
            feetScreen.x - 10.0f,
            feetScreen.y - 47.0f,
            20.0f,
            13.0f,
        };
        SDL_SetRenderDrawColor(
            renderer_, flash ? 255 : 146, flash ? 240 : 124, flash ? 240 : 118, 255);
        SDL_RenderFillRect(renderer_, &head);

        const SDL_FRect leftEye{feetScreen.x - 6.0f, feetScreen.y - 42.0f, 4.0f, 4.0f};
        const SDL_FRect rightEye{feetScreen.x + 2.0f, feetScreen.y - 42.0f, 4.0f, 4.0f};
        SDL_SetRenderDrawColor(renderer_, 245, 50, 55, 255);
        SDL_RenderFillRect(renderer_, &leftEye);
        SDL_RenderFillRect(renderer_, &rightEye);
    }
}

void Renderer25D::renderPlayer(const Player& player, const AssetManager& assets) {
    const Vec2 feetScreen = worldToScreen(player.position());

    renderEllipseShadow(Vec2{feetScreen.x, feetScreen.y - 2.0f},
                        26.0f,
                        13.0f,
                        SDL_FColor{5.0f / 255.0f,
                                   7.0f / 255.0f,
                                   12.0f / 255.0f,
                                   150.0f / 255.0f});

    // Hero frames are 64x64 with the body occupying roughly 34x52 px and the feet at
    // y ~= 60. Draw them at 96x96 so the walk cycle keeps its aspect ratio, then
    // align the transparent margin below the feet to the ground position.
    constexpr float kSpriteSize = 96.0f;
    constexpr float kFeetMargin = (64.0f - 60.0f) / 64.0f * kSpriteSize;
    const SDL_FRect walkSpriteRect{
        feetScreen.x - kSpriteSize * 0.5f,
        feetScreen.y + kFeetMargin - kSpriteSize,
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

    const int frame = player.isWalking()
                          ? std::clamp(player.walkFrame(), 0, Player::kWalkFrameCount - 1) + 1
                          : 1;

    // The equipped weapon decides which character sheet is shown. There is no
    // dedicated pipe art, so every melee weapon uses the knife set.
    const char* walkPrefix = "player_walk";
    if (const ItemInstance* equipped = player.inventory().equippedItem();
        equipped != nullptr) {
        if (equipped->type == ItemType::Pistol) {
            walkPrefix = "player_pistol";
        } else if (equipped->type == ItemType::MeleeWeapon) {
            walkPrefix = "player_knife";
        }
    }

    char spriteKey[48]{};
    std::snprintf(spriteKey, sizeof(spriteKey), "%s_%s_%d", walkPrefix, directionKey, frame);

    const Texture* tex = assets.getTexture(spriteKey);
    if (tex == nullptr || !tex->valid()) {
        char unarmedKey[48]{};
        std::snprintf(unarmedKey, sizeof(unarmedKey), "player_walk_%s_%d", directionKey, frame);
        tex = assets.getTexture(unarmedKey);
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
        tex->render(renderer_, walkSpriteRect);
        SDL_SetTextureColorMod(tex->get(), 255, 255, 255);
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

    const Vec2 lampOrigin = worldToScreen(player.flashlightOriginWorld());
    const SDL_FRect lampRect{lampOrigin.x - 4.0f, lampOrigin.y - 4.0f, 8.0f, 8.0f};
    SDL_SetRenderDrawColor(renderer_, 250, 232, 165, 255);
    SDL_RenderFillRect(renderer_, &lampRect);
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
                    {0.85f, 0.90f, 0.96f, 0.0f},
                    {0.0f, 0.0f},
                };
                verts[i * 2 + 1] = SDL_Vertex{
                    {center.x + std::cos(a) * outerR, center.y + std::sin(a) * outerR},
                    {0.92f, 0.95f, 1.0f, vAlpha},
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

    // Subtle deep shadow ambient (~12-16 / 255) instead of pure RGB(0,0,0)
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);

    // Soft ~104px circular gradient around the player + warm inner core so player texture & nearby walls are always clearly visible
    const Vec2 playerBodyScreen =
        worldToScreen(Vec2{player.position().x, player.position().y - 20.0f});
    renderProceduralRadialGlow(
        playerBodyScreen, kPlayerAuraRadius, SDL_FColor{0.56f, 0.56f, 0.62f, 1.0f});
    renderProceduralRadialGlow(
        playerBodyScreen, kPlayerCoreGlowRadius, SDL_FColor{0.52f, 0.50f, 0.44f, 1.0f});

    // Wider & brighter wall-clipped main flashlight cone
    const Texture* coneTex = assets.getTexture("light_cone");
    if (coneTex != nullptr) {
        coneTex->setBlendMode(SDL_BLENDMODE_ADD);
    }
    renderWallClippedFlashlightCone(room, player, coneTex);

    // Brief muzzle flash right at barrel when firing pistol
    if (overlay.bulletTracers != nullptr) {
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

    // Pass 1: Floor, open thresholds, AO shadows, corpses, notes, and ground items
    renderFloorPass(room, assets, minTx, maxTx, minTy, maxTy);
    renderCorpsesItemsAndNotesPass(room, assets);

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
        if (enemyPtr != nullptr && enemyPtr->isAlive()) {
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

    renderQueue_.push_back(RenderItem{
        player.position().y,
        RenderKind::Player,
        0,
        0,
        nullptr,
        nullptr,
        nullptr,
    });

    std::stable_sort(renderQueue_.begin(),
                     renderQueue_.end(),
                     [](const RenderItem& lhs, const RenderItem& rhs) {
                         return lhs.sortY < rhs.sortY;
                     });

    for (const auto& item : renderQueue_) {
        switch (item.kind) {
            case RenderKind::Wall:
                renderWallBlock(room, assets, item.tileX, item.tileY);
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
                renderPlayer(player, assets);
                break;
        }
    }

    renderCombatWorldVfx(overlay);

    // Pass 3: 100% Pitch-Black Darkness Mask + Raycasted Flashlight Cone
    renderLightingPass(room, player, assets, overlay, viewportWidth_, viewportHeight_);

    // Pass 4: Acoustic gunshot waves + Sixth Sense pulses ON TOP of darkness (no HUD bars!)
    renderNoiseRingsPass(overlay);
    renderSixthSensePass(overlay);
    renderPostEffectsPass(player, overlay);

    if (!overlay.hideReticle) {
        renderReticle(mouseScreenPos);
    }
}

} // namespace hackathon
