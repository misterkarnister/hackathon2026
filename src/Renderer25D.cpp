#include "Renderer25D.hpp"

#include "AssetManager.hpp"
#include "Enemy.hpp"
#include "Inventory.hpp"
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
constexpr float kCameraMaxLookAhead = 48.0f;
constexpr float kFlashlightHalfAngleRad = 0.62f;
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

    SDL_SetRenderScale(renderer_, scale, scale);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);

    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, color.a);
    SDL_RenderDebugText(renderer_, (x + 1.5f) / scale, (y + 1.5f) / scale, text.c_str());

    SDL_SetRenderDrawColor(renderer_, color.r, color.g, color.b, color.a);
    SDL_RenderDebugText(renderer_, x / scale, y / scale, text.c_str());

    SDL_SetRenderScale(renderer_, 1.0f, 1.0f);
}

void Renderer25D::renderFloorPass(const Room& room, const AssetManager& assets) {
    constexpr float tileSize = Room::kTileSize;

    for (int ty = 0; ty < room.height(); ++ty) {
        for (int tx = 0; tx < room.width(); ++tx) {
            const TileType type = room.tileAt(tx, ty);
            if (type != TileType::Floor && type != TileType::Door) {
                continue;
            }

            const Vec2 topLeft = worldToScreen(Vec2{
                static_cast<float>(tx) * tileSize,
                static_cast<float>(ty) * tileSize,
            });
            const SDL_FRect tileRect{topLeft.x, topLeft.y, tileSize, tileSize};

            const bool alt = ((tx + ty) & 1) != 0;
            const ColorRGBA floorColor = room.isSafeRoom()
                                             ? (alt ? ColorRGBA{52, 46, 42, 255}
                                                    : ColorRGBA{46, 40, 36, 255})
                                             : (alt ? ColorRGBA{42, 46, 56, 255}
                                                    : ColorRGBA{37, 41, 50, 255});
            drawTextureOrRect(assets, "tile_floor", tileRect, floorColor);

            if (assets.getTexture("tile_floor") == nullptr) {
                SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(renderer_, 20, 22, 28, 90);
                SDL_RenderRect(renderer_, &tileRect);
            }

            if (type == TileType::Door) {
                bool isLocked = false;
                for (const auto& door : room.doors()) {
                    if (door.tileX == tx && door.tileY == ty && !door.unlocked) {
                        isLocked = true;
                        break;
                    }
                }

                const SDL_FRect doorRect{
                    topLeft.x + 4.0f,
                    topLeft.y + 4.0f,
                    tileSize - 8.0f,
                    tileSize - 8.0f,
                };
                const ColorRGBA outerCol =
                    isLocked ? ColorRGBA{128, 44, 48, 255} : ColorRGBA{138, 92, 46, 255};
                drawTextureOrRect(assets, "tile_door", doorRect, outerCol);

                if (assets.getTexture("tile_door") == nullptr) {
                    const SDL_FRect innerPlate{
                        topLeft.x + 14.0f,
                        topLeft.y + 14.0f,
                        tileSize - 28.0f,
                        tileSize - 28.0f,
                    };
                    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
                    if (isLocked) {
                        SDL_SetRenderDrawColor(renderer_, 204, 68, 72, 255);
                    } else {
                        SDL_SetRenderDrawColor(renderer_, 196, 142, 74, 255);
                    }
                    SDL_RenderFillRect(renderer_, &innerPlate);
                }
            }
        }
    }

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 4, 6, 10, 115);
    for (int ty = 0; ty < room.height(); ++ty) {
        for (int tx = 0; tx < room.width(); ++tx) {
            const TileType type = room.tileAt(tx, ty);
            if (type != TileType::Floor && type != TileType::Door) {
                continue;
            }

            const Vec2 topLeft = worldToScreen(Vec2{
                static_cast<float>(tx) * tileSize,
                static_cast<float>(ty) * tileSize,
            });

            if (room.tileAt(tx, ty - 1) == TileType::Wall) {
                const SDL_FRect southShadow{topLeft.x, topLeft.y, tileSize, 16.0f};
                SDL_RenderFillRect(renderer_, &southShadow);
            }
            if (room.tileAt(tx - 1, ty) == TileType::Wall) {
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

    // Collectible lore notes on floor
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

    // Ground items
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

        // 2.5D Storage Chest placeholder (front body + elevated lid + brass lock)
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
    } else {
        // Hex Altar (2.5D obsidian ritual pedestal + crimson basin)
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
        SDL_SetRenderDrawColor(renderer_, 42, 32, 48, 255);
        SDL_RenderFillRect(renderer_, &pillarFront);

        const SDL_FRect altarCap{screenPos.x - 25.0f, screenPos.y - 44.0f, 50.0f, 22.0f};
        SDL_SetRenderDrawColor(renderer_, 66, 48, 74, 255);
        SDL_RenderFillRect(renderer_, &altarCap);

        const SDL_FRect bloodBasin{screenPos.x - 15.0f, screenPos.y - 39.0f, 30.0f, 12.0f};
        SDL_SetRenderDrawColor(renderer_, 214, 38, 56, 255);
        SDL_RenderFillRect(renderer_, &bloodBasin);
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

    if (room.tileAt(tx, ty + 1) != TileType::Wall) {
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
        if (room.tileAt(tx, ty - 1) != TileType::Wall) {
            const SDL_FRect northLip{roofRect.x, roofRect.y, roofRect.w, 3.0f};
            SDL_RenderFillRect(renderer_, &northLip);
        }
        if (room.tileAt(tx, ty + 1) != TileType::Wall) {
            const SDL_FRect southLip{
                roofRect.x,
                roofRect.y + roofRect.h - 3.0f,
                roofRect.w,
                3.0f,
            };
            SDL_RenderFillRect(renderer_, &southLip);
        }
        SDL_SetRenderDrawColor(renderer_, 76, 84, 102, 255);
        if (room.tileAt(tx - 1, ty) != TileType::Wall) {
            const SDL_FRect westLip{roofRect.x, roofRect.y, 2.0f, roofRect.h};
            SDL_RenderFillRect(renderer_, &westLip);
        }
        if (room.tileAt(tx + 1, ty) != TileType::Wall) {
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

    if (enemy.health() < enemy.maxHealth() - 0.1f) {
        const float ratio = std::clamp(enemy.health() / enemy.maxHealth(), 0.0f, 1.0f);
        const SDL_FRect barBg{feetScreen.x - 16.0f, feetScreen.y - 56.0f, 32.0f, 5.0f};
        const SDL_FRect barFg{
            feetScreen.x - 15.0f,
            feetScreen.y - 55.0f,
            30.0f * ratio,
            3.0f,
        };
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(renderer_, 20, 20, 24, 255);
        SDL_RenderFillRect(renderer_, &barBg);
        SDL_SetRenderDrawColor(renderer_, 210, 52, 58, 255);
        SDL_RenderFillRect(renderer_, &barFg);
    }

    if (enemy.state() == EnemyState::Chasing) {
        drawScaledText(
            feetScreen.x - 4.0f, feetScreen.y - 72.0f, 1.5f, ColorRGBA{250, 70, 70, 255}, "!");
    } else if (enemy.state() == EnemyState::Investigating) {
        drawScaledText(feetScreen.x - 4.0f,
                       feetScreen.y - 72.0f,
                       1.5f,
                       ColorRGBA{240, 200, 80, 255},
                       "?");
    }
}

void Renderer25D::renderPlayer(const Player& player, const AssetManager& assets) {
    const Vec2 feetScreen = worldToScreen(player.position());

    const SDL_FRect shadowRect{
        feetScreen.x - 15.0f,
        feetScreen.y - 5.0f,
        30.0f,
        11.0f,
    };
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 5, 7, 12, 150);
    SDL_RenderFillRect(renderer_, &shadowRect);

    const SDL_FRect spriteRect{
        feetScreen.x - Player::kVisualWidth * 0.5f,
        feetScreen.y - Player::kVisualHeight + 4.0f,
        Player::kVisualWidth,
        Player::kVisualHeight,
    };

    if (const Texture* tex = assets.getTexture("player_idle");
        tex != nullptr && tex->valid()) {
        tex->render(renderer_, spriteRect);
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
    constexpr int kSegments = 24;
    SDL_Vertex vertices[kSegments + 2]{};
    int indices[kSegments * 3]{};

    vertices[0].position = SDL_FPoint{center.x, center.y};
    vertices[0].color = innerColor;

    const SDL_FColor outerColor{0.0f, 0.0f, 0.0f, 0.0f};
    for (int i = 0; i <= kSegments; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(kSegments);
        const float angle = t * 2.0f * std::numbers::pi_v<float>;
        vertices[i + 1].position = SDL_FPoint{
            center.x + std::cos(angle) * radius,
            center.y + std::sin(angle) * radius,
        };
        vertices[i + 1].color = outerColor;
    }

    for (int i = 0; i < kSegments; ++i) {
        indices[i * 3 + 0] = 0;
        indices[i * 3 + 1] = i + 1;
        indices[i * 3 + 2] = i + 2;
    }

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_ADD);
    SDL_RenderGeometry(
        renderer_, nullptr, vertices, kSegments + 2, indices, kSegments * 3);
}

void Renderer25D::renderProceduralFlashlightCone(Vec2 origin,
                                                 float angleRadians,
                                                 float range) {
    constexpr int kRays = 28;
    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    vertices.reserve(1 + (kRays + 1) * 2);
    indices.reserve(kRays * 9);

    const SDL_FColor originColor{1.0f, 0.95f, 0.82f, 1.0f};
    vertices.push_back(SDL_Vertex{{origin.x, origin.y}, originColor, {0.0f, 0.0f}});

    const float midRange = range * 0.68f;
    for (int i = 0; i <= kRays; ++i) {
        const float u = (static_cast<float>(i) / static_cast<float>(kRays)) * 2.0f - 1.0f;
        const float rayAngle = angleRadians + u * kFlashlightHalfAngleRad;
        const float angularWeight =
            std::max(0.0f, std::cos(u * std::numbers::pi_v<float> * 0.5f));
        const float intensity = angularWeight * angularWeight * 0.88f;

        const SDL_FColor midColor{
            intensity * 1.0f,
            intensity * 0.93f,
            intensity * 0.76f,
            intensity,
        };
        vertices.push_back(SDL_Vertex{
            {origin.x + std::cos(rayAngle) * midRange,
             origin.y + std::sin(rayAngle) * midRange},
            midColor,
            {0.0f, 0.0f},
        });
    }

    const int outerRingStart = static_cast<int>(vertices.size());
    const SDL_FColor zeroColor{0.0f, 0.0f, 0.0f, 0.0f};
    for (int i = 0; i <= kRays; ++i) {
        const float u = (static_cast<float>(i) / static_cast<float>(kRays)) * 2.0f - 1.0f;
        const float rayAngle = angleRadians + u * kFlashlightHalfAngleRad;
        vertices.push_back(SDL_Vertex{
            {origin.x + std::cos(rayAngle) * range,
             origin.y + std::sin(rayAngle) * range},
            zeroColor,
            {0.0f, 0.0f},
        });
    }

    for (int i = 0; i < kRays; ++i) {
        const int midA = 1 + i;
        const int midB = 1 + i + 1;
        const int outA = outerRingStart + i;
        const int outB = outerRingStart + i + 1;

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

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_ADD);
    SDL_RenderGeometry(renderer_,
                       nullptr,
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

    const ColorRGBA ambient = room.ambientColor();
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer_, ambient.r, ambient.g, ambient.b, 255);
    SDL_RenderClear(renderer_);

    // Safe Room warm lantern / Hex Altar glow
    for (const auto& prop : room.interactiveObjects()) {
        const Vec2 propScreen = worldToScreen(Vec2{prop.position.x, prop.position.y - 24.0f});
        if (prop.kind == InteractiveKind::HexAltar) {
            renderProceduralRadialGlow(
                propScreen, 210.0f, SDL_FColor{0.78f, 0.22f, 0.34f, 1.0f});
        } else if (prop.kind == InteractiveKind::Chest) {
            renderProceduralRadialGlow(
                propScreen, 150.0f, SDL_FColor{0.55f, 0.42f, 0.24f, 1.0f});
        }
    }

    const Vec2 playerBodyScreen =
        worldToScreen(Vec2{player.position().x, player.position().y - 20.0f});
    renderProceduralRadialGlow(
        playerBodyScreen, 86.0f, SDL_FColor{0.34f, 0.36f, 0.44f, 1.0f});

    const Vec2 coneOrigin = worldToScreen(player.flashlightOriginWorld());
    const float visionRange = player.senses().visionRange;

    if (const Texture* coneTex = assets.getTexture("light_cone");
        coneTex != nullptr && coneTex->valid()) {
        coneTex->setBlendMode(SDL_BLENDMODE_ADD);
        const float coneWidth = visionRange * 1.15f;
        const SDL_FRect dstRect{
            coneOrigin.x,
            coneOrigin.y - coneWidth * 0.5f,
            visionRange,
            coneWidth,
        };
        const SDL_FPoint pivot{0.0f, coneWidth * 0.5f};
        coneTex->renderRotated(
            renderer_, dstRect, player.aimAngleDegrees(), &pivot, SDL_FLIP_NONE);
    } else {
        renderProceduralFlashlightCone(
            coneOrigin, player.aimAngleRadians(), visionRange);
    }

    if (overlay.bulletTracers != nullptr) {
        for (const auto& tracer : *overlay.bulletTracers) {
            const float ratio =
                std::clamp(tracer.timer / std::max(0.001f, tracer.duration), 0.0f, 1.0f);
            if (ratio > 0.35f) {
                const Vec2 flashPos = worldToScreen(tracer.startWorld);
                renderProceduralRadialGlow(
                    flashPos,
                    240.0f,
                    SDL_FColor{0.95f * ratio, 0.78f * ratio, 0.45f * ratio, 1.0f});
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
            static_cast<std::uint8_t>((1.0f - progress) * 190.0f);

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

void Renderer25D::renderSixthSensePass(const Player& player,
                                       const SceneOverlayState& overlay) {
    if (overlay.sixthSensePulses == nullptr || overlay.sixthSensePulses->empty()) {
        return;
    }

    constexpr int kRingSegs = 28;
    constexpr int kArcSegs = 12;
    std::array<SDL_FPoint, kRingSegs + 1> ringPts{};
    std::array<SDL_FPoint, kArcSegs + 1> arcPts{};

    const Vec2 playerCenter =
        worldToScreen(Vec2{player.position().x, player.position().y - 18.0f});

    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    for (const auto& pulse : *overlay.sixthSensePulses) {
        const float progress =
            1.0f - std::clamp(pulse.timer / std::max(0.001f, pulse.duration), 0.0f, 1.0f);
        const float fade = std::sin(progress * std::numbers::pi_v<float>);
        const std::uint8_t alpha = static_cast<std::uint8_t>(fade * 215.0f);
        const float r = 10.0f + pulse.maxRadius * progress;

        // 1. Pulsing crimson signal behind the wall at threat location
        const Vec2 targetScreen =
            worldToScreen(Vec2{pulse.targetWorld.x, pulse.targetWorld.y - 16.0f});
        for (int i = 0; i <= kRingSegs; ++i) {
            const float a =
                (static_cast<float>(i) / static_cast<float>(kRingSegs)) * 2.0f *
                std::numbers::pi_v<float>;
            ringPts[static_cast<std::size_t>(i)] = SDL_FPoint{
                targetScreen.x + std::cos(a) * r,
                targetScreen.y + std::sin(a) * r,
            };
        }
        SDL_SetRenderDrawColor(renderer_, 235, 38, 52, alpha);
        SDL_RenderLines(renderer_, ringPts.data(), kRingSegs + 1);

        const SDL_FRect coreDot{targetScreen.x - 3.0f, targetScreen.y - 3.0f, 6.0f, 6.0f};
        SDL_RenderFillRect(renderer_, &coreDot);

        // 2. Directional crimson arc around player pointing toward the hidden enemy
        const Vec2 dirVec = targetScreen - playerCenter;
        if (dirVec.lengthSquared() > 16.0f) {
            const float baseAngle = std::atan2(dirVec.y, dirVec.x);
            constexpr float kArcSpread = 0.28f;
            constexpr float kOrbitRadius = 52.0f;
            for (int i = 0; i <= kArcSegs; ++i) {
                const float u =
                    (static_cast<float>(i) / static_cast<float>(kArcSegs)) * 2.0f - 1.0f;
                const float a = baseAngle + u * kArcSpread;
                arcPts[static_cast<std::size_t>(i)] = SDL_FPoint{
                    playerCenter.x + std::cos(a) * kOrbitRadius,
                    playerCenter.y + std::sin(a) * kOrbitRadius,
                };
            }
            SDL_SetRenderDrawColor(renderer_, 248, 55, 68, alpha);
            SDL_RenderLines(renderer_, arcPts.data(), kArcSegs + 1);
        }
    }
}

void Renderer25D::renderHudPass(const Player& player,
                                const AssetManager& assets,
                                const SceneOverlayState& overlay) {
    const float viewW = static_cast<float>(viewportWidth_);
    const float viewH = static_cast<float>(viewportHeight_);

    if (player.hurtFlashRatio() > 0.01f) {
        const std::uint8_t redAlpha =
            static_cast<std::uint8_t>(player.hurtFlashRatio() * 95.0f);
        const SDL_FRect screenRect{0.0f, 0.0f, viewW, viewH};
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, 185, 20, 28, redAlpha);
        SDL_RenderFillRect(renderer_, &screenRect);
    }

    const float hpRatio = std::clamp(
        player.senses().health / std::max(1.0f, player.senses().maxHealth), 0.0f, 1.0f);
    const SDL_FRect hpPanel{20.0f, viewH - 76.0f, 220.0f, 54.0f};
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 12, 15, 22, 210);
    SDL_RenderFillRect(renderer_, &hpPanel);
    SDL_SetRenderDrawColor(renderer_, 70, 80, 98, 220);
    SDL_RenderRect(renderer_, &hpPanel);

    char hpBuf[64]{};
    std::snprintf(hpBuf,
                  sizeof(hpBuf),
                  "ZDROWIE: %.0f / %.0f",
                  player.senses().health,
                  player.senses().maxHealth);
    drawScaledText(30.0f, viewH - 68.0f, 1.5f, ColorRGBA{225, 230, 240, 255}, hpBuf);

    const SDL_FRect hpBarBg{30.0f, viewH - 44.0f, 200.0f, 14.0f};
    const SDL_FRect hpBarFg{32.0f, viewH - 42.0f, 196.0f * hpRatio, 10.0f};
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer_, 32, 24, 28, 255);
    SDL_RenderFillRect(renderer_, &hpBarBg);
    const ColorRGBA barColor = hpRatio > 0.5f   ? ColorRGBA{64, 178, 102, 255}
                               : hpRatio > 0.25f ? ColorRGBA{218, 164, 58, 255}
                                                 : ColorRGBA{208, 54, 58, 255};
    SDL_SetRenderDrawColor(renderer_, barColor.r, barColor.g, barColor.b, 255);
    SDL_RenderFillRect(renderer_, &hpBarFg);

    constexpr float kSlotSize = 56.0f;
    constexpr float kSlotGap = 8.0f;
    const float totalStripW =
        static_cast<float>(Inventory::kMaxSlots) * kSlotSize +
        static_cast<float>(Inventory::kMaxSlots - 1) * kSlotGap;
    const float startX = (viewW - totalStripW) * 0.5f;
    const float slotY = viewH - 78.0f;

    const Inventory& inv = player.inventory();
    for (std::size_t i = 0; i < Inventory::kMaxSlots; ++i) {
        const float sx = startX + static_cast<float>(i) * (kSlotSize + kSlotGap);
        const SDL_FRect slotRect{sx, slotY, kSlotSize, kSlotSize};
        const bool isEquipped =
            inv.equippedSlot().has_value() && *inv.equippedSlot() == i;

        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(
            renderer_, isEquipped ? 42 : 16, isEquipped ? 36 : 20, isEquipped ? 22 : 28, 220);
        SDL_RenderFillRect(renderer_, &slotRect);

        SDL_SetRenderDrawColor(renderer_,
                               isEquipped ? 240 : 78,
                               isEquipped ? 188 : 88,
                               isEquipped ? 76 : 108,
                               255);
        SDL_RenderRect(renderer_, &slotRect);

        char keyNum[8]{};
        std::snprintf(keyNum, sizeof(keyNum), "%zu", i + 1);
        drawScaledText(sx + 4.0f, slotY + 4.0f, 1.25f, ColorRGBA{165, 175, 195, 255}, keyNum);

        const auto& slotOpt = inv.slot(i);
        if (slotOpt.has_value()) {
            const SDL_FRect iconRect{sx + 12.0f, slotY + 8.0f, 32.0f, 32.0f};
            drawItemGraphic(assets, *slotOpt, iconRect);

            char badge[24]{};
            if (slotOpt->type == ItemType::MeleeWeapon) {
                std::snprintf(badge, sizeof(badge), "%d/%d", slotOpt->durability, slotOpt->maxDurability);
            } else if (slotOpt->type == ItemType::Pistol) {
                std::snprintf(badge, sizeof(badge), "%d/%d", slotOpt->ammo, inv.totalReservePistolAmmo());
            } else if (slotOpt->type == ItemType::PistolAmmo) {
                std::snprintf(badge, sizeof(badge), "x%d", slotOpt->quantity);
            } else if (slotOpt->type == ItemType::Medkit) {
                std::snprintf(badge, sizeof(badge), "MED");
            } else if (slotOpt->type == ItemType::Key) {
                std::snprintf(badge, sizeof(badge), "KEY");
            }
            drawScaledText(
                sx + 5.0f, slotY + 42.0f, 1.15f, ColorRGBA{235, 225, 195, 255}, badge);
        }
    }

    if (const ItemInstance* eq = inv.equippedItem(); eq != nullptr) {
        const std::string eqLabel = "Bron [LPM]: " + eq->name;
        drawScaledText(
            startX, slotY - 20.0f, 1.4f, ColorRGBA{240, 205, 120, 255}, eqLabel);
    } else {
        drawScaledText(startX,
                       slotY - 20.0f,
                       1.4f,
                       ColorRGBA{145, 155, 175, 220},
                       "Brak wyposazonej broni ([1-6] wybierz slot)");
    }

    if (!overlay.interactionPrompt.empty() && player.isAlive()) {
        const float promptW = static_cast<float>(overlay.interactionPrompt.size()) * 12.0f;
        drawScaledText((viewW - promptW) * 0.5f,
                       slotY - 48.0f,
                       1.5f,
                       ColorRGBA{250, 232, 140, 255},
                       overlay.interactionPrompt);
    }

    if (!overlay.statusMessage.empty() && overlay.statusAlpha > 0.01f) {
        const std::uint8_t a =
            static_cast<std::uint8_t>(std::clamp(overlay.statusAlpha, 0.0f, 1.0f) * 255.0f);
        const float msgW = static_cast<float>(overlay.statusMessage.size()) * 12.0f;
        drawScaledText((viewW - msgW) * 0.5f,
                       38.0f,
                       1.5f,
                       ColorRGBA{235, 240, 248, a},
                       overlay.statusMessage);
    }

    drawScaledText(
        20.0f,
        14.0f,
        1.25f,
        ColorRGBA{165, 180, 205, 215},
        "[TAB] Menu/Mapa/Notatnik  [WASD] Ruch  [LPM] Atak  [E] Interakcja  [R] Przeladuj");

    if (!player.isAlive()) {
        const SDL_FRect full{0.0f, 0.0f, viewW, viewH};
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, 18, 4, 6, 195);
        SDL_RenderFillRect(renderer_, &full);

        const std::string deadTitle = "NIE ZYJESZ";
        const std::string deadSub = "Wcisnij [R] aby rozpoczac od nowa";
        drawScaledText((viewW - static_cast<float>(deadTitle.size()) * 24.0f) * 0.5f,
                       viewH * 0.42f,
                       3.0f,
                       ColorRGBA{230, 55, 60, 255},
                       deadTitle);
        drawScaledText((viewW - static_cast<float>(deadSub.size()) * 14.0f) * 0.5f,
                       viewH * 0.52f,
                       1.75f,
                       ColorRGBA{230, 225, 220, 255},
                       deadSub);
    }
}

void Renderer25D::renderReticle(Vec2 mouseScreenPos) {
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer_, 235, 225, 195, 160);

    const SDL_FRect horizontal{mouseScreenPos.x - 7.0f, mouseScreenPos.y - 1.0f, 14.0f, 2.0f};
    const SDL_FRect vertical{mouseScreenPos.x - 1.0f, mouseScreenPos.y - 7.0f, 2.0f, 14.0f};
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
    SDL_SetRenderDrawColor(renderer_, 6, 7, 11, 255);
    SDL_RenderClear(renderer_);

    // Pass 1: Floor, doors, AO shadows, corpses, notes, and ground items
    renderFloorPass(room, assets);
    renderCorpsesItemsAndNotesPass(room, assets);

    // Pass 2: Painter's Algorithm (Y-sorted 2.5D walls, Safe Room props, enemies, player)
    renderQueue_.clear();
    renderQueue_.reserve(static_cast<std::size_t>(
        room.width() * room.height() +
        static_cast<int>(room.enemies().size() + room.interactiveObjects().size()) + 1));

    for (int ty = 0; ty < room.height(); ++ty) {
        for (int tx = 0; tx < room.width(); ++tx) {
            if (room.tileAt(tx, ty) == TileType::Wall) {
                renderQueue_.push_back(RenderItem{
                    static_cast<float>(ty + 1) * Room::kTileSize,
                    RenderKind::Wall,
                    tx,
                    ty,
                    nullptr,
                    nullptr,
                });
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

    // Pass 3: Darkness mask (SDL_BLENDMODE_MOD) + flashlight + Safe Room & muzzle lights
    renderLightingPass(room, player, assets, overlay, viewportWidth_, viewportHeight_);

    // Pass 4: Post-lighting acoustic rings, Sixth Sense crimson pulses, HUD, reticle
    renderNoiseRingsPass(overlay);
    renderSixthSensePass(player, overlay);
    renderHudPass(player, assets, overlay);

    if (!overlay.hideReticle) {
        renderReticle(mouseScreenPos);
    }

    if (overlay.transitionFadeAlpha > 0.001f) {
        const std::uint8_t alphaByte = static_cast<std::uint8_t>(
            std::clamp(overlay.transitionFadeAlpha * 255.0f, 0.0f, 255.0f));
        const SDL_FRect fullScreen{
            0.0f,
            0.0f,
            static_cast<float>(viewportWidth_),
            static_cast<float>(viewportHeight_),
        };
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, 0, 0, 0, alphaByte);
        SDL_RenderFillRect(renderer_, &fullScreen);
    }
}

} // namespace hackathon
